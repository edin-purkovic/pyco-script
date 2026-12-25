// tests/semantic/span_tests.cpp - spans in the checker (11, plans/005-data 07-3, R11, R24, R25): `span[T]` a `&` or
// `&mutable` parameter's own type alone (E1102 by value, E1103 anywhere else, E1405 and E1406 for its arguments); an
// array, a fixed array, a span or a slice of one bound to it, a `&mutable` one's an assignable path (E0510 for a
// temporary); its value never kept (E1103); an element read and written, `length()` alone of the methods, the four
// `for` forms, `==` and the text form; a by-value loop over a span holding it against writes (R24) and two parts of one
// array overlapping (R25); `span` as a value E0607.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void span_types_are_parameters_alone(test::context_t *context)
{
    // 11: `&values span[T]` and `&mutable values span[T]`; by value E1102 at the type; anywhere else E1103 at the
    // span, inside another type included; one type argument (E1405), and `span` alone E1406.
    const program_case_t PROGRAMS[] = {
        _one("both modes", "total :: function(&values span[int]) int {\n    return values.length()\n}\n\ndouble_all :: function(&mutable values span[int]) {\n    values[0] *= 2\n}\n\nmain :: function() int {\n    numbers := [1, 2]\n    double_all(&mutable numbers)\n    return total(numbers)\n}\n", ""),
        _one("by value", "total :: function(values span[int]) int {\n    return 0\n}\n\nmain :: function() int {\n    return total([1, 2])\n}\n", "E1102 main.pyco:1 `span[int]`\n"),
        _one("a result", "first :: function(&values span[int]) span[int] {\n    return values\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1103 main.pyco:1 `span[int]`\n"),
        _one("a field", "holder :: struct { values span[int] }\n\nmain :: function() int {\n    return 0\n}\n", "E1103 main.pyco:1 `span[int]`\n"),
        _one("inside another type", "total :: function(&values []span[int]) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1103 main.pyco:1 `span[int]`\n"),
        _one("two type arguments", "total :: function(&values span[int, int]) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1405 main.pyco:1 `span[int, int]`\n"),
        _one("no type argument", "total :: function(&values span) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1406 main.pyco:1 `span`\n"),
        _one("a value", "main :: function() int {\n    return span\n}\n", "E0607 main.pyco:2 `span`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void spans_bind_and_never_escape(test::context_t *context)
{
    // 11, R11: an array, a fixed array, a span and a slice of any bind; a `&mutable` span's argument an assignable
    // path (E0510 for a temporary, as for an array); another element type E0506 at the argument. A span's value kept
    // is E1103 at it: a local, an array literal's element, a whole assignment.
    const program_case_t PROGRAMS[] = {
        _one("what binds", "total :: function(&values span[int]) int {\n    return values.length()\n}\n\nscale :: function(&mutable values span[int]) {\n    values[0] = total(values) + total(values[0 ..< 1])\n}\n\nmain :: function() int {\n    numbers := [1, 2, 3]\n    cells := [2]int{}\n    scale(&mutable numbers[1 ..< 3])\n    scale(&mutable cells)\n    return total(numbers) + total([7, 8]) + total(cells) + total(numbers[0 ..< 2])\n}\n", ""),
        _one("a temporary to `&mutable`", "scale :: function(&mutable values span[int]) {\n    values[0] = 1\n}\n\nmain :: function() int {\n    scale(&mutable [1, 2])\n    return 0\n}\n", "E0510 main.pyco:6 `[1, 2]`\n"),
        _one("another element type", "total :: function(&values span[int]) int {\n    return 0\n}\n\nmain :: function() int {\n    names := [\"a\"]\n    return total(names)\n}\n", "E0506 main.pyco:7 `names`\n  label main.pyco:1 `values` this parameter takes `span[int]`\n"),
        _one("kept in a local", "first_of :: function(&values span[int]) int {\n    view := values\n    return view[0]\n}\n\nmain :: function() int {\n    return first_of([1, 2])\n}\n", "E1103 main.pyco:2 `values`\n  label main.pyco:2 `values` stored in a variable\n"),
        _one("kept in a literal", "first_of :: function(&values span[int]) int {\n    kept := [values]\n    return 0\n}\n\nmain :: function() int {\n    return first_of([1, 2])\n}\n", "E1103 main.pyco:2 `values`\n  label main.pyco:2 `values` stored in an element\n"),
        _one("assigned whole", "swap :: function(&mutable values span[int], &mutable other span[int]) {\n    values = other\n}\n\nmain :: function() int {\n    a := [1]\n    b := [2]\n    swap(&mutable a, &mutable b)\n    return 0\n}\n", "E1103 main.pyco:2 `other`\n  label main.pyco:2 `other` stored in a variable\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void spans_are_read_and_written_as_arrays(test::context_t *context)
{
    // 11: an element read and written (a `&` span's written is its parameter's error), `length()` and no other
    // method, the four `for` forms, `==` and the text form.
    const program_case_t PROGRAMS[] = {
        _one("the forms", "sum :: function(&values span[int]) int {\n    total := 0\n    for value in values {\n        total += value\n    }\n    for index, value in values {\n        total += index * value\n    }\n    for &value in values {\n        total += value\n    }\n    return total + values.length()\n}\n\nbump :: function(&mutable values span[int], &other span[int]) bool {\n    for index, &mutable value in values {\n        value += index\n    }\n    return values == other && \"{values}\".length() > 0\n}\n\nmain :: function() int {\n    numbers := [1, 2]\n    others := [3, 4]\n    _ = bump(&mutable numbers, others[0 ..< 1])\n    return sum(numbers)\n}\n", ""),
        _one("a `&` span written", "set :: function(&values span[int]) {\n    values[0] = 1\n}\n\nmain :: function() int {\n    set([1])\n    return 0\n}\n", "E0512 main.pyco:2 `values`\n  note a `&` parameter only reads the caller's value: make it `&mutable` for the caller's variable to change\n"),
        _one("a method an array has", "grow :: function(&mutable values span[int]) {\n    values.push(1)\n}\n\nmain :: function() int {\n    numbers := [1]\n    grow(&mutable numbers)\n    return 0\n}\n", "E0604 main.pyco:2 `push`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void span_loops_and_parts_hold_their_paths(test::context_t *context)
{
    // R24: inside a by-value loop over a span, a write of it is E1101, labelled at the loop's span: an element
    // assigned, a `&mutable` use of it or of a part, a method that writes one, a reference loop over it; a read is
    // allowed. R25: two parts of one array overlap whatever their bounds, E0511.
    const program_case_t PROGRAMS[] = {
        _one("a read inside", "sum :: function(&values span[int]) int {\n    total := 0\n    for value in values {\n        total += value + values[0]\n    }\n    return total\n}\n\nmain :: function() int {\n    return sum([1, 2])\n}\n", ""),
        _one("an element assigned inside", "zero :: function(&mutable values span[int]) {\n    for value in values {\n        values[0] = value\n    }\n}\n\nmain :: function() int {\n    numbers := [1, 2]\n    zero(&mutable numbers)\n    return 0\n}\n",
             "E1101 main.pyco:3 `values[0]`\n  label main.pyco:2 `values` the loop over the span holds it here\n"),
        _one("passed `&mutable` inside", "touch :: function(&mutable values span[int]) {\n    values[0] = 1\n}\n\nzero :: function(&mutable values span[int]) {\n    for value in values {\n        touch(&mutable values)\n    }\n}\n\nmain :: function() int {\n    numbers := [1, 2]\n    zero(&mutable numbers)\n    return 0\n}\n",
             "E1101 main.pyco:7 `values`\n  label main.pyco:6 `values` the loop over the span holds it here\n"),
        _one("a read method inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        r += at[0].size()\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             ""),
        _one("a mutable method of an element inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        at[0].grow(1)\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at[0]`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("an element's array pushed to inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        at[0].l.push(1)\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at[0].l`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("an element's map cleared inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        at[0].m.clear()\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at[0].m`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("an element's map's entry assigned inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        at[0].m[\"b\"] = 2\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at[0].m[\"b\"]`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("a map's value of an element bound `&mutable` inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        if &mutable v := at[0].m[\"a\"] {\n            v += 1\n        }\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at[0].m[\"a\"]`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("a map's value of an element bound `&` inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        if &v := at[0].m[\"a\"] {\n            r += v\n        }\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             ""),
        _one("a `&mutable` loop over it inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        for &mutable v in at {\n            v.x += 1\n        }\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("a `&` loop over it inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        for &v in at {\n            r += v.x\n        }\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:14 `at`\n  label main.pyco:13 `at` the loop over the span holds it here\n"),
        _one("a part of an element passed `&mutable` inside", "spot :: struct { x int = 1, l []int = [5], m [string: int] = [\"a\": 1] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\nspot.size :: function() int {\n    return this.x\n}\n\nwritten :: function(&mutable l []int) {\n    l.push(1)\n}\n\nwalk :: function(&mutable at span[spot]) int {\n    r := 0\n    for one in at {\n        written(&mutable at[0].l)\n        r += one.x\n    }\n    return r\n}\n\nmain :: function() int {\n    spots := [spot{}]\n    spots[0].grow(spots[0].size())\n    return walk(&mutable spots)\n}\n",
             "E1101 main.pyco:18 `at[0].l`\n  label main.pyco:17 `at` the loop over the span holds it here\n"),
        _one("two parts of one array", "mix :: function(&mutable left span[int], &right span[int]) {\n    left[0] = right[0]\n}\n\nmain :: function() int {\n    numbers := [1, 2, 3, 4]\n    mix(&mutable numbers[0 ..< 2], numbers[2 ..< 4])\n    return 0\n}\n",
             "E0511 main.pyco:7 `numbers[2 ..< 4]`\n  label main.pyco:7 `numbers[0 ..< 2]` passed here too\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_part_of_a_span_is_an_argument_alone(test::context_t *context)
{
    // AQ266: a part of a span is a span, so it stands only as the whole of an argument a span parameter takes (11);
    // anywhere else it would be a caller's own span read, which R27 never lets one be, and it is E1103 at the slice.
    // Each place a slice of a span can stand: an operand, a loop's subject, a receiver, an index's base, an
    // interpolation, a by-value argument and a `&` one of an array parameter, a `return`, a field's value, a literal's
    // element, a `match` subject, a local, and a slice of one passed on; beside them what binds, accepted.
    const program_case_t PROGRAMS[] = {
        _one("what binds", "total :: function(&values span[int]) int {\n    return values.length()\n}\n\nscale :: function(&mutable values span[int]) {\n    values[0] = total(values[0 ..< 1]) + total(values[1 ..< 2])\n}\n\nmain :: function() int {\n    numbers := [1, 2, 3]\n    scale(&mutable numbers)\n    return total(numbers[0 ..< 2]) + 1\n}\n", ""),
        _one("an operand", "same :: function(&values span[int]) bool {\n    return values[0 ..< 1] == values[1 ..< 2]\n}\n\nmain :: function() int {\n    _ = same([1, 1])\n    return 0\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\nE1103 main.pyco:2 `values[1 ..< 2]`\n"),
        _one("a loop's subject", "sum :: function(&values span[int]) int {\n    total := 0\n    for value in values[1 ..< 2] {\n        total += value\n    }\n    return total\n}\n\nmain :: function() int {\n    return sum([1, 2])\n}\n", "E1103 main.pyco:3 `values[1 ..< 2]`\n"),
        _one("a receiver", "size :: function(&values span[int]) int {\n    return values[1 ..< 2].length()\n}\n\nmain :: function() int {\n    return size([1, 2])\n}\n", "E1103 main.pyco:2 `values[1 ..< 2]`\n"),
        _one("an index's base", "second :: function(&values span[int]) int {\n    return values[0 ..< 2][1]\n}\n\nmain :: function() int {\n    return second([1, 2])\n}\n", "E1103 main.pyco:2 `values[0 ..< 2]`\n"),
        _one("an interpolation", "shown :: function(&values span[int]) int {\n    return \"{values[0 ..< 1]}\".length()\n}\n\nmain :: function() int {\n    return shown([1, 2])\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\n"),
        _one("a by-value argument", "count :: function(items []int) int {\n    return items.length()\n}\n\nsize :: function(&values span[int]) int {\n    return count(values[0 ..< 1])\n}\n\nmain :: function() int {\n    return size([1, 2])\n}\n", "E1103 main.pyco:6 `values[0 ..< 1]`\n"),
        _one("an array's `&` argument", "peek :: function(&items []int) int {\n    return items.length()\n}\n\nsize :: function(&values span[int]) int {\n    return peek(values[0 ..< 1])\n}\n\nmain :: function() int {\n    return size([1, 2])\n}\n", "E1103 main.pyco:6 `values[0 ..< 1]`\n"),
        _one("a return", "part :: function(&values span[int]) []int {\n    return values[0 ..< 1]\n}\n\nmain :: function() int {\n    return part([1, 2]).length()\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\n"),
        _one("a field's value", "holder :: struct { items []int }\n\nmade :: function(&values span[int]) int {\n    kept := holder { .items = values[0 ..< 1] }\n    return kept.items.length()\n}\n\nmain :: function() int {\n    return made([1, 2])\n}\n", "E1103 main.pyco:4 `values[0 ..< 1]`\n"),
        _one("a literal's element", "made :: function(&values span[int]) int {\n    kept := [values[0 ..< 1]]\n    return kept.length()\n}\n\nmain :: function() int {\n    return made([1, 2])\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\n"),
        _one("a match subject", "tested :: function(&values span[int]) int {\n    return match values[0 ..< 1] {\n        _ => 1\n    }\n}\n\nmain :: function() int {\n    return tested([1, 2])\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\n"),
        _one("a local", "kept :: function(&values span[int]) int {\n    part := values[0 ..< 1]\n    return 0\n}\n\nmain :: function() int {\n    return kept([1, 2])\n}\n", "E1103 main.pyco:2 `values[0 ..< 1]`\n"),
        _one("a slice of one passed on", "total :: function(&values span[int]) int {\n    return values.length()\n}\n\nnested :: function(&values span[int]) int {\n    return total(values[0 ..< 2][1 ..< 2])\n}\n\nmain :: function() int {\n    return nested([1, 2])\n}\n", "E1103 main.pyco:6 `values[0 ..< 2]`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_span_in_parentheses_escapes(test::context_t *context)
{
    // AQ632: what parentheses hold is a value, and a span is none outside a parameter, so a whole span in them is
    // E1103, as a part of one is (11), with the fix that drops them; an element in them is a value like any.
    const program_case_t PROGRAMS[] = {
        _one("an argument",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return total((values))\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("a receiver",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return (values).length()\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("an index's base",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return (values)[0]\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("a slice's base",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return total((values)[0 ..< 1])\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("a loop's subject",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    for value in (values) {\n        return value\n    }\n    return 0\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("an operand",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return if (values) == values then 1 else 0\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("twice",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return total(((values)))\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             "E1103 main.pyco:6 `(values)`\n  label main.pyco:6 `(values)` in parentheses it would be a value\n"),
        _one("an element in them",
             "export total :: function(&values span[int]) int {\n    return values.length()\n}\n\ntaken :: function(&values span[int]) int {\n    return (values[0])\n}\n\nmain :: function() int {\n    return taken([1, 2])\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_index_that_reads_a_span_writes_none_of_it(test::context_t *context)
{
    // AQ635: a span has no storage to keep an element as it was, so an index whose call writes the span is E0511 at the
    // write where the element or a part of it is read. Not where its place is taken, which an array too finds after its
    // index: any method's receiver, through the fields of the `?.` steps before it too (AQ626, AQ640), a reference
    // argument, a target, a reference loop's subject; nor past the first index, in a part's bounds, or for a write of
    // something else.
    const program_case_t PROGRAMS[] = {
        _one("the element",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return taken(s[zero(&mutable s)])\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("a field",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("an element of a field",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].l[0]\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("a string's method",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].n.length()\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a step's field",
             "export cell :: struct { x int, l []int = [1], m ?inner = inner{}, n string }\n\nexport inner :: struct { w int }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].m?.w ?? 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:23 `s`\n  label main.pyco:23 `s` the element read here is found once its index is evaluated\n"),
        _one("a chain's method that reads",
             "export cell :: struct { x int, l []int = [1], m ?inner = inner{}, n string }\n\nexport inner :: struct { w int, k ?[]int = [1] }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].m?.k?.length() ?? 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a step's method that reads",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].m?.length() ?? 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a field's walk",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    for value in s[zero(&mutable s)].l {\n        return value\n    }\n    return 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("in parentheses",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return (s[zero(&mutable s)]).x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("an operand",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return 1 + s[zero(&mutable s)].x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("an index of an index",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[s[zero(&mutable s)].x].x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             "E0511 main.pyco:21 `s`\n  label main.pyco:21 `s` the element read here is found once its index is evaluated\n"),
        _one("a method's receiver",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].at(1)\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a list's method",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[zero(&mutable s)].l.length()\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a reference argument",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return read(s[zero(&mutable s)])\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a target",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    s[zero(&mutable s)].x = 1\n    return 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a compound target",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    s[zero(&mutable s)].x += 1\n    return 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a writing step",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    s[zero(&mutable s)].m?.push(1)\n    return 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a reference loop",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    for &value in s[zero(&mutable s)].l {\n        return value\n    }\n    return 0\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("an index further in",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[0].l[zero(&mutable s)]\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("a part's bounds",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return zero(&mutable s[zero(&mutable s) ..< 2])\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("an index that reads it",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    return s[s[0].x].x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
        _one("another's write",
             "export cell :: struct { x int, l []int = [1], m ?[]int = [1], n string }\n\ncell.at :: function(i int) int {\n    return this.x + i\n}\n\nexport zero :: function(&mutable values span[cell]) int {\n    values[0].x = 0\n    return 0\n}\n\nexport taken :: function(value cell) int {\n    return value.x\n}\n\nexport read :: function(&value cell) int {\n    return value.at(0)\n}\n\nstep :: function(&mutable s span[cell]) int {\n    others := [cell{}]\n    return s[zero(&mutable others)].x\n}\n\nmain :: function() int {\n    cells := [cell{}, cell{}]\n    return step(&mutable cells)\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
