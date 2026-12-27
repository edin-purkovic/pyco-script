// tests/ir/array_tests.cpp - dynamic arrays in the IR (plans/005-data 06, 06-1): what each form computes, by the
// interpreter and again optimized (runs_as), each expected outcome what docs/language/09 says the program does, on the
// case's tracking allocator, so a count left over fails it (R3).

#include "programs.h"
#include "../semantic/fixed_matrix.h"

#include <stdio.h>
#include <string.h>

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
        // An element's index a `match` whose arm binds a payload, in a store, a compound store and an increment: the
        // pre-walk declares its binding (005/07-1's generator found it none since 005/06-1).
        {"an index by a match's binding",
         "level :: enum { low, high(a int) }\n\nmain :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n    items[match x {\n        .low => 0\n        .high(y) => y - 4\n    }] = 7\n"
         "    items[match x {\n        .low => 0\n        .high(y) => y - 3\n    }] += 10\n    items[match x {\n        .low => 1\n        .high(y) => y - 5\n    }]++\n    return items\n}\n",
         "returned [2, 7, 13]"},
        {"a reference argument's path by a match's binding",
         "level :: enum { low, high(a int) }\n\nbump :: function(&mutable value int) {\n    value += 100\n}\n\nmain :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n"
         "    bump(&mutable items[match x {\n        .low => 0\n        .high(y) => y - 4\n    }])\n    return items\n}\n",
         "returned [1, 102, 3]"},
        {"an element's field and a fixed array's element by a match's binding",
         "level :: enum { low, high(a int) }\n\npoint :: struct { x int, y int }\n\nmain :: function() ([]point, [3]int) {\n    points := [point { .x = 1 }, point { .x = 2 }]\n    fixed := [3]int{}\n    x := level.high(5)\n"
         "    points[match x {\n        .low => 0\n        .high(y) => y - 4\n    }].y = 9\n    fixed[match x {\n        .low => 0\n        .high(y) => y - 3\n    }] = 4\n    return points, fixed\n}\n",
         "returned [point { 1, 0 }, point { 2, 9 }], [3]int { 0, 0, 4 }"},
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

void compound_writes_through_an_element_keep_04s_order(test::context_t *context)
{
    // AQ282, 04's order: a compound write through an element reads its target, evaluates the value, which may read or
    // change the same array, and only then binds the element written, its bounds checked again there. Each form 08-1's
    // audit found refused (a scalar, a string, a struct's field, an array field's element, a fixed array's; a vector,
    // its component and its swizzle), and a value's call that grows the array, or both an element is reached through,
    // or shrinks it under the target.
    const _row_t ROWS[] = {
        {"fields through an element, the value reading its array", "inner :: struct { value int }\n\nbody :: struct { count int, other int, name string, held inner, items []int }\n\nmain :: function() (int, int, string, int, int, int) {\n    bodies := [body { .count = 1, .other = 2, .name = \"a\", .held = inner { .value = 4 }, .items = [5, 6] }, body { .held = inner { .value = 10 } }]\n    bodies[0].count += bodies[0].other\n    bodies[1].count += bodies.length()\n    bodies[0].name += bodies[0].name\n    bodies[0].held.value += bodies[1].held.value\n    bodies[0].items[1] += bodies[0].items[0]\n    fixed := [2]body{}\n    fixed[1].count = 5\n    fixed[0].count += fixed[1].count\n    return bodies[0].count, bodies[1].count, bodies[0].name, bodies[0].held.value, bodies[0].items[1], fixed[0].count\n}\n", "returned 3, 2, \"aa\", 14, 11, 5"},
        {"vectors, a component and a swizzle through an element", "particle :: struct { position vec3, velocity vec3 }\n\nholder :: struct { cells [2]ivec3 }\n\nmain :: function() (float, float, float, float, int, int) {\n    items := [particle { .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(10.0, 20.0, 30.0) }, particle { .position = vec3(100.0, 200.0, 300.0) }]\n    items[0].position += items[0].velocity\n    items[1].position -= items[0].position\n    items[0].position.x += items[1].position.y\n    held := [holder{}, holder{}]\n    held[1].cells[0] = ivec3(1, 2, 3)\n    held[1].cells[1] = ivec3(4, 5, 6)\n    held[1].cells[0].yz += held[1].cells[1].xz\n    return items[0].position.x, items[0].position.z, items[1].position.x, items[1].position.z, held[1].cells[0].y, held[1].cells[0].z\n}\n", "returned 189.0, 33.0, 89.0, 267.0, 6, 9"},
        {"the value's call growing the array", "body :: struct { count int }\n\ngrow :: function(&mutable items []body) int {\n    items.push(body { .count = 100 })\n    return 7\n}\n\nmain :: function() (int, int) {\n    bodies := [body { .count = 1 }]\n    bodies[0].count += grow(&mutable bodies)\n    return bodies[0].count, bodies.length()\n}\n", "returned 8, 2"},
        {"a vector's, a component's and a swizzle's, the value's call writing and growing the array",
         "particle :: struct { position vec3 }\n\nmove :: function(&mutable items []particle) vec3 {\n    items[0].position = vec3(9.0, 9.0, 9.0)\n    for index in 0 ..< 9 {\n        items.push(particle{})\n    }\n    return vec3(10.0, 20.0, 30.0)\n}\n\n"
         "main :: function() (vec3, vec3, vec3, int) {\n    items := [particle { .position = vec3(1.0, 2.0, 3.0) }]\n    items[0].position += move(&mutable items)\n    whole := items[0].position\n    items[0].position.y += move(&mutable items).x\n    one := items[0].position\n    items[0].position = vec3(1.0, 2.0, 3.0)\n    items[0].position.zx += move(&mutable items).xy\n    return whole, one, items[0].position, items.length()\n}\n",
         "returned vec3 { 11.0, 22.0, 33.0 }, vec3 { 9.0, 32.0, 9.0 }, vec3 { 21.0, 9.0, 13.0 }, 28"},
        {"the value's call growing both arrays an element is reached through",
         "body :: struct { items []int }\n\ngrow :: function(&mutable bodies []body) int {\n    bodies.push(body { .items = [100] })\n    bodies[0].items.push(9)\n    return 7\n}\n\n"
         "main :: function() (int, int, int) {\n    bodies := [body { .items = [5, 6] }]\n    bodies[0].items[1] += grow(&mutable bodies)\n    return bodies[0].items[1], bodies[0].items.length(), bodies.length()\n}\n",
         "returned 13, 3, 2"},
        {"the value's call shrinking the array, trapping at the write", "body :: struct { count int }\n\nshrink :: function(&mutable items []body) int {\n    _ = items.pop()\n    return 7\n}\n\nmain :: function() int {\n    bodies := [body { .count = 1 }]\n    bodies[0].count += shrink(&mutable bodies)\n    return bodies[0].count\n}\n", "trapped with index_out_of_bounds at 10:11"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void a_deep_tree_is_written_whole(test::context_t *context)
{
    // AQ231: the suite's result writer walks an array as a frame of its stack, so a tree as deep as its data (06 R25)
    // is written without the writer recursing: a tree 100,000 deep returned from `main`, in full against the text built
    // below.
    const ir_file_t FILES[] = {
        {"main.pyco", "node :: struct { value int, children []node }\n\nmain :: function() node {\n    tree := node{ .value = -1 }\n    for index in 0 ..< 100000 {\n"
                      "        outer := node{ .value = index }\n        outer.children.push(tree)\n        tree = outer\n    }\n    return tree\n}\n"},
    };
    built_program_t built = {};
    build_program(context->allocator, FILES, PYCO_SCRIPT_COUNT_OF(FILES), true, &built);
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    bool made = core::append(&expected, core::text("returned "));
    for (int32_t value = 99999; value >= 0 && made; value--)
    {
        made = core::append(&expected, core::text("node { ")) && core::append_integer(&expected, value) && core::append(&expected, core::text(", ["));
    }
    made = made && core::append(&expected, core::text("node { -1, []node{} }"));
    for (uint32_t level = 0; level < 100000 && made; level++)
    {
        made = core::append(&expected, core::text("] }"));
    }
    PYCO_SCRIPT_REQUIRE(context, made);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    // Building is a few steps a level, far under this budget.
    bool ran = run_text(context, &built, {.recursion_limit = 200, .step_budget = 100000000}, &out);
    bool same = ran && core::equal(core::view(&out), core::view(&expected));
    if (!same)
    {
        printf("a deep tree: ran %d, %u bytes written of %u: %.*s\n", ran ? 1 : 0, out.bytes.count, expected.bytes.count, static_cast<int>(out.bytes.count < 120 ? out.bytes.count : 120), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&out.bytes);
    core::destroy(&expected.bytes);
    destroy(&built);
}

void a_listed_fixed_constant_of_one_scalar_is_filled(test::context_t *context)
{
    // `fixed_fill`'s scalar source (005/06's ruling, made in 005/07-1 at the lowering): a fixed array of a scalar
    // listed whole with one constant not zero, past the inline bytes, is filled from that constant once; one element
    // apart, or within the inline bytes, or of zeros, it is the program's constant as before. Each runs to its values.
    struct shape_t
    {
        const char *name;
        uint32_t length;
        int32_t value;
        int32_t last;
        uint32_t fills;
    };
    const shape_t SHAPES[] = {
        {"one scalar past the inline bytes", 300, 7, 7, 1},
        {"one element apart", 300, 7, 8, 0},
        {"within the inline bytes", 200, 7, 7, 0},
        {"of zeros", 300, 0, 0, 0},
        {"a negative one", 1000, -3, -3, 1},
    };
    for (const shape_t &shape : SHAPES)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, listed_fixed_program(&text, shape.length, shape.value, shape.last));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        core::string_builder_t dumped = {.bytes = {.allocator = context->allocator}};
        bool built_well = ir_dump(&built, &dumped);
        uint32_t fills = 0;
        for (uint32_t at = 0; built_well && at + 11 <= dumped.bytes.count; at++)
        {
            fills += memcmp(dumped.bytes.data + at, "fixed_fill ", 11) == 0 ? 1 : 0;
        }
        core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&expected, core::text("returned ")) && core::append_integer(&expected, shape.value) && core::append(&expected, core::text(", 1, ")) &&
                                         core::append_integer(&expected, shape.last));
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool ran = built_well && run_text(context, &built, {.recursion_limit = 64, .step_budget = 1000000}, &out);
        bool same = ran && fills == shape.fills && core::equal(core::view(&out), core::view(&expected));
        if (!same)
        {
            printf("%s: built %d, %u fills, %.*s\n", shape.name, built_well ? 1 : 0, fills, static_cast<int>(out.bytes.count), out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, same);
        core::destroy(&out.bytes);
        core::destroy(&expected.bytes);
        core::destroy(&dumped.bytes);
        destroy(&built);
        core::destroy(&text.bytes);
    }
}

void a_listed_arrays_filled_elements_are_filled(test::context_t *context)
{
    // A repeated fixed array past the inline bytes under a listed one, each element a struct that holds it (AQ597): no
    // constant lists its cells, so the program's leaves are the source's, whatever the cells' count, and it runs to
    // its values.
    const uint32_t CELLS[] = {300, 3000000};
    for (uint32_t cells : CELLS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text("cell :: struct { kind int = 3 }\ngrid :: struct { cells [")) && core::append_unsigned(&text, cells) &&
                                         core::append(&text, core::text("]cell, n int }\nworld :: struct { grids [2]grid = [grid{ .n = 1 }, grid{ .n = 2 }] }\n\n"
                                                                        "main :: function() int {\n    w := world{}\n    return w.grids[1].cells[299].kind * 100 + w.grids[0].n * 10 + w.grids[1].n\n}\n")) &&
                                         core::push(&text.bytes, '\0'));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        core::string_builder_t dumped = {.bytes = {.allocator = context->allocator}};
        bool built_well = ir_dump(&built, &dumped);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool ran = built_well && (cells > 300 || run_text(context, &built, {.recursion_limit = 64, .step_budget = 1000000}, &out));
        bool same = ran && built.ir.leaves.count < 16 && (cells > 300 || core::equal(core::view(&out), core::text("returned 312")));
        if (!same)
        {
            printf("%u cells: built %d, %u leaves, %.*s\n", cells, built_well ? 1 : 0, built.ir.leaves.count, static_cast<int>(out.bytes.count), out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, same);
        core::destroy(&out.bytes);
        core::destroy(&dumped.bytes);
        destroy(&built);
        core::destroy(&text.bytes);
    }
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

void comparisons_spend_steps_at_every_level(test::context_t *context)
{
    // R33: `==` spends a step a pair of a dynamic array's elements, the differing pair included, and traps
    // `budget_exhausted` at the comparison past the budget; a comparison whose value is dropped stays at every
    // optimization level, since it can trap (runs_as runs the program again optimized, its steps alike).
    const char *const TEXT = "main :: function() int {\n    a := [1, 2, 3, 4, 5, 6, 7, 8]\n    b := a\n    _ = a == b\n    return 1\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, TEXT, {.recursion_limit = 64, .step_budget = 5}, "trapped with budget_exhausted at 4:11", "an unused comparison past its budget"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, TEXT, {.recursion_limit = 64, .step_budget = 9}, "returned 1", "an unused comparison within its budget"));
    // Its count: the entry's step, then pairs up to the first difference, that pair counted: four of the five here.
    const char *const DIFFERING = "main :: function() bool {\n    a := [1, 2, 3, 9, 5]\n    b := [1, 2, 3, 4, 5]\n    return a == b\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, DIFFERING, {.recursion_limit = 64, .step_budget = 4}, "trapped with budget_exhausted at 4:14", "a differing pair past its budget"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, DIFFERING, {.recursion_limit = 64, .step_budget = 5}, "returned false", "a differing pair within its budget"));
}

void array_methods_run_to_their_values(test::context_t *context)
{
    // 09's other methods (005/06-2c), each by its value as 09 gives it, worked by hand: on ints, strings and records,
    // a fixed array's five, and each trap at its call: an index outside (`insert`'s past the length), a negative
    // `reserve`, and `sort`'s charge past the budget, length x ceil(log2(length)) before it starts (R33).
    const _row_t ROWS[] = {
        {"ints",
         "main :: function() (int, int, int, bool, bool, []int, []int, int, int) {\n    a := [5, 3, 9, 1]\n    a.insert(1, 7)\n    removed := a.remove(3)\n    a.swap(0, 3)\n    first := a.index_of(3) ?? -1\n"
         "    missing := a.index_of(8) ?? -1\n    has := a.contains(7)\n    lacks := a.contains(4)\n    r := a.reversed()\n    a.sort()\n    b := a\n    b.clear()\n    b.reserve(10)\n"
         "    return removed, first, missing, has, lacks, a, r, a.last() ?? 0, b.length()\n}\n",
         "returned 9, 2, -1, true, false, [1, 3, 5, 7], [5, 3, 7, 1], 7, 0"},
        {"strings and records",
         "point :: struct { x int = 0, y int = 0 }\n\nmain :: function() (string, int, int, int, int) {\n    names := [\"b\", \"a\", \"c\"]\n    names.sort()\n    names.insert(0, \"z\")\n    gone := names.remove(1)\n"
         "    spots := [point { .x = 1 }, point { .x = 2 }]\n    spots.insert(1, point { .x = 5 })\n    taken := spots.remove(0)\n    where := spots.index_of(point { .x = 2 }) ?? -1\n"
         "    return names[0] + names[2], gone.length() + taken.x, spots.reversed()[0].x, where, (spots.last() ?? point{}).x\n}\n",
         "returned \"zc\", 2, 2, 1, 2"},
        {"floats sorted, NaNs last", "main :: function() []float {\n    zero := 0.0\n    values := [2.5, zero / zero, -1.0, 0.5]\n    values.sort()\n    return values[0 ..< 3]\n}\n", "returned [-1.0, 0.5, 2.5]"},
        {"a fixed array's five",
         "main :: function() (bool, int, int, int, int) {\n    g := [4]int{}\n    g[0] = 4\n    g[1] = 2\n    g[2] = 8\n    g[3] = 6\n    has := g.contains(8)\n    where := g.index_of(6) ?? -1\n    r := g.reversed()\n"
         "    g.swap(0, 2)\n    swapped := g[0] * 1000 + g[1] * 100 + g[2] * 10 + g[3]\n    g.sort()\n    return has, where, r[0] * 1000 + r[1] * 100 + r[2] * 10 + r[3], swapped, g[0] * 1000 + g[1] * 100 + g[2] * 10 + g[3]\n}\n",
         "returned true, 3, 6824, 8246, 2468"},
        {"an insert past the end", "main :: function() int {\n    a := [1]\n    at := 2\n    a.insert(at, 2)\n    return a.length()\n}\n", "trapped with index_out_of_bounds at 4:5"},
        {"an insert at the end", "main :: function() []int {\n    a := [1]\n    at := 1\n    a.insert(at, 2)\n    return a\n}\n", "returned [1, 2]"},
        {"a swap outside", "main :: function() []int {\n    a := [1, 2]\n    at := -1\n    a.swap(0, at)\n    return a\n}\n", "trapped with index_out_of_bounds at 4:5"},
        {"a negative reserve", "main :: function() int {\n    a := [1]\n    count := -1\n    a.reserve(count)\n    return a.length()\n}\n", "trapped with negative_count at 4:5"},
        // A shared array written is made its own first, and cleared is let go of; its own cleared keeps its storage.
        {"a shared array written and cleared",
         "main :: function() ([]string, []string, []string, int) {\n    a := [\"x\", \"y\", \"z\"]\n    b := a\n    b.swap(0, 2)\n    c := a\n    c.clear()\n    d := a[1 ..< 3]\n    d.insert(0, \"w\")\n"
         "    return a, b, d, c.length()\n}\n",
         "returned [\"x\", \"y\", \"z\"], [\"z\", \"y\", \"x\"], [\"w\", \"y\", \"z\"], 0"},
        {"its own array cleared", "main :: function() ([]string, int) {\n    a := [\"x\", \"y\"]\n    a.clear()\n    a.push(\"z\")\n    return a, a.length()\n}\n", "returned [\"z\"], 1"},
        // `sort` of every width: an integer by its type, -0.0 and 0.0 equal and kept in their order, a NaN last, a
        // string by its bytes, a prefix first.
        {"sorts of every width",
         "main :: function() ([]int8, []uint16, []int32, []uint64, []float32, []float, []string) {\n    a := [int8(3), -2, 7, -128]\n    a.sort()\n    b := [uint16(300), 2, 65535]\n    b.sort()\n"
         "    c := [int32(5), -5, 0]\n    c.sort()\n    d := [uint64(18446744073709551615), 1, 0]\n    d.sort()\n    zero := float32(0.0)\n    e := [float32(2.5), zero / zero, -1.0, -0.0, 0.0]\n    e.sort()\n"
         "    f := [1.5, -0.5]\n    f.sort()\n    g := [\"bb\", \"b\", \"\", \"ab\"]\n    g.sort()\n    return a, b, c, d, e[0 ..< 4], f, g\n}\n",
         "returned [-128, -2, 3, 7], [2, 300, 65535], [-5, 0, 5], [0, 1, 18446744073709551615], [-1.0, -0.0, 0.0, 2.5], [-0.5, 1.5], [\"\", \"ab\", \"b\", \"bb\"]"},
        {"last of an empty array",
         "point :: struct { x int = 3, name string = \"n\" }\n\nmain :: function() (int, string, bool) {\n    a := []int{}\n    b := []point{}\n    return a.last() ?? -1, (b.last() ?? point{}).name, b.last() == none\n}\n",
         "returned -1, \"n\", true"},
        {"contains and index_of of nested arrays",
         "main :: function() (bool, int, bool) {\n    lists := [[1, 2], [3], []int{}]\n    probe := [3]\n    return lists.contains(probe), lists.index_of([]int{}) ?? -1, lists.contains([4])\n}\n", "returned true, 2, false"},
        {"a fixed array of strings reversed into itself",
         "main :: function() ([3]string, [3]string, bool, int) {\n    names := [3]string{}\n    names[0] = \"a\"\n    names[2] = \"c\"\n    other := names.reversed()\n    names = names.reversed()\n"
         "    names.sort()\n    return names, other, other.contains(\"c\"), other.index_of(\"\") ?? -1\n}\n",
         "returned [3]string { \"\", \"a\", \"c\" }, [3]string { \"c\", \"\", \"a\" }, true, 1"},
        {"a reserve within the length", "main :: function() ([]int, int) {\n    a := [1, 2, 3]\n    b := a\n    b.reserve(1)\n    b.push(4)\n    return a, b.length()\n}\n", "returned [1, 2, 3], 4"},
        {"a reserve past the bound", "main :: function() int {\n    a := [\"a\"]\n    count := uint64(18446744073709551615)\n    a.reserve(count)\n    return a.length()\n}\n",
         "trapped with out_of_memory at 4:5"},
        {"a negative reserve of a narrow type", "main :: function() int {\n    a := [1]\n    count := int8(-1)\n    a.reserve(count)\n    return a.length()\n}\n", "trapped with negative_count at 4:5"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
    // `sort` of 8 elements charges 24 steps before it starts: with the entry's, 25.
    const char *const SORTED = "main :: function() []int {\n    a := [5, 4, 3, 2, 1, 0, 9, 8]\n    a.sort()\n    return a\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, SORTED, {.recursion_limit = 64, .step_budget = 24}, "trapped with budget_exhausted at 3:5", "a sort past its budget"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, SORTED, {.recursion_limit = 64, .step_budget = 25}, "returned [0, 1, 2, 3, 4, 5, 8, 9]", "a sort within its budget"));
}

void fixed_walks_copy_only_when_written(test::context_t *context)
{
    // R6 (AQ188): a by-value loop over a fixed array copies it only when its body writes in place from the variable
    // it is reached from (a store, a whole assignment, a field of its holder, a `&mutable` argument, a writing method,
    // an inner loop's write), so each step reads the array as the loop began; with no such write it walks the array
    // where it is, the program holding no copy. Each value by hand: the snapshot's 0 + 2 + 0 + 5, or its order 4321.
    struct walk_t
    {
        const char *name;
        const char *text;
        const char *expected;
        bool copied;
    };
    static const walk_t WALKS[] = {
        {"a read alone", "main :: function() int {\n    g := [4]int{}\n    g[1] = 2\n    g[3] = 5\n    total := 0\n    for v in g {\n        total += v + g[0]\n    }\n    return total\n}\n", "returned 7", false},
        {"an element stored ahead", "main :: function() int {\n    g := [4]int{}\n    g[1] = 2\n    g[3] = 5\n    total := 0\n    for v in g {\n        g[3] = 100\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
        {"the whole array assigned", "main :: function() int {\n    g := [4]int{}\n    g[1] = 2\n    g[3] = 5\n    total := 0\n    for v in g {\n        g = [4]int{}\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
        {"its holder's field", "holder :: struct { cells [4]int, n int = 0 }\n\nmain :: function() int {\n    h := holder{}\n    h.cells[1] = 2\n    h.cells[3] = 5\n    total := 0\n    for v in h.cells {\n        h.cells[3] = 100\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
        {"a `&mutable` argument", "bump :: function(&mutable cells [4]int) {\n    cells[3] = 100\n}\n\nmain :: function() int {\n    g := [4]int{}\n    g[1] = 2\n    g[3] = 5\n    total := 0\n    for v in g {\n        bump(&mutable g)\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
        {"a writing method", "main :: function() int {\n    g := [4]int{}\n    g[0] = 4\n    g[1] = 3\n    g[2] = 2\n    g[3] = 1\n    total := 0\n    for v in g {\n        g.sort()\n        total = total * 10 + v\n    }\n    return total\n}\n", "returned 4321", true},
        {"a mutable method of its holder", "holder :: struct { cells [4]int, n int = 0 }\n\nholder.spoil :: mutable function() {\n    this.cells[3] = 100\n}\n\nmain :: function() int {\n    h := holder{}\n    h.cells[1] = 2\n    h.cells[3] = 5\n    total := 0\n    for v in h.cells {\n        h.spoil()\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
        {"a walk of `this`'s field read alone", "holder :: struct { cells [4]int, n int = 0 }\n\nholder.sum :: function() int {\n    total := 0\n    for v in this.cells {\n        total += v\n    }\n    return total\n}\n\nmain :: function() int {\n    h := holder{}\n    h.cells[1] = 2\n    h.cells[3] = 5\n    return h.sum()\n}\n", "returned 7", false},
        {"a walk of `this`'s field written", "holder :: struct { cells [4]int, n int = 0 }\n\nholder.sum :: mutable function() int {\n    total := 0\n    for v in this.cells {\n        this.cells[3] = 100\n        total += v\n    }\n    return total\n}\n\nmain :: function() int {\n    h := holder{}\n    h.cells[1] = 2\n    h.cells[3] = 5\n    return h.sum()\n}\n", "returned 7", true},
        {"an inner loop's write", "main :: function() int {\n    g := [4]int{}\n    g[1] = 2\n    g[3] = 5\n    total := 0\n    for v in g {\n        for w in g {\n            g[3] = w + 100\n        }\n        total += v\n    }\n    return total\n}\n", "returned 7", true},
    };
    for (const walk_t &walk : WALKS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, walk.text, walk.expected, walk.name));
        built_program_t built = {};
        build_text(context->allocator, walk.text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.entry >= 0);
        // Every function's copies: the walk is `main`'s, or a method's.
        uint32_t copies = 0;
        for (uint32_t function = 0; function < built.ir.functions.count; function++)
        {
            const ir::function_t &held = built.ir.functions.data[function];
            for (uint32_t index = 0; index < held.instructions.count; index++)
            {
                copies += held.instructions.data[index].opcode == ir::opcode_t::copy ? 1 : 0;
            }
        }
        bool held = walk.copied ? copies > 0 : copies == 0;
        if (!held)
        {
            printf("%s: %u copies\n", walk.name, copies);
        }
        PYCO_SCRIPT_CHECK(context, held);
        destroy(&built);
    }
}

void a_hold_binds_for_writing_what_its_block_writes_beside_it(test::context_t *context)
{
    // 11's reference loops and 09's reference bindings with R43 (AQ630): each array a held path goes through is bound
    // for writing when the block writes another part of the same array's element, so what is held is in the array's own
    // storage before the write; and for reading when it doesn't, so a loop that writes nothing there makes no shared
    // array its own. `$` is the statement in the block, `bound` the `element_reference` rows of the held path,
    // outermost first and the element held last: 1 for writing, 0 for reading.
    struct hold_t
    {
        const char *name;
        const char *head;
        const char *statement;
        const char *bound;
        const char *expected; // r, then xs[0].n, os[0].n
    };
    static const char LOOP[] = "for &h in xs[0].ys {";
    static const char DEEP[] = "for &h in vs[0].us[0].ys {";
    static const char BOUND[] = "if &h := xs[0].m[\"a\"] {";
    static const hold_t HOLDS[] = {
        {"nothing written", LOOP, "r += h.x", "00", "returned 4, 2, 2"},
        {"a part read", LOOP, "r += h.x + xs[0].n + xs[0].b.x", "00", "returned 10, 2, 2"},
        {"a local written", LOOP, "r += h.x\n        n += 1", "00", "returned 4, 2, 2"},
        {"another array's element written", LOOP, "ws[0].n += h.x", "00", "returned 0, 2, 2"},
        {"a part walked by a `&` loop", LOOP, "for &g in xs[0].f {\n            r += g.x\n        }", "00", "returned 4, 2, 2"},
        {"written after the loop", LOOP, "r += h.x\n    }\n    if n == 0 {\n        xs[0].n += 1", "00", "returned 4, 3, 2"},
        {"a field assigned", LOOP, "xs[0].n = h.x", "10", "returned 0, 3, 2"},
        {"another element's field assigned", LOOP, "xs[1].n = h.x", "10", "returned 0, 2, 2"},
        {"a compound assignment", LOOP, "xs[0].n += h.x", "10", "returned 0, 6, 2"},
        {"an increment", LOOP, "xs[0].n++", "10", "returned 0, 4, 2"},
        {"a vector's lanes assigned", LOOP, "xs[0].v.yx = xs[0].v.xy", "10", "returned 0, 2, 2"},
        {"a struct assigned", LOOP, "xs[0].b = h", "10", "returned 0, 2, 2"},
        {"a `&mutable` argument", LOOP, "r += grown(&mutable xs[0].b, h)", "10", "returned 7, 2, 2"},
        {"a mutable method", LOOP, "xs[0].b.grow(h.x)", "10", "returned 0, 2, 2"},
        {"an array's writing method", LOOP, "xs[0].z.push(h.x)", "10", "returned 0, 2, 2"},
        {"a map's entry assigned", LOOP, "xs[0].m[\"b\"] = h", "10", "returned 0, 2, 2"},
        {"a part walked by a `&mutable` loop", LOOP, "for &mutable g in xs[0].f {\n            g.x += h.x\n        }", "10", "returned 0, 2, 2"},
        {"a map's value bound `&mutable`", LOOP, "if &mutable g := xs[0].m[\"a\"] {\n            g.x += h.x\n        }", "10", "returned 0, 2, 2"},
        {"a write in a branch of an inner loop", LOOP, "while n < 2 {\n            n += 1\n            if n == 2 {\n                xs[0].n = n + h.x\n            }\n        }", "10", "returned 0, 3, 2"},
        {"the outer array's part written, two deep", DEEP, "vs[0].n = h.x", "100", "returned 0, 2, 2"},
        {"both arrays' parts written, two deep", DEEP, "vs[0].us[0].n = h.x", "110", "returned 0, 2, 2"},
        {"nothing written, two deep", DEEP, "r += h.x", "000", "returned 4, 2, 2"},
        {"a loop by position", "for i, &h in xs[0].ys {", "xs[0].n = i", "10", "returned 0, 1, 2"},
        {"a fixed array's loop", "for &h in xs[0].f {", "xs[0].n += h.x", "10", "returned 0, 4, 2"},
        {"a fixed array's loop that writes nothing", "for &h in xs[0].f {", "r += h.x", "00", "returned 2, 2, 2"},
        {"a loop over scalars", "for &h in xs[0].z {", "xs[0].n += h", "1", "returned 0, 9, 2"},
        {"a loop over scalars that writes nothing", "for &h in xs[0].z {", "r += h", "0", "returned 7, 2, 2"},
        {"a map's loop", "for _, &h in xs[0].m {", "xs[0].n += h.x", "10", "returned 0, 6, 2"},
        {"a map's loop that writes nothing", "for _, &h in xs[0].m {", "r += h.x", "00", "returned 4, 2, 2"},
        {"a map's value bound", BOUND, "xs[0].n += h.x", "10", "returned 0, 6, 2"},
        {"a map's value bound, nothing written", BOUND, "r += h.x", "00", "returned 4, 2, 2"},
        {"a write in the `else`, which holds nothing", BOUND, "r += h.x\n    } else {\n        xs[0].n = 1", "00", "returned 4, 2, 2"},
        {"a `&mutable` loop", "for &mutable h in xs[0].ys {", "h.x += xs[0].n", "11", "returned 0, 2, 2"},
    };
    static const char HEAD[] = "spot :: struct { x int = 1, l []int = [5] }\n\nspot.grow :: mutable function(more int) {\n    this.x += more\n}\n\n"
                               "unit :: struct { n int = 2, b spot = spot{}, ys []spot = [spot{}, spot{ .x = 3 }], m [string: spot] = [\"a\": spot{ .x = 4 }], f [2]spot, z []int = [7], v vec2 }\n\n"
                               "room :: struct { n int = 2, us []unit = [unit{}] }\n\ngrown :: function(&mutable s spot, &more spot) int {\n    s.x += more.x\n    return s.x\n}\n\n";
    for (const hold_t &hold : HOLDS)
    {
        char text[2048];
        int length = snprintf(text, sizeof text,
                              "%smain :: function() (int, int, int) {\n    r := 0\n    n := 0\n    xs := [unit{}, unit{}]\n    ws := [unit{}]\n    vs := [room{}]\n    os := xs\n    %s\n        %s\n    }\n"
                              "    if n == 9 {\n        ws[0].n = vs[0].n\n    }\n    return r, xs[0].n, os[0].n\n}\n",
                              HEAD, hold.head, hold.statement);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        PYCO_SCRIPT_CHECK(context, runs_as(context, text, hold.expected, hold.name));
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.entry >= 0);
        // The held path's bindings are the first of `main`, and nothing before the hold binds one.
        const ir::function_t &held = built.ir.functions.data[built.ir.entry];
        char bound[8] = {};
        size_t rows = 0;
        for (uint32_t index = 0; index < held.instructions.count && rows < strlen(hold.bound); index++)
        {
            const ir::instruction_t &row = held.instructions.data[index];
            if (row.opcode == ir::opcode_t::element_reference)
            {
                bound[rows++] = row.immediate != 0 ? '1' : '0';
            }
        }
        if (strcmp(bound, hold.bound) != 0)
        {
            printf("%s: bound %s, wants %s\n", hold.name, bound, hold.bound);
        }
        PYCO_SCRIPT_CHECK(context, strcmp(bound, hold.bound) == 0);
        destroy(&built);
    }
    // A generic's body is checked again for each instance, and its marks are the instance's own: each of a body that
    // writes beside its hold has them, whichever is made first, and none of one that doesn't, though the two bodies'
    // instances are made in turn. A constraint's `mutable` member is met by a `mutable` method alone, so no body writes
    // in one instance and not in another.
    static const char GENERIC[] = "stepping :: interface { step :: mutable function(n int), count :: function() int }\n\nbusy :: struct { n int }\n\nbusy.step :: mutable function(n int) {\n    this.n += n\n}\n\n"
                                  "busy.count :: function() int {\n    return this.n\n}\n\nidle :: struct { n int = 5 }\n\nidle.step :: mutable function(n int) {\n}\n\nidle.count :: function() int {\n    return this.n\n}\n\n"
                                  "room[T] :: struct { held T, ys [][]int = [[1], [2]] }\n\nwalk :: function[T: stepping](&mutable rooms []room[T]) int {\n    r := 0\n    for &y in rooms[0].ys {\n        rooms[0].held.step(y[0])\n        r += rooms[0].held.count()\n    }\n    return r\n}\n\n"
                                  "look :: function[T: stepping](&mutable rooms []room[T]) int {\n    r := 0\n    for &y in rooms[0].ys {\n        r += rooms[0].held.count() + y[0]\n    }\n    return r\n}\n\n"
                                  "main :: function() int {\n    a := [room[busy]{}]\n    b := [room[idle]{}]\n    return %s\n}\n";
    static const char *const ORDERS[][2] = {
        {"walk(&mutable a) * 10000 + look(&mutable b) * 100 + walk(&mutable b) + look(&mutable a)", "returned 41319"},
        {"look(&mutable a) + walk(&mutable b) + look(&mutable b) * 100 + walk(&mutable a) * 10000", "returned 41313"},
        {"walk(&mutable b) + walk(&mutable a) * 10000 + look(&mutable a) + look(&mutable b) * 100", "returned 41319"},
    };
    for (const char *const(&order)[2] : ORDERS)
    {
        char text[2048];
        int length = snprintf(text, sizeof text, GENERIC, order[0]);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        PYCO_SCRIPT_CHECK(context, runs_as(context, text, order[1], order[0]));
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built);
        uint32_t written = 0;
        uint32_t read = 0;
        for (uint32_t function = 0; function < built.ir.functions.count; function++)
        {
            const ir::function_t &held = built.ir.functions.data[function];
            bool steps = false; // a call of `step`, of three arguments' worth: `walk`'s instances alone write
            uint32_t first = UINT32_MAX;
            for (uint32_t index = 0; index < held.instructions.count; index++)
            {
                const ir::instruction_t &row = held.instructions.data[index];
                first = row.opcode == ir::opcode_t::element_reference && first == UINT32_MAX ? static_cast<uint32_t>(row.immediate) : first;
                steps = steps || (row.opcode == ir::opcode_t::call && row.result_count == 0);
            }
            if (first == UINT32_MAX)
            {
                continue;
            }
            PYCO_SCRIPT_CHECK_EQUAL(context, first, steps ? 1u : 0u);
            written += steps ? 1 : 0;
            read += steps ? 0 : 1;
        }
        PYCO_SCRIPT_CHECK(context, written == 2 && read == 2);
        destroy(&built);
    }
}
