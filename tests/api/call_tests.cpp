// tests/api/call_tests.cpp - calling through the public API (plans/003 09 R6, R9, R14, R15): a lookup that checks the
// signature and each parameter's mode, a call by handle with its write-backs, the boundary's checks with nothing run
// on a mismatch, a trap read back with its stack and positions, an interrupt sent from another thread, the limits set
// between entries, and a refusal at every allocation the API makes.

#include "cases.h"

#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char CALLS[] = "add :: function(a int, b int) int {\n"    // 1
                            "    return a + b\n"                       // 2
                            "}\n"                                      // 3
                            "\n"                                       // 4
                            "bump :: function(&mutable n int) int {\n" // 5
                            "    n = n + 1\n"                          // 6
                            "    return n * 2\n"                       // 7
                            "}\n"                                      // 8
                            "\n"                                       // 9
                            "peek :: function(&n int) int {\n"         // 10
                            "    return n\n"                           // 11
                            "}\n"                                      // 12
                            "\n"                                       // 13
                            "flip :: function(on bool) bool {\n"       // 14
                            "    return !on\n"                         // 15
                            "}\n"                                      // 16
                            "\n"                                       // 17
                            "outer :: function(d int) int {\n"         // 18
                            "    return middle(d) + 1\n"               // 19
                            "}\n"                                      // 20
                            "\n"                                       // 21
                            "middle :: function(d int) int {\n"        // 22
                            "    return inner(d) + 1\n"                // 23
                            "}\n"                                      // 24
                            "\n"                                       // 25
                            "inner :: function(d int) int {\n"         // 26
                            "    return 10 / d\n"                      // 27
                            "}\n"                                      // 28
                            "\n"                                       // 29
                            "spin :: function(n int) int {\n"          // 30
                            "    total := 0\n"                         // 31
                            "    while total < n {\n"                  // 32
                            "        total = total + 1\n"              // 33
                            "    }\n"                                  // 34
                            "    return total\n"                       // 35
                            "}\n"                                      // 36
                            "\n"                                       // 37
                            "forever :: function() int {\n"            // 38
                            "    while {\n"                            // 39
                            "    }\n"                                  // 40
                            "    return 0\n"                           // 41
                            "}\n"                                      // 42
                            "\n"                                       // 43
                            "wide :: function(d int) int {\n"          // 44
                            "    return 'é' + 'ü' + 10 / d\n"          // 45: two characters of two bytes before the division
                            "}\n"                                      // 46
                            "\n"                                       // 47
                            "main :: function() int {\n"               // 48
                            "    return 0\n"                           // 49
                            "}\n"                                      // 50
                            "\n"                                       // 51
                            "viewed :: function(&values span[int]) int {\n" // 52: no host's to call until M5 (005/07 R28)
                            "    return values.length()\n"             // 53
                            "}\n";                                     // 54

static const value_type_t INT32[] = {value_type_t::int32};
static const value_type_t INT64[] = {value_type_t::int64};
static const value_type_t BOOLEAN[] = {value_type_t::boolean};
static const parameter_t ONE_INT32[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}};
static const parameter_t TWO_INT32[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}, {.type = value_type_t::int32, .mode = parameter_mode_t::value}};
static const parameter_t INT32_AND_INT64[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}, {.type = value_type_t::int64, .mode = parameter_mode_t::value}};
static const parameter_t MUTABLE_INT32[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::mutable_reference}};
static const parameter_t REFERENCE_INT32[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::reference}};
static const parameter_t ONE_BOOLEAN[] = {{.type = value_type_t::boolean, .mode = parameter_mode_t::value}};

static signature_t _signature(const parameter_t *parameters, uint32_t parameter_count, const value_type_t *results)
{
    return {.parameters = parameters, .parameter_count = parameter_count, .results = results, .result_count = results ? 1u : 0u};
}

static value_t _int32(int32_t value)
{
    return {.type = value_type_t::int32, .as = {.int32 = value}};
}

// The calls' program, compiled with debug info unless asked, and a context of the default limits.
struct _calls_t
{
    compiler_t *compiler;
    program_t *program;
    context_t *machine;
};

static bool _open(test::context_t *context, bool debug, _calls_t *calls)
{
    calls->compiler = create_compiler({.allocator = context->allocator});
    calls->program = calls->compiler ? compile_printed(calls->compiler, CALLS, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = !debug, .warnings_as_errors = false}) : nullptr;
    calls->machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    return calls->program && calls->machine;
}

static void _close(_calls_t *calls)
{
    destroy(calls->machine);
    destroy(calls->program);
    destroy(calls->compiler);
}

// AQ44: a program of no function, a module of constants alone, compiles and is made, its callable bytes none, so
// nothing is found in it; the program is destroyed clean. make_program's fill of those bytes once ran memset on a null
// pointer for it, undefined by the standard though it writes nothing. No preset here sees that (Darwin's memset is not
// declared nonnull, so UBSan has no check of it, measured at 10-3-1), so the case holds the program's making and the
// guard holds the rest.
void a_program_of_no_function_is_made(test::context_t *context)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, "export LIMIT :: 1\n");
    PYCO_SCRIPT_CHECK(context, program != nullptr);
    if (program)
    {
        PYCO_SCRIPT_CHECK(context, find(program, text_of("LIMIT"), _signature(nullptr, 0, INT32))._program == nullptr);
        PYCO_SCRIPT_CHECK(context, find(program, text_of("main"), _signature(nullptr, 0, INT32))._program == nullptr);
    }
    destroy(program);
    destroy(compiler);
}

void a_lookup_checks_the_signature(test::context_t *context)
{
    // Found only by its name and its exact signature, each parameter's mode included (R14), and none for a name no
    // function has, nor for a function taking a span: a call is never made with the wrong types (20).
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    const program_t *program = calls.program;
    PYCO_SCRIPT_CHECK(context, find(program, text_of("add"), _signature(TWO_INT32, 2, INT32))._program == program);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("add"), _signature(INT32_AND_INT64, 2, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("add"), _signature(ONE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("add"), _signature(TWO_INT32, 2, INT64))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("add"), _signature(TWO_INT32, 2, nullptr))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("bump"), _signature(MUTABLE_INT32, 1, INT32))._program == program);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("bump"), _signature(ONE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("bump"), _signature(REFERENCE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("peek"), _signature(REFERENCE_INT32, 1, INT32))._program == program);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("peek"), _signature(ONE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("absent"), _signature(nullptr, 0, INT32))._program == nullptr);
    // A function taking a span is no host's until M5 (005/07 R28): its parameter an address, which no signature
    // names, so no lookup finds it, and no call reaches it.
    PYCO_SCRIPT_CHECK(context, find(program, text_of("viewed"), _signature(REFERENCE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("viewed"), _signature(ONE_INT32, 1, INT32))._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("viewed"), _signature(nullptr, 0, INT32))._program == nullptr);
    _close(&calls);
}

void a_call_runs_and_writes_back(test::context_t *context)
{
    // A call's results, and after them a `&mutable` parameter's write-back; a `&` parameter and a bool by value.
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    const value_t two[] = {_int32(30), _int32(12)};
    value_t results[2] = {};
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("add"), _signature(TWO_INT32, 2, INT32)), two, 2, results, 1) == call_status_t::returned && results[0].type == value_type_t::int32 && results[0].as.int32 == 42);
    const value_t four[] = {_int32(4)};
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("bump"), _signature(MUTABLE_INT32, 1, INT32)), four, 1, results, 2) == call_status_t::returned && results[0].as.int32 == 10 && results[1].as.int32 == 5);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("peek"), _signature(REFERENCE_INT32, 1, INT32)), four, 1, results, 1) == call_status_t::returned && results[0].as.int32 == 4);
    const value_t on[] = {{.type = value_type_t::boolean, .as = {.boolean = true}}};
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("flip"), _signature(ONE_BOOLEAN, 1, BOOLEAN)), on, 1, results, 1) == call_status_t::returned && results[0].type == value_type_t::boolean && !results[0].as.boolean);
    PYCO_SCRIPT_CHECK(context, trap(calls.machine).kind == trap_kind_t::none && trap_frame_count(calls.machine) == 0 && render_trap(calls.machine).length == 0);
    _close(&calls);
}

void a_call_checks_its_arguments(test::context_t *context)
{
    // The boundary (V8): a handle of no program or past its functions, a count or a type not the function's, and a
    // bool's byte neither 0 nor 1 are each mismatched, and nothing runs. A mismatched call is the last call, so it
    // clears the last trap: kind none, no frames, nothing rendered, and no program held, which the host may since have
    // destroyed (the audit's AQ18).
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    function_t add = find(calls.program, text_of("add"), _signature(TWO_INT32, 2, INT32));
    const value_t two[] = {_int32(1), _int32(2)};
    const value_t wrong[] = {_int32(1), {.type = value_type_t::int64, .as = {.int64 = 2}}};
    const value_t zero[] = {_int32(0)};
    value_t results[2] = {};
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("inner"), _signature(ONE_INT32, 1, INT32)), zero, 1, results, 1) == call_status_t::trapped && trap_frame_count(calls.machine) == 1);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, add, two, 1, results, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, trap(calls.machine).kind == trap_kind_t::none && trap_frame_count(calls.machine) == 0 && render_trap(calls.machine).length == 0 && calls.machine->program == nullptr);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, add, two, 2, results, 1) == call_status_t::returned);
    uint64_t steps = calls.machine->machine.steps;
    PYCO_SCRIPT_CHECK(context, call(calls.machine, add, two, 1, results, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, add, two, 2, results, 2) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, add, wrong, 2, results, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, function_t{}, two, 2, results, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, function_t{._program = calls.program, ._index = 1000}, two, 2, results, 1) == call_status_t::mismatched);
    value_t two_bool = {.type = value_type_t::boolean, .as = {}};
    memset(&two_bool.as, 2, 1);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("flip"), _signature(ONE_BOOLEAN, 1, BOOLEAN)), &two_bool, 1, results, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK_EQUAL(context, calls.machine->machine.steps, steps);
    _close(&calls);
}

void a_trap_reads_back_with_its_stack(test::context_t *context)
{
    // A division by zero two calls down: the trap's kind, name, function and position, each frame's function and the
    // position of the call it made, rendered as text; without debug info, the offsets alone. The rendering is the
    // context's, so it reads back the same once the program is destroyed (the audit's AQ21), which ASan would report
    // on `sanitize` were it the program's.
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        _calls_t calls = {};
        PYCO_SCRIPT_REQUIRE(context, _open(context, debug == 1, &calls));
        const value_t zero[] = {_int32(0)};
        value_t result = {};
        PYCO_SCRIPT_CHECK(context, call(calls.machine, find(calls.program, text_of("outer"), _signature(ONE_INT32, 1, INT32)), zero, 1, &result, 1) == call_status_t::trapped);
        trap_t trapped = trap(calls.machine);
        PYCO_SCRIPT_CHECK(context, trapped.kind == trap_kind_t::division_by_zero && same_text(trapped.name, "division_by_zero") && same_text(trapped.function, "inner"));
        PYCO_SCRIPT_CHECK_EQUAL(context, trap_frame_count(calls.machine), 3u);
        // An index past the frames is a zero frame, the host's error as a value (V8, the audit's AQ19).
        trap_t past = trap_frame(calls.machine, 3);
        PYCO_SCRIPT_CHECK(context, past.kind == trap_kind_t::none && past.function.length == 0 && past.name.length == 0 && past.position.line == 0);
        const char *const functions[] = {"inner", "middle", "outer"};
        // A division traps at its operator, a call at its start.
        const uint32_t lines[] = {27, 23, 19};
        const uint32_t columns[] = {15, 12, 12};
        for (uint32_t index = 0; index < trap_frame_count(calls.machine) && index < 3; index++)
        {
            trap_t frame = trap_frame(calls.machine, index);
            PYCO_SCRIPT_CHECK(context, same_text(frame.function, functions[index]) && frame.kind == trap_kind_t::division_by_zero);
            PYCO_SCRIPT_CHECK(context, debug == 1 ? frame.position.line == lines[index] && frame.position.column == columns[index] && same_text(frame.position.file, "main.pyco") : frame.position.line == 0 && frame.position.file.length == 0);
        }
        text_t rendered = render_trap(calls.machine);
        if (debug == 1)
        {
            const char *const expected = "division_by_zero in inner at main.pyco:27:15\n  called from middle at main.pyco:23:12\n  called from outer at main.pyco:19:12\n";
            PYCO_SCRIPT_CHECK(context, same_text(rendered, expected));
            destroy(calls.program);
            calls.program = nullptr;
            PYCO_SCRIPT_CHECK(context, same_text(rendered, expected));
        }
        else
        {
            char expected[256];
            snprintf(expected, sizeof(expected), "division_by_zero in inner at offset %u\n  called from middle at offset %u\n  called from outer at offset %u\n", trap_frame(calls.machine, 0).offset, trap_frame(calls.machine, 1).offset,
                     trap_frame(calls.machine, 2).offset);
            PYCO_SCRIPT_CHECK(context, same_text(rendered, expected));
        }
        _close(&calls);
    }
}

static bool _holds(text_t text, const char *part)
{
    size_t length = strlen(part);
    for (size_t at = 0; at + length <= text.length; at++)
    {
        if (memcmp(text.data + at, part, length) == 0)
        {
            return true;
        }
    }
    return false;
}

void a_trap_carries_its_message(test::context_t *context)
{
    // 005/05 R28: `assert`'s and `must`'s messages, a failed result's with its error's text form after ": ", read back
    // through trap_message and render_trap; freed at the context's next call, which carries none, and at its
    // destruction, the case's allocator holding both to no leak. Then a copy refused: on an allocator refusing each
    // allocation of a context in turn, the run ends either refused at a call (out_of_memory) or with the same trap,
    // its message whole or lost, never another, and some refusal loses it.
    static const char PROGRAM[] = "problem :: enum { empty, bad(at int) }\n\n"
                                  "check :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.bad(n)\n    }\n    return n\n}\n\n"
                                  "guard :: function(n int) int {\n    assert(n < 10, \"n is {n}\")\n    return n\n}\n\n"
                                  "sure :: function(n int) int {\n    return must(check(n), \"checked {n}\")\n}\n\n"
                                  "bare :: function(n int) int {\n    return must(check(n))\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, PROGRAM, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    struct case_t
    {
        const char *name;
        int32_t argument;
        trap_kind_t trap;
        const char *message;
    };
    const case_t CASES[] = {
        {"guard", 12, trap_kind_t::assertion_failed, "n is 12"},
        {"sure", -3, trap_kind_t::failure_unwrapped, "checked -3: problem.bad(-3)"},
        {"bare", -4, trap_kind_t::failure_unwrapped, "problem.bad(-4)"},
    };
    for (const case_t &each : CASES)
    {
        const value_t argument[] = {_int32(each.argument)};
        value_t result = {};
        function_t function = find(program, text_of(each.name), _signature(ONE_INT32, 1, INT32));
        PYCO_SCRIPT_CHECK(context, call(machine, function, argument, 1, &result, 1) == call_status_t::trapped);
        bool read = trap(machine).kind == each.trap && same_text(trap_message(machine), each.message) && !trap_message_lost(machine);
        if (!read)
        {
            text_t message = trap_message(machine);
            printf("%s: trap %u, message \"%.*s\"\n", each.name, static_cast<uint32_t>(trap(machine).kind), static_cast<int>(message.length), message.data);
        }
        PYCO_SCRIPT_CHECK(context, read);
        char line[128];
        snprintf(line, sizeof(line), ": %s\n", each.message);
        PYCO_SCRIPT_CHECK(context, _holds(render_trap(machine), line));
        // The next call returns, and carries no message: the last one's storage freed.
        const value_t fine[] = {_int32(3)};
        PYCO_SCRIPT_CHECK(context, call(machine, function, fine, 1, &result, 1) == call_status_t::returned && trap_message(machine).length == 0);
    }
    // A trap's message held at the context's destruction is freed with it.
    const value_t twelve[] = {_int32(12)};
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("guard"), _signature(ONE_INT32, 1, INT32)), twelve, 1, &result, 1) == call_status_t::trapped);
    destroy(machine);
    // The refusals, a context on its own allocator each, refusing its allocation `refused` from its making on, until
    // the run reaches no refusal.
    bool lost = false;
    bool sound = true;
    for (uint64_t refused = 1; refused < 1000 && sound; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        context_t *held = create_context({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
        call_status_t status = call_status_t::none;
        if (held)
        {
            status = call(held, find(program, text_of("guard"), _signature(ONE_INT32, 1, INT32)), twelve, 1, &result, 1);
        }
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (held)
        {
            trap_t raised = trap(held);
            bool whole = same_text(trap_message(held), "n is 12") && !trap_message_lost(held);
            bool dropped = trap_message(held).length == 0 && trap_message_lost(held);
            bool out = raised.kind == trap_kind_t::out_of_memory && reached;
            sound = status == call_status_t::trapped && (out || (raised.kind == trap_kind_t::assertion_failed && (whole || (dropped && reached))));
            lost = lost || dropped;
            if (!sound)
            {
                printf("refusing allocation %llu of a context's: called %u, trap %u, lost %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(status), static_cast<uint32_t>(raised.kind), static_cast<uint32_t>(trap_message_lost(held)));
            }
            destroy(held);
        }
        sound = sound && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, sound && lost);
    destroy(program);
    destroy(compiler);
}

// The strings W6's cases build: `build` appends n pieces in a loop, `broken` traps with a message made at run time.
static const char _STRINGS_PROGRAM[] = "build :: function(n int) int {\n    text := \"\"\n    for index in 0 ..< n {\n        text += \"{index},\"\n    }\n    return text.length()\n}\n\n"
                                       "broken :: function(n int) int {\n    assert(n < 0, \"made {n}\")\n    return n\n}\n";

void a_run_allocator_holds_the_runs_strings(test::context_t *context)
{
    // W6: a call's run allocator gives every string the run makes and gets each back by the time the call returns or
    // traps; the context's allocator gives none of them, only a trap's message, copied into it.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, _STRINGS_PROGRAM, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t held = {.parent = context->allocator};
    core::tracking_allocator_t run = {.parent = context->allocator};
    context_t *machine = create_context({.allocator = core::allocator_of(&held), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    function_t build = find(program, text_of("build"), _signature(ONE_INT32, 1, INT32));
    function_t broken = find(program, text_of("broken"), _signature(ONE_INT32, 1, INT32));
    const value_t fifty[] = {_int32(50)};
    value_t result = {};
    // A first call grows the frames' memory as it needs; the second, the same, needs none of the context's.
    PYCO_SCRIPT_CHECK(context, call(machine, build, fifty, 1, &result, 1, {.run_allocator = core::allocator_of(&run), .step_budget = 0}) == call_status_t::returned && result.as.int32 == 140);
    uint64_t context_made = core::allocation_count(&held);
    uint64_t run_made = core::allocation_count(&run);
    PYCO_SCRIPT_CHECK(context, call(machine, build, fifty, 1, &result, 1, {.run_allocator = core::allocator_of(&run), .step_budget = 0}) == call_status_t::returned && result.as.int32 == 140);
    PYCO_SCRIPT_CHECK(context, core::allocation_count(&held) == context_made && core::allocation_count(&run) > run_made && core::live_count(&run) == 0);
    // A trap gives every string back to the run's allocator, and its message is the context's: one allocation.
    const value_t five[] = {_int32(5)};
    PYCO_SCRIPT_CHECK(context, call(machine, broken, five, 1, &result, 1, {.run_allocator = core::allocator_of(&run), .step_budget = 0}) == call_status_t::trapped && same_text(trap_message(machine), "made 5"));
    PYCO_SCRIPT_CHECK(context, core::allocation_count(&held) == context_made + 1 && core::live_count(&run) == 0);
    // Without one, the context's allocator is the run's.
    run_made = core::allocation_count(&run);
    PYCO_SCRIPT_CHECK(context, call(machine, build, fifty, 1, &result, 1) == call_status_t::returned && result.as.int32 == 140);
    PYCO_SCRIPT_CHECK(context, core::allocation_count(&run) == run_made && core::allocation_count(&held) > context_made + 1);
    destroy(machine);
    PYCO_SCRIPT_CHECK(context, core::live_count(&held) == 0 && core::error_count(&held) == 0 && core::error_count(&run) == 0);
    core::destroy(&held);
    core::destroy(&run);
    destroy(program);
    destroy(compiler);
}

void an_arena_caps_a_runs_strings(test::context_t *context)
{
    // W6: the header's arena as a call's run allocator: a run within its buffer returns, one past it traps with
    // out_of_memory, a reset lets the next call reuse the whole buffer, and a trap's message, copied into the
    // context's allocator, stays whole when the arena is reset and its buffer overwritten.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, _STRINGS_PROGRAM, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    function_t build = find(program, text_of("build"), _signature(ONE_INT32, 1, INT32));
    function_t broken = find(program, text_of("broken"), _signature(ONE_INT32, 1, INT32));
    static uint64_t buffer[512]; // 4 KB
    arena_t arena = {};
    initialize(&arena, buffer, sizeof(buffer));
    value_t result = {};
    const value_t fifty[] = {_int32(50)};
    PYCO_SCRIPT_CHECK(context, call(machine, build, fifty, 1, &result, 1, {.run_allocator = allocator_of(&arena), .step_budget = 0}) == call_status_t::returned && result.as.int32 == 140 && arena.used > 0 && arena.used <= sizeof(buffer));
    // 5,000 pieces take some 24 KB, past the cap.
    const value_t many[] = {_int32(5000)};
    reset(&arena);
    PYCO_SCRIPT_CHECK(context, arena.used == 0);
    PYCO_SCRIPT_CHECK(context, call(machine, build, many, 1, &result, 1, {.run_allocator = allocator_of(&arena), .step_budget = 0}) == call_status_t::trapped && trap(machine).kind == trap_kind_t::out_of_memory);
    reset(&arena);
    const value_t seven[] = {_int32(7)};
    PYCO_SCRIPT_CHECK(context, call(machine, broken, seven, 1, &result, 1, {.run_allocator = allocator_of(&arena), .step_budget = 0}) == call_status_t::trapped && trap(machine).kind == trap_kind_t::assertion_failed);
    reset(&arena);
    memset(buffer, 0xAB, sizeof(buffer));
    PYCO_SCRIPT_CHECK(context, same_text(trap_message(machine), "made 7"));
    PYCO_SCRIPT_CHECK(context, call(machine, build, fifty, 1, &result, 1, {.run_allocator = allocator_of(&arena), .step_budget = 0}) == call_status_t::returned && result.as.int32 == 140);
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

void an_arena_keeps_the_allocator_contract(test::context_t *context)
{
    // The arena alone: each block aligned as asked and within the buffer, refused past it with nothing taken, the last
    // block grown and shrunk in place, another moved with its bytes, a free giving nothing back, a reset everything,
    // and an arena of no buffer refusing all.
    alignas(16) static uint8_t buffer[256];
    arena_t arena = {};
    initialize(&arena, buffer, sizeof(buffer));
    const allocator_t *allocator = allocator_of(&arena);
    uint8_t *first = static_cast<uint8_t *>(allocator->allocate(allocator->user_data, 3, 1));
    uint8_t *second = static_cast<uint8_t *>(allocator->allocate(allocator->user_data, 8, 8));
    uint8_t *third = static_cast<uint8_t *>(allocator->allocate(allocator->user_data, 4, 16));
    PYCO_SCRIPT_CHECK(context, first == buffer && second == buffer + 8 && third == buffer + 16 && arena.used == 20);
    memcpy(third, "abcd", 4);
    uint8_t *grown = static_cast<uint8_t *>(allocator->reallocate(allocator->user_data, third, 4, 100, 16));
    PYCO_SCRIPT_CHECK(context, grown == third && arena.used == 116 && memcmp(grown, "abcd", 4) == 0);
    uint8_t *shrunk = static_cast<uint8_t *>(allocator->reallocate(allocator->user_data, grown, 100, 10, 16));
    PYCO_SCRIPT_CHECK(context, shrunk == third && arena.used == 26);
    memcpy(second, "12345678", 8);
    uint8_t *moved = static_cast<uint8_t *>(allocator->reallocate(allocator->user_data, second, 8, 16, 8));
    PYCO_SCRIPT_CHECK(context, moved == buffer + 32 && memcmp(moved, "12345678", 8) == 0 && arena.used == 48);
    allocator->free(allocator->user_data, moved, 16, 8);
    PYCO_SCRIPT_CHECK(context, arena.used == 48);
    PYCO_SCRIPT_CHECK(context, allocator->allocate(allocator->user_data, 209, 1) == nullptr && arena.used == 48);
    PYCO_SCRIPT_CHECK(context, allocator->reallocate(allocator->user_data, moved, 16, 225, 8) == nullptr && arena.used == 48);
    PYCO_SCRIPT_CHECK(context, allocator->allocate(allocator->user_data, 208, 1) == buffer + 48 && arena.used == 256);
    PYCO_SCRIPT_CHECK(context, allocator->allocate(allocator->user_data, 1, 1) == nullptr);
    reset(&arena);
    PYCO_SCRIPT_CHECK(context, arena.used == 0 && allocator->allocate(allocator->user_data, 256, 8) == buffer);
    arena_t none = {};
    initialize(&none, nullptr, 64);
    PYCO_SCRIPT_CHECK(context, allocator_of(&none)->allocate(allocator_of(&none)->user_data, 1, 1) == nullptr);
}

void a_trap_after_multibyte_characters_renders_the_diagnostics_column(test::context_t *context)
{
    // R15: a trap on a line with two characters of two bytes before it has the column a diagnostic at its range shows,
    // in code points, as source::position counts it in the compiler's registry, not the byte's.
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    const value_t zero[] = {_int32(0)};
    value_t result = {};
    PYCO_SCRIPT_REQUIRE(context, call(calls.machine, find(calls.program, text_of("wide"), _signature(ONE_INT32, 1, INT32)), zero, 1, &result, 1) == call_status_t::trapped);
    source::range_t range = calls.machine->machine.trap_range;
    source::position_t start = source::position(&calls.compiler->registry, range.start);
    source::position_t end = source::position(&calls.compiler->registry, range.end);
    uint32_t line_start = source::line_starts(&calls.compiler->registry, start.file).data[start.line - 1];
    uint32_t byte_column = start.offset - line_start + 1;
    trap_t trapped = trap(calls.machine);
    PYCO_SCRIPT_CHECK(context, trapped.position.line == 45 && trapped.position.line == start.line && trapped.position.column == start.column && trapped.position.end_line == end.line && trapped.position.end_column == end.column);
    PYCO_SCRIPT_CHECK(context, byte_column == start.column + 2);
    _close(&calls);
}

static void _interrupt_soon(void *argument)
{
    test::sleep_microseconds(20 * 1000);
    interrupt(static_cast<context_t *>(argument));
}

void an_interrupt_from_another_thread_stops_a_run(test::context_t *context)
{
    // R9: with no budget, `forever` runs until another thread interrupts it, which traps it with budget_exhausted at
    // its next step; sent before the entry starts, its first step. The trap consumes it, so the next call returns.
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    test::thread_t thread = {};
    PYCO_SCRIPT_REQUIRE(context, test::start_thread(&thread, _interrupt_soon, calls.machine));
    value_t result = {};
    call_status_t status = call(calls.machine, find(calls.program, text_of("forever"), _signature(nullptr, 0, INT32)), nullptr, 0, &result, 1);
    test::join_thread(&thread);
    PYCO_SCRIPT_CHECK(context, status == call_status_t::trapped && trap(calls.machine).kind == trap_kind_t::budget_exhausted);
    // Sent between entries, it traps the next at the entry's own step, which is placed at the function's name (R15).
    function_t spin = find(calls.program, text_of("spin"), _signature(ONE_INT32, 1, INT32));
    const value_t three[] = {_int32(3)};
    interrupt(calls.machine);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, spin, three, 1, &result, 1) == call_status_t::trapped && trap_frame_count(calls.machine) == 1);
    trap_t at_entry = trap(calls.machine);
    PYCO_SCRIPT_CHECK(context, at_entry.kind == trap_kind_t::budget_exhausted && same_text(at_entry.function, "spin") && same_text(at_entry.position.file, "main.pyco") && at_entry.position.line == 30 && at_entry.position.column == 1);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, spin, three, 1, &result, 1) == call_status_t::returned && result.as.int32 == 3);
    _close(&calls);
}

// One program shared by threads (pyco_script.h: a program is immutable and shared across threads, a context one
// thread's): `work` reads a struct constant and makes and sorts an array, a map and a string, so each run reads the
// program's constants, records and code while the other thread's does.
static const char *const SHARED = "pair :: struct { name string, count int }\nBASE :: pair { .name = \"base\", .count = 3 }\n\n"
                                  "work :: function(seed int) int {\n    values := [seed]\n    for i in 0 ..< 300 {\n        values.push((i * 7919 + seed) % 1009)\n    }\n"
                                  "    values.sort()\n    counts := [int: int]{}\n    for v in values {\n        counts[v % 17] = (counts[v % 17] ?? 0) + 1\n    }\n"
                                  "    held := BASE\n    for i in 0 ..< 50 {\n        held.name += \"x\"\n    }\n"
                                  "    return values[0] + values[values.length() - 1] + counts.length() + held.name.length() + held.count + seed\n}\n";

struct _shared_t
{
    function_t work;
    const int32_t *expected; // `work(seed)` for each seed, run alone first
    uint32_t seeds;
    uint32_t rounds;
    uint32_t wrong; // runs that did not return their expected result
};

// Calls `work` for every seed, `rounds` times, on a context of its own, its allocator the heap by name (thread-safe,
// unlike the case's tracking allocator).
static void _work_rounds(void *argument)
{
    _shared_t *shared = static_cast<_shared_t *>(argument);
    context_t *machine = create_context({.allocator = heap_allocator(), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    if (machine == nullptr)
    {
        shared->wrong = shared->seeds * shared->rounds;
        return;
    }
    for (uint32_t round = 0; round < shared->rounds; round++)
    {
        for (uint32_t seed = 0; seed < shared->seeds; seed++)
        {
            const value_t argument_value[] = {_int32(static_cast<int32_t>(seed))};
            value_t result = {};
            bool right = call(machine, shared->work, argument_value, 1, &result, 1) == call_status_t::returned && result.type == value_type_t::int32 && result.as.int32 == shared->expected[seed];
            shared->wrong += right ? 0 : 1;
        }
    }
    destroy(machine);
}

void one_program_runs_on_two_threads_at_once(test::context_t *context)
{
    // AQ508: the header's promise held, two threads each calling one program on a context of its own at once, every
    // result the one a run alone gives. The sanitize preset sees a race between the two, should a run write anything
    // the program or another context holds.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, SHARED);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    function_t work = find(program, text_of("work"), _signature(ONE_INT32, 1, INT32));
    PYCO_SCRIPT_REQUIRE(context, work._program != nullptr);
    constexpr uint32_t SEEDS = 16;
    int32_t expected[SEEDS] = {};
    context_t *alone = create_context({.allocator = heap_allocator(), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, alone != nullptr);
    bool ran = true;
    for (uint32_t seed = 0; seed < SEEDS; seed++)
    {
        const value_t argument_value[] = {_int32(static_cast<int32_t>(seed))};
        value_t result = {};
        ran = ran && call(alone, work, argument_value, 1, &result, 1) == call_status_t::returned && result.type == value_type_t::int32;
        expected[seed] = result.as.int32;
    }
    destroy(alone);
    PYCO_SCRIPT_CHECK(context, ran);
    _shared_t first = {.work = work, .expected = expected, .seeds = SEEDS, .rounds = 40, .wrong = 0};
    _shared_t second = first;
    test::thread_t thread = {};
    bool started = test::start_thread(&thread, _work_rounds, &first);
    PYCO_SCRIPT_CHECK(context, started);
    _work_rounds(&second);
    if (started)
    {
        test::join_thread(&thread);
    }
    if (first.wrong != 0 || second.wrong != 0)
    {
        printf("runs not returning their result alone's: %u on the thread, %u on the case's\n", first.wrong, second.wrong);
    }
    PYCO_SCRIPT_CHECK(context, first.wrong == 0 && second.wrong == 0);
    destroy(program);
    destroy(compiler);
}

// A program of two files: `first` in the root calls alpha's `divide`, which no host can call (20).
static const api_file_t TWO_FILES[] = {
    {"main.pyco", "import alpha\n\nfirst :: function(d int) int {\n    return alpha.divide(d) + 1\n}\n\nmain :: function() int {\n    return 0\n}\n"},
    {"alpha.pyco", "export divide :: function(d int) int {\n    return 10 / d\n}\n"},
};

void a_trap_inside_a_built_in_value_is_its_callers(test::context_t *context)
{
    // plans/006-abstraction 01 R23, R24: `abs` made a function value traps inside its made function, which has no
    // source: trap() is the innermost frame with one, the call through the value in `apply`; the frames keep `abs`,
    // named alone with no place, above it; render_trap writes it by its name. With debug info and without.
    static const char PROGRAM[] = "apply :: function(value int, transform function(int) int) int {\n    return transform(value)\n}\n\n"
                                  "absolute :: function(value int) int {\n    return apply(value, abs)\n}\n";
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
        program_t *program = compile_printed(compiler, PROGRAM, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = debug == 0, .warnings_as_errors = false});
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
        PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
        const value_t least[] = {_int32(INT32_MIN)};
        value_t result = {};
        PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("absolute"), _signature(ONE_INT32, 1, INT32)), least, 1, &result, 1) == call_status_t::trapped);
        trap_t reported = trap(machine);
        PYCO_SCRIPT_CHECK(context, reported.kind == trap_kind_t::integer_overflow && same_text(reported.function, "apply") && reported.has_source);
        PYCO_SCRIPT_CHECK(context, debug == 0 || (reported.position.line == 2 && same_text(reported.position.file, "main.pyco")));
        PYCO_SCRIPT_REQUIRE(context, trap_frame_count(machine) == 3);
        trap_t made = trap_frame(machine, 0);
        PYCO_SCRIPT_CHECK(context, same_text(made.function, "abs") && !made.has_source && made.offset == 0 && made.position.line == 0 && made.position.file.length == 0);
        PYCO_SCRIPT_CHECK(context, same_text(trap_frame(machine, 1).function, "apply") && same_text(trap_frame(machine, 2).function, "absolute"));
        text_t rendered = render_trap(machine);
        char expected[256];
        if (debug == 1)
        {
            snprintf(expected, sizeof(expected), "integer_overflow in abs\n  called from apply at main.pyco:2:12\n  called from absolute at main.pyco:6:12\n");
        }
        else
        {
            snprintf(expected, sizeof(expected), "integer_overflow in abs\n  called from apply at offset %u\n  called from absolute at offset %u\n", trap_frame(machine, 1).offset, trap_frame(machine, 2).offset);
        }
        if (!same_text(rendered, expected))
        {
            printf("rendered: %.*s\n", static_cast<int>(rendered.length), rendered.data);
        }
        PYCO_SCRIPT_CHECK(context, same_text(rendered, expected));
        destroy(machine);
        destroy(program);
        destroy(compiler);
    }
    // A module's built-in is named with its module (R22): `strings.repeat` trapping on a negative count.
    static const char REPEATED[] = "import strings\n\nmake :: function(count int, build function(string, int) string) int {\n    return build(\"ab\", count).length()\n}\n\n"
                                   "repeated :: function(count int) int {\n    return make(count, strings.repeat)\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, REPEATED, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    const value_t negative[] = {_int32(-1)};
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("repeated"), _signature(ONE_INT32, 1, INT32)), negative, 1, &result, 1) == call_status_t::trapped);
    text_t rendered = render_trap(machine);
    if (!_holds(rendered, " in strings.repeat\n  called from make at main.pyco:4:12\n"))
    {
        printf("rendered: %.*s\n", static_cast<int>(rendered.length), rendered.data);
    }
    PYCO_SCRIPT_CHECK(context, _holds(rendered, " in strings.repeat\n  called from make at main.pyco:4:12\n"));
    destroy(program);
    // An inline function's frame is named by its enclosing function and its `function` word's place (R7), and has
    // a place of its own.
    static const char DIVIDED[] = "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\n"
                                  "divided :: function(divisor int) int {\n    return apply(12, function(value int) int { return value / divisor })\n}\n";
    program = compile_printed(compiler, DIVIDED, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const value_t zero[] = {_int32(0)};
    PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("divided"), _signature(ONE_INT32, 1, INT32)), zero, 1, &result, 1) == call_status_t::trapped);
    rendered = render_trap(machine);
    if (!_holds(rendered, "division_by_zero in divided.function@6:22 at main.pyco:6:61\n  called from apply at main.pyco:2:12\n  called from divided at main.pyco:6:12\n"))
    {
        printf("rendered: %.*s\n", static_cast<int>(rendered.length), rendered.data);
    }
    PYCO_SCRIPT_CHECK(context, _holds(rendered, "division_by_zero in divided.function@6:22 at main.pyco:6:61\n  called from apply at main.pyco:2:12\n  called from divided at main.pyco:6:12\n"));
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

void a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden(test::context_t *context)
{
    // R15: a trap in alpha.pyco is placed in that file, and the frame that called it in main.pyco, each frame's file
    // its own path of the block's. V8: a handle naming a function no host can call, as `find` never gives, is
    // mismatched, and nothing runs.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr && machine != nullptr);
    const api_files_t files = {TWO_FILES, PYCO_SCRIPT_COUNT_OF(TWO_FILES)};
    program_t *program = nullptr;
    PYCO_SCRIPT_REQUIRE(context, compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &program) == compiled_t::compiled);
    const value_t zero[] = {_int32(0)};
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("first"), _signature(ONE_INT32, 1, INT32)), zero, 1, &result, 1) == call_status_t::trapped);
    PYCO_SCRIPT_CHECK_EQUAL(context, trap_frame_count(machine), 2u);
    if (trap_frame_count(machine) == 2)
    {
        trap_t inner = trap_frame(machine, 0);
        trap_t outer = trap_frame(machine, 1);
        PYCO_SCRIPT_CHECK(context, inner.kind == trap_kind_t::division_by_zero && same_text(inner.position.file, "alpha.pyco") && inner.position.line == 2 && inner.position.column == 15);
        PYCO_SCRIPT_CHECK(context, same_text(outer.function, "first") && same_text(outer.position.file, "main.pyco") && outer.position.line == 4 && outer.position.column == 12);
    }
    // The hidden function by its index, which only the library's own view of the block gives.
    const bytecode::program_t *block = bytecode::program(&program->verified);
    uint32_t hidden = UINT32_MAX;
    for (uint32_t index = 0; index < bytecode::function_count(block); index++)
    {
        uint32_t found = 0;
        hidden = bytecode::find(block, bytecode::function(block, index).name, &found) ? hidden : index;
    }
    PYCO_SCRIPT_REQUIRE(context, hidden != UINT32_MAX && bytecode::function(block, hidden).parameters.count == 1);
    uint64_t steps = machine->machine.steps;
    PYCO_SCRIPT_CHECK(context, call(machine, function_t{._program = program, ._index = hidden}, zero, 1, &result, 1) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK_EQUAL(context, machine->machine.steps, steps);
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

void limits_change_between_entries(test::context_t *context)
{
    // A budget of 10 stops spin(100), and none lets it return; a recursion limit of 2 stops outer, which nests three;
    // 0 restores each default.
    _calls_t calls = {};
    PYCO_SCRIPT_REQUIRE(context, _open(context, true, &calls));
    function_t spin = find(calls.program, text_of("spin"), _signature(ONE_INT32, 1, INT32));
    function_t outer = find(calls.program, text_of("outer"), _signature(ONE_INT32, 1, INT32));
    const value_t hundred[] = {_int32(100)};
    const value_t one[] = {_int32(1)};
    value_t result = {};
    set_limits(calls.machine, 0, 10);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, spin, hundred, 1, &result, 1) == call_status_t::trapped && trap(calls.machine).kind == trap_kind_t::budget_exhausted);
    set_limits(calls.machine, 2, 0);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, spin, hundred, 1, &result, 1) == call_status_t::returned && result.as.int32 == 100);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, outer, one, 1, &result, 1) == call_status_t::trapped && trap(calls.machine).kind == trap_kind_t::stack_overflow);
    set_limits(calls.machine, 0, 0);
    PYCO_SCRIPT_CHECK(context, call(calls.machine, outer, one, 1, &result, 1) == call_status_t::returned && result.as.int32 == 12);
    _close(&calls);
}

// Whether a refused compile lists nothing (AQ580): no diagnostic, an empty text, and the JSON's empty list. What was
// reported before the refusal may be short or follow from it.
static bool _lists_nothing(compiler_t *compiler)
{
    bool nothing = diagnostic_count(compiler) == 0 && diagnostic(compiler, 0).code.length == 0 && diagnostics_text(compiler).length == 0 &&
                   same_text(diagnostics_json(compiler), "{\n  \"version\": 1,\n  \"diagnostics\": []\n}\n");
    if (!nothing)
    {
        printf("a refused compile lists %u diagnostics\n", diagnostic_count(compiler));
    }
    return nothing;
}

void a_refusal_anywhere_in_the_api_ends_clean(test::context_t *context)
{
    // R2's sweep across the API: each allocation of a compiler's, a compile's, a context's and a call's refused in
    // turn ends as a null context, `refused`, or a trap with out_of_memory, and the rest as the whole; nothing leaks.
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 1000000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        const allocator_t *allocator = core::allocator_of(&tracking);
        compiler_t *compiler = create_compiler({.allocator = allocator});
        program_t *program = nullptr;
        compiled_t compiled = compiled_t::none;
        if (compiler)
        {
            // With an interface (plans/006-abstraction 02): a member's parameters, a conversion and its table, a
            // built-in type's satisfaction (R16) and a member call, so a refusal reaches each, AQ444's included.
            const api_file_t file = {"main.pyco", "shape :: interface {\n    area :: function(scale int, &mutable seen int) int,\n}\n\nsized :: interface {\n    length :: function() int,\n}\n\n"
                                                  "square :: struct { side int }\n\nsquare.area :: function(scale int, &mutable seen int) int {\n    seen += 1\n    return this.side * scale\n}\n\n"
                                                  "add :: function(a int, b int) int {\n    item := shape(square { .side = a })\n    seen := 0\n    text := sized(\"ab\")\n"
                                                  "    return item.area(1, &mutable seen) + b + text.length() - seen - 1\n}\n"};
            const api_files_t files = {&file, 1};
            compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &program);
        }
        context_t *machine = program ? create_context({.allocator = allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0}) : nullptr;
        call_status_t status = call_status_t::none;
        value_t result = {};
        if (machine)
        {
            const value_t two[] = {_int32(2), _int32(3)};
            status = call(machine, find(program, text_of("add"), _signature(TWO_INT32, 2, INT32)), two, 2, &result, 1);
        }
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            bool trapped = status == call_status_t::trapped && trap(machine).kind == trap_kind_t::out_of_memory;
            clean = !compiler || (compiled == compiled_t::refused && _lists_nothing(compiler)) || (program && !machine) || trapped;
        }
        else
        {
            clean = status == call_status_t::returned && result.as.int32 == 5;
        }
        if (!clean)
        {
            printf("refusing allocation %llu of the API's: compiled %u, called %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(compiled), static_cast<uint32_t>(status));
        }
        destroy(machine);
        destroy(program);
        destroy(compiler);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    printf("the API's refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
}

// A host's listing that goes on past `found`'s false and answers true, as a careless host may: each file of `gfx/`.
static bool _careless_list(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path))
{
    const api_files_t *files = static_cast<const api_files_t *>(user_data);
    for (uint32_t index = 1; index < files->count && directory.length == 3 && memcmp(directory.data, "gfx", 3) == 0; index++)
    {
        PYCO_SCRIPT_UNUSED(found(list, text_of(files->files[index].path))); // careless: a false is not heeded
    }
    for (uint32_t index = 0; index < files->count && directory.length == 0; index++)
    {
        if (strchr(files->files[index].path, '/') == nullptr)
        {
            PYCO_SCRIPT_UNUSED(found(list, text_of(files->files[index].path)));
        }
    }
    return true;
}

void a_refused_listing_ends_the_compile_refused_whatever_the_host_answers(test::context_t *context)
{
    // A listed path the compiler could not keep is its refusal, not only `found`'s answer, so a host that lists on and
    // answers true still has the compile refused, never a module short of a file (plans/003 10, AQ34's class). Ten
    // files in `gfx/`, so the listing's paths grow past their first eight.
    static const api_file_t FILES[] = {
        {"main.pyco", "import gfx\n\nmain :: function() int {\n    return gfx.A0 + gfx.A9\n}\n"},
        {"gfx/a0.pyco", "export A0 :: 0\n"},
        {"gfx/a1.pyco", "export A1 :: 1\n"},
        {"gfx/a2.pyco", "export A2 :: 2\n"},
        {"gfx/a3.pyco", "export A3 :: 3\n"},
        {"gfx/a4.pyco", "export A4 :: 4\n"},
        {"gfx/a5.pyco", "export A5 :: 5\n"},
        {"gfx/a6.pyco", "export A6 :: 6\n"},
        {"gfx/a7.pyco", "export A7 :: 7\n"},
        {"gfx/a8.pyco", "export A8 :: 8\n"},
        {"gfx/a9.pyco", "export A9 :: 9\n"},
    };
    const api_files_t files = {FILES, PYCO_SCRIPT_COUNT_OF(FILES)};
    source_files_t source = source_files(&files);
    source.list = _careless_list;
    const compile_options_t options = {.root = text_of("main.pyco"), .files = source, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false};
    bool clean = true;
    uint64_t refused = 0;
    for (; refused < 1000000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        compiler_t *compiler = create_compiler({.allocator = core::allocator_of(&tracking)});
        program_t *program = nullptr;
        compiled_t compiled = compiler ? compile(compiler, options, &program) : compiled_t::none;
        bool reached = refused > 0 && refused <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        clean = reached ? !compiler || (compiled == compiled_t::refused && _lists_nothing(compiler)) : compiled == compiled_t::compiled;
        if (!clean)
        {
            printf("refusing allocation %llu of a careless host's compile: compiled %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(compiled));
        }
        destroy(program);
        destroy(compiler);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (refused > 0 && !reached)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && refused > 10);
}

void a_refusal_anywhere_in_a_failing_compile_ends_clean(test::context_t *context)
{
    // plans/003 10 R7, found by its refusal fuzz: compiles that end with errors, each allocation refused in turn, end
    // `refused` (or with no compiler) wherever the refusal falls, and as the whole compile does past it, nothing
    // leaked. One reaches E0206's rename, whose refused text was once taken for a name no rename fixes; one makes 24
    // untyped floats and casts the last 8 with bit_cast, so the details' growth past 16, refused once its constants'
    // succeeded, was once followed by a read past the details; one reports E0505, which, refused, was once lost with
    // the compile built on; one is the parser's, its first error with a fix (AQ580: a refusal after it left the list
    // unfinished, and reading the fix's edits read null); and one compiles with a warning, listed before the program is
    // made.
    static const struct
    {
        const char *text;
        compiled_t whole;
    } PROGRAMS[] = {
        {"max_health :: 100\n\nmain :: function() int {\n    return max_health\n}\n", compiled_t::failed},
        {"F0 :: 0.5\nF1 :: 1.5\nF2 :: 2.5\nF3 :: 3.5\nF4 :: 4.5\nF5 :: 5.5\nF6 :: 6.5\nF7 :: 7.5\nF8 :: 8.5\nF9 :: 9.5\nF10 :: 10.5\nF11 :: 11.5\nF12 :: 12.5\nF13 :: 13.5\nF14 :: 14.5\nF15 :: 15.5\nF16 :: 16.5\nF17 :: 17.5\nF18 :: 18.5\nF19 :: 19.5\nF20 :: 20.5\nF21 :: 21.5\nF22 :: 22.5\nF23 :: 23.5\nB16 :: bit_cast[int64](F16)\nB17 :: bit_cast[int64](F17)\nB18 :: bit_cast[int64](F18)\nB19 :: bit_cast[int64](F19)\nB20 :: bit_cast[int64](F20)\nB21 :: bit_cast[int64](F21)\nB22 :: bit_cast[int64](F22)\nB23 :: bit_cast[int64](F23)\n\nmain :: function() int64 {\n    return B23\n}\n", compiled_t::failed},
        {"main :: function() int {\n    return int()\n}\n", compiled_t::failed},
        {"main :: function() int {\n    let place = 1;\n    return place\n}\n", compiled_t::failed},
        {"main :: function() int {\n    held := 1\n    return 2\n}\n", compiled_t::compiled},
    };
    uint64_t swept = 0;
    for (const auto &program_case : PROGRAMS)
    {
        const char *text = program_case.text;
        compiled_t whole = compiled_t::none;
        bool clean = true;
        for (uint64_t refused = 0; refused < 1000000 && clean; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
            compiler_t *compiler = create_compiler({.allocator = core::allocator_of(&tracking)});
            program_t *program = nullptr;
            compiled_t compiled = compiler ? compile_text(compiler, text_of(text), {}, &program) : compiled_t::none;
            bool reached = refused > 0 && refused <= core::allocation_count(&tracking);
            tracking.fail_at = 0;
            whole = refused == 0 ? compiled : whole;
            clean = reached ? !compiler || (compiled == compiled_t::refused && _lists_nothing(compiler)) : compiled == whole;
            if (!clean)
            {
                printf("refusing allocation %llu of `%s`'s compile: compiled %u, the whole compile %u\n", static_cast<unsigned long long>(refused), text, static_cast<uint32_t>(compiled), static_cast<uint32_t>(whole));
            }
            destroy(program);
            destroy(compiler);
            clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
            core::destroy(&tracking);
            swept += refused > 0 ? 1 : 0;
            if (refused > 0 && !reached)
            {
                break;
            }
        }
        PYCO_SCRIPT_CHECK(context, clean && whole == program_case.whole);
    }
    printf("the API's refusal sweep of failing compiles: %llu allocations refused in turn\n", static_cast<unsigned long long>(swept));
}

// Each allocation of `text`'s compile refused in turn: each refusal ends `refused` (or with no compiler), and past the
// last the compile ends as it does unrefused, `compiled` or, for a construct beyond the subset, `unsupported`; nothing
// leaked. The count of allocations refused is added to `swept`.
static bool _compile_refused_in_turn(test::context_t *context, const char *text, uint64_t *swept)
{
    compiled_t whole = compiled_t::none;
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        whole = compiler ? compile_text(compiler, text_of(text), {}, &program) : compiled_t::none;
        destroy(program);
        destroy(compiler);
    }
    bool clean = whole == compiled_t::compiled || whole == compiled_t::unsupported;
    if (!clean)
    {
        printf("the unrefused compile of this program ends %u:\n%s\n", static_cast<uint32_t>(whole), text);
    }
    for (uint64_t refused = 1; refused < 1000000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        compiler_t *compiler = create_compiler({.allocator = core::allocator_of(&tracking)});
        program_t *program = nullptr;
        compiled_t compiled = compiler ? compile_text(compiler, text_of(text), {}, &program) : compiled_t::none;
        bool reached = refused <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        clean = reached ? !compiler || (compiled == compiled_t::refused && _lists_nothing(compiler)) : compiled == whole;
        if (!clean)
        {
            printf("refusing allocation %llu of this compile: compiled %u\n%s\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(compiled), text);
        }
        destroy(program);
        destroy(compiler);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        *swept += 1;
        if (!reached)
        {
            break;
        }
    }
    return clean;
}

// AQ154, found by the generator's refused pass: `?.` on a constant known empty folds to `none` of the optional it
// interns, and a refused interning was folded as if it were one (an assert on sanitize). The IR suite's sweep
// refuses only below a checked model, and the fuzzes draw one refusal an input, so 05-2's checker paths are swept
// here whole, each allocation of the compile refused in turn: a constant's `?.` known empty and known full, on a
// string's methods and a struct's field, chained, beside an interpolation, the methods and the messages. Each
// refusal ends `refused` (or with no compiler), and past the last the compile is whole; nothing leaked.
//
// The type table grows by doubling, so interning allocates only where it grows: a refusal reaches an interning
// only when the table's growth falls on it. Each program with an interning is swept again after 0 to 63 struct
// declarations, each a row, an operand and a hash entry, so the growth points move across each of its
// internings: these programs hold under 64 types, so some count puts every interning on a doubling of each of the
// table's arrays (AQ158), every allocation of every compile refused in turn.
//
// 06-1's checker paths (005/06's Verification) join them: an array literal of each element type, `[]T{}`, an
// element and a slice, an element's store, `push` and `pop`, a by-value loop, `==`, `split`, and a constant's
// element and slice folded. They end `unsupported` until 06-1's lowering, as the whole compile does.
//
// Only a step that folds makes a value of what it interns, and a method's call through `?.` folds only where a constant
// is required (AQ244). So each kind of step that folds is the first to name its optional's type here: a constant's call
// (`HELD`'s `?bool`) and a body's field (`tag`'s `?uint8`). A step whose type stands already interns nothing.
//
// The sweep is split into five cases (plans/005-data 08 R22, AQ269): the messages' program, then each interning
// program's filler counts, the even and the odd, so each part takes well under half its limit on every preset and the
// sweep's allocations are the same in all (129,693 at 08-1, the five parts' printed counts summed).
static const char _PATHS[] = "point :: struct { x int, name ?string, tag uint8 }\nNOTHING :: ?string{}\nWORD :: ?string{} ?? \"ab c\"\nNONE :: ?point{}\nHELD :: NOTHING?.contains(\"b\") ?? true\n\n"
                            "main :: function() int {\n    total := (NOTHING?.length() ?? 7) + (NOTHING?.find(\"a\") ?? 3) + (NOTHING?.trim()?.length() ?? 2)\n"
                            "    total += (NONE?.x ?? 1) + (NONE?.name?.length() ?? 5) + int(NONE?.tag ?? 2)\n    full := ?string{}\n    full = WORD\n"
                            "    total += (full?.find(\"c\") ?? 0) + (if NOTHING?.contains(\"a\") ?? HELD then 1 else 0)\n    return total\n}\n";
static const char _MESSAGES[] = "problem :: enum { negative }\n\ncheck :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.negative\n    }\n    return n\n}\n\n"
                               "main :: function() int {\n    word := \" ab c \"\n    text := \"{word}:{2.5:.2}:{check(2)}\"\n    assert(text.length() > 0, \"made {text.length()} bytes\")\n"
                               "    total := must(check(1), \"checked\") + (text.find(\"ab\") ?? -1)\n    return total + word.trim().length()\n}\n";
static const char _ARRAYS[] = "PRIMES :: [2, 3, 5, 7]\nTHIRD :: PRIMES[2]\nMIDDLE :: PRIMES[1 ..< 3]\npoint :: struct { x int }\n\n"
                             "main :: function() int {\n    items := [1, 2, 3]\n    names := [\"a\", \"b\"]\n    points := [point { .x = 1 }]\n    empty := []float{}\n"
                             "    items[0] = 4\n    items.push(5)\n    last := items.pop()\n    total := items[1] + items[0 ..< 2].length() + last + THIRD + MIDDLE.length()\n"
                             "    for index, name in names {\n        total += index + name.length()\n    }\n    parts := \"a,b\".split(\",\")\n"
                             "    return total + (if items == [4, 2] then 1 else 0) + points.length() + empty.length() + parts.length()\n}\n";

// `program` swept after each count of filler structs of `parity` (0 even, 1 odd) below 64, or once alone when `parity`
// is 2; its allocations refused in turn, printed under `name`.
static void _checker_swept(test::context_t *context, const char *program, uint32_t parity, const char *name)
{
    uint64_t swept = 0;
    bool clean = true;
    if (parity == 2)
    {
        clean = _compile_refused_in_turn(context, program, &swept);
    }
    else
    {
        char text[sizeof(_ARRAYS) + sizeof(_PATHS) + 64 * 32] = {};
        for (uint32_t fillers = parity; fillers < 64 && clean; fillers += 2)
        {
            uint32_t length = 0;
            for (uint32_t filler = 0; filler < fillers; filler++)
            {
                length += static_cast<uint32_t>(snprintf(text + length, sizeof(text) - length, "f%u :: struct { x int }\n", filler));
            }
            snprintf(text + length, sizeof(text) - length, "%s", program);
            clean = _compile_refused_in_turn(context, text, &swept);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    PYCO_SCRIPT_CHECK(context, swept > 100);
    printf("the API's refusal sweep of the checker's paths, %s: %llu allocations refused in turn\n", name, static_cast<unsigned long long>(swept));
}

void a_refusal_in_the_checkers_messages_ends_clean(test::context_t *context)
{
    _checker_swept(context, _MESSAGES, 2, "the messages");
}

void a_refusal_in_the_checkers_optional_paths_ends_clean_at_even_fillers(test::context_t *context)
{
    _checker_swept(context, _PATHS, 0, "the optional paths at even fillers");
}

void a_refusal_in_the_checkers_optional_paths_ends_clean_at_odd_fillers(test::context_t *context)
{
    _checker_swept(context, _PATHS, 1, "the optional paths at odd fillers");
}

void a_refusal_in_the_checkers_array_paths_ends_clean_at_even_fillers(test::context_t *context)
{
    _checker_swept(context, _ARRAYS, 0, "the array paths at even fillers");
}

void a_refusal_in_the_checkers_array_paths_ends_clean_at_odd_fillers(test::context_t *context)
{
    _checker_swept(context, _ARRAYS, 1, "the array paths at odd fillers");
}
