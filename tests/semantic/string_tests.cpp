// tests/semantic/string_tests.cpp - strings in the checker (plans/005-data 05, R1, R9; 05-1): `string` in every place
// a type goes, its literals the program's constants, `+` and `+=`, the comparisons by bytes, constants folded,
// `length()` and `byte(i)`, slices and E1001, iteration by code point; interpolation's parts and specifiers, and a
// constant one folded to its text (R7, R25, R26; 05-2); what 05-2 and 06 hold left unsupported. The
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
    // `+`, the comparisons and `length()` of constants folded; an interpolation made at run time `strings` until the
    // IR's (05-2).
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
    // (05-2), each argument a string (E0316) and counted (E0505); `split` 06's (R8), any other name E0604.
    const program_case_t PROGRAMS[] = {
        _one("length and byte", "main :: function() (int, uint8) {\n    text := \"abc\"\n    return text.length(), text.byte(1)\n}\n", ""),
        _one("byte of a string", "main :: function() uint8 {\n    text := \"abc\"\n    return text.byte(\"x\")\n}\n", "E0316 main.pyco:3 `\"x\"`\n"),
        _one("length of one", "main :: function() int {\n    text := \"abc\"\n    return text.length(1)\n}\n", "E0505 main.pyco:3 `text.length(1)`\n"),
        _one("length not called", "main :: function() int {\n    text := \"abc\"\n    step := text.length\n    return 0\n}\n", "E1202 main.pyco:3 `text.length`\n"),
        _one("an index", "main :: function() uint8 {\n    text := \"abc\"\n    return text[0]\n}\n", "E1001 main.pyco:3 `text[0]`\n  note `byte(i)` gives a byte, and `for character in text` its characters\n"),
        _one("slices", "main :: function() (string, string) {\n    text := \"abc\"\n    return text[0 ..< 1], text[1 ..= 2]\n}\n", ""),
        _one("a slice by a bound that is no integer (R24)", "main :: function() string {\n    text := \"abc\"\n    return text[0.5 ..< 1]\n}\n", "E0409 main.pyco:3 `0.5 ..< 1`\n"),
        _one("slices by offsets of any one integer type (R24)", "main :: function() (string, string) {\n    text := \"abc\"\n    first := uint16(1)\n    return text[first ..= 2], text[int64(0) ..< int64(1)]\n}\n", ""),
        _one("a slice by offsets of two types (R24)", "main :: function() string {\n    text := \"abc\"\n    first := uint16(1)\n    return text[first ..< int64(2)]\n}\n",
             "E0301 main.pyco:4 `first ..< int64(2)`\n  label main.pyco:4 `first` this is `uint16`\n  label main.pyco:4 `int64(2)` this is `int64`\n"),
        _one("characters", "main :: function() int {\n    total := 0\n    for character in \"aé\" {\n        total += character\n    }\n    for offset, character in \"ab\" {\n        total += offset + character\n    }\n    return total\n}\n", ""),
        _one("a reference loop", "main :: function() int {\n    for &character in \"ab\" {\n    }\n    return 0\n}\n", "E1006 main.pyco:2 `&`\n"),
        _one("a mutable reference loop", "main :: function() int {\n    for &mutable character in \"ab\" {\n    }\n    return 0\n}\n", "E1006 main.pyco:2 `&`\n"),
        _one("10's methods", "main :: function() (?int, bool, bool, bool, string) {\n    text := \"abc\"\n    return text.find(\"b\"), text.contains(\"b\"), text.starts_with(\"a\"), text.ends_with(\"c\"), text.trim()\n}\n", ""),
        _one("a method's argument no string", "main :: function() bool {\n    return \"abc\".contains(1)\n}\n", "E0316 main.pyco:2 `1`\n"),
        _one("a method's arguments miscounted", "main :: function() (string, bool) {\n    return \"abc\".trim(\"a\"), \"abc\".ends_with()\n}\n", "E0505 main.pyco:2 `\"abc\".trim(\"a\")`\nE0505 main.pyco:2 `\"abc\".ends_with()`\n"),
        _one("split", "main :: function() int {\n    parts := \"a,b\".split(\",\")\n    return parts.length()\n}\n", ""),
        _one("no such method", "main :: function() int {\n    return \"abc\".size()\n}\n", "E0604 main.pyco:2 `size`\n"),
        _one("methods through `?.` (AQ142)", "main :: function() (?int, ?uint8, ?int, ?bool, ?string) {\n    maybe := ?string{}\n    return maybe?.length(), maybe?.byte(0), maybe?.find(\"a\"), maybe?.ends_with(\"a\"), maybe?.trim()\n}\n", ""),
        _one("no such method through `?.`", "main :: function() ?int {\n    maybe := ?string{}\n    return maybe?.size()\n}\n", "E0604 main.pyco:3 `size`\n"),
        _one("a method's argument through `?.` no string", "main :: function() ?bool {\n    maybe := ?string{}\n    return maybe?.contains(1)\n}\n", "E0316 main.pyco:3 `1`\n"),
        _one("a constant's `?.` length", "MAYBE :: ?string{}\nSIZE :: MAYBE?.length() ?? 7\n\nmain :: function() int {\n    return SIZE\n}\n", ""),
        _one("a constant's slices folded", "NAME :: \"héllo\"\nSHORT :: NAME[0 ..< 3]\nALL :: NAME[0 ..= 5]\nNONE :: NAME[6 ..< 6]\nSIZE :: SHORT.length()\n\nmain :: function() (string, string, string, int) {\n    INNER :: NAME[3 ..< 5]\n    return SHORT, ALL, NONE + INNER, SIZE\n}\n", ""),
        _one("a constant's slice past it", "NAME :: \"abc\"\nPAST :: NAME[1 ..< 4]\nBACK :: NAME[2 ..< 1]\nLOW :: NAME[-1 ..< 1]\n\nmain :: function() string {\n    return PAST + BACK + LOW\n}\n", "E1802 main.pyco:2 `NAME[1 ..< 4]`\nE1802 main.pyco:3 `NAME[2 ..< 1]`\nE1802 main.pyco:4 `NAME[-1 ..< 1]`\n"),
        _one("a constant's slice to the last int", "NAME :: \"abc\"\nALL :: NAME[0 ..= 2147483647]\nTOP :: NAME[2147483647 ..= 2147483647]\n\nmain :: function() string {\n    return ALL + TOP\n}\n", "E1802 main.pyco:2 `NAME[0 ..= 2147483647]`\nE1802 main.pyco:3 `NAME[2147483647 ..= 2147483647]`\n"),
        _one("a constant's slice inside a character", "NAME :: \"héllo\"\nSTART :: NAME[2 ..< 3]\nEND :: NAME[0 ..= 1]\n\nmain :: function() string {\n    return START + END\n}\n", "E1802 main.pyco:2 `NAME[2 ..< 3]`\nE1802 main.pyco:3 `NAME[0 ..= 1]`\n"),
        _one("string patterns", "export pick :: function(text string) (int, bool) {\n    n := match text {\n        \"a\" | \"b\" => 1\n        \"\" => 2\n        r\"c\" => 3\n        _ => 0\n    }\n    return n, text is \"x\" | \"y\"\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("a string match with no `_`", "export pick :: function(text string) int {\n    return match text {\n        \"a\" => 1\n        \"b\" => 2\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0704 main.pyco:2 `match`\n  note missing: every other string\n"),
        _one("a string matched twice", "export pick :: function(text string) int {\n    return match text {\n        \"a\" => 1\n        r\"a\" | \"b\" => 2\n        _ => 0\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n", "W0701 main.pyco:4 `r\"a\"`\n"),
        _one("a string against an int", "export pick :: function(n int, text string) int {\n    first := match n {\n        \"a\" => 1\n        _ => 0\n    }\n    second := match text {\n        1 => 1\n        .red => 2\n        0 ..= 3 => 3\n        _ => 0\n    }\n    return first + second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0706 main.pyco:3 `\"a\"`\nE0706 main.pyco:7 `1`\nE0706 main.pyco:8 `.red`\nE0706 main.pyco:9 `0 ..= 3`\n"),
        _one("a constant string subject", "WORD :: \"b\"\n\nmain :: function() int {\n    return match WORD {\n        \"a\" => 1\n        \"b\" => 2\n        _ => 3\n    }\n}\n", ""),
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

void interpolations_check_their_parts(test::context_t *context)
{
    // R7: each interpolation's value checked, an untyped constant taking its default type; E1004 for a function's
    // value, once M4 has one; a specifier held to 10's grammar (E1002), to the value's type at its first part that does
    // not suit (E1003: padding and width for integers and floats, a precision and `e` for floats, `x` and `b` for
    // integers, none for anything else), and R26's 65,535 at the width and at the precision, each its own E9921.
    const program_case_t PROGRAMS[] = {
        _one("every specifier that suits", "main :: function() string {\n    ratio := 2.0 / 3.0\n    n := uint8(7)\n    return \"{ratio:.2} {255:x} {5:b} {7:03} {-5:03} {1234.5:e} {ratio:8.3} {n:08b} {ratio:.3e} {ratio:} {n:0}\"\n}\n", ""),
        _one("not a specifier", "main :: function() string {\n    return \"{1:q}\" + \"{1:.}\" + \"{1:5x5}\" + \"{1:-5}\" + \"{1: 5}\"\n}\n",
             "E1002 main.pyco:2 `q`\nE1002 main.pyco:2 `.`\nE1002 main.pyco:2 `5x5`\nE1002 main.pyco:2 `-5`\nE1002 main.pyco:2 ` 5`\n"),
        _one("Python's spelling", "main :: function() string {\n    ratio := 0.5\n    return \"{ratio:.2f}\" + \"{7:5d}\" + \"{7:d}\"\n}\n", "E1002 main.pyco:3 `.2f`\nE1002 main.pyco:3 `5d`\nE1002 main.pyco:3 `d`\n"),
        _one("a part that does not suit", "point :: struct { x int }\npriority :: enum { low, high }\nmeters :: distinct float64\n\nmain :: function() string {\n    ratio := 0.5\n    text := \"a\"\n    return \"{ratio:x}{ratio:b}{3:e}{3:.2}{text:5}{true:05}{point { .x = 1 }:x}{priority.high:3}{meters(2.0):.1}{text:.2x}\"\n}\n",
             "E1003 main.pyco:8 `x`\nE1003 main.pyco:8 `b`\nE1003 main.pyco:8 `e`\nE1003 main.pyco:8 `.2`\nE1003 main.pyco:8 `5`\nE1003 main.pyco:8 `05`\nE1003 main.pyco:8 `x`\nE1003 main.pyco:8 `3`\nE1003 main.pyco:8 `.1`\nE1003 main.pyco:8 `.2`\n"),
        _one("the limit's edge", "main :: function() string {\n    ratio := 0.5\n    return \"{7:65535}{ratio:.65535}{7:065535}\"\n}\n", ""),
        _one("past the limit", "main :: function() string {\n    ratio := 0.5\n    return \"{7:65536}{ratio:.65536}{ratio:065536.65536e}{7:99999999999999999999}\"\n}\n",
             "E9921 main.pyco:3 `65536`\nE9921 main.pyco:3 `.65536`\nE9921 main.pyco:3 `065536`\nE9921 main.pyco:3 `.65536`\nE9921 main.pyco:3 `99999999999999999999`\n"),
        // A part past the limit is that error alone, and a later part that does not suit is still E1003.
        _one("past the limit and not suiting", "main :: function() string {\n    return \"{true:70000}{7:70000.2}\"\n}\n", "E9921 main.pyco:2 `70000`\nE9921 main.pyco:2 `70000`\nE1003 main.pyco:2 `.2`\n"),
        // A function's value has no text form (E1004, plans/006-abstraction 01).
        _one("a function's value", "helper :: function() int {\n    return 1\n}\n\nmain :: function() string {\n    return \"{helper}\"\n}\n", "E1004 main.pyco:6 `helper`\n"),
        _one("an untyped float takes float", "WIDE :: 1e40\n\nmain :: function() string {\n    return \"{WIDE}\"\n}\n", "E0304 main.pyco:4 `WIDE`\n"),
        _one("an error inside", "main :: function() string {\n    return \"{missing:x} {1 + true}\"\n}\n", "E0202 main.pyco:2 `missing`\nE0302 main.pyco:2 `1 + true`\n"),
        _one("a value made at run time", "main :: function() string {\n    n := 1\n    return \"{n:x}\"\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // E1002's machine fix for Python's spelling drops its last letter, and the `:` when nothing is left.
    struct fix_t
    {
        const char *text;
        const char *fixed;
    };
    const fix_t FIXES[] = {
        {"main :: function() string {\n    return \"{0.5:.2f}\"\n}\n", "machine `drop the last letter`\nmain :: function() string {\n    return \"{0.5:.2}\"\n}\n"},
        {"main :: function() string {\n    return \"{7:d}\"\n}\n", "machine `drop the last letter`\nmain :: function() string {\n    return \"{7}\"\n}\n"},
    };
    for (const fix_t &fix : FIXES)
    {
        const program_file_t files[] = {{"main.pyco", fix.text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool fixed = fixed_text(&compiled, 0, &out) && same_text(core::view(&out), fix.fixed);
        if (!fixed)
        {
            printf("E1002's fix gave:\n%.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, fixed);
        core::destroy(&out.bytes);
        destroy_program(&compiled);
    }
}

void interpolations_fold_to_text_forms(test::context_t *context)
{
    // R9: an interpolation of constants folds, by the checker's writer of 10's text forms (R25): scalars by core's
    // formatter and the specifier, a string as its text directly and quoted inside a value, a struct, an enum's case
    // and its payload, an optional, a distinct type, another module's type with its path, and an array, the empty one
    // with its type, another module's with its path (005/06 R12, AQ169). An instance's name writes its arguments so
    // too, a function's as a type's and an interface as any other (AQ573).
    const program_file_t files[] = {
        {"main.pyco", "import geometry\n\npoint :: struct { x int, y int }\nmarker :: struct {}\nlabelled :: struct { name string, at point }\npriority :: enum { low, high = 5 }\nshape :: enum { circle(radius float), dot }\nmeters :: distinct float64\naltitude :: distinct meters\nspot :: distinct point\nnamed :: distinct string\n"
                      "QUOTE :: \"a\\\"b\\\\c\\n\"\n"
                      "SCALARS :: \"{1} {2.5} {true} {-5:03} {255:x} {-255:x} {5:b} {1234.5:e} {0.5:.3} {uint8(200)} {int8(-3):4} {1.0 / 3.0} {float64(1.0) / 3.0}\"\n"
                      "TEXTS :: \"<{QUOTE}> {labelled { .name = QUOTE, .at = point { .x = 1, .y = -2 } }} {marker{}}\"\n"
                      "CASES :: \"{priority.high} {priority.low} {shape.circle(2.0)} {shape.dot}\"\n"
                      "OPTIONS :: \"{checked_add(int8(1), int8(2))} {checked_add(int8(127), int8(1))}\"\n"
                      "DISTINCT :: \"{meters(2.5)} {named(QUOTE)} {altitude(meters(2.5))} {spot(point { .x = 1, .y = 2 })}\"\n"
                      "PATHS :: \"{geometry.spot { .x = 1 }} {geometry.side.left}\"\n"
                      "ARRAYS :: \"{[geometry.spot { .x = 1 }]} {[]geometry.spot{}} {[]?geometry.spot{}} {[][]int{}} {[[1], []int{}]}\"\n"
                      "length_of :: function[T](given []T) int {\n    return given.length()\n}\n\nused :: function() int {\n    return length_of([geometry.spot { .x = 1 }]) + length_of([]geometry.sized{})\n}\n"
                      "\nmain :: function() int {\n    return SCALARS.length() + TEXTS.length() + CASES.length() + OPTIONS.length() + DISTINCT.length() + PATHS.length() + ARRAYS.length() + used()\n}\n"},
        {"geometry.pyco", "export spot :: struct { x int }\nexport side :: enum { left, right }\nexport sized :: interface { size :: function() int }\n"},
    };
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "", "the constants"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "SCALARS", "\"1 2.5 true -05 ff -ff 101 1.2345e+03 0.500 200   -3 0.33333334 0.3333333333333333\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "TEXTS", "\"<a\\\"b\\\\c\\n> labelled { .name = \\\"a\\\\\\\"b\\\\\\\\c\\\\n\\\", .at = point { .x = 1, .y = -2 } } marker {}\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "CASES", "\"priority.high priority.low shape.circle(2.0) shape.dot\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "OPTIONS", "\"3 none\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "DISTINCT", "\"meters(2.5) named(\\\"a\\\\\\\"b\\\\\\\\c\\\\n\\\") altitude(meters(2.5)) spot(point { .x = 1, .y = 2 })\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "PATHS", "\"geometry.spot { .x = 1 } geometry.side.left\""));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "ARRAYS", "\"[geometry.spot { .x = 1 }] []geometry.spot{} []?geometry.spot{} [][]int{} [[1], []int{}]\""));
    uint32_t named = 0;
    for (uint32_t index = 0; index < compiled.model.instance_tables.count; index++)
    {
        const semantic::file_model_t &table = compiled.model.instance_tables.data[index];
        core::string_view_t name = {.data = compiled.model.instance_names.data + table.name_first, .length = table.name_length};
        named += same_text(name, "length_of[geometry.spot]") || same_text(name, "length_of[geometry.sized]") ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, named, 2u);
    destroy_program(&compiled);
}

void text_forms_are_held_to_their_limit(test::context_t *context)
{
    // R26: the writer holds the text to its limit after each piece, and past it gives `too_long` with the builder as
    // it was; at the limit exactly the text is written. A string inside a value goes 64 KiB at a time, so the builder
    // never passes the limit by more than a piece, however long the string.
    core::string_builder_t long_text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append(&long_text, core::text("point :: struct { x int, name string }\n\nLONG :: \"")) && core::append_repeated(&long_text, 'a', 300000) &&
                                     core::append(&long_text, core::text("\"\nSPOT :: point { .x = 12, .name = LONG }\n\nmain :: function() int {\n    return SPOT.x\n}\n")) && core::append_byte(&long_text, '\0'));
    const program_file_t files[] = {{"main.pyco", long_text.bytes.data}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_REQUIRE(context, lists_as(context, &compiled, "", "a long field"));
    semantic::symbol_t spot = {0};
    for (uint32_t index = compiled.model.first_declared; index < compiled.model.symbols.count; index++)
    {
        const semantic::symbol_row_t &row = semantic::symbol(&compiled.model, {index});
        if (row.kind == semantic::symbol_kind_t::constant && same_text(core::text_of(&compiled.interner, row.name), "SPOT"))
        {
            spot = {index};
        }
    }
    PYCO_SCRIPT_REQUIRE(context, spot._value != 0);
    const semantic::symbol_row_t &row = semantic::symbol(&compiled.model, spot);
    const uint64_t whole = 26 + 300000 + 3; // `point { .x = 12, .name = "`, the string, `" }`
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append(&out, core::text(">")));
    semantic::text_form_t written = semantic::append_text_form(&out, &compiled.model, &compiled.program, &compiled.interner, row.type, row.value, nullptr, UINT64_MAX);
    PYCO_SCRIPT_CHECK(context, written == semantic::text_form_t::written);
    uint64_t length = out.bytes.count;
    PYCO_SCRIPT_CHECK_EQUAL(context, length, uint64_t{1} + whole);
    // At its own length it fits; one byte short, and short by more than a piece, it is too long, the builder as it was.
    out.bytes.count = 1;
    PYCO_SCRIPT_CHECK(context, semantic::append_text_form(&out, &compiled.model, &compiled.program, &compiled.interner, row.type, row.value, nullptr, length) == semantic::text_form_t::written);
    PYCO_SCRIPT_CHECK_EQUAL(context, uint64_t{out.bytes.count}, length);
    const uint64_t shorter[] = {length - 1, length - 70000, 10, 1};
    for (uint64_t limit : shorter)
    {
        out.bytes.count = 1;
        bool held = semantic::append_text_form(&out, &compiled.model, &compiled.program, &compiled.interner, row.type, row.value, nullptr, limit) == semantic::text_form_t::too_long && out.bytes.count == 1;
        PYCO_SCRIPT_CHECK(context, held);
    }
    core::destroy(&out.bytes);
    destroy_program(&compiled);
    core::destroy(&long_text.bytes);
}
