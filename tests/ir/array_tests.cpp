// tests/ir/array_tests.cpp - dynamic arrays in the IR (plans/005-data 06, 06-1): what each form computes, by the
// interpreter and again optimized (runs_as), each expected outcome what docs/language/09 says the program does, on the
// case's tracking allocator, so a count left over fails it (R3).

#include "programs.h"
#include "../semantic/fixed_matrix.h"

#include <stdio.h>

using namespace pyco_script;

struct _row_t
{
    const char *name;
    const char *text;
    const char *expected;
};

void arrays_run_as_values(test::context_t *context)
{
    // 09's literals, elements, slices, `length()`, `push`, `pop`, `==` and the by-value loop; 11's value semantics, a
    // copy shared until one side changes it; 18's constant arrays, copied out and changed; 10's `split`; and each trap
    // of 06-1 at its place.
    const _row_t ROWS[] = {
        {"a literal, its length and an element", "main :: function() ([]int, int, int) {\n    items := [10, 20, 30]\n    return items, items.length(), items[1]\n}\n", "returned [10, 20, 30], 3, 20"},
        {"untyped constants alone (R23)", "main :: function() ([]float, []float, []int) {\n    a := [1, 2.5]\n    b := [2.5, 1]\n    return a, b, [1, 2]\n}\n", "returned [1.0, 2.5], [2.5, 1.0], [1, 2]"},
        {"the empty array", "main :: function() ([]int, int) {\n    items := []int{}\n    return items, items.length()\n}\n", "returned []int{}, 0"},
        {"09's index past the end", "main :: function() int {\n    numbers := [1, 2, 3]\n    position := 3\n    return numbers[position]\n}\n", "trapped with index_out_of_bounds at 4:12"},
        {"09's pop of the empty array", "main :: function() int {\n    stack := []int{}\n    return stack.pop()\n}\n", "trapped with array_empty at 3:12"},
        {"push and pop", "main :: function() ([]int, int) {\n    items := [1, 2]\n    items.push(3)\n    items.push(4)\n    last := items.pop()\n    return items, last\n}\n", "returned [1, 2, 3], 4"},
        {"slices", "main :: function() ([]int, []int, []int) {\n    numbers := [10, 20, 30, 40]\n    return numbers[1 ..= 2], numbers[0 ..< 0], numbers[3 ..< 4]\n}\n", "returned [20, 30], []int{}, [40]"},
        {"09's push in a by-value loop", "main :: function() []int {\n    list := [1, 2]\n    for item in list {\n        list.push(item * 10)\n    }\n    return list\n}\n", "returned [1, 2, 10, 20]"},
        {"11's value semantics",
         "point :: struct { x int, y int }\n\nmain :: function() (int, int, int, int) {\n    first := point { .x = 1 }\n    second := first\n    second.x = 5\n    numbers := [1, 2, 3]\n    alias := numbers\n    alias[0] = 9\n"
         "    return first.x, second.x, numbers[0], alias[0]\n}\n",
         "returned 1, 5, 1, 9"},
        // AQ184: a fixed array's slices, a new `[]T` of a copy, by bounds of every integer type, widened to 64 bits:
        // `..=`'s end one past its last, `0 ..= -1` empty, an unsigned all-ones last outside, a negative first outside.
        {"a fixed array's slices (AQ184)",
         "main :: function() ([]int, []int, []int, []int) {\n    grid := [4]int{}\n    grid[0] = 10\n    grid[1] = 20\n    grid[2] = 30\n    grid[3] = 40\n    first := uint8(1)\n    last := int64(-1)\n"
         "    return grid[first ..< 3], grid[0 ..= last], grid[int16(2) ..= int16(3)], grid[3 ..< 4]\n}\n",
         "returned [20, 30], []int{}, [30, 40], [40]"},
        {"a fixed array's slice past its end", "main :: function() int {\n    grid := [4]int{}\n    at := 5\n    return grid[1 ..< at].length()\n}\n", "trapped with index_out_of_bounds at 4:12"},
        {"a fixed array's slice ending before its first", "main :: function() int {\n    grid := [4]int{}\n    at := 3\n    return grid[at ..< 2].length()\n}\n", "trapped with index_out_of_bounds at 4:12"},
        {"a fixed array's slice to an unsigned all-ones last", "main :: function() int {\n    grid := [4]int{}\n    last := uint64(18446744073709551615)\n    return grid[uint64(0) ..= last].length()\n}\n",
         "trapped with index_out_of_bounds at 4:12"},
        {"a fixed array's slice from a negative first", "main :: function() int {\n    grid := [4]int{}\n    first := -1\n    return grid[first ..< 2].length()\n}\n", "trapped with index_out_of_bounds at 4:12"},
        // R24: a slice's bounds of any one integer type, compared in full.
        {"slices by bounds of every integer type (R24)",
         "main :: function() ([]int, []int, []int, string) {\n    numbers := [10, 20, 30, 40]\n    first := uint8(1)\n    last := int64(-1)\n    text := \"abcd\"\n"
         "    return numbers[first ..< 3], numbers[0 ..= last], numbers[int16(2) ..= int16(3)], text[uint32(1) ..= uint32(2)]\n}\n",
         "returned [20, 30], []int{}, [30, 40], \"bc\""},
        {"a slice's int64 bound past 2^32 (R24)", "main :: function() []int {\n    numbers := [10, 20, 30]\n    first := int64(4294967297)\n    return numbers[first ..< int64(4294967298)]\n}\n",
         "trapped with index_out_of_bounds at 4:12"},
        {"a slice to the last uint64 (R24)", "main :: function() []int {\n    numbers := [10, 20, 30]\n    last := uint64(18446744073709551615)\n    return numbers[uint64(0) ..= last]\n}\n",
         "trapped with index_out_of_bounds at 4:12"},
        {"an element's compound store", "main :: function() []int {\n    items := [1, 2, 3]\n    items[1] += 5\n    items[2]++\n    return items\n}\n", "returned [1, 7, 4]"},
        {"18's constant array of structs", "point :: struct { x int, y int }\n\nCORNERS :: [point { .x = 1, .y = 2 }, point { .x = 4, .y = 2 }]\n\nmain :: function() (int, []point) {\n    return CORNERS[1].x, CORNERS\n}\n",
         "returned 4, [point { 1, 2 }, point { 4, 2 }]"},
        {"18's constant copied out and changed", "DIGITS :: [1, 2, 3]\n\nmain :: function() ([]int, []int) {\n    changed := DIGITS\n    changed.push(4)\n    return DIGITS, changed\n}\n", "returned [1, 2, 3], [1, 2, 3, 4]"},
        {"equality", "main :: function() (bool, bool, bool) {\n    a := [1, 2]\n    b := [1]\n    b.push(2)\n    return a == b, a != b, a == [1, 2, 3]\n}\n", "returned true, false, false"},
        // The generator's first array programs (005/06-1 step 9): literals compared where they stand, empty and nested.
        {"literals compared", "main :: function() (bool, bool, bool, bool) {\n    x := 2\n    return [x, 1] == [2, 1], []int{} == []int{}, [[x]] != [[x], [1]], [x] == [x]\n}\n", "returned true, true, true, true"},
        {"a literal assigned that reads its target", "main :: function() []int {\n    items := [1, 2]\n    items = [items[1], items[0], items.length()]\n    return items\n}\n", "returned [2, 1, 2]"},
        {"a literal as an argument", "count :: function(items []int) int {\n    return items.length()\n}\n\nmain :: function() int {\n    x := 3\n    return count([x, x]) + count([]int{})\n}\n", "returned 2"},
        // The generator's `v := []string{}` with no string literal in the program (005/06-1 step 9, the sanitize run).
        {"an empty []string with no string literal", "main :: function() int {\n    v := []string{}\n    return if v.length() > 1 then v[1].length() else v.length()\n}\n", "returned 0"},
        // The auditor's probes on 005-06-1: an array that is a struct's field, pushed, stored into and read (AQ166); a
        // struct literal of values pushed (AQ167); an array into an optional array (AQ168).
        {"a field's array pushed, stored and read (AQ166)",
         "holder :: struct { items []int, name string }\n\nmain :: function() (int, int, int) {\n    first := holder { .items = [1, 2], .name = \"a\" }\n    second := first\n    second.items.push(3)\n"
         "    second.items[0] = 9\n    second.items[1] += 1\n    return first.items[0], second.items[0] + second.items[1], second.items.length()\n}\n",
         "returned 1, 12, 3"},
        {"a field's array of structs read (AQ166)", "point :: struct { x int }\nholder :: struct { items []point }\n\nmain :: function() int {\n    h := holder { .items = [point { .x = 4 }] }\n    p := h.items[0]\n    return p.x + h.items[0].x\n}\n", "returned 8"},
        {"a struct literal of values pushed (AQ167)",
         "named :: struct { name string, tags []string }\n\nmain :: function() (int, int) {\n    people := []named{}\n    for index in 0 ..< 2 {\n        people.push(named { .name = \"p{index}\", .tags = [\"t{index}\"] })\n    }\n"
         "    return people.length(), people[1].tags[0].length()\n}\n",
         "returned 2, 2"},
        {"an array into an optional array (AQ168)",
         "holder :: struct { items []int, maybe ?[]string }\n\npair :: function() ?[]int {\n    return [1, 2]\n}\n\nmain :: function() (int, int) {\n    h := holder { .items = [1], .maybe = [\"x\"] }\n"
         "    return (h.maybe ?? []string{}).length(), (pair() ?? []int{}).length()\n}\n",
         "returned 1, 2"},
        // The auditor's probes 023, 028, 078 and 085 on 005-06-1, as written.
        {"probe 023 (AQ166)",
         "holder :: struct { items []int, name string }\n\nmain :: function() ([]int, []int, holder) {\n    first := holder { .items = [1, 2], .name = \"a\" }\n    second := first\n    second.items.push(3)\n"
         "    second.items[0] = 9\n    return first.items, second.items, second\n}\n",
         "returned [1, 2], [9, 2, 3], holder { [9, 2, 3], \"a\" }"},
        {"probe 028 (AQ167)",
         "named :: struct { name string, tags []string }\n\nmain :: function() (int, named, string, named) {\n    people := []named{}\n    for index in 0 ..< 3 {\n"
         "        people.push(named { .name = \"p{index}\", .tags = [\"t{index}\"] })\n    }\n    kept := people[1]\n    people[1] = named { .name = \"new\", .tags = people[0].tags }\n    people[2] = people[0]\n"
         "    return people.length(), people[1], people[2].name, kept\n}\n",
         "returned 3, named { \"new\", [\"t0\"] }, \"p0\", named { \"p1\", [\"t1\"] }"},
        {"probe 078 (AQ168)",
         "holder :: struct { items []int, maybe ?[]string }\n\nmain :: function() (string, holder) {\n    first := holder { .items = [1], .maybe = [\"x\"] }\n    second := holder{}\n    return \"{first}\", second\n}\n",
         "returned \"holder { .items = [1], .maybe = [\"x\"] }\", holder { []int{}, ?[]string { []string{}, false } }"},
        {"probe 085 (AQ168)",
         "maybe :: function(wanted bool) ?[]int {\n    if wanted {\n        return [1, 2]\n    }\n    return none\n}\n\nmain :: function() (?[]int, ?[]int, int) {\n"
         "    return maybe(true), maybe(false), (maybe(true) ?? []int{}).length() + (maybe(false) ?? [9]).length()\n}\n",
         "returned ?[]int { [1, 2], true }, ?[]int { []int{}, false }, 3"},
        {"arrays of arrays and of strings",
         "main :: function() ([][]int, []string, int) {\n    grid := [[1], [2, 3]]\n    grid[0] = [1, 5]\n    grid.push([8, 9])\n    row := grid[2]\n    row.push(10)\n    words := [\"a\", \"bc\"]\n    words[1] += \"d\"\n"
         "    return grid, words, row.length()\n}\n",
         "returned [[1, 5], [2, 3], [8, 9]], [\"a\", \"bcd\"], 3"},
        {"10's split", "main :: function() ([]string, []string) {\n    return \"a,b,c\".split(\",\"), \",a,,b\".split(\",\")\n}\n", "returned [\"a\", \"b\", \"c\"], [\"\", \"a\", \"\", \"b\"]"},
        {"10's split by an empty separator", "main :: function() []string {\n    separator := \"\"\n    return \"a,b\".split(separator)\n}\n", "trapped with empty_separator at 3:12"},
        {"a by-value loop over strings and over structs",
         "point :: struct { x int }\n\nmain :: function() int {\n    total := 0\n    for index, name in [\"a\", \"bc\"] {\n        total += index + name.length()\n    }\n    for spot in [point { .x = 5 }, point { .x = 7 }] {\n        total += spot.x\n    }\n"
         "    return total\n}\n",
         "returned 16"},
        {"a by-value loop over floats", "main :: function() float {\n    sum := 0.0\n    for value in [1.5, 2.5] {\n        sum += value\n    }\n    return sum\n}\n", "returned 4.0"},
        {"a by-value loop with positions", "main :: function() int {\n    total := 0\n    for index, value in [10, 20, 30] {\n        total += index * value\n    }\n    return total\n}\n", "returned 80"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
    // 10's text form names another module's type with its path, an empty array's too (R12, AQ169): the IR's text names,
    // which the interpreter writes here, and the VM from the block.
    const ir_file_t FILES[] = {
        {"main.pyco", "import geometry\n\nmain :: function() string {\n    spots := []geometry.spot{}\n    maybe := []?geometry.spot{}\n    return \"{spots} {maybe} {[geometry.spot { .x = 1 }]}\"\n}\n"},
        {"geometry.pyco", "export spot :: struct { x int }\n"},
    };
    built_program_t built = {};
    build_program(context->allocator, FILES, PYCO_SCRIPT_COUNT_OF(FILES), true, &built);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool ran = run_text(context, &built, {.recursion_limit = 1000, .step_budget = 1000000}, &out);
    const char *expected = "returned \"[]geometry.spot{} []?geometry.spot{} [geometry.spot { .x = 1 }]\"";
    bool same = ran && core::equal(core::view(&out), core::text(expected));
    if (!same)
    {
        printf("another module's arrays: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&out.bytes);
    destroy(&built);
}

void fixed_arrays_run_to_their_values(test::context_t *context)
{
    // 09's forms over a fixed array (005/06-2b-b, the matrix of fixed_matrix.h): each by its element's kind and by how
    // its type is written, run by the interpreter and again optimized to the value 09 gives, never faulted.
    using namespace fixed_matrix;
    uint32_t ran = 0;
    uint32_t wrong = 0;
    for (uint32_t form = 0; form < FORM_COUNT; form++)
    {
        for (uint32_t element = 0; element < ELEMENT_COUNT; element++)
        {
            for (uint32_t written = 0; written < WRITTEN_COUNT; written++)
            {
                if (!applies(static_cast<form_t>(form), static_cast<written_t>(written)))
                {
                    continue;
                }
                char text[4096];
                PYCO_SCRIPT_REQUIRE(context, program(static_cast<form_t>(form), static_cast<element_t>(element), static_cast<written_t>(written), text, sizeof(text)));
                const char *value = expected(static_cast<form_t>(form));
                if (value == nullptr)
                {
                    continue;
                }
                char name[160];
                snprintf(name, sizeof(name), "fixed matrix: %s over [3]%s %s", form_name(static_cast<form_t>(form)), element_name(static_cast<element_t>(element)), written_name(static_cast<written_t>(written)));
                wrong += runs_as(context, text, value, name) ? 0 : 1;
                ran++;
            }
        }
    }
    printf("pyco-script-ir-tests: the fixed matrix: %u programs run, %u wrong\n", ran, wrong);
    PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
}
