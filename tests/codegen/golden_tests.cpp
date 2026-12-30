// tests/codegen/golden_tests.cpp - codegen's goldens (plans/003 07): the disassembly of each program, at O0 and
// optimized, without debug info. Between them they hold each family of operations, every terminator (return, jump,
// branch, `switch` as a table and as a chain, trap), immediates and pool constants, fused branches in both senses
// with a constant on either side, the defer chain's switch, free and trapping conversions, calls with several results
// and write-backs, calls' windows above only what lives across them, and parallel moves through the temporary. Each
// runs alike on bytecode too (differential_tests.cpp holds those runs), so a golden pins what is emitted, never whether
// it is right. And the names a program of three modules gives its functions, of which a host finds the root's alone.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

struct _golden_t
{
    const char *name;
    const char *text;
    const char *o0;
    const char *optimized;
};

static const _golden_t GOLDENS[] = {
    {"structs lent in a loop",
     "pair :: struct { x int, y int }\n\nboth :: struct { one pair, two pair }\n\nlend :: function(&mutable at pair, more int) {\n    at.x += more\n}\n\nheld :: function(n int) int {\n    kept := pair { .x = 1, .y = 2 }\n    rare := pair { .x = 3, .y = 4 }\n    late := pair { .x = 5, .y = 6 }\n    sides := both { .one = pair { .x = 7, .y = 8 }, .two = pair { .x = 9, .y = 10 } }\n    for i in 0 ..< n {\n        lend(&mutable kept, i)\n        for j in 0 ..< i {\n            lend(&mutable sides.two, j)\n            lend(&mutable sides.one, 1)\n        }\n        if i == 3 { lend(&mutable rare, i) }\n        if i == 5 { continue }\n        lend(&mutable late, i)\n    }\n    return kept.x + rare.x + late.x + sides.one.x + sides.two.x\n}\n\nskips :: function(n int) int {\n    first := pair { .x = 1, .y = 2 }\n    last := pair { .x = 3, .y = 4 }\n    i := 0\n    while i < n {\n        i += 1\n        lend(&mutable first, i)\n        if i == 2 { continue }\n        lend(&mutable last, i)\n    }\n    return first.x + last.x\n}\n\nmain :: function() int {\n    return held(8) + skips(4)\n}\n",
     R"text(record 0: int32, int32
record 1: record 0, record 0
struct constant 0: record 0, 01 00 00 00 02 00 00 00
struct constant 1: record 0, 03 00 00 00 04 00 00 00
struct constant 2: record 0, 05 00 00 00 06 00 00 00
struct constant 3: record 1, 07 00 00 00 08 00 00 00 09 00 00 00 0a 00 00 00
text form 0: scalar, int32
text form 1: struct pair, record 0: x form 0, y form 0
callable held: forms 0, 0
callable lend: forms 1, 0
callable main: forms 0
callable skips: forms 0, 0
function 0 lend (&mutable address, int32) -> (), frame 3
  slot 0: parameter 0, record 0
     0  load_through r2, int32 [r0 + 0]
     2  add_int32 r1, r2, r1
     3  store_through int32 [r0 + 0], r1
     5  return_values r0, 0
function 1 held (int32) -> (int32), frame 6, memory 40
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
  slot 2: memory, record 0 at 16
  slot 3: memory, record 1 at 24
     0  address_of r1, [frame + 0]
     2  copy_constant r1, struct constant 0
     4  address_of r1, [frame + 8]
     6  copy_constant r1, struct constant 1
     8  address_of r1, [frame + 16]
    10  copy_constant r1, struct constant 2
    12  address_of r1, [frame + 24]
    14  copy_constant r1, struct constant 3
    16  branch_less_equal_signed_short r0, 0 -> 70
    18  load_immediate r1, int32 0
    20  load_immediate r2, int32 1
    22  step
    23  address_of r3, [frame + 0]
    25  move r4, r1
    26  call 0 lend, r3, 2 in, 0 out
    28  branch_less_equal_signed_short r1, 0 -> 51
    30  load_immediate r3, int32 0
    32  step
    33  address_of r4, [frame + 24]
    35  address_field r4, r4 + 8
    37  move r5, r3
    38  call 0 lend, r4, 2 in, 0 out
    40  address_of r4, [frame + 24]
    42  address_field r4, r4 + 0
    44  load_immediate r5, int32 1
    46  call 0 lend, r4, 2 in, 0 out
    48  wrapping_add_int32 r3, r3, r2
    49  branch_less_signed r3, r1 -> 32
    51  branch_not_equal_signed_short r1, 3 -> 58
    53  address_of r3, [frame + 8]
    55  move r4, r1
    56  call 0 lend, r3, 2 in, 0 out
    58  branch_not_equal_signed_short r1, 5 -> 62
    60  jump -> 67
    62  address_of r3, [frame + 16]
    64  move r4, r1
    65  call 0 lend, r3, 2 in, 0 out
    67  wrapping_add_int32 r1, r1, r2
    68  branch_less_signed r1, r0 -> 22
    70  load_frame r0, int32 [frame + 0]
    72  load_frame r1, int32 [frame + 8]
    74  add_int32 r0, r0, r1
    75  load_frame r1, int32 [frame + 16]
    77  add_int32 r0, r0, r1
    78  load_frame r1, int32 [frame + 24]
    80  add_int32 r0, r0, r1
    81  load_frame r1, int32 [frame + 32]
    83  add_int32 r0, r0, r1
    84  return_values r0, 1
function 2 skips (int32) -> (int32), frame 4, memory 16
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
     0  address_of r1, [frame + 0]
     2  copy_constant r1, struct constant 0
     4  address_of r1, [frame + 8]
     6  copy_constant r1, struct constant 1
     8  load_immediate r1, int32 0
    10  branch_less_equal_signed r0, r1 -> 31
    12  step
    13  add_immediate_int32 r1, r1, 1
    15  address_of r2, [frame + 0]
    17  move r3, r1
    18  call 0 lend, r2, 2 in, 0 out
    20  branch_not_equal_signed_short r1, 2 -> 24
    22  jump -> 10
    24  address_of r2, [frame + 8]
    26  move r3, r1
    27  call 0 lend, r2, 2 in, 0 out
    29  jump -> 10
    31  load_frame r0, int32 [frame + 0]
    33  load_frame r1, int32 [frame + 8]
    35  add_int32 r0, r0, r1
    36  return_values r0, 1
function 3 main () -> (int32), frame 2
     0  load_immediate r0, int32 8
     2  call 1 held, r0, 1 in, 1 out
     4  load_immediate r1, int32 4
     6  call 2 skips, r1, 1 in, 1 out
     8  add_int32 r0, r0, r1
     9  return_values r0, 1
)text",
     R"text(record 0: int32, int32
record 1: record 0, record 0
struct constant 0: record 0, 01 00 00 00 02 00 00 00
struct constant 1: record 0, 03 00 00 00 04 00 00 00
struct constant 2: record 0, 05 00 00 00 06 00 00 00
struct constant 3: record 1, 07 00 00 00 08 00 00 00 09 00 00 00 0a 00 00 00
text form 0: scalar, int32
text form 1: struct pair, record 0: x form 0, y form 0
callable held: forms 0, 0
callable lend: forms 1, 0
callable main: forms 0
callable skips: forms 0, 0
function 0 lend (&mutable address, int32) -> (), frame 3
  slot 0: parameter 0, record 0
     0  load_through r2, int32 [r0 + 0]
     2  add_int32 r1, r2, r1
     3  store_through int32 [r0 + 0], r1
     5  return_values r0, 0
function 1 held (int32) -> (int32), frame 9, memory 40
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
  slot 2: memory, record 0 at 16
  slot 3: memory, record 1 at 24
     0  address_of r1, [frame + 0]
     2  copy_constant r1, struct constant 0
     4  address_of r1, [frame + 8]
     6  copy_constant r1, struct constant 1
     8  address_of r1, [frame + 16]
    10  copy_constant r1, struct constant 2
    12  address_of r1, [frame + 24]
    14  copy_constant r1, struct constant 3
    16  branch_less_equal_signed_short r0, 0 -> 69
    18  load_immediate r1, int32 0
    20  address_of r2, [frame + 0]
    22  address_of r3, [frame + 24]
    24  load_immediate r5, int32 1
    26  address_field r4, r3 + 0
    28  address_field r3, r3 + 8
    30  step
    31  move r6, r2
    32  move r7, r1
    33  call 0 lend, r6, 2 in, 0 out
    35  branch_less_equal_signed_short r1, 0 -> 51
    37  load_immediate r6, int32 0
    39  step
    40  move r7, r3
    41  move r8, r6
    42  call 0 lend, r7, 2 in, 0 out
    44  move r7, r4
    45  load_immediate r8, int32 1
    47  call 0 lend, r7, 2 in, 0 out
    49  round_less_int32 r6, r1 -> 39
    51  branch_not_equal_signed_short r1, 3 -> 58
    53  address_of r6, [frame + 8]
    55  move r7, r1
    56  call 0 lend, r6, 2 in, 0 out
    58  branch_not_equal_signed_short r1, 5 -> 62
    60  jump -> 67
    62  address_of r6, [frame + 16]
    64  move r7, r1
    65  call 0 lend, r6, 2 in, 0 out
    67  round_less_int32 r1, r0 -> 30
    69  load_frame r0, int32 [frame + 0]
    71  load_frame r1, int32 [frame + 8]
    73  add_int32 r0, r0, r1
    74  load_frame r1, int32 [frame + 16]
    76  add_int32 r0, r0, r1
    77  load_frame r1, int32 [frame + 24]
    79  add_int32 r0, r0, r1
    80  load_frame r1, int32 [frame + 32]
    82  add_int32 r0, r0, r1
    83  return_values r0, 1
function 2 skips (int32) -> (int32), frame 5, memory 16
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
     0  address_of r1, [frame + 0]
     2  copy_constant r1, struct constant 0
     4  address_of r1, [frame + 8]
     6  copy_constant r1, struct constant 1
     8  load_immediate r1, int32 0
    10  address_of r2, [frame + 0]
    12  branch_less_equal_signed r0, r1 -> 32
    14  step
    15  add_immediate_int32 r1, r1, 1
    17  move r3, r2
    18  move r4, r1
    19  call 0 lend, r3, 2 in, 0 out
    21  branch_not_equal_signed_short r1, 2 -> 25
    23  jump -> 12
    25  address_of r3, [frame + 8]
    27  move r4, r1
    28  call 0 lend, r3, 2 in, 0 out
    30  branch_less_signed r1, r0 -> 14
    32  load_frame r0, int32 [frame + 0]
    34  load_frame r1, int32 [frame + 8]
    36  add_int32 r0, r0, r1
    37  return_values r0, 1
function 3 main () -> (int32), frame 2
     0  load_immediate r0, int32 8
     2  call 1 held, r0, 1 in, 1 out
     4  load_immediate r1, int32 4
     6  call 2 skips, r1, 1 in, 1 out
     8  add_int32 r0, r0, r1
     9  return_values r0, 1
)text"},
    {"a while of two tests",
     "halved :: function(n int) int {\n    left := n\n    turns := 0\n    while left > 1 && turns < 20 {\n        left = left / 2\n        turns += 1\n    }\n    return turns\n}\n\nmain :: function() int {\n    return halved(1000)\n}\n",
     R"text(text form 0: scalar, int32
callable halved: forms 0, 0
callable main: forms 0
function 0 halved (int32) -> (int32), frame 5
     0  load_immediate r1, int32 0
     2  load_immediate r2, int32 20
     4  load_immediate r3, int32 2
     6  branch_less_equal_signed_short r0, 1 -> 18
     8  less_signed r4, r1, r2
     9  branch_false r4 -> 17
    11  step
    12  divide_int32 r0, r0, r3
    13  add_immediate_int32 r1, r1, 1
    15  jump -> 6
    17  return_values r1, 1
    18  load_immediate r4, bool false
    20  jump -> 9
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 1000
     2  call 0 halved, r0, 1 in, 1 out
     4  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable halved: forms 0, 0
callable main: forms 0
function 0 halved (int32) -> (int32), frame 5
     0  load_immediate r1, int32 0
     2  load_immediate r2, int32 20
     4  load_immediate r3, int32 2
     6  branch_less_equal_signed_short r0, 1 -> 20
     8  less_signed r4, r1, r2
     9  branch_false r4 -> 19
    11  step
    12  divide_int32 r0, r0, r3
    13  add_immediate_int32 r1, r1, 1
    15  branch_greater_signed_short r0, 1 -> 8
    17  jump -> 20
    19  return_values r1, 1
    20  load_immediate r4, bool false
    22  jump -> 9
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 1000
     2  call 0 halved, r0, 1 in, 1 out
     4  return_values r0, 1
)text"},
    {"operations and immediates",
     "compute :: function(a int, b int, c int64) (int, int, int64, int64) {\n    return a + 5, b - a, c * 3000000000, c + 1\n}\n\n"
     "main :: function() (int, int, int64, int64) {\n    return compute(7, 2, 4)\n}\n",
     R"text(text form 0: scalar, int32
text form 1: scalar, int64
callable compute: forms 0, 0, 1, 0, 0, 1, 1
callable main: forms 0, 0, 1, 1
function 0 compute (int32, int32, int64) -> (int32, int32, int64, int64), frame 5
  constant 0: 0x00000000b2d05e00
     0  add_immediate_int32 r3, r0, 5
     2  subtract_int32 r0, r1, r0
     3  load_constant r1, int64 constant 0 (3000000000)
     5  multiply_int64 r1, r2, r1
     6  add_immediate_int64 r2, r2, 1
     8  move r4, r3
     9  move r3, r2
    10  move r2, r1
    11  move r1, r0
    12  move r0, r4
    13  return_values r0, 4
function 1 main () -> (int32, int32, int64, int64), frame 4
     0  load_immediate r0, int32 7
     2  load_immediate r1, int32 2
     4  load_immediate r2, int64 4
     6  call 0 compute, r0, 3 in, 4 out
     8  return_values r0, 4
)text",
     R"text(text form 0: scalar, int32
text form 1: scalar, int64
callable compute: forms 0, 0, 1, 0, 0, 1, 1
callable main: forms 0, 0, 1, 1
function 0 compute (int32, int32, int64) -> (int32, int32, int64, int64), frame 5
  constant 0: 0x00000000b2d05e00
     0  add_immediate_int32 r3, r0, 5
     2  subtract_int32 r0, r1, r0
     3  load_constant r1, int64 constant 0 (3000000000)
     5  multiply_int64 r1, r2, r1
     6  add_immediate_int64 r2, r2, 1
     8  move r4, r3
     9  move r3, r2
    10  move r2, r1
    11  move r1, r0
    12  move r0, r4
    13  return_values r0, 4
function 1 main () -> (int32, int32, int64, int64), frame 4
     0  load_immediate r0, int32 7
     2  load_immediate r1, int32 2
     4  load_immediate r2, int64 4
     6  call 0 compute, r0, 3 in, 4 out
     8  return_values r0, 4
)text"},
    {"fused branches",
     "pick :: function(a int, b int) int {\n    if a < b {\n        return a\n    }\n    if 10 < a {\n        return 10\n    }\n    if a == 300 {\n"
     "        return 0\n    }\n    return b\n}\n\nmain :: function() int {\n    return pick(3, 4)\n}\n",
     R"text(text form 0: scalar, int32
callable main: forms 0
callable pick: forms 0, 0, 0
function 0 pick (int32, int32) -> (int32), frame 2
     0  branch_less_equal_signed r1, r0 -> 3
     2  return_values r0, 1
     3  branch_less_equal_signed_short r0, 10 -> 8
     5  load_immediate r0, int32 10
     7  return_values r0, 1
     8  branch_not_equal_signed_short r0, 300 -> 13
    10  load_immediate r0, int32 0
    12  return_values r0, 1
    13  return_values r1, 1
function 1 main () -> (int32), frame 2
     0  load_immediate r0, int32 3
     2  load_immediate r1, int32 4
     4  call 0 pick, r0, 2 in, 1 out
     6  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable main: forms 0
callable pick: forms 0, 0, 0
function 0 pick (int32, int32) -> (int32), frame 2
     0  branch_less_equal_signed r1, r0 -> 3
     2  return_values r0, 1
     3  branch_less_equal_signed_short r0, 10 -> 8
     5  load_immediate r0, int32 10
     7  return_values r0, 1
     8  branch_not_equal_signed_short r0, 300 -> 13
    10  load_immediate r0, int32 0
    12  return_values r0, 1
    13  return_values r1, 1
function 1 main () -> (int32), frame 2
     0  load_immediate r0, int32 3
     2  load_immediate r1, int32 4
     4  call 0 pick, r0, 2 in, 1 out
     6  return_values r0, 1
)text"},
    {"float branches",
     "order :: function(x float64, y float64) int {\n    if x < y {\n        return 1\n    }\n    if !(y <= x) {\n        return 2\n    }\n    return 3\n}\n\n"
     "main :: function() int {\n    return order(1.5, 2.5)\n}\n",
     R"text(text form 0: scalar, float64
text form 1: scalar, int32
callable main: forms 1
callable order: forms 0, 0, 1
function 0 order (float64, float64) -> (int32), frame 2
     0  branch_unless_less_float64 r0, r1 -> 5
     2  load_immediate r0, int32 1
     4  return_values r0, 1
     5  less_equal_float64 r0, r1, r0
     6  logic_not r0, r0
     7  branch_false r0 -> 12
     9  load_immediate r0, int32 2
    11  return_values r0, 1
    12  load_immediate r0, int32 3
    14  return_values r0, 1
function 1 main () -> (int32), frame 2
  constant 0: 0x3ff8000000000000
  constant 1: 0x4004000000000000
     0  load_constant r0, float64 constant 0 (1.5)
     2  load_constant r1, float64 constant 1 (2.5)
     4  call 0 order, r0, 2 in, 1 out
     6  return_values r0, 1
)text",
     R"text(text form 0: scalar, float64
text form 1: scalar, int32
callable main: forms 1
callable order: forms 0, 0, 1
function 0 order (float64, float64) -> (int32), frame 2
     0  branch_unless_less_float64 r0, r1 -> 5
     2  load_immediate r0, int32 1
     4  return_values r0, 1
     5  less_equal_float64 r0, r1, r0
     6  logic_not r0, r0
     7  branch_false r0 -> 12
     9  load_immediate r0, int32 2
    11  return_values r0, 1
    12  load_immediate r0, int32 3
    14  return_values r0, 1
function 1 main () -> (int32), frame 2
  constant 0: 0x3ff8000000000000
  constant 1: 0x4004000000000000
     0  load_constant r0, float64 constant 0 (1.5)
     2  load_constant r1, float64 constant 1 (2.5)
     4  call 0 order, r0, 2 in, 1 out
     6  return_values r0, 1
)text"},
    {"a loop",
     "sum :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += index\n    }\n    return total\n}\n\n"
     "main :: function() int {\n    return sum(10)\n}\n",
     R"text(text form 0: scalar, int32
callable main: forms 0
callable sum: forms 0, 0
function 0 sum (int32) -> (int32), frame 4
     0  branch_less_equal_signed_short r0, 0 -> 14
     2  load_immediate r1, int32 0
     4  load_immediate r2, int32 0
     6  load_immediate r3, int32 1
     8  step
     9  add_int32 r2, r2, r1
    10  wrapping_add_int32 r1, r1, r3
    11  branch_less_signed r1, r0 -> 8
    13  return_values r2, 1
    14  load_immediate r2, int32 0
    16  jump -> 13
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 10
     2  call 0 sum, r0, 1 in, 1 out
     4  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable main: forms 0
callable sum: forms 0, 0
function 0 sum (int32) -> (int32), frame 4
     0  branch_less_equal_signed_short r0, 0 -> 13
     2  load_immediate r1, int32 0
     4  load_immediate r2, int32 0
     6  load_immediate r3, int32 1
     8  step
     9  add_int32 r2, r2, r1
    10  round_less_int32 r1, r0 -> 8
    12  return_values r2, 1
    13  load_immediate r2, int32 0
    15  jump -> 12
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 10
     2  call 0 sum, r0, 1 in, 1 out
     4  return_values r0, 1
)text"},
    {"a swap in a loop",
     "swap :: function(first int, second int, times int) (int, int) {\n    a := first\n    b := second\n    for _index in 0 ..< times {\n"
     "        a, b = b, a\n    }\n    return a, b\n}\n\nmain :: function() (int, int) {\n    return swap(1, 2, 5)\n}\n",
     R"text(text form 0: scalar, int32
callable main: forms 0, 0
callable swap: forms 0, 0, 0, 0, 0
function 0 swap (int32, int32, int32) -> (int32, int32), frame 6
     0  branch_less_equal_signed_short r2, 0 -> 13
     2  move r3, r1
     3  move r1, r0
     4  load_immediate r0, int32 0
     6  load_immediate r4, int32 1
     8  step
     9  wrapping_add_int32 r0, r0, r4
    10  branch_less_signed r0, r2 -> 14
    12  move r0, r3
    13  return_values r0, 2
    14  move r5, r3
    15  move r3, r1
    16  move r1, r5
    17  jump -> 8
function 1 main () -> (int32, int32), frame 3
     0  load_immediate r0, int32 1
     2  load_immediate r1, int32 2
     4  load_immediate r2, int32 5
     6  call 0 swap, r0, 3 in, 2 out
     8  return_values r0, 2
)text",
     R"text(text form 0: scalar, int32
callable main: forms 0, 0
callable swap: forms 0, 0, 0, 0, 0
function 0 swap (int32, int32, int32) -> (int32, int32), frame 6
     0  branch_less_equal_signed_short r2, 0 -> 13
     2  move r3, r1
     3  move r1, r0
     4  load_immediate r0, int32 0
     6  load_immediate r4, int32 1
     8  step
     9  wrapping_add_int32 r0, r0, r4
    10  branch_less_signed r0, r2 -> 14
    12  move r0, r3
    13  return_values r0, 2
    14  move r5, r3
    15  move r3, r1
    16  move r1, r5
    17  jump -> 8
function 1 main () -> (int32, int32), frame 3
     0  load_immediate r0, int32 1
     2  load_immediate r1, int32 2
     4  load_immediate r2, int32 5
     6  call 0 swap, r0, 3 in, 2 out
     8  return_values r0, 2
)text"},
    {"a defer chain",
     "find :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        defer { total += 100 }\n        if index == 3 {\n"
     "            return index + total\n        }\n        if index == 1 {\n            continue\n        }\n        total += index\n    }\n    return total\n}\n\n"
     "main :: function() int {\n    return find(10)\n}\n",
     R"text(text form 0: scalar, int32
callable find: forms 0, 0
callable main: forms 0
function 0 find (int32) -> (int32), frame 6
  table 0: from 0, default 0, entries 0 5
     0  branch_less_equal_signed_short r0, 0 -> 42
     2  load_immediate r1, int32 0
     4  load_immediate r2, uint32 0
     6  load_immediate r3, int32 0
     8  load_immediate r4, int32 0
    10  load_immediate r5, int32 1
    12  step
    13  branch_not_equal_signed_short r1, 3 -> 21
    15  add_int32 r2, r1, r4
    16  move r3, r2
    17  load_immediate r2, uint32 1
    19  jump -> 31
    21  branch_not_equal_signed_short r1, 1 -> 27
    23  load_immediate r2, uint32 3
    25  jump -> 31
    27  add_int32 r2, r4, r1
    28  move r4, r2
    29  load_immediate r2, uint32 0
    31  add_immediate_int32 r4, r4, 100
    33  jump_table r2, table 0
    35  wrapping_add_int32 r1, r1, r5
    36  branch_less_signed r1, r0 -> 12
    38  jump -> 41
    40  return_values r3, 1
    41  return_values r4, 1
    42  load_immediate r2, uint32 0
    44  load_immediate r3, int32 0
    46  load_immediate r4, int32 0
    48  jump -> 41
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 10
     2  call 0 find, r0, 1 in, 1 out
     4  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable find: forms 0, 0
callable main: forms 0
function 0 find (int32) -> (int32), frame 6
  table 0: from 0, default 0, entries 0 4
     0  branch_less_equal_signed_short r0, 0 -> 37
     2  load_immediate r1, int32 0
     4  load_immediate r2, int32 0
     6  load_immediate r3, int32 0
     8  load_immediate r4, int32 1
    10  step
    11  branch_not_equal_signed_short r1, 3 -> 18
    13  add_int32 r2, r1, r3
    14  load_immediate r5, uint32 1
    16  jump -> 27
    18  branch_not_equal_signed_short r1, 1 -> 24
    20  load_immediate r5, uint32 3
    22  jump -> 27
    24  add_int32 r3, r3, r1
    25  load_immediate r5, uint32 0
    27  add_immediate_int32 r3, r3, 100
    29  jump_table r5, table 0
    31  round_less_int32 r1, r0 -> 10
    33  jump -> 36
    35  return_values r2, 1
    36  return_values r3, 1
    37  load_immediate r3, int32 0
    39  jump -> 36
function 1 main () -> (int32), frame 1
     0  load_immediate r0, int32 10
     2  call 0 find, r0, 1 in, 1 out
     4  return_values r0, 1
)text"},
    {"calls and write-backs",
     "pair :: function(value int, &mutable total int) (int, int) {\n    total += value\n    return value * 2, value + 1\n}\n\n"
     "main :: function() (int, int, int) {\n    total := 1\n    doubled, next := pair(20, &mutable total)\n    return next, doubled, total\n}\n",
     R"text(text form 0: scalar, int32
callable main: forms 0, 0, 0
callable pair: forms 0, 0, 0, 0
function 0 pair (int32, &mutable int32) -> (int32, int32, int32), 1 written back, frame 4
     0  add_int32 r1, r1, r0
     1  load_immediate r2, int32 2
     3  multiply_int32 r2, r0, r2
     4  add_immediate_int32 r0, r0, 1
     6  move r3, r2
     7  move r2, r1
     8  move r1, r0
     9  move r0, r3
    10  return_values r0, 3
function 1 main () -> (int32, int32, int32), frame 4
     0  load_immediate r0, int32 20
     2  load_immediate r1, int32 1
     4  call 0 pair, r0, 2 in, 3 out
     6  move r3, r1
     7  move r1, r0
     8  move r0, r3
     9  return_values r0, 3
)text",
     R"text(text form 0: scalar, int32
callable main: forms 0, 0, 0
callable pair: forms 0, 0, 0, 0
function 0 pair (int32, &mutable int32) -> (int32, int32, int32), 1 written back, frame 4
     0  add_int32 r1, r1, r0
     1  load_immediate r2, int32 2
     3  multiply_int32 r2, r0, r2
     4  add_immediate_int32 r0, r0, 1
     6  move r3, r2
     7  move r2, r1
     8  move r1, r0
     9  move r0, r3
    10  return_values r0, 3
function 1 main () -> (int32, int32, int32), frame 4
     0  load_immediate r0, int32 20
     2  load_immediate r1, int32 1
     4  call 0 pair, r0, 2 in, 3 out
     6  move r3, r1
     7  move r1, r0
     8  move r0, r3
     9  return_values r0, 3
)text"},
    {"calls' windows",
     "subtract :: function(a int, b int) int {\n    return a - b\n}\n\nflip :: function(x int, y int) int {\n    return subtract(y, x)\n}\n\n"
     "fib :: function(n int) int {\n    if n < 2 {\n        return n\n    }\n    return fib(n - 1) + fib(n - 2)\n}\n\nmain :: function() int {\n    return flip(fib(10), 3)\n}\n",
     R"text(text form 0: scalar, int32
callable fib: forms 0, 0
callable flip: forms 0, 0, 0
callable main: forms 0
callable subtract: forms 0, 0, 0
function 0 subtract (int32, int32) -> (int32), frame 2
     0  subtract_int32 r0, r0, r1
     1  return_values r0, 1
function 1 flip (int32, int32) -> (int32), frame 3
     0  move r2, r1
     1  move r1, r0
     2  move r0, r2
     3  call 0 subtract, r0, 2 in, 1 out
     5  return_values r0, 1
function 2 fib (int32) -> (int32), frame 3
     0  branch_greater_equal_signed_short r0, 2 -> 3
     2  return_values r0, 1
     3  subtract_immediate_int32 r1, r0, 1
     5  call 2 fib, r1, 1 in, 1 out
     7  subtract_immediate_int32 r0, r0, 2
     9  move r2, r0
    10  call 2 fib, r2, 1 in, 1 out
    12  add_int32 r0, r1, r2
    13  return_values r0, 1
function 3 main () -> (int32), frame 2
     0  load_immediate r0, int32 10
     2  call 2 fib, r0, 1 in, 1 out
     4  load_immediate r1, int32 3
     6  call 1 flip, r0, 2 in, 1 out
     8  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable fib: forms 0, 0
callable flip: forms 0, 0, 0
callable main: forms 0
callable subtract: forms 0, 0, 0
function 0 subtract (int32, int32) -> (int32), frame 2
     0  subtract_int32 r0, r0, r1
     1  return_values r0, 1
function 1 flip (int32, int32) -> (int32), frame 3
     0  move r2, r1
     1  move r1, r0
     2  move r0, r2
     3  call 0 subtract, r0, 2 in, 1 out
     5  return_values r0, 1
function 2 fib (int32) -> (int32), frame 3
     0  branch_greater_equal_signed_short r0, 2 -> 3
     2  return_values r0, 1
     3  subtract_immediate_int32 r1, r0, 1
     5  call 2 fib, r1, 1 in, 1 out
     7  subtract_immediate_int32 r0, r0, 2
     9  move r2, r0
    10  call 2 fib, r2, 1 in, 1 out
    12  add_int32 r0, r1, r2
    13  return_values r0, 1
function 3 main () -> (int32), frame 2
     0  load_immediate r0, int32 10
     2  call 2 fib, r0, 1 in, 1 out
     4  load_immediate r1, int32 3
     6  call 1 flip, r0, 2 in, 1 out
     8  return_values r0, 1
)text"},
    {"conversions",
     "convert :: function(a int, f float) (int64, int8, uint8, int8, uint32) {\n"
     "    return int64(a), int8(a), wrapping_convert[uint8](a), saturating_convert[int8](f), bit_cast[uint32](f)\n}\n\n"
     "main :: function() (int64, int8, uint8, int8, uint32) {\n    return convert(100, 2.5)\n}\n",
     R"text(text form 0: scalar, int32
text form 1: scalar, float32
text form 2: scalar, int64
text form 3: scalar, int8
text form 4: scalar, uint8
text form 5: scalar, uint32
callable convert: forms 0, 1, 2, 3, 4, 3, 5
callable main: forms 2, 3, 4, 3, 5
function 0 convert (int32, float32) -> (int64, int8, uint8, int8, uint32), frame 6
     0  move r2, r0
     1  convert_checked_signed_to_int8 r3, r0
     2  wrap_to_uint8 r0, r0
     3  saturating_float32_to_int8 r4, r1
     4  bit_cast_float32_to_uint32 r1, r1
     5  move r5, r2
     6  move r2, r0
     7  move r0, r5
     8  move r5, r4
     9  move r4, r1
    10  move r1, r3
    11  move r3, r5
    12  return_values r0, 5
function 1 main () -> (int64, int8, uint8, int8, uint32), frame 5
     0  load_immediate r0, int32 100
     2  load_immediate r1, float32 2.5
     4  call 0 convert, r0, 2 in, 5 out
     6  return_values r0, 5
)text",
     R"text(text form 0: scalar, int32
text form 1: scalar, float32
text form 2: scalar, int64
text form 3: scalar, int8
text form 4: scalar, uint8
text form 5: scalar, uint32
callable convert: forms 0, 1, 2, 3, 4, 3, 5
callable main: forms 2, 3, 4, 3, 5
function 0 convert (int32, float32) -> (int64, int8, uint8, int8, uint32), frame 6
     0  move r2, r0
     1  convert_checked_signed_to_int8 r3, r0
     2  wrap_to_uint8 r0, r0
     3  saturating_float32_to_int8 r4, r1
     4  bit_cast_float32_to_uint32 r1, r1
     5  move r5, r2
     6  move r2, r0
     7  move r0, r5
     8  move r5, r4
     9  move r4, r1
    10  move r1, r3
    11  move r3, r5
    12  return_values r0, 5
function 1 main () -> (int64, int8, uint8, int8, uint32), frame 5
     0  load_immediate r0, int32 100
     2  load_immediate r1, float32 2.5
     4  call 0 convert, r0, 2 in, 5 out
     6  return_values r0, 5
)text"},
    {"traps",
     "divide :: function(a int, b int) int {\n    assert(b != 0)\n    return a / b\n}\n\nmain :: function() int {\n    return divide(9, 3)\n}\n",
     R"text(text form 0: scalar, int32
callable divide: forms 0, 0, 0
callable main: forms 0
function 0 divide (int32, int32) -> (int32), frame 2
     0  branch_equal_signed_short r1, 0 -> 4
     2  divide_int32 r0, r0, r1
     3  return_values r0, 1
     4  trap assertion_failed
function 1 main () -> (int32), frame 2
     0  load_immediate r0, int32 9
     2  load_immediate r1, int32 3
     4  call 0 divide, r0, 2 in, 1 out
     6  return_values r0, 1
)text",
     R"text(text form 0: scalar, int32
callable divide: forms 0, 0, 0
callable main: forms 0
function 0 divide (int32, int32) -> (int32), frame 2
     0  branch_equal_signed_short r1, 0 -> 4
     2  divide_int32 r0, r0, r1
     3  return_values r0, 1
     4  trap assertion_failed
function 1 main () -> (int32), frame 2
     0  load_immediate r0, int32 9
     2  load_immediate r1, int32 3
     4  call 0 divide, r0, 2 in, 1 out
     6  return_values r0, 1
)text"},
};

void codegen_emits_the_goldens(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(GOLDENS); index++)
    {
        PYCO_SCRIPT_CHECK(context, disassembles_as(context, GOLDENS[index].text, false, GOLDENS[index].o0, GOLDENS[index].name));
        PYCO_SCRIPT_CHECK(context, disassembles_as(context, GOLDENS[index].text, true, GOLDENS[index].optimized, GOLDENS[index].name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, GOLDENS[index].text, GOLDENS[index].name));
    }
}

static bool _contains(core::string_view_t text, core::string_view_t part)
{
    for (uint32_t at = 0; at + part.length <= text.length; at++)
    {
        if (core::equal(core::slice(text, at, at + part.length), part))
        {
            return true;
        }
    }
    return false;
}

void a_host_finds_only_the_root_modules_functions(test::context_t *context)
{
    // AQ8, after 20's entry points: a host finds a module-level function of the root module by its name, and no other.
    // The root, `alpha` and `physics.queries` each have a private `helper`, so `find("helper")` gives the root's; the
    // libraries' functions, exported or not, are found neither by their names nor by their qualified ones, which the
    // disassembly shows them under. AQ10: at O0 and optimized alike, since a pass keeps all that a function is.
    static const ir_file_t FILES[] = {
        {"main.pyco", "import alpha\nimport physics.queries\n\nhelper :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return helper() + alpha.twice() + queries.raycast()\n}\n"},
        {"alpha.pyco", "helper :: function() int {\n    return 2\n}\n\nexport twice :: function() int {\n    return helper() * 2\n}\n"},
        {"physics/queries.pyco", "helper :: function() int {\n    return 3\n}\n\nexport raycast :: function() int {\n    return helper() * 3\n}\n"},
    };
    for (uint32_t level = 0; level < 2; level++)
    {
        const char *at = level == 0 ? "at O0" : "optimized";
        built_program_t built = {};
        build_program(context->allocator, FILES, PYCO_SCRIPT_COUNT_OF(FILES), true, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && (level == 0 || optimize_program(&built)));
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_CHECK(context, bytecode_runs_alike(context, &built, {.recursion_limit = 64, .step_budget = 10000}, &difference));
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &difference) == codegen::generated_t::generated);
        uint32_t found = UINT32_MAX;
        bool helper = bytecode::find(bytecode::program(&program), core::text("helper"), &found) && built.ir.functions.data[found].callable && core::equal(bytecode::function(bytecode::program(&program), found).name, core::text("helper"));
        bool main = bytecode::find(bytecode::program(&program), core::text("main"), &found) && static_cast<int32_t>(found) == built.ir.entry;
        if (!helper || !main)
        {
            printf("%s: `helper` %s, `main` %s\n", at, helper ? "found" : "not found", main ? "found" : "not found");
        }
        PYCO_SCRIPT_CHECK(context, helper && main);
        static const char *const HIDDEN[] = {"twice", "raycast", "alpha.twice", "alpha.helper", "physics.queries.raycast", "physics.queries.helper"};
        for (const char *hidden : HIDDEN)
        {
            PYCO_SCRIPT_CHECK(context, !bytecode::find(bytecode::program(&program), core::text(hidden), &found));
        }
        // Every library function has its qualified name, and the disassembly writes it.
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, bytecode::disassemble(bytecode::program(&program), nullptr, &shown));
        core::string_builder_t written = {.bytes = {.allocator = context->allocator}};
        static const char *const QUALIFIED[] = {"alpha.helper", "alpha.twice", "physics.queries.helper", "physics.queries.raycast"};
        for (const char *qualified : QUALIFIED)
        {
            bool named = false;
            for (uint32_t index = 0; index < bytecode::function_count(bytecode::program(&program)) && !named; index++)
            {
                named = core::equal(bytecode::function(bytecode::program(&program), index).name, core::text(qualified));
            }
            core::clear(&written);
            PYCO_SCRIPT_REQUIRE(context, core::append(&written, core::text(" ")) && core::append(&written, core::text(qualified)) && core::append(&written, core::text(" (")));
            if (!named || !_contains(core::view(&shown), core::view(&written)))
            {
                printf("%s: `%s` is no function's name in the disassembly:\n%.*s", at, qualified, static_cast<int>(shown.bytes.count), shown.bytes.data);
                named = false;
            }
            PYCO_SCRIPT_CHECK(context, named);
        }
        core::destroy(&written.bytes);
        core::destroy(&shown.bytes);
        bytecode::destroy(&program);
        core::destroy(&difference.bytes);
        destroy(&built);
    }
}
