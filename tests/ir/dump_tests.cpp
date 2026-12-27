// tests/ir/dump_tests.cpp - the builder's IR for each construct of M3, as golden dumps (K6, plans/003 06 R4): values,
// constants and the operations each operator, conversion and built-in becomes; calls, with `&mutable` copied in and
// out; joins taking a parameter only where their edges disagree; the regions; and each defer chain.

#include "programs.h"

using namespace pyco_script;

void the_dump_shows_operations_and_calls(test::context_t *context)
{
    // Each operator at its token, a trapping conversion, a folded chain's prefix, and a call whose `&mutable`
    // argument's write-back is its second result, assigned to the variable after the call.
    built_program_t built = {};
    build_text(context->allocator, "swap :: function(&mutable first int, second int) int {\n    old := first\n    first = second\n    return old\n}\n\n"
                                   "main :: function() (int, int8) {\n    total := 3\n    kept := swap(&mutable total, 7)\n    small := int8(total)\n    return 1 + 2 + kept * total, -small >> 1\n}\n",
               &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, R"dump(function 0 swap (int32, int32) -> (int32, int32), write-backs 1 @1:1
  region 0 function, header b0
  b0(%1 int32, %2 int32) in 0:
    return %1, %2
function 1 main () -> (int32, int8) @7:1
  region 0 function, header b0
  b0 in 0:
    %3 int32, %4 int32 = call 0 swap(int32 3, int32 7) @9:13
    %5 int8 = convert_checked %4 @10:14
    %6 int32 = multiply %3, %4 @11:25
    %7 int32 = add int32 3, %6 @11:18
    %8 int8 = negate %5 @11:34
    %10 int8 = shift_right %8, int32 1 @11:41
    return %7, %10
)dump",
                                        "operations and calls"));
    destroy(&built);
}

void the_dump_shows_branches_and_loops(test::context_t *context)
{
    // An `if` chain whose every branch returns has no merge; a `while` whose condition is an `&&` chain; a `..=` range
    // advancing with `wrapping_add` where it may not overflow; and a ternary, each join taking only the slots its edges
    // disagree on.
    built_program_t built = {};
    build_text(context->allocator, "classify :: function(value int) int {\n    if value < 0 {\n        return -1\n    } else if value == 0 {\n        return 0\n    } else {\n        return 1\n    }\n}\n\n"
                                   "main :: function() int {\n    total := 0\n    count := 0\n    while count < 3 && total >= 0 {\n        count++\n        total += classify(count)\n    }\n"
                                   "    for index in 0 ..= 2 {\n        total += if index > 0 then index else 10\n    }\n    return total\n}\n",
               &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, R"dump(function 0 classify (int32) -> (int32) @1:1
  region 0 function, header b0
  region 1 selection in 0, header b0, merge none, exits return
  b0(%1 int32) in 0:
    %3 bool = less %1, int32 0
    branch %3, b1, b2
  b1 in 1:
    return int32 -1
  b2 in 1:
    %5 bool = equal %1, int32 0
    branch %5, b3, b4
  b3 in 1:
    return int32 0
  b4 in 1:
    return int32 1
function 1 main () -> (int32) @11:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b4, continue b1, merge b5
  region 2 selection in 1, header b1, merge b3
  region 3 loop in 0, header b6, body b6, continue b11, merge b7
  region 4 selection in 3, header b6, merge b10
  b0 in 0:
    jump b1(int32 0, int32 0)
  b1(%2 int32, %3 int32) in 1:
    %6 bool = less %3, int32 3
    branch %6, b2, b3(bool false)
  b2 in 2:
    %7 bool = greater_equal %2, int32 0
    jump b3(%7)
  b3(%8 bool) in 1:
    branch %8, b4, b5
  b4 in 1:
    step @14:5
    %10 int32 = add %3, int32 1 @15:14
    %11 int32 = call 0 classify(%10) @16:18
    %12 int32 = add %2, %11 @16:15
    jump b1(%12, %10)
  b5 in 0:
    %14 bool = less_equal int32 0, int32 2
    branch %14, b6(int32 0, %2), b7(%2)
  b6(%15 int32, %16 int32) in 3:
    step @18:5
    %17 bool = greater %15, int32 0
    branch %17, b8, b9
  b7(%23 int32) in 0:
    return %23
  b8 in 4:
    jump b10(%15)
  b9 in 4:
    jump b10(int32 10)
  b10(%19 int32) in 3:
    %20 int32 = add %16, %19 @19:15
    jump b11
  b11 in 3:
    %21 int32 = wrapping_add %15, int32 1
    %22 bool = equal %15, int32 2
    branch %22, b7(%20), b6(%21, %20)
)dump",
                                        "branches and loops"));
    destroy(&built);
}

void the_dump_shows_a_defer_chain(test::context_t *context)
{
    // The body's deferred block built once, as a cleanup that the body's end and a labelled `continue` past the inner
    // loop both enter, its selector saying where each goes, with the exits recorded on the regions they leave.
    built_program_t built = {};
    build_text(context->allocator, "main :: function() int {\n    total := 0\n    outer: for index in 0 ..< 3 {\n        defer { total += 100 }\n        for inner in 0 ..< 3 {\n"
                                   "            if inner == 1 {\n                continue outer\n            }\n            total += 1\n        }\n    }\n    return total\n}\n",
               &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b10, merge b2
  region 2 loop in 1, header b3, body b3, continue b8, merge b4, exits defer
  region 3 selection in 2, header b3, merge b6, exits defer
  b0 in 0:
    %3 bool = less int32 0, int32 3
    branch %3, b1(int32 0, uint32 0, int32 0), b2(uint32 0, int32 0)
  b1(%5 int32, %6 uint32, %7 int32) in 1:
    step @3:12
    %8 bool = less int32 0, int32 3
    branch %8, b3(int32 0, %6, %7), b4(%6, %7)
  b2(%26 uint32, %27 int32) in 0:
    return %27
  b3(%9 int32, %10 uint32, %11 int32) in 2:
    step @5:9
    %13 bool = equal %9, int32 1
    branch %13, b5, b6
  b4(%18 uint32, %19 int32) in 1:
    jump b7(uint32 0, %19)
  b5 in 3:
    jump b7(uint32 3, %11)
  b6 in 2:
    %15 int32 = add %11, int32 1 @9:19
    jump b8
  b7(%20 uint32, %21 int32) in 1, cleanup, dispatch:
    %23 int32 = add %21, int32 100 @4:23
    switch %20, uint32 0: b9, else: b10
  b8 in 2:
    %16 int32 = wrapping_add %9, int32 1
    %17 bool = less %16, int32 3
    branch %17, b3(%16, %10, %15), b4(%10, %15)
  b9 in 1:
    jump b10
  b10 in 1:
    %24 int32 = wrapping_add %5, int32 1
    %25 bool = less %24, int32 3
    branch %25, b1(%24, %20, %23), b2(%20, %23)
)dump",
                                        "a defer chain"));
    destroy(&built);
}

void the_dump_shows_asserts_and_endless_loops(test::context_t *context)
{
    // The checker's three endless forms, each with no condition built (R4), and an `assert`, a branch to a block that
    // holds only its trap.
    built_program_t built = {};
    build_text(context->allocator, "main :: function() int {\n    count := 0\n    while {\n        count++\n        if count == 3 {\n            break\n        }\n    }\n"
                                   "    while true {\n        break\n    }\n    while (true) {\n        break\n    }\n    assert(count == 3)\n    return count\n}\n",
               &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b1, merge b4
  region 2 selection in 1, header b1, merge b3
  region 3 loop in 0, header b5, body b5, continue b5, merge b6
  region 4 loop in 0, header b7, body b7, continue b7, merge b8
  region 5 selection in 0, header b8, merge b10
  b0 in 0:
    jump b1(int32 0)
  b1(%2 int32) in 1:
    step @3:5
    %4 int32 = add %2, int32 1 @4:14
    %6 bool = equal %4, int32 3
    branch %6, b2, b3
  b2 in 2:
    jump b4
  b3 in 1:
    jump b1(%4)
  b4 in 0:
    jump b5
  b5 in 3:
    step @9:5
    jump b6
  b6 in 0:
    jump b7
  b7 in 4:
    step @12:5
    jump b8
  b8 in 0:
    %7 bool = equal %4, int32 3
    branch %7, b10, b9
  b9 in 5:
    trap assertion_failed @15:5
  b10 in 0:
    return %4
)dump",
                                        "asserts and endless loops"));
    destroy(&built);
}

void an_inline_function_is_named_after_what_holds_it(test::context_t *context)
{
    // 12: an inline function's name, which a trap's frames and the debug information show, is what holds it and the
    // line and column of its `function` word. In a function's text that is the function, a method by its type and an
    // instance by its arguments; in a constant's expression the constant; in a field's default the field; and in a
    // case's value the case. In a length it is the definition the length is written in, a generic one with its
    // parameters, since its instances share it.
    static const char TEXT[] =
        "apply :: function(step function(int) int) int {\n"
        "    return step(1)\n"
        "}\n"
        "\n"
        "LIMIT :: apply(function(n int) int { return n })\n"
        "\n"
        "pair :: struct {\n"
        "    first int = apply(function(n int) int { return n }),\n"
        "    cells [apply(function(n int) int { return n })]int,\n"
        "}\n"
        "\n"
        "box[Z] :: struct {\n"
        "    held Z,\n"
        "    cells [apply(function(n int) int { return n })]int,\n"
        "}\n"
        "\n"
        "level :: enum { low = apply(function(n int) int { return n }), high = 9 }\n"
        "\n"
        "pair.sum :: function() int {\n"
        "    spot := [apply(function(n int) int { return n })]int{}\n"
        "    return spot.length() + apply(function(n int) int { return n })\n"
        "}\n"
        "\n"
        "same :: function[T](value T) T {\n"
        "    spot := [apply(function(n int) int { return n })]int{}\n"
        "    assert(spot.length() == apply(function(n int) int { return n }))\n"
        "    return value\n"
        "}\n"
        "\n"
        "main :: function() int {\n"
        "    INNER :: apply(function(n int) int { return n })\n"
        "    spot := [apply(function(n int) int { return n })]int{}\n"
        "    held := box[int]{}\n"
        "    return apply(function(n int) int { return apply(function(m int) int { return m + n }) }) + INNER + LIMIT + spot.length() + pair{}.sum() + held.cells.length() + same(int(level.low)) + told(mark[int].on) + told(mark[float].on)\n"
        "}\n"
        "\n"
        "shown :: interface {\n"
        "    label :: function() string\n"
        "}\n"
        "\n"
        "mark[T] :: enum { on, off }\n"
        "\n"
        "mark[T].label :: function() string {\n"
        "    return \"{this}\"\n"
        "}\n"
        "\n"
        "told :: function(one shown) int {\n"
        "    return one.label().length()\n"
        "}\n";
    static const char *const NAMES[] = {
        "LIMIT.function@5:16",
        "first.function@8:23",
        "pair.function@9:18",
        "box[Z].function@14:18",
        "low.function@17:29",
        "pair.sum.function@20:20",
        "pair.sum.function@21:34",
        "same[T].function@25:20",
        "same[int].function@26:35",
        "INNER.function@31:20",
        "main.function@32:20",
        "main.function@34:18",
        "main.function@34:18.function@34:53",
    };
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_CHECK(context, built.built);
    if (!built.built)
    {
        core::string_builder_t listed = {.bytes = {.allocator = context->allocator}};
        bool kept = listing(&built, &listed);
        printf("the program's diagnostics are%s:\n%.*s", kept ? "" : ", in part", static_cast<int>(listed.bytes.count), listed.bytes.data);
        core::destroy(&listed);
    }
    uint32_t inlines = 0;
    uint32_t found = 0;
    uint32_t whole_marks = 0; // an instance's method, and its table's function made of it, which is named as it is
    uint32_t half_marks = 0;
    for (uint32_t index = 0; built.built && index < built.ir.functions.count; index++)
    {
        core::string_view_t name = ir::function_name(&built.ir, &built.registry, &built.ir.functions.data[index]);
        uint32_t at = 0;
        whole_marks += core::equal(name, core::text("mark[int].label")) ? 1 : 0;
        half_marks += core::equal(name, core::text("mark[float].label")) ? 1 : 0;
        if (!core::find(name, core::text(".function@"), &at))
        {
            continue;
        }
        inlines++;
        uint32_t before = found;
        for (const char *expected : NAMES)
        {
            found += core::equal(name, core::text(expected)) ? 1 : 0;
        }
        if (found != before + 1)
        {
            printf("an inline function is named `%.*s`\n", static_cast<int>(name.length), name.data);
        }
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, inlines, PYCO_SCRIPT_COUNT_OF(NAMES));
    PYCO_SCRIPT_CHECK_EQUAL(context, found, PYCO_SCRIPT_COUNT_OF(NAMES));
    PYCO_SCRIPT_CHECK(context, whole_marks == 2 && half_marks == 2);
    destroy(&built);
}
