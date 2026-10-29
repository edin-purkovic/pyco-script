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
                            "}\n";                                     // 50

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
    // function has: a call is never made with the wrong types (20).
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

// A program of two files: `first` in the root calls alpha's `divide`, which no host can call (20).
static const api_file_t TWO_FILES[] = {
    {"main.pyco", "import alpha\n\nfirst :: function(d int) int {\n    return alpha.divide(d) + 1\n}\n\nmain :: function() int {\n    return 0\n}\n"},
    {"alpha.pyco", "export divide :: function(d int) int {\n    return 10 / d\n}\n"},
};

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
            const api_file_t file = {"main.pyco", "add :: function(a int, b int) int {\n    return a + b\n}\n"};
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
            clean = !compiler || compiled == compiled_t::refused || (program && !machine) || trapped;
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
        clean = reached ? !compiler || compiled == compiled_t::refused : compiled == compiled_t::compiled;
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
    // the compile built on.
    static const char *const FAILING[] = {
        "max_health :: 100\n\nmain :: function() int {\n    return max_health\n}\n",
        "F0 :: 0.5\nF1 :: 1.5\nF2 :: 2.5\nF3 :: 3.5\nF4 :: 4.5\nF5 :: 5.5\nF6 :: 6.5\nF7 :: 7.5\nF8 :: 8.5\nF9 :: 9.5\nF10 :: 10.5\nF11 :: 11.5\nF12 :: 12.5\nF13 :: 13.5\nF14 :: 14.5\nF15 :: 15.5\nF16 :: 16.5\nF17 :: 17.5\nF18 :: 18.5\nF19 :: 19.5\nF20 :: 20.5\nF21 :: 21.5\nF22 :: 22.5\nF23 :: 23.5\nB16 :: bit_cast[int64](F16)\nB17 :: bit_cast[int64](F17)\nB18 :: bit_cast[int64](F18)\nB19 :: bit_cast[int64](F19)\nB20 :: bit_cast[int64](F20)\nB21 :: bit_cast[int64](F21)\nB22 :: bit_cast[int64](F22)\nB23 :: bit_cast[int64](F23)\n\nmain :: function() int64 {\n    return B23\n}\n",
        "main :: function() int {\n    return int()\n}\n",
    };
    uint64_t swept = 0;
    for (const char *text : FAILING)
    {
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
            clean = reached ? !compiler || compiled == compiled_t::refused : compiled == whole;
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
        PYCO_SCRIPT_CHECK(context, clean && whole == compiled_t::failed);
    }
    printf("the API's refusal sweep of failing compiles: %llu allocations refused in turn\n", static_cast<unsigned long long>(swept));
}
