// tests/generator/oracle.cpp - the generator's oracle (oracle.h): each stage of a generated program's compile and run
// held to the next, through the IR suite's in-memory resolver (../ir/programs.cpp) and the differential library.

#include "oracle.h"

#include "differential/differential.h"

#include <pyco/src/codegen/codegen.h>

#include <stdio.h>
#include <string.h>

using namespace pyco;

static const char *const _CHECK_NAMES[] = {"none", "diagnostic", "unsupported", "verifier", "passes", "interpreter", "optimized", "bytecode", "ladder", "refused"};
static_assert(PYCO_COUNT_OF(_CHECK_NAMES) == static_cast<uint32_t>(oracle_check_t::refused) + 1, "a name for each check");

const char *oracle_check_name(oracle_check_t check)
{
    return _CHECK_NAMES[static_cast<uint32_t>(check)];
}

// The runs' limits: deeper and longer than a generated program goes but for a planted trap's, whose budget then costs
// every run of the ladder its steps; the census prints the most steps a run took.
static const interpreter::limits_t LIMITS = {.recursion_limit = 64, .step_budget = 20000};

static void _fail(oracle_report_t *report, oracle_check_t check, core::string_view_t detail)
{
    if (report->check == oracle_check_t::none)
    {
        report->check = check;
        PYCO_UNUSED(core::append(&report->detail, detail));
    }
}

// Every diagnostic E9909, each at a pressure function's name: the one way a generated program may fail to compile.
static bool _pressure_limited(const allocator_t *allocator, const generator::program_t *program, built_program_t *built, oracle_report_t *report)
{
    diagnostics::list_t list = {.allocator = allocator};
    bytecode::verified_program_t generated = {};
    core::string_builder_t message = {.bytes = {.allocator = allocator}};
    codegen::generated_t outcome = codegen::generate(allocator, &built->ir, &built->registry, &list, &generated, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0});
    bool limited = outcome == codegen::generated_t::limited && diagnostics::finish(&list, &built->registry) && diagnostics::count(&list) > 0;
    for (uint32_t index = 0; limited && index < diagnostics::count(&list); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, index);
        core::string_view_t at = source::text(&built->registry, shown.range);
        bool pressure = shown.code == diagnostics::code_t::e9909 && generator::is_pressure_function(program, at);
        if (!pressure)
        {
            report->code = static_cast<uint32_t>(shown.code);
            PYCO_UNUSED(core::append(&report->detail, core::text("codegen's ")) && core::append(&report->detail, diagnostics::code_text(shown.code)) && core::append(&report->detail, core::text(" at `")) && core::append(&report->detail, at) &&
                        core::append(&report->detail, core::text("`, no pressure function")));
        }
        limited = pressure;
    }
    bytecode::destroy(&generated);
    core::destroy(&message.bytes);
    diagnostics::destroy(&list);
    return limited;
}

// The entry run by the interpreter under `limits`, then by the trusting evaluator and the VM on `program`'s bytecode,
// each held to the interpreter's run (differential::same, vm_alike).
// A result's low bit flipped, or a trap where it returned, for an injected fault.
static void _tamper(interpreter::outcome_t *outcome)
{
    if (outcome->results.count > 0)
    {
        outcome->results.data[0] ^= 1;
    }
    else
    {
        outcome->trap = outcome->trap == ir::trap_t::none ? ir::trap_t::assertion_failed : ir::trap_t::none;
    }
}

static bool _runs_alike(const allocator_t *allocator, const ir::program_t *ir, uint32_t entry, const bytecode::verified_program_t *program, const interpreter::limits_t &limits, oracle_report_t *report, oracle_fault_t fault)
{
    interpreter::outcome_t expected = {.allocator = allocator};
    evaluator::outcome_t outcome = {.allocator = allocator};
    core::string_builder_t difference = {.bytes = {.allocator = allocator}};
    bool alike = interpreter::run(ir, entry, {.data = nullptr, .count = 0}, limits, &expected) == interpreter::ran_t::ran;
    if (fault == oracle_fault_t::ladder_results)
    {
        _tamper(&expected);
    }
    alike = alike && evaluator::run(bytecode::program(program), entry, {.data = nullptr, .count = 0}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran;
    alike = alike && differential::same(&expected, &outcome, &difference);
    alike = alike && differential::vm_alike(allocator, program, entry, {.data = nullptr, .count = 0}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, &difference) == differential::compared_t::alike;
    report->runs += 4;
    if (!alike)
    {
        char limits_text[96];
        snprintf(limits_text, sizeof(limits_text), " (a recursion limit of %u, a step budget of %llu)", limits.recursion_limit, static_cast<unsigned long long>(limits.step_budget));
        PYCO_UNUSED(core::append(&difference, core::text(limits_text)));
        _fail(report, oracle_check_t::ladder, core::view(&difference));
    }
    evaluator::destroy(&outcome);
    interpreter::destroy(&expected);
    core::destroy(&difference.bytes);
    return alike;
}

// The ladder (R1): the run again under a budget one below its own steps, at them and one above, and a recursion
// limit one below its depth, at it and one above, each on every engine alike.
static bool _ladder(const allocator_t *allocator, const ir::program_t *ir, uint32_t entry, const bytecode::verified_program_t *program, uint64_t steps, uint32_t deepest, oracle_report_t *report, oracle_fault_t fault)
{
    bool alike = true;
    for (uint64_t budget = steps > 1 ? steps - 1 : 1; budget <= steps + 1 && alike; budget++)
    {
        alike = _runs_alike(allocator, ir, entry, program, {.recursion_limit = LIMITS.recursion_limit, .step_budget = budget}, report, fault);
    }
    for (uint32_t limit = deepest > 1 ? deepest - 1 : 1; limit <= deepest + 1 && alike; limit++)
    {
        alike = _runs_alike(allocator, ir, entry, program, {.recursion_limit = limit, .step_budget = LIMITS.step_budget}, report, fault);
    }
    return alike;
}

// One level's runs: the interpreter's, codegen's two generations and the runs on bytecode (run_alike), then the ladder.
// False when a check failed or E9909 ended it; `expected` is the interpreter's run.
static bool _level(const allocator_t *allocator, const generator::program_t *program, built_program_t *built, const char *level, interpreter::outcome_t *expected, oracle_report_t *report, oracle_fault_t fault)
{
    uint32_t entry = static_cast<uint32_t>(built->ir.entry);
    if (interpreter::run(&built->ir, entry, {.data = nullptr, .count = 0}, LIMITS, expected) != interpreter::ran_t::ran)
    {
        _fail(report, oracle_check_t::interpreter, core::text(level));
        return false;
    }
    bytecode::verified_program_t generated = {};
    core::string_builder_t difference = {.bytes = {.allocator = allocator}};
    differential::compared_t compared = differential::run_alike(allocator, &built->ir, &built->registry, entry, LIMITS, expected, &generated, &difference);
    report->runs += 3;
    bool going = false;
    if (compared == differential::compared_t::limited)
    {
        report->pressure_limited = _pressure_limited(allocator, program, built, report);
        if (!report->pressure_limited && report->check == oracle_check_t::none)
        {
            // Its detail is written already, by _pressure_limited.
            report->check = oracle_check_t::diagnostic;
        }
    }
    else if (compared == differential::compared_t::refused)
    {
        _fail(report, oracle_check_t::refused, core::text(level));
    }
    else if (compared == differential::compared_t::different)
    {
        PYCO_UNUSED(core::append(&difference, core::text(" (")) && core::append(&difference, core::text(level)) && core::append(&difference, core::text(")")));
        _fail(report, oracle_check_t::bytecode, core::view(&difference));
    }
    else
    {
        for (uint32_t function = 0; function < bytecode::function_count(bytecode::program(&generated)); function++)
        {
            uint32_t frame = bytecode::function(bytecode::program(&generated), function).frame_size;
            report->frame_most = frame > report->frame_most ? frame : report->frame_most;
        }
        going = _ladder(allocator, &built->ir, entry, &generated, expected->steps, expected->deepest, report, fault);
    }
    bytecode::destroy(&generated);
    core::destroy(&difference.bytes);
    return going;
}

void judge(const allocator_t *allocator, const generator::program_t *program, oracle_report_t *report, oracle_fault_t fault)
{
    *report = {.check = oracle_check_t::none, .code = 0, .pressure_limited = false, .trap = ir::trap_t::none, .steps = 0, .deepest = 0, .frame_most = 0, .runs = 0, .detail = {.bytes = {.allocator = allocator}}};
    // Each file's path and text with a NUL after it, as the IR suite's resolver reads them, kept while the registry
    // views them.
    core::array_t<char> texts = {.allocator = allocator};
    core::array_t<ir_file_t> files = {.allocator = allocator};
    core::array_t<uint32_t> offsets = {.allocator = allocator};
    bool kept = true;
    for (uint32_t file = 0; file < program->files.count && kept; file++)
    {
        core::string_view_t parts[2] = {generator::path(program, file), generator::text(program, file)};
        for (uint32_t part = 0; part < 2 && kept; part++)
        {
            kept = core::push(&offsets, texts.count);
            for (uint32_t at = 0; at < parts[part].length && kept; at++)
            {
                kept = core::push(&texts, parts[part].data[at]);
            }
            kept = kept && core::push(&texts, '\0');
        }
    }
    for (uint32_t file = 0; file < program->files.count && kept; file++)
    {
        kept = core::push(&files, ir_file_t{.path = texts.data + offsets.data[2 * file], .text = texts.data + offsets.data[2 * file + 1]});
    }
    if (!kept)
    {
        _fail(report, oracle_check_t::refused, core::text("the oracle's copy of the files"));
        core::destroy(&offsets);
        core::destroy(&files);
        core::destroy(&texts);
        return;
    }
    built_program_t built = {};
    build_program(allocator, files.data, files.count, true, &built);
    interpreter::outcome_t built_run = {.allocator = allocator};
    interpreter::outcome_t optimized_run = {.allocator = allocator};
    if (!built.compiled)
    {
        // The first error, by its code, and every diagnostic rendered.
        for (uint32_t index = 0; index < diagnostics::count(&built.diagnostics); index++)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&built.diagnostics, index);
            if (shown.severity == diagnostics::severity_t::error && report->code == 0)
            {
                report->code = static_cast<uint32_t>(shown.code);
            }
        }
        PYCO_UNUSED(diagnostics::render_text(&built.diagnostics, &built.registry, &report->detail));
        bool unsupported = built.model.status == semantic::status_t::unsupported;
        report->check = unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;
    }
    else if (!built.built)
    {
        bool violated = built.violation.bytes.count > 0;
        if (!violated)
        {
            PYCO_UNUSED(diagnostics::render_text(&built.diagnostics, &built.registry, &report->detail));
        }
        _fail(report, violated ? oracle_check_t::verifier : oracle_check_t::diagnostic, core::view(&built.violation));
    }
    else if (_level(allocator, program, &built, "at O0", &built_run, report, fault))
    {
        report->trap = built_run.trap;
        report->steps = built_run.steps;
        report->deepest = built_run.deepest;
        core::string_builder_t difference = {.bytes = {.allocator = allocator}};
        if (!optimize_program(&built))
        {
            _fail(report, oracle_check_t::passes, core::view(&built.violation));
        }
        else if (_level(allocator, program, &built, "optimized", &optimized_run, report, fault))
        {
            if (fault == oracle_fault_t::optimized_results)
            {
                _tamper(&optimized_run);
            }
            if (!interpreter::same(&built_run, &optimized_run, &difference))
            {
                _fail(report, oracle_check_t::optimized, core::view(&difference));
            }
        }
        core::destroy(&difference.bytes);
    }
    else if (report->pressure_limited)
    {
        report->trap = built_run.trap;
    }
    interpreter::destroy(&optimized_run);
    interpreter::destroy(&built_run);
    destroy(&built);
    core::destroy(&offsets);
    core::destroy(&files);
    core::destroy(&texts);
}

void destroy(oracle_report_t *report)
{
    core::destroy(&report->detail.bytes);
}

bool fuzz_one(const allocator_t *allocator, const uint8_t *data, size_t size, generator::program_t *program, oracle_report_t *report)
{
    // FNV-1a over the bytes, the generator's seed.
    uint64_t seed = 0xCBF29CE484222325ull;
    for (size_t at = 0; at < size; at++)
    {
        seed = (seed ^ data[at]) * 0x100000001B3ull;
    }
    test::random_t random = {.state = seed};
    *program = {.allocator = allocator};
    *report = {.check = oracle_check_t::none, .code = 0, .pressure_limited = false, .trap = ir::trap_t::none, .steps = 0, .deepest = 0, .frame_most = 0, .runs = 0, .detail = {.bytes = {.allocator = allocator}}};
    if (!generator::generate(&random, generator::DEFAULT_OPTIONS, program))
    {
        return false;
    }
    destroy(report);
    judge(allocator, program, report);
    return true;
}

bool fails_alike(const oracle_report_t *first, const oracle_report_t *second)
{
    return first->check == second->check && (first->check != oracle_check_t::diagnostic || first->code == second->code);
}
