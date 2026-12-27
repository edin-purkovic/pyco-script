// tests/semantic/waiting_tests.cpp - constants that wait for a type (03, AQ685, AQ686): what their place's type
// refuses, at the constant or the operation and once, and what no place gives. The values they take are the IR suite's
// (ir/waiting_tests.cpp); a type parameter's constants are generic_tests.cpp's.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// A function of a bool `c`, an int `n`, a uint8 `small` and a float `ratio`, which reads each and then does `text`.
struct refusal_row_t
{
    const char *name;
    const char *result; // the function's result type, before a space, or empty
    const char *text;
    const char *listing;
};

#define KIND "\n  note its constants are integers, so it is integer arithmetic, and a float is expected here: write one as a float, `7.0`, or convert the result, `float(...)`\n"
#define BITS "\n  note its constants are integers, and a float is expected here: convert the result, `float(...)`\n"

static void _refused(test::context_t *context, const refusal_row_t *rows, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++)
    {
        char text[1024];
        snprintf(text, sizeof text, "export at :: function(c bool, n int, small uint8, ratio float) %s{\n    _ = c\n    _ = n\n    _ = small\n    _ = ratio\n    %s\n}\n\nmain :: function() int {\n    return 0\n}\n", rows[index].result, rows[index].text);
        const program_case_t PROGRAM = {.name = rows[index].name, .files = {{"main.pyco", text}}, .count = 1, .listing = rows[index].listing};
        run_programs(context, &PROGRAM, 1, "main", __FILE__, __LINE__);
    }
}

void what_waits_is_refused_where_its_type_refuses_it(test::context_t *context)
{
    // Each constant is held to the type at itself, as one that stood in the place alone (03): out of the type's range
    // E0304, a float in an integer's place E0305, a zero divisor E0306, a count out of range E0307.
    const refusal_row_t ROWS[] = {
        {"an arm past a uint8", "uint8 ", "return small + (if c then -4 else 5)", "E0304 main.pyco:6 `-4`\n"},
        {"both arms past it", "uint8 ", "return if c then 300 else -1", "E0304 main.pyco:6 `300`\nE0304 main.pyco:6 `-1`\n"},
        {"an arm of a match", "uint8 ", "return match n {\n        1 => 7\n        _ => 256\n    }", "E0304 main.pyco:8 `256`\n"},
        {"a float arm beside a uint8", "uint8 ", "return small * (if c then 2.5 else 1)", "E0305 main.pyco:6 `2.5`\n"},
        {"an operand in a chain", "uint8 ", "return 1 + (if c then 7 else 3) + 300 + small", "E0304 main.pyco:6 `300`\n"},
        {"a chain's folded constants", "uint8 ", "return 200 + 100 + (if c then 7 else 3) + small", "E0304 main.pyco:6 `200 + 100`\n"},
        {"an arm no float32 holds", "float ", "return ratio * (if c then 16_777_217 else 1)", "E0304 main.pyco:6 `16_777_217`\n"},
        {"a zero divisor", "int ", "return (if c then 7 else 3) / 0", "E0306 main.pyco:6 `0`\n"},
        {"a count past the type", "uint8 ", "return (if c then 7 else 3) << 8", "E0307 main.pyco:6 `8`\n"},
        {"an element of a compared literal", "bool ", "return [small] == [if c then 7 else 300]", "E0304 main.pyco:6 `300`\n"},
        {"a key of a compared map", "bool ", "return [small: n] == [1: 2, 256: 3]", "E0304 main.pyco:6 `256`\n"},
        {"an arm of a string's place", "string ", "return if c then 7 else 3", "E0316 main.pyco:6 `if c then 7 else 3`\n"},
        {"a bool's place", "bool ", "return (if c then 1 else 0)", "E0316 main.pyco:6 `(if c then 1 else 0)`\n"},
    };
    _refused(context, ROWS, PYCO_SCRIPT_COUNT_OF(ROWS));
}

void integers_that_wait_are_no_floats_division(test::context_t *context)
{
    // AQ686: `/`, `%`, a shift and the bitwise operators of integers that wait are integer arithmetic, so a float's
    // place refuses each at the operation, E0302, wherever it stands in what waits; `+`, `-` and `*` give one value
    // either way and are taken, as is a division with a float in it.
    const refusal_row_t ROWS[] = {
        {"a division", "float ", "return (if c then 7 else 3) / 2", "E0302 main.pyco:6 `(if c then 7 else 3) / 2`" KIND},
        {"a remainder beside a float", "float ", "return ratio + (if c then 7 else 3) % 2", "E0302 main.pyco:6 `(if c then 7 else 3) % 2`" KIND},
        {"a division in an arm", "float ", "return if c then (if n == 1 then 7 else 3) / 2 else 1.5", "E0302 main.pyco:6 `(if n == 1 then 7 else 3) / 2`" KIND},
        {"a division in a chain", "float ", "return ratio * ((if c then 7 else 3) / 2 + 1)", "E0302 main.pyco:6 `(if c then 7 else 3) / 2`" KIND},
        {"a division after a product", "float ", "return (if c then 7 else 3) * 3 / 2", "E0302 main.pyco:6 `(if c then 7 else 3) * 3 / 2`" KIND},
        {"a shift", "float ", "return 1 << n", "E0302 main.pyco:6 `1 << n`" BITS},
        {"a shift of what waits", "float ", "return ratio + ((if c then 7 else 3) >> 1)", "E0302 main.pyco:6 `(if c then 7 else 3) >> 1`" BITS},
        {"a bitwise operator", "float ", "return (if c then 7 else 3) | 8", "E0302 main.pyco:6 `(if c then 7 else 3) | 8`" BITS},
        {"a complement", "float ", "return ~(if c then 7 else 3)", "E0302 main.pyco:6 `~(if c then 7 else 3)`" BITS},
        {"in a literal", "[]float ", "return [ratio, (if c then 7 else 3) / 2]", "E0302 main.pyco:6 `(if c then 7 else 3) / 2`" KIND},
        {"compared with a float", "bool ", "return (if c then 7 else 3) / 2 > 2.5", "E0302 main.pyco:6 `(if c then 7 else 3) / 2`" KIND},
        {"a bitwise operator with a float", "float ", "return (if c then 7 else 3) | 8.0", "E0302 main.pyco:6 `(if c then 7 else 3) | 8.0`\n"},
        {"a float divides", "float ", "return (if c then 7 else 3) / 2.0 + (if c then 7.0 else 3) / 2", ""},
        {"one value either way", "float ", "return ratio * -((if c then 7 else 3) + 2 - 1) * 4", ""},
        {"converted", "float ", "return float((if c then 7 else 3) / 2) + float(1 << n)", ""},
    };
    _refused(context, ROWS, PYCO_SCRIPT_COUNT_OF(ROWS));
}

void what_waits_meets_its_own_kind_alone(test::context_t *context)
{
    // A literal of constants takes a typed literal's type where it is one of its kind, on either side of `==`, as an
    // arm and as an element; beside anything else it is of its default type, and the error is what two typed values
    // give. An empty literal has nothing to wait with (E0912).
    const refusal_row_t ROWS[] = {
        {"literals of one kind", "bool ", "return [small, 1] == [9, 8] && [9, 8] != [small, 1] && [[small], [1, 2]] == [[9], [8]] && [\"a\": small] == [\"a\": 1] && [1: \"a\"] != [small: \"b\"]", ""},
        {"literals as arms", "[]uint8 ", "return if c then [small, 2] else [9, 8]", ""},
        {"a literal beside a string's", "bool ", "return [\"a\"] == [9, 8]", "E0301 main.pyco:6 `[\"a\"] == [9, 8]`\n  label main.pyco:6 `[\"a\"]` this is `[]string`\n  label main.pyco:6 `[9, 8]` this is `[]int`\n"},
        {"a literal beside a scalar", "bool ", "return [9, 8] == 9", "E0301 main.pyco:6 `[9, 8] == 9`\n  label main.pyco:6 `[9, 8]` this is `[]int`\n  label main.pyco:6 `9` this is `untyped integer`\n"},
        {"a map beside an array", "bool ", "return [1: 2] == [1, 2]", "E0301 main.pyco:6 `[1: 2] == [1, 2]`\n  label main.pyco:6 `[1: 2]` this is `[int: int]`\n  label main.pyco:6 `[1, 2]` this is `[]int`\n"},
        {"arms of two forms", "", "held := if c then [1, 2] else 3", "E0418 main.pyco:6 `3`\n"},
        {"an empty literal", "bool ", "return [small] == []", "E0912 main.pyco:6 `[]`\n"},
        {"elements of two forms", "", "held := [[1, 2], 3]", "E0903 main.pyco:6 `3`\n"},
        {"nothing gives a type", "int ", "held := if c then 7 else 3\n    listed := [[1, 2], [held, 3]]\n    return listed[0][1] + held + (if c then 1 else 2)", ""},
        {"a constant past the default", "", "held := if c then 3_000_000_000 else 1", "E0304 main.pyco:6 `3_000_000_000`\n"},
        {"a discarded one past it", "", "_ = if c then 3_000_000_000 else 1", "E0304 main.pyco:6 `3_000_000_000`\n"},
    };
    _refused(context, ROWS, PYCO_SCRIPT_COUNT_OF(ROWS));
}

void a_literals_length_waits(test::context_t *context)
{
    // AQ691: an array literal is a `[N]T` wherever a fixed array gives it its type, whatever its elements are, as it is
    // a `[]T` elsewhere: on either side of `==`, as an element, an arm and a part of another literal. Another count is
    // E0902 at the literal. Its elements' type waits only where they all do: a typed one fixes it, and nothing converts
    // it beside another value, though a type expected of it does (09).
    const refusal_row_t ROWS[] = {
        {"a fixed array beside a literal", "bool ", "return [2]int{} == [n, 8] && [n, 8] != [2]int{} && [2]string{} == [\"a\", \"b\"] && [[2]int{}, [n, 1]] == [[1, n], [2]int{}]", ""},
        {"nested ones", "bool ", "return [2][2]int{} == [[n, 8], [9, 1]] && [2][2]int{} == [[9, 1], [n, 8]] && [\"a\": [2]int{}] == [\"a\": [n, 8]] && (if c then [n, 1] else [2]int{}) == [1, n]", ""},
        {"another count", "bool ", "return [2]int{} == [n, 8, 3]", "E0902 main.pyco:6 `[n, 8, 3]`\n"},
        {"another count, of constants, on the left", "bool ", "return [9] == [2]int{}", "E0902 main.pyco:6 `[9]`\n"},
        {"another count of an element", "", "held := [[2]int{}, [n]]", "E0902 main.pyco:6 `[n]`\n"},
        {"another count of an arm", "", "held := if c then [n] else [2]int{}", "E0902 main.pyco:6 `[n]`\n"},
        {"another count of an inner one", "bool ", "return [2][2]int{} == [[n, 8], [n, 8, 3]]", "E0902 main.pyco:6 `[n, 8, 3]`\n"},
        {"elements of another type", "bool ", "return [2]uint8{} == [n, 8]", "E0301 main.pyco:6 `[2]uint8{} == [n, 8]`\n  label main.pyco:6 `[2]uint8{}` this is `[2]uint8`\n  label main.pyco:6 `[n, 8]` this is `[]int`\n"},
        {"elements of an optional's type", "bool ", "return [2]?int{} == [n, 8]", "E0301 main.pyco:6 `[2]?int{} == [n, 8]`\n  label main.pyco:6 `[2]?int{}` this is `[2]?int`\n  label main.pyco:6 `[n, 8]` this is `[]int`\n"},
        {"elements of another type, an array's", "bool ", "return []uint8{} == [n, 8]", "E0301 main.pyco:6 `[]uint8{} == [n, 8]`\n  label main.pyco:6 `[]uint8{}` this is `[]uint8`\n  label main.pyco:6 `[n, 8]` this is `[]int`\n"},
        {"strings beside numbers", "bool ", "return [2]int{} == [\"a\", \"b\"]", "E0301 main.pyco:6 `[2]int{} == [\"a\", \"b\"]`\n  label main.pyco:6 `[2]int{}` this is `[2]int`\n  label main.pyco:6 `[\"a\", \"b\"]` this is `[]string`\n"},
        {"two types in it", "bool ", "return [2]int{} == [n, small]", "E0903 main.pyco:6 `small`\n"},
        {"a name keeps what its literal was given", "bool ", "held := [n, 8]\n    return [2]int{} == held", "E0301 main.pyco:7 `[2]int{} == held`\n  label main.pyco:7 `[2]int{}` this is `[2]int`\n  label main.pyco:7 `held` this is `[]int`\n"},
        {"expected, each element converted", "[2]?int ", "return [n, none]", ""},
    };
    _refused(context, ROWS, PYCO_SCRIPT_COUNT_OF(ROWS));
}
#undef BITS
#undef KIND
