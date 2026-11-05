// tests/semantic/string_tests.cpp - strings in the checker (plans/005-data 05, R1, R9; 05-1): `string` in every place
// a type goes, its literals the program's constants, `+` and `+=`, the comparisons by bytes, constants folded,
// `length()` and `byte(i)`, slices and E1001, iteration by code point; what 05-2 and 06 hold left unsupported. The
// examples of 10 are the spec suite's; these hold what no example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void strings_are_values_of_their_own(test::context_t *context)
{
    // R1: `string` as a type everywhere, its literals constants, `+` (E0302, E0301), the comparisons by bytes; R9:
    // `+`, the comparisons and `length()` of constants folded; an interpolation `strings` until R16 is ruled.
    const program_case_t PROGRAMS[] = {
        _one("strings everywhere a type goes", "point :: struct { name string, label string = \"none\" }\nproblem :: enum { bad(why string), lost }\nGREETING :: \"hi\"\n\ntake :: function(text string, maybe ?string) string or problem {\n    if text == \"\" {\n        fail problem.bad(\"empty\")\n    }\n    return text + (maybe ?? GREETING)\n}\n\nmain :: function() string {\n    p := point{}\n    return (take(p.label, none) ?? \"\") + p.name + string{}\n}\n", ""),
        _one("joined", "main :: function() string {\n    a := \"x\"\n    a += \"y\"\n    return a + \"z\" + a\n}\n", ""),
        _one("another operator", "main :: function() string {\n    a := \"x\"\n    return a - \"y\"\n}\n", "E0302 main.pyco:3 `a - \"y\"`\n"),
        _one("a string beside an int", "main :: function() string {\n    a := \"x\"\n    return a + 1\n}\n", "E0301 main.pyco:3 `a + 1`\n  label main.pyco:3 `a` this is `string`\n  label main.pyco:3 `1` this is `untyped integer`\n"),
        _one("compared", "main :: function() bool {\n    a := \"x\"\n    return a == \"x\" && a != \"y\" && a < \"y\" && a <= \"x\" && \"z\" > a && a >= a\n}\n", ""),
        _one("constants folded", "JOINED :: \"ab\" + \"c\"\nLESS :: \"ab\" < \"b\"\nSIZE :: \"héllo\".length()\n\nmain :: function() (string, bool, int) {\n    return JOINED, LESS, SIZE\n}\n", ""),
        _one("an interpolation", "main :: function() string {\n    n := 1\n    return \"{n}\"\n}\n", ""),
        _one("string{} with a value", "main :: function() string {\n    return string { .length = 1 }\n}\n", "E0604 main.pyco:2 `length`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void joined_strings_stay_below_their_limit(test::context_t *context)
{
    // R17: E9920's test, two lengths summed in 64 bits before any byte is built, held at its boundary with lengths no
    // program here could build: 2^31 - 1 bytes in all fits, 2^31 does not, and neither do two near 2^32.
    PYCO_SCRIPT_CHECK(context, semantic::joined_string_fits(0, 0));
    PYCO_SCRIPT_CHECK(context, semantic::joined_string_fits((uint64_t{1} << 30) - 1, uint64_t{1} << 30));
    PYCO_SCRIPT_CHECK(context, !semantic::joined_string_fits(uint64_t{1} << 30, uint64_t{1} << 30));
    PYCO_SCRIPT_CHECK(context, !semantic::joined_string_fits((uint64_t{1} << 31) - 1, 1));
    PYCO_SCRIPT_CHECK(context, !semantic::joined_string_fits(UINT32_MAX, UINT32_MAX));
}

void strings_give_their_bytes_and_characters(test::context_t *context)
{
    // 10: `length()` and `byte(i)` (E0505, E0316), a method not called (12's), `text[i]` E1001 with its note, slices
    // by two `int` offsets, `for` by code point with its offset, a reference loop E1006 (R18); 10's other methods
    // 05-2's, `split` 06's (R8), any other name E0604.
    const program_case_t PROGRAMS[] = {
        _one("length and byte", "main :: function() (int, uint8) {\n    text := \"abc\"\n    return text.length(), text.byte(1)\n}\n", ""),
        _one("byte of a string", "main :: function() uint8 {\n    text := \"abc\"\n    return text.byte(\"x\")\n}\n", "E0316 main.pyco:3 `\"x\"`\n"),
        _one("length of one", "main :: function() int {\n    text := \"abc\"\n    return text.length(1)\n}\n", "E0505 main.pyco:3 `text.length(1)`\n"),
        _one("length not called", "main :: function() int {\n    text := \"abc\"\n    step := text.length\n    return 0\n}\n", ""),
        _one("an index", "main :: function() uint8 {\n    text := \"abc\"\n    return text[0]\n}\n", "E1001 main.pyco:3 `text[0]`\n  note `byte(i)` gives a byte, and `for character in text` its characters\n"),
        _one("slices", "main :: function() (string, string) {\n    text := \"abc\"\n    return text[0 ..< 1], text[1 ..= 2]\n}\n", ""),
        _one("a slice of floats", "main :: function() string {\n    text := \"abc\"\n    return text[0.5 ..< 1]\n}\n", "E0305 main.pyco:3 `0.5`\n"),
        _one("characters", "main :: function() int {\n    total := 0\n    for character in \"aé\" {\n        total += character\n    }\n    for offset, character in \"ab\" {\n        total += offset + character\n    }\n    return total\n}\n", ""),
        _one("a reference loop", "main :: function() int {\n    for &character in \"ab\" {\n    }\n    return 0\n}\n", "E1006 main.pyco:2 `&`\n"),
        _one("a mutable reference loop", "main :: function() int {\n    for &mutable character in \"ab\" {\n    }\n    return 0\n}\n", "E1006 main.pyco:2 `&`\n"),
        _one("a later method", "main :: function() bool {\n    return \"abc\".contains(\"b\")\n}\n", ""),
        _one("split", "main :: function() int {\n    parts := \"a,b\".split(\",\")\n    return 0\n}\n", ""),
        _one("no such method", "main :: function() int {\n    return \"abc\".size()\n}\n", "E0604 main.pyco:2 `size`\n"),
        _one("a constant's slices folded", "NAME :: \"héllo\"\nSHORT :: NAME[0 ..< 3]\nALL :: NAME[0 ..= 5]\nNONE :: NAME[6 ..< 6]\nSIZE :: SHORT.length()\n\nmain :: function() (string, string, string, int) {\n    INNER :: NAME[3 ..< 5]\n    return SHORT, ALL, NONE + INNER, SIZE\n}\n", ""),
        _one("a constant's slice past it", "NAME :: \"abc\"\nPAST :: NAME[1 ..< 4]\nBACK :: NAME[2 ..< 1]\nLOW :: NAME[-1 ..< 1]\n\nmain :: function() string {\n    return PAST + BACK + LOW\n}\n", "E1802 main.pyco:2 `NAME[1 ..< 4]`\nE1802 main.pyco:3 `NAME[2 ..< 1]`\nE1802 main.pyco:4 `NAME[-1 ..< 1]`\n"),
        _one("a constant's slice inside a character", "NAME :: \"héllo\"\nSTART :: NAME[2 ..< 3]\nEND :: NAME[0 ..= 1]\n\nmain :: function() string {\n    return START + END\n}\n", "E1802 main.pyco:2 `NAME[2 ..< 3]`\nE1802 main.pyco:3 `NAME[0 ..= 1]`\n"),
        _one("a body's slice of a constant runs", "NAME :: \"abc\"\n\nmain :: function() string {\n    return NAME[1 ..< 4] + \"hé\"[0 ..< 2]\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // E1006's machine fix drops the `&`, and the `mutable` after it.
    const char *const loops[] = {"main :: function() int {\n    for &character in \"ab\" {\n    }\n    return 0\n}\n", "main :: function() int {\n    for &mutable character in \"ab\" {\n    }\n    return 0\n}\n"};
    for (const char *loop : loops)
    {
        const program_file_t files[] = {{"main.pyco", loop}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool fixed = fixed_text(&compiled, 0, &out) && same_text(core::view(&out), "machine `drop the `&``\nmain :: function() int {\n    for character in \"ab\" {\n    }\n    return 0\n}\n");
        if (!fixed)
        {
            printf("E1006's fix gave:\n%.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, fixed);
        core::destroy(&out.bytes);
        destroy_program(&compiled);
    }
}
