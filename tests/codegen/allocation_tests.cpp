// tests/codegen/allocation_tests.cpp - register allocation (plans/003 07 R2, R5, L10): what coalescing leaves of each
// shape's parallel moves, values live through loops kept in their registers whatever the layout puts after their last
// use (AQ1), constants hoisted before their loops, or loaded at their uses when hoisting would pass r254 (AQ4), and a
// hint's register past r127 taken only when it is free (AQ25).
// Every program runs alike on bytecode, at O0 and optimized; the counts pin what allocation leaves, never whether it is
// right.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

struct _shape_t
{
    const char *name;
    const char *text;
    uint32_t o0; // the moves left at O0
    uint32_t optimized;
};

// The moves each shape leaves. A cycle needs its moves and one through the temporary, values returned out of order a
// move each, and a value given a merge's parameter on one of its edges a move; everything else is coalesced. A loop's
// header value read after the loop dies at the latch's next value, which then takes its register (R15).
static const _shape_t SHAPES[] = {
    {"a for loop", "sum :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += index\n    }\n    return total\n}\n\nmain :: function() int {\n    return sum(10)\n}\n", 0, 0},
    {"a value carried unchanged", "keep :: function(limit int, kept int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += kept\n    }\n    return total + kept\n}\n\nmain :: function() int {\n    return keep(4, 3)\n}\n",
     0, 0},
    {"nested loops",
     "grid :: function(rows int, columns int) int {\n    total := 0\n    for row in 0 ..< rows {\n        for column in 0 ..< columns {\n            total += row * column\n        }\n    }\n    return total\n}\n\n"
     "main :: function() int {\n    return grid(4, 5)\n}\n",
     0, 0},
    {"a while with breaks",
     "find :: function(limit int) int {\n    count := 0\n    found := 0\n    while count < limit {\n        if count * count > 50 {\n            found = count\n            break\n        }\n        count++\n    }\n    return found + count\n}\n\n"
     "main :: function() int {\n    return find(100)\n}\n",
     1, 1}, // `found = count` on the break's edge; `count++` writes `count`'s register, live only into the exit (R15)
    {"a rotation of three",
     "rotate :: function(times int) (int, int, int) {\n    a := 1\n    b := 2\n    c := 3\n    for _index in 0 ..< times {\n        a, b, c = b, c, a\n    }\n    return a, b, c\n}\n\n"
     "main :: function() (int, int, int) {\n    return rotate(4)\n}\n",
     6, 4}, // the back edge's cycle of three through the temporary, and at O0 two of the results moved to r0 up
};

void coalescing_leaves_the_moves_a_shape_needs(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(SHAPES); index++)
    {
        const _shape_t &shape = SHAPES[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::move);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::move);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u moves at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
}

// R41's entry zeroing: the `zero` rows each program keeps at O0 and optimized. The frame's entry zeroes the counted run
// whole, so the optimized level drops a whole counted slot's `zero` reached on every path with the slot still zero,
// and keeps one a loop's back edge or an earlier value of a shared frame slot reaches.
static const _shape_t ENTRY_ZEROS[] = {
    {"a declaration in a straight line", "f :: function() int {\n    s := \"\"\n    s += \"x\"\n    return s.length()\n}\n\nmain :: function() int {\n    return f()\n}\n", 1, 0},
    {"a declaration in a loop, written in it",
     "f :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        s := \"\"\n        s += \"x\"\n        total += s.length()\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 1},
    {"a declaration before a loop",
     "f :: function(n int) int {\n    s := \"\"\n    for _ in 0 ..< n {\n        s += \"x\"\n    }\n    return s.length()\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 0},
    {"two strings one after the other",
     "f :: function() int {\n    a := \"\"\n    a += \"x\"\n    total := a.length()\n    b := \"\"\n    b += \"yy\"\n    return total + b.length()\n}\n\nmain :: function() int {\n    return f()\n}\n", 2, 1}, // `b` shares `a`'s frame slot, which holds "x" at `b`'s zero
    {"an array declared in a loop, pushed in it",
     "f :: function(n int) int {\n    total := 0\n    for i in 0 ..< n {\n        values := []int{}\n        values.push(i)\n        total += values.length()\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 1},
    {"a struct with a string",
     "pair :: struct { name string, count int }\n\nf :: function() int {\n    p := pair{}\n    p.count = 2\n    p.name += \"x\"\n    return p.count + p.name.length()\n}\n\nmain :: function() int {\n    return f()\n}\n", 1, 0},
};

void entry_zeros_stand_in_for_zero_rows(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ENTRY_ZEROS); index++)
    {
        const _shape_t &shape = ENTRY_ZEROS[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::zero);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::zero);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u zeros at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
}

// 07-8 (AQ784): the `release` rows of each program at O0 and optimized. A counted slot is let go of after the row that
// reads it last, or, where one way reads it and another doesn't, where the ways meet, and by no row where the frame, a
// copy or a later write lets go of it before anything can tell.
static const _shape_t RELEASES[] = {
    {"a result read before the array it shares grows", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    for i in 0 ..< 3 {\n        t += same(xs).length()\n        xs.push(i)\n    }\n    return t\n}\n", 1, 1}, // after its length, since the push can tell
    {"the array grown first", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    for i in 0 ..< 3 {\n        xs.push(i)\n        t += same(xs).length()\n    }\n    return t\n}\n", 1, 1}, // the next turn's push can tell
    {"a result that nothing reads", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    for i in 0 ..< 3 {\n        _ = same(xs)\n        xs.push(i)\n    }\n    return t\n}\n", 1, 1}, // after the call
    {"a result read before the frame ends", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    t += same(xs).length()\n    return t\n}\n", 0, 0}, // the frame lets go of both
    {"a text written over before a row that can tell", "main :: function() int {\n    t := 0\n    for i in 0 ..< 3 {\n        s := \"\"\n        t += s.length()\n    }\n    return t\n}\n", 0, 0}, // the next turn's zero writes over it
    {"a value read on one way of two", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    for i in 0 ..< 3 {\n        ys := same(xs)\n        if i == 1 {\n            t += ys.length()\n        } else {\n            t += 1\n        }\n        xs.push(i)\n    }\n    return t\n}\n", 2, 2}, // after its length, and where the ways meet
    {"a value read on one way of a loop left early", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    for i in 0 ..< 3 {\n        ys := same(xs)\n        if i == 1 { break }\n        t += ys.length()\n    }\n    xs.push(9)\n    t += xs.length()\n    return t\n}\n", 2, 2}, // after its length, and past the loop
    {"a copy at its last reading", "filled :: function(n int) []int {\n    xs := []int{}\n    for i in 0 ..< n {\n        xs.push(i)\n    }\n    return xs\n}\n\nsame :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := filled(4)\n    t := 0\n    ys := same(xs)\n    zs := ys\n    xs.push(1)\n    t += zs.length() + xs.length()\n    return t\n}\n", 0, 0}, // the copy moves it
};

void a_slot_is_let_go_of_where_its_value_ends(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RELEASES); index++)
    {
        const _shape_t &shape = RELEASES[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::release);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::release);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u releases at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
    // The row as it is written: after the length, the last reading, and before the push.
    const char *const TEXT = "same :: function(xs []int) []int {\n    return xs\n}\n\nmain :: function() int {\n    xs := [1, 2]\n    n := same(xs).length()\n    xs.push(n)\n    return xs.length()\n}\n";
    const char *const LISTING = R"text(record 0: array of int32
struct constant 0: record 0, 01 00 00 00 00 00 00 00
array 0: int32 x2, 01 00 00 00 02 00 00 00
text form 0: array []int, record 0: form 1
text form 1: scalar, int32
callable main: forms 1
callable same: forms 0, 0
function 0 same (address, address) -> (), frame 2
  slot 0: parameter 0, record 0
  slot 1: result 0, record 0
     0  copy r1, r0, record 0
     2  return_none
function 1 main () -> (int32), frame 2, memory 16, counted slots 0 to 1
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
     0  address_of r0, [frame + 0]
     2  copy_constant r0, struct constant 0
     4  address_of r0, [frame + 0]
     6  address_of r1, [frame + 8]
     8  call 0 same, r0, 2 in, 0 out
    10  address_of r0, [frame + 8]
    12  array_length r0, r0
    13  release [frame + 8], record 0
    15  address_of r1, [frame + 0]
    17  array_push r1, r0, int32
    18  address_of r0, [frame + 0]
    20  array_length r0, r0
    21  return_value r0
)text";
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, TEXT, true, LISTING, "a result let go of before its array grows"));
}

// 07-8 (AQ784): the `copy` rows of each program at O0 and optimized. A value is kept from what is evaluated after it
// only where that may write its own variable, by a `&mutable` argument or a `mutable` method; and an argument by value
// is read where it stands but for one the call may write.
static const _shape_t KEPT[] = {
    {"an index by a call that reads its array", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return xs[size(xs) - 1]\n}\n", 0, 0}, // nothing writes xs meanwhile
    {"an index by a call that writes another", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return xs[bump(&mutable ys) - 4]\n}\n", 0, 0}, // ys is not xs
    {"an index by a call that writes its array", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return xs[bump(&mutable xs) - 3]\n}\n", 1, 1}, // xs as it was before the call
    {"two arrays compared", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return if xs == ys then 1 else 0\n}\n", 0, 0}, // a name's reading writes nothing
    {"an array compared with one a call makes of it", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return if ys == ys[0 ..< bump(&mutable ys) - 1] then 1 else 0\n}\n", 2, 2}, // the left, and the slice's own
    {"an argument by value", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return both(xs, size(xs))\n}\n", 0, 0}, // read where it stands
    {"an argument by value beside a write of another", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return both(xs, bump(&mutable ys))\n}\n", 0, 0}, // ys is not xs
    {"an argument by value beside a write of its own", "size :: function(xs []int) int {\n    return xs.length()\n}\n\nbump :: function(&mutable xs []int) int {\n    xs.push(1)\n    return xs.length()\n}\n\nboth :: function(xs []int, n int) int {\n    return xs.length() * 10 + n\n}\n\nmain :: function() int {\n    xs := [4, 2, 3]\n    ys := [4, 2, 3, 5]\n    return both(xs, bump(&mutable xs))\n}\n", 1, 1}, // xs as it was before the call
};

void a_value_is_kept_only_from_a_write_of_its_own(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(KEPT); index++)
    {
        const _shape_t &shape = KEPT[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::copy);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::copy);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u copies at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
}

// AQ774: the `copy_constant` rows of each program, one struct literal in it, at O0 and optimized. A literal writes its
// type's default only where it leaves out a field whose default isn't zero.
#define UNIT "unit :: struct { hp int = 100, steps int, rank int = 7 }\n\nf :: function(n int) unit {\n    return "
#define READS_UNIT "\n}\n\nmain :: function() int {\n    made := f(3)\n    return made.hp * 10000 + made.steps * 100 + made.rank\n}\n"
#define OUTER "inner :: struct { a int = 3, b int }\n\nouter :: struct { inside inner, last int }\n\nf :: function(n int) outer {\n    return "
#define READS_OUTER "\n}\n\nmain :: function() int {\n    made := f(3)\n    return made.inside.a * 10000 + made.inside.b * 100 + made.last\n}\n"
static const _shape_t LITERALS[] = {
    {"every field given", UNIT "unit { .hp = n, .steps = n + 1, .rank = n + 2 }" READS_UNIT, 0, 0},
    {"a field left out whose default is zero", UNIT "unit { .rank = n + 2, .hp = n }" READS_UNIT, 0, 0},
    {"a field left out whose default isn't", UNIT "unit { .hp = n, .steps = n + 1 }" READS_UNIT, 1, 1},
    {"the zero one alone given", UNIT "unit { .steps = n }" READS_UNIT, 1, 1},
    {"a struct left out that begins as another value than zero", OUTER "outer { .last = n }" READS_OUTER, 1, 1},
    {"that struct given", OUTER "outer { .inside = inner { .a = n } }" READS_OUTER, 0, 0},
    {"that struct given by a literal that leaves its own out", OUTER "outer { .inside = inner { .b = n } }" READS_OUTER, 1, 1},
};
#undef UNIT
#undef READS_UNIT
#undef OUTER
#undef READS_OUTER

void a_literal_writes_its_default_only_for_what_it_leaves_out(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LITERALS); index++)
    {
        const _shape_t &shape = LITERALS[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::copy_constant);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::copy_constant);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u constants copied at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
}

// Constants read in place (R41; plans/006-abstraction 05 R16): each program's `copy_constant` rows at O0 and optimized,
// and its `constant_address` rows optimized. A temporary written whole by a constant that has a place, of any type, and
// then only read is the constant itself, its reference loaded as a constant is, so before a loop: read by a path or an
// index into it, whole, by a comparison, and through a `&` argument, a receiver or a span. A loop over a literal reads
// it in blocks the copy dominates, and a string pushed or stored as an element is only read, its row writing the array
// alone (06-3, R41's two kept temporaries). A variable made from a constant is a copy, and so is a temporary written
// after.
struct _in_place_t
{
    const char *name;
    const char *text;
    uint32_t o0;        // copy_constant at O0
    uint32_t optimized; // copy_constant optimized
    uint32_t places;    // constant_address optimized
};

#define TILES "tile :: struct { kind uint8, height int }\n\nmade_of :: function() [2][3]tile {\n    made := [2][3]tile{}\n    for y in 0 ..< 2 {\n        for x in 0 ..< 3 {\n            made[y][x] = tile { .kind = uint8(x + y), .height = 10 * y + x }\n        }\n    }\n    return made\n}\n\nGRID :: made_of()\n\n"
#define MAIN_OF_3 "\n\nmain :: function() int {\n    return f(3)\n}\n"
#define LOOPED(body) "f :: function(n int) int {\n    total := 0\n    for i in 0 ..< n {\n" body "    }\n    return total\n}" MAIN_OF_3
static const _in_place_t IN_PLACE[] = {
    {"an append in a loop, the reference loaded before it",
     "f :: function(n int) int {\n    text := \"\"\n    for _ in 0 ..< n {\n        text += \"x\"\n    }\n    return text.length()\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 0, 1},
    {"a comparison, a search and a find",
     "f :: function(word string) int {\n    total := 0\n    if word == \"abc\" {\n        total += 1\n    }\n    if word.contains(\"b\") {\n        total += 2\n    }\n    if word < \"m\" {\n        total += 4\n    }\n"
     "    found := word.find(\"c\")\n    if found != none {\n        total += 8\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(\"abc\") + f(\"zz\")\n}\n",
     6, 0, 6}, // main's two arguments by value too, each copied from its place
    {"a split's separator", "f :: function(word string) int {\n    pieces := word.split(\",\")\n    return pieces.length()\n}\n\nmain :: function() int {\n    return f(\"a,b,c\")\n}\n", 2, 0, 2},
    {"a by-value argument copied from its place",
     "take :: function(text string) int {\n    return text.length()\n}\n\nf :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        total += take(\"abc\")\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 0, 1},
    {"a `&` argument read in place",
     "look :: function(&text string) int {\n    return text.length()\n}\n\nf :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        total += look(\"de\")\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(3)\n}\n", 1, 0, 1},
    {"an array compared with a literal and searched in one",
     "f :: function(x int) int {\n    total := 0\n    values := [1, 2, 3]\n    if values == [1, 2, 3] {\n        total += 1\n    }\n    if [4, 5, 6].contains(x) {\n        total += 2\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(5)\n}\n", 3, 1, 2},
    {"a loop over a literal reads it in place",
     "f :: function() int {\n    total := 0\n    for v in [7, 8] {\n        total += v\n    }\n    return total\n}\n\nmain :: function() int {\n    return f()\n}\n", 1, 0, 2}, // the length and the element each read it
    {"an interpolation's buffer keeps its temporary",
     "f :: function(x int) int {\n    return \"n={x}\".length()\n}\n\nmain :: function() int {\n    return f(42)\n}\n", 1, 1, 0}, // a temporary, written by `text` after its copy
    {"a string pushed is read in place",
     "f :: function(word string) int {\n    parts := [\"a\", word]\n    return parts.length()\n}\n\nmain :: function() int {\n    return f(\"b\")\n}\n", 2, 0, 2}, // main's argument too
    {"a pool constant and program constants of low indexes, hoisted apart in one loop",
     "f :: function(word string, n int) int {\n    big := int64(0)\n    for _ in 0 ..< n {\n        big += 10000000000\n"
     "        if word.contains(\"a\") {\n            big += 1\n        }\n        if word.contains(\"b\") {\n"
     "            big += 1\n        }\n        if word.contains(\"c\") {\n            big += 1\n        }\n        if word.contains(\"d\") {\n"
     "            big += 1\n        }\n        if word.contains(\"e\") {\n            big += 1\n        }\n        if word.contains(\"f\") {\n"
     "            big += 1\n        }\n        if word.contains(\"g\") {\n            big += 1\n        }\n        if word.contains(\"h\") {\n"
     "            big += 1\n        }\n        if word.contains(\"i\") {\n            big += 1\n        }\n        if word.contains(\"j\") {\n"
     "            big += 1\n        }\n        if word.contains(\"k\") {\n            big += 1\n        }\n        if word.contains(\"l\") {\n"
     "            big += 1\n        }\n        if word.contains(\"m\") {\n            big += 1\n        }\n        if word.contains(\"n\") {\n"
     "            big += 1\n        }\n        if word.contains(\"o\") {\n            big += 1\n        }\n        if word.contains(\"p\") {\n"
     "            big += 1\n        }\n        if word.contains(\"q\") {\n            big += 1\n        }\n        if word.contains(\"r\") {\n"
     "            big += 1\n        }\n        if word.contains(\"s\") {\n            big += 1\n        }\n        if word.contains(\"t\") {\n"
     "            big += 1\n        }\n        if word.contains(\"u\") {\n            big += 1\n        }\n        if word.contains(\"v\") {\n"
     "            big += 1\n        }\n        if word.contains(\"w\") {\n            big += 1\n        }\n        if word.contains(\"x\") {\n"
     "            big += 1\n        }\n        if word.contains(\"y\") {\n            big += 1\n        }\n        if word.contains(\"z\") {\n"
     "            big += 1\n        }\n    }\n    return int(big % 1000)\n}\n\nmain :: function() int {\n    return f(\"abc\", 3)\n"
     "}\n",
     27, 0, 27}, // the hoisting key's kind bit (R41): a pool constant is keyed by its value's index and a
                  // reference by its program constant's, so 26 of them under one loop meet the pool constant's index
    // A read span's make reads its source in place (005/07 R28): a constant's array, whole or a part, and a literal's.
    {"a `&` span over a constant array reads it in place",
     "PRIMES :: [2, 3, 5]\n\ntotal :: function(&values span[int]) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return total(PRIMES)\n}\n", 1, 0, 1},
    {"a part of a constant array reads it in place",
     "PRIMES :: [2, 3, 5]\n\ntotal :: function(&values span[int]) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return total(PRIMES[1 ..< 3])\n}\n", 1, 0, 1},
    {"a span of a literal reads it in place",
     "total :: function(&values span[int]) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return total([4, 5])\n}\n", 1, 0, 1},
    {"a string stored as an element is read in place",
     "f :: function(word string) int {\n    parts := [word, word]\n    parts[1] = \"cd\"\n    return parts[0].length() + parts[1].length()\n}\n\nmain :: function() int {\n    return f(\"b\")\n}\n", 2, 0, 2}, // main's argument too
    // Any record (006/05 R16): a fixed array of fixed arrays of structs, and a struct that holds one.
    {"an element of a fixed array's by two indexes", TILES LOOPED("        total += GRID[i % 2][i].height\n"), 1, 0, 1},
    {"a struct's field, then an index into it", TILES "world :: struct { name string, tiles [2][3]tile }\n\nmade_world :: function() world {\n    return world { .name = \"north\", .tiles = made_of() }\n}\n\nWORLD :: made_world()\n\n" LOOPED("        total += WORLD.tiles[i % 2][i].height\n"), 2, 1, 1}, // `made_world`'s name copied into its result
    // The field of a place inside a constant, its reference loaded where it is read and not before a loop: a step's
    // presence and its receiver.
    {"a method by a step from a constant's optional, outside a loop", "room :: struct { name string, tiles [3]int }\n\nroom.at :: function(index int) int {\n    return this.tiles[index] + this.name.length()\n}\n\nhouse :: struct { number int, room ?room }\n\n"
     "HOUSE :: house { .number = 2, .room = room { .name = \"north\" } }\n\nf :: function(n int) int {\n    return HOUSE.room?.at(n - 1) ?? 0\n}" MAIN_OF_3, 1, 0, 2},
    {"an element copied out whole", TILES LOOPED("        one := GRID[i % 2][i]\n        one.height += 1\n        total += one.height\n"), 1, 0, 1},
    {"an element passed by `&`", TILES "height_of :: function(&one tile) int {\n    return one.height\n}\n\n" LOOPED("        total += height_of(GRID[i % 2][i])\n"), 1, 0, 1},
    {"an element that is a receiver", TILES "tile.score :: function(times int) int {\n    return this.height * times\n}\n\n" LOOPED("        total += GRID[i % 2][i].score(i)\n"), 1, 0, 1},
    {"two elements compared", TILES LOOPED("        if GRID[i % 2][i] == GRID[0][1] {\n            total += 1\n        }\n"), 2, 0, 1}, // one constant, its reference loaded once
    {"a loop over a row", TILES LOOPED("        for one in GRID[i % 2] {\n            total += one.height\n        }\n"), 1, 0, 1},
    {"a span of a fixed array's constant", "primes :: function() [3]int {\n    return [2, 3, 5]\n}\n\nPRIMES :: primes()\n\nat :: function(&values span[int], index int) int {\n    return values[index]\n}\n\n" LOOPED("        total += at(PRIMES, i)\n"), 2, 1, 1}, // and `primes`' result
    {"a match on an element that holds a string", "phase :: enum { waiting, running(count int, text string) }\n\nphases :: function() [3]phase {\n    return [phase.waiting, phase.running(5, \"five\"), phase.running(6, \"\")]\n}\n\nPHASES :: phases()\n\n" LOOPED("        total += match PHASES[i] {\n            .waiting => 1\n            .running(count, text) => count + text.length()\n        }\n"), 2, 1, 1}, // and `phases`' result, written whole
    // A type of no byte, though its element is past the inline bytes: its node leaves nothing out (AQ653).
    {"a variable made from a constant, which is a copy", TILES LOOPED("        mine := GRID\n        mine[1][i].height = i\n        total += mine[i % 2][i].height\n"), 1, 1, 0},
};

void constants_are_read_in_place(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(IN_PLACE); index++)
    {
        const _in_place_t &shape = IN_PLACE[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::copy_constant);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::copy_constant);
        uint32_t places = opcodes_in(context, shape.text, true, bytecode::opcode_t::constant_address);
        uint32_t places_o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::constant_address);
        if (o0 != shape.o0 || optimized != shape.optimized || places != shape.places || places_o0 != 0)
        {
            printf("%s: %u copy_constant at O0 and %u optimized, %u constant_address optimized and %u at O0; %u, %u and %u expected\n", shape.name, o0, optimized, places, places_o0, shape.o0, shape.optimized, shape.places);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && places == shape.places && places_o0 == 0 && runs_alike(context, shape.text, shape.name));
    }
}

#undef LOOPED
#undef MAIN_OF_3
#undef TILES

void values_live_through_loops_keep_their_registers(test::context_t *context)
{
    // AQ1: each value defined before a loop and used only after it lives over the whole loop, so no value of the loop
    // takes its register, wherever the layout puts the loop's blocks against its last use: loops left by `break` from
    // several depths, an exit laid out before the body, a loop in a loop's exit, and values made in the loop's body
    // pressing on the registers. The structural check (AQ3) and the run both hold each.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"through one loop",
         "through :: function(n int) int {\n    kept := n * 7\n    other := n * 3\n    total := 0\n    index := 0\n    while index < n {\n        a := index * 2\n        b := a + index\n        if b > 10 {\n            break\n        }\n"
         "        total += a + b\n        index++\n    }\n    return total + kept + other\n}\n\nmain :: function() int {\n    return through(9)\n}\n"},
        {"through nested loops left from inside",
         "nested :: function(n int) int {\n    kept := n * 11\n    total := 0\n    outer: for row in 0 ..< n {\n        for column in 0 ..< n {\n            if row * column > 12 {\n                break outer\n            }\n"
         "            if column > row {\n                continue outer\n            }\n            total += row - column\n        }\n    }\n    return total + kept\n}\n\nmain :: function() int {\n    return nested(6)\n}\n"},
        {"a loop in a loop's exit",
         "exits :: function(n int) int {\n    kept := n + 100\n    count := 0\n    while count < n {\n        count++\n        if count == 3 {\n            break\n        }\n    }\n    again := 0\n"
         "    while again < count {\n        again += 2\n    }\n    return kept + again\n}\n\nmain :: function() int {\n    return exits(8)\n}\n"},
        {"an endless loop left by returns",
         "spin :: function(n int) int {\n    kept := n * 5\n    step := 0\n    while {\n        step += 3\n        if step > n {\n            return kept + step\n        }\n        if step == 7 {\n            return kept\n        }\n    }\n}\n\n"
         "main :: function() int {\n    return spin(20) + spin(6)\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

// `hoist(seed)`: `count` int64 values live across a loop, each `seed + k`, and in the loop `constants` int64 constants
// past 32 bits, each used twice; the values are summed after the loop.
static bool _write_hoisting(core::string_builder_t *out, uint32_t count, uint32_t constants)
{
    bool written = core::append(out, core::text("hoist :: function(seed int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := seed + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    total := seed\n    for _index in 0 ..< 3 {\n"));
    for (uint32_t index = 0; index < constants && written; index++)
    {
        written = core::append(out, core::text("        total = total + 5000000")) && core::append_unsigned(out, 100 + index) && core::append(out, core::text(" - 5000000")) && core::append_unsigned(out, 100 + index) &&
                  core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    }\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total += v")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n\nmain :: function() int64 {\n    return hoist(1)\n}\n")) && core::append_byte(out, '\0');
}

// The `load_constant`s of `hoist` at O0, its program run alike.
static uint32_t _pool_loads(test::context_t *context, uint32_t count, uint32_t constants)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    uint32_t loads = _write_hoisting(&text, count, constants) ? opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant) : UINT32_MAX;
    if (loads != UINT32_MAX && !runs_alike(context, text.bytes.data, "hoisting"))
    {
        loads = UINT32_MAX;
    }
    core::destroy(&text.bytes);
    return loads;
}

void constants_are_hoisted_unless_that_passes_r254(test::context_t *context)
{
    // R2, AQ4: a pool constant used in a loop is loaded once, before the loop. With 10 values live across the loop, its
    // 12 constants, each used twice, are 12 loads. With 245, hoisting them all would pass r254 (245 values, `total`,
    // the index and 13 constants, the loop's 1 among them), so the function is allocated again with each loaded at its
    // use: 24 loads, and no E9909. At 254 even that passes r254.
    PYCO_SCRIPT_CHECK_EQUAL(context, _pool_loads(context, 10, 12), 12u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _pool_loads(context, 245, 12), 24u);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_hoisting(&text, 254, 12));
    PYCO_SCRIPT_CHECK(context, generates_as(context, text.bytes.data, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "254 live and constants"));
    core::destroy(&text.bytes);
}

// `held(seed)`: `count` int64 values live across a loop, as `hoist`'s, and in the loop 12 structs, each lent to a call
// twice a round; all of it is summed after the loop.
static bool _write_held(core::string_builder_t *out, uint32_t count)
{
    constexpr uint32_t STRUCTS = 12;
    bool written = core::append(out, core::text("spot :: struct { x int64, y int64 }\n\ntouch :: function(&mutable at spot, more int) {\n    at.x += int64(more)\n    at.y += at.x\n}\n\nheld :: function(seed int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := seed + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    for (uint32_t index = 0; index < STRUCTS && written; index++)
    {
        written = core::append(out, core::text("    s")) && core::append_unsigned(out, index) && core::append(out, core::text(" := spot { .x = seed, .y = ")) && core::append_unsigned(out, index) && core::append(out, core::text(" }\n"));
    }
    written = written && core::append(out, core::text("    for round in 0 ..< 3 {\n"));
    for (uint32_t index = 0; index < 2 * STRUCTS && written; index++)
    {
        written = core::append(out, core::text("        touch(&mutable s")) && core::append_unsigned(out, index % STRUCTS) && core::append(out, core::text(", round)\n"));
    }
    written = written && core::append(out, core::text("    }\n    total := seed\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total += v")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    for (uint32_t index = 0; index < STRUCTS && written; index++)
    {
        written = core::append(out, core::text("    total += s")) && core::append_unsigned(out, index) && core::append(out, core::text(".x + s")) && core::append_unsigned(out, index) && core::append(out, core::text(".y\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n\nmain :: function() int64 {\n    return held(1)\n}\n")) && core::append_byte(out, '\0');
}

// The `address_of`s of `held` optimized; its program run alike where `runs`.
static uint32_t _addresses(test::context_t *context, uint32_t count, bool runs)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    uint32_t found = _write_held(&text, count) ? opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::address_of) : UINT32_MAX;
    if (runs && found != UINT32_MAX && !runs_alike(context, text.bytes.data, "structs held over a loop"))
    {
        found = UINT32_MAX;
    }
    core::destroy(&text.bytes);
    return found;
}

void a_place_that_a_row_names_twice_has_one_reference(test::context_t *context)
{
    // plans/008-speed 02 M6: `v = v + w` is one row whose destination is its first operand, and the reference to `v` is
    // loaded for it once: an `address_of` for each place that a row names, never one for each time it names one.
    struct shape_t
    {
        const char *what;
        const char *row;
        uint32_t addresses; // of `main`, optimized: one for each call's result, and the row's
    };
    static const shape_t NAMED[] = {
        {"three places", "u = v + w", 6},
        {"a vector added to where it stands", "v = v + w", 5},
        {"doubled where it stands", "v = v + v", 4},
        {"held between two others", "v = clamp(v, w, w)", 5},
    };
    for (const shape_t &shape : NAMED)
    {
        char text[512] = {};
        snprintf(text, sizeof(text), "made :: function(n int) vec3 {\n    return vec3(float(n), 1.0, 2.0)\n}\n\nmain :: function() (float, float, float) {\n    u := made(1)\n    v := made(2)\n    w := made(3)\n    if u.x < v.x {\n        %s\n    }\n    return u.x, v.x, w.x\n}\n", shape.row);
        const uint32_t addresses = opcodes_in(context, text, true, bytecode::opcode_t::address_of);
        if (addresses != shape.addresses)
        {
            printf("%s: %u `address_of`, not %u\n", shape.what, addresses, shape.addresses);
        }
        PYCO_SCRIPT_CHECK(context, addresses == shape.addresses && runs_alike(context, text, shape.what));
    }
}

void addresses_are_hoisted_unless_that_passes_r254(test::context_t *context)
{
    // plans/008-speed 01 L4: a struct lent in every round of a loop has its address loaded once, before the loop, in a
    // register of its own. Where all of them together would pass r254, the function is allocated again with nothing
    // hoisted, each address loaded at its use: twelve more here, where each struct is lent twice. The case finds the
    // number of values where that begins, and runs the program at it and one before.
    const uint32_t few = _addresses(context, 10, true);
    uint32_t edge = 0;
    uint32_t many = 0;
    for (uint32_t count = 200; count < 250 && edge == 0; count++)
    {
        many = _addresses(context, count, false);
        edge = many == few ? 0 : count;
    }
    printf("pyco-script-codegen-tests: 12 structs lent twice a round take %u addresses, and %u from %u values live over the loop on\n", few, many, edge);
    PYCO_SCRIPT_CHECK(context, few != UINT32_MAX && edge > 200 && many == few + 12);
    PYCO_SCRIPT_CHECK_EQUAL(context, _addresses(context, edge - 1, true), few);
    PYCO_SCRIPT_CHECK_EQUAL(context, _addresses(context, edge, true), few + 12);
    // Allocated again, and no plain form in its place: its loop's round is one row still.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_held(&text, edge));
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::round_less_int32_short), 1u);
    core::destroy(&text.bytes);
}

void calls_take_what_stands_in_their_windows(test::context_t *context)
{
    // plans/008-speed 01 D1, D2: what lives over a call stands below its window, and the rest where a call reads it or
    // a loop's result comes back, so a total that a call takes and gives back is never moved, and results passed on as
    // they stand open the next call's window; a way back's moves stand before the branch, so the round is one row, but
    // where the way out or the branch reads what they write over, or one takes the counter. Each program's moves, jumps
    // and rounds, optimized, `added`'s, `both`'s and `main`'s among them (3 moves): as the cheaper of the two ways of
    // allocating leaves them, and as the two parts alone do (L20); and each program run by both ways alone.
    struct shape_t
    {
        const char *name;
        const char *body; // of `shaped :: function(n int) int`
        uint32_t cheaper[3];
        uint32_t in_two[3];
    };
    const shape_t WINDOWS[] = {
        {"a total that a call takes and gives back", "    t := 0\n    for i in 0 ..< n { t = added(t, i % 2) }\n    return t", {3, 1, 1}, {3, 1, 1}},
        {"the same as its second argument", "    t := 0\n    for i in 0 ..< n { t = added(i % 2, t) }\n    return t", {4, 1, 1}, {4, 1, 1}},
        {"an argument that lives on", "    t := 0\n    for i in 0 ..< n { t += added(n, i) }\n    return t", {5, 1, 1}, {5, 1, 1}},
        {"results passed on as they stand", "    return added(added(n, 1), added(n, 2))", {5, 0, 0}, {5, 0, 0}},
        {"results passed on the other way round", "    a, b := both(n, 1)\n    return added(b, a)", {4, 0, 0}, {4, 0, 0}},
        {"two that change places", "    a := 1\n    b := n\n    for _ in 0 ..< n { a, b = b, (a + b) % 1009 }\n    return a * 1000 + b", {7, 1, 1}, {7, 1, 1}},
        {"two that change places and no more", "    a := 1\n    b := n\n    for _ in 0 ..< n { a, b = b, a }\n    return a * 1000 + b", {8, 1, 1}, {8, 1, 1}},
        {"three that turn round", "    a := 1\n    b := n\n    c := 3\n    for _ in 0 ..< n { a, b, c = b, c, (a + 1) % 1009 }\n    return a * 100 + b * 10 + c", {8, 1, 1}, {8, 1, 1}},
        {"an old value that the way out reads", "    a := 1\n    b := n\n    was := 0\n    for _ in 0 ..< n {\n        was = a\n        a, b = b, (a + b) % 1009\n    }\n    return was * 1000 + b", {7, 2, 0}, {7, 2, 0}},
        {"the end of the loop turned round with it", "    a := n\n    b := 3\n    i := 0\n    while {\n        i = wrapping_add(i, 1)\n        a, b = b, a\n        if i >= a { break }\n    }\n    return a * 10 + i", {6, 2, 0}, {6, 2, 0}},
        {"the counter kept from the round before", "    last := 0\n    t := 0\n    for i in 0 ..< n {\n        t += last\n        last = i\n    }\n    return t", {5, 1, 0}, {5, 1, 0}},
        {"a value changed on the way round", "    a := 1\n    for i in 0 ..< n {\n        if a % 3 == 2 { continue }\n        a = (a * 5 + i) % 1009\n    }\n    return a", {3, 2, 1}, {3, 2, 1}},
        {"values that come home past an inner loop", "    a := n\n    b := 7\n    c := 9\n    d := 8\n    out: for i in 0 ..< n {\n        if d % 3 == 0 { continue out }\n        a = (i * 5 + a) & 1023\n        for _ in 0 ..< n {\n            a = (d + c) & 1023\n            b = (i * 5 + c) & 1023\n            d = (6 + b) & 1023\n        }\n        c = (i + a) & 1023\n    }\n    b, a = both(c, b)\n    return a * 1000 + b * 100 + c * 10 + d", {10, 3, 1}, {11, 3, 1}},
        {"a join that a call takes", "    goal := 60\n    if n % 3 == 0 { goal = n * 2 + 1 }\n    return added(n, goal) + n", {4, 1, 0}, {4, 1, 0}},
        {"a value that ends beside one that lives over the call", "    a := n * 2\n    b := n + 1\n    c := a * b\n    return added(c, n) + b", {4, 0, 0}, {4, 0, 0}},
        {"the same in every round", "    t := 0\n    for i in 0 ..< n {\n        goal := 60\n        if i % 3 == 0 { goal = i * 2 + 1 }\n        t += added(i, goal)\n    }\n    return t", {4, 2, 1}, {4, 2, 1}},
    };
    const codegen::placing_t WAYS[] = {codegen::placing_t::cheaper, codegen::placing_t::in_one, codegen::placing_t::in_two};
    for (const shape_t &shape : WINDOWS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const bool written = core::append(&text, core::text("added :: function(a int, b int) int {\n    return (a * 2 + b) % 1009\n}\n\nboth :: function(a int, b int) (int, int) {\n    return b, a + 1\n}\n\nshaped :: function(n int) int {\n")) &&
                             core::append(&text, core::text(shape.body)) && core::append(&text, core::text("\n}\n\nmain :: function() (int, int, int) {\n    return shaped(0), shaped(1), shaped(5)\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        for (const codegen::placing_t placing : WAYS)
        {
            const uint32_t *const counts = placing == codegen::placing_t::in_two ? shape.in_two : shape.cheaper;
            const uint32_t moves = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::move, placing);
            const uint32_t jumps = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::jump, placing);
            const uint32_t rounds = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::round_less_int32, placing);
            const bool same = moves == counts[0] && jumps == counts[1] && rounds == counts[2];
            if (!same && placing != codegen::placing_t::in_one)
            {
                printf("%s, way %u: %u moves, %u jumps and %u rounds, not %u, %u and %u\n", shape.name, static_cast<uint32_t>(placing), moves, jumps, rounds, counts[0], counts[1], counts[2]);
            }
            PYCO_SCRIPT_CHECK(context, same || placing == codegen::placing_t::in_one);
            PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, placing, shape.name));
        }
        core::destroy(&text.bytes);
    }
}

// `kept(seed)`: `count` int64 values live over a loop whose call takes a total and gives it back, its arithmetic with
// three constants of its own.
static uint32_t _moves_beside(test::context_t *context, uint32_t count, codegen::placing_t placing, bool runs)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("added :: function(a int64, b int64) int64 {\n    return a * 2 + b\n}\n\nkept :: function(seed int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(&text, core::text("    v")) && core::append_unsigned(&text, index) && core::append(&text, core::text(" := seed + ")) && core::append_unsigned(&text, index) && core::append(&text, core::text("\n"));
    }
    written = written && core::append(&text, core::text("    total := seed\n    for _ in 0 ..< 3 { total = added(total * 7 % 1000003, 5) }\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(&text, core::text("    total += v")) && core::append_unsigned(&text, index) && core::append(&text, core::text("\n"));
    }
    written = written && core::append(&text, core::text("    return total\n}\n\nmain :: function() int64 {\n    return kept(1)\n}\n")) && core::append_byte(&text, '\0');
    uint32_t found = written ? opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::move, placing) : UINT32_MAX;
    if (runs && found != UINT32_MAX && !runs_alike(context, text.bytes.data, placing, "values live over a loop's call"))
    {
        found = UINT32_MAX;
    }
    core::destroy(&text.bytes);
    return found;
}

void a_window_known_first_backs_off(test::context_t *context)
{
    // plans/008-speed 01 L13: where the values placed in two parts, with what is hoisted, pass r254, the function is
    // allocated again as the plain form is, nothing hoisted: the total is moved into the call's window and back, one
    // move more. The case finds the number of values where that begins, and runs the program at it and one before, the
    // two parts alone; and where they do not fit but one scan with what is hoisted does, that stands (L20).
    const codegen::placing_t in_two = codegen::placing_t::in_two;
    const uint32_t few = _moves_beside(context, 10, in_two, true);
    uint32_t edge = 0;
    for (uint32_t count = 230; count < 252 && edge == 0; count++)
    {
        edge = _moves_beside(context, count, in_two, false) == few ? 0 : count;
    }
    printf("pyco-script-codegen-tests: a total beside values live over its call takes %u moves, and one more from %u values on\n", few, edge);
    PYCO_SCRIPT_CHECK(context, few != UINT32_MAX && edge > 230);
    PYCO_SCRIPT_CHECK_EQUAL(context, _moves_beside(context, edge - 1, in_two, true), few);
    PYCO_SCRIPT_CHECK_EQUAL(context, _moves_beside(context, edge, in_two, true), few + 1);
    PYCO_SCRIPT_CHECK(context, _moves_beside(context, edge, codegen::placing_t::cheaper, true) <= few + 1);
}

void moves_in_deep_loops_cost_no_less(test::context_t *context)
{
    // L20: a loop's moves cost eight times what those around it do, which 64 bits hold for 21 loops, so the ten
    // innermost of a function's deepest nest weigh and what is around them doesn't. `turned` holds a shape where one
    // way of allocating makes fewer moves in its inner loop and more around it, in `around` loops of one round each:
    // its moves, jumps and rounds are those it has in one such loop, however deep it stands.
    uint32_t shallow[3] = {};
    for (uint32_t around = 1; around < 48; around += around < 19 || around > 25 ? 6 : 1)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("turned :: function(n int) int {\n    a := n\n    b := 7\n"));
        for (uint32_t loop = 0; loop < around && written; loop++)
        {
            written = core::append(&text, core::text("for _ in 0 ..< 1 {\n"));
        }
        written = written && core::append(&text, core::text("    for i in 0 ..< n {\n        b = (i * 3 + i) & 1023\n        a, b = b, (a + 5) & 1023\n        for _ in 0 ..< n {\n            b = (b + 3 * 5) & 1023\n"
                                                            "            a, b = b, (a + 3) & 1023\n        }\n    }\n"));
        for (uint32_t loop = 0; loop < around && written; loop++)
        {
            written = core::append(&text, core::text("}\n"));
        }
        written = written && core::append(&text, core::text("    return a * 1000 + b\n}\n\nmain :: function() (int, int) {\n    return turned(1), turned(4)\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const bytecode::opcode_t ROWS[] = {bytecode::opcode_t::move, bytecode::opcode_t::jump, bytecode::opcode_t::round_less_int32};
        for (uint32_t row = 0; row < 3; row++)
        {
            const uint32_t found = opcodes_in(context, text.bytes.data, true, ROWS[row]);
            shallow[row] = around == 1 ? found : shallow[row];
            if (found != shallow[row])
            {
                printf("in %u loops: %u of row %u, not %u\n", around, found, row, shallow[row]);
            }
            PYCO_SCRIPT_CHECK_EQUAL(context, found, shallow[row]);
        }
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "moves in deep loops"));
        core::destroy(&text.bytes);
    }
}

void a_round_passes_what_stands_before_an_inner_loop(test::context_t *context)
{
    // plans/008-speed 01 L5: an inner loop that every round enters comes back to the outer one, so what stands before
    // it is every round's: `kept`'s address is made once before the loop, and once for the struct's own making.
    const char *const TEXT = "pair :: struct { x int, y int }\n\nlend :: function(&mutable at pair, more int) {\n    at.x += more\n}\n\nrounds :: function(n int) int {\n    kept := pair { .x = 1, .y = 2 }\n    t := 0\n    for i in 0 ..< n {\n"
                             "        lend(&mutable kept, i)\n        lend(&mutable kept, 1)\n        for j in 0 ..< 3 { t += j }\n    }\n    return kept.x + t\n}\n\nmain :: function() int {\n    return rounds(4)\n}\n";
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, TEXT, true, bytecode::opcode_t::address_of), 2u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "an address before an inner loop"));
}

void a_constants_part_is_made_from_its_place(test::context_t *context)
{
    // AQ809: a constant's optional opened in every round: its place is loaded once, before the loop, for its tag and
    // for the address of what it holds, which is made there from that place.
    const char *const TEXT = "room :: struct { name string, tiles [3]int }\n\nroom.at :: function(index int) int {\n    return this.tiles[index] + this.name.length()\n}\n\nhouse :: struct { number int, room ?room }\n\n"
                             "filled :: function() [3]int {\n    return [2, 3, 5]\n}\n\nHOUSE :: house { .number = 3, .room = room { .name = \"hall\", .tiles = filled() } }\n\nopened :: function(n int) int {\n    total := 0\n    for i in 0 ..< n {\n"
                             "        held := HOUSE.room else { break }\n        total += held.at(i % 3)\n    }\n    return total\n}\n\nmain :: function() (int, int) {\n    return opened(0), opened(5)\n}\n";
    const uint32_t places = opcodes_in(context, TEXT, true, bytecode::opcode_t::constant_address);
    PYCO_SCRIPT_CHECK_EQUAL(context, places, 1u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "a constant's part"));
}

// Has each branch to a block that only jumps back to an earlier one go there itself, and its other way take that block
// in, since every block is reached; how many there were.
static uint32_t _jump_past(ir::function_t *function)
{
    uint32_t found = 0;
    for (uint32_t block = 0; block < function->blocks.count; block++)
    {
        const ir::instruction_t &branch = function->instructions.data[function->blocks.data[block].first_instruction + function->blocks.data[block].instruction_count - 1];
        for (uint32_t edge = 0; branch.opcode == ir::opcode_t::branch && edge < 2; edge++)
        {
            ir::edge_t *taken = &function->edges.data[branch.first_edge + edge];
            ir::edge_t *other = &function->edges.data[branch.first_edge + 1 - edge];
            const ir::block_t &between = function->blocks.data[taken->target];
            const ir::instruction_t &jumps = function->instructions.data[between.first_instruction];
            if (between.instruction_count == 1 && between.parameter_count == 0 && jumps.opcode == ir::opcode_t::jump && function->edges.data[jumps.first_edge].target <= block)
            {
                const ir::edge_t empty = *taken;
                *taken = function->edges.data[jumps.first_edge];
                function->edges.data[jumps.first_edge] = *other;
                *other = empty;
                found++;
                break;
            }
        }
    }
    return found;
}

void a_way_back_spares_an_elements_place(test::context_t *context)
{
    // AQ812: an element's address is no value of the IR's, so what is live past a branch doesn't list it. `one` is
    // read past the `continue`, whose branch goes back by itself once its IR is changed, as no program is built today:
    // the way back's moves may not write over the register of `one`.
    static const char TEXT[] = "spot :: struct { x int, y int }\n\nturned :: function(n int) int {\n    scores := [int: spot]{}\n    for k in 0 ..< 5 { scores[k] = spot { .x = k * 3 + 1, .y = k } }\n    b := n\n    t := 0\n    i := 0\n    while i < n {\n        i += 1\n"
                               "        if &one := scores[i % 5] {\n            b = (t * 7 + i) & 1023\n            if (i & 1) == 0 { continue }\n            t = (t * 5 + one.x * 3 + one.y) & 1023\n            b = 3\n        }\n    }\n    return t * 1024 + b\n}\n\n"
                               "main :: function() (int, int, int) {\n    return turned(1), turned(2), turned(7)\n}\n";
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built));
    uint32_t index = 0;
    while (index < built.ir.functions.count && !core::equal(source::text(&built.registry, built.ir.functions.data[index].name), core::text("turned")))
    {
        index++;
    }
    PYCO_SCRIPT_REQUIRE(context, index < built.ir.functions.count);
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _jump_past(&built.ir.functions.data[index]), 1u);
    const bool alike = ir::verify(&built.ir, index, &message) == ir::verified_t::held && bytecode_runs_alike(context, &built, {.recursion_limit = 64, .step_budget = 10000}, &message, &program);
    if (!alike)
    {
        printf("%.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, alike);
    bytecode::destroy(&program);
    core::destroy(&message);
    destroy(&built);
}

// The jumps back of a program, optimized or not, where a function's code may take at most `most` words, or any number
// for 0; and its longest function's words. UINT32_MAX for one not generated.
static uint32_t _jumps_within(test::context_t *context, const char *text, bool optimized, uint32_t most, uint32_t *longest)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    if (optimized && built.built)
    {
        optimize_program(&built, ir::WITHOUT_INLINING); // as `disassembles_as`
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint32_t jumps = UINT32_MAX;
    *longest = 0;
    if (built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = most, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated)
    {
        jumps = 0;
        for (uint32_t index = 0; index < bytecode::function_count(bytecode::program(&program)); index++)
        {
            const bytecode::function_t function = bytecode::function(bytecode::program(&program), index);
            *longest = function.code.count > *longest ? function.code.count : *longest;
            bytecode::instruction_t instruction = {};
            uint32_t length = 0;
            for (uint32_t at = 0; at < function.code.count && bytecode::decode(function.code.data, function.code.count, at, &instruction, &length); at += length)
            {
                jumps += instruction.opcode == bytecode::opcode_t::jump && static_cast<int32_t>(instruction.word) < 0 ? 1 : 0;
            }
        }
    }
    bytecode::destroy(&program);
    core::destroy(&message);
    destroy(&built);
    return jumps;
}

// `looped(n)` and what it needs: one loop, its head `loop`, each round one more in `i`, then `round`.
static bool _write_looped(core::string_builder_t *out, const char *loop, const char *round)
{
    return core::append(out, core::text("wrap :: struct { text string }\n\nbelow :: function(value int, end int) bool {\n    return value < end\n}\n\nlooped :: function(n int) int {\n    i := 0\n    t := 1\n    word := \"\"\n    ")) &&
           core::append(out, core::text(loop)) && core::append(out, core::text(" {\n        i += 1\n        ")) && core::append(out, core::text(round)) &&
           core::append(out, core::text("\n        t = (t * 3 + i) % 1009\n    }\n    return t + word.length()\n}\n\nmain :: function() (int, int, int) {\n    return looped(0), looped(1), looped(9)\n}\n")) && core::append_byte(out, '\0');
}

void a_loops_header_is_written_again_where_it_may_be(test::context_t *context)
{
    // plans/008-speed 01 L6: a jump back to a header that ends in a branch writes the header's rows in its place, so a
    // round takes no jump. A header that calls stays as it is, and so do one that lets go of a value and one past
    // eight instructions. Each program's jumps back, optimized.
    struct loop_t
    {
        const char *name;
        const char *head;
        const char *round;
        uint32_t jumps;
    };
    const loop_t LOOPS[] = {
        {"a compare", "while i < n", "", 0},
        {"two compares", "while i < n && t != 5", "", 1}, // the `false` of the `&&`, on the way out
        {"arithmetic that may trap", "while i * 7 < n * 7 + t - t", "", 0},
        {"a `continue`, which goes back too", "while i < n", "if i == 3 {\n            t += 2\n            continue\n        }", 0},
        {"a `continue` alone, whose renames take its jump", "while i < n", "if i == 3 { continue }", 1},
        {"a call", "while below(i, n)", "", 1},
        {"a call, and a `continue`", "while below(i, n)", "if i == 3 { continue }", 2},
        {"a text let go of", "while (wrap { .text = word }).text.length() < n", "word += \"ab\"", 1}, // before the round that grows what it shares
        {"nine instructions and more", "while (i * 3 + 1) * 5 - (i * 2 - 7) * 3 < n * 9 + 26 + i * 3", "", 1},
    };
    for (const loop_t &loop : LOOPS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _write_looped(&text, loop.head, loop.round));
        uint32_t longest = 0;
        const uint32_t jumps = _jumps_within(context, text.bytes.data, true, 0, &longest);
        if (jumps != loop.jumps)
        {
            printf("%s: %u jumps, not %u\n", loop.name, jumps, loop.jumps);
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, jumps, loop.jumps);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, loop.name));
        core::destroy(&text.bytes);
    }
}

void a_loops_round_is_one_row_where_it_counts_by_one(test::context_t *context)
{
    // plans/008-speed 01 C1, L7: an `int` one more, wrapped, compared `<` with its end, and back to the loop's `step`,
    // is one row, which each `for` over a range of `int` without its end is, and no loop over another range.
    struct round_t
    {
        const char *name;
        const char *body; // of `counted :: function(n int) int`
        uint32_t rounds;
        uint32_t shorts;
    };
    const round_t ROUNDS[] = {
        {"a range to a variable", "t := 0\n    for i in 0 ..< n { t += i }\n    return t", 1, 0},
        {"a range to a constant", "t := n\n    for i in 0 ..< 1000 { t += i }\n    return t", 0, 1},
        {"a range past 16 bits", "t := n\n    for i in 0 ..< 40000 { t = wrapping_add(t, i) }\n    return t", 1, 0},
        {"one in another", "t := 0\n    for i in 0 ..< n {\n        for j in 0 ..< n { t += i * j }\n    }\n    return t", 2, 0},
        {"a closed range", "t := 0\n    for i in 1 ..= n { t += i }\n    return t", 0, 0},
        {"an int64's", "t := int64(0)\n    for i in int64(0) ..< int64(n) { t += i }\n    return int(t)", 0, 0},
        {"a uint32's", "t := uint32(0)\n    for i in uint32(0) ..< uint32(n) { t += i }\n    return int(t)", 0, 0},
    };
    for (const round_t &round : ROUNDS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const bool written = core::append(&text, core::text("counted :: function(n int) int {\n    ")) && core::append(&text, core::text(round.body)) &&
                             core::append(&text, core::text("\n}\n\nmain :: function() (int, int, int) {\n    return counted(0), counted(1), counted(10)\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const uint32_t rounds = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::round_less_int32);
        const uint32_t shorts = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::round_less_int32_short);
        const uint32_t plain = opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::round_less_int32) + opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::round_less_int32_short);
        if (rounds != round.rounds || shorts != round.shorts || plain != 0)
        {
            printf("%s: %u rounds and %u by a constant, not %u and %u; %u unoptimized\n", round.name, rounds, shorts, round.rounds, round.shorts, plain);
        }
        PYCO_SCRIPT_CHECK(context, rounds == round.rounds && shorts == round.shorts && plain == 0);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, round.name));
        core::destroy(&text.bytes);
    }
}

// How a loop counts (`_recount`): as `for i in 0 ..< n { t += 3 }` was built, or changed in its optimized IR to what no
// loop of the language's is built as today.
enum class counting_t : uint32_t
{
    as_built,
    one_first,    // 1 + i
    by_two,       // i + 2
    checked,      // `add`, which traps
    with_its_end, // `<=`
    read_between, // `t`'s add after `i`'s, and of it
    given_twice,  // `i`'s new value `t`'s too
    given_before, // the same, where `t` stands before `i` in the header, so `i` keeps its register
};

// The first instruction of `opcode`, or the count of them.
static uint32_t _first_of(const ir::function_t *function, ir::opcode_t opcode)
{
    uint32_t instruction = 0;
    while (instruction < function->instructions.count && function->instructions.data[instruction].opcode != opcode)
    {
        instruction++;
    }
    return instruction;
}

// `first` and the value after it, each the other's.
static void _swap(ir::value_t *value, uint32_t first)
{
    if (value->_value == first || value->_value == first + 1)
    {
        value->_value = 2 * first + 1 - value->_value;
    }
}

static bool _recount(ir::function_t *function, counting_t counting)
{
    const uint32_t counter = _first_of(function, ir::opcode_t::wrapping_add);
    const uint32_t total = _first_of(function, ir::opcode_t::add);
    if (counter == function->instructions.count || total == function->instructions.count)
    {
        return false;
    }
    ir::instruction_t &counts = function->instructions.data[counter];
    ir::value_t *operands = function->operands.data + counts.first_operand;
    const uint32_t one = function->values.data[operands[1]._value].kind == ir::value_kind_t::constant ? 1 : 0;
    switch (counting)
    {
    case counting_t::as_built:
        return true;
    case counting_t::one_first:
    {
        const ir::value_t first = operands[one];
        operands[one] = operands[1 - one];
        operands[1 - one] = first;
        return one == 1;
    }
    case counting_t::by_two:
        operands[one] = ir::value_t{function->values.count};
        return core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::constant, .type = ir::TYPE_INT32, .owner = 0, .index = 0, .bits = 2});
    case counting_t::checked:
        counts.opcode = ir::opcode_t::add;
        return true;
    case counting_t::with_its_end:
        for (uint32_t instruction = counter + 1; instruction < function->instructions.count; instruction++)
        {
            ir::instruction_t &row = function->instructions.data[instruction];
            if (row.opcode == ir::opcode_t::less && function->operands.data[row.first_operand]._value == counts.first_result)
            {
                row.opcode = ir::opcode_t::less_equal;
                return true;
            }
        }
        return false;
    case counting_t::read_between:
    {
        // `t`'s add leaves the body, whose jump follows it, for the block that counts, after the counter's add and of
        // what that makes, in its constant's place.
        ir::instruction_t adds = function->instructions.data[total];
        if (total + 2 != counter || adds.block == counts.block)
        {
            return false;
        }
        ir::value_t *summed = function->operands.data + adds.first_operand;
        summed[function->values.data[summed[1]._value].kind == ir::value_kind_t::constant ? 1 : 0] = ir::value_t{counts.first_result};
        function->blocks.data[adds.block].instruction_count--;
        function->blocks.data[counts.block].first_instruction--;
        function->blocks.data[counts.block].instruction_count++;
        adds.block = counts.block;
        function->instructions.data[total] = function->instructions.data[total + 1];
        function->instructions.data[total + 1] = counts;
        function->instructions.data[counter] = adds;
        function->values.data[function->instructions.data[total + 1].first_result].owner = total + 1;
        function->values.data[adds.first_result].owner = counter;
        return true;
    }
    case counting_t::given_twice:
    {
        // The way back's edge, of the block that counts, passes `i` and `t`.
        const ir::block_t &block = function->blocks.data[counts.block];
        const ir::instruction_t &branch = function->instructions.data[block.first_instruction + block.instruction_count - 1];
        const ir::edge_t &back = function->edges.data[branch.first_edge];
        if (branch.opcode != ir::opcode_t::branch || back.argument_count != 2)
        {
            return false;
        }
        function->arguments.data[back.first_argument] = ir::value_t{counts.first_result};
        function->arguments.data[back.first_argument + 1] = ir::value_t{counts.first_result};
        return true;
    }
    case counting_t::given_before:
    {
        // The header's two parameters change places, in every row that reads them and on every edge to it.
        const ir::block_t &block = function->blocks.data[counts.block];
        const ir::instruction_t &branch = function->instructions.data[block.first_instruction + block.instruction_count - 1];
        const ir::edge_t &back = function->edges.data[branch.first_edge];
        if (branch.opcode != ir::opcode_t::branch || back.argument_count != 2)
        {
            return false;
        }
        const uint32_t first = function->blocks.data[back.target].first_parameter;
        for (uint32_t operand = 0; operand < function->operands.count; operand++)
        {
            _swap(&function->operands.data[operand], first);
        }
        for (uint32_t argument = 0; argument < function->arguments.count; argument++)
        {
            _swap(&function->arguments.data[argument], first);
        }
        for (uint32_t edge = 0; edge < function->edges.count; edge++)
        {
            const ir::edge_t &into = function->edges.data[edge];
            if (into.target == back.target)
            {
                const ir::value_t passed = function->arguments.data[into.first_argument];
                function->arguments.data[into.first_argument] = function->arguments.data[into.first_argument + 1];
                function->arguments.data[into.first_argument + 1] = passed;
            }
        }
        function->arguments.data[back.first_argument] = ir::value_t{counts.first_result};
        return true;
    }
    }
    return false;
}

static uint32_t _rows_of(const bytecode::program_t *program, bytecode::opcode_t opcode)
{
    uint32_t found = 0;
    for (uint32_t index = 0; index < bytecode::function_count(program); index++)
    {
        const bytecode::function_t function = bytecode::function(program, index);
        bytecode::instruction_t instruction = {};
        uint32_t length = 0;
        for (uint32_t at = 0; at < function.code.count && bytecode::decode(function.code.data, function.code.count, at, &instruction, &length); at += length)
        {
            found += instruction.opcode == opcode ? 1 : 0;
        }
    }
    return found;
}

void a_round_is_told_by_how_its_loop_counts(test::context_t *context)
{
    // plans/008-speed 01 L7: what else the row asks for, which every `for` over an `int` has: the counter made by a
    // wrapped add of 1, its last row before the branch and read by nothing between, and `<`. Each changed alone in the
    // loop's IR, and the program run on bytecode against the IR.
    static const char TEXT[] = "counted :: function(n int) int {\n    t := 0\n    for _ in 0 ..< n { t += 3 }\n    return t\n}\n\nmain :: function() (int, int, int) {\n    return counted(0), counted(1), counted(10)\n}\n";
    // `t` is read in the loop and not after it, so the way back's moves may stand before the round (AQ815).
    static const char PUSHED[] = "counted :: function(n int) int {\n    t := 0\n    all := []int{}\n    for _ in 0 ..< n {\n        all.push(t)\n        t += 3\n    }\n    return if n > 0 then all[n - 1] else 7\n}\n\nmain :: function() (int, int, int) {\n    return counted(0), counted(1), counted(10)\n}\n";
    struct counted_t
    {
        const char *name;
        counting_t counting;
        uint32_t rounds;
        const char *text = TEXT;
    };
    const counted_t COUNTED[] = {
        {"as it was built", counting_t::as_built, 1}, {"1 + i", counting_t::one_first, 1}, {"by two", counting_t::by_two, 0}, {"a checked add", counting_t::checked, 0}, {"to its end and with it", counting_t::with_its_end, 0},
        {"read between the add and the compare", counting_t::read_between, 0}, {"given to a second value too", counting_t::given_twice, 0},
        {"a total that the loop alone reads", counting_t::as_built, 1, PUSHED}, {"the counter given to that one", counting_t::given_twice, 0, PUSHED}, {"to one that stands before it", counting_t::given_before, 0, PUSHED},
    };
    for (const counted_t &counted : COUNTED)
    {
        built_program_t built = {};
        build_text(context->allocator, counted.text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built));
        uint32_t index = 0;
        while (index < built.ir.functions.count && !core::equal(source::text(&built.registry, built.ir.functions.data[index].name), core::text("counted")))
        {
            index++;
        }
        PYCO_SCRIPT_REQUIRE(context, index < built.ir.functions.count);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        const bool alike = _recount(&built.ir.functions.data[index], counted.counting) && ir::verify(&built.ir, index, &message) == ir::verified_t::held &&
                           bytecode_runs_alike(context, &built, {.recursion_limit = 64, .step_budget = 10000}, &message, &program);
        const uint32_t rounds = alike ? _rows_of(bytecode::program(&program), bytecode::opcode_t::round_less_int32) : 0;
        if (!alike || rounds != counted.rounds)
        {
            printf("%s: %s, %u rounds, not %u: %.*s\n", counted.name, alike ? "alike" : "not alike", rounds, counted.rounds, static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike && rounds == counted.rounds);
        bytecode::destroy(&program);
        core::destroy(&message);
        destroy(&built);
    }
}

void a_rounds_step_is_not_loaded(test::context_t *context)
{
    // 008/02: a round adds its 1 itself, so the constant is loaded before a loop only where something else in it reads
    // it: the counter's 0 and the total's, and the 1 of a loop that adds it to its total.
    const char *const COUNTED = "counted :: function(n int) int {\n    t := 0\n    for i in 0 ..< n { t += i }\n    return t\n}\n\nmain :: function() int {\n    return counted(4)\n}\n";
    const char *const ADDED = "ones :: function(n int) int {\n    t := 0\n    for _ in 0 ..< n { t = wrapping_add(t, 1) }\n    return t\n}\n\nmain :: function() int {\n    return ones(4)\n}\n";
    // Nothing is above the constant there but the window of a call that takes nothing and gives nothing.
    const char *const QUIET = "quiet :: function() {\n    assert(true)\n}\n\ntwice :: function() int {\n    for _ in 0 ..< 2 { quiet() }\n    return 3\n}\n\nmain :: function() int {\n    return twice()\n}\n";
    const uint32_t counted = opcodes_in(context, COUNTED, true, bytecode::opcode_t::load_immediate);
    const uint32_t added = opcodes_in(context, ADDED, true, bytecode::opcode_t::load_immediate);
    printf("pyco-script-codegen-tests: a counted loop loads %u constants, and %u where it reads its step's too\n", counted, added);
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, COUNTED, true, bytecode::opcode_t::round_less_int32), 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, ADDED, true, bytecode::opcode_t::round_less_int32), 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, counted, 4u);
    PYCO_SCRIPT_CHECK_EQUAL(context, added, 5u);
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, QUIET, true, bytecode::opcode_t::round_less_int32_short), 1u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, COUNTED, "a counted loop") && runs_alike(context, ADDED, "one that reads its step's constant") && runs_alike(context, QUIET, "one around a call of nothing"));
}

void headers_written_again_pass_no_limit(test::context_t *context)
{
    // The plain form decides E9912 (AQ136, plans/008-speed 01 L6), so a header is written again only while the
    // function's words, at most as its bound has them, leave room: under a limit of exactly the plain form's words it
    // is generated at both levels, with its jump, and with no limit without one.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_looped(&text, "while i < n", ""));
    uint32_t plain = 0;
    uint32_t longest = 0;
    const uint32_t jumps_plain = _jumps_within(context, text.bytes.data, false, 0, &plain);
    PYCO_SCRIPT_CHECK(context, jumps_plain != UINT32_MAX && plain > 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, _jumps_within(context, text.bytes.data, true, 0, &longest), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _jumps_within(context, text.bytes.data, true, plain, &longest), 1u);
    PYCO_SCRIPT_CHECK(context, longest <= plain);
    PYCO_SCRIPT_CHECK_EQUAL(context, _jumps_within(context, text.bytes.data, true, plain - 1, &longest), UINT32_MAX);
    core::destroy(&text.bytes);
}

// `pressed(seed)`: a loop of three iterations whose body reads a pool constant twice first, then makes `count` values
// from it, live at once and summed after the last, into what it carries round.
static bool _write_pressed(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("pressed :: function(seed int64) int64 {\n    total := seed\n    for _index in 0 ..< 3 {\n        a := wrapping_add(total, 5000000123)\n"
                                                "        b := wrapping_add(a, 5000000123)\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("        t")) && core::append_unsigned(out, index) && core::append(out, core::text(" := b + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("        sum := t0\n"));
    for (uint32_t index = 1; index < count && written; index++)
    {
        written = core::append(out, core::text("        sum += t")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("        total = wrapping_add(b, sum % 7)\n    }\n    return total\n}\n\nmain :: function() int64 {\n    return pressed(1)\n}\n")) && core::append_byte(out, '\0');
}

void a_hoisted_constant_lives_to_its_loops_end(test::context_t *context)
{
    // R15: a hoisted constant is loaded only on the edges entering its loop, so it lives to the loop's end, as a
    // parameter of the header that its back edges pass to itself, and never frees its register after its last read.
    // With 250 values made after its reads, the body needs r0-r254: those values, `b`, the index, and the three
    // constants hoisted (the pool's, the index's 1 and the remainder's 7). One load, before the loop, and every
    // iteration reads the constant whole. With 251 the hoisted constants would pass r254, so each is loaded at its
    // reads, the pool constant twice. The check (AQ3) and the run hold both.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_pressed(&text, 250));
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant), 1u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "250 values after a hoisted constant"));
    core::clear(&text.bytes);
    PYCO_SCRIPT_REQUIRE(context, _write_pressed(&text, 251));
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant), 2u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "251 values after the constant, loaded at its reads"));
    core::destroy(&text.bytes);
}

// `high(seed, d)`: `seed` and `d` in r0 and r1, 127 values in r2-r128 and `a` in r129, all but `d` live to the end;
// `d` read last by a branch, so r1 is free after it; then a value hinted to `a`'s register while `a` still holds it.
// Either a loop's header parameter starting from `a` (`conversion` false), or `a` converted for free to int64 (true),
// read by two values and dying at the second, so a register it shared with `a` would be freed under `a` and taken.
static bool _write_high_hint(core::string_builder_t *out, bool conversion)
{
    bool written = core::append(out, core::text("high :: function(seed int32, d int32) int64 {\n"));
    for (uint32_t index = 0; index < 127 && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := wrapping_add(seed, ")) && core::append_unsigned(out, index) && core::append(out, core::text(")\n"));
    }
    written = written && core::append(out, core::text("    a := wrapping_mul(seed, 5)\n    if d == 12345 {\n        return 0\n    }\n"));
    written = written && core::append(out, conversion ? core::text("    p := int64(a)\n    q := p * 3\n    w := p * 5\n    total := q + w + int64(a)\n")
                                                      : core::text("    p := a\n    while p < seed + 40 {\n        p = wrapping_add(p, 3)\n    }\n    total := int64(p) + int64(a)\n"));
    for (uint32_t index = 0; index < 127 && written; index++)
    {
        written = core::append(out, core::text("    total += int64(v")) && core::append_unsigned(out, index) && core::append(out, core::text(")\n"));
    }
    return written && core::append(out, core::text("    return total + int64(seed)\n}\n\nmain :: function() int64 {\n    return high(7, 2)\n}\n")) && core::append_byte(out, '\0');
}

void a_hint_past_r127_is_taken_only_when_free(test::context_t *context)
{
    // L10, R5, AQ25: a hint's register past r127 is free only when its own bit says so. With 130 values live and r1
    // free, a loop's header parameter hinted to `a`'s r129, and a free conversion's result hinted to it, each while `a`
    // holds it, take another register. Were r129 read as r1, the parameter would take r129 beside `a` and its loop
    // write it, and the conversion's result would free r129 under `a` when it dies, for the next value to take: either
    // way `a` is lost, which the check (AQ3) and the run both see, with or without asserts.
    for (uint32_t conversion = 0; conversion < 2; conversion++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _write_high_hint(&text, conversion == 1));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, conversion == 1 ? "a free conversion hinted past r127" : "a loop's parameter hinted past r127"));
        core::destroy(&text.bytes);
    }
}

void a_dying_string_is_moved_and_a_living_one_copied(test::context_t *context)
{
    // plans/005-data 05 R2, R19, 007-boundary 07-8: a string copied to another variable, which then writes it. Where
    // the variable it came from is read by nothing after, the copy is a move, its count unchanged, and where it is read
    // after, a copy. A by-value argument is read where it stands, so it makes neither, read after the call or not. Each
    // runs alike on bytecode.
    struct string_program_t
    {
        const char *name;
        const char *text;
        uint32_t moves;
        uint32_t copies;
    };
    const string_program_t PROGRAMS[] = {
        {"a string dying at its copy", "main :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    other := word\n    other += \"d\"\n    return other.length()\n}\n", 1, 0},
        {"a string read after its copy", "main :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    other := word\n    other += \"d\"\n    return other.length() + word.length()\n}\n", 0, 1},
        {"a string dying at its call", "echo :: function(text string) int {\n    return text.length()\n}\n\nmain :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    return echo(word)\n}\n", 0, 0},
        {"a string read after its call", "echo :: function(text string) int {\n    return text.length()\n}\n\nmain :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    return echo(word) + word.length()\n}\n", 0, 0},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        const string_program_t &program = PROGRAMS[index];
        const uint32_t moves = opcodes_in(context, program.text, false, bytecode::opcode_t::move_record);
        const uint32_t copies = opcodes_in(context, program.text, false, bytecode::opcode_t::copy);
        if (moves != program.moves || copies != program.copies)
        {
            printf("%s: %u moves and %u copies, %u and %u expected\n", program.name, moves, copies, program.moves, program.copies);
        }
        PYCO_SCRIPT_CHECK(context, moves == program.moves && copies == program.copies && runs_alike(context, program.text, program.name));
    }
}

// 005/11 R15: a read takes what it reads. A part of an element is read through the element bound for reading, its
// part copied out, in every form of AQ349's (a), at O0 and optimized: no `array_load_record` or `fixed_load_record`
// of the whole element, which only a read of the whole element keeps at O0 (the last form), and none once optimized,
// which reads it where it stands (plans/008-speed 06 W15). And an operator's left operand is read in place when its
// right one writes no variable: `m * points[i]` copies no more than `m * p`.
struct _part_read_t
{
    const char *name;
    const char *body; // f's, over `items` (`&mutable` where it writes), `i` and `table`, a [4]particle
    uint32_t whole;   // the whole-element loads it keeps at O0
};

void a_read_through_an_element_takes_its_part(test::context_t *context)
{
    static const char HEAD[] = "particle :: struct { position vec3, velocity vec3 }\n\ntaker :: function(v vec3) float {\n    return v.y\n}\n\n"
                               "f :: function(&mutable items []particle, i int) float {\n    table := [4]particle{}\n    table[i].velocity = items[i].velocity\n";
    static const char TAIL[] = "}\n\nmain :: function() int {\n    items := []particle{}\n    items.push(particle { .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(0.5, 0.25, 2.0) })\n"
                               "    items.push(particle { .position = vec3(4.0, 5.0, 6.0), .velocity = vec3(1.5, 1.25, 1.0) })\n    return int(f(&mutable items, 1) * 16.0)\n}\n";
    static const _part_read_t FORMS[] = {
        {"a local", "    v := items[i].velocity\n    return v.y + table[i].velocity.x\n", 0},
        {"an argument", "    return taker(items[i].velocity) + taker(table[i].velocity)\n", 0},
        {"a condition", "    if items[i].velocity.x > 1.0 && table[i].velocity.z > 0.5 {\n        return 1.0\n    }\n    return 0.0\n", 0},
        {"an operand", "    return (items[i].velocity * 2.0 + table[i].velocity).y\n", 0},
        {"a plain write's right side", "    items[0].position = items[i].velocity\n    table[0].position = table[i].velocity\n    return items[0].position.z + table[0].position.x\n", 0},
        {"a compound write's right side", "    items[i].position += items[i].velocity * 2.0\n    table[i].position += table[i].velocity\n    return items[i].position.x + table[i].position.y\n", 0},
        {"the whole element, the value read", "    whole := items[i]\n    kept := table[i]\n    return whole.velocity.x + kept.velocity.y\n", 2},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FORMS); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HEAD)) && core::append(&text, core::text(FORMS[index].body)) && core::append(&text, core::text(TAIL)) && core::append_byte(&text, '\0'));
        uint32_t counts[2] = {};
        for (uint32_t level = 0; level < 2; level++)
        {
            counts[level] = opcodes_in(context, text.bytes.data, level == 1, bytecode::opcode_t::array_load_record) + opcodes_in(context, text.bytes.data, level == 1, bytecode::opcode_t::fixed_load_record);
        }
        if (counts[0] != FORMS[index].whole || counts[1] != 0)
        {
            printf("%s: %u whole-element loads at O0 and %u optimized, %u and 0 expected\n", FORMS[index].name, counts[0], counts[1], FORMS[index].whole);
        }
        PYCO_SCRIPT_CHECK(context, counts[0] == FORMS[index].whole && counts[1] == 0 && runs_alike(context, text.bytes.data, FORMS[index].name));
        core::destroy(&text);
    }
    const char *indexed = "f :: function(m mat4, points []vec4, i int) vec4 {\n    return m * points[i]\n}\n\n"
                          "main :: function() int {\n    m := mat4(vec4(2.0, 0.0, 0.0, 0.0), vec4(0.0, 3.0, 0.0, 0.0), vec4(0.0, 0.0, 4.0, 0.0), vec4(1.0, 1.0, 1.0, 1.0))\n"
                          "    points := [vec4(1.0, 2.0, 3.0, 1.0), vec4(0.5, 0.5, 0.5, 1.0)]\n    return int(f(m, points, 1).y * 16.0)\n}\n";
    const char *named = "f :: function(m mat4, points []vec4, i int) vec4 {\n    p := points[i]\n    return m * p\n}\n\n"
                        "main :: function() int {\n    m := mat4(vec4(2.0, 0.0, 0.0, 0.0), vec4(0.0, 3.0, 0.0, 0.0), vec4(0.0, 0.0, 4.0, 0.0), vec4(1.0, 1.0, 1.0, 1.0))\n"
                        "    points := [vec4(1.0, 2.0, 3.0, 1.0), vec4(0.5, 0.5, 0.5, 1.0)]\n    return int(f(m, points, 1).y * 16.0)\n}\n";
    for (uint32_t level = 0; level < 2; level++)
    {
        uint32_t by_index = opcodes_in(context, indexed, level == 1, bytecode::opcode_t::copy);
        uint32_t by_name = opcodes_in(context, named, level == 1, bytecode::opcode_t::copy);
        if (by_index != by_name)
        {
            printf("m * points[i]: %u copies %s, m * p %u\n", by_index, level == 1 ? "optimized" : "at O0", by_name);
        }
        PYCO_SCRIPT_CHECK(context, by_index == by_name);
    }
    PYCO_SCRIPT_CHECK(context, runs_alike(context, indexed, "m * points[i]") && runs_alike(context, named, "m * p"));
    // AQ355: an element of an element, and an element of an element's array field, read as the one element: no load of
    // the row or the element whole, no copy of the array it is in, one load of the element itself (a record element's
    // copied out at O0, its one record load, and read where it stands once optimized). Each counted against the same
    // program whose `f` reads nothing, `return 0`, so what `main` does to build and pass the grid is not counted.
    struct _inner_read_t
    {
        const char *name;
        const char *head; // the declarations and `f`'s opening line
        const char *read; // `f`'s body
        const char *main;
        uint32_t records; // the record loads the read keeps at O0: the element read, when it is a record
    };
    static const _inner_read_t INNER[] = {
        {"grid[y][x] of a [16][16]int", "f :: function(grid [16][16]int, y int, x int) int {\n", "    return grid[y][x]\n", "main :: function() int {\n    g := [16][16]int{}\n    g[3][4] = 7\n    return f(g, 3, 4)\n}\n", 0},
        {"grid[y][x] of a [][16]int", "f :: function(grid [][16]int, y int, x int) int {\n", "    return grid[y][x]\n", "main :: function() int {\n    g := [][16]int{}\n    g.push([16]int{})\n    g[0][4] = 7\n    return f(g, 0, 4)\n}\n", 0},
        {"grid[y][x] of a [2][]int", "f :: function(grid [2][]int, y int, x int) int {\n", "    return grid[y][x]\n", "main :: function() int {\n    g := [2][]int{}\n    g[1].push(1)\n    g[1].push(7)\n    return f(g, 1, 1)\n}\n", 0},
        {"grid[y][x] of a [][]int", "f :: function(grid [][]int, y int, x int) int {\n", "    return grid[y][x]\n", "main :: function() int {\n    g := [][]int{}\n    g.push([]int{})\n    g[0].push(7)\n    return f(g, 0, 0)\n}\n", 0},
        {"rows[y].cells[x], cells a [16]int", "row :: struct { h int, cells [16]int }\n\nf :: function(rows []row, y int, x int) int {\n", "    return rows[y].cells[x]\n",
         "main :: function() int {\n    r := []row{}\n    r.push(row{})\n    r[0].cells[5] = 7\n    return f(r, 0, 5)\n}\n", 0},
        {"items[i].tags[j], tags a []int", "item :: struct { h int, tags []int }\n\nf :: function(items [4]item, y int, x int) int {\n", "    return items[y].tags[x]\n",
         "main :: function() int {\n    a := [4]item{}\n    a[2].tags.push(7)\n    return f(a, 2, 0)\n}\n", 0},
        {"a record element of a [4][4]cell", "cell :: struct { a int, b int }\n\nf :: function(grid [4][4]cell, y int, x int) int {\n", "    c := grid[y][x]\n    return c.b\n",
         "main :: function() int {\n    g := [4][4]cell{}\n    g[1][2].b = 7\n    return f(g, 1, 2)\n}\n", 1},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(INNER); index++)
    {
        core::string_builder_t texts[2] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
        for (uint32_t which = 0; which < 2; which++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::append(&texts[which], core::text(INNER[index].head)) && core::append(&texts[which], core::text(which == 0 ? INNER[index].read : "    return y + x\n")) &&
                                             core::append(&texts[which], core::text("}\n\n")) && core::append(&texts[which], core::text(INNER[index].main)) && core::append_byte(&texts[which], '\0'));
        }
        for (uint32_t level = 0; level < 2; level++)
        {
            bool optimized = level == 1;
            uint32_t counts[2][3] = {};
            for (uint32_t which = 0; which < 2; which++)
            {
                const char *text = texts[which].bytes.data;
                counts[which][0] = opcodes_in(context, text, optimized, bytecode::opcode_t::array_load_record) + opcodes_in(context, text, optimized, bytecode::opcode_t::fixed_load_record);
                counts[which][1] = opcodes_in(context, text, optimized, bytecode::opcode_t::copy);
                counts[which][2] = opcodes_in(context, text, optimized, bytecode::opcode_t::array_load) + opcodes_in(context, text, optimized, bytecode::opcode_t::fixed_load) + counts[which][0];
            }
            uint32_t records = counts[0][0] - counts[1][0];
            uint32_t copies = counts[0][1] - counts[1][1];
            uint32_t elements = counts[0][2] - counts[1][2];
            const uint32_t expected = optimized ? 0 : INNER[index].records;
            const uint32_t loaded = optimized && INNER[index].records != 0 ? 0 : 1;
            bool held = counts[0][0] >= counts[1][0] && counts[0][1] >= counts[1][1] && counts[0][2] >= counts[1][2] && records == expected && copies == 0 && elements == loaded;
            if (!held)
            {
                printf("%s %s: %u record loads, %u copies, %u element loads in all beyond `return y + x`'s (%u, %u, %u); %u, 0 and %u expected\n", INNER[index].name, optimized ? "optimized" : "at O0", records, copies, elements, counts[1][0], counts[1][1],
                       counts[1][2], expected, loaded);
            }
            PYCO_SCRIPT_CHECK(context, held);
        }
        PYCO_SCRIPT_CHECK(context, runs_alike(context, texts[0].bytes.data, INNER[index].name));
        core::destroy(&texts[1].bytes);
        core::destroy(&texts[0].bytes);
    }
}

// A string key of an assignment's map is copied before the value is evaluated only where the value may write what the
// key was read from (04, 006/05 AQ618): an operator's operands decide it, `??`'s and `if ... then ... else`'s as a
// sum's.
void a_maps_key_is_copied_where_the_value_may_write_it(test::context_t *context)
{
    struct _key_t
    {
        const char *name;
        const char *value; // the value written at `counts[word]`
        uint32_t copies;
    };
    static const char HEAD[] = "grown :: function(&mutable word string) int {\n    word += \"!\"\n    return 3\n}\n\nmain :: function() int {\n    counts := [\"ab\": 4]\n    given := 2\n"
                               "    word := \"a\"\n    word += \"b\"\n    counts[word] = ";
    static const char TAIL[] = "\n    return (counts[\"ab\"] ?? 0) * 100 + (counts[\"ab!\"] ?? 0) * 10 + word.length()\n}\n";
    static const _key_t KEYS[] = {
        {"a constant", "1", 0},
        {"a sum of reads", "given + 1", 0},
        {"`??` of reads", "(counts[word] ?? 0) + 1", 0},
        {"`??` of three", "counts[word] ?? counts[\"b\"] ?? given", 0},
        {"an `if` of reads", "if word == \"ab\" then given else 6", 0},
        {"`??`, its last operand writing the key", "counts[\"b\"] ?? grown(&mutable word)", 1},
        {"an `if`, its arm writing the key", "if word == \"ab\" then grown(&mutable word) else 6", 1},
        {"a sum writing the key", "1 + grown(&mutable word)", 1},
    };
    for (const _key_t &key : KEYS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HEAD)) && core::append(&text, core::text(key.value)) && core::append(&text, core::text(TAIL)) && core::append_byte(&text, '\0'));
        for (uint32_t level = 0; level < 2; level++)
        {
            uint32_t copies = opcodes_in(context, text.bytes.data, level == 1, bytecode::opcode_t::copy);
            if (copies != key.copies)
            {
                printf("%s: %u copies %s, %u expected\n", key.name, copies, level == 1 ? "optimized" : "at O0", key.copies);
            }
            PYCO_SCRIPT_CHECK(context, copies == key.copies);
        }
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, key.name));
        core::destroy(&text);
    }
}

// A loop's round over an array asks the array for its end, and takes the next element (plans/008-speed 04 E): loads it,
// lends it for reading, or for writing. It does where the end is the array's length, taken once for the loop, and
// nothing after that may give the array another. Each program's such rounds, and what it gives by every form and
// machine.
void a_round_over_an_array_takes_its_next_element(test::context_t *context)
{
    struct loop_t
    {
        const char *name;
        const char *text;
        uint32_t takes[3]; // by ROUNDS_OVER_AN_ARRAY
    };
    static const loop_t LOOPS[] = {
        {"an array by value",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for item in items { total += item }\n    return total\n}\n", {1, 0, 0}},
        {"by its index",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() { total += items[index] }\n    return total\n}\n", {1, 0, 0}},
        {"by an index and up to a name of its length",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    end := items.length()\n    for index in 0 ..< end { total += items[index] }\n    return total\n}\n", {1, 0, 0}},
        {"from an index of its own",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    from := total + 2\n    for index in from ..< items.length() { total += items[index] }\n    return total\n}\n", {1, 0, 0}},
        {"each of its elements written, and two exchanged",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        items[index] = total\n        items.swap(0, index)\n    }\n    total += items[6]\n    return total\n}\n", {1, 0, 0}},
        {"one that another holds, written",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    other := items\n    for index in 0 ..< items.length() {\n        total += items[index]\n        items[index] = 9\n    }\n    total += items[6] * other[6]\n    return total\n}\n", {1, 0, 0}},
        {"in a struct whose other field is written",
         "held :: struct { items []int, seen int }\n\nmain :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    box := held { .items = items, .seen = 0 }\n    for index in 0 ..< box.items.length() {\n        total += box.items[index]\n        box.seen += 1\n    }\n    total += box.seen\n    return total\n}\n", {1, 0, 0}},
        {"a parameter's",
         "sum :: function(&items []int) int {\n    total := 0\n    for index in 0 ..< items.length() { total += items[index] }\n    if total < -5000 { return sum(items) }\n    return total\n}\n\nmain :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    total = sum(items)\n    return total\n}\n", {1, 0, 0}},
        {"measured anew in each round of the loop around, which grows it",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for round in 0 ..< 3 {\n        for index in 0 ..< items.length() { total += items[index] }\n        items.push(round)\n    }\n    return total\n}\n", {1, 0, 0}},
        {"one that grows in the loop",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        items.push(total)\n    }\n    total += items.length()\n    return total\n}\n", {0, 0, 0}},
        {"measured, then grown",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    end := items.length()\n    items.push(100)\n    for index in 0 ..< end { total += items[index] }\n    return total\n}\n", {0, 0, 0}},
        {"measured, and grown in the loop around",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    end := items.length()\n    for round in 0 ..< 3 {\n        for index in 0 ..< end { total += items[index] }\n        items.push(round)\n    }\n    return total\n}\n", {0, 0, 0}},
        {"cleared in the loop on one way",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        if index == 7 { items.clear() }\n        total += 1\n    }\n    for index in 0 ..< items.length() {\n        total += items[index]\n        if total == 1000 { items.clear() }\n    }\n    return total\n}\n", {0, 0, 0}},
        {"given another in the loop",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        items = [total, 2, 3, 4, 5, 6, 7, 8]\n    }\n    return total\n}\n", {0, 0, 0}},
        {"lent for writing in the loop",
         "grow :: function(&mutable items []int, more int) {\n    items.push(more)\n    if more == 5000 { grow(&mutable items, 1) }\n}\n\nmain :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        grow(&mutable items, index)\n    }\n    total += items.length()\n    return total\n}\n", {0, 0, 0}},
        {"in a struct that is written whole",
         "held :: struct { items []int, seen int }\n\nmain :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    box := held { .items = items, .seen = 0 }\n    for index in 0 ..< box.items.length() {\n        total += box.items[index]\n        box = held { .items = [total, 2, 3, 4, 5, 6, 7], .seen = index }\n    }\n    total += box.seen\n    return total\n}\n", {0, 0, 0}},
        {"up to another's length",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    other := [1, 2, 3]\n    longer := []int{}\n    longer = other\n    for index in 0 ..< longer.length() { total += items[index] }\n    return total\n}\n", {0, 0, 0}},
        {"another loaded first",
         "main :: function() int {\n    items := []int{}\n    for index in 0 ..< 7 { items.push(index * 3 - 4) }\n    total := 0\n    longer := items\n    longer.push(4)\n    for index in 0 ..< items.length() { total += longer[index] * items[index] }\n    return total\n}\n", {0, 0, 0}},
        {"structs read where they stand",
         "point :: struct { x int, y int }\n\nmain :: function() int {\n    items := []point{}\n    for index in 0 ..< 7 { items.push(point { .x = index, .y = index * 3 }) }\n    total := 0\n    for &item in items { total += item.x * item.y }\n    return total\n}\n", {0, 1, 0}},
        {"structs written where they stand",
         "point :: struct { x int, y int }\n\nmain :: function() int {\n    items := []point{}\n    for index in 0 ..< 7 { items.push(point { .x = index, .y = index * 3 }) }\n    total := 0\n    for &mutable item in items { item.x += 2 }\n    for index in 0 ..< items.length() { total += items[index].x }\n    return total\n}\n", {0, 1, 1}},
        {"structs that another array holds too, written",
         "point :: struct { x int, y int }\n\nmain :: function() int {\n    items := []point{}\n    for index in 0 ..< 7 { items.push(point { .x = index, .y = index * 3 }) }\n    total := 0\n    other := items\n    for &mutable item in items { item.y = 0 }\n    total = other[6].y - items[6].y\n    return total\n}\n", {0, 0, 1}},
        {"structs, and more of them in the loop",
         "point :: struct { x int, y int }\n\nmain :: function() int {\n    items := []point{}\n    for index in 0 ..< 7 { items.push(point { .x = index, .y = index * 3 }) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index].x\n        items.push(point { .x = 1, .y = total })\n    }\n    total += items.length()\n    return total\n}\n", {0, 0, 0}},
        {"structs in the structs of an array",
         "point :: struct { x int, y int }\n\nrow :: struct { points []point }\n\nmain :: function() int {\n    items := []point{}\n    for index in 0 ..< 7 { items.push(point { .x = index, .y = index * 3 }) }\n    total := 0\n    rows := []row{}\n    rows.push(row { .points = items })\n    rows.push(row { .points = [items[3], items[1]] })\n    for &each in rows {\n        for &item in each.points { total += item.y }\n    }\n    return total\n}\n", {0, 1, 0}},
    };
    for (const loop_t &loop : LOOPS)
    {
        for (uint32_t kind = 0; kind < PYCO_SCRIPT_COUNT_OF(bytecode::ROUNDS_OVER_AN_ARRAY); kind++)
        {
            const uint32_t takes = opcodes_in(context, loop.text, true, bytecode::ROUNDS_OVER_AN_ARRAY[kind]);
            const uint32_t plain = opcodes_in(context, loop.text, false, bytecode::ROUNDS_OVER_AN_ARRAY[kind]);
            if (takes != loop.takes[kind] || plain != 0)
            {
                printf("%s: %u of %.*s, %u expected, and %u in the plain form\n", loop.name, takes, static_cast<int>(bytecode::opcode_info(bytecode::ROUNDS_OVER_AN_ARRAY[kind]).name.length), bytecode::opcode_info(bytecode::ROUNDS_OVER_AN_ARRAY[kind]).name.data, loop.takes[kind], plain);
            }
            PYCO_SCRIPT_CHECK(context, takes == loop.takes[kind] && plain == 0);
        }
        PYCO_SCRIPT_CHECK(context, runs_alike(context, loop.text, loop.name));
    }
}

static const bytecode::opcode_t CONVERSIONS[] = {bytecode::opcode_t::convert_checked_signed_to_int32, bytecode::opcode_t::convert_checked_signed_to_uint32, bytecode::opcode_t::convert_checked_unsigned_to_int32, bytecode::opcode_t::convert_checked_unsigned_to_uint32};

// A conversion between integers whose value is known to be one that both types have alike is no instruction (plans/
// 008-speed 04 U13). Each program's checked conversions that are left, and what it gives by every form and machine: a
// value that the verifier didn't know so too would have the whole refused.
void a_conversion_that_cant_fail_is_no_instruction(test::context_t *context)
{
    struct kept_t
    {
        const char *name;
        const char *text;
        uint32_t conversions;
    };
    static const kept_t CONVERTED[] = {
        {"a mask of a uint32",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    total = int(seed & 4095)\n    return total\n}\n", 0},
        {"a mask of its highest bit too",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    total = int((seed & 2147483656) % 7)\n    return total\n}\n", 0},
        {"one that is not",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    if seed < 5 { total = int(seed & 2147483656) }\n    return total\n}\n", 1},
        {"a shift by 1",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    total = int(seed >> 1)\n    return total\n}\n", 0},
        {"a shift by 0",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    if seed < 5 { total = int(seed >> 0) }\n    return total\n}\n", 1},
        {"a shift by a count that is no constant",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    total = int((seed >> n) >> 9)\n    return total\n}\n", 0},
        {"a shift by such a count alone",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    if n > 4 { total = int(seed >> n) }\n    return total\n}\n", 1},
        {"a remainder of a uint32",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    total = int(seed % 1000)\n    return total\n}\n", 0},
        {"a remainder of an int",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    n -= 20\n    if n > 0 { total = int(uint32(n % 7)) }\n    return total\n}\n", 1},
        {"a counter from 0",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for index in 0 ..< n { sum = wrapping_add(sum, uint32(index)) }\n    total = int(sum & 1023)\n    return total\n}\n", 0},
        {"a counter from below 0",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for index in -2 ..< n { if index > 0 { sum = wrapping_add(sum, uint32(index)) } }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"a counter from an int given",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for index in n - 3 ..< n { sum = wrapping_add(sum, uint32(index)) }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"a counter from a natural that no row says is below the largest int",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for index in int(seed & 3) ..< n { sum = wrapping_add(sum, uint32(index)) }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"an int8 under a mask, and a uint16",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    small := int8(n)\n    short := uint16(n * 9)\n    total = int(small & 7) + int(short & 511)\n    return total\n}\n", 0},
        {"an int8 under a mask, read as an int8",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    small := int8(n)\n    small = (small & 7) + int8(2)\n    total = int(small)\n    return total\n}\n", 0},
        {"a counter of a while",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    index := 0\n    while index < n {\n        sum = wrapping_add(sum, uint32(index))\n        index += 2\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 0},
        {"a counter of a while from below 0",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    index := -4\n    while index < n {\n        if index > 0 { sum = wrapping_add(sum, uint32(index)) }\n        index += 2\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"one that goes down",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    index := n\n    while index > 0 {\n        sum = wrapping_add(sum, uint32(index))\n        index -= 2\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"one that is set anew in its loop",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    index := 0\n    while index < n {\n        sum = wrapping_add(sum, uint32(index))\n        index += 1\n        if index == 4 { index = n }\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"a counter that a loop goes on from in two places",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for index in 0 ..< n {\n        if index % 2 == 0 { continue }\n        sum = wrapping_add(sum, uint32(index))\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 0},
        {"two counters, multiplied and added",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for row in 0 ..< n {\n        for column in 0 ..< n { sum = sum ^ uint32(row * (n - 3) + column) }\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 1},
        {"two counters, by a constant's width",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    sum := uint32(0)\n    for row in 0 ..< n {\n        for column in 0 ..< n { sum = sum ^ uint32(row * 16 + column) }\n    }\n    total = int(sum & 1023)\n    return total\n}\n", 0},
        {"an array's length",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    items := []int{}\n    for index in 0 ..< n { items.push(index) }\n    seed = seed % uint32(items.length())\n    total = int(seed)\n    return total\n}\n", 0},
        {"an int by two ways, each in it",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    held := seed & 7\n    if n > 6 { held = seed >> 3 }\n    total = int(held % 977)\n    held = if n > 7 then held else seed & 15\n    total += int(held & 2047)\n    return total\n}\n", 0},
        {"an int by two ways, one of them not",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    held := seed & 7\n    if n > 60 { held = seed }\n    total = int(held)\n    return total\n}\n", 1},
        {"an int64's low bits",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    wide := int64(n) * 4294967311\n    total = int(wide & 2147483647)\n    return total\n}\n", 0},
        {"one bit more of them",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    wide := int64(n) * 4294967311\n    if seed == 7 { total = int(wide & 4294967295) }\n    return total\n}\n", 1},
        {"read as both at once",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 5\n    for _ in 0 ..< 3 {\n        seed = wrapping_mul(seed, uint32(2654435769))\n        n += 1\n    }\n    total := 0\n    held := seed & 4095\n    index := int(held)\n    total = index * 2 + int(wrapping_mul(held, 3) & 4095) + index\n    return total\n}\n", 0},
    };
    for (const kept_t &kept : CONVERTED)
    {
        uint32_t left = 0;
        for (bytecode::opcode_t opcode : CONVERSIONS)
        {
            left += opcodes_in(context, kept.text, true, opcode);
        }
        if (left != kept.conversions)
        {
            printf("%s: %u conversions left, %u expected\n", kept.name, left, kept.conversions);
        }
        PYCO_SCRIPT_CHECK(context, left == kept.conversions);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, kept.text, kept.name));
    }
}

// What reads a free conversion's result reads its operand's register, so a value that is read as both its types has one
// and no `move` keeps the two apart (plans/008-speed 04 U13). Each program's moves, but where a call's own or an
// edge's stand among them, and what it gives by every form and machine.
void a_place_at_a_structs_start_is_made_by_no_row(test::context_t *context)
{
    // plans/008-speed 06 W9: the last steps of a path that are a struct's field at its start make no address for a row
    // that reads or writes through it, so `address_field` is left where a field lies past the start, where a step goes
    // into an optional, for a call's argument, and for a row of an array's element.
    struct begun_t
    {
        const char *name;
        const char *text;
        uint32_t addresses;
    };
    static const begun_t BEGUN[] = {
        {"a field at the start and one past it", "body :: struct { at vec3, going vec3, n int }\n\nmain :: function() (vec3, vec3) {\n    bodies := []body{}\n    for i in 0 ..< 5 {\n        x := float(i)\n        bodies.push(body { .at = vec3(x, 1.0, -x), .going = vec3(0.5, x, 2.0), .n = i })\n    }\n    for &mutable one in bodies {\n        one.at = one.at + one.going * 0.5\n    }\n    return bodies[1].at, bodies[4].at\n}\n", 2},
        {"three structs down, read and written", "body :: struct { at vec3, going vec3, n int }\n\nrow :: struct { first body, k int }\nboard :: struct { top row, k int }\n\nmain :: function() (vec3, vec3) {\n    boards := []board{}\n    for i in 0 ..< 4 {\n        boards.push(board { .k = i })\n    }\n    for &mutable one in boards {\n        one.top.first.at = one.top.first.at + vec3(1.0, 2.0, float(one.k))\n    }\n    return boards[0].top.first.at, boards[3].top.first.at\n}\n", 0},
        {"a struct copied out of what begins with it, and compared", "body :: struct { at vec3, going vec3, n int }\n\npair :: struct { first body, second body }\n\nmain :: function() (vec3, int) {\n    bodies := []body{}\n    for i in 0 ..< 5 {\n        x := float(i)\n        bodies.push(body { .at = vec3(x, 1.0, -x), .going = vec3(0.5, x, 2.0), .n = i })\n    }\n    pairs := [pair { .first = bodies[1], .second = bodies[2] }, pair { .first = bodies[2], .second = bodies[3] }]\n    same := 0\n    held := body{}\n    for one in pairs {\n        if one.first == bodies[2] {\n            same += 1\n        }\n        held = one.first\n    }\n    return held.at, same\n}\n", 5},
        {"a vector alone in its struct", "spot :: struct { at vec3 }\n\nmain :: function() (vec3, float) {\n    spots := []spot{}\n    for i in 0 ..< 4 {\n        spots.push(spot { .at = vec3(float(i), 2.0, 1.0) })\n    }\n    total := vec3(0.0)\n    for &one in spots {\n        total = total + one.at\n    }\n    return total, total.y\n}\n", 0},
        {"an optional's value, which a row steps into", "held :: struct { goal ?vec3, n int }\n\nmain :: function() vec3 {\n    all := []held{}\n    for i in 0 ..< 4 {\n        all.push(held { .goal = if i % 2 == 0 then vec3(1.0, float(i), 0.0) else none })\n    }\n    total := vec3(0.0)\n    for &one in all {\n        total = total + (one.goal ?? vec3(5.0))\n    }\n    return total\n}\n", 2},
        {"a string's rows, compared and searched in a struct and in an optional", "named :: struct { text string, n int }\n\nmain :: function() (bool, bool, ?int, bool) {\n    name := ?string{}\n    all := []named{}\n    for i in 0 ..< 3 {\n        name = \"bob{i} \"\n        all.push(named { .text = \"b{i}\", .n = i })\n    }\n    return name?.ends_with(\" \") ?? false, all[1].text < all[2].text, name?.find(all[2].text), all[0].text == \"b0\"\n}\n", 9},
        {"a place given to a function", "body :: struct { at vec3, going vec3, n int }\n\ngrow :: function(&mutable place vec3, times int) {\n    if times > 0 {\n        place = place * 2.0\n        grow(&mutable place, times - 1)\n    }\n}\n\nmain :: function() vec3 {\n    bodies := []body{}\n    for i in 0 ..< 5 {\n        x := float(i)\n        bodies.push(body { .at = vec3(x, 1.0, -x), .going = vec3(0.5, x, 2.0), .n = i })\n    }\n    for &mutable one in bodies {\n        grow(&mutable one.at, 2)\n    }\n    return bodies[3].at\n}\n", 2},
    };
    for (const begun_t &begun : BEGUN)
    {
        const uint32_t addresses = opcodes_in(context, begun.text, true, bytecode::opcode_t::address_field);
        if (addresses != begun.addresses)
        {
            printf("%s: %u addresses of a field, %u expected\n", begun.name, addresses, begun.addresses);
        }
        PYCO_SCRIPT_CHECK(context, addresses == begun.addresses);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, begun.text, begun.name));
    }
}

void a_value_read_as_both_its_types_has_one_register(test::context_t *context)
{
    struct both_t
    {
        const char *name;
        const char *text;
        uint32_t moves;
    };
    static const both_t READ[] = {
        {"a mask of a uint32, read as both",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    for _ in 0 ..< n {\n        held := seed & 4095\n        total = (total + int(held)) % 977\n        seed = wrapping_mul(seed, uint32(2654435769)) ^ held\n    }\n    return total\n}\n", 0},
        {"a counter read as it was once it has gone on",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    index := 0\n    while index < n {\n        before := uint32(index)\n        index += 3\n        seed = wrapping_mul(seed, 31) ^ before\n    }\n    total = int(seed & 1023)\n    return total\n}\n", 1},
        {"one kept for the next round",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    kept := uint32(0)\n    for index in 0 ..< n {\n        now := uint32(index)\n        seed = wrapping_mul(seed, 31) ^ kept ^ now\n        kept = now\n    }\n    total = int(seed & 1023) + int(kept)\n    return total\n}\n", UINT32_MAX},
        {"one widened three times, and each read",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    for index in 0 ..< n {\n        small := int8(index * 7 - 20)\n        short := int16(small)\n        whole := int(short)\n        wide := int64(whole)\n        total += int((wide * 3 + int64(short)) % 101) + whole + int(small % 5)\n    }\n    return total\n}\n", 0},
        {"one given on by both ways of a branch",
         "main :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    for index in 0 ..< n {\n        held := seed >> 3\n        chosen := if index % 2 == 0 then int(held) else int(held % 7)\n        total = (total + chosen % 1000 + int(held & 3)) % 9973\n        seed = wrapping_mul(seed, uint32(2654435769)) ^ held\n    }\n    return total\n}\n", UINT32_MAX},
        {"one handed to a function and read after it",
         "mixed :: function(value int, times int) int {\n    if times == 0 { return value % 101 }\n    return mixed(value + 1, times - 1) + value % 3\n}\n\nmain :: function() int {\n    seed := uint32(3000000019)\n    n := 9\n    total := 0\n    for index in 0 ..< n {\n        held := seed & 65535\n        total += mixed(int(held), index) + int(held % 11)\n        seed = wrapping_mul(seed, uint32(2654435769)) ^ held\n    }\n    return total\n}\n", UINT32_MAX},
    };
    for (const both_t &both : READ)
    {
        const uint32_t moves = opcodes_in(context, both.text, true, bytecode::opcode_t::move);
        if (both.moves != UINT32_MAX && moves != both.moves)
        {
            printf("%s: %u moves, %u expected\n", both.name, moves, both.moves);
        }
        PYCO_SCRIPT_CHECK(context, both.moves == UINT32_MAX || moves == both.moves);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, both.text, both.name));
    }
}

// 300 structs taken out of one array and all read at the block's end (plans/008-speed 06 W15): each read where it
// stands holds a register until then, and there are 255. Plain, and with a call after each.
void three_hundred_elements_are_held_at_once(test::context_t *context)
{
    for (uint32_t calls = 0; calls < 2; calls++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("spot :: struct { x int, y int }\n\nweight :: function(n int) int {\n    if n > 40 { return weight(n - 40) }\n    return n * 2\n}\n\n"
                                                      "main :: function() int {\n    all := []spot{}\n    for index in 0 ..< 300 { all.push(spot { .x = index, .y = index * 2 }) }\n    total := weight(0)\n"));
        char line[96] = "";
        for (uint32_t index = 0; index < 300; index++)
        {
            snprintf(line, sizeof(line), "    p%u := all[%u]\n", index, index);
            written = written && core::append(&text, core::text(line));
            snprintf(line, sizeof(line), "    total += weight(%u)\n", index);
            written = written && (calls == 0 || core::append(&text, core::text(line)));
        }
        for (uint32_t index = 0; index < 300; index++)
        {
            snprintf(line, sizeof(line), "    total += p%u.x * 2 + p%u.y\n", index, index);
            written = written && core::append(&text, core::text(line));
        }
        written = written && core::append(&text, core::text("    return total\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const char *const name = calls == 0 ? "300 elements" : "300 elements, a call after each";
        // Four times 0 to 299 together, and with the calls twice what each leaves of 1 to 40.
        PYCO_SCRIPT_CHECK(context, runs_as(context, text.bytes.data, calls == 0 ? "returned 179400" : "returned 191260", name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name));
        core::destroy(&text);
    }
}
