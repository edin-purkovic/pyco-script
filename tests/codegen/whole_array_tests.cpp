// tests/codegen/whole_array_tests.cpp - 09's `sum`, `min`, `max` and `fill` through the language (plans/008-speed 06
// V7): each program's result held to what 09 says, worked by hand (runs_as, on the IR interpreter), then run three
// ways, the IR interpreter, the evaluator and the VM, at O0 and optimized, every result alike (runs_alike). Every type
// in every place is tests/answers/whole.py's; these hold what stands between the calls: a trap's place, a write between
// two sums, a loop over what its body fills, a result stored in what it came from, and storage shared by a fill.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

void whole_array_methods_do_what_their_loops_do(test::context_t *context)
{
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    static const row_t ROWS[] = {
        {"a NaN among the elements, and both zeros",
         "main :: function() (?float, ?float, ?float, float, float, bool, bool) {\n"
         "    zero := 0.0\n"
         "    mixed := [1.0, zero / zero, -2.0]\n"
         "    zeros := [0.0, -0.0, 0.0]\n"
         "    return mixed.min(), mixed.max(), [-2.0, 1.0].max(), zeros.sum(), [-0.0, -0.0].sum(), 1.0 / (zeros.min() ?? 1.0) < 0.0, 1.0 / (zeros.max() ?? 1.0) > 0.0\n"
         "}\n",
         "returned ?float { nan, true }, ?float { nan, true }, ?float { 1.0, true }, 0.0, 0.0, true, true"},
        {"vectors by component, and one element alone",
         "main :: function() (?vec3, ?ivec2, vec2, ivec4, ?ivec2, ?float) {\n"
         "    zero := 0.0\n"
         "    a := [vec3(1.0, 5.0, zero / zero), vec3(2.0, -5.0, 1.0)]\n"
         "    return a.min(), [ivec2(3, -4), ivec2(-3, 4)].max(), [vec2(0.5, 1.0), vec2(0.25, -1.0)].sum(), [ivec4(1, 2, 3, 4), ivec4(-1, 0, 1, 2)].sum(), [ivec2(5, 6)].min(), [7.5].max()\n"
         "}\n",
         "returned ?vec3 { vec3 { 1.0, -5.0, nan }, true }, ?ivec2 { ivec2 { 3, 4 }, true }, vec2 { 0.75, 0.0 }, ivec4 { 0, 2, 4, 6 }, ?ivec2 { ivec2 { 5, 6 }, true }, ?float { 7.5, true }"},
        {"a total past its type though a later one comes back",
         "main :: function() int {\n"
         "    a := [2147483647, 1, -5]\n"
         "    a.fill(a[0])\n"
         "    return a[0 ..< 1].sum() +\n"
         "        a.sum()\n"
         "}\n",
         "trapped with integer_overflow at 5:9"},
        {"a component's total past its type",
         "total :: function(&values span[ivec2]) ivec2 {\n"
         "    return values.sum()\n"
         "}\n"
         "\n"
         "main :: function() ivec2 {\n"
         "    a := [ivec2(0, -2147483647), ivec2(0, -1)]\n"
         "    first := total(a)\n"
         "    a[0].y -= 1\n"
         "    return first + total(a)\n"
         "}\n",
         "trapped with integer_overflow at 2:12"},
        {"a loop over what its body fills",
         "main :: function() (int, []int, int, [3]int) {\n"
         "    a := [1, 2, 3]\n"
         "    g := [3]int{}\n"
         "    g[1] = 5\n"
         "    first := 0\n"
         "    second := 0\n"
         "    for value in a {\n"
         "        a.fill(9)\n"
         "        first = first * 10 + value\n"
         "    }\n"
         "    for value in g {\n"
         "        g.fill(8)\n"
         "        second = second * 10 + value\n"
         "    }\n"
         "    return first, a, second, g\n"
         "}\n",
         "returned 123, [9, 9, 9], 50, [3]int { 8, 8, 8 }"},
        {"a result stored in what it came from",
         "box :: struct { cells [3]int, best ?int, places []vec2 }\n"
         "\n"
         "main :: function() (box, []int64) {\n"
         "    b := box { .cells = [4, 9, 2], .best = 1, .places = [vec2(1.0, 2.0), vec2(3.0, 5.0)] }\n"
         "    b.cells[2] = b.cells.sum()\n"
         "    b.best = b.cells.max()\n"
         "    b.places[1] = b.places.sum()\n"
         "    b.places[0] = b.places.max() ?? vec2{}\n"
         "    wide := [int64(1), 2]\n"
         "    wide[0] = wide.sum()\n"
         "    wide = [wide.sum(), wide.min() ?? 0]\n"
         "    return b, wide\n"
         "}\n",
         "returned box { [3]int { 4, 9, 15 }, ?int { 15, true }, [vec2 { 4.0, 7.0 }, vec2 { 4.0, 7.0 }] }, [5, 2]"},
        {"sums on both sides of a write",
         "fill_part :: function(&mutable part span[int], value int) int {\n"
         "    before := part.sum()\n"
         "    part.fill(value)\n"
         "    return before * 100 + part.sum()\n"
         "}\n"
         "\n"
         "main :: function() (int, int, int, int, int, int) {\n"
         "    a := [1, 2, 3, 4]\n"
         "    one := a.sum()\n"
         "    a[0] = 5\n"
         "    two := a.sum()\n"
         "    a.fill(2)\n"
         "    three := a.sum()\n"
         "    four := fill_part(&mutable a[1 ..< 3], 7)\n"
         "    five := a.sum()\n"
         "    kept := a\n"
         "    a.push(1)\n"
         "    return one, two, three, four, five, a.sum() * 100 + kept.sum()\n"
         "}\n",
         "returned 10, 14, 8, 414, 18, 1918"},
        {"an optional array's",
         "maybe :: function(some bool) ?[]int {\n"
         "    return if some then [3, 1] else none\n"
         "}\n"
         "\n"
         "main :: function() (?int, ?int, ?int, ?int, ?[]int) {\n"
         "    held := maybe(true)\n"
         "    held?.fill((held?.sum() ?? 0) + 1)\n"
         "    return maybe(true)?.sum(), maybe(false)?.sum(), maybe(true)?.min(), maybe(false)?.max(), held\n"
         "}\n",
         "returned ?int { 4, true }, ?int { 0, false }, ?int { 1, true }, ?int { 0, false }, ?[]int { [5, 5], true }"},
        {"a value worked out once",
         "next :: function(&mutable n int) int {\n"
         "    n += 1\n"
         "    return n\n"
         "}\n"
         "\n"
         "main :: function() ([]int, []int, int) {\n"
         "    n := 0\n"
         "    a := [0, 0, 0]\n"
         "    none_of := []int{}\n"
         "    a.fill(next(&mutable n))\n"
         "    none_of.fill(next(&mutable n))\n"
         "    return a, none_of, n\n"
         "}\n",
         "returned [1, 1, 1], []int{}, 2"},
        {"elements that share storage after a fill",
         "main :: function() ([]string, [][]int, [2]string) {\n"
         "    names := [\"a\", \"b\", \"c\"]\n"
         "    names.fill(names[1])\n"
         "    names[0] += \"x\"\n"
         "    rows := [[1], [2, 3], [4]]\n"
         "    rows.fill(rows[1])\n"
         "    rows[0].push(9)\n"
         "    rows[2][0] = 7\n"
         "    pair := [2]string{}\n"
         "    pair.fill(\"{names[0]}!\")\n"
         "    pair[1] += \"?\"\n"
         "    return names, rows, pair\n"
         "}\n",
         "returned [\"bx\", \"b\", \"b\"], [[2, 3, 9], [2, 3], [7, 3]], [2]string { \"bx!\", \"bx!?\" }"},
        {"a module's constant and what is made of it",
         "TABLE :: [0.5, 1.5, -1.0]\n"
         "TOTAL :: TABLE.sum()\n"
         "MOST :: TABLE.max() ?? 0.0\n"
         "CLEARED :: cleared()\n"
         "\n"
         "cleared :: function() []float {\n"
         "    copy := TABLE\n"
         "    copy.fill(TABLE.min() ?? 0.0)\n"
         "    return copy\n"
         "}\n"
         "\n"
         "main :: function() (float, float, []float, []float, float) {\n"
         "    copy := TABLE\n"
         "    copy.fill(TOTAL)\n"
         "    return TOTAL, MOST, CLEARED, copy, TABLE.sum()\n"
         "}\n",
         "returned 1.0, 1.5, [-1.0, -1.0, -1.0], [1.0, 1.0, 1.0], 1.0"},
        {"several thousand elements beside their loop",
         "main :: function() (bool, bool, bool, bool, int64) {\n"
         "    ints := []int{}\n"
         "    halves := []float{}\n"
         "    state := 7\n"
         "    for at in 0 ..< 5000 {\n"
         "        state = (state * 1103 + 12345) % 65536\n"
         "        ints.push(state - 30000)\n"
         "        halves.push(float(state) / 3.0)\n"
         "    }\n"
         "    total := 0\n"
         "    least := ints[0]\n"
         "    sum := 0.0\n"
         "    most := halves[0]\n"
         "    for value in ints {\n"
         "        total += value\n"
         "        least = min(least, value)\n"
         "    }\n"
         "    for value in halves {\n"
         "        sum += value\n"
         "        most = max(most, value)\n"
         "    }\n"
         "    wide := []int64{}\n"
         "    for value in ints { wide.push(int64(value) << 24) }\n"
         "    return ints.sum() == total, ints.min() == least, halves.sum() == sum, halves.max() == most, (wide.sum() >> 24) - int64(total)\n"
         "}\n",
         "returned true, true, true, true, 0"},
        {"temporaries, and a call among a call's arguments",
         "made :: function(count int) []string {\n"
         "    names := []string{}\n"
         "    for at in 0 ..< count { names.push(\"n{at}\") }\n"
         "    names.fill(names[count - 1])\n"
         "    return names\n"
         "}\n"
         "\n"
         "lengths :: function(names []string) []int {\n"
         "    all := []int{}\n"
         "    for name in names { all.push(name.length()) }\n"
         "    return all\n"
         "}\n"
         "\n"
         "main :: function() (int, int, []string) {\n"
         "    return lengths(made(11)).sum(), clamp(lengths(made(3)).sum(), 0, lengths(made(12)).max() ?? 0), made(2)\n"
         "}\n",
         "returned 33, 3, [\"n1\", \"n1\"]"},
        {"in a method, and through a loop's variable",
         "grid :: struct { rows [][]int, totals []int }\n"
         "\n"
         "grid.settle :: mutable function() {\n"
         "    this.totals.clear()\n"
         "    for &mutable row in this.rows {\n"
         "        row.fill(row.max() ?? 0)\n"
         "    }\n"
         "    for &row in this.rows {\n"
         "        this.totals.push(row.sum())\n"
         "    }\n"
         "}\n"
         "\n"
         "main :: function() grid {\n"
         "    g := grid { .rows = [[1, 4], []int{}, [7, 2, 3]] }\n"
         "    kept := g\n"
         "    g.settle()\n"
         "    g.totals.push(kept.rows[2].sum())\n"
         "    return g\n"
         "}\n",
         "returned grid { [[4, 4], []int{}, [7, 7, 7]], [8, 0, 21, 12] }"},
        {"a value that is made the element's type",
         "sized :: interface {\n"
         "    size :: function() int,\n"
         "}\n"
         "\n"
         "box :: struct { side int }\n"
         "\n"
         "box.size :: function() int { return this.side * this.side }\n"
         "\n"
         "made :: function() []?int { return [none, 4, none, 6] }\n"
         "\n"
         "clear :: function(&mutable part span[?int], value int) {\n"
         "    part.fill(value)\n"
         "}\n"
         "\n"
         "main :: function() (int, []?int, [2]?int, []float) {\n"
         "    shapes := [sized(box { .side = 1 }), sized(box { .side = 2 })]\n"
         "    shapes.fill(box { .side = 3 })\n"
         "    total := 0\n"
         "    for shape in shapes {\n"
         "        total = total * 10 + shape.size()\n"
         "    }\n"
         "    maybe := made()\n"
         "    maybe.fill(2)\n"
         "    clear(&mutable maybe[1 ..< 3], total)\n"
         "    pair := [2]?int{}\n"
         "    pair.fill(none)\n"
         "    pair.fill(8)\n"
         "    heights := [0.5, 1.5]\n"
         "    heights.fill(2)\n"
         "    return total, maybe, pair, heights\n"
         "}\n",
         "returned 99, [?int { 2, true }, ?int { 99, true }, ?int { 99, true }, ?int { 2, true }], [2]?int { ?int { 8, true }, ?int { 8, true } }, [2.0, 2.0]"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, row.text, row.name));
    }
}

// A program that stores narrow elements: at the first place, the middle and the last of an array alone, in one that
// shares its storage until the store, by `push`, through a span and in a fixed array; `TERM` is `value` as an int.
#define STORES(TYPE, ELEMENTS, STORED, TERM)                                                                          \
    "put :: function(&mutable part span[" TYPE "], at int, value " TYPE ") {\n"                                       \
    "    part[at] = value\n"                                                                                          \
    "}\n"                                                                                                             \
    "\n"                                                                                                              \
    "main :: function() ([]" TYPE ", []" TYPE ", []" TYPE ", [5]" TYPE ", int) {\n"                                   \
    "    stored := [" STORED "]\n"                                                                                    \
    "    alone := [" ELEMENTS "]\n"                                                                                   \
    "    for step in 0 ..< 3 {\n"                                                                                     \
    "        alone[step * 2] = stored[step]\n"                                                                        \
    "    }\n"                                                                                                         \
    "    shared := alone\n"                                                                                           \
    "    shared[1] = stored[3]\n"                                                                                     \
    "    shared[3] = stored[4]\n"                                                                                     \
    "    pushed := []" TYPE "{}\n"                                                                                    \
    "    fixed := [5]" TYPE "{}\n"                                                                                    \
    "    total := 0\n"                                                                                                \
    "    for at in 0 ..< 5 {\n"                                                                                       \
    "        value := shared[at]\n"                                                                                   \
    "        pushed.push(alone[at])\n"                                                                                \
    "        fixed[4 - at] = value\n"                                                                                 \
    "        total += " TERM "\n"                                                                                     \
    "    }\n"                                                                                                         \
    "    put(&mutable pushed, 2, stored[4])\n"                                                                        \
    "    return alone, shared, pushed, fixed, total\n"                                                                \
    "}\n"

// An element narrower than four bytes is stored as its own bytes, its neighbours as they were (008/06 W19: one byte's
// has a way of its own in the VM).
void narrow_elements_store_their_bytes_alone(test::context_t *context)
{
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    static const row_t ROWS[] = {
        {"int8", STORES("int8", "int8(1), 2, 3, 4, 5", "int8(-1), 127, -128, -1, -7", "int(value)"),
         "returned [-1, 2, 127, 4, -128], [-1, -1, 127, -7, -128], [-1, 2, -7, 4, -128], "
         "[5]int8 { -128, -7, 127, -1, -1 }, -10"},
        {"uint8", STORES("uint8", "uint8(1), 2, 3, 4, 5", "uint8(255), 128, 254, 255, 0", "int(value)"),
         "returned [255, 2, 128, 4, 254], [255, 255, 128, 0, 254], [255, 2, 0, 4, 254], "
         "[5]uint8 { 254, 0, 128, 255, 255 }, 892"},
        {"bool", STORES("bool", "false, false, true, true, false", "true, true, true, true, false", "if value then 1 else 0"),
         "returned [true, false, true, true, true], [true, true, true, false, true], [true, false, false, true, true], "
         "[5]bool { true, false, true, true, true }, 4"},
        {"int16", STORES("int16", "int16(1), 2, 3, 4, 5", "int16(-1), 32767, -32768, -256, 255", "int(value)"),
         "returned [-1, 2, 32767, 4, -32768], [-1, -256, 32767, 255, -32768], [-1, 2, 255, 4, -32768], "
         "[5]int16 { -32768, 255, 32767, -256, -1 }, -3"},
        {"uint16", STORES("uint16", "uint16(1), 2, 3, 4, 5", "uint16(65535), 256, 255, 65280, 0", "int(value)"),
         "returned [65535, 2, 256, 4, 255], [65535, 65280, 256, 0, 255], [65535, 2, 0, 4, 255], "
         "[5]uint16 { 255, 0, 256, 65280, 65535 }, 131326"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, row.text, row.name));
    }
}

#undef STORES
