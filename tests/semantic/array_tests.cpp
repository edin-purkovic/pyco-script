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
        _one("a store through an element", "point :: struct { x int }\n\nmain :: function() int {\n    cells := [point{}]\n    cells[0].x = 3\n    return 0\n}\n", ""),
        _one("an element by reference", "bump :: function(&mutable n int) {\n    n += 1\n}\n\nmain :: function() int {\n    items := [1]\n    bump(&mutable items[0])\n    return items[0]\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void array_methods_and_loops_are_checked(test::context_t *context)
{
    // 09 "Operations" and "Iteration", R14: `length()`; `push(v)`, v taking the element's type (E0316); `pop()`; their
    // receiver assignable (E0609) and held as a `&mutable` argument while the argument is checked (E0511); `len()`,
    // `size()`, `count()` and `length` without parentheses E0911, its machine fix `length()`; 06-2's methods
    // unsupported; `==` and `!=` alone (E0302 on `<`, `+`); a by-value loop with its element and its position; E0907
    // for a scalar; a reference loop 06-3's; `split` a `[]string`, E1005 for a constant empty separator.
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
        _one("a scalar iterated", "main :: function() int {\n    for item in 5 {\n    }\n    return 0\n}\n", "E0907 main.pyco:2 `5`\n"),
        _one("split", "main :: function() []string {\n    text := \"a,b\"\n    return text.split(\",\")\n}\n", ""),
        _one("split by nothing", "main :: function() []string {\n    text := \"a,b\"\n    return text.split(\"\")\n}\n", "E1005 main.pyco:3 `\"\"`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void arrays_are_fields_of_structs(test::context_t *context)
{
    // 06 and 09: a struct's field of an array type, with no default its type's, the empty array, as `T{}` and an empty
    // optional's value take it (AQ166, AQ168: the checker had no default or zero for an array, so the field and the
    // struct were erroneous with nothing reported, and `?[]T`'s `none` the error type); and R3's depth, an array a
    // level more than its element, so a chain of structs each holding an array of the one before is E9918 at the
    // first to reach 65, s<n> being 2n + 1 deep, written in order and in reverse, so a holder comes before the struct
    // its array holds and is laid out after it all the same.
    const program_case_t PROGRAMS[] = {
        _one("fields with no default", "holder :: struct { items []int, names []string, grid [][]int }\n\nmain :: function() (holder, int) {\n    h := holder{}\n    h.items.push(1)\n    return h, h.items.length()\n}\n", ""),
        _one("a field with a default", "holder :: struct { items []int = [1, 2] }\n\nmain :: function() holder {\n    return holder{}\n}\n", ""),
        _one("an optional array", "holder :: struct { maybe ?[]string }\n\nmain :: function() (?[]int, holder) {\n    return none, holder{}\n}\n", ""),
        // A cycle by value is E0603 alone, an array beside it on the cycle's records no `unsupported` (R25).
        _one("a cycle by value beside an array", "a :: struct { b b }\nb :: struct { a a, items []a }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `b`\n  label main.pyco:2 `a` in the cycle\n"),
        _one("an array of structs holding arrays", "named :: struct { tags []string }\n\nmain :: function() []named {\n    people := []named{}\n    people.push(named { .tags = [\"a\"] })\n    return people\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    uint32_t deepest = (bytecode::RECORD_DEPTH_MAXIMUM - 1) / 2; // s31, 63 deep, compiles; s32 is 65
    for (uint32_t trial = 0; trial < 4; trial++)
    {
        uint32_t last = deepest + trial % 2;
        bool reversed = trial >= 2;
        core::string_builder_t chain = {.bytes = {.allocator = context->allocator}};
        bool chained = true;
        for (uint32_t written = 0; written <= last && chained; written++)
        {
            uint32_t level = reversed ? last - written : written;
            chained = level == 0 ? core::append(&chain, core::text("s0 :: struct { x int }\n")) : core::append_byte(&chain, 's') && core::append_unsigned(&chain, level) && core::append(&chain, core::text(" :: struct { held []s")) && core::append_unsigned(&chain, level - 1) && core::append(&chain, core::text(" }\n"));
        }
        chained = chained && core::append(&chain, core::text("\nmain :: function() int {\n    deep := s")) && core::append_unsigned(&chain, last) && core::append(&chain, core::text("{}\n    return deep.held.length()\n}\n")) && core::append_byte(&chain, '\0');
        PYCO_SCRIPT_REQUIRE(context, chained);
        const program_file_t chain_files[] = {{"main.pyco", chain.bytes.data}};
        compiled_program_t nested = {};
        compile_program(context->allocator, context->allocator, chain_files, 1, "main", &nested);
        char listing[64] = "";
        if (last > deepest)
        {
            snprintf(listing, sizeof listing, "E9918 main.pyco:%u `s%u`\n", reversed ? 1 : last + 1, last);
        }
        const char *NAMES[4] = {"arrays of structs 63 deep", "arrays of structs past 64 deep", "arrays of structs 63 deep, in reverse", "arrays of structs past 64 deep, in reverse"};
        PYCO_SCRIPT_CHECK(context, lists_as(context, &nested, listing, NAMES[trial]));
        destroy_program(&nested);
        core::destroy(&chain.bytes);
    }
}
