// tests/ir/string_tests.cpp - strings in the IR (plans/005-data 05, R1 to R5, R11, R20): what each form computes, by
// the interpreter and again optimized (runs_as), each expected outcome what docs/language/10 says the program does, on
// the case's tracking allocator, so a count left over fails it (R13); and the verifier's rules for the string forms,
// each broken alone.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

struct _row_t
{
    const char *name;
    const char *text;
    const char *expected;
};

void strings_run_as_values(test::context_t *context)
{
    // 10's examples that 05-1 holds, and R2 to R5's ownership: a copy shares its bytes and an append to one changes
    // nothing the other holds; `text += text`; a chain of `+`; a string in a struct, an enum's payload and an optional,
    // copied, compared and returned; passed down calls and returned up; the orderings by bytes; `length()` and
    // `byte(i)`; R20's slices; a `for` over the characters, with and without offsets, its snapshot kept as the body
    // changes the string; and every trap releasing what its frames hold.
    const _row_t ROWS[] = {
        {"10's bytes and a slice", "main :: function() (int, uint8, string) {\n    word := \"héllo\"\n    return word.length(), word.byte(0), word[0 ..< 1]\n}\n", "returned 6, 104, \"h\""},
        {"10's append in a loop",
         "main :: function() string {\n    text := \"\"\n    for index in 0 ..< 5 {\n        text += \"ab\"\n    }\n    return text + \"!\"\n}\n", "returned \"ababababab!\""},
        {"10's characters and offsets",
         "main :: function() (int, int, int) {\n    count := 0\n    offsets := 0\n    sum := 0\n    for offset, character in \"aé€\" {\n        count++\n        offsets = offsets * 10 + offset\n        sum += character\n    }\n"
         "    return count, offsets, sum\n}\n",
         "returned 3, 13, 8694"},
        {"a copy shares, and an append changes one",
         "main :: function() (string, string, string, bool) {\n    a := \"x\"\n    a += \"y\"\n    b := a\n    a += \"z\"\n    c := b\n    c += c\n    return a, b, c, a == b\n}\n",
         "returned \"xyz\", \"xy\", \"xyxy\", false"},
        {"a chain of + and a self-append",
         "main :: function() (string, string) {\n    a := \"one\"\n    b := \"two\"\n    t := a + \" \" + b + \"!\"\n    t += t\n    return t, a + b\n}\n", "returned \"one two!one two!\", \"onetwo\""},
        {"string{}, alone, compared, ordered, joined and in a struct (AQ130)",
         "named :: struct { name string }\n\nmain :: function() (string, int, bool, bool, string, bool) {\n    blank := string{}\n    empty := \"\"\n    return string{}, blank.length(), blank == \"\", empty < blank, blank + empty + \"!\", named { .name = string{} } == named{}\n}\n",
         "returned \"\", 0, true, false, \"!\", true"},
        {"strings matched (R23): arms, `|`, the empty string, a raw string, `is`, a subject made at run time",
         "kind :: function(text string) int {\n    return match text {\n        \"apple\" | \"pear\" => 1\n        \"\" => 2\n        r\"{x}\" => 3\n        _ => 0\n    }\n}\n\nmain :: function() (int, int, int, int, int, bool, bool) {\n    made := \"pe\"\n    made += \"ar\"\n    return kind(\"apple\"), kind(made), kind(\"\"), kind(\"{{x}}\"), kind(\"plum\"), made is \"pear\" | \"fig\", made is \"apple\"\n}\n",
         "returned 1, 1, 2, 3, 0, true, false"},
        {"a constant string matched, folded by the checker (R23)",
         "WORD :: \"b\"\n\nmain :: function() (int, bool) {\n    return match WORD {\n        \"a\" => 1\n        \"b\" => 2\n        _ => 3\n    }, WORD is \"c\" | \"b\"\n}\n", "returned 2, true"},
        {"a string assigned to itself",
         "main :: function() (string, int) {\n    text := \"ab\"\n    text += \"c\"\n    text = text\n    return text, text.length()\n}\n", "returned \"abc\", 3"},
        {"the orderings by bytes",
         "main :: function() (bool, bool, bool, bool, bool, bool, bool) {\n    a := \"abc\"\n    b := \"abd\"\n    e := \"\"\n    accent := \"é\"\n"
         "    return a < b, b <= a, a < a + \"\", a <= a, e < a, accent > \"z\", a != b\n}\n",
         "returned true, false, false, true, true, true, true"},
        {"strings passed down and returned up",
         "twice :: function(text string) string {\n    return text + text\n}\n\nwrap :: function(text string, depth int) string {\n    if depth == 0 {\n        return twice(text)\n    }\n    return \"(\" + wrap(text, depth - 1) + \")\"\n}\n\n"
         "main :: function() string {\n    word := \"ab\"\n    result := wrap(word, 3)\n    word += \"c\"\n    return result + word\n}\n",
         "returned \"(((abab)))abc\""},
        {"a string in a struct, copied and compared",
         "named :: struct { name string, count int }\n\nmain :: function() (named, bool, bool, named) {\n    a := named { .name = \"ann\", .count = 1 }\n    b := a\n    b.name += \"e\"\n    c := named { .name = \"ann\", .count = 1 }\n"
         "    return b, a == c, a == b, named{}\n}\n",
         "returned named { \"anne\", 1 }, true, false, named { \"\", 0 }"},
        {"a string in an enum's payload and an optional",
         "token :: enum { word(text string), number(value int) }\n\nshow :: function(t token) string {\n    return match t {\n        .word(text) => text + \"!\"\n        .number(value) => \"#\"\n    }\n}\n\n"
         "main :: function() (string, string, ?string, string) {\n    maybe := ?string{}\n    maybe = \"some\"\n    empty := ?string{}\n"
         "    return show(token.word(\"hi\")), show(token.number(4)), maybe, (empty ?? \"none\") + (maybe ?? \"\")\n}\n",
         "returned \"hi!\", \"#\", ?string { \"some\", true }, \"nonesome\""},
        {"R20's slices",
         "main :: function() (string, string, string, string, string, string) {\n    word := \"héllo\"\n    return word[0 ..= 2], word[3 ..< 6], word[6 ..< 6], word[0 ..= -1], word[1 ..< 3], word[0 ..< 0]\n}\n",
         "returned \"hé\", \"llo\", \"\", \"\", \"é\", \"\""},
        {"a loop's string kept as it began",
         "main :: function() (string, int, int) {\n    text := \"abc\"\n    seen := 0\n    sum := 0\n    for character in text {\n        sum += character\n        text = \"xyz\"\n        text += \"x\"\n        seen++\n    }\n    return text, seen, sum\n}\n",
         "returned \"xyzx\", 3, 294"},
        {"a loop over the empty string, and a break",
         "main :: function() (int, int) {\n    empty := 0\n    for character in \"\" {\n        empty++\n    }\n    first := 0\n    for character in \"zy\" {\n        first = character\n        break\n    }\n    return empty, first\n}\n",
         "returned 0, 122"},
        {"byte past the end", "main :: function() uint8 {\n    word := \"hi\"\n    return word.byte(2)\n}\n", "trapped with index_out_of_bounds at 3:12"},
        {"byte below 0", "main :: function() uint8 {\n    word := \"hi\"\n    at := -1\n    return word.byte(at)\n}\n", "trapped with index_out_of_bounds at 4:12"},
        {"10's slice inside a character", "main :: function() string {\n    word := \"héllo\"\n    return word[0 ..< 2]\n}\n", "trapped with string_boundary at 3:12"},
        {"R20's start inside a character", "main :: function() string {\n    word := \"héllo\"\n    return word[2 ..< 3]\n}\n", "trapped with string_boundary at 3:12"},
        {"R20's empty slice inside a character", "main :: function() string {\n    word := \"héllo\"\n    return word[2 ..< 2]\n}\n", "trapped with string_boundary at 3:12"},
        {"R20's slice ending past the string", "main :: function() string {\n    word := \"hello\"\n    return word[1 ..= 5]\n}\n", "trapped with index_out_of_bounds at 3:12"},
        {"R20's slice backwards", "main :: function() string {\n    word := \"hello\"\n    return word[3 ..< 1]\n}\n", "trapped with index_out_of_bounds at 3:12"},
        {"R20's slice starting past the string", "main :: function() string {\n    word := \"hello\"\n    return word[6 ..< 6]\n}\n", "trapped with index_out_of_bounds at 3:12"},
        // R11: a trap in a callee, with strings in its frame and its callers', every one released.
        {"a trap releases every frame's strings",
         "deep :: function(text string, depth int) uint8 {\n    held := text + \"!\"\n    if depth == 0 {\n        return held.byte(99)\n    }\n    return deep(held, depth - 1)\n}\n\n"
         "main :: function() uint8 {\n    first := \"a\"\n    first += \"b\"\n    return deep(first, 3)\n}\n",
         "trapped with index_out_of_bounds at 4:16"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void string_methods_and_text_forms_run(test::context_t *context)
{
    // 05-2: 10's methods, by core's routines, at their edges ("" everywhere, at 0; a character of two bytes before the
    // match; no blank left or none at all), and interpolation at run time, each kind's text form, a specifier, and a
    // distinct type over a distinct type and over a struct written as conversions around their bases (R25).
    const _row_t ROWS[] = {
        {"10's methods",
         "main :: function() (?int, ?int, ?int, bool, bool, bool, bool, bool, string, string, string) {\n    word := \"h\xc3\xa9llo w\xc3\xb6rld\"\n    blank := \" \\t\\n\\r \"\n"
         "    return word.find(\"llo\"), word.find(\"\"), word.find(\"xyz\"), word.contains(\"w\xc3\xb6\"), word.contains(\"\"), word.starts_with(\"h\xc3\xa9\"), word.ends_with(\"ld\"), \"\".ends_with(\"a\"), \"  a b \\n\".trim(), blank.trim(), word.trim()\n}\n",
         "returned ?int { 3, true }, ?int { 0, true }, ?int { 0, false }, true, true, true, true, false, \"a b\", \"\", \"h\xc3\xa9llo w\xc3\xb6rld\""},
        {"a string in parentheses kept from its method's argument",
         "main :: function() (bool, ?int) {\n    text := \"ab\"\n    found := (text).contains(grow(&mutable text))\n    return found, text.find(\"b\")\n}\n\ngrow :: function(&mutable text string) string {\n    text += \"c\"\n    return \"c\"\n}\n",
         "returned false, ?int { 1, true }"},
        {"text forms made at run time",
         "point :: struct { x int, y int }\nmeters :: distinct float64\naltitude :: distinct meters\nspot :: distinct point\nlevel :: enum { low, high }\nshape :: enum { circle(radius float), dot }\n\n"
         "main :: function() (string, string, string) {\n    p := point { .x = 1, .y = 2 }\n    m := meters(2.5)\n    a := altitude(m)\n    s := spot(p)\n    n := 7\n    named := \"a\\\"b\"\n    maybe := checked_add(int8(1), int8(2))\n    nested := maybe2(3)\n"
         "    return \"{a} {s} {n:03} {m} {level.high} {shape.circle(1.5)}\", \"x{p.x:x}y{named}{maybe}\", \"{nested} {p}\"\n}\n\nmaybe2 :: function(value int) ??int {\n    inner := ?int{}\n    inner = value\n    return inner\n}\n",
         "returned \"altitude(meters(2.5)) spot(point { .x = 1, .y = 2 }) 007 meters(2.5) level.high shape.circle(1.5)\", \"x1ya\"b3\", \"some(3) point { .x = 1, .y = 2 }\""},
        {"a string's methods through `?.` (AQ142)",
         "main :: function() (?int, ?uint8, ?int, ?bool, ?bool, ?bool, ?string, ?int, ?int, ?string) {\n    empty := ?string{}\n    full := ?string{}\n    full = \" ab c \"\n"
         "    return full?.length(), full?.byte(1), full?.find(\"b\"), full?.contains(\"b\"), full?.starts_with(\" a\"), full?.ends_with(\"x\"), full?.trim(), empty?.length(), empty?.find(\"b\"), empty?.trim()\n}\n",
         "returned ?int { 6, true }, ?uint8 { 97, true }, ?int { 2, true }, ?bool { true, true }, ?bool { true, true }, ?bool { false, true }, ?string { \"ab c\", true }, ?int { 0, false }, ?int { 0, false }, ?string { \"\", false }"},
        {"a string's methods through `?.`, each with `??` after it (AQ142)",
         "main :: function() int {\n    maybe := ?string{}\n    empty := maybe?.length() ?? -1\n    maybe = \" ab c \"\n"
         "    total := (maybe?.length() ?? 0) + int(maybe?.byte(1) ?? 0) + (maybe?.find(\"b\") ?? -5)\n    total += if maybe?.contains(\"b\") ?? false then 100 else 0\n"
         "    total += if maybe?.starts_with(\" a\") ?? false then 1000 else 0\n    total += if maybe?.ends_with(\"x\") ?? false then 7 else 0\n"
         "    total += (maybe?.trim() ?? \"\").length() * 10000\n    return total + empty\n}\n",
         "returned 41204"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

static const char STRINGS_PROGRAM[] = "holder :: struct { count int }\n\n"
                                      "main :: function() (string, bool, uint8, ?string, int, string) {\n    a := \"ab\"\n    b := a + \"c\"\n    b += a\n    c := b\n    maybe := ?string{}\n    maybe = c\n"
                                      "    s := b[0 ..< 1]\n    h := holder{}\n    count := h.count\n    for character in a {\n        count += character\n    }\n"
                                      "    return s, a < b, b.byte(0), maybe, count + b.length(), c\n}\n";

enum class _broken_string_t : uint32_t
{
    ordering = 0,
    piece,
    into_optional,
    slice_immediate,
    read_of_no_string,
    move_into_optional,
    append_reads,
};

static uint32_t _nth(const ir::function_t *function, ir::opcode_t opcode, uint32_t nth)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode && nth-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// The first local of `type`, a struct, or of a string when `string`, or of an optional of one when `optional`.
static uint32_t _local(const ir::program_t *program, const ir::function_t *function, bool string, bool optional)
{
    for (uint32_t slot = 1; slot < function->slots.count; slot++)
    {
        const ir::slot_t &row = function->slots.data[slot];
        bool is = optional ? ir::is_optional(program, row.type) : (string ? ir::is_string(program, row.type) : !ir::is_string(program, row.type) && !ir::is_optional(program, row.type));
        if (row.kind == ir::slot_kind_t::local && is)
        {
            return slot;
        }
    }
    return UINT32_MAX;
}

// An instruction's access at `index` pointed at `slot` through `count` field indices, appended to the path.
static bool _point(ir::function_t *function, uint32_t instruction, uint32_t index, uint32_t slot, const uint32_t *path, uint32_t count)
{
    ir::access_t &access = function->accesses.data[function->instructions.data[instruction].first_access + index];
    access.slot = slot;
    access.first_index = function->path.count;
    access.index_count = count;
    bool kept = true;
    for (uint32_t at = 0; at < count && kept; at++)
    {
        kept = core::push(&function->path, path[at]);
    }
    return kept;
}

// Breaks `main` in one way; false when it lacks what that needs.
static bool _break_string(ir::program_t *program, uint32_t entry, _broken_string_t broken)
{
    ir::function_t *main = &program->functions.data[entry];
    uint32_t holder = _local(program, main, false, false);
    uint32_t maybe = _local(program, main, false, true);
    const uint32_t value[] = {ir::OPTIONAL_PAYLOAD, 0};
    uint32_t found = UINT32_MAX;
    switch (broken)
    {
    case _broken_string_t::ordering:
        // `a < b` of two records that are no strings.
        found = _nth(main, ir::opcode_t::string_less, 0);
        return found != UINT32_MAX && holder != UINT32_MAX && _point(main, found, 0, holder, nullptr, 0) && _point(main, found, 1, holder, nullptr, 0);
    case _broken_string_t::piece:
        found = _nth(main, ir::opcode_t::string_append, 0);
        return found != UINT32_MAX && holder != UINT32_MAX && _point(main, found, 1, holder, nullptr, 0);
    case _broken_string_t::into_optional:
        found = _nth(main, ir::opcode_t::string_append, 0);
        return found != UINT32_MAX && maybe != UINT32_MAX && _point(main, found, 0, maybe, value, 2);
    case _broken_string_t::slice_immediate:
        found = _nth(main, ir::opcode_t::string_slice, 0);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].immediate = 2;
        }
        return found != UINT32_MAX;
    case _broken_string_t::read_of_no_string:
        found = _nth(main, ir::opcode_t::string_byte, 0);
        return found != UINT32_MAX && holder != UINT32_MAX && _point(main, found, 0, holder, nullptr, 0);
    case _broken_string_t::move_into_optional:
        // `c := b` a move into the optional's value.
        found = _nth(main, ir::opcode_t::copy, 0);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].opcode = ir::opcode_t::move;
        }
        return found != UINT32_MAX && maybe != UINT32_MAX && _point(main, found, 0, maybe, value, 2);
    case _broken_string_t::append_reads:
        // `c := b` an append to `c`, which nothing has written yet: an append reads its destination.
        found = _nth(main, ir::opcode_t::copy, 0);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].opcode = ir::opcode_t::string_append;
        }
        return found != UINT32_MAX;
    }
    return false;
}

void the_verifier_refuses_broken_string_forms(test::context_t *context)
{
    // The string forms' rules (005/05 R2, R4): each access a string, an ordering of strings alone, a slice's
    // immediate its `..=`, no write into an optional, and an append a read of its destination as well as a write;
    // each broken alone in the program the builder made, the first violation naming its rule, the program itself
    // verifying.
    struct row_t
    {
        _broken_string_t broken;
        const char *rule;
    };
    const row_t ROWS[] = {
        {_broken_string_t::ordering, "a string ordering compares no strings"},
        {_broken_string_t::piece, "a string's operation reaches no string"},
        {_broken_string_t::into_optional, "a string's operation writes into an optional or an enum, which only their whole writes do"},
        {_broken_string_t::slice_immediate, "a slice's offsets are not of one integer type, or its immediate is neither 0 nor 1"},
        {_broken_string_t::read_of_no_string, "it reads no string, or its offset or results are not of the types its form holds"},
        {_broken_string_t::move_into_optional, "a copy writes into an optional, which only its whole writes do"},
        {_broken_string_t::append_reads, "it reads, or writes a field of, a slot no whole write of it dominates"},
    };
    built_program_t built = {};
    build_text(context->allocator, STRINGS_PROGRAM, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.entry >= 0);
    destroy(&built);
    for (const row_t &row : ROWS)
    {
        build_text(context->allocator, STRINGS_PROGRAM, &built);
        uint32_t entry = static_cast<uint32_t>(built.ir.entry);
        bool broken = built.built && _break_string(&built.ir, entry, row.broken);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool passed = ir::verify(&built.ir, entry, &message) == ir::verified_t::held;
        uint32_t at = 0;
        bool named = !passed && core::find(core::view(&message), core::text(row.rule), &at);
        if (!broken || !named)
        {
            printf("string rule %u (%s): %s%.*s\n", static_cast<uint32_t>(row.broken), row.rule, broken ? "" : "not broken; ", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, broken && named);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}
