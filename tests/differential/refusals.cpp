// differential/refusals.cpp - a fuzzed input refused once (plans/003 10 R7): compiled, and its `main` called when its
// signature is known, through pyco.h as a host does, once to count its allocations, then again with one of them,
// drawn in one of the run's parts (the compile, the context's making, the call), refused. It must end as the API says
// a refusal ends, with nothing leaked. The generator's fuzz and the spec suite's source fuzzes share it.

#include "differential/differential.h"

#include <pyco/pyco.h>

namespace
{
    // The input's files as a host's source: each listed in the directory its path names.
    bool _list(void *user_data, pyco::text_t directory, void *list, bool (*found)(void *list, pyco::text_t path))
    {
        const pyco::differential::hosted_input_t *input = static_cast<const pyco::differential::hosted_input_t *>(user_data);
        pyco::core::string_view_t in = {.data = directory.data, .length = directory.length};
        for (uint32_t file = 0; file < input->files.count; file++)
        {
            pyco::core::string_view_t path = input->files.data[file].path;
            uint32_t start = in.length > 0 ? in.length + 1 : 0;
            bool inside = in.length == 0 || (path.length > start && pyco::core::starts_with(path, in) && path.data[in.length] == '/');
            uint32_t slash = 0;
            bool direct = inside && !pyco::core::find(pyco::core::slice(path, start, path.length), pyco::core::text("/"), &slash);
            if (direct && !found(list, {.data = path.data, .length = path.length}))
            {
                return false;
            }
        }
        return true;
    }

    bool _read(void *user_data, pyco::text_t path, pyco::text_t *text)
    {
        const pyco::differential::hosted_input_t *input = static_cast<const pyco::differential::hosted_input_t *>(user_data);
        for (uint32_t file = 0; file < input->files.count; file++)
        {
            if (pyco::core::equal(input->files.data[file].path, {.data = path.data, .length = path.length}))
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
        pyco::compiled_t compiled;
        bool program;
        bool context;
        pyco::call_status_t status;
        pyco::trap_kind_t trap;
        uint64_t compiled_at; // the allocations made when the compile returned, and when the context was made
        uint64_t context_at;
        pyco::value_t results[pyco::differential::HOSTED_RESULTS_MOST];
    };

    // `input` compiled, `main` found by its signature and called under the oracle's limits when the input gives it,
    // everything from `tracking`, then destroyed.
    hosted_t _host(pyco::core::tracking_allocator_t *tracking, const pyco::differential::hosted_input_t *input)
    {
        const pyco::allocator_t *allocator = pyco::core::allocator_of(tracking);
        hosted_t hosted = {};
        pyco::compiler_t *compiler = pyco::create_compiler({.allocator = allocator});
        pyco::program_t *compiled = nullptr;
        hosted.compiler = compiler != nullptr;
        if (compiler)
        {
            pyco::source_files_t files = {.user_data = const_cast<pyco::differential::hosted_input_t *>(input), .list = _list, .read = _read};
            pyco::text_t root = {.data = input->files.data[0].path.data, .length = input->files.data[0].path.length};
            hosted.compiled = pyco::compile(compiler, {.root = root, .files = files, .required_entry = {.data = "main", .length = 4}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &compiled);
        }
        hosted.program = compiled != nullptr;
        hosted.compiled_at = pyco::core::allocation_count(tracking);
        // From one register, so the call grows them and allocates, and a refusal can land inside it.
        pyco::context_t *context = compiled && input->calls ? pyco::create_context({.allocator = allocator, .recursion_limit = 64, .step_budget = 20000, .register_capacity = 1}) : nullptr;
        hosted.context = context != nullptr;
        hosted.context_at = pyco::core::allocation_count(tracking);
        if (context)
        {
            pyco::value_type_t results[pyco::differential::HOSTED_RESULTS_MOST] = {};
            for (uint32_t result = 0; result < input->result_count; result++)
            {
                results[result] = static_cast<pyco::value_type_t>(input->results[result]._value);
            }
            pyco::function_t main = pyco::find(compiled, {.data = "main", .length = 4}, {.parameters = nullptr, .parameter_count = 0, .results = results, .result_count = input->result_count});
            hosted.status = pyco::call(context, main, nullptr, 0, hosted.results, input->result_count);
            hosted.trap = hosted.status == pyco::call_status_t::trapped ? pyco::trap(context).kind : pyco::trap_kind_t{};
        }
        pyco::destroy(context);
        pyco::destroy(compiled);
        pyco::destroy(compiler);
        return hosted;
    }
} // namespace

bool pyco::differential::refuses_cleanly(const allocator_t *allocator, const hosted_input_t *input, uint64_t draw, refusal_report_t *report)
{
    *report = {};
    pyco::core::tracking_allocator_t counting = {.parent = allocator};
    hosted_t whole = _host(&counting, input);
    report->allocations = pyco::core::allocation_count(&counting);
    bool clean = pyco::core::live_count(&counting) == 0 && pyco::core::error_count(&counting) == 0;
    pyco::core::destroy(&counting);
    if (!clean)
    {
        report->ended = "the whole run leaked";
        return false;
    }
    if (input->calls && whole.program && whole.status != pyco::call_status_t::returned && whole.status != pyco::call_status_t::trapped)
    {
        report->ended = "the whole run's call neither returned nor trapped";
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
    pyco::core::tracking_allocator_t refusing = {.parent = allocator, .fail_at = report->refused_at};
    hosted_t refused = _host(&refusing, input);
    bool reached = report->refused_at <= pyco::core::allocation_count(&refusing);
    clean = pyco::core::live_count(&refusing) == 0 && pyco::core::error_count(&refusing) == 0;
    pyco::core::destroy(&refusing);
    // A refusal ends one way: no compiler, the compile `refused`, no context, or the call trapped with out_of_memory;
    // nothing else, so a refusal ignored where it did not matter to this input is still found.
    bool ran_out = refused.status == pyco::call_status_t::trapped && refused.trap == pyco::trap_kind_t::out_of_memory;
    report->ended = !refused.compiler                                     ? "no compiler"
                    : refused.compiled == pyco::compiled_t::refused       ? "the compile refused"
                    : refused.program && !refused.context && input->calls ? "no context"
                    : ran_out                                             ? "out_of_memory"
                                                                          : nullptr;
    if (!clean)
    {
        report->ended = "leaked";
        return false;
    }
    if (!reached || report->ended == nullptr)
    {
        report->ended = !reached ? "the refused allocation never made" : "ended otherwise than refused";
        report->compiled = static_cast<uint32_t>(refused.compiled);
        report->status = static_cast<uint32_t>(refused.status);
        return false;
    }
    return true;
}
