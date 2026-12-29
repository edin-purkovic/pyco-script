// differential/refusals.cpp - a fuzzed input refused once (plans/003 10 R7): compiled, and its `main` called when its
// signature is known, through pyco_script.h as a host does, once to count its allocations, then again with one of them,
// drawn in one of the run's parts (the compile, the context's making, the call), refused. It must end as the API says
// a refusal ends, with nothing leaked. The generator's fuzz and the spec suite's source fuzzes share it.

#include "differential/differential.h"
#include "scalars/scalars.h"
#include "test_host/test_host.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/numbers.h>

#include <string.h>

namespace
{
    // The input's files as a host's source: each listed in the directory its path names.
    bool _list(void *user_data, pyco_script::text_t directory, void *list, bool (*found)(void *list, pyco_script::text_t path))
    {
        const pyco_script::differential::hosted_input_t *input = static_cast<const pyco_script::differential::hosted_input_t *>(user_data);
        pyco_script::core::string_view_t in = {.data = directory.data, .length = directory.length};
        for (uint32_t file = 0; file < input->files.count; file++)
        {
            pyco_script::core::string_view_t path = input->files.data[file].path;
            uint32_t start = in.length > 0 ? in.length + 1 : 0;
            bool inside = in.length == 0 || (path.length > start && pyco_script::core::starts_with(path, in) && path.data[in.length] == '/');
            uint32_t slash = 0;
            bool direct = inside && !pyco_script::core::find(pyco_script::core::slice(path, start, path.length), pyco_script::core::text("/"), &slash);
            if (direct && !found(list, {.data = path.data, .length = path.length}))
            {
                return false;
            }
        }
        return true;
    }

    bool _read(void *user_data, pyco_script::text_t path, pyco_script::text_t *text)
    {
        const pyco_script::differential::hosted_input_t *input = static_cast<const pyco_script::differential::hosted_input_t *>(user_data);
        for (uint32_t file = 0; file < input->files.count; file++)
        {
            if (pyco_script::core::equal(input->files.data[file].path, {.data = path.data, .length = path.length}))
            {
                *text = {.data = input->files.data[file].text.data, .length = input->files.data[file].text.length};
                return true;
            }
        }
        return false;
    }

    // How a hosted compile and call of `main` ended.
    struct hosted_t
    {
        bool compiler;
        pyco_script::compiled_t compiled;
        bool listed; // refused, and it lists a diagnostic all the same (AQ580)
        bool program;
        bool context;
        pyco_script::call_status_t status;
        pyco_script::trap_kind_t trap;
        uint32_t trap_offset;  // the trap's place, its innermost frame's offset in its function's code
        uint32_t trap_function_length; // and its function's name, compared by its bytes
        char trap_function[64];
        uint32_t message_length; // the trap's message, kept when it had one, and whether its copy was refused (R28)
        bool message_lost;
        uint64_t compiled_at; // the allocations made when the compile returned, and when the context was made
        uint64_t context_at;
        pyco_script::value_t results[pyco_script::differential::HOSTED_RESULTS_MOST];
    };

    // A result's canonical bits, as the oracles keep them (core::to_bits), or false for a type no result has.
    bool _bits_of(const pyco_script::value_t &value, uint64_t *bits)
    {
        switch (value.type)
        {
        case pyco_script::value_type_t::boolean:
            *bits = value.as.boolean ? 1 : 0;
            return true;
        case pyco_script::value_type_t::int8:
            *bits = pyco_script::core::to_bits<int8_t>(value.as.int8);
            return true;
        case pyco_script::value_type_t::int16:
            *bits = pyco_script::core::to_bits<int16_t>(value.as.int16);
            return true;
        case pyco_script::value_type_t::int32:
            *bits = pyco_script::core::to_bits<int32_t>(value.as.int32);
            return true;
        case pyco_script::value_type_t::int64:
            *bits = pyco_script::core::to_bits<int64_t>(value.as.int64);
            return true;
        case pyco_script::value_type_t::uint8:
            *bits = pyco_script::core::to_bits<uint8_t>(value.as.uint8);
            return true;
        case pyco_script::value_type_t::uint16:
            *bits = pyco_script::core::to_bits<uint16_t>(value.as.uint16);
            return true;
        case pyco_script::value_type_t::uint32:
            *bits = pyco_script::core::to_bits<uint32_t>(value.as.uint32);
            return true;
        case pyco_script::value_type_t::uint64:
            *bits = pyco_script::core::to_bits<uint64_t>(value.as.uint64);
            return true;
        case pyco_script::value_type_t::float32:
            *bits = pyco_script::core::to_bits<pyco_script::float32_t>(value.as.float32);
            return true;
        case pyco_script::value_type_t::float64:
            *bits = pyco_script::core::to_bits<pyco_script::float64_t>(value.as.float64);
            return true;
        default:
            return false;
        }
    }

    // Whether `bits` are a NaN of a float `type`.
    bool _nan(pyco_script::ir::type_t type, uint64_t bits)
    {
        if (pyco_script::ir::same(type, pyco_script::ir::TYPE_FLOAT32))
        {
            return (bits & 0x7F800000u) == 0x7F800000u && (bits & 0x007FFFFFu) != 0;
        }
        return pyco_script::ir::same(type, pyco_script::ir::TYPE_FLOAT64) && (bits & 0x7FF0000000000000ull) == 0x7FF0000000000000ull && (bits & 0x000FFFFFFFFFFFFFull) != 0;
    }

    // `input` compiled at the tests' compile-time step limit, as the oracle's compile is (AQ675), `main` found by its
    // signature and called under the oracle's limits when the input gives it, everything from `tracking`, then
    // destroyed.
    hosted_t _host(pyco_script::core::tracking_allocator_t *tracking, const pyco_script::differential::hosted_input_t *input)
    {
        const pyco_script::allocator_t *allocator = pyco_script::core::allocator_of(tracking);
        hosted_t hosted = {};
        pyco_script::compiler_t *compiler = pyco_script::create_compiler({.allocator = allocator});
        pyco_script::program_t *compiled = nullptr;
        hosted.compiler = compiler != nullptr;
        if (compiler)
        {
            pyco_script::source_files_t files = {.user_data = const_cast<pyco_script::differential::hosted_input_t *>(input), .list = _list, .read = _read};
            pyco_script::text_t root = {.data = input->files.data[0].path.data, .length = input->files.data[0].path.length};
            hosted.compiled = pyco_script::compile(compiler, {.root = root, .files = files, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false, .compile_time_steps = pyco_script::compile_time::TEST_STEPS, .host = input->host != nullptr ? input->host : pyco_script::test_host::shared()}, &compiled);
            hosted.listed = hosted.compiled == pyco_script::compiled_t::refused && (pyco_script::diagnostic_count(compiler) != 0 || pyco_script::diagnostics_text(compiler).length != 0);
        }
        hosted.program = compiled != nullptr;
        hosted.compiled_at = pyco_script::core::allocation_count(tracking);
        pyco_script::test_host::run_t run = {}; // what the host's functions keep, on the heap whatever is refused
        void *kept = input->hosted != nullptr ? input->hosted->begin(input->hosted->user, 0) : &run;
        // From one register, so the call grows them and allocates, and a refusal can land inside it.
        pyco_script::context_t *context = compiled && input->calls ? pyco_script::create_context({.allocator = allocator, .recursion_limit = 64, .step_budget = 20000, .register_capacity = 1, .user_data = kept}) : nullptr;
        hosted.context = context != nullptr;
        hosted.context_at = pyco_script::core::allocation_count(tracking);
        if (context)
        {
            pyco_script::value_type_t results[pyco_script::differential::HOSTED_RESULTS_MOST] = {};
            for (uint32_t result = 0; result < input->result_count; result++)
            {
                results[result] = static_cast<pyco_script::value_type_t>(input->results[result]._value);
            }
            pyco_script::function_t main = pyco_script::find(compiled, {.data = "main", .length = 4}, {.parameters = nullptr, .parameter_count = 0, .results = results, .result_count = input->result_count});
            hosted.status = pyco_script::call(context, main, nullptr, 0, hosted.results, input->result_count);
            hosted.trap = hosted.status == pyco_script::call_status_t::trapped ? pyco_script::trap(context).kind : pyco_script::trap_kind_t{};
            if (hosted.status == pyco_script::call_status_t::trapped)
            {
                pyco_script::trap_t trap = pyco_script::trap(context);
                hosted.trap_offset = trap.offset;
                hosted.trap_function_length = trap.function.length < sizeof(hosted.trap_function) ? static_cast<uint32_t>(trap.function.length) : static_cast<uint32_t>(sizeof(hosted.trap_function));
                if (hosted.trap_function_length > 0)
                {
                    memcpy(hosted.trap_function, trap.function.data, hosted.trap_function_length);
                }
                hosted.message_length = static_cast<uint32_t>(pyco_script::trap_message(context).length);
                hosted.message_lost = pyco_script::trap_message_lost(context);
            }
        }
        pyco_script::destroy(context);
        pyco_script::test_host::destroy(&run);
        pyco_script::destroy(compiled);
        pyco_script::destroy(compiler);
        return hosted;
    }

    // The whole run's outcome against the oracle's O0 run's (AQ287): the same trap, or returned with the same results.
    // The trap kinds are numbered alike in the IR and the API, as the VM raises the IR's.
    bool _outcome_alike(const pyco_script::differential::hosted_input_t *input, const hosted_t &whole)
    {
        if (input->trap != pyco_script::ir::trap_t::none)
        {
            return whole.status == pyco_script::call_status_t::trapped && static_cast<uint32_t>(whole.trap) == static_cast<uint32_t>(input->trap);
        }
        bool alike = whole.status == pyco_script::call_status_t::returned;
        for (uint32_t result = 0; result < input->result_count && alike; result++)
        {
            uint64_t bits = 0;
            uint64_t wanted = input->result_bits[result];
            alike = _bits_of(whole.results[result], &bits) && (bits == wanted || (_nan(input->results[result], bits) && _nan(input->results[result], wanted)));
        }
        return alike;
    }
} // namespace

bool pyco_script::differential::refuses_cleanly(const allocator_t *allocator, const hosted_input_t *input, uint64_t draw, refusal_report_t *report)
{
    *report = {};
    // On the sanitize preset every push may be the one refused, not only one that finds its array full
    // (`counts_moves`).
    pyco_script::core::tracking_allocator_t counting = {.parent = allocator};
#if PYCO_SCRIPT_MOVED_BELOW
    counting.counts_moves = true;
#endif
    hosted_t whole = _host(&counting, input);
    report->whole = static_cast<uint32_t>(whole.compiled);
    report->allocations = pyco_script::core::allocation_count(&counting);
    bool clean = pyco_script::core::live_count(&counting) == 0 && pyco_script::core::error_count(&counting) == 0;
    pyco_script::core::destroy(&counting);
    if (!clean)
    {
        report->ended = "the whole run leaked";
        return false;
    }
    if (input->compiles && whole.compiled != pyco_script::compiled_t::compiled)
    {
        report->ended = "the whole run doesn't compile, and the oracle's did (AQ777)";
        report->compiled = static_cast<uint32_t>(whole.compiled);
        return false;
    }
    if (input->calls && whole.program && whole.status != pyco_script::call_status_t::returned && whole.status != pyco_script::call_status_t::trapped)
    {
        report->ended = "the whole run's call neither returned nor trapped";
        return false;
    }
    if (input->judged && input->calls && whole.program && !_outcome_alike(input, whole))
    {
        report->ended = "the whole run's outcome is not the oracle's (AQ287)";
        report->compiled = static_cast<uint32_t>(whole.compiled);
        report->status = static_cast<uint32_t>(whole.status);
        return false;
    }
    // One of the run's three parts first, the compile, the context's making or the call, so every part is reached
    // across inputs (the compile makes most of the allocations), then an allocation of it; an empty part, the
    // whole run's.
    uint64_t firsts[3] = {1, whole.compiled_at + 1, whole.context_at + 1};
    uint64_t lasts[3] = {whole.compiled_at, whole.context_at, report->allocations};
    uint32_t part = static_cast<uint32_t>(draw % 3);
    uint64_t first = firsts[part] <= lasts[part] ? firsts[part] : 1;
    uint64_t last = firsts[part] <= lasts[part] ? lasts[part] : (report->allocations > 0 ? report->allocations : 1);
    report->refused_at = first + (draw / 3) % (last - first + 1);
    pyco_script::core::tracking_allocator_t refusing = {.parent = allocator, .fail_at = report->refused_at};
#if PYCO_SCRIPT_MOVED_BELOW
    refusing.counts_moves = true;
#endif
    hosted_t refused = _host(&refusing, input);
    bool reached = report->refused_at <= pyco_script::core::allocation_count(&refusing);
    clean = pyco_script::core::live_count(&refusing) == 0 && pyco_script::core::error_count(&refusing) == 0;
    pyco_script::core::destroy(&refusing);
    // A refusal ends one way: no compiler, the compile `refused`, no context, or the call trapped with out_of_memory;
    // nothing else, so a refusal ignored where it did not matter to this input is still found.
    bool ran_out = refused.status == pyco_script::call_status_t::trapped && refused.trap == pyco_script::trap_kind_t::out_of_memory;
    // Or the unrefused run's own trap, at its own place, its message lost (R28, AQ156): the refusal fell on the copy of
    // the message into the context's allocator, which the trap survives. Only where the unrefused run's trap carried
    // a message, so a lost flag anywhere else, or a lost message with another trap, is still found.
    bool same_trap = whole.status == pyco_script::call_status_t::trapped && refused.status == pyco_script::call_status_t::trapped && refused.trap == whole.trap &&
                     refused.trap_offset == whole.trap_offset && refused.trap_function_length == whole.trap_function_length &&
                     memcmp(refused.trap_function, whole.trap_function, whole.trap_function_length) == 0;
    bool message_lost = same_trap && whole.message_length > 0 && !whole.message_lost && refused.message_length == 0 && refused.message_lost;
    report->ended = !refused.compiler                                      ? "no compiler"
                    : refused.compiled == pyco_script::compiled_t::refused ? "the compile refused"
                    : refused.program && !refused.context && input->calls  ? "no context"
                    : ran_out                                              ? "out_of_memory"
                    : message_lost                                         ? "the trap's message lost"
                                                                           : nullptr;
    if (!clean)
    {
        report->ended = "leaked";
        return false;
    }
    if (!reached || report->ended == nullptr || refused.listed)
    {
        report->ended = !reached ? "the refused allocation never made" : refused.listed ? "a refused compile lists diagnostics (AQ580)"
                                                                                        : "ended otherwise than refused";
        report->compiled = static_cast<uint32_t>(refused.compiled);
        report->status = static_cast<uint32_t>(refused.status);
        return false;
    }
    return true;
}
