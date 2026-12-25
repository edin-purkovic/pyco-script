// tests/codegen/generic_tests.cpp - generics run (14, plans/006-abstraction 03): instances built from their tables as
// functions of their own (R3, R11), each constraint's operations at the types it admits, an interface constraint's
// calls direct (X7) and an interface type as the argument (U2), what is left to run in an instance (R3's quiet fold,
// R16's unsigned `-`), generic types and their methods (R8), each value held on the IR interpreter and then run alike
// on every engine; and an instance compiled to the instructions of its twin written by hand (X7, R10).

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// `text` built, and its entry run on the IR interpreter: its one result `expected`, or its trap `trap` when that is not
// none; then run alike at O0 and optimized on every engine.
static bool _runs_to(test::context_t *context, const char *text, int32_t expected, ir::trap_t trap, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    bool held = built.built;
    if (!held)
    {
        printf("%s: not built (compiled %d)\n", name, built.compiled ? 1 : 0);
    }
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 100000};
    bool ran = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran;
    held = ran && outcome.trap == trap && (trap != ir::trap_t::none || (outcome.results.count == 1 && static_cast<int32_t>(outcome.results.data[0]) == expected));
    if (!held && built.built)
    {
        printf("%s: trap %u, %u results, the first %lld; expected trap %u, value %d\n", name, static_cast<uint32_t>(outcome.trap), outcome.results.count,
               outcome.results.count > 0 ? static_cast<long long>(static_cast<int32_t>(outcome.results.data[0])) : 0LL, static_cast<uint32_t>(trap), expected);
    }
    interpreter::destroy(&outcome);
    destroy(&built);
    return held && runs_alike(context, text, name);
}

void generic_functions_run_alike(test::context_t *context)
{
    struct program_t
    {
        const char *name;
        const char *text;
        int32_t value;
    };
    static const program_t PROGRAMS[] = {
        {"ordered at int and string", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\n"
                                      "main :: function() int {\n    return largest(3, 7) + largest(\"ab\", \"b\").length() * 100 + int(largest[int64](1, 2)) * 1000\n}\n",
         2107},
        {"numeric at int8 and float", "sum :: function[T: numeric](first T, second T) T {\n    return first + second\n}\n\n"
                                      "main :: function() int {\n    return int(sum(int8(3), int8(4))) + int(sum(1.5, 2.5)) * 10\n}\n",
         47},
        {"comparable over a []T", "has :: function[T: comparable](items []T, wanted T) bool {\n    for item in items {\n        if item == wanted {\n            return true\n        }\n    }\n    return false\n}\n\n"
                                  "main :: function() int {\n    return (if has([1, 2, 3], 2) then 1 else 0) + (if has([\"a\"], \"b\") then 10 else 0)\n}\n",
         1},
        {"defaulted", "fresh :: function[T: defaulted]() T {\n    return T{}\n}\n\nmain :: function() int {\n    return fresh[int]() + fresh[string]().length() + 5\n}\n", 5},
        {"hashable keys", "distinct_count :: function[T: hashable](values []T) int {\n    seen := [T: bool]{}\n    for value in values {\n        seen[value] = true\n    }\n    return seen.length()\n}\n\n"
                          "main :: function() int {\n    return distinct_count([3, 1, 3, 2]) + distinct_count([\"a\", \"a\"]) * 10\n}\n",
         13},
        {"printable", "show :: function[T: printable](value T) string {\n    return \"<{value}>\"\n}\n\nmain :: function() int {\n    return show(42).length() + show(\"ab\").length() * 10\n}\n", 44},
        {"an interface constraint, and an interface type as the argument (U2)",
         "shape :: interface {\n    area :: function() int,\n}\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\n"
         "total :: function[T: shape](items []T) int {\n    sum := 0\n    for item in items {\n        sum += item.area()\n    }\n    return sum\n}\n\n"
         "main :: function() int {\n    return total([square { .side = 2 }, square { .side = 3 }]) * 10 + total([shape(square { .side = 1 })])\n}\n",
         131},
        {"a generic calling a generic", "smaller :: function[T: ordered](first T, second T) T {\n    return if first < second then first else second\n}\n\n"
                                        "least :: function[T: numeric](first T, second T) T {\n    return smaller(first, second)\n}\n\nmain :: function() int {\n    return least(3, 4) + int(least(2.5, 9.0))\n}\n",
         5},
        {"a limit", "most :: function[T: numeric]() T {\n    return T.MAXIMUM\n}\n\nmain :: function() int {\n    return int(most[int8]()) + int(most[uint8]())\n}\n", 382},
        {"an instance as a function value (R17)", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\n"
                                                  "apply :: function(pick function(int, int) int, first int, second int) int {\n    return pick(first, second)\n}\n\n"
                                                  "main :: function() int {\n    return apply(largest[int], 3, 7) + apply(largest[int], 9, 2) * 10\n}\n",
         97},
        {"unsigned minus at 0 (R16)", "negate :: function[T: numeric](value T) T {\n    return -value\n}\n\nmain :: function() int {\n    return int(negate(uint8(0))) + 9\n}\n", 9},
        {"float minus at 0.0 keeps -0.0 (R16)", "negate :: function[T: numeric](value T) T {\n    return -value\n}\n\nmain :: function() int {\n    return int(bit_cast[uint32](negate(float(0.0))) >> 31)\n}\n", 1},
        {"an inline function binds (AQ449)", "apply :: function[T, U](value T, change function(T) U) U {\n    return change(value)\n}\n\n"
                                             "main :: function() int {\n    return apply(7, function(value int) string {\n        return \"{value}{value}\"\n    }).length()\n}\n",
         2},
        {"a []T printable by T's (AQ450)", "show :: function[U: printable](value U) string {\n    return \"{value}\"\n}\n\nall :: function[T: printable](values []T) string {\n    return show(values)\n}\n\n"
                                           "main :: function() int {\n    return if all([1, 2]) == \"[1, 2]\" then 1 else 0\n}\n",
         1},
        {"an inline function given to a built-in in a generic (AQ458)",
         "arranged :: function[T](values []T) []T {\n    copy := values\n    copy.sort_by(function(_item T) int {\n        return 0\n    })\n    return copy\n}\n\n"
         "main :: function() int {\n    return arranged([1, 3, 2])[1] * 10 + arranged([\"ab\", \"c\"])[0].length()\n}\n",
         32},
        {"an inline function given to another generic (AQ458)",
         "each :: function[T](values []T, visit function(T) int) int {\n    total := 0\n    for value in values {\n        total += visit(value)\n    }\n    return total\n}\n\n"
         "doubled :: function[T: numeric](values []T, weight int) int {\n    return each(values, function(_item T) int {\n        return weight * 2\n    })\n}\n\n"
         "main :: function() int {\n    return doubled([1.5, 2.5], 3) + doubled([1, 2, 3], 1) * 100\n}\n",
         612},
        {"an inline function returning a T (AQ458)",
         "apply_first :: function[T](values []T, change function(T) T) T {\n    return change(values[0])\n}\n\n"
         "shifted :: function[T: numeric](values []T, step T) T {\n    return apply_first(values, function(item T) T {\n        return item + step\n    })\n}\n\n"
         "main :: function() int {\n    return shifted([1, 2], 5) * 10 + int(shifted([1.5], 1.0) * 2.0)\n}\n",
         65},
        {"a key of an ordered K (AQ457)",
         "arranged :: function[T, K: ordered](values []T, key function(T) K) []T {\n    copy := values\n    copy.sort_by(key)\n    return copy\n}\n\n"
         "main :: function() int {\n    numbers := arranged([3, 1, 2], function(value int) int {\n        return value\n    })\n"
         "    words := arranged([\"ccc\", \"a\", \"bb\"], function(word string) int {\n        return word.length()\n    })\n"
         "    return (numbers[0] * 100 + numbers[2]) * 10 + words[0].length()\n}\n",
         1031},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, _runs_to(context, PROGRAMS[index].text, PROGRAMS[index].value, ir::trap_t::none, PROGRAMS[index].name));
    }
}

void the_constraint_table_holds_at_every_admitted_type(test::context_t *context)
{
    // AQ460 (R21): every operation the constraint table gives a `T`, run in an instance at the narrowest and widest
    // built-in type of each family it admits (int8, uint8, int64, uint64, float32, float64, a string under `ordered`
    // and `hashable`, a bool under `comparable`) and at a distinct type over each, so a row of the table one of them
    // refuses in code written by hand fails here: each of the 94 instances' checks true. Then R19's constant patterns
    // and R21's shift by a `T` at a distinct integer.
    static const char *const TABLE =
         "small_i8 :: distinct int8\n"
         "small_u8 :: distinct uint8\n"
         "wide_i64 :: distinct int64\n"
         "wide_u64 :: distinct uint64\n"
         "narrow_f :: distinct float32\n"
         "wide_f :: distinct float64\n"
         "label :: distinct string\n"
         "flag :: distinct bool\n"
         "\n"
         "compared :: function[T: comparable](a T, b T) bool {\n"
         "    return a == a && a != b && !(a == b) && [a, b] == [a, b]\n"
         "}\n"
         "\n"
         "arranged :: function[T: ordered](a T, b T) bool {\n"
         "    items := [b, a]\n"
         "    items.sort()\n"
         "    return a < b && a <= b && b > a && b >= a && !(b < a) && items[0] == a\n"
         "}\n"
         "\n"
         "counted :: function[T: numeric](a T, b T) bool {\n"
         "    zero := T(0)\n"
         "    return a + b == T(7) && b - a == T(3) && a * b == T(10) && (a * b) / a == b && -zero == zero && min(a, b) == a && max(a, b) == b && clamp(T(9), a, b) == b && abs(a) == a && T.MAXIMUM > b && T.MINIMUM < a\n"
         "}\n"
         "\n"
         "bits :: function[T: integer](a T, b T) bool {\n"
         "    one := T(1)\n"
         "    picked := match a {\n"
         "        2 => true\n"
         "        0 ..= 1 => false\n"
         "        _ => false\n"
         "    }\n"
         "    return a % b == a && (a & b) == T(0) && (a | b) == T(7) && (a ^ b) == T(7) && ~T(0) != T(0) && (a << 1) == T(4) && (b >> 1) == a && (a << one) == T(4) && picked\n"
         "}\n"
         "\n"
         "keyed :: function[T: hashable](a T, b T) bool {\n"
         "    seen := [T: int]{}\n"
         "    seen[a] = 1\n"
         "    seen[b] = 2\n"
         "    seen[a] = 3\n"
         "    return seen.length() == 2 && seen.contains(a)\n"
         "}\n"
         "\n"
         "fresh :: function[T: defaulted](a T) bool {\n"
         "    held := T{}\n"
         "    return [held, a].length() == 2\n"
         "}\n"
         "\n"
         "shown :: function[T: printable](a T) bool {\n"
         "    return \"{a}\".length() > 0 && \"{[a, a]}\".length() > 2\n"
         "}\n"
         "\n"
         "main :: function() int {\n"
         "    count := 0\n"
         "    count += if compared(int8(2), int8(5)) then 1 else 0\n"
         "    count += if compared(uint8(2), uint8(5)) then 1 else 0\n"
         "    count += if compared(int64(2), int64(5)) then 1 else 0\n"
         "    count += if compared(uint64(2), uint64(5)) then 1 else 0\n"
         "    count += if compared(float32(2), float32(5)) then 1 else 0\n"
         "    count += if compared(float64(2), float64(5)) then 1 else 0\n"
         "    count += if compared(\"a\", \"b\") then 1 else 0\n"
         "    count += if compared(true, false) then 1 else 0\n"
         "    count += if compared(small_i8(2), small_i8(5)) then 1 else 0\n"
         "    count += if compared(small_u8(2), small_u8(5)) then 1 else 0\n"
         "    count += if compared(wide_i64(2), wide_i64(5)) then 1 else 0\n"
         "    count += if compared(wide_u64(2), wide_u64(5)) then 1 else 0\n"
         "    count += if compared(narrow_f(2), narrow_f(5)) then 1 else 0\n"
         "    count += if compared(wide_f(2), wide_f(5)) then 1 else 0\n"
         "    count += if compared(label(\"a\"), label(\"b\")) then 1 else 0\n"
         "    count += if compared(flag(true), flag(false)) then 1 else 0\n"
         "    count += if arranged(int8(2), int8(5)) then 1 else 0\n"
         "    count += if arranged(uint8(2), uint8(5)) then 1 else 0\n"
         "    count += if arranged(int64(2), int64(5)) then 1 else 0\n"
         "    count += if arranged(uint64(2), uint64(5)) then 1 else 0\n"
         "    count += if arranged(float32(2), float32(5)) then 1 else 0\n"
         "    count += if arranged(float64(2), float64(5)) then 1 else 0\n"
         "    count += if arranged(\"a\", \"b\") then 1 else 0\n"
         "    count += if arranged(small_i8(2), small_i8(5)) then 1 else 0\n"
         "    count += if arranged(small_u8(2), small_u8(5)) then 1 else 0\n"
         "    count += if arranged(wide_i64(2), wide_i64(5)) then 1 else 0\n"
         "    count += if arranged(wide_u64(2), wide_u64(5)) then 1 else 0\n"
         "    count += if arranged(narrow_f(2), narrow_f(5)) then 1 else 0\n"
         "    count += if arranged(wide_f(2), wide_f(5)) then 1 else 0\n"
         "    count += if arranged(label(\"a\"), label(\"b\")) then 1 else 0\n"
         "    count += if counted(int8(2), int8(5)) then 1 else 0\n"
         "    count += if counted(uint8(2), uint8(5)) then 1 else 0\n"
         "    count += if counted(int64(2), int64(5)) then 1 else 0\n"
         "    count += if counted(uint64(2), uint64(5)) then 1 else 0\n"
         "    count += if counted(float32(2), float32(5)) then 1 else 0\n"
         "    count += if counted(float64(2), float64(5)) then 1 else 0\n"
         "    count += if counted(small_i8(2), small_i8(5)) then 1 else 0\n"
         "    count += if counted(small_u8(2), small_u8(5)) then 1 else 0\n"
         "    count += if counted(wide_i64(2), wide_i64(5)) then 1 else 0\n"
         "    count += if counted(wide_u64(2), wide_u64(5)) then 1 else 0\n"
         "    count += if counted(narrow_f(2), narrow_f(5)) then 1 else 0\n"
         "    count += if counted(wide_f(2), wide_f(5)) then 1 else 0\n"
         "    count += if bits(int8(2), int8(5)) then 1 else 0\n"
         "    count += if bits(uint8(2), uint8(5)) then 1 else 0\n"
         "    count += if bits(int64(2), int64(5)) then 1 else 0\n"
         "    count += if bits(uint64(2), uint64(5)) then 1 else 0\n"
         "    count += if bits(small_i8(2), small_i8(5)) then 1 else 0\n"
         "    count += if bits(small_u8(2), small_u8(5)) then 1 else 0\n"
         "    count += if bits(wide_i64(2), wide_i64(5)) then 1 else 0\n"
         "    count += if bits(wide_u64(2), wide_u64(5)) then 1 else 0\n"
         "    count += if keyed(int8(2), int8(5)) then 1 else 0\n"
         "    count += if keyed(uint8(2), uint8(5)) then 1 else 0\n"
         "    count += if keyed(int64(2), int64(5)) then 1 else 0\n"
         "    count += if keyed(uint64(2), uint64(5)) then 1 else 0\n"
         "    count += if keyed(\"a\", \"b\") then 1 else 0\n"
         "    count += if keyed(true, false) then 1 else 0\n"
         "    count += if keyed(small_i8(2), small_i8(5)) then 1 else 0\n"
         "    count += if keyed(small_u8(2), small_u8(5)) then 1 else 0\n"
         "    count += if keyed(wide_i64(2), wide_i64(5)) then 1 else 0\n"
         "    count += if keyed(wide_u64(2), wide_u64(5)) then 1 else 0\n"
         "    count += if keyed(label(\"a\"), label(\"b\")) then 1 else 0\n"
         "    count += if keyed(flag(true), flag(false)) then 1 else 0\n"
         "    count += if fresh(int8(2)) then 1 else 0\n"
         "    count += if fresh(uint8(2)) then 1 else 0\n"
         "    count += if fresh(int64(2)) then 1 else 0\n"
         "    count += if fresh(uint64(2)) then 1 else 0\n"
         "    count += if fresh(float32(2)) then 1 else 0\n"
         "    count += if fresh(float64(2)) then 1 else 0\n"
         "    count += if fresh(\"a\") then 1 else 0\n"
         "    count += if fresh(true) then 1 else 0\n"
         "    count += if fresh(small_i8(2)) then 1 else 0\n"
         "    count += if fresh(small_u8(2)) then 1 else 0\n"
         "    count += if fresh(wide_i64(2)) then 1 else 0\n"
         "    count += if fresh(wide_u64(2)) then 1 else 0\n"
         "    count += if fresh(narrow_f(2)) then 1 else 0\n"
         "    count += if fresh(wide_f(2)) then 1 else 0\n"
         "    count += if fresh(label(\"a\")) then 1 else 0\n"
         "    count += if fresh(flag(true)) then 1 else 0\n"
         "    count += if shown(int8(2)) then 1 else 0\n"
         "    count += if shown(uint8(2)) then 1 else 0\n"
         "    count += if shown(int64(2)) then 1 else 0\n"
         "    count += if shown(uint64(2)) then 1 else 0\n"
         "    count += if shown(float32(2)) then 1 else 0\n"
         "    count += if shown(float64(2)) then 1 else 0\n"
         "    count += if shown(\"a\") then 1 else 0\n"
         "    count += if shown(true) then 1 else 0\n"
         "    count += if shown(small_i8(2)) then 1 else 0\n"
         "    count += if shown(small_u8(2)) then 1 else 0\n"
         "    count += if shown(wide_i64(2)) then 1 else 0\n"
         "    count += if shown(wide_u64(2)) then 1 else 0\n"
         "    count += if shown(narrow_f(2)) then 1 else 0\n"
         "    count += if shown(wide_f(2)) then 1 else 0\n"
         "    count += if shown(label(\"a\")) then 1 else 0\n"
         "    count += if shown(flag(true)) then 1 else 0\n"
         "    return count\n"
         "}\n";
    PYCO_SCRIPT_CHECK(context, _runs_to(context, TABLE, 94, ir::trap_t::none, "the table at every admitted type"));
    const char *const PICKED = "picked :: function[T: integer](value T) int {\n    return match value {\n        0 => 10\n        1 ..= 5 => 20\n        _ => 30\n    }\n}\n\n"
                               "meters :: distinct int\n\nmain :: function() int {\n    return picked(int8(0)) + picked(uint64(3)) * 10 + picked(int64(-4)) + picked(meters(1)) * 100\n}\n";
    PYCO_SCRIPT_CHECK(context, _runs_to(context, PICKED, 2240, ir::trap_t::none, "constant patterns at four types"));
    const char *const MOVED = "meters :: distinct int\n\nmoved :: function[T: integer](value T, count T) T {\n    return value << count\n}\n\n"
                              "main :: function() int {\n    return int(moved(meters(1), meters(2))) + int(moved(uint8(3), uint8(1))) * 10\n}\n";
    PYCO_SCRIPT_CHECK(context, _runs_to(context, MOVED, 64, ir::trap_t::none, "a shift by a count of its own type"));
}

void what_an_instance_leaves_to_run_traps(test::context_t *context)
{
    // R3: a fold that would report in the code written for the type is left to run in the instance, and traps; R16: an
    // unsigned type's `-x` is `0 - x`, a trap for any x but 0; a signed type's smallest value has no negation.
    struct program_t
    {
        const char *name;
        const char *text;
    };
    static const program_t PROGRAMS[] = {
        {"T.MAXIMUM + 1 at int8", "over :: function[T: numeric]() T {\n    return T.MAXIMUM + 1\n}\n\nmain :: function() int {\n    return int(over[int8]())\n}\n"},
        {"unsigned minus at 1", "negate :: function[T: numeric](value T) T {\n    return -value\n}\n\nmain :: function() int {\n    return int(negate(uint8(1)))\n}\n"},
        {"minus at int8's smallest", "negate :: function[T: numeric](value T) T {\n    return -value\n}\n\nmain :: function() int {\n    return int(negate(int8(-128)))\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, _runs_to(context, PROGRAMS[index].text, 0, ir::trap_t::integer_overflow, PROGRAMS[index].name));
    }
}

void generic_types_run_alike(test::context_t *context)
{
    struct program_t
    {
        const char *name;
        const char *text;
        int32_t value;
    };
    static const program_t PROGRAMS[] = {
        {"a stack at two types", "stack[T] :: struct { items []T }\n\nstack[T].push :: mutable function(item T) {\n    this.items.push(item)\n}\n\n"
                                 "stack[T].pop :: mutable function() T {\n    return this.items.pop()\n}\n\n"
                                 "main :: function() int {\n    numbers := stack[int]{}\n    numbers.push(4)\n    numbers.push(9)\n    words := stack[string]{}\n    words.push(\"ab\")\n"
                                 "    return numbers.pop() * 100 + numbers.items.length() * 10 + words.pop().length()\n}\n",
         912},
        {"a generic enum matched", "outcome[T] :: enum { done(value T), failed(reason string) }\n\n"
                                   "unwrap_or :: function[T](result outcome[T], fallback T) T {\n    match result {\n        .done(value) => return value\n        .failed(_) => return fallback\n    }\n}\n\n"
                                   "main :: function() int {\n    return unwrap_or(outcome[int].done(7), 1) * 10 + unwrap_or(outcome[int].failed(\"x\"), 2)\n}\n",
         72},
        {"a tree through an array", "tree[T] :: struct { value T, children []tree[T] }\n\n"
                                    "total :: function[T: numeric](&node tree[T]) T {\n    sum := node.value\n    for child in node.children {\n        sum += total(child)\n    }\n    return sum\n}\n\n"
                                    "main :: function() int {\n    leaf := tree[int]{ .value = 2 }\n    root := tree[int]{ .value = 5, .children = [leaf, leaf] }\n    return total(root)\n}\n",
         9},
        {"an instance a struct holds, with defaults", "box[T] :: struct { value T, tag int = 2 }\n\nholder :: struct { b box[point], count int }\n\npoint :: struct { x int = 1 }\n\n"
                                                     "main :: function() int {\n    held := holder{}\n    held.b.value.x += 4\n    return held.b.value.x * 10 + held.b.tag\n}\n",
         52},
        // Its cases valued by nothing's need: a pattern alone names two of them (AQ540, `_instances_defaulted`).
        {"an enum's instance only named, matched", "level[T] :: enum { low = 3, middle = 5, high = 9 }\n\nrank :: function(given level[int]) int {\n    return match given {\n        .low => 1\n        .middle => 2\n        .high => 3\n    }\n}\n\n"
                                                   "main :: function() int {\n    return rank(level[int].low) * 10 + rank(level[int]{})\n}\n",
         11},
        {"instances of instances", "pair[T] :: struct { first T, second T }\n\npair[T].swapped :: function() pair[T] {\n    return pair[T]{ .first = this.second, .second = this.first }\n}\n\n"
                                   "main :: function() int {\n    inner := pair[int]{ .first = 1, .second = 2 }\n    outer := pair[pair[int]]{ .first = inner, .second = inner.swapped() }\n"
                                   "    turned := outer.swapped()\n    return turned.first.first * 10 + turned.second.second\n}\n",
         22},
        {"optional[T] and an instance's text", "box[T] :: struct { value T }\n\nlast_of :: function(values []int) optional[int] {\n    return values.last()\n}\n\n"
                                               "main :: function() int {\n    text := \"{box[int]{ .value = 3 }}\"\n    return (last_of([1, 2]) ?? 0) * 100 + text.length()\n}\n",
         223}, // `box[int] { .value = 3 }`
        // AQ467: instances converted to an interface at R19's places, an argument, an assignment, a return and an
        // element, a mutable member among the members, two instances of one generic two tables, an enum's instance
        // among them; a member whose method's signature names the type's parameter; and a conversion in a generic's
        // body, which its instances make.
        {"instances converted to an interface",
         "sized :: interface {\n    size :: function() int,\n    grow :: mutable function(step int) int,\n}\n\nstack[T] :: struct { items []T, extra int }\n\n"
         "stack[T].size :: function() int {\n    return this.items.length() + this.extra\n}\n\nstack[T].grow :: mutable function(step int) int {\n    this.extra += step\n    return this.extra\n}\n\n"
         "outcome[T] :: enum { done(value T), failed(reason string) }\n\noutcome[T].size :: function() int {\n    return match this {\n        .done(_) => 1\n        .failed(reason) => reason.length()\n    }\n}\n\n"
         "outcome[T].grow :: mutable function(step int) int {\n    return step\n}\n\nmeasure :: function(item sized) int {\n    return item.size()\n}\n\n"
         "made :: function(count int) sized {\n    return stack[string]{ .extra = count }\n}\n\n"
         "main :: function() int {\n    numbers := stack[int]{}\n    numbers.items.push(1)\n    words := stack[string]{ .items = [\"a\", \"b\"] }\n    held := sized(numbers)\n    held = words\n"
         "    items := [sized(numbers), sized(words), sized(outcome[int].failed(\"xyz\")), made(4)]\n    total := 0\n    for item in items {\n        total += item.size()\n    }\n"
         "    kept := items[0]\n    total += kept.grow(10) * 100\n    return measure(numbers) * 10000 + measure(outcome[string].done(\"q\")) * 1000 + held.size() + total\n}\n",
         12012},
        {"a member's method naming the parameter", "valued :: interface {\n    value :: function() int,\n}\n\nbox[T] :: struct { held T }\n\nbox[T].value :: function() T {\n    return this.held\n}\n\n"
                                                   "main :: function() int {\n    one := valued(box[int]{ .held = 7 })\n    return one.value()\n}\n",
         7},
        {"a conversion in a generic's body", "sized :: interface {\n    size :: function() int,\n}\n\nstack[T] :: struct { items []T }\n\nstack[T].size :: function() int {\n    return this.items.length()\n}\n\n"
                                             "measure :: function(item sized) int {\n    return item.size()\n}\n\ncount_of :: function[T](held stack[T]) int {\n    return measure(held)\n}\n\n"
                                             "main :: function() int {\n    return count_of(stack[int]{ .items = [1, 2] }) * 10 + count_of(stack[string]{})\n}\n",
         20},
        {"== of instances", "box[T] :: struct { value T, tag int }\n\nsame :: function[T: comparable](first box[T], second box[T]) bool {\n    return first == second\n}\n\n"
                            "main :: function() int {\n    one := box[string]{ .value = \"a\", .tag = 1 }\n    two := box[string]{ .value = \"a\", .tag = 2 }\n"
                            "    return (if same(one, one) then 1 else 0) + (if same(one, two) then 10 else 0)\n}\n",
         1},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, _runs_to(context, PROGRAMS[index].text, PROGRAMS[index].value, ir::trap_t::none, PROGRAMS[index].name));
    }
}

void an_instance_compiles_as_its_twin(test::context_t *context)
{
    // X7, R10 (the reading's Q10): one program holding, for each kind of constraint and for a generic struct with
    // methods, a generic and its twin written by hand for its arguments, both called; each instance's bytecode is its
    // twin's, at O0 and optimized (R3: it folds what its twin folds), in kernel_code.py's normal form, an instance's
    // name its twin's. Run alike too, so equal code is held to equal results.
    static const char TEXT[] =
        "weighted :: interface {\n    weight :: function() int,\n}\n\nscore :: struct { points int }\n\nscore.weight :: function() int {\n    return this.points * 2\n}\n\n"
        "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\n"
        "largest_int :: function(first int, second int) int {\n    return if first > second then first else second\n}\n\n"
        "largest_string :: function(first string, second string) string {\n    return if first > second then first else second\n}\n\n"
        "sum :: function[T: numeric](first T, second T) T {\n    return first + second * T(2)\n}\n\n"
        "sum_int8 :: function(first int8, second int8) int8 {\n    return first + second * int8(2)\n}\n\n"
        "sum_float :: function(first float, second float) float {\n    return first + second * float(2)\n}\n\n"
        "count_of :: function[T: hashable](&values []T) int {\n    seen := [T: bool]{}\n    for value in values {\n        seen[value] = true\n    }\n    return seen.length()\n}\n\n"
        "count_of_int :: function(&values []int) int {\n    seen := [int: bool]{}\n    for value in values {\n        seen[value] = true\n    }\n    return seen.length()\n}\n\n"
        "has :: function[T: comparable](&values []T, wanted T) bool {\n    for value in values {\n        if value == wanted {\n            return true\n        }\n    }\n    return false\n}\n\n"
        "has_string :: function(&values []string, wanted string) bool {\n    for value in values {\n        if value == wanted {\n            return true\n        }\n    }\n    return false\n}\n\n"
        "fresh :: function[T: defaulted]() T {\n    return T{}\n}\n\n"
        "fresh_int :: function() int {\n    return int{}\n}\n\n"
        "show :: function[T: printable](value T) string {\n    return \"<{value}>\"\n}\n\n"
        "show_int :: function(value int) string {\n    return \"<{value}>\"\n}\n\n"
        "total_weight :: function[T: weighted](&items []T) int {\n    total := 0\n    for item in items {\n        total += item.weight()\n    }\n    return total\n}\n\n"
        "total_weight_score :: function(&items []score) int {\n    total := 0\n    for item in items {\n        total += item.weight()\n    }\n    return total\n}\n\n"
        "stack[T] :: struct { items []T }\n\nstack[T].push :: mutable function(item T) {\n    this.items.push(item)\n}\n\nstack[T].pop :: mutable function() T {\n    return this.items.pop()\n}\n\n"
        "int_stack :: struct { items []int }\n\nint_stack.push :: mutable function(item int) {\n    this.items.push(item)\n}\n\nint_stack.pop :: mutable function() int {\n    return this.items.pop()\n}\n\n"
        "main :: function() int {\n"
        "    total := largest(3, 7) + largest_int(3, 7) + largest(\"ab\", \"b\").length() + largest_string(\"ab\", \"b\").length()\n"
        "    total += int(sum(int8(3), int8(4))) + int(sum_int8(int8(3), int8(4))) + int(sum(1.5, 2.5)) + int(sum_float(1.5, 2.5))\n"
        "    numbers := [3, 1, 3]\n    words := [\"a\", \"b\"]\n"
        "    total += count_of(numbers) + count_of_int(numbers) + (if has(words, \"b\") then 1 else 0) + (if has_string(words, \"b\") then 1 else 0)\n"
        "    total += fresh[int]() + fresh_int() + show(4).length() + show_int(4).length()\n"
        "    scores := [score{ .points = 2 }]\n    total += total_weight(scores) + total_weight_score(scores)\n"
        "    held := stack[int]{}\n    held.push(5)\n    other := int_stack{}\n    other.push(6)\n"
        "    return total + held.pop() + other.pop()\n}\n";
    static const char *const NAMES[] = {"largest[int]", "largest[string]", "sum[int8]", "sum[float]", "count_of[int]", "has[string]", "fresh[int]", "show[int]", "total_weight[score]", "stack[int]"};
    static const char *const TWINS[] = {"largest_int", "largest_string", "sum_int8", "sum_float", "count_of_int", "has_string", "fresh_int", "show_int", "total_weight_score", "int_stack"};
    static const char *const FUNCTIONS[][2] = {{"largest[int]", "largest_int"},       {"largest[string]", "largest_string"}, {"sum[int8]", "sum_int8"},  {"sum[float]", "sum_float"},
                                               {"count_of[int]", "count_of_int"},     {"has[string]", "has_string"},         {"fresh[int]", "fresh_int"}, {"show[int]", "show_int"},
                                               {"total_weight[score]", "total_weight_score"}, {"stack[int].push", "int_stack.push"}, {"stack[int].pop", "int_stack.pop"}};
    core::string_view_t names[PYCO_SCRIPT_COUNT_OF(NAMES)];
    core::string_view_t twins[PYCO_SCRIPT_COUNT_OF(NAMES)];
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(NAMES); index++)
    {
        names[index] = core::text(NAMES[index]);
        twins[index] = core::text(TWINS[index]);
    }
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "an instance and its twin"));
    for (uint32_t optimized = 0; optimized < 2; optimized++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        if (optimized != 0 && built.built)
        {
            optimize_program(&built);
        }
        core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t normal = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        bool kept = built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &listing) == codegen::generated_t::generated;
        if (kept)
        {
            core::clear(&listing);
            kept = bytecode::disassemble(bytecode::program(&program), nullptr, &listing) && differential::bytecode_normal_form(core::view(&listing), &normal);
        }
        PYCO_SCRIPT_CHECK(context, kept);
        for (uint32_t pair = 0; pair < PYCO_SCRIPT_COUNT_OF(FUNCTIONS) && kept; pair++)
        {
            core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
            bool held = differential::compiles_as_twin(core::view(&normal), core::text(FUNCTIONS[pair][0]), core::text(FUNCTIONS[pair][1]), names, twins, PYCO_SCRIPT_COUNT_OF(NAMES), &difference);
            if (!held)
            {
                printf("%s: %.*s", optimized != 0 ? "optimized" : "at O0", static_cast<int>(difference.bytes.count), difference.bytes.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&difference);
        }
        bytecode::destroy(&program);
        core::destroy(&listing);
        core::destroy(&normal);
        destroy(&built);
    }
}
