// tests/semantic/array_tests.cpp - dynamic arrays in the checker (plans/005-data 06, 06-1): `[]T` where a type goes,
// literals and `[]T{}`, an element and a slice, an element's store, `length()`, `push` and `pop` with their receiver a
// `&mutable` argument (R14), the by-value loop, `==`, constants folded where one is required (R8, R11), `split`, and
// what 06-2 and 06-3 hold left unsupported, an element as a `&mutable` receiver among them (R4). These hold the
// diagnostics; what each program computes is the IR suite's (ir/array_tests.cpp), and 09's examples the spec suite's.

#include "cases.h"
#include "programs.h"

#include <pyco-script/src/bytecode/bytecode.h> // RECORD_DEPTH_MAXIMUM, the checker's and the loader's (R3)

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void array_literals_take_one_element_type(test::context_t *context)
{
    // 09 "Types and literals": a literal's element type is the context's, else its first typed element's that the
    // untyped elements before it can take, else its first element's own or default; an element of another type is
    // E0903 at it; `[]` is E0912, its machine fix `[]T{}` where the context gives `T`; `[]T{}` is the empty array, with
    // values a type with no fields (E0606); an untyped float constant takes `float` in a literal and must fit it. The
    // machine fixes of E0912 and E0911 are checker_tests.cpp's FIXES rows.
    const program_case_t PROGRAMS[] = {
        _one("ints, and the context's element type", "main :: function() ([]int, []int8, []float64) {\n    small := int8(1)\n    return [1, 2, 3], [1, small], [1, 2.5]\n}\n", ""),
        // R23: untyped constants alone take one type as an operator's operands do, in either order.
        _one("untyped constants alone", "main :: function() ([]float, []float, []int) {\n    a := [1, 2.5]\n    b := [2.5, 1]\n    c := [1, 2]\n    return a, b, c\n}\n", ""),
        _one("a string among ints", "main :: function() int {\n    mixed := [1, \"two\"]\n    return 0\n}\n", "E0903 main.pyco:2 `\"two\"`\n"),
        _one("an int8 among strings", "main :: function() int {\n    small := int8(1)\n    mixed := [\"a\", small]\n    return 0\n}\n", "E0903 main.pyco:3 `small`\n"),
        _one("an empty literal with a context", "main :: function() []int {\n    return []\n}\n", "E0912 main.pyco:2 `[]`\n"),
        _one("an empty literal alone", "main :: function() int {\n    items := []\n    return 0\n}\n", "E0912 main.pyco:2 `[]`\n"),
        _one("an array's type where a value goes", "main :: function() int {\n    items := []int\n    return 0\n}\n", "E0607 main.pyco:2 `[]int`\n"),
        _one("the empty array", "EMPTY :: []string{}\n\nmain :: function() ([]string, []int) {\n    return EMPTY, []int{}\n}\n", ""),
        _one("the empty array with values", "main :: function() []int {\n    return []int{1}\n}\n", "E0606 main.pyco:2 `1`\n"),
        _one("a float too wide for float", "WIDE :: 1e40\n\nmain :: function() []float {\n    return [WIDE]\n}\n", "E0304 main.pyco:4 `WIDE`\n"),
        _one("arrays of arrays and of structs", "point :: struct { x int }\n\nmain :: function() ([][]int, []point) {\n    return [[1], [2, 3]], [point { .x = 1 }]\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void array_elements_and_slices_are_checked(test::context_t *context)
{
    // 09 "Indexing and slicing", R8: an index of any integer type, E0910 otherwise; a slice by a range's bounds (R24:
    // one integer type, any, E0301 for two, E0409 for one that is no integer), a `[]T` of its own; a store `items[i] =
    // v`, compound too, its variable written; a constant's element, slice and `length()` folded where a constant is
    // required, E1802 out of range there and a trap anywhere else; a path through an element and an element by
    // reference are 06-3's (element_references).
    const program_case_t PROGRAMS[] = {
        _one("an element by indices of every integer type", "main :: function() int {\n    items := [1, 2, 3]\n    a := int8(0)\n    b := uint64(1)\n    return items[a] + items[b] + items[2]\n}\n", ""),
        _one("a float index", "main :: function() int {\n    items := [1, 2, 3]\n    return items[1.5]\n}\n", "E0910 main.pyco:3 `1.5`\n"),
        _one("a string index", "main :: function() int {\n    items := [1, 2, 3]\n    return items[\"a\"]\n}\n", "E0910 main.pyco:3 `\"a\"`\n"),
        _one("slices", "main :: function() ([]int, []int) {\n    items := [1, 2, 3]\n    return items[0 ..< 1], items[1 ..= 2]\n}\n", ""),
        _one("slices by bounds of every integer type (R24)", "main :: function() ([]int, []int, []int) {\n    items := [1, 2, 3]\n    small := int8(1)\n    wide := uint64(2)\n    return items[small ..< 2], items[0 ..= wide], items[uint8(0) ..< uint8(1)]\n}\n", ""),
        _one("a slice by bounds of two types (R24)", "main :: function() []int {\n    items := [1, 2, 3]\n    small := int8(1)\n    wide := uint64(2)\n    return items[small ..< wide]\n}\n",
             "E0301 main.pyco:5 `small ..< wide`\n  label main.pyco:5 `small` this is `int8`\n  label main.pyco:5 `wide` this is `uint64`\n"),
        _one("a slice by a bound that is no integer (R24)", "main :: function() []int {\n    items := [1, 2, 3]\n    return items[1.5 ..< 2]\n}\n", "E0409 main.pyco:3 `1.5 ..< 2`\n"),
        _one("a constant's slices by typed bounds, folded in full (R24)", "PRIMES :: [2, 3, 5, 7]\nLOW :: PRIMES[uint8(1) ..< uint8(3)]\nNONE :: PRIMES[0 ..= -1]\nPAST :: PRIMES[uint64(0) ..= uint64(18446744073709551615)]\nFAR :: PRIMES[int64(4294967297) ..< int64(4294967298)]\n\nmain :: function() ([]int, []int, []int, []int) {\n    return LOW, NONE, PAST, FAR\n}\n",
             "E1802 main.pyco:4 `PRIMES[uint64(0) ..= uint64(18446744073709551615)]`\nE1802 main.pyco:5 `PRIMES[int64(4294967297) ..< int64(4294967298)]`\n"),
        _one("stores", "main :: function() int {\n    items := [1, 2, 3]\n    items[0] = 5\n    items[1] += 2\n    return items[0]\n}\n", ""),
        _one("a store of the wrong type", "main :: function() int {\n    items := [1, 2, 3]\n    items[0] = \"x\"\n    return 0\n}\n", "E0316 main.pyco:3 `\"x\"`\n"),
        _one("constants folded", "PRIMES :: [2, 3, 5, 7]\nTHIRD :: PRIMES[2]\nMIDDLE :: PRIMES[1 ..< 3]\nCOUNT :: PRIMES.length()\nSAME :: PRIMES == [2, 3, 5, 7]\n\nmain :: function() (int, []int, int, bool) {\n    return THIRD, MIDDLE, COUNT, SAME\n}\n", ""),
        _one("a constant's element past its end", "PRIMES :: [2, 3, 5, 7]\nFIFTH :: PRIMES[4]\n\nmain :: function() int {\n    return FIFTH\n}\n", "E1802 main.pyco:2 `PRIMES[4]`\n"),
        _one("a constant's element past its end in a body runs", "PRIMES :: [2, 3, 5, 7]\n\nmain :: function() int {\n    return PRIMES[4]\n}\n", ""),
        _one("a constant's slice past its end", "PRIMES :: [2, 3, 5, 7]\nMORE :: PRIMES[2 ..= 4]\n\nmain :: function() []int {\n    return MORE\n}\n", "E1802 main.pyco:2 `PRIMES[2 ..= 4]`\n"),
        _one("a store through an element", "point :: struct { x int }\n\nmain :: function() int {\n    cells := [point{}]\n    cells[0].x = 3\n    return 0\n}\n", "W0202 main.pyco:4 `cells`\n"),
        _one("an element by reference", "bump :: function(&mutable n int) {\n    n += 1\n}\n\nmain :: function() int {\n    items := [1]\n    bump(&mutable items[0])\n    return items[0]\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void array_methods_and_loops_are_checked(test::context_t *context)
{
    // 09 "Operations" and "Iteration", R14: `length()`; `push(v)`, v taking the element's type (E0316); `pop()`; their
    // receiver assignable (E0609) and held as a `&mutable` argument while the argument is checked (E0511); `len()`,
    // `size()`, `count()` and `length` without parentheses E0911, its machine fix `length()`; `==` and `!=` alone
    // (E0302 on `<`, `+`); a by-value loop with its element and its position; E0907 for a scalar; a reference loop
    // 06-3's; `split` a `[]string`, E1005 for a constant empty separator.
    const program_case_t PROGRAMS[] = {
        _one("length, push and pop", "main :: function() (int, int) {\n    items := [1, 2]\n    items.push(3)\n    last := items.pop()\n    return items.length(), last\n}\n", ""),
        // `pop` reads its array for the element it gives; `push` alone writes it, never reads it (02's W0202).
        _one("pop reads its array", "main :: function() int {\n    stack := [1]\n    return stack.pop()\n}\n", ""),
        _one("push alone", "main :: function() int {\n    items := [1]\n    items.push(2)\n    return 0\n}\n", "W0202 main.pyco:2 `items`\n"),
        _one("push on an element, 06-3's", "main :: function() int {\n    grid := [[1]]\n    grid[0].push(2)\n    return grid.length()\n}\n", ""),
        _one("push of the wrong type", "main :: function() int {\n    items := [1, 2]\n    items.push(\"x\")\n    return 0\n}\n", "E0316 main.pyco:3 `\"x\"`\n"),
        _one("push on a constant", "ITEMS :: [1, 2]\n\nmain :: function() int {\n    ITEMS.push(3)\n    return 0\n}\n", "E0609 main.pyco:4 `ITEMS`\n"),
        _one("push of a call that changes the receiver", "take :: function(&mutable items []int) int {\n    return items.pop()\n}\n\nmain :: function() int {\n    items := [1, 2]\n    items.push(take(&mutable items))\n    return 0\n}\n", "E0511 main.pyco:7 `items`\n  label main.pyco:7 `items` passed by reference here, earlier in the call\n"),
        _one("len", "main :: function() int {\n    items := [1, 2]\n    return items.len()\n}\n", "E0911 main.pyco:3 `len`\n"),
        _one("length without parentheses", "main :: function() int {\n    items := [1, 2]\n    return items.length\n}\n", "E0911 main.pyco:3 `length`\n"),
        _one("an unknown method", "main :: function() int {\n    items := [1, 2]\n    return items.total()\n}\n", "E0604 main.pyco:3 `total`\n"),
        _one("equality and order", "main :: function() (bool, bool) {\n    a := [1, 2]\n    b := [1, 2]\n    return a == b, a != b\n}\n", ""),
        _one("an order", "main :: function() bool {\n    a := [1, 2]\n    return a < a\n}\n", "E0302 main.pyco:3 `a < a`\n"),
        _one("a by-value loop", "main :: function() int {\n    total := 0\n    for value in [10, 20] {\n        total += value\n    }\n    for index, value in [\"a\", \"bc\"] {\n        total += index + value.length()\n    }\n    return total\n}\n", ""),
        _one("a loop variable written", "main :: function() int {\n    for value in [10, 20] {\n        value = 1\n    }\n    return 0\n}\n", "E0408 main.pyco:3 `value`\n"),
        // A `&mutable` loop's element written, whole or through a path, changes its collection (09): a use, no W0202
        // (AQ229); one neither written nor read is W0201 still.
        _one("a `&mutable` loop's element written through a field", "point :: struct { x int }\n\nmain :: function() int {\n    cells := [point{}]\n    for &mutable cell in cells {\n        cell.x += 1\n    }\n    return cells.length()\n}\n", ""),
        _one("a `&mutable` loop's element written through an element", "main :: function() int {\n    grid := [[1]]\n    for &mutable row in grid {\n        row[0] = 2\n    }\n    return grid.length()\n}\n", ""),
        _one("a `&mutable` loop's element changed by a mutable method", "counter :: struct { n int }\n\ncounter.bump :: mutable function() {\n    this.n += 1\n}\n\nmain :: function() int {\n    counters := [counter{}]\n    for &mutable held in counters {\n        held.bump()\n    }\n    return counters.length()\n}\n", ""),
        _one("a `&mutable` loop's element written whole", "main :: function() int {\n    values := [1]\n    for &mutable value in values {\n        value *= 2\n    }\n    return values.length()\n}\n", ""),
        _one("nested `&mutable` loops' elements written through fields", "point :: struct { x int }\n\nmain :: function() int {\n    grid := [[point{}]]\n    for &mutable row in grid {\n        for &mutable cell in row {\n            cell.x += 1\n        }\n    }\n    return grid.length()\n}\n", ""),
        _one("a `&mutable` loop's element neither written nor read", "main :: function() int {\n    values := [1]\n    for &mutable value in values {\n    }\n    return values.length()\n}\n", "W0201 main.pyco:3 `value`\n"),
        // An element a reference loop binds given the array's holder would put a word naming the storage inside it
        // (AQ227): the holder overlaps the collection, so naming it in the body is E1101, and no shape of the
        // assignment reaches the storage.
        _one("a `&mutable` loop's element given the array's holder", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{}\n    tree.children.push(node{})\n    for &mutable child in tree.children {\n        child = tree\n    }\n    return tree.children.length()\n}\n",
             "E1101 main.pyco:7 `tree`\n  label main.pyco:6 `tree.children` the reference loop holds it here\n"),
        // An element of the walked array written in the body is one use of it, one E1101 (AQ256: the target's path was
        // checked twice, as an expression and as a target).
        _one("an element of the walked array written", "main :: function() int {\n    values := [1, 2]\n    for &n in values {\n        values[0] = n\n    }\n    return values.length()\n}\n",
             "E1101 main.pyco:4 `values[0]`\n  label main.pyco:3 `values` the reference loop holds it here\n"),
        // A `&mutable` loop's collection assignable (E0915, AQ210), as a mutable method's receiver is: over a by-value
        // parameter, a `&` one, a by-value loop's variable and `this` in a plain method refused; over a `&mutable`
        // parameter's field and `this` in a mutable method allowed.
        _one("a `&mutable` loop over a by-value parameter", "bump :: function(scores []int) int {\n    for &mutable score in scores {\n        score += 1\n    }\n    return scores.length()\n}\n\nmain :: function() int {\n    return bump([1])\n}\n", "E0915 main.pyco:2 `scores`\n"),
        _one("a `&mutable` loop over a `&` parameter", "bump :: function(&scores []int) int {\n    for &mutable score in scores {\n        score += 1\n    }\n    return scores.length()\n}\n\nmain :: function() int {\n    values := [1]\n    return bump(values)\n}\n", "E0915 main.pyco:2 `scores`\n"),
        _one("a `&mutable` loop over a by-value loop's variable", "main :: function() int {\n    grid := [[1], [2]]\n    total := 0\n    for row in grid {\n        for &mutable cell in row {\n            cell += 1\n        }\n        total += row.length()\n    }\n    return total\n}\n", "E0915 main.pyco:5 `row`\n"),
        _one("a `&mutable` loop over `this` in a plain method", "pile :: struct { cells []int }\n\npile.bump :: function() int {\n    for &mutable cell in this.cells {\n        cell += 1\n    }\n    return this.cells.length()\n}\n\nmain :: function() int {\n    p := pile{ .cells = [1] }\n    return p.bump()\n}\n", "E0915 main.pyco:4 `this.cells`\n"),
        _one("a `&mutable` loop over a `&mutable` parameter's field", "pile :: struct { cells []int }\n\nbump :: function(&mutable p pile) {\n    for &mutable cell in p.cells {\n        cell += 1\n    }\n}\n\nmain :: function() int {\n    p := pile{ .cells = [1] }\n    bump(&mutable p)\n    return p.cells[0]\n}\n", ""),
        _one("a `&mutable` loop over `this` in a mutable method", "pile :: struct { cells []int }\n\npile.bump :: mutable function() {\n    for &mutable cell in this.cells {\n        cell += 1\n    }\n}\n\nmain :: function() int {\n    p := pile{ .cells = [1] }\n    p.bump()\n    return p.cells[0]\n}\n", ""),
        // A module's constant names a place (09, AQ253): a `&` loop reads it in place, its field and its element too,
        // and a `&mutable` one is E0915 at it, never E0909.
        _one("a `&` loop over a constant", "BASE :: [1, 2]\n\nmain :: function() int {\n    total := 0\n    for &value in BASE {\n        total += value\n    }\n    return total\n}\n", ""),
        _one("a `&` loop over a constant fixed array", "CELLS :: [3]int{}\n\nmain :: function() int {\n    total := 0\n    for &cell in CELLS {\n        total += cell\n    }\n    return total\n}\n", ""),
        _one("a `&` loop over a constant's field and element", "pile :: struct { cells []int }\n\nORIGIN :: pile{ .cells = [1, 2] }\nGRID :: [[1], [2, 3]]\n\nmain :: function() int {\n    total := 0\n    for &cell in ORIGIN.cells {\n        total += cell\n    }\n    for &cell in GRID[1] {\n        total += cell\n    }\n    return total\n}\n", ""),
        _one("a `&mutable` loop over a constant", "BASE :: [1, 2]\n\nmain :: function() int {\n    for &mutable value in BASE {\n        value += 1\n    }\n    return 0\n}\n", "E0915 main.pyco:4 `BASE`\n"),
        _one("a `&mutable` loop over a constant's field", "pile :: struct { cells []int }\n\nORIGIN :: pile{ .cells = [1, 2] }\n\nmain :: function() int {\n    for &mutable cell in ORIGIN.cells {\n        cell += 1\n    }\n    return 0\n}\n", "E0915 main.pyco:6 `ORIGIN.cells`\n"),
        _one("a scalar iterated", "main :: function() int {\n    for item in 5 {\n    }\n    return 0\n}\n", "E0907 main.pyco:2 `5`\n"),
        // A range's values live nowhere, so a reference loop over one has no place (E0909), and its value is its own
        // position, so it takes one name (E0917); a subject that can't be iterated is its E0907 alone (AQ504).
        _one("a reference loop over a range", "main :: function() int {\n    total := 0\n    for &value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n", "E0909 main.pyco:3 `0 ..< 3`\n"),
        _one("a `&mutable` loop over a range by a step", "main :: function() int {\n    for &mutable value in 0 ..= 6 by 2 {\n        value += 1\n    }\n    return 0\n}\n", "E0909 main.pyco:2 `0 ..= 6 by 2`\n"),
        _one("two names over a range", "main :: function() int {\n    total := 0\n    for index, value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n", "E0917 main.pyco:3 `index`\n"),
        _one("a reference loop over a scalar", "main :: function() int {\n    for &item in 5 {\n    }\n    return 0\n}\n", "E0907 main.pyco:2 `5`\n"),
        _one("two names over a scalar", "main :: function() int {\n    for index, item in 5 {\n    }\n    return 0\n}\n", "E0907 main.pyco:2 `5`\n"),
        _one("split", "main :: function() []string {\n    text := \"a,b\"\n    return text.split(\",\")\n}\n", ""),
        _one("split by nothing", "main :: function() []string {\n    text := \"a,b\"\n    return text.split(\"\")\n}\n", "E1005 main.pyco:3 `\"\"`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void array_methods_hold_their_rules(test::context_t *context)
{
    // 09's other methods (005/06-2c, R31): each with its arguments (E0505 otherwise); an index or a count of any
    // integer type (E0910 otherwise); a value adapting to the element (E0316 otherwise); a writing one's receiver
    // assignable (E0609); `sort`'s element ordered (E0302, its note naming the element); a result left unused E0403,
    // its fix `_ = `; a fixed array's five alone (E0604 for the rest), and its constant index outside E0901, in `swap`
    // as in `[i]`.
    const program_case_t PROGRAMS[] = {
        _one("each method", "main :: function() (?int, int, bool, ?int, []int) {\n    a := [3, 1, 2]\n    a.insert(uint8(1), 7)\n    removed := a.remove(int64(0))\n    a.swap(0, uint16(1))\n    a.reserve(uint64(9))\n    a.sort()\n"
                            "    copy := a.reversed()\n    a.clear()\n    return a.last(), removed, copy.contains(2), copy.index_of(7), copy\n}\n", ""),
        _one("a fixed array's five", "main :: function() (bool, ?int, [3]int) {\n    g := [3]int{}\n    g.swap(0, 2)\n    g.sort()\n    return g.contains(1), g.index_of(0), g.reversed()\n}\n", ""),
        _one("an argument too few", "main :: function() int {\n    a := [1]\n    a.insert(0)\n    return 0\n}\n", "E0505 main.pyco:3 `a.insert(0)`\n"),
        _one("an argument too many", "main :: function() int {\n    a := [1]\n    a.clear(1)\n    return 0\n}\n", "E0505 main.pyco:3 `a.clear(1)`\n"),
        _one("an index that is no integer", "main :: function() int {\n    a := [1]\n    a.insert(1.5, 2)\n    a.swap(0, \"b\")\n    _ = a.remove(true)\n    a.reserve(2.0)\n    return 0\n}\n", "E0910 main.pyco:3 `1.5`\nE0910 main.pyco:4 `\"b\"`\nE0910 main.pyco:5 `true`\nE0910 main.pyco:6 `2.0`\n"),
        _one("a value of another type", "main :: function() int {\n    a := [1]\n    a.insert(0, \"x\")\n    _ = a.contains(\"x\")\n    _ = a.index_of(1.5)\n    return 0\n}\n", "E0316 main.pyco:3 `\"x\"`\nE0316 main.pyco:4 `\"x\"`\nE0305 main.pyco:5 `1.5`\n"),
        _one("a writing method on a constant", "ITEMS :: [1, 2]\n\nmain :: function() int {\n    ITEMS.sort()\n    ITEMS.clear()\n    return ITEMS.reversed().length() + (ITEMS.last() ?? 0)\n}\n", "E0609 main.pyco:4 `ITEMS`\nE0609 main.pyco:5 `ITEMS`\n"),
        _one("a sort of no order", "point :: struct { x int }\n\nmain :: function() int {\n    a := [point{}]\n    a.sort()\n    b := [true]\n    b.sort()\n    return 0\n}\n", "E0302 main.pyco:5 `sort`\n  note `sort` orders its elements, and `point` has no order: 11 orders scalars and strings\nE0302 main.pyco:7 `sort`\n  note `sort` orders its elements, and `bool` has no order: 11 orders scalars and strings\n"),
        _one("a result unused", "main :: function() int {\n    a := [1]\n    a.contains(1)\n    a.remove(0)\n    return 0\n}\n", "E0403 main.pyco:3 `a.contains(1)`\nE0403 main.pyco:4 `a.remove(0)`\n"),
        _one("a fixed array has five", "main :: function() int {\n    g := [3]int{}\n    g.insert(0, 1)\n    _ = g.last()\n    return 0\n}\n", "E0604 main.pyco:3 `insert`\nE0604 main.pyco:4 `last`\n"),
        _one("a fixed array's constant index outside", "main :: function() int {\n    g := [3]int{}\n    g.swap(0, 3)\n    g.swap(-1, 1)\n    at := 3\n    g.swap(at, 0)\n    return 0\n}\n", "E0901 main.pyco:3 `3`\nE0901 main.pyco:4 `-1`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void arrays_are_fields_of_structs(test::context_t *context)
{
    // 06 and 09: a struct's field of an array type, with no default its type's, the empty array, as `T{}` and an empty
    // optional's value take it (AQ166, AQ168: the checker had no default or zero for an array, so the field and the
    // struct were erroneous with nothing reported, and `?[]T`'s `none` the error type); and R3's depth as R25 amended
    // it, an array one level whatever its element, so a chain of structs each holding an array of the one before is
    // 2 deep at every link and compiles at any length, written in order and in reverse, while a chain by value with
    // an array of its top inside its bottom is E9918 at the link that reaches 65 by value alone.
    const program_case_t PROGRAMS[] = {
        _one("fields with no default", "holder :: struct { items []int, names []string, grid [][]int }\n\nmain :: function() (holder, int) {\n    h := holder{}\n    h.items.push(1)\n    return h, h.items.length()\n}\n", ""),
        _one("a field with a default", "holder :: struct { items []int = [1, 2] }\n\nmain :: function() holder {\n    return holder{}\n}\n", ""),
        // A struct past its size beside an array of a record declared after it (005-06-3d, DA27): `holder`, declared
        // before `half`, passes 2^31 bytes by a field beside its array; at R25 the array is a word whatever its
        // element, so `holder` is laid out, and reported, whether `half` is laid out yet or not.
        _one("a struct past its size beside an array of a record declared after it", "holder :: struct { cells []half, more [2147483647]uint8 }\n\nhalf :: struct { x int }\n\nmain :: function() int {\n    return 0\n}\n",
             "E9915 main.pyco:1 `holder`\n"),
        _one("an optional array", "holder :: struct { maybe ?[]string }\n\nmain :: function() (?[]int, holder) {\n    return none, holder{}\n}\n", ""),
        // A cycle by value is E0603 alone, an array beside it on the cycle's records legal (R25).
        _one("a cycle by value beside an array", "a :: struct { b b }\nb :: struct { a a, items []a }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `b`\n  label main.pyco:2 `a` in the cycle\n"),
        _one("an array of structs holding arrays", "named :: struct { tags []string }\n\nmain :: function() []named {\n    people := []named{}\n    people.push(named { .tags = [\"a\"] })\n    return people\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // Trials 0 and 1: s<n> holds `[]s<n-1>`, 100 links, in order and in reverse: every link 2 deep, compiles. Trials 2
    // to 4: s<n> holds s<n-1> by value and s0 holds `[]s<last>`, a cycle through the array: s<n> is n + 2 deep, so
    // s62 compiles at 64 and s63 is E9918 at 65, at s63's line, written in order (line 64) and in reverse (line 1).
    for (uint32_t trial = 0; trial < 5; trial++)
    {
        bool by_value = trial >= 2;
        uint32_t last = by_value ? bytecode::RECORD_DEPTH_MAXIMUM - 2 + (trial >= 3 ? 1 : 0) : 100;
        bool reversed = trial == 1 || trial == 4;
        core::string_builder_t chain = {.bytes = {.allocator = context->allocator}};
        bool chained = true;
        for (uint32_t written = 0; written <= last && chained; written++)
        {
            uint32_t level = reversed ? last - written : written;
            if (level == 0)
            {
                chained = core::append(&chain, core::text("s0 :: struct { x int")) && (!by_value || (core::append(&chain, core::text(", back []s")) && core::append_unsigned(&chain, last))) && core::append(&chain, core::text(" }\n"));
                continue;
            }
            chained = core::append_byte(&chain, 's') && core::append_unsigned(&chain, level) && core::append(&chain, core::text(by_value ? " :: struct { held s" : " :: struct { held []s")) && core::append_unsigned(&chain, level - 1) && core::append(&chain, core::text(" }\n"));
        }
        chained = chained && core::append(&chain, core::text(by_value ? "\nmain :: function() s" : "\nmain :: function() int {\n    deep := s")) && core::append_unsigned(&chain, last) &&
                  core::append(&chain, core::text(by_value ? " {\n    return s" : "{}\n    return deep.held.length()\n}\n")) && (!by_value || (core::append_unsigned(&chain, last) && core::append(&chain, core::text("{}\n}\n")))) && core::append_byte(&chain, '\0');
        PYCO_SCRIPT_REQUIRE(context, chained);
        const program_file_t chain_files[] = {{"main.pyco", chain.bytes.data}};
        compiled_program_t nested = {};
        compile_program(context->allocator, context->allocator, chain_files, 1, "main", &nested);
        char listing[64] = "";
        if (trial >= 3)
        {
            snprintf(listing, sizeof listing, "E9918 main.pyco:%u `s%u`\n", reversed ? 1 : last + 1, last);
        }
        const char *NAMES[5] = {"arrays of structs 100 long", "arrays of structs 100 long, in reverse", "structs 64 deep around an array of the top", "structs past 64 deep around an array of the top", "structs past 64 deep around an array of the top, in reverse"};
        PYCO_SCRIPT_CHECK(context, lists_as(context, &nested, listing, NAMES[trial]));
        destroy_program(&nested);
        core::destroy(&chain.bytes);
    }
}

void types_may_hold_arrays_of_themselves(test::context_t *context)
{
    // 06 R25 (AQ170): a struct or an enum may hold an array of itself, directly, through another record, through an
    // optional, a fixed array or a result, or under an alias or a distinct type over the array, since the array holds
    // its elements elsewhere: no cycle by value, the array one level of depth, the default an empty array. E0603 stays
    // for a cycle by value, through an optional or a fixed array (06).
    const program_case_t PROGRAMS[] = {
        _one("a tree built and read", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{}\n    tree.children.push(node{ .value = 1 })\n    tree.children[0].children.push(node{ .value = 2 })\n    return tree.children[0].children[0].value\n}\n", ""),
        _one("two structs through arrays", "a :: struct { bs []b }\nb :: struct { holders []a }\n\nmain :: function() int {\n    x := a{}\n    x.bs.push(b{})\n    x.bs[0].holders.push(x)\n    return x.bs[0].holders[0].bs.length()\n}\n", ""),
        _one("a cycle through an enum and a struct", "expr :: enum { leaf(value int), sum(terms []expr) }\nholder :: struct { e expr, more []holder }\n\nmain :: function() holder {\n    return holder{}\n}\n", ""),
        _one("around optionals, fixed arrays and results", "fault :: enum { bad }\nnode :: struct { kids []?node, maybe ?[]node, pairs [2][]node, tried []node or fault }\n\nmain :: function() node {\n    return node{}\n}\n", ""),
        _one("an alias and a distinct type over the array", "nodes :: []node\nfamily :: distinct nodes\nnode :: struct { value int, children nodes, kin family }\n\nmain :: function() int {\n    tree := node{}\n    tree.children.push(node{})\n    return tree.children.length() + nodes(tree.kin).length()\n}\n", ""),
        _one("a fixed array of itself stays E0603", "node :: struct { next [1]node }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `[1]node`\n"),
        _one("an optional of itself stays E0603", "node :: struct { value int, next ?node }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `?node`\n"),
        _one("a cycle by value closed through an array elsewhere", "a :: struct { b b, more []a }\nb :: struct { a a }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `b`\n  label main.pyco:2 `a` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // A type 100 arrays deep with no cycle, `[][]...int`, each array one level: 101 deep by the old count, 2 by R25's.
    core::string_builder_t deep = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&deep, core::text("holder :: struct { grid "));
    for (uint32_t level = 0; level < 100 && written; level++)
    {
        written = core::append(&deep, core::text("[]"));
    }
    written = written && core::append(&deep, core::text("int }\n\nmain :: function() holder {\n    return holder{}\n}\n")) && core::append_byte(&deep, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    const program_file_t deep_files[] = {{"main.pyco", deep.bytes.data}};
    compiled_program_t nested = {};
    compile_program(context->allocator, context->allocator, deep_files, 1, "main", &nested);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &nested, "", "100 arrays deep"));
    destroy_program(&nested);
    core::destroy(&deep.bytes);
}

void fixed_arrays_are_checked(test::context_t *context)
{
    // 09 and 005/06 R2, R8: `[N]T` where a type goes, its length a constant of any integer type (E0913 for one below 0
    // or no integer, 18's error for one no constant, E9915 for a type of 2^31 bytes); a literal of exactly its length
    // (E0902) or `[N]T{}`; `length()` its type's; a constant index outside it E0901, and a constant slice bound
    // E0901 exactly where every run would trap (R8 made exact), so `[0 ..= -1]` and `[4 ..< 4]` are empty; its type
    // where a value goes E0607 (moved from the unsupported lists at 06-2b), and its resizing methods none.
    const program_case_t PROGRAMS[] = {
        _one("09's example", "main :: function() ([4]int, int) {\n    grid := [4]int{}\n    grid[2] = 7\n    return grid, grid.length()\n}\n", ""),
        _one("a named type and a parameter", "grid :: [4]int\n\narea :: function(side grid) int {\n    return side[0] + side.length()\n}\n\nmain :: function() int {\n    return area([1, 2, 3, 4])\n}\n", ""),
        _one("a length of another integer type", "N :: uint8(4)\n\nmain :: function() int {\n    grid := [N]int{}\n    return grid.length()\n}\n", ""),
        _one("a length of 0", "main :: function() int {\n    empty := [0]int{}\n    return empty.length()\n}\n", ""),
        _one("a constant's element", "CELLS :: [4]int{}\nTHIRD :: CELLS[2]\n\nmain :: function() int {\n    return THIRD\n}\n", ""),
        _one("a literal of another length", "main :: function() [4]int {\n    return [1, 2, 3]\n}\n", "E0902 main.pyco:2 `[1, 2, 3]`\n"),
        _one("a length below 0", "grid :: [-1]int\n\nmain :: function() int {\n    return 0\n}\n", "E0913 main.pyco:1 `-1`\n"),
        _one("a length that is no integer", "grid :: [2.5]int\n\nflags :: [true]int\n\nmain :: function() int {\n    return 0\n}\n", "E0913 main.pyco:1 `2.5`\nE0913 main.pyco:3 `true`\n"),
        _one("a distinct type's length", "count :: distinct int\n\nN :: count(4)\n\ngrid :: [N]int\n\nlevel :: enum { low, high }\n\nbad :: [level.high]int\n\nmain :: function() int {\n    return 0\n}\n", "E0913 main.pyco:5 `N`\nE0913 main.pyco:9 `level.high`\n"),
        _one("a function's name for a length, with no value to fold (AQ542)",
             "twice :: function(v int) int {\n    return v * 2\n}\n\nsame :: function[T](held T) T {\n    return held\n}\n\ngrid :: [twice]int\n\nflags :: [same[int]]int\n\nmain :: function() int {\n    return twice(same(1))\n}\n",
             "E0913 main.pyco:9 `twice`\nE0913 main.pyco:11 `same[int]`\n"),
        _one("a length that is no constant", "main :: function() int {\n    n := 4\n    grid := [n]int{}\n    return grid.length()\n}\n", "E0209 main.pyco:3 `n`\n"),
        _one("a type of 2^31 bytes", "main :: function() int {\n    grid := [2147483648]uint8{}\n    return grid.length()\n}\n", "E9915 main.pyco:2 `[2147483648]uint8`\n"),
        _one("constant indexes outside", "main :: function() int {\n    grid := [4]int{}\n    return grid[4] + grid[-1] + grid[uint64(9)]\n}\n", "E0901 main.pyco:3 `4`\nE0901 main.pyco:3 `-1`\nE0901 main.pyco:3 `uint64(9)`\n"),
        _one("slices empty, not outside", "main :: function() ([]int, []int, []int) {\n    grid := [4]int{}\n    n := 2\n    return grid[0 ..= -1], grid[4 ..< 4], grid[n ..< 4]\n}\n", ""),
        _one("slices outside", "main :: function() int {\n    grid := [4]int{}\n    n := 2\n    a := grid[2 ..< 5]\n    b := grid[-1 ..< 2]\n    c := grid[3 ..< 2]\n    d := grid[0 ..= 4]\n    e := grid[5 ..< n]\n    f := grid[n ..= -2]\n    return a.length() + b.length() + c.length() + d.length() + e.length() + f.length()\n}\n", "E0901 main.pyco:4 `5`\nE0901 main.pyco:5 `-1`\nE0901 main.pyco:6 `3 ..< 2`\nE0901 main.pyco:7 `4`\nE0901 main.pyco:8 `5`\nE0901 main.pyco:9 `-2`\n"),
        // R34: a length resolves on demand, whatever order its declarations stand in, through a struct's fields too;
        // a cycle through it E0210.
        _one("a length naming a later constant", "holder :: struct { cells [N]int }\n\nN :: 4\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
        _one("a length through a later struct's default", "holder :: struct { cells [N]int }\n\nN :: other{}.size\n\nother :: struct { size int = 4 }\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
        _one("a length through an earlier struct's default", "other :: struct { size int = 4 }\n\nN :: other{}.size\n\nholder :: struct { cells [N]int }\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
        _one("a cycle through a length", "holder :: struct { cells [N]int, size int = 4 }\n\nN :: holder{}.size\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n"),
        _one("a cycle through a length, reversed", "N :: holder{}.size\n\nholder :: struct { cells [N]int, size int = 4 }\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `N`\n  label main.pyco:3 `cells` in the cycle\n"),
        // A literal naming every field, so no default it takes reaches the field's type: its own dependency on the
        // fields' types alone does.
        _one("a length through a literal naming every field", "holder :: struct { cells [N]int }\n\nN :: other { .size = 3, .cells = [1, 2] }.size\n\nother :: struct { size int = 4, cells [M]int }\n\nM :: 2\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
        _one("a cycle through a literal naming every field", "holder :: struct { cells [N]int, size int = 4 }\n\nN :: holder { .cells = [1, 2], .size = 2 }.size\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n"),
        _one("a cycle through a literal naming every field, reversed", "N :: holder { .cells = [1, 2], .size = 2 }.size\n\nholder :: struct { cells [N]int, size int = 4 }\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `N`\n  label main.pyco:3 `cells` in the cycle\n"),
        // Of a struct in error (E0603), whose layout nothing depends on, that is the one way to the fields' types, and
        // the constant's own cycle is reported beside the struct's (FX29).
        _one("a cycle through a literal of a struct in error", "holder :: struct { cells [N]int, size int = 4, next ?holder }\n\nN :: holder { .cells = [1, 2], .size = 2 }.size\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\nE0603 main.pyco:1 `?holder`\n"),
        _one("a cycle through a literal of a struct in error, reversed", "N :: holder { .cells = [1, 2], .size = 2 }.size\n\nholder :: struct { cells [N]int, size int = 4, next ?holder }\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `N`\n  label main.pyco:3 `cells` in the cycle\nE0603 main.pyco:3 `?holder`\n"),
        // AQ186: an array's `T{}` named by an alias or a distinct type is its default (it reached no arm, an error
        // unreported); with a value it has no field.
        _one("an alias's and a distinct type's literal", "row :: [4]int\n\nlist :: []int\n\nbase :: [3]int\n\ntrio :: distinct base\n\nmain :: function() int {\n    a := row{}\n    b := list{}\n    c := trio{}\n    return a.length() + b.length() + base(c).length()\n}\n", ""),
        _one("an alias's literal with a value", "row :: [4]int\n\nmain :: function() int {\n    a := row { .x = 1 }\n    return a.length()\n}\n", "E0604 main.pyco:4 `x`\n"),
        _one("a length in a signature", "area :: function(side [N]int) int {\n    return side.length()\n}\n\nN :: 3\n\nmain :: function() int {\n    return area([1, 2, 3])\n}\n", ""),
        _one("a length naming an earlier constant", "N :: 4\n\nholder :: struct { cells [N]int }\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
        // An E0603 cycle, an E0210 cycle through a length and an E1601 alias cycle side by side, each once, and in the
        // reverse order (R34: the errors a program gets do not depend on the walk's order).
        _one("three cycles side by side", "a :: struct { b b }\n\nb :: struct { a a }\n\nholder :: struct { cells [N]int, size int = 4 }\n\nN :: holder{}.size\n\nfirst_type :: second_type\n\nsecond_type :: first_type\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `b`\n  label main.pyco:3 `a` in the cycle\nE0210 main.pyco:5 `cells`\n  label main.pyco:7 `N` in the cycle\nE1601 main.pyco:9 `first_type`\n  label main.pyco:11 `second_type` in the cycle\n"),
        _one("three cycles side by side, reversed", "second_type :: first_type\n\nfirst_type :: second_type\n\nN :: holder{}.size\n\nholder :: struct { cells [N]int, size int = 4 }\n\nb :: struct { a a }\n\na :: struct { b b }\n\nmain :: function() int {\n    return 0\n}\n",
             "E1601 main.pyco:1 `second_type`\n  label main.pyco:3 `first_type` in the cycle\nE0210 main.pyco:5 `N`\n  label main.pyco:7 `cells` in the cycle\nE0603 main.pyco:9 `a`\n  label main.pyco:11 `b` in the cycle\n"),
        // Every kind that holds by value, through an alias and a distinct type, laid out at the depth its shape gives
        // (the assert that holds the two equal runs on each).
        _one("every kind by value through an alias and a distinct type", "leaf :: struct { x int = 1 }\n\nkept :: [2]leaf\n\nwrapped :: distinct ?leaf\n\nshape :: enum { dot, held(inside leaf) }\n\nholder :: struct { a ?leaf, b [3]leaf, c leaf or shape, d shape, e kept, f wrapped, g []kept }\n\nmain :: function() int {\n    return holder{}.b[1].x\n}\n", ""),
        _one("its type where a value goes", "show :: function(value int) {\n}\n\nmain :: function() int {\n    items := [3]int\n    total := uint64(1) + [4]int\n    show([4]int)\n    return 0\n}\n", "E0607 main.pyco:5 `[3]int`\nE0607 main.pyco:6 `[4]int`\nE0607 main.pyco:7 `[4]int`\n"),
        _one("a resizing method", "main :: function() int {\n    grid := [4]int{}\n    grid.push(1)\n    return grid.pop()\n}\n", "E0604 main.pyco:3 `push`\nE0604 main.pyco:4 `pop`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void fixed_lengths_resolve_across_modules_and_chains(test::context_t *context)
{
    // 06 R34: a length naming an imported constant, and a constant reading an imported struct's field through its
    // default; and aliases of a fixed array of structs a thousand deep by names, which the walk and the shape walk take
    // on their explicit stacks (the shape walk's stack case): names add no depth, so the holder is `a0`'s.
    const program_case_t PROGRAMS[] = {
        {.name = "an imported constant and an imported struct's field",
         .files = {{"main.pyco", "import shapes\n\nholder :: struct { cells [shapes.SIDE]int, more [N]int }\n\nN :: shapes.point{}.size\n\nmain :: function() int {\n    h := holder{}\n    return h.cells.length() + h.more.length()\n}\n"},
                   {"shapes.pyco", "export SIDE :: 3\n\nexport point :: struct { size int = 2 }\n"}},
         .count = 2,
         .listing = ""},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    core::string_builder_t chain = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&chain, core::text("tile :: struct { x int = 1 }\n\na0 :: [1]tile\n"));
    constexpr uint32_t DEEP = 1000;
    for (uint32_t index = 1; index <= DEEP && written; index++)
    {
        written = core::append(&chain, core::text("a")) && core::append_unsigned(&chain, index) && core::append(&chain, core::text(" :: a")) && core::append_unsigned(&chain, index - 1) && core::append(&chain, core::text("\n"));
    }
    written = written && core::append(&chain, core::text("\nholder :: struct { h a")) && core::append_unsigned(&chain, DEEP) && core::append(&chain, core::text(" }\n\nmain :: function() int {\n    return holder{}.h[0].x\n}\n")) && core::append_byte(&chain, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    const program_case_t DEEP_CASE[] = {_one("aliases of a fixed array a thousand deep by names", chain.bytes.data, "")};
    run_programs(context, DEEP_CASE, 1, "main", __FILE__, __LINE__);
    core::destroy(&chain.bytes);
}

void alias_roads_count_at_their_depth(test::context_t *context)
{
    // AQ189: R34's shape walk follows an alias or a distinct type again by a road deeper than any it has followed it
    // by, by value and elsewhere apart (once a walk, an alias reached at two depths counted at whichever came first,
    // so `?p or p` tripped the depth assert, and E9918 took the shallower road); a diamond of names stays linear.
    const program_case_t PROGRAMS[] = {
        _one("an alias reached at two depths", "problem :: enum { bad(code int), worse }\n\np :: problem\n\nholder :: struct { r ?p or p, n int }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("an alias reached at two depths, mirrored", "problem :: enum { bad(code int), worse }\n\np :: problem\n\nholder :: struct { r p or ?p, n int }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("an alias reached by value and elsewhere in one type", "node :: struct { r q or []q, n int }\n\nq :: node\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `q or []q`\n"),
        _one("an alias reached elsewhere and by value in one type", "node :: struct { r []q or q, n int }\n\nq :: node\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `[]q or q`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // Generated: a chain of structs `s<k>` k deep, `p` an alias of the last, and `holder` reaching it by a result's
    // two sides, `?p` four levels down and `p` two: holder is k + 5 deep, E9918 past 64. Then diamonds of aliases,
    // each level naming the next twice, at one depth (20 levels, 2^20 roads) and at two (14 levels, `?t or t`).
    for (uint32_t trial = 0; trial < 4; trial++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = true;
        const char *listing = "";
        const char *name = "";
        if (trial < 2)
        {
            uint32_t last = trial == 0 ? 59 : 60;
            written = core::append(&text, core::text("holder :: struct { r ?p or p }\n\np :: s")) && core::append_unsigned(&text, last) && core::append(&text, core::text("\n\ns1 :: struct { v int }\n"));
            for (uint32_t level = 2; level <= last && written; level++)
            {
                written = core::append_byte(&text, 's') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: struct { v s")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(" }\n"));
            }
            listing = trial == 0 ? "" : "E9918 main.pyco:1 `holder`\n";
            name = trial == 0 ? "64 deep by the deeper road through an alias" : "65 deep by the deeper road through an alias";
        }
        else
        {
            uint32_t levels = trial == 2 ? 20 : 14;
            const char *named = trial == 2 ? " or t" : " or ?t"; // the second side's
            written = core::append(&text, core::text("holder :: struct { v t0 }\n"));
            for (uint32_t level = 0; level < levels && written; level++)
            {
                written = core::append_byte(&text, 't') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: t")) && core::append_unsigned(&text, level + 1) && core::append(&text, core::text(named)) &&
                          core::append_unsigned(&text, level + 1) && core::append_byte(&text, '\n');
            }
            written = written && core::append_byte(&text, 't') && core::append_unsigned(&text, levels) && core::append(&text, core::text(" :: int\n"));
            name = trial == 2 ? "a diamond of aliases at one depth" : "a diamond of aliases at two depths";
        }
        written = written && core::append(&text, core::text("\nmain :: function() holder {\n    return holder{}\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const program_file_t files[] = {{"main.pyco", text.bytes.data}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, listing, name));
        destroy_program(&compiled);
        core::destroy(&text.bytes);
    }
}

void values_without_elements_are_e0914(test::context_t *context)
{
    // R39: an index or a slice of a value of no array, fixed array, string or map type is E0914, in every place an
    // element stands: a value, a target, a compound assignment, `++`, a reference argument, a chain, a constant (M3's
    // fallback ended each `unsupported (arrays)`). A distinct type over an array or a fixed array keeps none of its
    // base's elements or methods: E0914, E0907 and E0604 each with the conversion in a note, to its base by name or
    // through an alias of a written base; its `==` is the base's. A distinct string keeps its base's operations, as
    // committed since 005/05-1: a slice and `+` give the distinct type.
    const program_case_t PROGRAMS[] = {
        _one("a scalar's index", "f :: function() int {\n    count := 1\n    return count[missing]\n}\n", "E0914 main.pyco:3 `count[missing]`\nE0202 main.pyco:3 `missing`\n"),
        _one("a scalar's slice", "f :: function() int {\n    count := 1\n    return count[1 ..= missing]\n}\n", "E0914 main.pyco:3 `count[1 ..= missing]`\nE0202 main.pyco:3 `missing`\n"),
        _one("a literal's slice", "f :: function() int {\n    return (5)[1 ..= 2]\n}\n", "E0914 main.pyco:2 `(5)[1 ..= 2]`\n"),
        _one("a call's slice", "helper :: function() int {\n    return 5\n}\n\nf :: function() int {\n    return helper()[1 ..= 2]\n}\n", "E0914 main.pyco:6 `helper()[1 ..= 2]`\n"),
        _one("a call's slice dropped", "helper :: function() int {\n    return 5\n}\n\nf :: function() {\n    helper()[0 ..< 1]\n}\n", "E0914 main.pyco:6 `helper()[0 ..< 1]`\n"),
        _one("a conversion's and a built-in's slice", "f :: function() int {\n    count := 1\n    return int(count)[0 ..< 1] + abs(count)[0 ..< 1]\n}\n", "E0914 main.pyco:3 `int(count)[0 ..< 1]`\nE0914 main.pyco:3 `abs(count)[0 ..< 1]`\n"),
        _one("a method's and a field's slice", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\nf :: function() int {\n    spot := point{}\n    return spot.get()[0 ..< 1] + spot.x[0 ..< 1]\n}\n", "E0914 main.pyco:9 `spot.get()[0 ..< 1]`\nE0914 main.pyco:9 `spot.x[0 ..< 1]`\n"),
        _one("targets", "f :: function() int {\n    count := 1\n    count[1 ..= 2] = 3\n    count[0 ..< 1] += 1\n    count[0 ..< 1]++\n    return count\n}\n", "E0914 main.pyco:3 `count[1 ..= 2]`\nE0914 main.pyco:4 `count[0 ..< 1]`\nE0914 main.pyco:5 `count[0 ..< 1]`\n"),
        _one("a reference argument", "grow :: function(&mutable value int) {\n    value += 1\n}\n\nf :: function() {\n    count := 1\n    grow(&mutable count[0 ..< 1])\n}\n", "E0914 main.pyco:7 `count[0 ..< 1]`\n"),
        _one("a chain", "f :: function() int {\n    count := 1\n    return count[0 ..< 1][0] + count[0][0 ..< 1]\n}\n", "E0914 main.pyco:3 `count[0 ..< 1]`\nE0914 main.pyco:3 `count[0]`\n"),
        _one("constants", "LIMIT :: 3\n\nX :: LIMIT[0]\n\nY :: LIMIT[0 ..< 1]\n\npoint :: struct { x int = 5[1 ..= 2] }\n", "E0914 main.pyco:3 `LIMIT[0]`\nE0914 main.pyco:5 `LIMIT[0 ..< 1]`\nE0914 main.pyco:7 `5[1 ..= 2]`\n"),
        _one("a distinct type over a named fixed array", "row :: [3]int\n\ncells :: distinct row\n\nf :: function() int {\n    grid := cells{}\n    total := 0\n    for value in grid {\n        total += value\n    }\n    return grid[1] + grid.length() + total\n}\n", "E0907 main.pyco:8 `grid`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it to its base first, `row(grid)`\nE0914 main.pyco:11 `grid[1]`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it to its base first, `row(grid)`\nE0604 main.pyco:11 `length`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it to its base first, `row`\n"),
        _one("a distinct fixed array's own method near the name", "row :: [3]int\n\ncells :: distinct row\n\ncells.lengths :: function() int {\n    return row(this).length()\n}\n\nf :: function() int {\n    grid := cells{}\n    return grid.length() + grid.size()\n}\n", "E0604 main.pyco:11 `length`\n  note the nearest method is `lengths`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it to its base first, `row`\nE0604 main.pyco:11 `size`\n  note the nearest method is `lengths`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it to its base first, `row`\n"),
        _one("a distinct type over a written fixed array", "cells :: distinct [3]int\n\nf :: function() int {\n    grid := cells{}\n    return grid[0 ..< 1].length()\n}\n", "E0914 main.pyco:5 `grid[0 ..< 1]`\n  note `cells` keeps none of its base's elements or methods, only its operators: convert it through an alias of `[3]int`, written as `base :: [3]int`\n"),
        _one("a distinct array and string", "names :: distinct []string\n\nlabel :: distinct string\n\nf :: function() (int, int, bool) {\n    all := names{}\n    text := label{}\n    other := text\n    return all[0].length(), text[0 ..< 1].length(), text < other || all == names{}\n}\n", "E0914 main.pyco:9 `all[0]`\n  note `names` keeps none of its base's elements or methods, only its operators: convert it through an alias of `[]string`, written as `base :: []string`\n"),
        _one("a distinct string's slice and join as committed", "label :: distinct string\n\nsliced :: function(text label) label {\n    return text[0 ..< 1]\n}\n\njoined :: function(text label) label {\n    return text + text\n}\n\nmeasured :: function(text label) int {\n    count := 0\n    for each in text {\n        count += 1\n    }\n    return count + text.length()\n}\n", "W0203 main.pyco:3 `sliced`\nW0203 main.pyco:7 `joined`\nW0203 main.pyco:11 `measured`\nW0201 main.pyco:13 `each`\n"),
        _one("a distinct fixed array through its conversion", "row :: [3]int\n\ncells :: distinct row\n\nf :: function() (int, bool) {\n    grid := cells{}\n    other := grid\n    total := 0\n    for value in row(grid) {\n        total += value\n    }\n    return row(grid)[1] + row(grid).length() + row(grid)[0 ..< 2].length() + total, grid == other && !(grid != other)\n}\n", "W0203 main.pyco:1 `row`\nW0203 main.pyco:3 `cells`\nW0203 main.pyco:5 `f`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void folds_are_held_to_compile_time_limits(test::context_t *context)
{
    // R38 (AQ182): a fold counts against 18's limits, summed over a compile: memory 2^26 bytes, a string's 32 and
    // twice its length and an array's 64 a value (AQ664), a literal's own nothing; steps 2^20 pairs a constant
    // comparison compares (a fixed array's too, a repeated pair once). Past one, E9903 at the expression, naming the
    // limit, once a compile; nothing more is made after it. AQ182's doubling join, a fixed array's repeated form sliced
    // and as text by a length no source bounds, AQ175's shape compared, and constants each under the limit whose sum
    // passes it.
    const program_case_t PROGRAMS[] = {
        _one("a repeated form's slice past the memory", "BIG :: [100000000]int8{}\n\nPART :: BIG[0 ..< 100000000]\n\nmain :: function() int {\n    return PART.length()\n}\n", "E9903 main.pyco:3 `BIG[0 ..< 100000000]`\n"),
        _one("a repeated form's text past the memory", "BIG :: [30000000]int8{}\n\nTEXT :: \"{BIG}\"\n\nmain :: function() int {\n    return TEXT.length()\n}\n", "E9903 main.pyco:3 `\"{BIG}\"`\n"),
        _one("constants whose sum passes the memory", "A :: [1000000]int8{}\n\nB :: A[0 ..< 1000000]\n\nC :: A[0 ..< 1000000]\n\nD :: A[0 ..< 10]\n\nE :: A[0 ..< 1000000]\n\nmain :: function() int {\n    return B.length() + C.length() + D.length() + E.length()\n}\n", "E9903 main.pyco:5 `A[0 ..< 1000000]`\n"),
        _one("the memory's edge, within", "A :: [1048576]int8{}\n\nB :: A[0 ..< 1048576]\n\nmain :: function() int {\n    return B.length()\n}\n", ""),
        _one("the memory's edge, past", "A :: [1048577]int8{}\n\nB :: A[0 ..< 1048577]\n\nmain :: function() int {\n    return B.length()\n}\n", "E9903 main.pyco:3 `A[0 ..< 1048577]`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // Generated: AQ182's join, `S_k :: S_(k-1) + S_(k-1)` over 16 bytes to 24 levels; AQ175's shape in constants,
    // `A_k :: [A_(k-1), A_(k-1)]` to 21 levels, compared with itself.
    for (uint32_t trial = 0; trial < 3; trial++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = true;
        if (trial == 2)
        {
            // String slices: S19's joins count 33,554,976 bytes, and the third 6,000,000-byte slice passes the limit.
            written = core::append(&text, core::text("S0 :: \"0123456789abcdef\"\n"));
            for (uint32_t level = 1; level <= 19 && written; level++)
            {
                written = core::append_byte(&text, 'S') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: S")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(" + S")) &&
                          core::append_unsigned(&text, level - 1) && core::append_byte(&text, '\n');
            }
            written = written && core::append(&text, core::text("P :: S19[0 ..< 6000000]\nQ :: S19[0 ..< 6000000]\nR :: S19[0 ..< 6000000]\n\nmain :: function() int {\n    return P.length() + Q.length() + R.length()\n}\n"));
        }
        else if (trial == 0)
        {
            written = core::append(&text, core::text("S0 :: \"0123456789abcdef\"\n"));
            for (uint32_t level = 1; level <= 24 && written; level++)
            {
                written = core::append_byte(&text, 'S') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: S")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(" + S")) &&
                          core::append_unsigned(&text, level - 1) && core::append_byte(&text, '\n');
            }
            written = written && core::append(&text, core::text("\nmain :: function() int {\n    return S24.length()\n}\n"));
        }
        else
        {
            written = core::append(&text, core::text("A1 :: [1, 2]\n"));
            for (uint32_t level = 2; level <= 21 && written; level++)
            {
                written = core::append_byte(&text, 'A') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: [A")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(", A")) &&
                          core::append_unsigned(&text, level - 1) && core::append(&text, core::text("]\n"));
            }
            written = written && core::append(&text, core::text("SAME :: A21 == A21\n\nmain :: function() bool {\n    return SAME\n}\n"));
        }
        written = written && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const program_file_t files[] = {{"main.pyco", text.bytes.data}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        const char *const LISTINGS[] = {"E9903 main.pyco:21 `S19 + S19`\n", "E9903 main.pyco:22 `A21 == A21`\n", "E9903 main.pyco:23 `S19[0 ..< 6000000]`\n"};
        const char *const NAMES[] = {"AQ182's join", "AQ175's shape compared", "string slices past the memory"};
        PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, LISTINGS[trial], NAMES[trial]));
        destroy_program(&compiled);
        core::destroy(&text.bytes);
    }
    // The folder's pairs counted exactly (the auditor's ruling on R38): `A_k := [A_(k-1), A_(k-1)]` from `[1, 2]`
    // compares in 2^(k+1) - 2 pairs, so A19's comparison leaves 2 of 2^20 and two of A18's 4. Two defaults compare as
    // one pair whatever their length, a default against a literal (a struct's default holding it) a pair an element,
    // and each nesting by the same rule: so each trial's comparisons fill the limit exactly and compile, and one pair
    // more is E9903 at the comparison that passes it.
    struct pairs_t
    {
        const char *name;
        uint32_t base;     // the level of A compared with itself: 19, or 18 twice
        const char *added; // declarations after the base's, one a line
        uint32_t past;     // the 1-based line among `added` whose comparison passes the limit, or 0
    };
    const pairs_t PAIRS[] = {
        {"two defaults, a pair each", 19, "X :: [3]int{} == [3]int{}\nY :: [300]int{} == [300]int{}\n", 0},
        {"two defaults, a pair too many", 19, "X :: [3]int{} == [3]int{}\nY :: [300]int{} == [300]int{}\nZ :: [3]int{} == [3]int{}\n", 3},
        {"a default against a literal, a pair an element", 19, "pair :: struct { v [2]int = [0, 0] }\nX :: [2]int{} == pair{}.v\n", 0},
        {"a default against a literal, a pair too many", 19, "pair :: struct { v [2]int = [0, 0] }\nX :: [2]int{} == pair{}.v\nY :: [3]int{} == [3]int{}\n", 3},
        {"a nesting of defaults", 19, "X :: [2][3]int{} == [2][3]int{}\n", 0},
        {"a nesting of defaults, a pair too many", 19, "X :: [2][3]int{} == [2][3]int{}\nY :: [3]int{} == [3]int{}\n", 2},
        {"a nesting of a default against a literal", 18, "pair :: struct { v [2][1]int = [[0], [0]] }\nX :: [2][1]int{} == pair{}.v\n", 0},
        {"a nesting of a default against a literal, a pair too many", 18, "pair :: struct { v [2][1]int = [[0], [0]] }\nX :: [2][1]int{} == pair{}.v\nY :: [3]int{} == [3]int{}\n", 3},
    };
    for (const pairs_t &trial : PAIRS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("A1 :: [1, 2]\n"));
        for (uint32_t level = 2; level <= trial.base && written; level++)
        {
            written = core::append_byte(&text, 'A') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: [A")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(", A")) &&
                      core::append_unsigned(&text, level - 1) && core::append(&text, core::text("]\n"));
        }
        // Lines: A1 to A_base, then F (and G for two of A18), then the trial's.
        written = written && core::append(&text, core::text("F :: A")) && core::append_unsigned(&text, trial.base) && core::append(&text, core::text(" == A")) && core::append_unsigned(&text, trial.base) && core::append_byte(&text, '\n');
        uint32_t first = trial.base + 2;
        if (trial.base == 18)
        {
            written = written && core::append(&text, core::text("G :: A18 == A18\n"));
            first++;
        }
        written = written && core::append(&text, core::text(trial.added)) && core::append(&text, core::text("\nmain :: function() bool {\n    return F\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const program_file_t files[] = {{"main.pyco", text.bytes.data}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
        // Each constant but F unused (W0203) and, past the limit, the comparison that passes it.
        bool counted = compiled.checked;
        uint32_t errors = 0;
        for (uint32_t index = 0; index < diagnostics::count(&compiled.diagnostics); index++)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled.diagnostics, index);
            if (shown.code == diagnostics::code_t::w0203)
            {
                continue;
            }
            source::position_t position = source::position(&compiled.registry, shown.range.start);
            counted = counted && shown.code == diagnostics::code_t::e9903 && trial.past != 0 && position.line == first + trial.past - 1;
            errors++;
        }
        counted = counted && errors == (trial.past != 0 ? 1u : 0u);
        if (!counted)
        {
            lists_as(context, &compiled, "", trial.name);
        }
        PYCO_SCRIPT_CHECK(context, counted);
        destroy_program(&compiled);
        core::destroy(&text.bytes);
    }
    // Flat in a repeated form's length past the limit: its slice and its text form compile to E9903 with the compile's
    // tracked peak alike at two lengths past it (a slice at 2^25 and 2^30 elements, a text form, three bytes an
    // element, at 2^25 and 2^28), since nothing is made by the length before it is counted.
    for (uint32_t shape = 0; shape < 2; shape++)
    {
        const uint32_t LENGTHS[] = {uint32_t{1} << 25, uint32_t{1} << (shape == 0 ? 30 : 28)};
        size_t peaks[2] = {};
        for (uint32_t index = 0; index < 2; index++)
        {
            char source[256];
            snprintf(source, sizeof(source), shape == 0 ? "BIG :: [%u]int8{}\n\nPART :: BIG[0 ..< %u]\n\nmain :: function() int {\n    return PART.length()\n}\n"
                                                        : "BIG :: [%u]int8{}\n\nTEXT :: \"{BIG}\"\n\nmain :: function() int {\n    return TEXT.length()\n}\n",
                     LENGTHS[index], LENGTHS[index]);
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            const allocator_t *allocator = core::allocator_of(&tracking);
            const program_file_t files[] = {{"main.pyco", source}};
            compiled_program_t compiled = {};
            compile_program(allocator, allocator, files, 1, "main", &compiled);
            bool limited = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::e9903;
            PYCO_SCRIPT_CHECK(context, limited);
            peaks[index] = core::peak_bytes(&tracking);
            destroy_program(&compiled);
            core::destroy(&tracking);
        }
        printf("a repeated form's %s past the limit: a tracked peak of %zu bytes at %u elements, %zu at %u\n", shape == 0 ? "slice" : "text form", peaks[0], LENGTHS[0], peaks[1], LENGTHS[1]);
        PYCO_SCRIPT_CHECK(context, peaks[1] <= peaks[0] + peaks[0] / 8);
    }
}

void cycles_through_composed_types_are_e0210(test::context_t *context)
{
    // AQ271: a constant whose value reaches a struct by value through a composed type depends on that struct's layout,
    // its fields' types, so a length naming the constant is a cycle (E0210 at the first field in it, labelled at the
    // constant): through an optional, a fixed array, a constant holding one, an alias and a distinct type over each,
    // and an enum's payload. Before the fix each compiled with the error type in its model and nothing reported. An
    // array's elements and a map's values are held apart, so a constant through them is no cycle and compiles.
    const char *const HOLDER = "holder :: struct { cells [N]int, size int = 4 }\n\n";
    struct shape_t
    {
        const char *name;
        const char *constants;
        const char *listing;
    };
    const char *const AT_THREE = "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n";
    const char *const AT_FIVE = "E0210 main.pyco:1 `cells`\n  label main.pyco:5 `N` in the cycle\n";
    const shape_t SHAPES[] = {
        {"the fuzz's mutant", "N ::?holder{}.size\n", AT_THREE},
        {"an optional's value", "N :: ?holder{}?.size ?? 1\n", AT_THREE},
        {"a fixed array's element", "N :: [2]holder{}[0].size\n", AT_THREE},
        {"a constant holding an optional", "EMPTY :: ?holder{}\n\nN :: if EMPTY == none then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `EMPTY` in the cycle\n  label main.pyco:5 `N` in the cycle\n"},
        {"an alias of an optional", "maybe :: ?holder\n\nN :: maybe{}?.size ?? 1\n", AT_FIVE},
        {"a distinct fixed array", "pair :: distinct [2]holder\n\nN :: if pair{} == pair{} then 1 else 2\n", AT_FIVE},
        {"an enum's payload", "shape :: enum { empty, boxed(inner holder) }\n\nN :: if ?shape{} == none then 1 else 2\n", AT_FIVE},
        {"a struct holding it", "outer :: struct { inner holder }\n\nN :: if ?outer{} == none then 1 else 2\n", AT_FIVE},
        // The field's default, `none`, is made of the zero of the type it holds, so it is in the cycle too.
        {"a struct's field of a composed type", "outer :: struct { inner ?[2]holder }\n\nN :: if outer{}.inner == none then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `inner` in the cycle\n  label main.pyco:5 `N` in the cycle\n"},
        {"no cycle: an array's elements", "N :: []holder{}.length() + 2\n", ""},
        {"no cycle: a map's values", "N :: [string: holder]{}.length() + 3\n", ""},
        {"no cycle: an optional array", "EMPTY :: ?[]holder{}\n\nN :: if EMPTY == none then 1 else 2\n", ""},
        {"an array literal's element", "N :: [?holder{}].length()\n", AT_THREE},
        {"a map literal's value", "N :: [1: ?holder{}].length()\n", AT_THREE},
        {"a result's success", "failure :: enum { bad }\n\noutcome :: holder or failure\n\nN :: if outcome{} == outcome{} then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:7 `N` in the cycle\n"},
        // AQ280: a value of a type made with no literal, by each form of 18 that names a type in a constant's
        // expression: an enum's case (with no payload, with one, and through a constant), a conversion to an alias
        // and to a distinct type, and a type argument. A script call's function is a node of the walk (plans/
        // 006-abstraction 04 R14, R17): its signature's `?holder` needs `holder`'s layout, and so its field's length,
        // `N`, which calls it: E0210 (AQ283), the call itself still `unsupported` until 04-1's run.
        {"an enum's case", "wrap :: enum { empty, full(inside holder) }\n\nN :: if wrap.empty == wrap.empty then 1 else 2\n", AT_FIVE},
        {"an enum's case with a payload", "wrap :: enum { empty, count(n int), full(inside holder) }\n\nN :: if wrap.count(1) == wrap.empty then 1 else 2\n", AT_FIVE},
        {"a constant holding a case", "wrap :: enum { empty, full(inside holder) }\n\nKEPT :: wrap.empty\n\nN :: if KEPT == KEPT then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:5 `KEPT` in the cycle\n  label main.pyco:7 `N` in the cycle\n"},
        {"a conversion to an alias", "maybe :: ?holder\n\nN :: if maybe(none) == none then 1 else 2\n", AT_FIVE},
        {"a conversion to a distinct type", "maybe :: distinct ?holder\n\nN :: if maybe(none) == maybe(none) then 1 else 2\n", AT_FIVE},
        // The call's instance is a node of the cycle too (plans/006-abstraction 04 R14), placed at its generic.
        {"a type argument", "empty :: function[T]() ?T {\n    return none\n}\n\nN :: if empty[holder]() == none then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `empty` in the cycle\n  label main.pyco:7 `N` in the cycle\n"},
        // A call in error has no instance to stand in the cycle, so its type argument alone reaches the length (VA7).
        {"a type argument of a call in error", "count :: function[T](values []T) int {\n    return values.length()\n}\n\nN :: count[holder]([]) + 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:7 `N` in the cycle\nE0912 main.pyco:7 `[]`\n"},
        {"a script call's result", "empty :: function() ?holder {\n    return none\n}\n\nN :: if empty() == none then 1 else 2\n",
         "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `empty` in the cycle\n  label main.pyco:7 `N` in the cycle\n"},
        {"no cycle: a case of an array's payload", "wrap :: enum { empty, many(items []holder) }\n\nN :: if wrap.empty == wrap.empty then 1 else 2\n", ""},
        {"no cycle: an index's constant", "ITEMS :: [3, 4]\n\nAT :: 1\n\nN :: ITEMS[AT]\n", "W0203 main.pyco:1 `holder`\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(SHAPES); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HOLDER)) && core::append(&text, core::text(SHAPES[index].constants)) &&
                                         core::append(&text, core::text("\nmain :: function() int {\n    return N\n}\n")) && core::append_byte(&text, 0));
        const program_case_t one = {.name = SHAPES[index].name, .files = {{"main.pyco", reinterpret_cast<const char *>(text.bytes.data)}}, .count = 1, .listing = SHAPES[index].listing};
        run_programs(context, &one, 1, "main", __FILE__, __LINE__);
        core::destroy(&text.bytes);
    }
    // AQ280: a type argument to another module's function; that module's own types need no constant of this one (17's
    // imports are acyclic), so its brackets are walked, and the call's instance joins the cycle (04 R14).
    const program_case_t QUALIFIED = {
        .name = "a type argument to another module's function",
        .files = {{"main.pyco", "import shapes\n\nholder :: struct { cells [N]int, size int = 4 }\n\nN :: if shapes.empty[holder]() == none then 1 else 2\n\nmain :: function() int {\n    return N\n}\n"},
                  {"shapes.pyco", "export empty :: function[T]() ?T {\n    return none\n}\n"}},
        .count = 2,
        .listing = "E0210 main.pyco:3 `cells`\n  label main.pyco:5 `N` in the cycle\n  label shapes.pyco:1 `empty` in the cycle\n"};
    run_programs(context, &QUALIFIED, 1, "main", __FILE__, __LINE__);
    // AQ532: a result's default is its success's, met by its type's syntax while a length in it is being resolved: the
    // success's fields are in the cycle, and the error's first payload is no part of it.
    const program_case_t RESULTS[] = {
        {.name = "a length in a result, its success's default in the cycle",
         .files = {{"main.pyco", "holder :: struct { r [N]spot or fault, n int = 4 }\n\nN :: holder{}.n\n\nspot :: struct { width int = N }\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return N\n}\n"}},
         .count = 1,
         .listing = "E0210 main.pyco:1 `r`\n  label main.pyco:3 `N` in the cycle\n  label main.pyco:5 `width` in the cycle\n"},
        {.name = "a length in a result, its error's default no part of it",
         .files = {{"main.pyco", "holder :: struct { r [N]int or problem, n int = 4 }\n\nN :: holder{}.n\n\nspot :: struct { width int = N }\n\nproblem :: enum { bad(at spot), worse }\n\nmain :: function() int {\n    return N\n}\n"}},
         .count = 1,
         .listing = "E0210 main.pyco:1 `r`\n  label main.pyco:3 `N` in the cycle\n"},
    };
    run_programs(context, RESULTS, PYCO_SCRIPT_COUNT_OF(RESULTS), "main", __FILE__, __LINE__);
    // A generic named with its type arguments before its signature is made, the two in one cycle: it is known a generic
    // by its syntax, so nothing is said of its arguments (GY2: a false E1405 beside the cycle).
    const program_case_t NAMED = {
        .name = "a generic named with its type arguments, its parameter's length the constant",
        .files = {{"main.pyco", "pick :: function[T](x [N]T) int {\n    return 3\n}\n\nN :: pick[int]\n\nmain :: function() int {\n    return 1\n}\n"}},
        .count = 1,
        .listing = "E0210 main.pyco:5 `N`\n  label main.pyco:1 `pick` in the cycle\n"};
    run_programs(context, &NAMED, 1, "main", __FILE__, __LINE__);
}
