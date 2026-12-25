// tests/syntax/parser_tests.cpp - the parser's cases (pyco-script/src/syntax/parser.cpp), listed in run_tests.cpp's
// table: the tree of every construct as its dump and the invariants a tree keeps, each syntax diagnostic the parser
// owns with its fix, recovery, the nesting bound and the stack it leaves (plans/003 02 R4), refusal, and a fuzz smoke.

#include "cases.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;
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
  (definition 1:1-1:7
    (name X 1:1-1:2)
    (integer 1 1:6-1:7)))
)dump"},
    {"X :: [1, 2.5, \"three\", 'c', true, none, this]", R"dump((module 1:1-1:46
  (definition 1:1-1:46
    (name X 1:1-1:2)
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
  (definition 1:1-1:23
    (name X 1:1-1:2)
    (map 1:6-1:23
      (entry 1:7-1:13
        (string "a" 1:7-1:10)
        (integer 1 1:12-1:13))
      (entry 1:15-1:21
        (string "b" 1:15-1:18)
        (integer 2 1:20-1:21)))))
)dump"},
    {"X :: \"hp {hp:3} of {maximum}\"", R"dump((module 1:1-1:30
  (definition 1:1-1:30
    (name X 1:1-1:2)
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
  (definition 1:1-1:32
    (name X 1:1-1:2)
    (struct_literal 1:6-1:32
      (name point 1:6-1:11)
      (field x 1:14-1:20
        (integer 1 1:19-1:20))
      (field y 1:22-1:30
        (parenthesized 1:27-1:30
          (integer 2 1:28-1:29))))))
)dump"},
    {"X :: [[]int{}, [4]float{}, [string: int]{}, ?int{}, async[(int, bool)]{}]", R"dump((module 1:1-1:74
  (definition 1:1-1:74
    (name X 1:1-1:2)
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
  (definition 1:1-1:23
    (name X 1:1-1:2)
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
  (definition 1:1-1:38
    (name X 1:1-1:2)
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
  (definition 1:1-1:22
    (name X 1:1-1:2)
    (and 1:6-1:22
      (comparison == 1:6-1:12
        (name a 1:6-1:7)
        (name b 1:11-1:12))
      && (comparison != 1:16-1:22
        (name c 1:16-1:17)
        (name d 1:21-1:22)))))
)dump"},
    {"X :: a || b || c", R"dump((module 1:1-1:17
  (definition 1:1-1:17
    (name X 1:1-1:2)
    (or 1:6-1:17
      (name a 1:6-1:7)
      || (name b 1:11-1:12)
      || (name c 1:16-1:17))))
)dump"},
    {"X :: a ?? b ?? c", R"dump((module 1:1-1:17
  (definition 1:1-1:17
    (name X 1:1-1:2)
    (fallback 1:6-1:17
      (name a 1:6-1:7)
      ?? (name b 1:11-1:12)
      ?? (name c 1:16-1:17))))
)dump"},
    {"X :: -a * !b + ~c", R"dump((module 1:1-1:18
  (definition 1:1-1:18
    (name X 1:1-1:2)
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
  (definition 1:1-1:19
    (name X 1:1-1:2)
    (product 1:6-1:19
      (await 1:6-1:15
        (name job 1:12-1:15))
      * (integer 2 1:18-1:19))))
)dump"},
    {"X :: if a then 1 else if b then 2 else 3", R"dump((module 1:1-1:41
  (definition 1:1-1:41
    (name X 1:1-1:2)
    (ternary 1:6-1:41
      if (name a 1:9-1:10)
      then (integer 1 1:16-1:17)
      if (name b 1:26-1:27)
      then (integer 2 1:33-1:34)
      else (integer 3 1:40-1:41))))
)dump"},
    {"X :: async run(1)", R"dump((module 1:1-1:18
  (definition 1:1-1:18
    (name X 1:1-1:2)
    (async 1:6-1:18
      (postfix 1:12-1:18
        (name run 1:12-1:15)
        (arguments 1:15-1:18
          (integer 1 1:16-1:17))))))
)dump"},
    {"X :: count ?? 0 + 1 > limit", R"dump((module 1:1-1:28
  (definition 1:1-1:28
    (name X 1:1-1:2)
    (comparison > 1:6-1:28
      (fallback 1:6-1:20
        (name count 1:6-1:11)
        ?? (sum 1:15-1:20
          (integer 0 1:15-1:16)
          + (integer 1 1:19-1:20)))
      (name limit 1:23-1:28))))
)dump"},
    {"X :: flags & MASK == 0", R"dump((module 1:1-1:23
  (definition 1:1-1:23
    (name X 1:1-1:2)
    (comparison == 1:6-1:23
      (bit_and 1:6-1:18
        (name flags 1:6-1:11)
        & (name MASK 1:14-1:18))
      (integer 0 1:22-1:23))))
)dump"},
    {"X :: a.b(c, &mutable d)[0].e?.f", R"dump((module 1:1-1:32
  (definition 1:1-1:32
    (name X 1:1-1:2)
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
  (definition 1:1-1:21
    (name X 1:1-1:2)
    (postfix 1:6-1:21
      (name values 1:6-1:12)
      (slice ..= 1:12-1:21
        (integer 1 1:13-1:14)
        (integer 2 1:19-1:20)))))
)dump"},
    {"X :: parse_int[int](text)", R"dump((module 1:1-1:26
  (definition 1:1-1:26
    (name X 1:1-1:2)
    (postfix 1:6-1:26
      (name parse_int 1:6-1:15)
      (bracket 1:15-1:20
        (name int 1:16-1:19))
      (arguments 1:20-1:26
        (name text 1:21-1:25)))))
)dump"},
    {"X :: outcome[int].done(3)", R"dump((module 1:1-1:26
  (definition 1:1-1:26
    (name X 1:1-1:2)
    (postfix 1:6-1:26
      (name outcome 1:6-1:13)
      (bracket 1:13-1:18
        (name int 1:14-1:17))
      (selector .done 1:18-1:23)
      (arguments 1:23-1:26
        (integer 3 1:24-1:25)))))
)dump"},
    {"X :: shapes.rectangle { .width = 2 }.area()", R"dump((module 1:1-1:44
  (definition 1:1-1:44
    (name X 1:1-1:2)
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
  (definition 1:1-1:24
    (name X 1:1-1:2)
    (postfix 1:6-1:24
      (name optional 1:6-1:14)
      (bracket 1:14-1:19
        (name int 1:15-1:18))
      (selector .none 1:19-1:24))))
)dump"},
    {"T :: [4][]int", R"dump((module 1:1-1:14
  (definition 1:1-1:14
    (name T 1:1-1:2)
    (fixed_array_type 1:6-1:14
      (integer 4 1:7-1:8)
      (array_type 1:9-1:14
        (name int 1:11-1:14)))))
)dump"},
    {"T :: [string: ?int]", R"dump((module 1:1-1:20
  (definition 1:1-1:20
    (name T 1:1-1:2)
    (map 1:6-1:20
      (entry 1:7-1:19
        (name string 1:7-1:13)
        (optional_type 1:15-1:19
          (name int 1:16-1:19))))))
)dump"},
    {"T :: ??int", R"dump((module 1:1-1:11
  (definition 1:1-1:11
    (name T 1:1-1:2)
    (optional_type 1:6-1:11
      (optional_type 1:6-1:11
        (name int 1:8-1:11)))))
)dump"},
    {"T :: stack[test.object]", R"dump((module 1:1-1:24
  (definition 1:1-1:24
    (name T 1:1-1:2)
    (postfix 1:6-1:24
      (name stack 1:6-1:11)
      (bracket 1:11-1:24
        (postfix 1:12-1:23
          (name test 1:12-1:16)
          (selector .object 1:16-1:23))))))
)dump"},
    {"T :: apply[function(&int, &mutable float) (bool, int)]", R"dump((module 1:1-1:55
  (definition 1:1-1:55
    (name T 1:1-1:2)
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
  (distinct 1:1-1:20
    (name T 1:1-1:2)
    (name float 1:15-1:20)))
)dump"},
    {"X :: _", R"dump((module 1:1-1:7
  (definition 1:1-1:7
    (name X 1:1-1:2)
    (blank _ 1:6-1:7)))
)dump"},
    {"X :: .circle(1.0)", R"dump((module 1:1-1:18
  (definition 1:1-1:18
    (name X 1:1-1:2)
    (postfix 1:6-1:18
      (implicit_case .circle 1:6-1:13)
      (arguments 1:13-1:18
        (float 1.0 1:14-1:17)))))
)dump"},
    {"X :: []", R"dump((module 1:1-1:8
  (definition 1:1-1:8
    (name X 1:1-1:2)
    (array 1:6-1:8)))
)dump"},
    {"X :: []int", R"dump((module 1:1-1:11
  (definition 1:1-1:11
    (name X 1:1-1:2)
    (array_type 1:6-1:11
      (name int 1:8-1:11))))
)dump"},
    {"X :: f(&x)", R"dump((module 1:1-1:11
  (definition 1:1-1:11
    (name X 1:1-1:2)
    (postfix 1:6-1:11
      (name f 1:6-1:7)
      (arguments 1:7-1:11
        (reference_argument 1:8-1:10
          (name x 1:9-1:10))))))
)dump"},
    {"X :: point { x = 1, 2 }", R"dump((module 1:1-1:24
  (definition 1:1-1:24
    (name X 1:1-1:2)
    (struct_literal 1:6-1:24
      (name point 1:6-1:11)
      (undotted_field x 1:14-1:19
        (integer 1 1:18-1:19))
      (unnamed_field 1:21-1:22
        (integer 2 1:21-1:22)))))
)dump"},
    {"LIMIT :: int64 = 5", R"dump((module 1:1-1:19
  (typed_definition 1:1-1:19
    (name LIMIT 1:1-1:6)
    (name int64 1:10-1:15)
    (integer 5 1:18-1:19)))
)dump"},
    {"X :: distinct 0.5", R"dump((module 1:1-1:18
  (distinct 1:1-1:18
    (name X 1:1-1:2)
    (float 0.5 1:15-1:18)))
)dump"},
    {"X :: g[async function()]", R"dump((module 1:1-1:25
  (definition 1:1-1:25
    (name X 1:1-1:2)
    (postfix 1:6-1:25
      (name g 1:6-1:7)
      (bracket 1:7-1:25
        (function_type async 1:8-1:24)))))
)dump"},
    // A result type, `T or E` (08): `?` and `[]` bind tighter, parentheses group, and in a signature `or` belongs to
    // the results, several of them the success as one results node.
    {"T :: ?level or problem", R"dump((module 1:1-1:23
  (definition 1:1-1:23
    (name T 1:1-1:2)
    (result_type 1:6-1:23
      (optional_type 1:6-1:12
        (name level 1:7-1:12))
      (name problem 1:16-1:23))))
)dump"},
    {"T :: [](level or problem)", R"dump((module 1:1-1:26
  (definition 1:1-1:26
    (name T 1:1-1:2)
    (array_type 1:6-1:26
      (result_type 1:9-1:25
        (name level 1:9-1:14)
        (name problem 1:18-1:25)))))
)dump"},
    {"T :: [string: level or problem]", R"dump((module 1:1-1:32
  (definition 1:1-1:32
    (name T 1:1-1:2)
    (map 1:6-1:32
      (entry 1:7-1:31
        (name string 1:7-1:13)
        (result_type 1:15-1:31
          (name level 1:15-1:20)
          (name problem 1:24-1:31))))))
)dump"},
    {"T :: [string: ?(level or problem)]", R"dump((module 1:1-1:35
  (definition 1:1-1:35
    (name T 1:1-1:2)
    (map 1:6-1:35
      (entry 1:7-1:34
        (name string 1:7-1:13)
        (optional_type 1:15-1:34
          (result_type 1:17-1:33
            (name level 1:17-1:22)
            (name problem 1:26-1:33)))))))
)dump"},
    {"T :: function(level or problem) (int, int) or problem", R"dump((module 1:1-1:54
  (definition 1:1-1:54
    (name T 1:1-1:2)
    (function_type 1:6-1:54
      (result_type 1:15-1:31
        (name level 1:15-1:20)
        (name problem 1:24-1:31))
      (results 1:33-1:54
        (result_type 1:33-1:54
          (results 1:33-1:43
            (name int 1:34-1:37)
            (name int 1:39-1:42))
          (name problem 1:47-1:54))))))
)dump"},
    {"T :: async[int or problem]", R"dump((module 1:1-1:27
  (definition 1:1-1:27
    (name T 1:1-1:2)
    (task_type 1:6-1:27
      (results 1:12-1:26
        (result_type 1:12-1:26
          (name int 1:12-1:15)
          (name problem 1:19-1:26))))))
)dump"},
    {"load :: function(path string) level or load_error {\n    return level{}\n}", R"dump((module 1:1-3:2
  (function 1:1-3:2
    (name load 1:1-1:5)
    (parameters 1:17-1:30
      (parameter 1:18-1:29
        (name path 1:18-1:22)
        (name string 1:23-1:29)))
    (results 1:31-1:50
      (result_type 1:31-1:50
        (name level 1:31-1:36)
        (name load_error 1:40-1:50)))
    (block 1:51-3:2
      (return 2:5-2:19
        (struct_literal 2:12-2:19
          (name level 2:12-2:17))))))
)dump"},
    // A call's result called, after a name `fn` and its kin may misspell: `(` begins a type now, but never E0520's.
    {"X :: fn(a)(b)", R"dump((module 1:1-1:14
  (definition 1:1-1:14
    (name X 1:1-1:2)
    (postfix 1:6-1:14
      (name fn 1:6-1:8)
      (arguments 1:8-1:11
        (name a 1:9-1:10))
      (arguments 1:11-1:14
        (name b 1:12-1:13)))))
)dump"},
    // A result type's range is all of it, the parentheses of a side included, which have no node of their own.
    {"T :: function((level or problem) or (left or right)) bool", R"dump((module 1:1-1:58
  (definition 1:1-1:58
    (name T 1:1-1:2)
    (function_type 1:6-1:58
      (result_type 1:15-1:52
        (result_type 1:16-1:32
          (name level 1:16-1:21)
          (name problem 1:25-1:32))
        (result_type 1:38-1:51
          (name left 1:38-1:42)
          (name right 1:46-1:51)))
      (results 1:54-1:58
        (name bool 1:54-1:58)))))
)dump"},
    {"T :: function([string: (level or problem) or (left or right)]) bool", R"dump((module 1:1-1:68
  (definition 1:1-1:68
    (name T 1:1-1:2)
    (function_type 1:6-1:68
      (map_type 1:15-1:62
        (name string 1:16-1:22)
        (result_type 1:24-1:61
          (result_type 1:25-1:41
            (name level 1:25-1:30)
            (name problem 1:34-1:41))
          (result_type 1:47-1:60
            (name left 1:47-1:51)
            (name right 1:55-1:60))))
      (results 1:64-1:68
        (name bool 1:64-1:68)))))
)dump"},
    // Where a type sits inside an expression, `T or E` is one when only a type could be followed by what follows it
    // (grammar.md "Ambiguities"): a bracket's item after an operand, a map key or value, a definition's right side.
    {"X :: [stack[level or problem]{}, make[level or problem, int](), [level or problem: int]{}, [string: level or problem]{}]", R"dump((module 1:1-1:121
  (definition 1:1-1:121
    (name X 1:1-1:2)
    (array 1:6-1:121
      (struct_literal 1:7-1:32
        (postfix 1:7-1:30
          (name stack 1:7-1:12)
          (bracket 1:12-1:30
            (result_type 1:13-1:29
              (name level 1:13-1:18)
              (name problem 1:22-1:29)))))
      (postfix 1:34-1:63
        (name make 1:34-1:38)
        (bracket 1:38-1:61
          (result_type 1:39-1:55
            (name level 1:39-1:44)
            (name problem 1:48-1:55))
          (name int 1:57-1:60))
        (arguments 1:61-1:63))
      (struct_literal 1:65-1:90
        (map_type 1:65-1:88
          (result_type 1:66-1:82
            (name level 1:66-1:71)
            (name problem 1:75-1:82))
          (name int 1:84-1:87)))
      (struct_literal 1:92-1:120
        (map_type 1:92-1:118
          (name string 1:93-1:99)
          (result_type 1:101-1:117
            (name level 1:101-1:106)
            (name problem 1:110-1:117)))))))
)dump"},
    // `function` with no block after its signature begins a function type, after `::` and at an operand (R8).
    {"T :: function(int, int) bool", R"dump((module 1:1-1:29
  (definition 1:1-1:29
    (name T 1:1-1:2)
    (function_type 1:6-1:29
      (name int 1:15-1:18)
      (name int 1:20-1:23)
      (results 1:25-1:29
        (name bool 1:25-1:29)))))
)dump"},
    {"X :: [[string: function(int) int]{}, stack[function(int) int]{}]", R"dump((module 1:1-1:65
  (definition 1:1-1:65
    (name X 1:1-1:2)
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
    // 003-02-2: the module's imports, `export`, and annotations before a definition (17, 19).
    {"import geometry\nimport physics.queries as hits\nimport geometry { point, distance }", R"dump((module 1:1-3:36
  (import 1:1-1:16
    (module_path 1:8-1:16
      (name geometry 1:8-1:16)))
  (import 2:1-2:31
    (module_path 2:8-2:23
      (name physics 2:8-2:15)
      (name queries 2:16-2:23))
    (name hits 2:27-2:31))
  (import 3:1-3:36
    (module_path 3:8-3:16
      (name geometry 3:8-3:16))
    (import_names 3:17-3:36
      (name point 3:19-3:24)
      (name distance 3:26-3:34))))
)dump"},
    {"export LIMIT :: 3", R"dump((module 1:1-1:18
  (definition export 1:1-1:18
    (name LIMIT 1:8-1:13)
    (integer 3 1:17-1:18)))
)dump"},
    {"@test_note(text = \"shown\")\n@test_range(0.0, 20.0) @test_note\nX :: 1", R"dump((module 1:1-3:7
  (definition 1:1-3:7
    (annotation 1:1-1:27
      (name test_note 1:2-1:11)
      (named text 1:12-1:26
        (string "shown" 1:19-1:26)))
    (annotation 2:1-2:23
      (name test_range 2:2-2:12)
      (float 0.0 2:13-2:16)
      (float 20.0 2:18-2:22))
    (annotation 2:24-2:34
      (name test_note 2:25-2:34))
    (name X 3:1-3:2)
    (integer 1 3:6-3:7)))
)dump"},
    // Functions, generic and async, and methods (05, 06, 14, 23).
    {"add :: function(first int, &second int, &mutable third []int) int {\n    return first + second\n}", R"dump((module 1:1-3:2
  (function 1:1-3:2
    (name add 1:1-1:4)
    (parameters 1:16-1:62
      (parameter 1:17-1:26
        (name first 1:17-1:22)
        (name int 1:23-1:26))
      (parameter & 1:28-1:39
        (name second 1:29-1:35)
        (name int 1:36-1:39))
      (parameter &mutable 1:41-1:61
        (name third 1:50-1:55)
        (array_type 1:56-1:61
          (name int 1:58-1:61))))
    (results 1:63-1:66
      (name int 1:63-1:66))
    (block 1:67-3:2
      (return 2:5-2:26
        (sum 2:12-2:26
          (name first 2:12-2:17)
          + (name second 2:20-2:26))))))
)dump"},
    {"identity :: function[T: ordered + io.writer, U](value T) (T, U) {\n}", R"dump((module 1:1-2:2
  (function 1:1-2:2
    (name identity 1:1-1:9)
    (type_parameters 1:21-1:48
      (type_parameter 1:22-1:44
        (name T 1:22-1:23)
        (name ordered 1:25-1:32)
        (postfix 1:35-1:44
          (name io 1:35-1:37)
          (selector .writer 1:37-1:44)))
      (type_parameter 1:46-1:47
        (name U 1:46-1:47)))
    (parameters 1:48-1:57
      (parameter 1:49-1:56
        (name value 1:49-1:54)
        (name T 1:55-1:56)))
    (results 1:58-1:64
      (name T 1:59-1:60)
      (name U 1:62-1:63))
    (block 1:65-2:2)))
)dump"},
    {"pause :: async function() {\n}", R"dump((module 1:1-2:2
  (function async 1:1-2:2
    (name pause 1:1-1:6)
    (parameters 1:24-1:26)
    (block 1:27-2:2)))
)dump"},
    {"counter.next :: mutable async function() int {\n    return 1\n}", R"dump((module 1:1-3:2
  (method mutable async 1:1-3:2
    (name counter 1:1-1:8)
    (name next 1:9-1:13)
    (parameters 1:39-1:41)
    (results 1:42-1:45
      (name int 1:42-1:45))
    (block 1:46-3:2
      (return 2:5-2:13
        (integer 1 2:12-2:13)))))
)dump"},
    {"stack[T].push :: function(value T) {\n}", R"dump((module 1:1-2:2
  (method 1:1-2:2
    (name stack 1:1-1:6)
    (type_parameters 1:6-1:9
      (type_parameter 1:7-1:8
        (name T 1:7-1:8)))
    (name push 1:10-1:14)
    (parameters 1:26-1:35
      (parameter 1:27-1:34
        (name value 1:27-1:32)
        (name T 1:33-1:34)))
    (block 1:36-2:2)))
)dump"},
    // Structs, enums and interfaces (06, 07, 13); `side float` keeps its node for E1303, the checker's.
    {"player :: struct {\n    @test_note name string = \"nobody\",\n    health int,\n}", R"dump((module 1:1-4:2
  (struct 1:1-4:2
    (name player 1:1-1:7)
    (struct_field 2:5-2:38
      (annotation 2:5-2:15
        (name test_note 2:6-2:15))
      (name name 2:16-2:20)
      (name string 2:21-2:27)
      (string "nobody" 2:30-2:38))
    (struct_field 3:5-3:15
      (name health 3:5-3:11)
      (name int 3:12-3:15))))
)dump"},
    {"pair[K, V] :: struct { key K, value V }", R"dump((module 1:1-1:40
  (struct 1:1-1:40
    (name pair 1:1-1:5)
    (type_parameters 1:5-1:11
      (type_parameter 1:6-1:7
        (name K 1:6-1:7))
      (type_parameter 1:9-1:10
        (name V 1:9-1:10)))
    (struct_field 1:24-1:29
      (name key 1:24-1:27)
      (name K 1:28-1:29))
    (struct_field 1:31-1:38
      (name value 1:31-1:36)
      (name V 1:37-1:38))))
)dump"},
    {"shape :: enum { circle(radius float), rectangle(width float, height float), empty }", R"dump((module 1:1-1:84
  (enum 1:1-1:84
    (name shape 1:1-1:6)
    (case 1:17-1:37
      (name circle 1:17-1:23)
      (payload_field 1:24-1:36
        (name radius 1:24-1:30)
        (name float 1:31-1:36)))
    (case 1:39-1:75
      (name rectangle 1:39-1:48)
      (payload_field 1:49-1:60
        (name width 1:49-1:54)
        (name float 1:55-1:60))
      (payload_field 1:62-1:74
        (name height 1:62-1:68)
        (name float 1:69-1:74)))
    (case 1:77-1:82
      (name empty 1:77-1:82))))
)dump"},
    {"priority :: enum uint8 { low = 1, high = 3 }", R"dump((module 1:1-1:45
  (enum 1:1-1:45
    (name priority 1:1-1:9)
    (name uint8 1:18-1:23)
    (case 1:26-1:33
      (name low 1:26-1:29)
      (integer 1 1:32-1:33))
    (case 1:35-1:43
      (name high 1:35-1:39)
      (integer 3 1:42-1:43))))
)dump"},
    {"shape :: interface {\n    area :: function() float,\n    grow :: mutable function(factor float),\n    side float,\n}", R"dump((module 1:1-5:2
  (interface 1:1-5:2
    (name shape 1:1-1:6)
    (member 2:5-2:29
      (name area 2:5-2:9)
      (parameters 2:21-2:23)
      (results 2:24-2:29
        (name float 2:24-2:29)))
    (member mutable 3:5-3:43
      (name grow 3:5-3:9)
      (parameters 3:29-3:43
        (parameter 3:30-3:42
          (name factor 3:30-3:36)
          (name float 3:37-3:42))))
    (interface_field 4:5-4:15
      (name side 4:5-4:9)
      (name float 4:10-4:15))))
)dump"},
    // Statements (02, 04): `x: int = 5` keeps its node for E0205, and `LIMIT :: 4` is a local constant.
    {"main :: function() {\n    a, _ := 1, 2\n    x: int = 5\n    first, second = second, first\n    total <<= 1\n    count++\n    lives--\n    _ = roll()\n    call()\n    LIMIT :: 4\n}", R"dump((module 1:1-11:2
  (function 1:1-11:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-11:2
      (declaration 2:5-2:17
        (bindings 2:5-2:9
          (name a 2:5-2:6)
          (blank _ 2:8-2:9))
        (expressions 2:13-2:17
          (integer 1 2:13-2:14)
          (integer 2 2:16-2:17)))
      (typed_declaration 3:5-3:15
        (name x 3:5-3:6)
        (name int 3:8-3:11)
        (integer 5 3:14-3:15))
      (assignment 4:5-4:34
        (targets 4:5-4:18
          (name first 4:5-4:10)
          (name second 4:12-4:18))
        (expressions 4:21-4:34
          (name second 4:21-4:27)
          (name first 4:29-4:34)))
      (compound_assignment <<= 5:5-5:16
        (name total 5:5-5:10)
        (integer 1 5:15-5:16))
      (increment ++ 6:5-6:12
        (name count 6:5-6:10))
      (increment -- 7:5-7:12
        (name lives 7:5-7:10))
      (assignment 8:5-8:15
        (targets 8:5-8:6
          (blank _ 8:5-8:6))
        (expressions 8:9-8:15
          (postfix 8:9-8:15
            (name roll 8:9-8:13)
            (arguments 8:13-8:15))))
      (expression 9:5-9:11
        (postfix 9:5-9:11
          (name call 9:5-9:9)
          (arguments 9:9-9:11)))
      (definition 10:5-10:15
        (name LIMIT 10:5-10:10)
        (integer 4 10:14-10:15)))))
)dump"},
    // An increment ends at its line's end, so a block statement on the next line is a statement of its own, not E0415
    // (01, 04, AQ371: the `{` was tested before the line break).
    {"main :: function() {\n    count++\n    {\n        count--\n    }\n}", R"dump((module 1:1-6:2
  (function 1:1-6:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-6:2
      (increment ++ 2:5-2:12
        (name count 2:5-2:10))
      (block 3:5-5:6
        (increment -- 4:9-4:16
          (name count 4:9-4:14))))))
)dump"},
    {"main :: function() int {\n    if a { } else if value := find() { } else { }\n    while { break }\n    outer: while ready { continue outer }\n    for index, &mutable item in items { }\n    for value in 0 ..< 10 by 2 { }\n    for _ in 1 ..= 3 { }\n    defer { }\n    { }\n    emit test.happened(3)\n    return 1, 2\n}", R"dump((module 1:1-12:2
  (function 1:1-12:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (results 1:20-1:23
      (name int 1:20-1:23))
    (block 1:24-12:2
      (if 2:5-2:50
        (name a 2:8-2:9)
        (block 2:10-2:13)
        (binding 2:22-2:37
          (bindings 2:22-2:27
            (name value 2:22-2:27))
          (postfix 2:31-2:37
            (name find 2:31-2:35)
            (arguments 2:35-2:37)))
        (block 2:38-2:41)
        (block 2:47-2:50))
      (while 3:5-3:20
        (block 3:11-3:20
          (break 3:13-3:18)))
      (while 4:5-4:42
        (label outer 4:5-4:11)
        (name ready 4:18-4:23)
        (block 4:24-4:42
          (continue 4:26-4:40
            (name outer 4:35-4:40))))
      (for &mutable 5:5-5:42
        (bindings 5:9-5:29
          (name index 5:9-5:14)
          (name item 5:25-5:29))
        (name items 5:33-5:38)
        (block 5:39-5:42))
      (for 6:5-6:35
        (bindings 6:9-6:14
          (name value 6:9-6:14))
        (range ..< 6:18-6:31
          (integer 0 6:18-6:19)
          (integer 10 6:24-6:26)
          (integer 2 6:30-6:31))
        (block 6:32-6:35))
      (for 7:5-7:25
        (bindings 7:9-7:10
          (blank _ 7:9-7:10))
        (range ..= 7:14-7:21
          (integer 1 7:14-7:15)
          (integer 3 7:20-7:21))
        (block 7:22-7:25))
      (defer 8:5-8:14
        (block 8:11-8:14))
      (block 9:5-9:8)
      (expression 10:5-10:26
        (emit 10:5-10:26
          (postfix 10:10-10:26
            (name test 10:10-10:14)
            (selector .happened 10:14-10:23)
            (arguments 10:23-10:26
              (integer 3 10:24-10:25)))))
      (return 11:5-11:16
        (integer 1 11:12-11:13)
        (integer 2 11:15-11:16)))))
)dump"},
    // `match` and its patterns (07): a negative constant begins an arm's line, not an operator.
    {"X :: match value {\n    .circle(radius, _) => radius\n    .empty => 0.0\n    -1 => 1\n    'a' ..= 'z' => 2\n    \"word\" => total += 1\n    true => {\n    }\n    _ => 5\n}", R"dump((module 1:1-10:2
  (definition 1:1-10:2
    (name X 1:1-1:2)
    (match 1:6-10:2
      (name value 1:12-1:17)
      (arm 2:5-2:33
        (case_pattern .circle 2:5-2:23
          (name radius 2:13-2:19)
          (blank _ 2:21-2:22))
        (expression 2:27-2:33
          (name radius 2:27-2:33)))
      (arm 3:5-3:18
        (case_pattern .empty 3:5-3:11)
        (expression 3:15-3:18
          (float 0.0 3:15-3:18)))
      (arm 4:5-4:12
        (unary - 4:5-4:7
          (integer 1 4:6-4:7))
        (expression 4:11-4:12
          (integer 1 4:11-4:12)))
      (arm 5:5-5:21
        (range_pattern ..= 5:5-5:16
          (character 'a' 5:5-5:8)
          (character 'z' 5:13-5:16))
        (expression 5:20-5:21
          (integer 2 5:20-5:21)))
      (arm 6:5-6:25
        (string "word" 6:5-6:11)
        (compound_assignment += 6:15-6:25
          (name total 6:15-6:20)
          (integer 1 6:24-6:25)))
      (arm 7:5-8:6
        (boolean true 7:5-7:9)
        (block 7:13-8:6))
      (arm 9:5-9:11
        (blank _ 9:5-9:6)
        (expression 9:10-9:11
          (integer 5 9:10-9:11))))))
)dump"},
    // Several names in an `else` guard and an `if :=`, one for each value of a result's success (08).
    {"main :: function() {\n    shape, count := parse(text) else {\n        return\n    }\n    if _, size := parse(text) {\n    }\n}", R"dump((module 1:1-7:2
  (function 1:1-7:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-7:2
      (guard 2:5-4:6
        (declaration 2:5-2:32
          (bindings 2:5-2:17
            (name shape 2:5-2:10)
            (name count 2:12-2:17))
          (expressions 2:21-2:32
            (postfix 2:21-2:32
              (name parse 2:21-2:26)
              (arguments 2:26-2:32
                (name text 2:27-2:31)))))
        (block 2:38-4:6
          (return 3:9-3:15)))
      (if 5:5-6:6
        (binding 5:8-5:30
          (bindings 5:8-5:15
            (blank _ 5:8-5:9)
            (name size 5:11-5:15))
          (postfix 5:19-5:30
            (name parse 5:19-5:24)
            (arguments 5:24-5:30
              (name text 5:25-5:29))))
        (block 5:31-6:6)))))
)dump"},
    // The forms of optionals and results (08) and `is` (07): an `else` guard, `try` binding as a unary operator, `is`
    // taking the fallback and a unary operand on its left, and `fail`.
    {"main :: function() int {\n    found := find(name) else {\n        return 0\n    }\n    value := try parse(text) + 1\n    if event is .key_pressed(code, _) {\n"
     "        fail problem.negative\n    }\n    small := maybe ?? 0 is 1 ..= 3\n    done := !ready is _\n    return value\n}",
     R"dump((module 1:1-12:2
  (function 1:1-12:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (results 1:20-1:23
      (name int 1:20-1:23))
    (block 1:24-12:2
      (guard 2:5-4:6
        (declaration 2:5-2:24
          (bindings 2:5-2:10
            (name found 2:5-2:10))
          (expressions 2:14-2:24
            (postfix 2:14-2:24
              (name find 2:14-2:18)
              (arguments 2:18-2:24
                (name name 2:19-2:23)))))
        (block 2:30-4:6
          (return 3:9-3:17
            (integer 0 3:16-3:17))))
      (declaration 5:5-5:33
        (bindings 5:5-5:10
          (name value 5:5-5:10))
        (expressions 5:14-5:33
          (sum 5:14-5:33
            (try 5:14-5:29
              (postfix 5:18-5:29
                (name parse 5:18-5:23)
                (arguments 5:23-5:29
                  (name text 5:24-5:28))))
            + (integer 1 5:32-5:33))))
      (if 6:5-8:6
        (is 6:8-6:38
          (name event 6:8-6:13)
          (case_pattern .key_pressed 6:17-6:38
            (name code 6:30-6:34)
            (blank _ 6:36-6:37)))
        (block 6:39-8:6
          (fail 7:9-7:30
            (postfix 7:14-7:30
              (name problem 7:14-7:21)
              (selector .negative 7:21-7:30)))))
      (declaration 9:5-9:35
        (bindings 9:5-9:10
          (name small 9:5-9:10))
        (expressions 9:14-9:35
          (is 9:14-9:35
            (fallback 9:14-9:24
              (name maybe 9:14-9:19)
              ?? (integer 0 9:23-9:24))
            (range_pattern ..= 9:28-9:35
              (integer 1 9:28-9:29)
              (integer 3 9:34-9:35)))))
      (declaration 10:5-10:24
        (bindings 10:5-10:9
          (name done 10:5-10:9))
        (expressions 10:13-10:24
          (is 10:13-10:24
            (unary ! 10:13-10:19
              (name ready 10:14-10:19))
            (blank _ 10:23-10:24))))
      (return 11:5-11:17
        (name value 11:12-11:17)))))
)dump"},
    // An inline function (12), and `emit` where a value goes, which E2005 refuses (the checker's).
    {"X :: apply(values, function(value int) int { return value * 2 })", R"dump((module 1:1-1:65
  (definition 1:1-1:65
    (name X 1:1-1:2)
    (postfix 1:6-1:65
      (name apply 1:6-1:11)
      (arguments 1:11-1:65
        (name values 1:12-1:18)
        (inline_function 1:20-1:64
          (parameters 1:28-1:39
            (parameter 1:29-1:38
              (name value 1:29-1:34)
              (name int 1:35-1:38)))
          (results 1:40-1:43
            (name int 1:40-1:43))
          (block 1:44-1:64
            (return 1:46-1:62
              (product 1:53-1:62
                (name value 1:53-1:58)
                * (integer 2 1:61-1:62)))))))))
)dump"},
    {"X :: emit test.happened(1)", R"dump((module 1:1-1:27
  (definition 1:1-1:27
    (name X 1:1-1:2)
    (emit 1:6-1:27
      (postfix 1:11-1:27
        (name test 1:11-1:15)
        (selector .happened 1:15-1:24)
        (arguments 1:24-1:27
          (integer 1 1:25-1:26))))))
)dump"},
    // In a header a `{` opens the body, so `fn(ready)` there is a call of a user's `fn` (R18).
    {"main :: function() {\n    if fn(ready) {\n    }\n}", R"dump((module 1:1-4:2
  (function 1:1-4:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-4:2
      (if 2:5-3:6
        (postfix 2:8-2:17
          (name fn 2:8-2:10)
          (arguments 2:10-2:17
            (name ready 2:11-2:16)))
        (block 2:18-3:6)))))
)dump"},
    // A block's line endings are significant inside the brackets that hold it (01 rule 1).
    {"X :: apply(function() int {\n    total := 1\n    return total\n})", R"dump((module 1:1-4:3
  (definition 1:1-4:3
    (name X 1:1-1:2)
    (postfix 1:6-4:3
      (name apply 1:6-1:11)
      (arguments 1:11-4:3
        (inline_function 1:12-4:2
          (parameters 1:20-1:22)
          (results 1:23-1:26
            (name int 1:23-1:26))
          (block 1:27-4:2
            (declaration 2:5-2:15
              (bindings 2:5-2:10
                (name total 2:5-2:10))
              (expressions 2:14-2:15
                (integer 1 2:14-2:15)))
            (return 3:5-3:17
              (name total 3:12-3:17))))))))
)dump"},
    // A module-level statement and a function in a body keep their nodes for E0213 and E0212, the checker's (R16, R17).
    {"counter := 0", R"dump((module 1:1-1:13
  (declaration 1:1-1:13
    (bindings 1:1-1:8
      (name counter 1:1-1:8))
    (expressions 1:12-1:13
      (integer 0 1:12-1:13))))
)dump"},
    {"main :: function() {\n    helper :: function() int {\n        return 1\n    }\n}", R"dump((module 1:1-5:2
  (function 1:1-5:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-5:2
      (function 2:5-4:6
        (name helper 2:5-2:11)
        (parameters 2:23-2:25)
        (results 2:26-2:29
          (name int 2:26-2:29))
        (block 2:30-4:6
          (return 3:9-3:17
            (integer 1 3:16-3:17)))))))
)dump"},
    // A map type read where an expression could stand is one wherever a type is required (AF4): a map type's key,
    // a bracket of type arguments, a literal's type, a parameter's type. `[[1: 2]: 3]` stays a map literal.
    {"X :: [[string: int]: int]{}", R"dump((module 1:1-1:28
  (definition 1:1-1:28
    (name X 1:1-1:2)
    (struct_literal 1:6-1:28
      (map_type 1:6-1:26
        (map_type 1:7-1:20
          (name string 1:8-1:14)
          (name int 1:16-1:19))
        (name int 1:22-1:25)))))
)dump"},
    {"T :: stack[[string: int], [int: int]]", R"dump((module 1:1-1:38
  (definition 1:1-1:38
    (name T 1:1-1:2)
    (postfix 1:6-1:38
      (name stack 1:6-1:11)
      (bracket 1:11-1:38
        (map_type 1:12-1:25
          (name string 1:13-1:19)
          (name int 1:21-1:24))
        (map_type 1:27-1:37
          (name int 1:28-1:31)
          (name int 1:33-1:36))))))
)dump"},
    {"f :: function(m [[string: int]: int]) {\n}", R"dump((module 1:1-2:2
  (function 1:1-2:2
    (name f 1:1-1:2)
    (parameters 1:14-1:38
      (parameter 1:15-1:37
        (name m 1:15-1:16)
        (map_type 1:17-1:37
          (map_type 1:18-1:31
            (name string 1:19-1:25)
            (name int 1:27-1:30))
          (name int 1:33-1:36))))
    (block 1:39-2:2)))
)dump"},
    {"X :: stack[[string: int]]{}", R"dump((module 1:1-1:28
  (definition 1:1-1:28
    (name X 1:1-1:2)
    (struct_literal 1:6-1:28
      (postfix 1:6-1:26
        (name stack 1:6-1:11)
        (bracket 1:11-1:26
          (map_type 1:12-1:25
            (name string 1:13-1:19)
            (name int 1:21-1:24)))))))
)dump"},
    {"X :: [[1: 2]: 3]", R"dump((module 1:1-1:17
  (definition 1:1-1:17
    (name X 1:1-1:2)
    (map 1:6-1:17
      (entry 1:7-1:16
        (map 1:7-1:13
          (entry 1:8-1:12
            (integer 1 1:8-1:9)
            (integer 2 1:11-1:12)))
        (integer 3 1:15-1:16)))))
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
            test::fail_at(context, __FILE__, __LINE__, golden.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, all);
}

void parser_tree_reads_through_its_layout(test::context_t *context)
{
    // Node 0 is the module; every child index is past it; a definition's name is its child before its right side; a
    // chain's operator is the token before each later operand.
    _parsed_t parsed = {};
    _parse(context, "X :: a + b - c\nY :: f(1, 2)", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0);
    const syntax::tree_t *tree = &parsed.tree;
    PYCO_SCRIPT_REQUIRE(context, syntax::kind(tree->nodes.data[0]) == syntax::node_kind_t::module && syntax::child_count(tree, 0) == 2);
    uint32_t first = syntax::child(tree, 0, 0);
    PYCO_SCRIPT_REQUIRE(context, syntax::child_count(tree, first) == 2 && syntax::kind(tree->nodes.data[syntax::child(tree, first, 0)]) == syntax::node_kind_t::name);
    uint32_t sum = syntax::child(tree, first, 1);
    PYCO_SCRIPT_REQUIRE(context, first != 0 && syntax::kind(tree->nodes.data[sum]) == syntax::node_kind_t::sum && syntax::child_count(tree, sum) == 3);
    const syntax::node_t &third = tree->nodes.data[syntax::child(tree, sum, 2)];
    PYCO_SCRIPT_CHECK(context, syntax::kind(tree->tokens.tokens.data[third.first_token - 1]) == syntax::token_kind_t::minus);
    PYCO_SCRIPT_CHECK(context, _is(source::text(&parsed.registry, syntax::range(tree, sum)), "a + b - c"));
    PYCO_SCRIPT_CHECK(context, syntax::node_kind_count() > 50 && _is(syntax::node_name(syntax::node_kind_t::logic_and), "and"));
    PYCO_SCRIPT_CHECK(context, sizeof(syntax::node_t) == 20);
    _destroy(&parsed);
}

void parser_reads_line_endings_as_01_says(test::context_t *context)
{
    // Inside brackets a line ending is whitespace, after a token that can't end a line too; after one that can, it ends
    // the definition (01 rules 1, 2). What R8 reads only on one line, a literal's `{` and `[N]T`, is read there only.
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
            test::fail_at(context, __FILE__, __LINE__, item.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, all);
    // A `{` on the next line is no literal's: the definition ended at `point`, and the braces are a block, a statement
    // at the module level, which E0213 refuses (the checker's, R16).
    struct split_t
    {
        const char *source;
        syntax::node_kind_t first;
    };
    const split_t splits[] = {
        {"X :: point\n{ .x = 1 }", syntax::node_kind_t::definition},
        // A function's block stands on its signature's line or the next (R8, E0124's place); two lines below, the
        // definition is an alias of a function type.
        {"X :: function() int\n\n{\n}", syntax::node_kind_t::definition},
    };
    for (const split_t &split : splits)
    {
        _parsed_t parsed = {};
        _parse(context, split.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0 && syntax::child_count(&parsed.tree, 0) == 2;
        right = right && syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, 0)]) == split.first;
        right = right && syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, 1)]) == syntax::node_kind_t::block;
        if (!right)
        {
            test::fail_at(context, __FILE__, __LINE__, split.source);
        }
        _destroy(&parsed);
    }
}

// ---- idioms read as what they meant ---------------------------------------------------------------------------------

struct _reading_t
{
    const char *source;
    code_t codes[4]; // the diagnostics it gives, in order
    uint32_t count;
    const char *dump; // the tree it is read as
};

// Each report is followed by the reading 01 and 04 give it (R3), so the checker sees the program as meant.
static const _reading_t READINGS[] = {
    // E0411's loop: its init, condition, step and block, which the checker reads as a scope around a `while`.
    {"main :: function() {\n    for index := 0; index < 3; index++ {\n    }\n}", {code_t::e0411}, 1, R"dump((module 1:1-4:2
  (function 1:1-4:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-4:2
      (c_style_for 2:5-3:6
        (declaration 2:9-2:19
          (bindings 2:9-2:14
            (name index 2:9-2:14))
          (expressions 2:18-2:19
            (integer 0 2:18-2:19)))
        (comparison < 2:21-2:30
          (name index 2:21-2:26)
          (integer 3 2:29-2:30))
        (increment ++ 2:32-2:39
          (name index 2:32-2:37))
        (block 2:40-3:6)))))
)dump"},
    // `for { }` as `while { }`, and `++count` as `count++`.
    {"main :: function() {\n    for {\n        ++count\n    }\n}", {code_t::e0412, code_t::e0414}, 2, R"dump((module 1:1-5:2
  (function 1:1-5:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-5:2
      (while 2:5-4:6
        (block 2:9-4:6
          (increment ++ 3:9-3:16
            (name count 3:11-3:16)))))))
)dump"},
    // `count++` as a value read as `count`; `+` on the next line going on with the line before; `;` and a second
    // statement on a line each beginning a statement of their own.
    {"main :: function() {\n    next := count++\n    total := 1\n        + 2\n    a := 1; b := 2 c := 3\n}", {code_t::e0415, code_t::e0122, code_t::e0106, code_t::e0123}, 4, R"dump((module 1:1-6:2
  (function 1:1-6:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-6:2
      (declaration 2:5-2:20
        (bindings 2:5-2:9
          (name next 2:5-2:9))
        (expressions 2:13-2:20
          (name count 2:13-2:18)))
      (declaration 3:5-4:12
        (bindings 3:5-3:10
          (name total 3:5-3:10))
        (expressions 3:14-4:12
          (sum 3:14-4:12
            (integer 1 3:14-3:15)
            + (integer 2 4:11-4:12))))
      (declaration 5:5-5:11
        (bindings 5:5-5:6
          (name a 5:5-5:6))
        (expressions 5:10-5:11
          (integer 1 5:10-5:11)))
      (declaration 5:13-5:19
        (bindings 5:13-5:14
          (name b 5:13-5:14))
        (expressions 5:18-5:19
          (integer 2 5:18-5:19)))
      (declaration 5:20-5:26
        (bindings 5:20-5:21
          (name c 5:20-5:21))
        (expressions 5:25-5:26
          (integer 3 5:25-5:26))))))
)dump"},
    // A block's `{` and an `else` on the next line, each read as standing on the line before.
    {"main :: function() {\n    if ready\n    {\n    }\n    else {\n    }\n}", {code_t::e0124, code_t::e0125}, 2, R"dump((module 1:1-7:2
  (function 1:1-7:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-7:2
      (if 2:5-6:6
        (name ready 2:8-2:13)
        (block 3:5-4:6)
        (block 5:10-6:6)))))
)dump"},
    // `from m import a` read as `import m { a }`.
    {"from shapes import area", {code_t::e1707}, 1, R"dump((module 1:1-1:24
  (import 1:1-1:24
    (module_path 1:6-1:12
      (name shapes 1:6-1:12))
    (import_names 1:20-1:24
      (name area 1:20-1:24))))
)dump"},
    // An import after a definition on its line: a second statement there, and an import that came late, whose fix
    // moves the import alone, not the line.
    {"X :: 1 import math", {code_t::e0123, code_t::e1701}, 2, R"dump((module 1:1-1:19
  (definition 1:1-1:7
    (name X 1:1-1:2)
    (integer 1 1:6-1:7))
  (import 1:8-1:19
    (module_path 1:15-1:19
      (name math 1:15-1:19))))
)dump"},
    // A late import whose line comes right after the imports: E1701 without a fix, since no top lies before it.
    {"import s apes\nimport shapes", {code_t::e0123, code_t::e1701}, 2, R"dump((module 1:1-2:14
  (import 1:1-1:9
    (module_path 1:8-1:9
      (name s 1:8-1:9)))
  (expression 1:10-1:14
    (name apes 1:10-1:14))
  (import 2:1-2:14
    (module_path 2:8-2:14
      (name shapes 2:8-2:14))))
)dump"},
};

void parser_reads_idioms_as_they_meant(test::context_t *context)
{
    bool all = true;
    for (const _reading_t &reading : READINGS)
    {
        _parsed_t parsed = {};
        _parse(context, reading.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == reading.count;
        for (uint32_t index = 0; right && index < reading.count; index++)
        {
            right = diagnostics::diagnostic(&parsed.diagnostics, index).code == reading.codes[index];
        }
        right = right && _dumps_as(context, &parsed, reading.source, reading.dump);
        if (!right)
        {
            test::fail_at(context, __FILE__, __LINE__, reading.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, all);
    // E1701's fix where the late import shares its line: the import alone moves, after the imports at the top.
    _parsed_t parsed = {};
    _parse(context, "import a\nX :: 1 import b", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    diagnostics::diagnostic_t late = diagnostics::diagnostic(&parsed.diagnostics, 1);
    char fixed[64];
    PYCO_SCRIPT_CHECK(context, late.code == code_t::e1701 && late.fixes.count == 1 && _applied(&parsed, late.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "import a\nimport b\nX :: 1") == 0);
    _destroy(&parsed);
}

void parser_reads_keywords_as_annotation_names(test::context_t *context)
{
    // An annotation's name is any snake_case word, a keyword included, since the `@` marks it (001/03 R3 as amended):
    // its token keeps the keyword's kind and carries the name as an identifier's does, so a host can register
    // `@export`. Anywhere else a keyword is still not a name (E0119, in the diagnostics' table).
    const char *source = "@export @match(1)\n@ if\nX :: 1";
    _parsed_t parsed = {};
    _parse(context, source, &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed);
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::count(&parsed.diagnostics), 0u);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, source, R"dump((module 1:1-3:7
  (definition 1:1-3:7
    (annotation 1:1-1:8
      (name export 1:2-1:8))
    (annotation 1:9-1:18
      (name match 1:10-1:15)
      (integer 1 1:16-1:17))
    (annotation 2:1-2:5
      (name if 2:3-2:5))
    (name X 3:1-3:2)
    (integer 1 3:6-3:7)))
)dump"));
    const char *const names[] = {"export", "match", "if"};
    uint32_t found = 0;
    for (uint32_t node = 0; node < parsed.tree.nodes.count; node++)
    {
        if (syntax::kind(parsed.tree.nodes.data[node]) != syntax::node_kind_t::annotation || found == PYCO_SCRIPT_COUNT_OF(names))
        {
            continue;
        }
        const syntax::token_t &token = parsed.tree.tokens.tokens.data[parsed.tree.nodes.data[syntax::child(&parsed.tree, node, 0)].first_token];
        core::name_t name = {};
        PYCO_SCRIPT_REQUIRE(context, core::intern(&parsed.interner, core::text(names[found]), &name));
        PYCO_SCRIPT_CHECK(context, (syntax::token_flags(syntax::kind(token)) & syntax::TOKEN_KEYWORD) && token.payload == name._value);
        found++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, found, 3u);
    _destroy(&parsed);
}

// ---- documentation ----------------------------------------------------------------------------------------------

// Whether `node` has `expected` as its documentation, or none when `expected` is null.
static bool _documented_as(const _parsed_t *parsed, uint32_t node, const char *expected)
{
    syntax::documentation_t run = {};
    bool documented = syntax::documentation(&parsed->tree, node, &run);
    if (!expected)
    {
        return !documented;
    }
    return documented && _is(source::text(&parsed->registry, run.range), expected);
}

void parser_attaches_documentation(test::context_t *context)
{
    // A declaration's documentation is the comment run directly above its first token, its first annotation's `@`
    // when it has annotations (01, 19, plans/003 02 R5): a definition's, a field's, and a parameter's on a line of
    // its own.
    _parsed_t parsed = {};
    _parse(context, "# The state of one mover.\n@test_note\nmover :: struct {\n    # How fast it goes.\n    speed float,\n    heading float,\n}\n\n# Steps it.\nstep :: function(\n    # How far.\n    amount float,\n) {\n}\nX :: 1", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 0 && syntax::child_count(&parsed.tree, 0) == 3);
    const syntax::tree_t *tree = &parsed.tree;
    uint32_t mover = syntax::child(tree, 0, 0);
    uint32_t step = syntax::child(tree, 0, 1);
    PYCO_SCRIPT_REQUIRE(context, syntax::kind(tree->nodes.data[mover]) == syntax::node_kind_t::struct_definition && syntax::child_count(tree, mover) == 4);
    PYCO_SCRIPT_REQUIRE(context, syntax::kind(tree->nodes.data[step]) == syntax::node_kind_t::function_definition);
    uint32_t amount = syntax::child(tree, syntax::child(tree, step, 1), 0);
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, mover, "# The state of one mover."));
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, syntax::child(tree, mover, 2), "# How fast it goes."));
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, syntax::child(tree, mover, 3), nullptr));
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, step, "# Steps it."));
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, amount, "# How far."));
    PYCO_SCRIPT_CHECK(context, _documented_as(&parsed, syntax::child(tree, 0, 2), nullptr));
    _destroy(&parsed);
}

// ---- the parser's diagnostics -------------------------------------------------------------------------------------

struct _diagnosis_t
{
    const char *source;
    code_t code;
    uint32_t line; // where the diagnostic starts
    uint32_t column;
    const char *at;    // its text
    const char *fixed; // the source with its first fix applied, or 0 for no fix
    bool machine;      // that fix's applicability
};

// Each owns one diagnostic, at its exact place, with its fix as the rulings state it (R14 for E0311 and E0313).
static const _diagnosis_t DIAGNOSES[] = {
    {"X :: ready && armed || forced", code_t::e0312, 1, 21, "||", "X :: (ready && armed) || forced", true},
    {"X :: a || b && c", code_t::e0312, 1, 13, "&&", "X :: a || (b && c)", true},
    {"X :: flags & 0b0010 | bit", code_t::e0312, 1, 21, "|", "X :: (flags & 0b0010) | bit", true},
    {"X :: a + b << 2", code_t::e0312, 1, 12, "<<", "X :: (a + b) << 2", true},
    {"X :: x << n + 1", code_t::e0312, 1, 13, "+", "X :: x << (n + 1)", true},
    {"X :: mask & a * b", code_t::e0312, 1, 15, "*", "X :: mask & (a * b)", true},
    {"X :: a << b << c << d", code_t::e0312, 1, 13, "<<", "X :: ((a << b) << c) << d", true},
    {"X :: low < value < high", code_t::e0311, 1, 18, "<", "X :: low < value && value < high", true},
    {"X :: a == b != c < d", code_t::e0311, 1, 13, "!=", "X :: a == b && b != c && c < d", true},
    {"X :: 1 < next() < 3", code_t::e0311, 1, 17, "<", "X :: 1 < next() && next() < 3", false},
    {"X :: 1 < await f < 3", code_t::e0311, 1, 18, "<", "X :: 1 < await f && await f < 3", false},
    {"X :: ready and armed", code_t::e0313, 1, 12, "and", "X :: ready && armed", true},
    {"X :: ready or late == 0", code_t::e0313, 1, 12, "or", "X :: ready || late == 0", true},
    {"X :: [a or b]", code_t::e0313, 1, 9, "or", "X :: [a || b]", true},
    {"X :: f(a or b)", code_t::e0313, 1, 10, "or", "X :: f(a || b)", true},
    {"X :: x[(a or b)]", code_t::e0313, 1, 11, "or", "X :: x[(a || b)]", true},
    {"X :: x[f(a or b, c)]", code_t::e0313, 1, 12, "or", "X :: x[f(a || b, c)]", true},
    {"X :: x[a or b ..< c]", code_t::e0313, 1, 10, "or", "X :: x[a || b ..< c]", true},
    {"X :: [k: a or b, j: c]", code_t::e0313, 1, 12, "or", "X :: [k: a || b, j: c]", true},
    {"X :: [\"k\": a or b]", code_t::e0313, 1, 14, "or", "X :: [\"k\": a || b]", true},
    {"T :: function() int or problem or other", code_t::e0810, 1, 32, "or other", nullptr, false},
    {"T :: function() (int, int) or problem or other or more", code_t::e0810, 1, 39, "or other or more", nullptr, false},
    {"X :: stack[a or b or c]{}", code_t::e0810, 1, 19, "or c", nullptr, false},
    {"X :: not count == 0", code_t::e0313, 1, 6, "not", "X :: !(count == 0)", true},
    {"X :: not ready", code_t::e0313, 1, 6, "not", "X :: !ready", true},
    {"X :: a == not b", code_t::e0313, 1, 11, "not", "X :: a == !b", true},
    {"X :: a ** 2", code_t::e0314, 1, 8, "**", nullptr, false},
    {"X :: a[1..3]", code_t::e0410, 1, 9, "..", "X :: a[1..<3]", false},
    {"X :: if ready then 1", code_t::e0417, 1, 6, "if ready then 1", nullptr, false},
    {"X :: spawn(count = 3)", code_t::e0517, 1, 12, "count = 3", nullptr, false},
    {"X :: g[function() (int)]", code_t::e0523, 1, 19, "(int)", "X :: g[function() int]", true},
    // Its parentheses go wherever the type is the same without them (AQ533): before an `or`, and round a result alone.
    {"X :: g[function() (int) or fault]", code_t::e0523, 1, 19, "(int)", "X :: g[function() int or fault]", true},
    {"X :: g[function() (int or fault)]", code_t::e0523, 1, 19, "(int or fault)", "X :: g[function() int or fault]", true},
    {"X :: a.match", code_t::e0119, 1, 8, "match", nullptr, false},
    // An enum holds a case at least (grammar.md), with or without an underlying type (AQ107).
    {"nothing :: enum { }", code_t::e0121, 1, 19, "}", nullptr, false},
    {"layer :: enum uint8 {}", code_t::e0121, 1, 22, "}", nullptr, false},
    // Type parameters, a case's payload and a pattern's bindings hold one at least (14, 07), whatever has them, so the
    // brackets or the parentheses alone are none (AQ599); a comma may still end each.
    {"grow[] :: struct { value int }", code_t::e0121, 1, 6, "]", nullptr, false},
    {"grow[] :: enum { empty }", code_t::e0121, 1, 6, "]", nullptr, false},
    {"grow[].size :: function() int { return 1 }", code_t::e0121, 1, 6, "]", nullptr, false},
    {"same :: function[](value int) int { return value }", code_t::e0121, 1, 18, "]", nullptr, false},
    {"shape :: enum { empty, some() }", code_t::e0121, 1, 29, ")", nullptr, false},
    {"X :: match shape {\n    .empty() => 1\n}", code_t::e0121, 2, 12, ")", nullptr, false},
    {"X :: shape is .empty()", code_t::e0121, 1, 22, ")", nullptr, false},
    // An interface holds a member at least (13's grammar; 006/02 R9).
    {"shape :: interface { }", code_t::e0121, 1, 22, "}", nullptr, false},
    {"shape :: interface {}", code_t::e0121, 1, 21, "}", nullptr, false},
    {"match :: 1", code_t::e0119, 1, 1, "match", nullptr, false},
    {"X :: 1 +", code_t::e0121, 1, 9, "", nullptr, false},
    {"X :: )", code_t::e0121, 1, 6, ")", nullptr, false},
    {"X :: 1 Y :: 2", code_t::e0123, 1, 8, "Y", "X :: 1\nY :: 2", true},
    {"X :: a[1, 2]", code_t::e0121, 1, 9, ",", nullptr, false},
    {"X :: a[x, 1]", code_t::e0121, 1, 11, "1", nullptr, false},
    {"X :: a.b.c { }", code_t::e0121, 1, 12, "{", nullptr, false},
    {"X :: async x", code_t::e0121, 1, 12, "x", nullptr, false},
    {"X :: async a.b + 1", code_t::e0121, 1, 12, "a.b", nullptr, false},
    // A map type's key is a type: `[1 + 2: int]` alone is a map literal, and only a type context makes it a type.
    {"T :: ?[1 + 2: int]", code_t::e0121, 1, 8, "1", nullptr, false},
    {"T :: ?[f(): int]", code_t::e0121, 1, 8, "f", nullptr, false},
    // A ternary without `else` is E0417 where it ends, and anything else in its place one E0121.
    {"X :: f(if a then 1)", code_t::e0417, 1, 8, "if a then 1", nullptr, false},
    {"X :: \"{if a then 1}\"", code_t::e0417, 1, 8, "if a then 1", nullptr, false},
    {"X :: if a then b c else d", code_t::e0121, 1, 18, "c", nullptr, false},
    {"X :: if a then 1 2", code_t::e0121, 1, 18, "2", nullptr, false},
    {"X :: if a then 1, 2", code_t::e0121, 1, 17, ",", nullptr, false},
    {"import shapes { }", code_t::e0121, 1, 17, "}", nullptr, false},
    // 003-02-2: the line rules (01 "How statements end"), each read as 01 says after its report.
    {"X :: 1;", code_t::e0106, 1, 7, ";", "X :: 1", true},
    {"main :: function() {\n    a := 1; b := 2\n}", code_t::e0106, 2, 11, ";", "main :: function() {\n    a := 1\n    b := 2\n}", true},
    {"main :: function() int {\n    total := 1\n        + 2\n    return total\n}", code_t::e0122, 3, 9, "+", "main :: function() int {\n    total := 1 +\n        2\n    return total\n}", true},
    {"X :: a\n?? b", code_t::e0122, 2, 1, "??", "X :: a ??\nb", true},
    {"main :: function() {\n    first := 1 second := 2\n}", code_t::e0123, 2, 16, "second", "main :: function() {\n    first := 1\n    second := 2\n}", true},
    {"main :: function() {\n    if ready\n    {\n    }\n}", code_t::e0124, 3, 5, "{", "main :: function() {\n    if ready {\n    }\n}", true},
    {"main :: function() {\n    if ready {\n    }\n    else {\n    }\n}", code_t::e0125, 4, 5, "else", "main :: function() {\n    if ready {\n    } else {\n    }\n}", true},
    // Statements (04): a C-style `for`, its fix machine only for a counting loop whose bound stays put (R15).
    {"main :: function() {\n    for index := 0; index < 3; index++ {\n    }\n}", code_t::e0411, 2, 9, "index := 0; index < 3; index++", "main :: function() {\n    for index in 0 ..< 3 {\n    }\n}", true},
    {"main :: function() {\n    for index := 0; index <= limit; index += 1 {\n    }\n}", code_t::e0411, 2, 9, "index := 0; index <= limit; index += 1", "main :: function() {\n    for index in 0 ..= limit {\n    }\n}", true},
    {"main :: function() {\n    for index := 0; index < count(); index++ {\n    }\n}", code_t::e0411, 2, 9, "index := 0; index < count(); index++", "main :: function() {\n    for index in 0 ..< count() {\n    }\n}", false},
    {"main :: function() {\n    for index := 0; index < limit; index++ {\n        limit--\n    }\n}", code_t::e0411, 2, 9, "index := 0; index < limit; index++", "main :: function() {\n    for index in 0 ..< limit {\n        limit--\n    }\n}", false},
    // A method called on the bound or the counter may write it, since a `mutable` method's call doesn't mark its
    // receiver (06): the fix is manual. `this` is a name like another. A method on an unrelated name changes nothing.
    {"main :: function() {\n    for i := 0; i < limits.max; i++ {\n        limits.shrink()\n    }\n}", code_t::e0411, 2, 9, "i := 0; i < limits.max; i++", "main :: function() {\n    for i in 0 ..< limits.max {\n        limits.shrink()\n    }\n}", false},
    {"main :: function() {\n    for i := 0; i < 3; i++ {\n        i.bump()\n    }\n}", code_t::e0411, 2, 9, "i := 0; i < 3; i++", "main :: function() {\n    for i in 0 ..< 3 {\n        i.bump()\n    }\n}", false},
    {"counter.run :: function() {\n    for i := 0; i < this.limit; i++ {\n        this.shrink()\n    }\n}", code_t::e0411, 2, 9, "i := 0; i < this.limit; i++", "counter.run :: function() {\n    for i in 0 ..< this.limit {\n        this.shrink()\n    }\n}", false},
    {"main :: function() {\n    for i := 0; i < limit; i++ {\n        other.shrink()\n    }\n}", code_t::e0411, 2, 9, "i := 0; i < limit; i++", "main :: function() {\n    for i in 0 ..< limit {\n        other.shrink()\n    }\n}", true},
    {"main :: function() {\n    for index := 0; index > 3; index++ {\n    }\n}", code_t::e0411, 2, 9, "index := 0; index > 3; index++", nullptr, false},
    {"main :: function() {\n    for {\n    }\n}", code_t::e0412, 2, 5, "for", "main :: function() {\n    while {\n    }\n}", true},
    {"main :: function() {\n    ++count\n}", code_t::e0414, 2, 5, "++", "main :: function() {\n    count++\n}", true},
    {"main :: function() {\n    next := count++\n}", code_t::e0415, 2, 13, "count++", nullptr, false},
    {"main :: function() {\n    match := 1\n}", code_t::e0119, 2, 5, "match", nullptr, false},
    // Signatures (05), read as what they meant; `fn(ready)` in a header is a call of a user's `fn` (R18).
    {"half :: function(value) int {\n}", code_t::e0513, 1, 18, "value", nullptr, false},
    {"spawn :: function(count int = 1) {\n}", code_t::e0516, 1, 29, "= 1", nullptr, false},
    {"half :: function(value int) -> int {\n}", code_t::e0518, 1, 29, "->", "half :: function(value int) int {\n}", true},
    {"half :: function(value: int) {\n}", code_t::e0519, 1, 23, ":", "half :: function(value int) {\n}", true},
    {"half :: fn(value int) int {\n}", code_t::e0520, 1, 9, "fn", "half :: function(value int) int {\n}", true},
    {"half :: def(value int) {\n}", code_t::e0520, 1, 9, "def", "half :: function(value int) {\n}", true},
    // A struct literal in a header (06), and a match arm's arrow (07).
    {"main :: function() {\n    if spot == point { .x = 1 } {\n    }\n}", code_t::e0612, 2, 16, "point { .x = 1 }", "main :: function() {\n    if spot == (point { .x = 1 }) {\n    }\n}", true},
    {"X :: match value {\n    .empty -> 0\n}", code_t::e0707, 2, 12, "->", "X :: match value {\n    .empty => 0\n}", true},
    {"X :: match value {\n    .empty: 0\n}", code_t::e0707, 2, 11, ":", "X :: match value {\n    .empty => 0\n}", true},
    // Imports and `export` (17).
    {"X :: 1\nimport math", code_t::e1701, 2, 1, "import math", "import math\nX :: 1\n", true},
    {"import a\nX :: 1\nimport b", code_t::e1701, 3, 1, "import b", "import a\nimport b\nX :: 1\n", true},
    {"from shapes import area, scale", code_t::e1707, 1, 1, "from shapes import area, scale", "import shapes { area, scale }", true},
    {"main :: function() {\n    export LIMIT :: 3\n}", code_t::e1710, 2, 5, "export", nullptr, false},
    {"export import math", code_t::e1710, 1, 1, "export", nullptr, false},
    {"import shapes as forms { area }", code_t::e1714, 1, 15, "as forms", nullptr, false},
    // Annotations (19).
    {"@test_note()\nX :: 1", code_t::e1903, 1, 11, "()", "@test_note\nX :: 1", true},
    {"@test_range(low = 0.0, 1.0)\nX :: 1", code_t::e1904, 1, 24, "1.0", nullptr, false},
    {"main :: function() {\n    @test_note value := 1\n}", code_t::e1910, 2, 5, "@test_note", nullptr, false},
    {"@test_note\nimport math", code_t::e1910, 1, 1, "@test_note", nullptr, false},
    {"X :: 1\n@test_note", code_t::e1910, 2, 1, "@test_note", nullptr, false},
    {"@match\nmatch :: 1", code_t::e0119, 2, 1, "match", nullptr, false}, // a keyword names only an annotation
    // A ternary ends where an expression may: a statement's `,` and `}`, an index's range, a map literal's `:`.
    {"main :: function() {\n    x, y := if a then 1, 2\n}", code_t::e0417, 2, 13, "if a then 1", nullptr, false},
    {"main :: function() {\n    { x := if a then 1 }\n}", code_t::e0417, 2, 12, "if a then 1", nullptr, false},
    {"X :: a[if c then 1 ..< 2]", code_t::e0417, 1, 8, "if c then 1", nullptr, false},
    {"X :: [if c then 1: 2]", code_t::e0417, 1, 7, "if c then 1", nullptr, false},
    // `..` in a pattern and an iterable (E0410), as in an index; E0124 manual where joining would drop a comment;
    // a function type names no parameters (12).
    {"X :: match a {\n    1..3 => 1\n}", code_t::e0410, 2, 6, "..", "X :: match a {\n    1..<3 => 1\n}", false},
    {"main :: function() {\n    for index in 0..10 {\n    }\n}", code_t::e0410, 2, 19, "..", "main :: function() {\n    for index in 0..<10 {\n    }\n}", false},
    {"main :: function() {\n    if ready   # checked\n    {\n    }\n}", code_t::e0124, 3, 5, "{", "main :: function() {\n    if ready {\n    }\n}", false},
    {"T :: function(value int) bool", code_t::e0121, 1, 21, "int", nullptr, false},
    // A function's block on the next line is still its block (R8), with E0124.
    {"main :: function() int\n{\n    return 1\n}", code_t::e0124, 2, 1, "{", "main :: function() int {\n    return 1\n}", true},
    // `is` is an operator a line can't begin (01 rule 3); a guard declares one name and one value; `fail`, `is` and
    // `try` are keywords (08, 07).
    {"main :: function() {\n    ready := event\n        is .closed\n}", code_t::e0122, 3, 9, "is", "main :: function() {\n    ready := event is\n        .closed\n}", true},
    {"main :: function() int {\n    return match 2 {\n        1\n            | 2 => 3\n        _ => 4\n    }\n}", code_t::e0122, 4, 13, "|", "main :: function() int {\n    return match 2 {\n        1 |\n            2 => 3\n        _ => 4\n    }\n}", true},
    {"main :: function() {\n    a := first(), second() else {\n        return\n    }\n}", code_t::e0121, 2, 28, "else", nullptr, false},
    {"main :: function() {\n    found := find()\n    else {\n        return 0\n    }\n}", code_t::e0121, 3, 5, "else", nullptr, false},
    {"main :: function() {\n    fail := 1\n}", code_t::e0119, 2, 5, "fail", nullptr, false},
    {"main :: function() {\n    is := 1\n}", code_t::e0119, 2, 5, "is", nullptr, false},
    {"main :: function() {\n    try := 1\n}", code_t::e0119, 2, 5, "try", nullptr, false},
    // `return` takes a value only where one can begin, so a second `return` begins a statement of its own (AF5).
    {"main :: function() {\n    return return 1\n}", code_t::e0123, 2, 12, "return", "main :: function() {\n    return\n    return 1\n}", true},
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
            right = shown.code == diagnosis.code && position.line == diagnosis.line && position.column == diagnosis.column && _is(source::text(&parsed.registry, shown.range), diagnosis.at);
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
            test::fail_at(context, __FILE__, __LINE__, diagnosis.source);
        }
        all = all && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, all);
}

void parser_words_for_operators_fix_together(test::context_t *context)
{
    // `a or b and c`: two E0313, and the one where `and` meets `or` writes the parentheses, so the two fixes together
    // give `a || (b && c)`, never E0312's `a || b && c` (R14). E0314's note points to math.pow.
    _parsed_t parsed = {};
    _parse(context, "X :: a or b and c", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    diagnostics::diagnostic_t first = diagnostics::diagnostic(&parsed.diagnostics, 0);
    diagnostics::diagnostic_t second = diagnostics::diagnostic(&parsed.diagnostics, 1);
    char fixed[128];
    PYCO_SCRIPT_CHECK(context, first.code == code_t::e0313 && _is(source::text(&parsed.registry, first.range), "or"));
    PYCO_SCRIPT_CHECK(context, _applied(&parsed, first.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a || b and c") == 0);
    PYCO_SCRIPT_CHECK(context, second.code == code_t::e0313 && _applied(&parsed, second.fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a or (b && c)") == 0);
    _destroy(&parsed);
    _parse(context, "X :: (a)or(b) and c", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_SCRIPT_CHECK(context, _applied(&parsed, diagnostics::diagnostic(&parsed.diagnostics, 1).fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: (a)or((b) && c)") == 0);
    _destroy(&parsed);
    _parse(context, "X :: a and b or c", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_SCRIPT_CHECK(context, _applied(&parsed, diagnostics::diagnostic(&parsed.diagnostics, 1).fixes.data[0], fixed, sizeof(fixed)) && strcmp(fixed, "X :: (a and b) || c") == 0);
    _destroy(&parsed);
    _parse(context, "X :: a ** 2", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&parsed.diagnostics, 0).notes.count == 1);
    _destroy(&parsed);
    // E0410's two fixes, both manual, since only the author knows which end was meant.
    _parse(context, "X :: a[1..3]", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    diagnostics::diagnostic_t range_fixes = diagnostics::diagnostic(&parsed.diagnostics, 0);
    PYCO_SCRIPT_CHECK(context, range_fixes.fixes.count == 2 && _applied(&parsed, range_fixes.fixes.data[1], fixed, sizeof(fixed)) && strcmp(fixed, "X :: a[1..=3]") == 0);
    _destroy(&parsed);
}

void parser_mixes_read_as_c_reads_them(test::context_t *context)
{
    // E0312's tree is what its fix writes, so the checker sees the fixed program and reports nothing more.
    _parsed_t parsed = {};
    _parse(context, "X :: a + b << 2", &parsed);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "X :: a + b << 2", R"dump((module 1:1-1:16
  (definition 1:1-1:16
    (name X 1:1-1:2)
    (shift 1:6-1:16
      (sum 1:6-1:11
        (name a 1:6-1:7)
        + (name b 1:10-1:11))
      << (integer 2 1:15-1:16))))
)dump"));
    _destroy(&parsed);
    _parse(context, "X :: a || b && c", &parsed);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "X :: a || b && c", R"dump((module 1:1-1:17
  (definition 1:1-1:17
    (name X 1:1-1:2)
    (or 1:6-1:17
      (name a 1:6-1:7)
      || (and 1:11-1:17
        (name b 1:11-1:12)
        && (name c 1:16-1:17)))))
)dump"));
    _destroy(&parsed);
}

// ---- recovery -----------------------------------------------------------------------------------------------------

void parser_reports_one_error_per_statement(test::context_t *context)
{
    // An error ends its definition, which becomes one error node through its statement's end, and the next is parsed
    // afresh. A missing `)` is assumed at the line that goes on without it (R3).
    _parsed_t parsed = {};
    _parse(context, "X :: (1 + 2\nY :: 3\nZ :: ) + )\nW :: 4", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "recovery", R"dump((module 1:1-4:7
  (error 1:1-1:12)
  (definition 2:1-2:7
    (name Y 2:1-2:2)
    (integer 3 2:6-2:7))
  (error 3:1-3:11)
  (definition 4:1-4:7
    (name W 4:1-4:2)
    (integer 4 4:6-4:7)))
)dump"));
    _destroy(&parsed);
    // Brackets opened while skipping are skipped to their match, line endings inside them included: the one after `3`
    // could end a line outside them.
    _parse(context, "X :: 1 1 (2,\n3\n)\nY :: 4", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_SCRIPT_CHECK(context, syntax::child_count(&parsed.tree, 0) == 2 && syntax::kind(parsed.tree.nodes.data[syntax::child(&parsed.tree, 0, 1)]) == syntax::node_kind_t::definition);
    _destroy(&parsed);
    // A line that ends in an operator or a `,` goes on to the next (01 rule 2), so the skip takes that line too.
    _parse(context, "X :: 1 + *\n    2\nY :: a,\n    b\nZ :: 3", &parsed);
    PYCO_SCRIPT_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "skip to the statement's end", R"dump((module 1:1-5:7
  (error 1:1-2:6)
  (error 3:1-4:6)
  (definition 5:1-5:7
    (name Z 5:1-5:2)
    (integer 3 5:6-5:7)))
)dump"));
    _destroy(&parsed);
    // A line that starts a definition ends the skip, though rule 2 reads it as going on from the broken line (R3's
    // third tier). A line that goes on with `name.` or `name[...]` does not: no head followed by `::` stands in an
    // expression, so the skip never cuts a line that goes on.
    _parse(context, "X :: 1 + *\nY :: 2", &parsed);
    PYCO_SCRIPT_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "a definition's start ends the skip", R"dump((module 1:1-2:7
  (error 1:1-1:11)
  (definition 2:1-2:7
    (name Y 2:1-2:2)
    (integer 2 2:6-2:7)))
)dump"));
    _destroy(&parsed);
    _parse(context, "X :: 1 + *\n    b.c(1)\nY :: 2", &parsed);
    PYCO_SCRIPT_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 1);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &parsed, "a line going on with `name.` is skipped", R"dump((module 1:1-3:7
  (error 1:1-2:11)
  (definition 3:1-3:7
    (name Y 3:1-3:2)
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
            test::fail_at(context, __FILE__, __LINE__, item.source);
        }
        resynchronized = resynchronized && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, resynchronized);
    // Statements recover one by one (R3).
    struct recovery_t
    {
        const char *source;
        uint32_t diagnostics;
        const char *dump;
    };
    const recovery_t recoveries[] = {
        // In a block, a statement with an error is an error node, and the next is parsed afresh. One that began
        // `names :=` stays the declaration of its names, its value the error node (07-1's audit), so the checker
        // declares them in error.
        {"main :: function() int {\n    x := )\n    y := 2 +\n        3\n    return y\n}", 1, R"dump((module 1:1-6:2
  (function 1:1-6:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (results 1:20-1:23
      (name int 1:20-1:23))
    (block 1:24-6:2
      (declaration 2:5-2:11
        (bindings 2:5-2:6
          (name x 2:5-2:6))
        (expressions 2:10-2:11
          (error 2:10-2:11)))
      (declaration 3:5-4:10
        (bindings 3:5-3:6
          (name y 3:5-3:6))
        (expressions 3:10-4:10
          (sum 3:10-4:10
            (integer 2 3:10-3:11)
            + (integer 3 4:9-4:10))))
      (return 5:5-5:13
        (name y 5:12-5:13)))))
)dump"},
        // An inline function's statement recovers inside its block, and the call around it stays whole.
        {"X :: apply(function() int {\n    return )\n})", 1, R"dump((module 1:1-3:3
  (definition 1:1-3:3
    (name X 1:1-1:2)
    (postfix 1:6-3:3
      (name apply 1:6-1:11)
      (arguments 1:11-3:3
        (inline_function 1:12-3:2
          (parameters 1:20-1:22)
          (results 1:23-1:26
            (name int 1:23-1:26))
          (block 1:27-3:2
            (error 2:5-2:13)))))))
)dump"},
        // The skip stops at the block's `}`, which closes the block: a closer missing inside is assumed there.
        {"main :: function() {\n    x := (1 +\n}", 1, R"dump((module 1:1-3:2
  (function 1:1-3:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-3:2
      (declaration 2:5-2:14
        (bindings 2:5-2:6
          (name x 2:5-2:6))
        (expressions 2:10-2:14
          (error 2:10-2:14))))))
)dump"},
        // A definition whose header is broken still has its body parsed for its own errors (R3, the reading's Q3).
        {"half :: function(value int int) int {\n    return )\n}\nY :: 1", 2, R"dump((module 1:1-4:7
  (error 1:1-3:2)
  (definition 4:1-4:7
    (name Y 4:1-4:2)
    (integer 1 4:6-4:7)))
)dump"},
        // A line that begins a statement no expression goes on with is no operand: E0121 there, and it is parsed.
        {"main :: function() {\n    x := 1 +\n    return x\n}", 1, R"dump((module 1:1-4:2
  (function 1:1-4:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-4:2
      (declaration 2:5-2:13
        (bindings 2:5-2:6
          (name x 2:5-2:6))
        (expressions 2:10-2:13
          (error 2:10-2:13)))
      (return 3:5-3:13
        (name x 3:12-3:13)))))
)dump"},
        // A `;` after an error is still E0106, and the statement after it is parsed.
        {"main :: function() {\n    x := ) ; y := 2\n}", 2, R"dump((module 1:1-3:2
  (function 1:1-3:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-3:2
      (declaration 2:5-2:11
        (bindings 2:5-2:6
          (name x 2:5-2:6))
        (expressions 2:10-2:11
          (error 2:10-2:11)))
      (declaration 2:14-2:20
        (bindings 2:14-2:15
          (name y 2:14-2:15))
        (expressions 2:19-2:20
          (integer 2 2:19-2:20))))))
)dump"},
        // A declaration in error keeps a blank among its names as a blank, which declares nothing.
        {"main :: function() {\n    _, y := )\n}", 1, R"dump((module 1:1-3:2
  (function 1:1-3:2
    (name main 1:1-1:5)
    (parameters 1:17-1:19)
    (block 1:20-3:2
      (declaration 2:5-2:14
        (bindings 2:5-2:9
          (blank _ 2:5-2:6)
          (name y 2:8-2:9))
        (expressions 2:13-2:14
          (error 2:13-2:14))))))
)dump"},
        // An arm whose result is only annotations, E1910's, has no result: E0121 there, and the arm an error node.
        {"X :: match a {\n    _ => @x\n}", 2, R"dump((module 1:1-3:2
  (definition 1:1-3:2
    (name X 1:1-1:2)
    (match 1:6-3:2
      (name a 1:12-1:13)
      (error 2:5-2:12))))
)dump"},
        // A definition's head where an operand goes is E0121 there, and the definition is parsed as its own.
        {"X :: 1 +\nY :: 2", 1, R"dump((module 1:1-2:7
  (error 1:1-1:9)
  (definition 2:1-2:7
    (name Y 2:1-2:2)
    (integer 2 2:6-2:7)))
)dump"},
    };
    bool recovered = true;
    for (const recovery_t &recovery : recoveries)
    {
        _parse(context, recovery.source, &parsed);
        bool right = parsed.parsed && diagnostics::count(&parsed.diagnostics) == recovery.diagnostics && _dumps_as(context, &parsed, recovery.source, recovery.dump);
        if (!right)
        {
            test::fail_at(context, __FILE__, __LINE__, recovery.source);
        }
        recovered = recovered && right;
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, recovered);
    // An idiom is reported and the definition goes on: the next mistake in it gets its own diagnostic.
    _parse(context, "X :: (a and b) + (c ** 2)", &parsed);
    const code_t codes[] = {code_t::e0313, code_t::e0314};
    PYCO_SCRIPT_CHECK(context, parsed.parsed && diagnostics::count(&parsed.diagnostics) == 2 && diagnostics::diagnostic(&parsed.diagnostics, 0).code == codes[0] && diagnostics::diagnostic(&parsed.diagnostics, 1).code == codes[1]);
    _destroy(&parsed);
}

// ---- nesting ------------------------------------------------------------------------------------------------------

// `start`, then `prefix` `count` times, `middle`, `suffix` `count` times, and `end`, in `out`.
static uint32_t _nested_in(char *out, uint32_t size, const char *start, const char *prefix, uint32_t count, const char *middle, const char *suffix, const char *end)
{
    const char *pieces[] = {start, middle, end};
    uint32_t lengths[3] = {};
    for (uint32_t index = 0; index < 3; index++)
    {
        lengths[index] = static_cast<uint32_t>(strlen(pieces[index]));
    }
    uint32_t prefix_length = static_cast<uint32_t>(strlen(prefix));
    uint32_t suffix_length = static_cast<uint32_t>(strlen(suffix));
    uint32_t needed = lengths[0] + lengths[1] + lengths[2] + count * (prefix_length + suffix_length);
    if (needed + 1 > size)
    {
        return 0;
    }
    uint32_t length = 0;
    memcpy(out, start, lengths[0]);
    length += lengths[0];
    for (uint32_t index = 0; index < count; index++, length += prefix_length)
    {
        memcpy(out + length, prefix, prefix_length);
    }
    memcpy(out + length, middle, lengths[1]);
    length += lengths[1];
    for (uint32_t index = 0; index < count; index++, length += suffix_length)
    {
        memcpy(out + length, suffix, suffix_length);
    }
    memcpy(out + length, end, lengths[2]);
    length += lengths[2];
    out[length] = 0;
    return length;
}

// `X :: ` and then `prefix` `count` times, `middle`, and `suffix` `count` times, in `out`.
static uint32_t _nested(char *out, uint32_t size, const char *prefix, uint32_t count, const char *middle, const char *suffix)
{
    return _nested_in(out, size, "X :: ", prefix, count, middle, suffix, "");
}

// The same inside a function's body, whose statements are at level 1: `main :: function() { ` before, ` }` after.
static uint32_t _nested_body(char *out, uint32_t size, const char *prefix, uint32_t count, const char *middle, const char *suffix)
{
    return _nested_in(out, size, "main :: function() { ", prefix, count, middle, suffix, " }");
}

// The one diagnostic of `text`, E9907 at `column`, at any column when `column` is UINT32_MAX, or none when `column`
// is 0.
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
            right = shown.code == code_t::e9907 && (column == UINT32_MAX || source::position(&parsed.registry, shown.range.start).column == column);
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
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "(", 255, "1", ")"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "(", 256, "1", ")"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 256));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "(", 257, "1", ")"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 256));
    // Every bracket and prefix counts: calls, literals, unary operators, `await`, types, `??` as two.
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "f(", 256, "1", ")"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 512));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "[", 256, "1", "]"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 256));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "- ", 255, "1", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "await ", 256, "x", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 256 * 6));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "[]", 255, "int", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "?", 256, "int", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 6 + 256));
    // An operator adds no level, so flat code of any length is one level: a 10,000-term sum, a 10,000-member chain
    // and 2,000 `else if`s.
    static char flat[131072];
    PYCO_SCRIPT_REQUIRE(context, _nested(flat, sizeof(flat), "1 + ", 10000, "1", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, flat, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested(flat, sizeof(flat), "", 0, "a", ""));
    uint32_t length = 6;
    for (uint32_t member = 0; member < 10000; member++, length += 2)
    {
        memcpy(flat + length, ".b", 2);
    }
    flat[length] = 0;
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, flat, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested(flat, sizeof(flat), "if c then 1 else ", 2000, "2", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, flat, 0));
    // The operators that join operands at one level don't count either, even mixed with what does: 200 levels of
    // `a + (b * (...))`.
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "a + (b * ", 200, "1", ")"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    // Statements: a function's body and its statements are at level 1, and a statement's parts, its blocks among
    // them, one below. So the k-th `if` in a row of nested ones has its condition and block at level k + 1: around a
    // `break`, which has no parts, 255 fit, and the 256th's condition, at column 22 + 7 * 255 + 3, is the first part
    // at level 257. A statement with parts inside the 255th, `x := 1`, has them there. A bare block is its
    // statement's part too, as are a loop's, a match's arms and an inline function's block.
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "if a { ", 255, "break", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "if a { ", 256, "break", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 22 + 7 * 255 + 3));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "if a { ", 255, "x := 1", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 22 + 7 * 255));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "{ ", 255, "break", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "{ ", 256, "break", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, 22 + 2 * 255));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "while { ", 300, "x := 1", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, UINT32_MAX));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(text, sizeof(text), "f(function() { ", 300, "x := 1", " })"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, UINT32_MAX));
    PYCO_SCRIPT_REQUIRE(context, _nested(text, sizeof(text), "match a { _ => ", 300, "1", " }"));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, text, UINT32_MAX));
    // Declarations and signatures: a declaration's type and default at its own level, a signature's parameters and
    // results one below it, and after `::` the signature a part at level 1, whether a function or a function type
    // follows. Each shape nests its piece around its middle, which sits at the context's level plus the count: silent
    // at 256, and E9907 at the middle at 257.
    struct declaration_shape_t
    {
        const char *start;
        const char *piece;
        const char *middle;
        const char *suffix;
        const char *end;
        uint32_t level; // of the first piece
    };
    const declaration_shape_t declarations[] = {
        {"f :: function(x ", "[]", "int", "", ") {}", 2},                 // a function's parameter type
        {"T :: function(", "[]", "int", "", ")", 2},                      // an alias's, R8 deciding only at the `{`
        {"p.m :: function(x ", "[]", "int", "", ") {}", 2},               // a method's
        {"I :: interface { m :: function(x ", "[]", "int", "", ") }", 2}, // an interface member's
        {"S :: struct { f ", "[]", "int", "", " }", 1},                   // a field's type
        {"S :: struct { f int = ", "(", "1", ")", " }", 1},               // and its default
        {"E :: enum { c(f ", "[]", "int", "", ") }", 2},                  // a payload field's, in the case's parentheses
        {"E :: enum { c = ", "(", "1", ")", " }", 1},                     // a case's value
        {"f :: function() ", "[]", "int", "", " {}", 2},                  // a function's results
        {"X :: [string: function(", "[]", "int", "", ")]{}", 3},          // a function type in a literal's type
        {"X :: f(function(x ", "[]", "int", "", ") {})", 3},              // an inline function in a call
        {"X :: []function(", "[]", "int", "", ")", 3},                    // a function type in a type
    };
    for (const declaration_shape_t &shape : declarations)
    {
        uint32_t fits = 256 - shape.level;
        PYCO_SCRIPT_REQUIRE(context, _nested_in(text, sizeof(text), shape.start, shape.piece, fits, shape.middle, shape.suffix, shape.end));
        bool right = _nesting_is(context, text, 0);
        PYCO_SCRIPT_REQUIRE(context, _nested_in(text, sizeof(text), shape.start, shape.piece, fits + 1, shape.middle, shape.suffix, shape.end));
        right = right && _nesting_is(context, text, static_cast<uint32_t>(strlen(shape.start) + strlen(shape.piece) * (fits + 1) + 1));
        if (!right)
        {
            test::fail_at(context, __FILE__, __LINE__, shape.start);
        }
    }
    // A body of 10,000 statements and an `if` with 2,000 `else if`s are one level each.
    PYCO_SCRIPT_REQUIRE(context, _nested_body(flat, sizeof(flat), "x := 1\n", 10000, "", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, flat, 0));
    PYCO_SCRIPT_REQUIRE(context, _nested_body(flat, sizeof(flat), "if a { } else ", 2000, "{ }", ""));
    PYCO_SCRIPT_CHECK(context, _nesting_is(context, flat, 0));
}

// ---- the stack the parser leaves (R4) ---------------------------------------------------------------------------

struct _stack_run_t
{
    const char *source;
    const allocator_t *allocator;
    bool parsed;
    uint32_t diagnostics;
};

static void _parse_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    _parsed_t parsed = {};
    _parse(run->allocator, core::text(run->source), &parsed);
    run->parsed = parsed.parsed;
    run->diagnostics = diagnostics::count(&parsed.diagnostics);
    _destroy(&parsed);
}

// How many bytes of stack parsing `source` takes, measured on a painted stack (test::stack_used).
static size_t _stack_used(test::context_t *context, const char *source, uint32_t *diagnostics_count)
{
    _stack_run_t run = {.source = source, .allocator = context->allocator, .parsed = false, .diagnostics = 0};
    size_t used = test::stack_used(_parse_on_its_own_stack, &run, 16u << 20);
    *diagnostics_count = run.diagnostics;
    return run.parsed ? used : 0;
}

// The nesting limit's stack bound, a secondary thread's default on macOS (512 KiB), and the most a case allows of it
// (AQ427): past 90% it fails, so a pass that grows towards the bound is seen before it is at the edge.
constexpr size_t _STACK_BOUND = 512u << 10;
constexpr size_t _STACK_MOST = _STACK_BOUND / 10 * 9;

void parser_stack_at_the_nesting_limit(test::context_t *context)
{
    // The parser's deepest inputs, each at the limit: brackets, calls, prefixes, types, statements, and the worst a
    // level can take, every tier of 03's order before the next bracket. The most any of them used is printed, for the
    // stage to record (R4), with what a level of its deepest shape costs, measured between a quarter and a half of its
    // count, and bounded by 90% of 512 KiB, a secondary thread's default stack on macOS, in every build, sanitizers
    // included (AQ427): a parse must fit the stack a host gives a thread without asking for more.
    static char text[16384];
    struct shape_t
    {
        const char *prefix;
        const char *middle;
        const char *suffix;
        uint32_t count;
        bool body; // in a function's body, where statements are
    };
    const shape_t shapes[] = {
        {"(", "1", ")", 255, false},
        {"f(", "1", ")", 255, false},
        {"[", "1", "]", 255, false},
        {"- ", "1", "", 255, false},
        {"[]", "int", "", 255, false},
        {"a || b && c == d ?? e + f * -(", "1", ")", 127, false},
        {"a | b ^ c & d << e + f * (", "1", ")", 255, false},
        {"if a then (", "1", ") else 2", 255, false},
        {"g[h[", "int", "]]", 127, false},
        {"(", "1", ")", 300, false},
        // Statements: blocks, loops, matches and inline functions, at the limit and past it, where E9907 is reported.
        {"if a { ", "break", " }", 255, true},
        {"if a { ", "break", " }", 300, true},
        {"{ ", "break", " }", 255, true},
        {"while a { ", "break", " }", 255, true},
        {"for x in a { ", "break", " }", 255, true},
        {"f(function() { ", "break", " })", 85, true},
        {"match a { _ => ", "1", " }", 85, false},
        {"match a { _ => ", "1", " }", 300, false},
    };
    size_t most = 0;
    const shape_t *deepest = &shapes[0];
    for (const shape_t &shape : shapes)
    {
        PYCO_SCRIPT_REQUIRE(context, shape.body ? _nested_body(text, sizeof(text), shape.prefix, shape.count, shape.middle, shape.suffix) : _nested(text, sizeof(text), shape.prefix, shape.count, shape.middle, shape.suffix));
        uint32_t reported = 0;
        size_t used = _stack_used(context, text, &reported);
        PYCO_SCRIPT_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = &shape;
        }
    }
    // A level's cost between a half and a quarter of the shape's count, both within the limit whatever the count.
    uint32_t half = deepest->count / 2;
    uint32_t quarter = deepest->count / 4;
    size_t at[2] = {};
    const uint32_t counts[2] = {half, quarter};
    for (uint32_t which = 0; which < 2; which++)
    {
        PYCO_SCRIPT_REQUIRE(context, deepest->body ? _nested_body(text, sizeof(text), deepest->prefix, counts[which], deepest->middle, deepest->suffix)
                                                   : _nested(text, sizeof(text), deepest->prefix, counts[which], deepest->middle, deepest->suffix));
        uint32_t reported = 0;
        at[which] = _stack_used(context, text, &reported);
    }
    size_t level = at[1] > 0 && at[0] > at[1] ? (at[0] - at[1]) / (half - quarter) : 0;
    printf("pyco-script-syntax-tests: the parser's stack at the nesting limit is at most %zu bytes, %.1f%% of %zu, for `%s`, %zu bytes a level (between %u and %u levels)\n", most,
           100.0 * static_cast<double>(most) / _STACK_BOUND, _STACK_BOUND, deepest->prefix, level, quarter, half);
    PYCO_SCRIPT_CHECK(context, most <= _STACK_MOST);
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

// Under a refusal sweep, `source` parses either whole, with the same tree, or says it was refused, and leaks nothing.
// The diagnostics list shares the allocator: when it is the one refused, the tree is whole and the list says it is
// out of memory. A refusal reached never ends whole, so one swallowed shows (AQ34); past the last allocation the parse
// is whole, and the sweep ends. A move of a small array (sanitize, core/containers.h) is refused in its turn too
// (AQ643).
static bool _parser_sweep(test::context_t *context, const char *source)
{
    _parsed_t reference = {};
    _parse(context, source, &reference);
    bool clean = reference.parsed;
    PYCO_SCRIPT_CHECK(context, clean);
    uint64_t fail_at = 1;
    for (; fail_at < 40000 && clean; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
#if PYCO_SCRIPT_MOVED_BELOW
        tracking.counts_moves = true;
#endif
        _parsed_t parsed = {};
        _parse(core::allocator_of(&tracking), core::text(source), &parsed);
        bool reached = fail_at <= core::allocation_count(&tracking);
        bool whole = parsed.parsed && !diagnostics::out_of_memory(&parsed.diagnostics);
        if (parsed.parsed)
        {
            bool listed = diagnostics::count(&parsed.diagnostics) == diagnostics::count(&reference.diagnostics);
            clean = _same_tree(&parsed.tree, &reference.tree) && (listed || diagnostics::out_of_memory(&parsed.diagnostics));
        }
        clean = clean && whole != reached;
        if (!clean)
        {
            printf("refusing allocation %llu of the parse: %s, %s\n", static_cast<unsigned long long>(fail_at), reached ? "reached" : "not reached", whole ? "whole" : "refused");
        }
        _destroy(&parsed);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    _destroy(&reference);
    return clean && fail_at > 10 && fail_at < 40000;
}

void parser_refusal_is_reported(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, _parser_sweep(context, "import geometry { point }\n@test_note\nmain :: function(value int) int {\n    total := 0\n    for index in 0 ..< value { total += index }\n"
                                                      "    if total > 3 { return 1 } else if ready { return 2 }\n    return match total {\n        0 => 1\n        _ => 2\n    }\n}\n"
                                                      "X :: [a.b(c)[0] + 2 * d, \"e {f:3}\", point { .x = 1 } ?? g]\nY :: ready && armed || forced\nZ :: a or b and c"));
    // A chain of `&&` alone, whose one group is refused as it is put back: nothing of the chain waits then, so what
    // waits is not read as one (SYN12).
    PYCO_SCRIPT_CHECK(context, _parser_sweep(context, "X :: a && b && c\nY :: [1, 2]\n"));
    // E0311's and E0411's machine fixes, whose walks for a call and a write allocate (AQ34): a refusal there ends
    // the parse refused, never as a fix made manual.
    PYCO_SCRIPT_CHECK(context, _parser_sweep(context, "main :: function(count int) bool {\n    total := 0\n    for index := 0; index < count + 1; index++ {\n        total += index\n    }\n"
                                                      "    return 1 < total + count * 2 < 3\n}\n"));
    // A `-1` pattern after 0 to 7 definitions and 0 to 7 arms, so across them its integer's push is one that grows
    // the nodes: the unary made from its refused leaf is no node, never one whose child is the module (AQ36).
    bool clean = true;
    for (uint32_t definitions = 0; definitions < 8 && clean; definitions++)
    {
        for (uint32_t arms = 0; arms < 8 && clean; arms++)
        {
            char text[1024] = "";
            for (uint32_t definition = 0; definition < definitions; definition++)
            {
                strcat(text, "A :: 0\n");
            }
            strcat(text, "X :: match v {\n");
            for (uint32_t arm = 0; arm < arms; arm++)
            {
                strcat(text, "    0 => 0\n");
            }
            strcat(text, "    -1 => 1\n    _ => 2\n}\n");
            clean = _parser_sweep(context, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    // Chains of 2 to 12 operands, after an even and an odd count of definitions, so across them each of a chain's
    // operands and operators is one that grows what waits: refused, the chain is no node, never one with an operator
    // last (AQ572).
    for (uint32_t definitions = 0; definitions < 2 && clean; definitions++)
    {
        for (uint32_t operands = 2; operands <= 12 && clean; operands++)
        {
            char text[1024] = "";
            strcat(text, definitions ? "A :: 0\n" : "");
            strcat(text, "X :: f(0, [1, 2], g(3)[4]).h\nY :: 1");
            for (uint32_t operand = 1; operand < operands; operand++)
            {
                strcat(text, " + 1");
            }
            strcat(text, "\n");
            clean = _parser_sweep(context, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
}

// ---- fuzz smoke ---------------------------------------------------------------------------------------------------

// A tree that keeps its invariants (syntax::well_formed) and dumps.
static bool _sound(test::context_t *context, const _parsed_t *parsed)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool sound = parsed->parsed && syntax::well_formed(&parsed->tree) && syntax::dump(&parsed->tree, &parsed->registry, &out);
    core::destroy(&out);
    return sound;
}

void parser_trees_are_well_formed(test::context_t *context)
{
    // A parsed tree keeps what walks rely on, and well_formed refuses each way of breaking it: a kind past the table,
    // tokens out of order or out of range, a list past `extra`, a child that is the module, and a child that is not
    // made before its parent, which is how a cycle would start.
    _parsed_t parsed = {};
    _parse(context, "X :: f(a, b)[0 ..< 1]\n", &parsed); // a slice has two children, and a call's arguments are a list
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && syntax::well_formed(&parsed.tree));
    syntax::tree_t *tree = &parsed.tree;
    uint32_t pair = 0;
    for (uint32_t node = 1; node < tree->nodes.count; node++)
    {
        pair = syntax::node_layout(syntax::kind(tree->nodes.data[node])) == syntax::node_layout_t::two ? node : pair;
    }
    PYCO_SCRIPT_REQUIRE(context, pair && syntax::node_layout(syntax::kind(tree->nodes.data[0])) == syntax::node_layout_t::list);
    syntax::node_t kept_module = tree->nodes.data[0];
    syntax::node_t kept_pair = tree->nodes.data[pair];
    tree->nodes.data[pair]._kind = static_cast<uint8_t>(syntax::node_kind_count());
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[pair] = kept_pair;
    tree->nodes.data[pair].first_token = kept_pair.last_token + 1;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[pair] = kept_pair;
    tree->nodes.data[pair].last_token = tree->tokens.tokens.count;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[pair] = kept_pair;
    // The module's children may be any node but itself, so a module whose list is all of `extra` is well formed, and
    // one entry more is wrong only for running past `extra`.
    tree->nodes.data[0].first = 0;
    tree->nodes.data[0].second = tree->extra.count;
    PYCO_SCRIPT_CHECK(context, syntax::well_formed(tree));
    tree->nodes.data[0].second = tree->extra.count + 1;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[0] = kept_module;
    tree->nodes.data[pair].first = 0;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[pair] = kept_pair;
    tree->nodes.data[pair].second = pair;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[pair] = kept_pair;
    PYCO_SCRIPT_CHECK(context, syntax::well_formed(tree));
    _destroy(&parsed);
}

// The token of each operator of an `operators` node, as `text` holds them from the first written: `a + b - c` gives
// "+-". The node is the first of `made` in the tree.
static bool _operators_read(const allocator_t *allocator, const _parsed_t *parsed, syntax::node_kind_t made, const char *expected)
{
    const syntax::tree_t *tree = &parsed->tree;
    for (uint32_t node = 1; node < tree->nodes.count; node++)
    {
        if (syntax::kind(tree->nodes.data[node]) != made)
        {
            continue;
        }
        core::string_builder_t read = {.bytes = {.allocator = allocator}};
        bool written = true;
        for (uint32_t index = 1; index < syntax::child_count(tree, node) && written; index++)
        {
            const syntax::token_t &token = tree->tokens.tokens.data[syntax::operator_token(tree, node, index)];
            written = core::append(&read, source::text(&parsed->registry, syntax::range(token)));
        }
        bool same = written && core::equal(core::view(&read), core::text(expected));
        core::destroy(&read.bytes);
        return same;
    }
    return false;
}

void operators_are_recorded_where_they_are_written(test::context_t *context)
{
    // AQ27: every operator node keeps the token of each operator it was written with, which no stage reads from the
    // tokens beside a child: E0414 reads `--b` as `b`, so the token before `b` is `--`, and the operator is still the
    // `^` before it. well_formed refuses an operator out of its place, of another kind, or a comparison of three.
    struct written_t
    {
        const char *text;
        syntax::node_kind_t made;
        const char *operators;
    };
    static const written_t WRITTEN[] = {
        {"X :: a + b - c\n", syntax::node_kind_t::sum, "+-"},
        {"X :: a * b / c % d\n", syntax::node_kind_t::product, "*/%"},
        {"X :: a << b\n", syntax::node_kind_t::shift, "<<"},
        {"X :: a & b\n", syntax::node_kind_t::bit_and, "&"},
        {"X :: a | b\n", syntax::node_kind_t::bit_or, "|"},
        {"X :: a ^ --b\n", syntax::node_kind_t::bit_xor, "^"},
        {"X :: a && b and c\n", syntax::node_kind_t::logic_and, "&&and"},
        {"X :: a || b\n", syntax::node_kind_t::logic_or, "||"},
        {"X :: a ?? b ?? c\n", syntax::node_kind_t::fallback, "????"},
        {"X :: a <= --b\n", syntax::node_kind_t::comparison, "<="},
        {"f :: function() {\n    x := 1\n    x <<= --x\n}\n", syntax::node_kind_t::compound_assignment, "<<="},
    };
    for (const written_t &row : WRITTEN)
    {
        _parsed_t parsed = {};
        _parse(context, row.text, &parsed);
        bool read = parsed.parsed && syntax::well_formed(&parsed.tree) && _operators_read(context->allocator, &parsed, row.made, row.operators);
        if (!read)
        {
            printf("%s: the operators are not read as written\n", row.text);
        }
        PYCO_SCRIPT_CHECK(context, read);
        _destroy(&parsed);
    }
    _parsed_t parsed = {};
    _parse(context, "X :: a + b < c\nY :: d < e\n", &parsed);
    PYCO_SCRIPT_REQUIRE(context, parsed.parsed && syntax::well_formed(&parsed.tree));
    syntax::tree_t *tree = &parsed.tree;
    uint32_t comparison = 0; // X's, the first
    uint32_t other = 0;      // Y's
    for (uint32_t node = 1; node < tree->nodes.count; node++)
    {
        bool compares = syntax::kind(tree->nodes.data[node]) == syntax::node_kind_t::comparison;
        other = compares && comparison != 0 ? node : other;
        comparison = compares && comparison == 0 ? node : comparison;
    }
    PYCO_SCRIPT_REQUIRE(context, comparison != 0 && other != 0);
    const syntax::node_t kept = tree->nodes.data[comparison];
    uint32_t *recorded = &tree->extra.data[kept.first + kept.second];
    const uint32_t written = *recorded;
    *recorded = written - 1; // the left operand's last token
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    *recorded = written + 1; // the right operand's first
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    *recorded = syntax::operator_token(tree, syntax::child(tree, comparison, 0), 1); // the sum's `+`, of another kind
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    *recorded = syntax::operator_token(tree, other, 1); // Y's `<`: a comparison's kind, out of this one's place
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    *recorded = written;
    tree->nodes.data[comparison].second = 3;
    PYCO_SCRIPT_CHECK(context, !syntax::well_formed(tree));
    tree->nodes.data[comparison] = kept;
    PYCO_SCRIPT_CHECK(context, syntax::well_formed(tree));
    _destroy(&parsed);
    // E0312 stands at the operator that may not follow, as recorded, though E0414 left `--` before the operand after
    // it: a shift under `&`, and shifts in a row.
    static const char *const MIXED[] = {"X :: a & b << --c\n", "X :: a << b << --c\n"};
    for (const char *text : MIXED)
    {
        _parsed_t mixed = {};
        _parse(context, text, &mixed);
        // The last `<<`, the one that may not follow.
        source::location_t shift = {};
        for (uint32_t token = 0; mixed.parsed && token < mixed.tree.tokens.tokens.count; token++)
        {
            const syntax::token_t &read = mixed.tree.tokens.tokens.data[token];
            shift = syntax::kind(read) == syntax::token_kind_t::shift_left ? read.start : shift;
        }
        bool placed = false;
        for (uint32_t index = 0; mixed.parsed && index < diagnostics::count(&mixed.diagnostics); index++)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&mixed.diagnostics, index);
            placed = placed || (shown.code == diagnostics::code_t::e0312 && shown.range.start._value == shift._value);
        }
        if (!placed)
        {
            printf("%s: E0312 is not at its last `<<`\n", text);
        }
        PYCO_SCRIPT_CHECK(context, placed);
        _destroy(&mixed);
    }
    // The dump shows the operator recorded, and a ternary's words by their places, never the token before a child.
    static const char *const DUMPED[][2] = {
        {"X :: a ^ --b", R"dump((module 1:1-1:13
  (definition 1:1-1:13
    (name X 1:1-1:2)
    (bit_xor 1:6-1:13
      (name a 1:6-1:7)
      ^ (name b 1:12-1:13))))
)dump"},
        {"X :: if c then --x else y", R"dump((module 1:1-1:26
  (definition 1:1-1:26
    (name X 1:1-1:2)
    (ternary 1:6-1:26
      if (name c 1:9-1:10)
      then (name x 1:18-1:19)
      else (name y 1:25-1:26))))
)dump"},
    };
    for (const auto &row : DUMPED)
    {
        _parsed_t dumped = {};
        _parse(context, row[0], &dumped);
        PYCO_SCRIPT_CHECK(context, dumped.parsed && _dumps_as(context, &dumped, row[0], row[1]));
        _destroy(&dumped);
    }
}

void parser_survives_random_expressions(test::context_t *context)
{
    // Definitions of random tokens, drawn from what the expression grammar turns on and the statements around it:
    // every one must end in a tree whose ranges hold, with no crash, no hang and no assert, whatever the nesting.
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
        "try ",
        " is ",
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
        // Statements, reached through inline functions, `match` and the module's own items.
        " := ",
        "++",
        ";",
        "return ",
        "fail ",
        "for ",
        " in ",
        "while ",
        "break",
        "match ",
        " => ",
        "@a ",
        "defer ",
        "x: ",
        "function() {",
        "import ",
        "export ",
        "main :: function() {\n",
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
            const char *chosen = PIECES[test::below(&random, PYCO_SCRIPT_COUNT_OF(PIECES))];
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
        sound = _sound(context, &parsed);
        if (!sound)
        {
            printf("the parser failed on: %s\n", text);
        }
        _destroy(&parsed);
    }
    PYCO_SCRIPT_CHECK(context, sound);
}
