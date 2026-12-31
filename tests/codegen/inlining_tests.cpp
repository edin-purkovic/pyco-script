// tests/codegen/inlining_tests.cpp - small functions taken into their callers (plans/008-speed 03 I): the rows that
// count them, one for the calls that nothing which can end a run stands between; and the form that a function takes
// where one made so passes a limit that its plain form fits.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct counted_t
    {
        const char *name;
        const char *text;
        const char *function;
        uint32_t rows;  // of `call_inlined`
        uint32_t calls; // that they count
        uint32_t left;  // of `call` and `call_function`
    };

    const counted_t COUNTED[] = {
        {"calls with nothing between them", "same :: function(x int) int {\n    return x\n}\n\nkept :: function(a int, b int) int {\n    return same(a) ^ same(b) ^ same(a & b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 3, 0},
        {"a row that may trap between them", "same :: function(x int) int {\n    return x\n}\n\nkept :: function(a int, b int) int {\n    first := same(a)\n    second := first + b\n    return same(second)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 2, 2, 0},
        {"calls on two ways", "same :: function(x int) int {\n    return x\n}\n\nkept :: function(a int, b int) int {\n    if a > b {\n        return same(a)\n    }\n    return same(b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 2, 2, 0},
        {"calls in a call", "same :: function(x int) int {\n    return x\n}\n\nboth :: function(x int, y int) int {\n    return same(x) ^ same(y)\n}\n\nkept :: function(a int, b int) int {\n    return both(a, b) ^ same(a)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 4, 0},
        {"a function that loops", "summed :: function(x int) int {\n    total := 0\n    for index in 0 ..< x {\n        total = total ^ index\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    return summed(a) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        // What follows the call would be reached by no way (AQ830).
        {"a function that always traps", "stops :: function(x int) int {\n    return must(?int{}) + x\n}\n\nkept :: function(a int, b int) int {\n    if a > b {\n        return stops(a)\n    }\n    return b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"a function that calls itself", "down :: function(x int) int {\n    return if x <= 0 then 0 else down(x - 1)\n}\n\nkept :: function(a int, b int) int {\n    return down(a) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        // The span is made after `bigger`'s blocks, right before the call that uses it up (05, R27).
        {"a call of two blocks among a call's arguments, with a span", "bigger :: function(x int, y int) int {\n    if x > y {\n        return x\n    }\n    return y\n}\n\nsame :: function(x int) int {\n    return x\n}\n\nsummed :: function(&values span[int], more int) int {\n    total := more\n    for value in values {\n        total = total ^ value\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    all := [a, b, 3]\n    return summed(all[0 ..< 2], bigger(a, b)) ^ same(b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 2, 2, 1},
        {"a function that takes a function value and leaves it", "same :: function(x int) int {\n    return x\n}\n\nleft :: function(f function(int) int, n int) int {\n    return n\n}\n\nkept :: function(a int, b int) int {\n    return left(same, a) ^ same(b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 1, 1},
        // Each level of a function that calls itself would hold them (T6).
        {"memory that a function which calls itself would keep", "wide :: function(n int) int {\n    cells := [64]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    if a <= 0 {\n        return b\n    }\n    return kept(a - 1, wide(a) ^ b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 2},
        {"the same memory in one that doesn't", "wide :: function(n int) int {\n    cells := [64]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    return wide(a) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 1, 0},
        // A function that calls what it is given alone is taken with it (T22), a loop of its own or not.
        {"a loop over a function given by name", "same :: function(x int) int {\n    return x\n}\n\nsummed :: function(n int, step function(int) int) int {\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ step(index)\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    return summed(a, same) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 2, 2, 0},
        {"a function given that is written last", "summed :: function(n int, step function(int) int) int {\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ step(index)\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    return summed(a, last) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n\nlast :: function(x int) int {\n    return x\n}\n", "kept", 2, 2, 0},
        {"a loop over one written there, with what it captures", "summed :: function(n int, step function(int) int) int {\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ step(index)\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    return summed(a, function(x int) int { return x ^ b })\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 2, 2, 0},
        {"a function given that is called at two places", "same :: function(x int) int {\n    return x\n}\n\ntwice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nkept :: function(a int, b int) int {\n    return twice(a, same) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 3, 0},
        {"two functions given", "same :: function(x int) int {\n    return x\n}\n\nboth :: function(x int, one function(int) int, other function(int) int) int {\n    return one(x) ^ other(x)\n}\n\nkept :: function(a int, b int) int {\n    return both(a, same, function(x int) int { return x & 6 }) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 3, 0},
        {"a function given on, which its taker knows no more", "same :: function(x int) int {\n    return x\n}\n\ntwice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nouter :: function(x int, step function(int) int) int {\n    return twice(x, step)\n}\n\nkept :: function(a int, b int) int {\n    return outer(a, same) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"one that calls itself with what it was given", "same :: function(x int) int {\n    return x\n}\n\ndown :: function(n int, step function(int) int) int {\n    return if n <= 0 then step(n) else down(n - 1, step)\n}\n\nkept :: function(a int, b int) int {\n    return down(a, same) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"a function given that loops", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nturned :: function(x int) int {\n    total := 0\n    for index in 0 ..< x {\n        total = total ^ index\n    }\n    return total\n}\n\nkept :: function(a int, b int) int {\n    return twice(a, turned) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"a function given that calls one which stays", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\ndown :: function(x int) int {\n    return if x <= 0 then 0 else down(x - 1)\n}\n\nover :: function(x int) int {\n    return down(x) ^ 1\n}\n\nkept :: function(a int, b int) int {\n    return twice(a, over) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"a function given that is past the cap, twice", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nlarge :: function(x int) int {\n    return x ^ (x & 3) ^ (x & 4) ^ (x & 5) ^ (x & 6) ^ (x & 7) ^ (x & 8) ^ (x & 9) ^ (x & 10) ^ (x & 11) ^ (x & 12) ^ (x & 13) ^ (x & 14) ^ (x & 15) ^ (x & 16) ^ (x & 17) ^ (x & 18) ^ (x & 19) ^ (x & 20) ^ (x & 21) ^ (x & 22)\n}\n\nkept :: function(a int, b int) int {\n    return twice(a, large) ^ twice(b, large)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 2},
        {"a function given that always traps", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nstops :: function(x int) int {\n    return must(?int{}) + x\n}\n\nkept :: function(a int, b int) int {\n    if a > b {\n        return twice(a, stops)\n    }\n    return b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"one that calls what it is given and never returns", "same :: function(x int) int {\n    return x\n}\n\nafter :: function(x int, step function(int) int) int {\n    return step(x) + must(?int{})\n}\n\nkept :: function(a int, b int) int {\n    if a > b {\n        return after(a, same)\n    }\n    return b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"a span beside the function given", "same :: function(x int) int {\n    return x\n}\n\nover :: function(&values span[int], step function(int) int) int {\n    return step(values.length())\n}\n\nkept :: function(a int, b int) int {\n    cells := [3]int{}\n    return over(cells, same) ^ a ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        // A caller holds a body's memory on every way, so it is capped, a body's and a caller's (T26).
        {"memory past a body's most", "wide :: function(n int) int {\n    cells := [65]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    return wide(a) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"five bodies' memory, four of them a caller's most", "wide :: function(n int) int {\n    cells := [64]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    return wide(a) ^ wide(b) ^ wide(a ^ b) ^ wide(a & b) ^ wide(b & 7)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 4, 4, 1},
        {"memory past a body's most, of a function given", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nwide :: function(n int) int {\n    cells := [65]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    return twice(a, wide) ^ b\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 1},
        {"memory of the function given, in one that calls itself", "twice :: function(x int, step function(int) int) int {\n    return step(x) ^ step(x & 3)\n}\n\nwide :: function(n int) int {\n    cells := [64]int{}\n    cells[n & 63] = n\n    return cells[(n ^ 1) & 63]\n}\n\nkept :: function(a int, b int) int {\n    if a <= 0 {\n        return b\n    }\n    return twice(a, wide) ^ kept(a - 1, b)\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 0, 0, 2},
        {"a place lent for writing, and one read", "point :: struct { x int, y int }\n\npoint.set :: mutable function(x int) {\n    this.x = x\n}\n\npoint.got :: function() int {\n    return this.x ^ this.y\n}\n\nkept :: function(a int, b int) int {\n    held := point { .x = 1, .y = b }\n    held.set(a)\n    return held.got()\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n", "kept", 1, 2, 0},
    };
} // namespace

static bytecode::function_t _function_of(const bytecode::program_t *program, const char *name)
{
    bytecode::function_t found = {};
    for (uint32_t index = 0; index < bytecode::function_count(program); index++)
    {
        const bytecode::function_t function = bytecode::function(program, index);
        found = core::equal(function.name, core::text(name)) ? function : found;
    }
    return found;
}

void inlined_calls_are_counted_together(test::context_t *context)
{
    for (const counted_t &counted : COUNTED)
    {
        built_program_t built = {};
        build_text(context->allocator, counted.text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_bytecode(context, &built, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated);
        const bytecode::function_t kept = _function_of(bytecode::program(&program), counted.function);
        uint32_t rows = 0;
        uint32_t calls = 0;
        uint32_t left = 0;
        for (uint32_t at = 0; at < kept.code.count;)
        {
            bytecode::instruction_t row = {};
            uint32_t words = 0;
            PYCO_SCRIPT_REQUIRE(context, bytecode::decode(kept.code.data, kept.code.count, at, &row, &words));
            rows += row.opcode == bytecode::opcode_t::call_inlined ? 1 : 0;
            calls += row.opcode == bytecode::opcode_t::call_inlined ? row.a : 0;
            left += row.opcode == bytecode::opcode_t::call || row.opcode == bytecode::opcode_t::call_function ? 1 : 0;
            at += words;
        }
        if (rows != counted.rows || calls != counted.calls || left != counted.left)
        {
            printf("%s: %u rows count %u calls and %u are left; %u, %u and %u expected\n", counted.name, rows, calls, left, counted.rows, counted.calls, counted.left);
        }
        PYCO_SCRIPT_CHECK(context, rows == counted.rows && calls == counted.calls && left == counted.left && kept.inlined.count == counted.calls);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, counted.text, counted.name));
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// The rows of `main`, its calls taken, that are of the opcode.
static uint32_t _rows_in(test::context_t *context, const char *text, bytecode::opcode_t opcode)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint32_t found = UINT32_MAX;
    if (built.built && optimize_program(&built) && generate_bytecode(context, &built, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated)
    {
        found = 0;
        const bytecode::function_t main = _function_of(bytecode::program(&program), "main");
        for (uint32_t at = 0; at < main.code.count;)
        {
            bytecode::instruction_t row = {};
            uint32_t words = 0;
            if (!bytecode::decode(main.code.data, main.code.count, at, &row, &words))
            {
                found = UINT32_MAX;
                break;
            }
            found += row.opcode == opcode ? 1 : 0;
            at += words;
        }
    }
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
    return found;
}

// A loop's round spends what the calls taken next after its step count, where nothing that may trap stands between them
// (plans/008-speed 04 U3): each program's rounds that do, whose loop has `n` for its end, a value of its register.
void a_round_spends_the_steps_of_the_calls_after_it(test::context_t *context)
{
    struct loop_t
    {
        const char *name;
        const char *text;
        uint32_t counted;
    };
    static const loop_t LOOPS[] = {
        {"a call at once", "leaf :: function(x int) int {\n    return x ^ 5\n}\n\nmain :: function() int {\n    n := 0\n    for _ in 0 ..< 9 { n += 3 }\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ leaf(index)\n    }\n    return total\n}\n", 1},
        {"two calls that nothing stands between", "leaf :: function(x int) int {\n    return x ^ 5\n}\n\nmain :: function() int {\n    n := 0\n    for _ in 0 ..< 9 { n += 3 }\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ leaf(index) ^ leaf(total)\n    }\n    return total\n}\n", 1},
        {"a sum that may trap before the call", "leaf :: function(x int) int {\n    return x ^ 5\n}\n\nmain :: function() int {\n    n := 0\n    for _ in 0 ..< 9 { n += 3 }\n    total := 0\n    for index in 0 ..< n {\n        total += index\n        total = leaf(total)\n    }\n    return total\n}\n", 0},
        {"a call on one way alone", "leaf :: function(x int) int {\n    return x ^ 5\n}\n\nmain :: function() int {\n    n := 0\n    for _ in 0 ..< 9 { n += 3 }\n    total := 0\n    for index in 0 ..< n {\n        if index % 3 == 0 { total = total ^ leaf(index) }\n    }\n    return total\n}\n", 0},
        {"no call", "leaf :: function(x int) int {\n    return x ^ 5\n}\n\nmain :: function() int {\n    n := 0\n    for _ in 0 ..< 9 { n += 3 }\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ index\n    }\n    return total\n}\n", 0},
    };
    for (const loop_t &loop : LOOPS)
    {
        const uint32_t counted = _rows_in(context, loop.text, bytecode::opcode_t::round_less_int32_counted);
        const uint32_t plain = _rows_in(context, loop.text, bytecode::opcode_t::round_less_int32);
        if (counted != loop.counted || counted + plain != 1)
        {
            printf("%s: %u rounds that count and %u that don't, %u expected of the first\n", loop.name, counted, plain, loop.counted);
        }
        PYCO_SCRIPT_CHECK(context, counted == loop.counted && counted + plain == 1);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, loop.text, loop.name));
    }
}

// `kept` calls a function of many rows many times, so its own code is far shorter with its calls standing.
static bool _write_grown(core::string_builder_t *text, uint32_t calls)
{
    bool written = core::append(text, core::text("mixed :: function(x int, y int) int {\n    return ((x ^ y) & 255) ^ ((x & y) ^ 77) ^ ((x | 3) & (y | 5)) ^ ((y ^ 9) & (x ^ 6)) ^ ((x | y) & 1023) ^ ((x & 21) | (y & 42))\n}\n\nkept :: function(a int, b int) int {\n    t := a\n"));
    for (uint32_t call = 0; call < calls && written; call++)
    {
        written = core::append(text, core::text("    t = mixed(t, b)\n"));
    }
    return written && core::append(text, core::text("    return t\n}\n\nmain :: function() int {\n    return kept(5, 9)\n}\n")) && core::append_byte(text, '\0');
}

void a_function_past_a_limit_takes_the_fullest_form_that_fits(test::context_t *context)
{
    // T8: made with its calls taken, `kept` passes a function's words, set low here; with them standing it doesn't, and
    // it keeps every pass. Under a lower limit yet its plain form, by which each limit is judged, passes it too: E9912.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_grown(&text, 12));
    uint32_t words[2] = {};
    for (uint32_t standing = 0; standing < 2; standing++)
    {
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built, standing == 1 ? ir::WITHOUT_INLINING : 0u));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated);
        words[standing] = _function_of(bytecode::program(&program), "kept").code.count;
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    PYCO_SCRIPT_CHECK(context, words[0] > 2 * words[1]);
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built) && built.ir.functions.count <= 8);
    codegen::generated_form_t forms[8] = {};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_CHECK(context, generate_bytecode(context, &built, {.debug = true, .function_words_maximum = words[0] - 1, .program_bytes_maximum = 0, .forms = forms}, &program, &message) == codegen::generated_t::generated);
    uint32_t standing = 0;
    for (uint32_t function = 0; function < built.ir.functions.count; function++)
    {
        standing += forms[function] == codegen::generated_form_t::calls_standing ? 1 : 0;
        PYCO_SCRIPT_CHECK(context, forms[function] == codegen::generated_form_t::calls_standing || forms[function] == codegen::generated_form_t::whole);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, standing, 1u);
    const bytecode::function_t kept = _function_of(bytecode::program(&program), "kept");
    PYCO_SCRIPT_CHECK(context, kept.code.count == words[1] && kept.inlined.count == 0);
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
}

// `kept`, whose body is `counts[kind]` lines of each kind of call, every line's constants its own: one of a function
// that keeps what a function of two ways gave it (`held`), one of that function itself, whose result is `kept`'s own
// slot (`chosen`), one that is given `held` to call twice (`twice`), and one of no call, whose ternary is `kept`'s own.
static bool _write_by_ways(core::string_builder_t *text, const uint32_t *counts)
{
    static const char *const LINES[] = {"held(v, w, yes, t ^ ", "int(chosen(v, w, t > 0)[t & 3]) + ", "twice(v, w, yes, held) ^ ", "int((if t > 0 then v else w)[t & 3]) + "};
    bool written = core::append(text, core::text("chosen :: function(v [4]int8, w [4]int8, yes bool) [4]int8 {\n    if yes {\n        return v\n    }\n    return w\n}\n\nheld :: function(v [4]int8, w [4]int8, yes bool, n int) int {\n"
                                                 "    p := chosen(v, w, yes)\n    return int(p[n & 3])\n}\n\ntwice :: function(v [4]int8, w [4]int8, yes bool, step function([4]int8, [4]int8, bool, int) int) int {\n"
                                                 "    return step(v, w, yes, 1) ^ step(w, v, yes, 2)\n}\n\nkept :: function(v [4]int8, w [4]int8, yes bool, n int) int {\n    t := n\n"));
    for (uint32_t kind = 0; kind < 4; kind++)
    {
        for (uint32_t line = 0; line < counts[kind] && written; line++)
        {
            // Rows of its own around each call, so the caller's share of rows takes every one.
            written = core::append(text, core::text("    t = wrapping_mul(wrapping_add(t ^ (t >> 3), ")) && core::append(text, core::text(LINES[kind])) && core::append_unsigned(text, line + 3) && core::append(text, core::text(kind == 0 ? ")), " : "), ")) &&
                      core::append_unsigned(text, 2 * line + 3) && core::append(text, core::text(")\n    t = wrapping_mul(t ^ (t >> 2), ")) && core::append_unsigned(text, 2 * line + 7) && core::append(text, core::text(")\n"));
        }
    }
    return written && core::append(text, core::text("    return t\n}\n\nfirst :: function() [4]int8 {\n    return [3, 5, -7, 11]\n}\n\nsecond :: function() [4]int8 {\n    return [-2, 9, 4, -1]\n}\n\nmain :: function() int {\n    return kept(first(), second(), true, 9) ^ kept(second(), first(), false, 6)\n}\n")) && core::append_byte(text, '\0');
}

void slots_that_ways_write_are_a_callers_share(test::context_t *context)
{
    // AQ837: both verifiers take 64 slots of a function that more than one way writes with no write before them. Those
    // of a function that is taken are its caller's from then on, so a call past the caller's share stands, and what is
    // left of it goes to the results of the calls taken, each past it zeroed first. The caller's own ternaries are of
    // it too, and come first, since the builder makes them: each past 64 is zeroed before its ways (008/06-1). Every
    // program compiles and runs as the IR does; of the first kind 64 are taken, less the caller's own, and the rest
    // stand.
    struct shared_t
    {
        uint32_t counts[4];
        uint32_t left; // of `kept`'s calls, or UINT32_MAX for some
    };
    static const shared_t SHARED[] = {{{64, 0, 0, 0}, 0}, {{65, 0, 0, 0}, 1}, {{100, 0, 0, 0}, 36}, {{0, 100, 0, 0}, 0}, {{40, 40, 0, 0}, 0}, {{70, 20, 0, 0}, UINT32_MAX}, {{0, 0, 32, 0}, 0}, {{0, 0, 33, 0}, UINT32_MAX}, {{10, 30, 30, 0}, UINT32_MAX},
                                      {{0, 0, 0, 64}, 0}, {{0, 0, 0, 70}, 0}, {{70, 0, 0, 10}, 16}, {{5, 0, 0, 70}, 5}, {{20, 40, 0, 40}, 0}};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const shared_t &shared : SHARED)
    {
        core::clear(&text);
        PYCO_SCRIPT_REQUIRE(context, _write_by_ways(&text, shared.counts));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "slots that ways write"));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated);
        const bytecode::function_t kept = _function_of(bytecode::program(&program), "kept");
        uint32_t left = 0;
        for (uint32_t at = 0; at < kept.code.count;)
        {
            bytecode::instruction_t row = {};
            uint32_t words = 0;
            PYCO_SCRIPT_REQUIRE(context, bytecode::decode(kept.code.data, kept.code.count, at, &row, &words));
            left += row.opcode == bytecode::opcode_t::call || row.opcode == bytecode::opcode_t::call_function ? 1 : 0;
            at += words;
        }
        if (shared.left == UINT32_MAX ? left == 0 : left != shared.left)
        {
            printf("%u, %u and %u calls beside %u ternaries: %u left\n", shared.counts[0], shared.counts[1], shared.counts[2], shared.counts[3], left);
        }
        PYCO_SCRIPT_CHECK(context, shared.left == UINT32_MAX ? left > 0 : left == shared.left);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    core::destroy(&text.bytes);
}
