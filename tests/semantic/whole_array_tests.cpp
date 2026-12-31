// tests/semantic/whole_array_tests.cpp - 09's `sum`, `min`, `max` and `fill` in the checker (plans/008-speed 06 V7):
// the type each gives over arrays, fixed arrays and spans of every type that has them, and what each refuses. These
// hold the diagnostics; what the four compute is codegen's (codegen/whole_array_tests.cpp), and 09's examples the spec
// suite's.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void whole_array_methods_give_their_elements_types(test::context_t *context)
{
    // 09's four over a whole array (plans/008-speed 06 V7): `sum` gives the element's type, `min` and `max` an optional
    // of it, `fill` nothing, over a dynamic array, a fixed one and a span, of every type that `+` adds or `min(a, b)`
    // takes: each number, vector, quaternion and matrix, and a distinct type of one, whose results are of that type
    // (16).
    const program_case_t PROGRAMS[] = {
        _one("the integers",
             "main :: function() (int8, int16, int, int64, uint8, uint16, uint32, uint64) {\n"
             "    return [int8(1)].sum(), [int16(1)].sum(), [1].sum(), [int64(1)].sum(), [uint8(1)].sum(), [uint16(1)].sum(), [uint32(1)].sum(), [uint64(1)].sum()\n"
             "}\n",
             ""),
        _one("their bounds",
             "main :: function() (?int8, ?int16, ?int, ?int64, ?uint8, ?uint16, ?uint32, ?uint64) {\n"
             "    return [int8(1)].min(), [int16(1)].max(), [1].min(), [int64(1)].max(), [uint8(1)].min(), [uint16(1)].max(), [uint32(1)].min(), [uint64(1)].max()\n"
             "}\n",
             ""),
        _one("floats and vectors",
             "main :: function() (float, float64, vec2, vec3, vec4, ivec2, ivec3, ivec4) {\n"
             "    return [1.0].sum(), [float64(1.0)].sum(), []vec2{}.sum(), []vec3{}.sum(), []vec4{}.sum(), []ivec2{}.sum(), []ivec3{}.sum(), []ivec4{}.sum()\n"
             "}\n",
             ""),
        _one("their bounds",
             "main :: function() (?float, ?float64, ?vec2, ?vec3, ?vec4, ?ivec2, ?ivec3, ?ivec4) {\n"
             "    return [1.0].min(), [float64(1.0)].max(), []vec2{}.min(), []vec3{}.max(), []vec4{}.min(), []ivec2{}.max(), []ivec3{}.min(), []ivec4{}.max()\n"
             "}\n",
             ""),
        _one("a quaternion's and a matrix's sum",
             "main :: function() (quat, mat3, mat4) {\n"
             "    return []quat{}.sum(), []mat3{}.sum(), []mat4{}.sum()\n"
             "}\n",
             ""),
        _one("a distinct number's",
             "meters :: distinct float\n"
             "steps :: distinct int64\n"
             "\n"
             "main :: function() (meters, ?meters, steps, ?steps) {\n"
             "    ways := [meters(1.0)]\n"
             "    counts := [2]steps{}\n"
             "    return ways.sum(), ways.min(), counts.sum(), counts.max()\n"
             "}\n",
             ""),
        _one("a distinct vector's",
             "place :: distinct vec3\n"
             "cell :: distinct ivec2\n"
             "\n"
             "main :: function() (place, ?place, cell, ?cell) {\n"
             "    places := [place(vec3(1.0, 2.0, 3.0))]\n"
             "    cells := [3]cell{}\n"
             "    return places.sum(), places.min(), cells.sum(), cells.max()\n"
             "}\n",
             ""),
        _one("a distinct quaternion's and a distinct matrix's sum",
             "turn :: distinct quat\n"
             "frame :: distinct mat4\n"
             "\n"
             "main :: function() (turn, frame) {\n"
             "    turns := [turn(quat{})]\n"
             "    frames := [2]frame{}\n"
             "    return turns.sum(), frames.sum()\n"
             "}\n",
             ""),
        _one("a fixed array's",
             "main :: function() (int, ?int, ?int, [4]int) {\n"
             "    cells := [4]int{}\n"
             "    cells.fill(7)\n"
             "    return cells.sum(), cells.min(), cells.max(), cells\n"
             "}\n",
             ""),
        _one("a span's",
             "spread :: function(&mutable values span[float], &others span[float]) ?float {\n"
             "    values.fill(others.sum())\n"
             "    return if (others.min() ?? 0.0) < 0.0 then values.min() else others.max()\n"
             "}\n"
             "\n"
             "main :: function() ?float {\n"
             "    cells := [1.0, 2.0]\n"
             "    return spread(&mutable cells, [3.0])\n"
             "}\n",
             ""),
        _one("a fill of any type",
             "spot :: struct { name string = \"a\", rows []int }\n"
             "kind :: enum { round, square(side int) }\n"
             "\n"
             "main :: function() ([]string, []spot, [][]int, []?int, []kind, []bool, [2][string: int]) {\n"
             "    names := [\"a\", \"b\"]\n"
             "    spots := [spot{}]\n"
             "    rows := [[1], [2]]\n"
             "    maybe := [3]?int{}[0 ..< 3]\n"
             "    kinds := [kind.round]\n"
             "    flags := [true]\n"
             "    maps := [2][string: int]{}\n"
             "    names.fill(\"c\")\n"
             "    spots.fill(spot { .name = \"b\" })\n"
             "    rows.fill(rows[1])\n"
             "    maybe.fill(none)\n"
             "    kinds.fill(kind.square(2))\n"
             "    flags.fill(false)\n"
             "    maps.fill([\"a\": 1])\n"
             "    return names, spots, rows, maybe, kinds, flags, maps\n"
             "}\n",
             ""),
        _one("in a field, an element and a map's value",
             "grid :: struct { rows [][]int, sides [2]float, by_name [string: []int] }\n"
             "\n"
             "main :: function() (int, float, int) {\n"
             "    board := grid { .rows = [[1, 2], [3]], .by_name = [\"a\": [4]] }\n"
             "    board.rows[0].fill(5)\n"
             "    board.sides.fill(1.5)\n"
             "    if &mutable held := board.by_name[\"a\"] {\n"
             "        held.fill(6)\n"
             "    }\n"
             "    return board.rows[0].sum(), board.sides.sum(), (board.by_name[\"a\"] ?? []int{}).sum()\n"
             "}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void whole_array_methods_hold_their_rules(test::context_t *context)
{
    // What each refuses: an element `+` doesn't add, or `min(a, b)` doesn't take, E0302 at the method's name, its note
    // naming the type and, of strings, `strings.join`; a type parameter without `numeric` E1404; a count of arguments
    // E0505; a value of another type E0316; a receiver that can't be assigned E0609; a result left unused E0403; a
    // map's, a string's or a vector's E0604, which have none of the four.
    const program_case_t PROGRAMS[] = {
        _one("a sum of strings",
             "main :: function() string {\n"
             "    return [\"a\"].sum()\n"
             "}\n",
             "E0302 main.pyco:2 `sum`\n"
             "  note `sum` adds its elements, and `string` is joined by `+` and not added: `strings.join(parts, \"\")` joins an array of them\n"),
        _one("a sum of a distinct string",
             "label :: distinct string\n"
             "\n"
             "main :: function() label {\n"
             "    return [label(\"a\")].sum()\n"
             "}\n",
             "E0302 main.pyco:4 `sum`\n"
             "  note `sum` adds its elements, and `label` is joined by `+` and not added: `strings.join(parts, \"\")` joins an array of them\n"),
        _one("a sum of what has no `+`",
             "spot :: struct { x int }\n"
             "kind :: enum { round }\n"
             "flag :: distinct bool\n"
             "\n"
             "main :: function() int {\n"
             "    _ = [true].sum()\n"
             "    _ = [spot{}].sum()\n"
             "    _ = [kind.round].sum()\n"
             "    _ = [[1]].sum()\n"
             "    _ = [2]?int{}.sum()\n"
             "    _ = [flag(true)].sum()\n"
             "    return 0\n"
             "}\n",
             "E0302 main.pyco:6 `sum`\n"
             "  note `sum` adds its elements, and `bool` has no `+`: a number, a vector, a quaternion and a matrix have one\n"
             "E0302 main.pyco:7 `sum`\n"
             "  note `sum` adds its elements, and `spot` has no `+`: a number, a vector, a quaternion and a matrix have one\n"
             "E0302 main.pyco:8 `sum`\n"
             "  note `sum` adds its elements, and `kind` has no `+`: a number, a vector, a quaternion and a matrix have one\n"
             "E0302 main.pyco:9 `sum`\n"
             "  note `sum` adds its elements, and `[]int` has no `+`: a number, a vector, a quaternion and a matrix have one\n"
             "E0302 main.pyco:10 `sum`\n"
             "  note `sum` adds its elements, and `?int` has no `+`: a number, a vector, a quaternion and a matrix have one\n"
             "E0302 main.pyco:11 `sum`\n"
             "  note `sum` adds its elements, and `flag` has no `+`: a number, a vector, a quaternion and a matrix have one\n"),
        _one("a bound of what `min(a, b)` doesn't take",
             "label :: distinct string\n"
             "turn :: distinct quat\n"
             "\n"
             "main :: function() int {\n"
             "    _ = [\"a\"].min()\n"
             "    _ = [label(\"a\")].max()\n"
             "    _ = [true].max()\n"
             "    _ = [quat{}].min()\n"
             "    _ = [mat3{}].max()\n"
             "    _ = [turn(quat{})].min()\n"
             "    _ = [[1]].min()\n"
             "    return 0\n"
             "}\n",
             "E0302 main.pyco:5 `min`\n"
             "  note `min` compares its elements as `min(a, b)` does, and `string` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:6 `max`\n"
             "  note `max` compares its elements as `min(a, b)` does, and `label` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:7 `max`\n"
             "  note `max` compares its elements as `min(a, b)` does, and `bool` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:8 `min`\n"
             "  note `min` compares its elements as `min(a, b)` does, and `quat` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:9 `max`\n"
             "  note `max` compares its elements as `min(a, b)` does, and `mat3` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:10 `min`\n"
             "  note `min` compares its elements as `min(a, b)` does, and `turn` is none that it takes: a number or a vector is\n"
             "E0302 main.pyco:11 `min`\n"
             "  note `min` compares its elements as `min(a, b)` does, and `[]int` is none that it takes: a number or a vector is\n"),
        _one("a span's and a fixed array's",
             "joined :: function(&parts span[string]) string {\n"
             "    return parts.sum()\n"
             "}\n"
             "\n"
             "main :: function() ?string {\n"
             "    return [2]string{}.max() ?? joined([\"a\"])\n"
             "}\n",
             "E0302 main.pyco:2 `sum`\n"
             "  note `sum` adds its elements, and `string` is joined by `+` and not added: `strings.join(parts, \"\")` joins an array of them\n"
             "E0302 main.pyco:6 `max`\n"
             "  note `max` compares its elements as `min(a, b)` does, and `string` is none that it takes: a number or a vector is\n"),
        _one("under `numeric`",
             "mean :: function[T: numeric](values []T, &others span[T]) (T, ?T, ?T) {\n"
             "    copy := values\n"
             "    copy.fill(others.sum())\n"
             "    return copy.sum(), copy.min(), others.max()\n"
             "}\n"
             "\n"
             "main :: function() (int, ?int, ?int) {\n"
             "    return mean([1, 2], [3])\n"
             "}\n",
             ""),
        _one("under none that adds",
             "total :: function[T](values []T) T {\n"
             "    return values.sum()\n"
             "}\n"
             "\n"
             "least :: function[T: ordered](&values span[T]) ?T {\n"
             "    return values.min()\n"
             "}\n"
             "\n"
             "same :: function[T](values []T, value T) []T {\n"
             "    copy := values\n"
             "    copy.fill(value)\n"
             "    return copy\n"
             "}\n"
             "\n"
             "main :: function() int {\n"
             "    return same([1], 2)[0]\n"
             "}\n",
             "E1404 main.pyco:2 `sum`\n"
             "  note `T` needs `numeric`\n"
             "E1404 main.pyco:6 `min`\n"
             "  note `T` needs `numeric`\n"),
        _one("a count of arguments",
             "main :: function() int {\n"
             "    a := [1]\n"
             "    a.fill()\n"
             "    a.fill(1, 2)\n"
             "    _ = a.min(1)\n"
             "    return a.sum(0)\n"
             "}\n",
             "E0505 main.pyco:3 `a.fill()`\n"
             "E0505 main.pyco:4 `a.fill(1, 2)`\n"
             "E0505 main.pyco:5 `a.min(1)`\n"
             "E0505 main.pyco:6 `a.sum(0)`\n"),
        _one("a value of another type",
             "meters :: distinct float\n"
             "\n"
             "main :: function() int {\n"
             "    a := [1]\n"
             "    a.fill(\"x\")\n"
             "    small := [int8(1)]\n"
             "    small.fill(200)\n"
             "    ways := [meters(1.0)]\n"
             "    ways.fill(vec2(1.0, 2.0))\n"
             "    ways.fill(meters(2.0))\n"
             "    return 0\n"
             "}\n",
             "E0316 main.pyco:5 `\"x\"`\n"
             "E0304 main.pyco:7 `200`\n"
             "E0316 main.pyco:9 `vec2(1.0, 2.0)`\n"),
        _one("a receiver that can't be assigned",
             "ITEMS :: [1, 2]\n"
             "row :: struct { cells [2]int }\n"
             "\n"
             "row.zero :: function() {\n"
             "    this.cells.fill(0)\n"
             "}\n"
             "\n"
             "row.clear :: mutable function() {\n"
             "    this.cells.fill(0)\n"
             "}\n"
             "\n"
             "zero :: function(values []int, &others []int, &part span[int], &mutable whole span[int]) {\n"
             "    values.fill(0)\n"
             "    others.fill(0)\n"
             "    part.fill(0)\n"
             "    whole.fill(ITEMS.sum())\n"
             "}\n"
             "\n"
             "main :: function() int {\n"
             "    ITEMS.fill(0)\n"
             "    for item in [[1]] {\n"
             "        item.fill(0)\n"
             "    }\n"
             "    [1].fill(0)\n"
             "    return 0\n"
             "}\n",
             "E0609 main.pyco:5 `this.cells`\n"
             "E0609 main.pyco:13 `values`\n"
             "E0609 main.pyco:14 `others`\n"
             "E0609 main.pyco:15 `part`\n"
             "E0609 main.pyco:20 `ITEMS`\n"
             "E0609 main.pyco:22 `item`\n"
             "E0609 main.pyco:24 `[1]`\n"),
        _one("a result left unused",
             "main :: function() int {\n"
             "    a := [1]\n"
             "    a.sum()\n"
             "    a.max()\n"
             "    a.fill(a.sum())\n"
             "    return 0\n"
             "}\n",
             "E0403 main.pyco:3 `a.sum()`\n"
             "E0403 main.pyco:4 `a.max()`\n"),
        _one("a fill is no use",
             "main :: function() int {\n"
             "    a := [1, 2]\n"
             "    a.fill(3)\n"
             "    return 0\n"
             "}\n",
             "W0202 main.pyco:2 `a`\n"),
        _one("what has none of the four",
             "main :: function() int {\n"
             "    m := [\"a\": 1]\n"
             "    _ = m.sum()\n"
             "    _ = \"abc\".max()\n"
             "    _ = vec3(1.0, 2.0, 3.0).sum()\n"
             "    return 0\n"
             "}\n",
             "E0604 main.pyco:3 `sum`\n"
             "E0604 main.pyco:4 `max`\n"
             "E0604 main.pyco:5 `sum`\n"),
        _one("a loop that holds the array",
             "walk :: function(&mutable values span[int]) int {\n"
             "    total := 0\n"
             "    for value in values {\n"
             "        values.fill(value)\n"
             "        total += values.sum()\n"
             "    }\n"
             "    return total\n"
             "}\n"
             "\n"
             "main :: function() int {\n"
             "    a := [1, 2]\n"
             "    for &item in a {\n"
             "        a.fill(item)\n"
             "    }\n"
             "    for item in a {\n"
             "        a.fill(item)\n"
             "    }\n"
             "    return walk(&mutable a)\n"
             "}\n",
             "E1101 main.pyco:4 `values`\n"
             "  label main.pyco:3 `values` the loop over the span holds it here\n"
             "E1101 main.pyco:13 `a`\n"
             "  label main.pyco:12 `a` the reference loop holds it here\n"),
        _one("a value the fill's own array gives",
             "main :: function() []int {\n"
             "    a := [1, 2]\n"
             "    a.fill(a[1])\n"
             "    a.fill(a.sum() + (a.max() ?? 0))\n"
             "    rows := [[1], [2, 3]]\n"
             "    rows.fill(rows[1])\n"
             "    rows[0].fill(rows[1][0])\n"
             "    return a\n"
             "}\n",
             ""),
        _one("an array the value changes",
             "grown :: function(&mutable values []int) int {\n"
             "    values.push(1)\n"
             "    return 0\n"
             "}\n"
             "\n"
             "main :: function() int {\n"
             "    a := [1, 2]\n"
             "    a.fill(grown(&mutable a))\n"
             "    return 0\n"
             "}\n",
             "E0511 main.pyco:8 `a`\n"
             "  label main.pyco:8 `a` passed by reference here, earlier in the call\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
