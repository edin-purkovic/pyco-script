// tests/syntax/parser_tests.cpp - the parser's cases (pyco/src/syntax/parser.cpp), listed in run_tests.cpp's table: the
// tree of every construct as its dump, each syntax diagnostic the parser owns with its fix, recovery, the nesting
// bound and the stack it leaves (plans/003 02 R4), refusal, and a fuzz smoke.

#include "cases.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco;
using code_t = diagnostics::code_t;

// One file parsed, with everything it needs.
struct _parsed_t
{
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t diagnostics;
    syntax::tree_t tree;
    uint32_t file;
    bool parsed;
};

static void _parse(const allocator_t *allocator, core::string_view_t text, _parsed_t *parsed)
{
    *parsed = {
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator},
        .tree = {.allocator = allocator},
        .file = 0,
        .parsed = false,
    };
    bool added = source::add_file(&parsed->registry, core::text("test.pyco"), text, 0, &parsed->file) == source::add_result_t::added;
    parsed->parsed = added && syntax::parse(&parsed->registry, parsed->file, &parsed->interner, &parsed->diagnostics, &parsed->tree) && diagnostics::finish(&parsed->diagnostics, &parsed->registry);
}

static void _parse(test::context_t *context, const char *text, _parsed_t *parsed)
{
    _parse(context->allocator, core::text(text), parsed);
}

static void _destroy(_parsed_t *parsed)
{
    syntax::destroy(&parsed->tree);
    diagnostics::destroy(&parsed->diagnostics);
    core::destroy(&parsed->interner);
    source::destroy(&parsed->registry);
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// The tree's dump is `expected`, byte for byte; when it is not, the dump is printed, to compare.
static bool _dumps_as(test::context_t *context, const _parsed_t *parsed, const char *source, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool dumped = syntax::dump(&parsed->tree, &parsed->registry, &out);
    bool same = dumped && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the dump of `%s` is:\n%.*s", source, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// The source with a fix's edits applied, in `out`. The edits never overlap, so they apply in the order of their places.
static bool _applied(const _parsed_t *parsed, const diagnostics::fix_t &fix, char *out, uint32_t size)
{
    const source::file_t &file = source::file(&parsed->registry, parsed->file);
    uint32_t cursor = 0;
    uint32_t length = 0;
    bool taken[16] = {};
    if (fix.edits.count > 16)
    {
        return false;
    }
    while (true)
    {
        uint32_t next = UINT32_MAX;
        for (uint32_t index = 0; index < fix.edits.count; index++)
        {
            uint32_t start = fix.edits.data[index].range.start._value - file.base;
            if (!taken[index] && (next == UINT32_MAX || start < fix.edits.data[next].range.start._value - file.base))
            {
                next = index;
            }
        }
        uint32_t until = next == UINT32_MAX ? file.text.length : fix.edits.data[next].range.start._value - file.base;
        const diagnostics::edit_t *edit = next == UINT32_MAX ? nullptr : &fix.edits.data[next];
        uint32_t needed = (until - cursor) + (edit ? edit->replacement.length : 0);
        if (until < cursor || length + needed + 1 > size)
        {
            return false;
        }
        memcpy(out + length, file.text.data + cursor, until - cursor);
        length += until - cursor;
        if (!edit)
        {
            break;
        }
        memcpy(out + length, edit->replacement.data, edit->replacement.length);
        length += edit->replacement.length;
        cursor = edit->range.end._value - file.base;
        taken[next] = true;
    }
    out[length] = 0;
    return true;
}

// ---- trees --------------------------------------------------------------------------------------------------------

struct _golden_t
{
    const char *source;
    const char *dump;
};

// Each construct of this half of the stage, with no diagnostic: its tree, ranges and source text included. The forms
// the checker refuses (E0404, E0702, E0912, E0607, E0522, E0606, E0211, E1602, E2311) keep nodes of their own, and the
// parser says nothing of them (R12, R13).
static const _golden_t GOLDENS[] = {
    {"X :: 1", R"dump((module 1:1-1:7
  (definition X 1:1-1:7
    (integer 1 1:6-1:7)))
)dump"},
    {"X :: [1, 2.5, \"three\", 'c', true, none, this]", R"dump((module 1:1-1:46
  (definition X 1:1-1:46
    (array 1:6-1:46
      (integer 1 1:7-1:8)
      (float 2.5 1:10-1:13)
      (string "three" 1:15-1:22)
      (character 'c' 1:24-1:27)
      (boolean true 1:29-1:33)
      (none 1:35-1:39)
      (this 1:41-1:45))))
)dump"},
    {"X :: [\"a\": 1, \"b\": 2,]", R"dump((module 1:1-1:23
  (definition X 1:1-1:23
    (map 1:6-1:23
      (entry 1:7-1:13
        (string "a" 1:7-1:10)
        (integer 1 1:12-1:13))
      (entry 1:15-1:21
        (string "b" 1:15-1:18)
        (integer 2 1:20-1:21)))))
)dump"},
    {"X :: \"hp {hp:3} of {maximum}\"", R"dump((module 1:1-1:30
  (definition X 1:1-1:30
    (interpolated_string 1:6-1:30
      (part "hp { 1:6-1:11)
      (interpolation 3 1:11-1:15
        (name hp 1:11-1:13))
      (part } of { 1:15-1:21)
      (interpolation 1:21-1:28
        (name maximum 1:21-1:28))
      (part }" 1:28-1:30))))
)dump"},
    {"X :: point { .x = 1, .y = (2) }", R"dump((module 1:1-1:32
  (definition X 1:1-1:32
    (struct_literal 1:6-1:32
      (name point 1:6-1:11)
      (field x 1:14-1:20
        (integer 1 1:19-1:20))
      (field y 1:22-1:30
        (parenthesized 1:27-1:30
          (integer 2 1:28-1:29))))))
)dump"},
    {"X :: [[]int{}, [4]float{}, [string: int]{}, ?int{}, async[(int, bool)]{}]", R"dump((module 1:1-1:74
  (definition X 1:1-1:74
    (array 1:6-1:74
      (struct_literal 1:7-1:14
        (array_type 1:7-1:12
          (name int 1:9-1:12)))
      (struct_literal 1:16-1:26
        (fixed_array_type 1:16-1:24
          (integer 4 1:17-1:18)
          (name float 1:19-1:24)))
      (struct_literal 1:28-1:43
        (map_type 1:28-1:41
          (name string 1:29-1:35)
          (name int 1:37-1:40)))
      (struct_literal 1:45-1:51
        (optional_type 1:45-1:49
          (name int 1:46-1:49)))
      (struct_literal 1:53-1:73
        (task_type 1:53-1:71
          (results 1:59-1:70
            (name int 1:60-1:63)
            (name bool 1:65-1:69)))))))
)dump"},
    {"X :: a + b * c - d % e", R"dump((module 1:1-1:23
  (definition X 1:1-1:23
    (sum 1:6-1:23
      (name a 1:6-1:7)
      + (product 1:10-1:15
        (name b 1:10-1:11)
        * (name c 1:14-1:15))
      - (product 1:18-1:23
        (name d 1:18-1:19)
        % (name e 1:22-1:23)))))
)dump"},
    {"X :: (a & b & c) | (d ^ e) | (f << 2)", R"dump((module 1:1-1:38
  (definition X 1:1-1:38
    (bit_or 1:6-1:38
      (parenthesized 1:6-1:17
        (bit_and 1:7-1:16
          (name a 1:7-1:8)
          & (name b 1:11-1:12)
          & (name c 1:15-1:16)))
      | (parenthesized 1:20-1:27
        (bit_xor 1:21-1:26
          (name d 1:21-1:22)
          ^ (name e 1:25-1:26)))
      | (parenthesized 1:30-1:38
        (shift 1:31-1:37
          (name f 1:31-1:32)
          << (integer 2 1:36-1:37))))))
)dump"},
    {"X :: a == b && c != d", R"dump((module 1:1-1:22
  (definition X 1:1-1:22
    (and 1:6-1:22
      (comparison == 1:6-1:12
        (name a 1:6-1:7)
        (name b 1:11-1:12))
      && (comparison != 1:16-1:22
        (name c 1:16-1:17)
        (name d 1:21-1:22)))))
)dump"},
    {"X :: a || b || c", R"dump((module 1:1-1:17
  (definition X 1:1-1:17
    (or 1:6-1:17
      (name a 1:6-1:7)
      || (name b 1:11-1:12)
      || (name c 1:16-1:17))))
)dump"},
    {"X :: a ?? b ?? c", R"dump((module 1:1-1:17
  (definition X 1:1-1:17
    (fallback 1:6-1:17
      (name a 1:6-1:7)
      ?? (name b 1:11-1:12)
      ?? (name c 1:16-1:17))))
)dump"},
    {"X :: -a * !b + ~c", R"dump((module 1:1-1:18
  (definition X 1:1-1:18
    (sum 1:6-1:18
      (product 1:6-1:13
        (unary - 1:6-1:8
          (name a 1:7-1:8))
        * (unary ! 1:11-1:13
          (name b 1:12-1:13)))
      + (unary ~ 1:16-1:18
        (name c 1:17-1:18)))))
)dump"},
    {"X :: await job * 2", R"dump((module 1:1-1:19
  (definition X 1:1-1:19
    (product 1:6-1:19
      (await 1:6-1:15
        (name job 1:12-1:15))
      * (integer 2 1:18-1:19))))
)dump"},
    {"X :: if a then 1 else if b then 2 else 3", R"dump((module 1:1-1:41
  (definition X 1:1-1:41
    (ternary 1:6-1:41
      if (name a 1:9-1:10)
      then (integer 1 1:16-1:17)
      if (name b 1:26-1:27)
      then (integer 2 1:33-1:34)
      else (integer 3 1:40-1:41))))
)dump"},
    {"X :: async run(1)", R"dump((module 1:1-1:18
  (definition X 1:1-1:18
    (async 1:6-1:18
      (postfix 1:12-1:18
        (name run 1:12-1:15)
        (arguments 1:15-1:18
          (integer 1 1:16-1:17))))))
)dump"},
    {"X :: count ?? 0 + 1 > limit", R"dump((module 1:1-1:28
  (definition X 1:1-1:28
    (comparison > 1:6-1:28
      (fallback 1:6-1:20
        (name count 1:6-1:11)
        ?? (sum 1:15-1:20
          (integer 0 1:15-1:16)
          + (integer 1 1:19-1:20)))
      (name limit 1:23-1:28))))
)dump"},
    {"X :: flags & MASK == 0", R"dump((module 1:1-1:23
  (definition X 1:1-1:23
    (comparison == 1:6-1:23
      (bit_and 1:6-1:18
        (name flags 1:6-1:11)
        & (name MASK 1:14-1:18))
      (integer 0 1:22-1:23))))
)dump"},
    {"X :: a.b(c, &mutable d)[0].e?.f", R"dump((module 1:1-1:32
  (definition X 1:1-1:32
    (postfix 1:6-1:32
      (name a 1:6-1:7)
      (selector .b 1:7-1:9)
      (arguments 1:9-1:24
        (name c 1:10-1:11)
        (mutable_argument 1:13-1:23
          (name d 1:22-1:23)))
      (bracket 1:24-1:27
        (integer 0 1:25-1:26))
      (selector .e 1:27-1:29)
      (selector ?.f 1:29-1:32))))
)dump"},
    {"X :: values[1 ..= 2]", R"dump((module 1:1-1:21
  (definition X 1:1-1:21
    (postfix 1:6-1:21
      (name values 1:6-1:12)
      (slice ..= 1:12-1:21
        (integer 1 1:13-1:14)
        (integer 2 1:19-1:20)))))
)dump"},
    {"X :: parse_int[int](text)", R"dump((module 1:1-1:26
  (definition X 1:1-1:26
    (postfix 1:6-1:26
      (name parse_int 1:6-1:15)
      (bracket 1:15-1:20
        (name int 1:16-1:19))
      (arguments 1:20-1:26
        (name text 1:21-1:25)))))
)dump"},
    {"X :: outcome[int].done(3)", R"dump((module 1:1-1:26
  (definition X 1:1-1:26
    (postfix 1:6-1:26
      (name outcome 1:6-1:13)
      (bracket 1:13-1:18
        (name int 1:14-1:17))
      (selector .done 1:18-1:23)
      (arguments 1:23-1:26
        (integer 3 1:24-1:25)))))
)dump"},
    {"X :: shapes.rectangle { .width = 2 }.area()", R"dump((module 1:1-1:44
  (definition X 1:1-1:44
    (postfix 1:6-1:44
      (struct_literal 1:6-1:37
        (postfix 1:6-1:22
          (name shapes 1:6-1:12)
          (selector .rectangle 1:12-1:22))
        (field width 1:25-1:35
          (integer 2 1:34-1:35)))
      (selector .area 1:37-1:42)
      (arguments 1:42-1:44))))
)dump"},
    {"X :: optional[int].none", R"dump((module 1:1-1:24
  (definition X 1:1-1:24
    (postfix 1:6-1:24
      (name optional 1:6-1:14)
      (bracket 1:14-1:19
        (name int 1:15-1:18))
      (selector .none 1:19-1:24))))
)dump"},
    {"T :: [4][]int", R"dump((module 1:1-1:14
  (definition T 1:1-1:14
    (fixed_array_type 1:6-1:14
      (integer 4 1:7-1:8)
      (array_type 1:9-1:14
        (name int 1:11-1:14)))))
)dump"},
    {"T :: [string: ?int]", R"dump((module 1:1-1:20
  (definition T 1:1-1:20
    (map 1:6-1:20
      (entry 1:7-1:19
        (name string 1:7-1:13)
        (optional_type 1:15-1:19
          (name int 1:16-1:19))))))
)dump"},
    {"T :: ??int", R"dump((module 1:1-1:11
  (definition T 1:1-1:11
    (optional_type 1:6-1:11
      (optional_type 1:6-1:11
        (name int 1:8-1:11)))))
)dump"},
    {"T :: stack[test.object]", R"dump((module 1:1-1:24
  (definition T 1:1-1:24
    (postfix 1:6-1:24
      (name stack 1:6-1:11)
      (bracket 1:11-1:24
        (postfix 1:12-1:23
          (name test 1:12-1:16)
          (selector .object 1:16-1:23))))))
)dump"},
    {"T :: apply[function(&int, &mutable float) (bool, int)]", R"dump((module 1:1-1:55
  (definition T 1:1-1:55
    (postfix 1:6-1:55
      (name apply 1:6-1:11)
      (bracket 1:11-1:55
        (function_type 1:12-1:54
          (parameter_type & 1:21-1:25
            (name int 1:22-1:25))
          (parameter_type &mutable 1:27-1:41
            (name float 1:36-1:41))
          (results 1:43-1:54
            (name bool 1:44-1:48)
            (name int 1:50-1:53)))))))
)dump"},
    {"T :: distinct float", R"dump((module 1:1-1:20
  (distinct T 1:1-1:20
    (name float 1:15-1:20)))
)dump"},
    {"X :: _", R"dump((module 1:1-1:7
  (definition X 1:1-1:7
    (blank _ 1:6-1:7)))
)dump"},
    {"X :: .circle(1.0)", R"dump((module 1:1-1:18
  (definition X 1:1-1:18
    (postfix 1:6-1:18
      (implicit_case .circle 1:6-1:13)
      (arguments 1:13-1:18
        (float 1.0 1:14-1:17)))))
)dump"},
    {"X :: []", R"dump((module 1:1-1:8
  (definition X 1:1-1:8
    (array 1:6-1:8)))
)dump"},
    {"X :: []int", R"dump((module 1:1-1:11
  (definition X 1:1-1:11
    (array_type 1:6-1:11
      (name int 1:8-1:11))))
)dump"},
    {"X :: f(&x)", R"dump((module 1:1-1:11
  (definition X 1:1-1:11
    (postfix 1:6-1:11
      (name f 1:6-1:7)
      (arguments 1:7-1:11
        (reference_argument 1:8-1:10
          (name x 1:9-1:10))))))
)dump"},
    {"X :: point { x = 1, 2 }", R"dump((module 1:1-1:24
  (definition X 1:1-1:24
    (struct_literal 1:6-1:24
      (name point 1:6-1:11)
      (undotted_field x 1:14-1:19
        (integer 1 1:18-1:19))
      (unnamed_field 1:21-1:22
        (integer 2 1:21-1:22)))))
)dump"},
    {"LIMIT :: int64 = 5", R"dump((module 1:1-1:19
  (typed_definition LIMIT 1:1-1:19
    (name int64 1:10-1:15)
    (integer 5 1:18-1:19)))
)dump"},
    {"X :: distinct 0.5", R"dump((module 1:1-1:18
  (distinct X 1:1-1:18
    (float 0.5 1:15-1:18)))
)dump"},
    {"X :: g[async function()]", R"dump((module 1:1-1:25
  (definition X 1:1-1:25
    (postfix 1:6-1:25
      (name g 1:6-1:7)
      (bracket 1:7-1:25
        (function_type async 1:8-1:24)))))
)dump"},
    // `function` with no block after its signature begins a function type, after `::` and at an operand (R8).
    {"T :: function(int, int) bool", R"dump((module 1:1-1:29
  (definition T 1:1-1:29
    (function_type 1:6-1:29
      (name int 1:15-1:18)
      (name int 1:20-1:23)
      (results 1:25-1:29
        (name bool 1:25-1:29)))))
)dump"},
    {"X :: [[string: function(int) int]{}, stack[function(int) int]{}]", R"dump((module 1:1-1:65
  (definition X 1:1-1:65
    (array 1:6-1:65
      (struct_literal 1:7-1:36
        (map_type 1:7-1:34
          (name string 1:8-1:14)
          (function_type 1:16-1:33
            (name int 1:25-1:28)
            (results 1:30-1:33
              (name int 1:30-1:33)))))
      (struct_literal 1:38-1:64
        (postfix 1:38-1:62
          (name stack 1:38-1:43)
          (bracket 1:43-1:62
            (function_type 1:44-1:61
              (name int 1:53-1:56)
              (results 1:58-1:61
                (name int 1:58-1:61)))))))))
)dump"},
};

void parser_builds_each_constructs_tree(test::context_t *context)
{
    bool all = true;
    for (const _golden_t &golden : GOLDENS)
    {
        _parsed_t parsed = {};
        _parse(context, golden.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0 && _dumps_as(context, &parsed, golden.source, golden.dump);
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, golden.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_CHECK(context, all);
}

void parser_tree_reads_through_its_layout(test::context_t *context)
{
    // Node 0 is the module; every child index is past it; a chain's operator is the token before each later operand.
    _parsed_t parsed = {};
    _parse(context, "X :: a + b - c\nY :: f(1, 2)", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0);
    const syntax::tree_t *tree = &parsed.tree;
    PYCO_REQUIRE(context, syntax::kind(tree->nodes.data[0]) == syntax::node_kind_t::module && syntax::child_count(tree, 0) == 2);
    uint32_t first = syntax::child(tree, 0, 0);
    uint32_t sum = syntax::child(tree, first, 0);
    PYCO_REQUIRE(context, first != 0 && syntax::kind(tree->nodes.data[sum]) == syntax::node_kind_t::sum && syntax::child_count(tree, sum) == 3);
    const syntax::node_t &third = tree->nodes.data[syntax::child(tree, sum, 2)];
    PYCO_CHECK(context, syntax::kind(tree->tokens.tokens.data[third.first_token - 1]) == syntax::token_kind_t::minus);
    PYCO_CHECK(context, _is(source::text(&parsed.registry, syntax::range(tree, sum)), "a + b - c"));
    PYCO_CHECK(context, syntax::node_kind_count() > 50 && _is(syntax::node_name(syntax::node_kind_t::logic_and), "and"));
    PYCO_CHECK(context, sizeof(syntax::node_t) == 20);
    _destroy(&parsed);
}

void parser_reads_line_endings_as_01_says(test::context_t *context)
{
    // Inside brackets a line ending is whitespace, after a token that can't end a line too; after one that can, it ends
    // the definition (01 rules 1 and 2). What R8 reads only on one line, a literal's `{` and `[N]T`, is read there only.
    struct case_t
    {
        const char *source;
        uint32_t definitions;
    };
    const case_t cases[] = {
        {"X :: f(1,\n    2) + [\n3,\n]", 1},
        {"X :: f(a\n    .b, c\n    [0])", 1},
        {"X :: (if a then 1\n    else 2)", 1},
        {"X :: 1 +\n    2 *\n    3", 1},
        {"X :: if a then\n    1 else\n    2", 1},
        {"X :: point {\n    .x = 1,\n}", 1},
        {"X :: 1\nY :: 2\n\n\nZ :: 3", 3},
        {"X :: [4]\nY :: 1", 2},
        {"X :: []\nY :: 1", 2},
    };
    bool all = true;
    for (const case_t &item : cases)
    {
        _parsed_t parsed = {};
        _parse(context, item.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0 && syntax::child_count(&parsed.tree, 0) == item.definitions;
        for (uint32_t index = 0; right && index < item.definitions; index++)
        {
            right = syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, index)]) == syntax::node_kind_t::definition;
        }
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_CHECK(context, all);
    // A `{` on the next line is no literal's: the definition ended at `point`.
    _parsed_t parsed = {};
    _parse(context, "X :: point\n{ .x = 1 }", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1 && diagnostics::diagnostic(&parsed.diagnostics, 0).code == code_t::e0121);
    PYCO_CHECK(context, source::position(&parsed.registry, diagnostics::diagnostic(&parsed.diagnostics, 0).range.start).line == 2);
    _destroy(&parsed);
    // A function's block stands on its signature's line or the next (R8, E0124's place). A `{` two lines below is no
    // block: the definition is an alias of a function type, and the `{` an error of its own.
    _parse(context, "X :: function() int\n\n{\n}", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1 && syntax::child_count(&parsed.tree, 0) == 2);
    PYCO_CHECK(context, syntax::child_count(&parsed.tree, 0) == 2 && syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, 0)]) == syntax::node_kind_t::definition);
    PYCO_CHECK(context, diagnostics::count(&parsed.diagnostics) == 1 && source::position(&parsed.registry, diagnostics::diagnostic(&parsed.diagnostics, 0).range.start).line == 3);
    _destroy(&parsed);
}

// ---- the parser's diagnostics -------------------------------------------------------------------------------------

struct _diagnosis_t
{
    const char *source;
    code_t code;
    uint32_t column;   // where the diagnostic starts, on line 1
    const char *at;    // its text
    const char *fixed; // the source with its first fix applied, or 0 for no fix
    bool machine;      // that fix's applicability
};

// Each owns one diagnostic, at its exact place, with its fix as the rulings state it (R14 for E0311 and E0313).
static const _diagnosis_t DIAGNOSES[] = {
    {"X :: ready && armed || forced", code_t::e0312, 21, "||", "X :: (ready && armed) || forced", true},
    {"X :: a || b && c", code_t::e0312, 13, "&&", "X :: a || (b && c)", true},
    {"X :: flags & 0b0010 | bit", code_t::e0312, 21, "|", "X :: (flags & 0b0010) | bit", true},
    {"X :: a + b << 2", code_t::e0312, 12, "<<", "X :: (a + b) << 2", true},
    {"X :: x << n + 1", code_t::e0312, 13, "+", "X :: x << (n + 1)", true},
    {"X :: mask & a * b", code_t::e0312, 15, "*", "X :: mask & (a * b)", true},
    {"X :: a << b << c << d", code_t::e0312, 13, "<<", "X :: ((a << b) << c) << d", true},
    {"X :: low < value < high", code_t::e0311, 18, "<", "X :: low < value && value < high", true},
    {"X :: a == b != c < d", code_t::e0311, 13, "!=", "X :: a == b && b != c && c < d", true},
    {"X :: 1 < next() < 3", code_t::e0311, 17, "<", "X :: 1 < next() && next() < 3", false},
    {"X :: 1 < await f < 3", code_t::e0311, 18, "<", "X :: 1 < await f && await f < 3", false},
    {"X :: ready and armed", code_t::e0313, 12, "and", "X :: ready && armed", true},
    {"X :: ready or armed", code_t::e0313, 12, "or", "X :: ready || armed", true},
    {"X :: not count == 0", code_t::e0313, 6, "not", "X :: !(count == 0)", true},
    {"X :: not ready", code_t::e0313, 6, "not", "X :: !ready", true},
    {"X :: a == not b", code_t::e0313, 11, "not", "X :: a == !b", true},
    {"X :: a ** 2", code_t::e0314, 8, "**", nullptr, false},
    {"X :: a[1..3]", code_t::e0410, 9, "..", "X :: a[1..<3]", false},
    {"X :: if ready then 1", code_t::e0417, 6, "if ready then 1", nullptr, false},
    {"X :: spawn(count = 3)", code_t::e0517, 12, "count = 3", nullptr, false},
    {"X :: g[function() (int)]", code_t::e0523, 19, "(int)", "X :: g[function() int]", true},
    {"X :: a.match", code_t::e0119, 8, "match", nullptr, false},
    {"match :: 1", code_t::e0119, 1, "match", nullptr, false},
    {"X :: 1 +", code_t::e0121, 9, "", nullptr, false},
    {"X :: )", code_t::e0121, 6, ")", nullptr, false},
    {"X :: 1 Y :: 2", code_t::e0121, 8, "Y", nullptr, false},
    {"X :: a[1, 2]", code_t::e0121, 9, ",", nullptr, false},
    {"X :: a[x, 1]", code_t::e0121, 11, "1", nullptr, false},
    {"X :: a.b.c { }", code_t::e0121, 12, "{", nullptr, false},
    {"X :: async x", code_t::e0121, 12, "x", nullptr, false},
    {"X :: async a.b + 1", code_t::e0121, 12, "a.b", nullptr, false},
    // `function` with a block after its signature, on its line or the next, is a function or an inline function,
    // which 003-02-2 parses (R8).
    {"X :: function() int {}", code_t::e0121, 6, "function", nullptr, false},
    {"X :: async function() int {}", code_t::e0121, 6, "async", nullptr, false},
    {"X :: g(function() int {})", code_t::e0121, 8, "function", nullptr, false},
    {"X :: function() int\n{\n    return 1\n}", code_t::e0121, 6, "function", nullptr, false},
    // A map type's key is a type: `[1 + 2: int]` alone is a map literal, and only a type context makes it a type.
    {"T :: ?[1 + 2: int]", code_t::e0121, 8, "1", nullptr, false},
    {"T :: ?[f(): int]", code_t::e0121, 8, "f", nullptr, false},
    // A ternary without `else` is E0417 where it ends, and anything else in its place one E0121.
    {"X :: f(if a then 1)", code_t::e0417, 8, "if a then 1", nullptr, false},
    {"X :: \"{if a then 1}\"", code_t::e0417, 8, "if a then 1", nullptr, false},
    {"X :: if a then b c else d", code_t::e0121, 18, "c", nullptr, false},
    {"X :: if a then 1 2", code_t::e0121, 18, "2", nullptr, false},
    {"X :: if a then 1, 2", code_t::e0121, 17, ",", nullptr, false},
};

void parser_reports_each_of_its_diagnostics(test::context_t *context)
{
    bool all = true;
    for (const _diagnosis_t &diagnosis : DIAGNOSES)
    {
        _parsed_t parsed = {};
        _parse(context, diagnosis.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1;
        if (right)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&parsed.diagnostics, 0);
            source::position_t position = source::position(&parsed.registry, shown.range.start);
            right = shown.code == diagnosis.code && position.line == 1 && position.column == diagnosis.column && _is(source::text(&parsed.registry, shown.range), diagnosis.at);
            if (right && diagnosis.fixed)
            {
                char fixed[256];
                right = shown.fixes.count >= 1 && _applied(&parsed, shown.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, diagnosis.fixed) == 0 && (shown.fixes.data[0].applicability == diagnostics::applicability_t::machine) == diagnosis.machine;
            }
            else if (right)
            {
                right = shown.fixes.count == 0 || diagnosis.code == code_t::e0410;
            }
        }
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, diagnosis.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_CHECK(context, all);
}

void parser_words_for_operators_fix_together(test::context_t *context)
{
    // `a or b and c`: two E0313, and the one where `and` meets `or` writes the parentheses, so the two fixes together
    // give `a || (b && c)`, never E0312's `a || b && c` (R14). E0314's note points to math.pow.
    _parsed_t parsed = {};
    _parse(context, "X :: a or b and c", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    diagnostics::diagnostic_t first = diagnostics::diagnostic(&parsed.diagnostics, 0);
    diagnostics::diagnostic_t second = diagnostics::diagnostic(&parsed.diagnostics, 1);
    char fixed[128];
    PYCO_CHECK(context, first.code == code_t::e0313 && _is(source::text(&parsed.registry, first.range), "or"));
    PYCO_CHECK(context, _applied(&parsed, first.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a || b and c") == 0);
    PYCO_CHECK(context, second.code == code_t::e0313 && _applied(&parsed, second.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a or (b && c)") == 0);
    _destroy(&parsed);
    _parse(context, "X :: (a)or(b) and c", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_CHECK(context, _applied(&parsed, diagnostics::diagnostic(&parsed.diagnostics, 1).fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: (a)or((b) && c)") == 0);
    _destroy(&parsed);
    _parse(context, "X :: a and b or c", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_CHECK(context, _applied(&parsed, diagnostics::diagnostic(&parsed.diagnostics, 1).fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: (a and b) || c") == 0);
    _destroy(&parsed);
    _parse(context, "X :: a ** 2", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_CHECK(context, diagnostics::diagnostic(&parsed.diagnostics, 0).notes.count == 1);
    _destroy(&parsed);
    // E0410's two fixes, both manual, since only the author knows which end was meant.
    _parse(context, "X :: a[1..3]", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    diagnostics::diagnostic_t range_fixes = diagnostics::diagnostic(&parsed.diagnostics, 0);
    PYCO_CHECK(context, range_fixes.fixes.count == 2 && _applied(&parsed, range_fixes.fixes.data[1], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a[1..=3]") == 0);
    _destroy(&parsed);
}

void parser_mixes_read_as_c_reads_them(test::context_t *context)
{
    // E0312's tree is what its fix writes, so the checker sees the fixed program and reports nothing more.
    _parsed_t parsed = {};
    _parse(context, "X :: a + b << 2", &parsed);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "X :: a + b << 2", R"dump((module 1:1-1:16
  (definition X 1:1-1:16
    (shift 1:6-1:16
      (sum 1:6-1:11
        (name a 1:6-1:7)
        + (name b 1:10-1:11))
      << (integer 2 1:15-1:16))))
)dump"));
    _destroy(&parsed);
    _parse(context, "X :: a || b && c", &parsed);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "X :: a || b && c", R"dump((module 1:1-1:17
  (definition X 1:1-1:17
    (or 1:6-1:17
      (name a 1:6-1:7)
      || (and 1:11-1:17
        (name b 1:11-1:12)
        && (name c 1:16-1:17)))))
)dump"));
    _destroy(&parsed);
}

// ---- recovery -----------------------------------------------------------------------------------------------------

void parser_reports_one_error_per_definition(test::context_t *context)
{
    // An error ends its definition, which becomes one error node through its statement's end, and the next is parsed
    // afresh. A missing `)` is assumed at the line that goes on without it (R3).
    _parsed_t parsed = {};
    _parse(context, "X :: (1 + 2\nY :: 3\nZ :: ) + )\nW :: 4", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "recovery", R"dump((module 1:1-4:7
  (error 1:1-1:12)
  (definition Y 2:1-2:7
    (integer 3 2:6-2:7))
  (error 3:1-3:11)
  (definition W 4:1-4:7
    (integer 4 4:6-4:7)))
)dump"));
    _destroy(&parsed);
    // Brackets opened while skipping are skipped to their match, line endings inside them included: the one after `3`
    // could end a line outside them.
    _parse(context, "X :: 1 1 (2,\n3\n)\nY :: 4", &parsed);
    PYCO_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_CHECK(context, syntax::child_count(&parsed.tree, 0) == 2 && syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, 1)]) == syntax::node_kind_t::definition);
    _destroy(&parsed);
    // A line that ends in an operator or a `,` goes on to the next (01 rule 2), so the skip takes that line too.
    _parse(context, "X :: 1 + *\n    2\nY :: a,\n    b\nZ :: 3", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "skip to the statement's end", R"dump((module 1:1-5:7
  (error 1:1-2:6)
  (error 3:1-4:6)
  (definition Z 5:1-5:7
    (integer 3 5:6-5:7)))
)dump"));
    _destroy(&parsed);
    // A line that starts a definition ends the skip, though rule 2 reads it as going on from the broken line (R3's
    // third tier). A line that goes on with `name.` or `name[...]` does not: no head followed by `::` stands in an
    // expression, so the skip never cuts a line that goes on.
    _parse(context, "X :: 1 + *\nY :: 2", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "a definition's start ends the skip", R"dump((module 1:1-2:7
  (error 1:1-1:11)
  (definition Y 2:1-2:7
    (integer 2 2:6-2:7)))
)dump"));
    _destroy(&parsed);
    _parse(context, "X :: 1 + *\n    b.c(1)\nY :: 2", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "a line going on with `name.` is skipped", R"dump((module 1:1-3:7
  (error 1:1-2:11)
  (definition Y 3:1-3:7
    (integer 2 3:6-3:7)))
)dump"));
    _destroy(&parsed);
    struct resync_t
    {
        const char *source;
        uint32_t line; // the line the first error node ends on
    };
    const resync_t resyncs[] = {
        {"X :: 1 + *\npoint.length :: 1", 1},
        {"X :: 1 + *\nstack[T] :: 1", 1},
        {"X :: 1 + *\nstack[T: ordered + io.writer, U].push :: 1", 1},
        {"X :: 1 + *\n@inline\nY :: 1", 1},
        {"X :: 1 + *\nexport Y :: 1", 1},
        {"X :: 1 + *\nimport io", 1},
        {"X :: 1 + *\n    b[0]\nY :: 2", 2},
        {"X :: 1 + *\n    b[i].c\nY :: 2", 2},
        {"X :: 1 + *\n    b[i] + 1\nY :: 2", 2},
    };
    bool resynchronized = true;
    for (const resync_t &item : resyncs)
    {
        _parse(context, item.source, &parsed);
        uint32_t first = parsed.parsed && syntax::child_count(&parsed.tree, 0) > 0 ? syntax::child(&parsed.tree, 0, 0) : 0;
        bool right = first != 0 && syntax::kind(parsed.tree.nodes.data[first]) == syntax::node_kind_t::error;
        right = right && source::position(&parsed.registry, syntax::range(&parsed.tree, first).end).line == item.line;
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        resynchronized = resynchronized && right;
        _destroy(&parsed);
    }
    PYCO_CHECK(context, resynchronized);
    // A function's block on the next line is the function's (R8), so it goes with the function's one E0121 until
    // 003-02-2 parses functions, and starts no definition of its own.
    _parse(context, "X :: function() int\n{\n    return 1\n}\nY :: 2", &parsed);
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_CHECK(context, _dumps_as(context, &parsed, "a function's block on the next line", R"dump((module 1:1-5:7
  (error 1:1-4:2)
  (definition Y 5:1-5:7
    (integer 2 5:6-5:7)))
)dump"));
    _destroy(&parsed);
    // An idiom is reported and the definition goes on: the next mistake in it gets its own diagnostic.
    _parse(context, "X :: (a and b) + (c ** 2)", &parsed);
    const code_t codes[] = {code_t::e0313, code_t::e0314};
    PYCO_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2 && diagnostics::diagnostic(&parsed.diagnostics, 0).code == codes[0] && diagnostics::diagnostic(&parsed.diagnostics, 1).code == codes[1]);
    _destroy(&parsed);
}

// ---- nesting ------------------------------------------------------------------------------------------------------

// `X :: ` and then `prefix` `count` times, `middle`, and `suffix` `count` times, in `out`.
static uint32_t _nested(char *out, uint32_t size, const char *prefix, uint32_t count, const char *middle, const char *suffix)
{
    uint32_t length = 0;
    const char *start = "X :: ";
    uint32_t prefix_length = static_cast<uint32_t>(strlen(prefix));
    uint32_t suffix_length = static_cast<uint32_t>(strlen(suffix));
    uint32_t needed = 5 + count * (prefix_length + suffix_length) + static_cast<uint32_t>(strlen(middle));
    if (needed + 1 > size)
    {
        return 0;
    }
    memcpy(out, start, 5);
    length = 5;
    for (uint32_t index = 0; index < count; index++, length += prefix_length)
    {
        memcpy(out + length, prefix, prefix_length);
    }
    memcpy(out + length, middle, strlen(middle));
    length += static_cast<uint32_t>(strlen(middle));
    for (uint32_t index = 0; index < count; index++, length += suffix_length)
    {
        memcpy(out + length, suffix, suffix_length);
    }
    out[length] = 0;
    return length;
}

// The one diagnostic of `text`, E9907 at `column`, or none when `column` is 0.
static bool _nesting_is(test::context_t *context, const char *text, uint32_t column)
{
    _parsed_t parsed = {};
    _parse(context, text, &parsed);
    bool right = parsed.parsed;
    if (column == 0)
    {
        right = right && diagnostics::count(&parsed.diagnostics) == 0;
    }
    else
    {
        right = right && diagnostics::count(&parsed.diagnostics) == 1;
        if (right)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&parsed.diagnostics, 0);
            right = shown.code == code_t::e9907 && source::position(&parsed.registry, shown.range.start).column == column;
        }
    }
    _destroy(&parsed);
    return right;
}

void parser_bounds_nesting_but_not_flat_code(test::context_t *context)
{
    // grammar.md's Nesting (R11): a constant's expression is at level 1, and each bracket or prefix opens one more, so
    // 255 parentheses around `1` fit, 256 put `1` at level 257, and with 257 the 257th `(` is there. The tags agree
    // with grammar.md's example, at the 257th `(`.
    static char text[8192];
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "(", 255, "1", ")"));
    PYCO_CHECK(context, _nesting_is(context, text, 0));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "(", 256, "1", ")"));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 256));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "(", 257, "1", ")"));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 256));
    // Every bracket and prefix counts: calls, literals, unary operators, `await`, types, `??` as two.
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "f(", 256, "1", ")"));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 512));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "[", 256, "1", "]"));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 256));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "- ", 255, "1", ""));
    PYCO_CHECK(context, _nesting_is(context, text, 0));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "await ", 256, "x", ""));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 256 * 6));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "[]", 255, "int", ""));
    PYCO_CHECK(context, _nesting_is(context, text, 0));
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "?", 256, "int", ""));
    PYCO_CHECK(context, _nesting_is(context, text, 6 + 256));
    // An operator adds no level, so flat code of any length is one level: a 10,000-term sum, a 10,000-member chain
    // and 2,000 `else if`s.
    static char flat[65536];
    PYCO_REQUIRE(context, _nested(flat, sizeof(flat), "1 + ", 10000, "1", ""));
    PYCO_CHECK(context, _nesting_is(context, flat, 0));
    PYCO_REQUIRE(context, _nested(flat, sizeof(flat), "", 0, "a", ""));
    uint32_t length = 6;
    for (uint32_t member = 0; member < 10000; member++, length += 2)
    {
        memcpy(flat + length, ".b", 2);
    }
    flat[length] = 0;
    PYCO_CHECK(context, _nesting_is(context, flat, 0));
    PYCO_REQUIRE(context, _nested(flat, sizeof(flat), "if c then 1 else ", 2000, "2", ""));
    PYCO_CHECK(context, _nesting_is(context, flat, 0));
    // The operators that join operands at one level don't count either, even mixed with what does: 200 levels of
    // `a + (b * (...))`.
    PYCO_REQUIRE(context, _nested(text, sizeof(text), "a + (b * ", 200, "1", ")"));
    PYCO_CHECK(context, _nesting_is(context, text, 0));
}

// ---- the stack the parser leaves (R4) ---------------------------------------------------------------------------

struct _stack_run_t
{
    const char *source;
    const allocator_t *allocator;
    bool parsed;
    uint32_t diagnostics;
};

static void *_parse_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    _parsed_t parsed = {};
    _parse(run->allocator, core::text(run->source), &parsed);
    run->parsed = parsed.parsed;
    run->diagnostics = diagnostics::count(&parsed.diagnostics);
    _destroy(&parsed);
    return nullptr;
}

// How many bytes of stack parsing `source` takes: it runs on a thread whose stack is painted first, and what the
// parse wrote over is what it used. Grows downward, as every platform Pyco runs on does.
static size_t _stack_used(test::context_t *context, const char *source, uint32_t *diagnostics_count)
{
    const size_t size = 16u << 20;
    const size_t page = 16384;
    unsigned char *stack = static_cast<unsigned char *>(aligned_alloc(page, size));
    if (!stack)
    {
        return 0;
    }
    memset(stack, 0xA5, size);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, stack, size);
    _stack_run_t run = {.source = source, .allocator = context->allocator, .parsed = false, .diagnostics = 0};
    pthread_t thread;
    size_t used = 0;
    if (pthread_create(&thread, &attributes, _parse_on_its_own_stack, &run) == 0)
    {
        pthread_join(thread, nullptr);
        size_t untouched = 0;
        while (untouched < size && stack[untouched] == 0xA5)
        {
            untouched++;
        }
        used = run.parsed ? size - untouched : 0;
    }
    pthread_attr_destroy(&attributes);
    free(stack);
    *diagnostics_count = run.diagnostics;
    return used;
}

void parser_stack_at_the_nesting_limit(test::context_t *context)
{
    // The parser's deepest inputs, each at the limit: brackets, calls, prefixes, types, and the worst a level can
    // take, every tier of 03's order before the next bracket. The most any of them used is printed, for the stage to
    // record (R4), and bounded by 512 KiB, a secondary thread's default stack on macOS, in every build, sanitizers
    // included: a parse must fit the stack a host gives a thread without asking for more.
    static char text[16384];
    struct shape_t
    {
        const char *prefix;
        const char *middle;
        const char *suffix;
        uint32_t count;
    };
    const shape_t shapes[] = {
        {"(", "1", ")", 255},
        {"f(", "1", ")", 255},
        {"[", "1", "]", 255},
        {"- ", "1", "", 255},
        {"[]", "int", "", 255},
        {"a || b && c == d ?? e + f * -(", "1", ")", 127},
        {"a | b ^ c & d << e + f * (", "1", ")", 255},
        {"if a then (", "1", ") else 2", 255},
        {"g[h[", "int", "]]", 127},
        {"(", "1", ")", 300},
    };
    size_t most = 0;
    const char *deepest = "";
    for (const shape_t &shape : shapes)
    {
        PYCO_REQUIRE(context, _nested(text, sizeof(text), shape.prefix, shape.count, shape.middle, shape.suffix));
        uint32_t reported = 0;
        size_t used = _stack_used(context, text, &reported);
        PYCO_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = shape.prefix;
        }
    }
    printf("pyco-syntax-tests: the parser's stack at the nesting limit is at most %zu bytes, for `%s`\n", most, deepest);
    PYCO_CHECK(context, most < (512u << 10));
}

// ---- refusal ------------------------------------------------------------------------------------------------------

// Whether two trees hold the same nodes and the same child lists, byte for byte.
static bool _same_tree(const syntax::tree_t *tree, const syntax::tree_t *other)
{
    if (tree->nodes.count != other->nodes.count || tree->extra.count != other->extra.count)
    {
        return false;
    }
    bool nodes = tree->nodes.count == 0 || memcmp(tree->nodes.data, other->nodes.data, tree->nodes.count * sizeof(syntax::node_t)) == 0;
    return nodes && (tree->extra.count == 0 || memcmp(tree->extra.data, other->extra.data, tree->extra.count * sizeof(uint32_t)) == 0);
}

void parser_refusal_is_reported(test::context_t *context)
{
    // Under a refusal sweep, parse either succeeds with the same tree or says it was refused, and leaks nothing. The
    // diagnostics list shares the allocator: when it is the one refused, the tree is whole and the list says it is
    // out of memory. The sweep goes on until both are whole.
    const char *source = "X :: [a.b(c)[0] + 2 * d, \"e {f:3}\", point { .x = 1 } ?? g]\nY :: ready && armed || forced\nZ :: a or b and c";
    _parsed_t reference = {};
    _parse(context, source, &reference);
    PYCO_REQUIRE(context, reference.parsed);
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 400; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        _parsed_t parsed = {};
        _parse(core::allocator_of(&tracking), core::text(source), &parsed);
        bool whole = parsed.parsed && !diagnostics::out_of_memory(&parsed.diagnostics);
        if (parsed.parsed)
        {
            bool listed = diagnostics::count(&parsed.diagnostics) == diagnostics::count(&reference.diagnostics);
            clean = clean && _same_tree(&parsed.tree, &reference.tree) && (listed || diagnostics::out_of_memory(&parsed.diagnostics));
        }
        _destroy(&parsed);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (whole)
        {
            break;
        }
    }
    PYCO_CHECK(context, clean && fail_at > 10 && fail_at < 400);
    _destroy(&reference);
}

// ---- fuzz smoke ---------------------------------------------------------------------------------------------------

void parser_survives_random_expressions(test::context_t *context)
{
    // Definitions of random tokens, drawn from what the expression grammar turns on: every one must end in a tree
    // whose ranges hold, with no crash, no hang and no assert, whatever the nesting.
    static const char *const PIECES[] = {
        "a",
        "b",
        "1",
        "2.5",
        "\"s\"",
        "\"x {a} y {b:3} z\"",
        "'c'",
        "true",
        "none",
        "this",
        "_",
        ".c",
        "(",
        ")",
        "[",
        "]",
        "{",
        "}",
        ",",
        ":",
        ".",
        "?.",
        "??",
        "?",
        "+",
        "-",
        "*",
        "/",
        "%",
        "**",
        "&",
        "|",
        "^",
        "~",
        "<<",
        ">>",
        "!",
        "&&",
        "||",
        "==",
        "!=",
        "<",
        ">=",
        "..<",
        "..=",
        "..",
        "=",
        "&mutable ",
        "if ",
        " then ",
        " else ",
        "await ",
        "async ",
        "function",
        "and",
        "or",
        "not ",
        "int",
        "[]",
        "\n",
        "\n    ",
        " ",
        "::",
        "X :: ",
    };
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 3000);
    char text[1024];
    bool sound = true;
    for (uint32_t step = 0; step < count && sound; step++)
    {
        uint32_t length = 0;
        memcpy(text, "X :: ", 5);
        length = 5;
        uint32_t pieces = test::below(&random, 60);
        for (uint32_t piece = 0; piece < pieces; piece++)
        {
            const char *chosen = PIECES[test::below(&random, PYCO_COUNT_OF(PIECES))];
            uint32_t size = static_cast<uint32_t>(strlen(chosen));
            if (length + size + 1 >= sizeof(text))
            {
                break;
            }
            memcpy(text + length, chosen, size);
            length += size;
        }
        text[length] = 0;
        _parsed_t parsed = {};
        _parse(context->allocator, {.data = text, .length = length}, &parsed);
        sound = parsed.parsed;
        const syntax::tree_t *tree = &parsed.tree;
        for (uint32_t node = 0; node < tree->nodes.count && sound; node++)
        {
            const syntax::node_t &shown = tree->nodes.data[node];
            sound = shown.first_token <= shown.last_token && shown.last_token < tree->tokens.tokens.count;
        }
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        sound = sound && syntax::dump(tree, &parsed.registry, &out);
        core::destroy(&out);
        if (!sound)
        {
            printf("the parser failed on: %s\n", text);
        }
        _destroy(&parsed);
    }
    PYCO_CHECK(context, sound);
}
