// tests/generator/oracle.cpp - the generator's oracle (oracle.h): each stage of a generated program's compile and run
// held to the next, through the IR suite's in-memory resolver (../ir/programs.cpp) and the differential library.

#include "oracle.h"

#include "differential/host_bridge.h"
#include "differential/offered_module.h"

#include "differential/differential.h"

#include <pyco-script/src/codegen/codegen.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char *const _CHECK_NAMES[] = {"none", "diagnostic", "unsupported", "verifier", "passes", "interpreter", "optimized", "bytecode", "ladder", "twins", "bounds", "refused", "holds", "generics", "faulted", "made", "host"};
static_assert(PYCO_SCRIPT_COUNT_OF(_CHECK_NAMES) == static_cast<uint32_t>(oracle_check_t::host) + 1, "a name for each check");

static const char *const _TWIN_OUTCOME_NAMES[] = {"alike", "E0308 integer_overflow", "E0304 conversion_out_of_range", "E0306 division_by_zero", "E0307 shift_out_of_range", "E0309 an infinity or NaN", "E0309 inside"};
static_assert(PYCO_SCRIPT_COUNT_OF(_TWIN_OUTCOME_NAMES) == TWIN_OUTCOMES, "a name for each twin outcome");

const char *oracle_check_name(oracle_check_t check)
{
    return _CHECK_NAMES[static_cast<uint32_t>(check)];
}

const char *twin_outcome_name(twin_outcome_t outcome)
{
    return _TWIN_OUTCOME_NAMES[static_cast<uint32_t>(outcome)];
}

oracle_report_t empty_report(const allocator_t *allocator)
{
    return {.check = oracle_check_t::none, .code = 0, .codes = {.allocator = allocator}, .places = {.allocator = allocator}, .pressure_limited = false, .left_out = false, .trap = ir::trap_t::none, .steps = 0, .deepest = 0, .frame_most = 0, .bound_most = {}, .runs = 0, .capped = false, .work = differential::input_work(), .work_capped = false, .unpaid = false, .results = {.allocator = allocator}, .twin_types = {}, .twin_outcomes = {}, .constants_trapped = 0, .constants_unrun = 0, .constants_limited = 0, .constant_steps = 0, .made = 0, .detail = {.bytes = {.allocator = allocator}}};
}

// The runs' limits: deeper and longer than a generated program goes but for a planted trap's, whose budget then costs
// every run of the ladder its steps; the census prints the most steps a run took.
static const interpreter::limits_t LIMITS = {.recursion_limit = 64, .step_budget = 20000};

static void _fail(oracle_report_t *report, oracle_check_t check, core::string_view_t detail)
{
    if (report->check == oracle_check_t::none)
    {
        report->check = check;
        PYCO_SCRIPT_UNUSED(core::append(&report->detail, detail));
    }
}

// Every diagnostic E9909, each at a pressure function's name: the one way a generated program may fail to compile.
static bool _pressure_limited(const allocator_t *allocator, const generator::program_t *program, built_program_t *built, oracle_report_t *report)
{
    diagnostics::list_t list = {.allocator = allocator};
    bytecode::verified_program_t generated = {};
    core::string_builder_t message = {.bytes = {.allocator = allocator}};
    codegen::generated_t outcome = codegen::generate(allocator, &built->ir, &built->registry, &list, &generated, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .unoptimized = plain_forms(built)});
    bool limited = outcome == codegen::generated_t::limited && diagnostics::finish(&list, &built->registry) && diagnostics::count(&list) > 0;
    for (uint32_t index = 0; limited && index < diagnostics::count(&list); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, index);
        core::string_view_t at = source::text(&built->registry, shown.range);
        bool pressure = shown.code == diagnostics::code_t::e9909 && generator::is_pressure_function(program, at);
        if (!pressure)
        {
            report->errors++;
            report->code = static_cast<uint32_t>(shown.code);
            PYCO_SCRIPT_UNUSED(core::append(&report->detail, core::text("codegen's ")) && core::append(&report->detail, diagnostics::code_text(shown.code)) && core::append(&report->detail, core::text(" at `")) && core::append(&report->detail, at) &&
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

// How a run ends whose host broke its promise, or that has none: neither is ever a drawn module's.
static bool _broke_promise(ir::trap_t trap)
{
    return trap == ir::trap_t::host_breach || trap == ir::trap_t::no_host;
}

static bool _runs_alike(const allocator_t *allocator, const ir::program_t *ir, uint32_t entry, const bytecode::verified_program_t *program, const interpreter::limits_t &ladder, oracle_report_t *report, oracle_fault_t fault, differential::compared_host_t *hosted)
{
    // Each side's runs on the program's work (AQ200).
    differential::work_allocator_t interpreter_work = {.parent = allocator, .work = &report->work.interpreter, .view = {}};
    differential::work_allocator_t evaluator_work = {.parent = allocator, .work = &report->work.evaluator, .view = {}};
    // With a host of its own, the interpreter's and the evaluator's calls of it, each by a bridge.
    differential::host_bridge_t bridges[2] = {};
    uint32_t bridged = 0;
    const uint32_t bridges_most = hosted != nullptr && ir->host_functions.count > 0 ? 2 : 0;
    while (bridged < bridges_most && differential::make_bridge(allocator, program, &bridges[bridged], hosted->begin(hosted->user, bridged)))
    {
        bridged++;
    }
    if (bridged < bridges_most)
    {
        for (uint32_t which = 0; which < bridged; which++)
        {
            differential::destroy(&bridges[which]);
        }
        _fail(report, oracle_check_t::refused, core::text("the oracle's bridge to the host"));
        return true;
    }
    const interpreter::limits_t limits = {.recursion_limit = ladder.recursion_limit, .step_budget = ladder.step_budget, .run_parent = differential::working(&interpreter_work), .unpaid = &report->work.interpreter_unpaid.made,
                                          .unpaid_limit = report->work.interpreter_unpaid.limit, .host = bridged > 0 ? &bridges[0].caller : nullptr};
    interpreter::outcome_t expected = {.allocator = allocator};
    core::tracking_allocator_t evaluated = {.parent = differential::working(&evaluator_work), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t outcome = {.allocator = allocator};
    core::string_builder_t difference = {.bytes = {.allocator = allocator}};
    interpreter::ran_t ran = interpreter::run(ir, entry, {.data = nullptr, .count = 0}, limits, &expected);
    // AQ198: a run the interpreter's cap ended holds no comparison; the program is passed over as a refusal is.
    report->capped = report->capped || ran == interpreter::ran_t::capped;
    bool alike = ran == interpreter::ran_t::ran;
    if (fault == oracle_fault_t::ladder_results)
    {
        _tamper(&expected);
    }
    // The entry's bytecode parameters each a zero, a struct parameter's or result's an address its caller gives (R10).
    core::array_t<uint64_t> arguments = {.allocator = allocator};
    alike = alike && differential::entry_arguments(bytecode::program(program), entry, &arguments);
    uint64_t evaluator_before = report->work.evaluator.made;
    evaluator::ran_t evaluated_ran = alike ? differential::run_evaluator(&evaluated, bytecode::program(program), entry, {.data = arguments.data, .count = arguments.count},
                                                                          {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .unpaid = &report->work.evaluator_unpaid.made, .unpaid_limit = report->work.evaluator_unpaid.limit, .host = bridged > 0 ? &bridges[1].caller : nullptr}, &outcome,
                                                                          evaluator::mode_t::trusting)
                                           : evaluator::ran_t::ran;
    alike = alike && evaluated_ran == evaluator::ran_t::ran;
    alike = alike && differential::same(&expected, &outcome, &difference);
    uint64_t evaluator_made = report->work.evaluator.made - evaluator_before; // the run's own, for AQ293's judgement
    for (uint32_t which = 0; which < bridged; which++)
    {
        hosted->ends[which] = differential::end_of(&bridges[which]);
        differential::destroy(&bridges[which]);
    }
    differential::compared_t compared = alike ? differential::vm_alike(allocator, program, entry, {.data = arguments.data, .count = arguments.count}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, core::peak_bytes(&evaluated), &difference, &report->work,
                                                                       evaluator_made, bridged > 0 ? hosted : nullptr)
                                              : differential::compared_t::alike;
    alike = alike && compared == differential::compared_t::alike;
    alike = alike && (bridged == 0 || hosted->alike(hosted->user, &difference));
    if (alike && bridged > 0 && _broke_promise(expected.trap))
    {
        alike = false; // AQ769
        PYCO_SCRIPT_UNUSED(core::append(&difference, core::text("the drawn module is told to have broken its promise, or not to be there")));
    }
    core::destroy(&arguments);
    report->runs += 4;
    bool unpaid = ran == interpreter::ran_t::unpaid || evaluated_ran == evaluator::ran_t::unpaid;
    bool worked = report->work.interpreter.refused || report->work.evaluator.refused || compared == differential::compared_t::work_capped || unpaid;
    if (ran == interpreter::ran_t::capped)
    {
        _fail(report, oracle_check_t::refused, core::text("the interpreter's run past its cap"));
        alike = true; // no comparison stood; passed over, not a ladder's difference
    }
    else if (!alike && worked)
    {
        report->work_capped = report->work_capped || !unpaid;
        report->unpaid = report->unpaid || unpaid;
        _fail(report, oracle_check_t::refused, core::text("a run past the program's work (AQ200)"));
        alike = true; // passed over, as the cap's end is
    }
    else if (!alike)
    {
        char limits_text[96];
        snprintf(limits_text, sizeof(limits_text), " (a recursion limit of %u, a step budget of %llu)", limits.recursion_limit, static_cast<unsigned long long>(limits.step_budget));
        PYCO_SCRIPT_UNUSED(core::append(&difference, core::text(limits_text)));
        _fail(report, oracle_check_t::ladder, core::view(&difference));
    }
    evaluator::destroy(&outcome);
    core::destroy(&evaluated);
    interpreter::destroy(&expected);
    core::destroy(&difference.bytes);
    return alike;
}

// The ladder (R1): the run again under a budget one below its own steps, at them and one above, and a recursion
// limit one below its depth, at it and one above, each on every engine alike. A run the budget ended (005/11 R8) has
// no edge at its steps, which are the budget: its rungs there would each run the whole budget again and give the trap
// the run gave. It takes instead one budget in the lower half of its steps, drawn from `drawn` (the program's own
// bytes, so `--input=K` repeats it); its recursion rungs stand.
static bool _ladder(const allocator_t *allocator, const ir::program_t *ir, uint32_t entry, const bytecode::verified_program_t *program, uint64_t steps, uint32_t deepest, bool budget_ended, uint64_t drawn, oracle_report_t *report,
                    oracle_fault_t fault, differential::compared_host_t *hosted)
{
    bool alike = true;
    uint64_t half = steps / 2 > 0 ? steps / 2 : 1;
    uint64_t lowest = budget_ended ? 1 + drawn % half : steps > 1 ? steps - 1 : 1;
    uint64_t highest = budget_ended ? lowest : steps + 1;
    for (uint64_t budget = lowest; budget <= highest && alike; budget++)
    {
        alike = _runs_alike(allocator, ir, entry, program, {.recursion_limit = LIMITS.recursion_limit, .step_budget = budget}, report, fault, hosted);
    }
    for (uint32_t limit = deepest > 1 ? deepest - 1 : 1; limit <= deepest + 1 && alike; limit++)
    {
        alike = _runs_alike(allocator, ir, entry, program, {.recursion_limit = limit, .step_budget = LIMITS.step_budget}, report, fault, hosted);
    }
    return alike;
}

// One level's runs: the interpreter's, codegen's two generations and the runs on bytecode (run_alike), then the ladder.
// False when a check failed or E9909 ended it; `expected` is the interpreter's run.
// AQ136: each function's frame and code, and the block, within codegen's bounds of them, which decide where a plain
// form is allocated or emitted; the most of each bound taken kept for the census.
static bool _within_bounds(const allocator_t *allocator, const built_program_t *built, const bytecode::verified_program_t *generated, const char *level, oracle_report_t *report)
{
    const bytecode::program_t *block = bytecode::program(generated);
    uint64_t bytes = codegen::program_bytes_bound(&built->ir, &built->registry, true);
    bool within = true;
    for (uint32_t function = 0; function < built->ir.functions.count && within; function++)
    {
        codegen::bounds_t bounds = {};
        if (!codegen::function_bounds(allocator, &built->ir, &built->ir.functions.data[function], &bounds))
        {
            _fail(report, oracle_check_t::refused, core::text("a function's bounds"));
            return false;
        }
        bytecode::function_t made = bytecode::function(block, function);
        const double taken[2] = {static_cast<double>(made.frame_size) / static_cast<double>(bounds.registers), static_cast<double>(made.code.count) / static_cast<double>(bounds.words)};
        for (uint32_t which = 0; which < 2; which++)
        {
            report->bound_most[which] = taken[which] > report->bound_most[which] ? taken[which] : report->bound_most[which];
        }
        within = made.frame_size <= bounds.registers && made.code.count <= bounds.words;
        bytes += bounds.bytes;
    }
    double block_taken = static_cast<double>(block->size) / static_cast<double>(bytes);
    report->bound_most[2] = block_taken > report->bound_most[2] ? block_taken : report->bound_most[2];
    if (!within || block->size > bytes)
    {
        core::string_builder_t why = {.bytes = {.allocator = allocator}};
        PYCO_SCRIPT_UNUSED(core::append(&why, core::text(!within ? "a function's frame or code past its bound" : "the block past its bound")) && core::append(&why, core::text(" (")) && core::append(&why, core::text(level)) && core::append(&why, core::text(")")));
        _fail(report, oracle_check_t::bounds, core::view(&why));
        core::destroy(&why.bytes);
        return false;
    }
    return true;
}

// X7 (plans/006-abstraction 03 R10): each instance the program's pairs name compiles to its twin's bytecode, by the
// normal form kernel_code.py compares in, every pair's instance named as its twin in it. A pair whose instance or twin
// is not in the listing, which a reduction may remove, is passed over.
static bool _generics_alike(const allocator_t *allocator, const generator::program_t *program, const bytecode::verified_program_t *generated, const char *level, oracle_report_t *report)
{
    if (program->generic_pairs.count == 0)
    {
        return true;
    }
    core::array_t<core::string_view_t> names = {.allocator = allocator};
    core::array_t<core::string_view_t> twins = {.allocator = allocator};
    bool kept = true;
    uint32_t start = 0;
    for (uint32_t at = 0; at < program->generic_pairs.count && kept; at++)
    {
        if (program->generic_pairs.data[at] == '\0')
        {
            core::string_view_t name = {.data = program->generic_pairs.data + start, .length = at - start};
            kept = core::push(names.count == twins.count ? &names : &twins, name);
            start = at + 1;
        }
    }
    core::string_builder_t listing = {.bytes = {.allocator = allocator}};
    core::string_builder_t normal = {.bytes = {.allocator = allocator}};
    kept = kept && names.count == twins.count && bytecode::disassemble(bytecode::program(generated), nullptr, &listing) && differential::bytecode_normal_form(core::view(&listing), &normal);
    bool alike = true;
    if (!kept)
    {
        _fail(report, oracle_check_t::refused, core::text("the generics' listing"));
        alike = false;
    }
    for (uint32_t pair = 0; pair < names.count && kept && alike; pair++)
    {
        if (differential::function_block(core::view(&normal), names.data[pair]).length == 0 || differential::function_block(core::view(&normal), twins.data[pair]).length == 0)
        {
            continue;
        }
        core::string_builder_t difference = {.bytes = {.allocator = allocator}};
        alike = differential::compiles_as_twin(core::view(&normal), names.data[pair], twins.data[pair], names.data, twins.data, names.count, &difference);
        if (!alike)
        {
            PYCO_SCRIPT_UNUSED(core::append(&difference, core::text("(")) && core::append(&difference, core::text(level)) && core::append(&difference, core::text(")")));
            _fail(report, oracle_check_t::generics, core::view(&difference));
        }
        core::destroy(&difference);
    }
    core::destroy(&names);
    core::destroy(&twins);
    core::destroy(&listing);
    core::destroy(&normal);
    return kept && alike;
}

static bool _level(const allocator_t *allocator, const generator::program_t *program, built_program_t *built, const char *level, interpreter::outcome_t *expected, oracle_report_t *report, oracle_fault_t fault, differential::compared_host_t *hosted, bool first)
{
    uint32_t entry = static_cast<uint32_t>(built->ir.entry);
    differential::work_allocator_t interpreter_work = {.parent = allocator, .work = &report->work.interpreter, .view = {}};
    const interpreter::limits_t limits = {.recursion_limit = LIMITS.recursion_limit, .step_budget = LIMITS.step_budget, .run_parent = differential::working(&interpreter_work), .unpaid = &report->work.interpreter_unpaid.made,
                                          .unpaid_limit = report->work.interpreter_unpaid.limit};
    core::string_builder_t difference = {.bytes = {.allocator = allocator}};
    interpreter::ran_t ran = interpreter::ran_t::ran;
    // Anything but `alike` is the word of codegen, which a program with a host has to come to first: said below.
    differential::compared_t compared = differential::interpret(allocator, &built->ir, &built->registry, entry, limits, hosted, expected, &ran, &difference, plain_forms(built));
    if (ran != interpreter::ran_t::ran)
    {
        core::destroy(&difference.bytes);
    }
    if (ran == interpreter::ran_t::capped)
    {
        // AQ198: the interpreter's cap ended the run, which holds no comparison: passed over as a refusal is, counted.
        report->capped = true;
        _fail(report, oracle_check_t::refused, core::text("the interpreter's run past its cap"));
        return false;
    }
    if ((ran == interpreter::ran_t::refused && report->work.interpreter.refused) || ran == interpreter::ran_t::unpaid)
    {
        // AQ200: the program's work spent on the interpreter's side, passed over as the cap's end is; or AQ201's.
        report->work_capped = ran != interpreter::ran_t::unpaid;
        report->unpaid = ran == interpreter::ran_t::unpaid;
        _fail(report, oracle_check_t::refused, core::text("the interpreter's run past the program's work"));
        return false;
    }
    if (ran != interpreter::ran_t::ran)
    {
        _fail(report, oracle_check_t::interpreter, core::text(level));
        return false;
    }
    bytecode::verified_program_t generated = {};
    if (compared == differential::compared_t::alike)
    {
        compared = differential::run_alike(allocator, &built->ir, &built->registry, entry, LIMITS, expected, &generated, &difference, &report->work, plain_forms(built), hosted);
    }
    report->runs += 3;
    if (hosted != nullptr && _broke_promise(expected->trap))
    {
        // AQ769: the drawn module keeps every promise its rows make, so what says otherwise is wrong.
        _fail(report, oracle_check_t::host, core::text("the drawn module is told to have broken its promise, or not to be there"));
        bytecode::destroy(&generated);
        core::destroy(&difference.bytes);
        return false;
    }
    if (compared == differential::compared_t::alike && hosted != nullptr && first)
    {
        hosted->keep(hosted->user);
    }
    else if (compared == differential::compared_t::alike && hosted != nullptr)
    {
        if (fault == oracle_fault_t::host_told)
        {
            PYCO_SCRIPT_UNUSED(hosted->begin(hosted->user, 0)); // what the host was told forgotten
        }
        // AQ768: a call or an event that one level makes and the other doesn't.
        if (!hosted->as_kept(hosted->user, &difference))
        {
            _fail(report, oracle_check_t::optimized, core::view(&difference));
            bytecode::destroy(&generated);
            core::destroy(&difference.bytes);
            return false;
        }
    }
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
    else if (compared == differential::compared_t::capped)
    {
        // A run the cap ended (N16, AQ161), passed over as a refusal is.
        _fail(report, oracle_check_t::refused, core::text("a run past the run's cap"));
    }
    else if (compared == differential::compared_t::work_capped || compared == differential::compared_t::unpaid)
    {
        // A run the program's work ended (AQ200), or its unpaid work (AQ201), passed over as a refusal is.
        report->work_capped = compared == differential::compared_t::work_capped;
        report->unpaid = compared == differential::compared_t::unpaid;
        _fail(report, oracle_check_t::refused, core::text("a run past the program's work"));
    }
    else if (compared == differential::compared_t::different)
    {
        PYCO_SCRIPT_UNUSED(core::append(&difference, core::text(" (")) && core::append(&difference, core::text(level)) && core::append(&difference, core::text(")")));
        _fail(report, oracle_check_t::bytecode, core::view(&difference));
    }
    else
    {
        for (uint32_t function = 0; function < bytecode::function_count(bytecode::program(&generated)); function++)
        {
            uint32_t frame = bytecode::function(bytecode::program(&generated), function).frame_size;
            report->frame_most = frame > report->frame_most ? frame : report->frame_most;
        }
        // The draw for a budget-ended run's one rung: FNV-1a over the program's files.
        uint64_t drawn = 0xCBF29CE484222325ull;
        for (uint32_t at = 0; at < program->bytes.count; at++)
        {
            drawn = (drawn ^ static_cast<uint8_t>(program->bytes.data[at])) * 0x100000001B3ull;
        }
        going = _within_bounds(allocator, built, &generated, level, report) && _ladder(allocator, &built->ir, entry, &generated, expected->steps, expected->deepest, expected->trap == ir::trap_t::budget_exhausted, drawn, report, fault, hosted) &&
                _generics_alike(allocator, program, &generated, level, report);
    }
    bytecode::destroy(&generated);
    core::destroy(&difference.bytes);
    return going;
}

// Each file's path and text with a NUL after it, as the IR suite's resolver reads them, into `texts`, kept while the
// registry views them, and the files that view them into `files`. False when the allocator refused.
static bool _files_of(const generator::program_t *program, core::array_t<char> *texts, core::array_t<ir_file_t> *files)
{
    core::array_t<uint32_t> offsets = {.allocator = texts->allocator};
    bool kept = true;
    for (uint32_t file = 0; file < program->files.count && kept; file++)
    {
        core::string_view_t parts[2] = {generator::path(program, file), generator::text(program, file)};
        for (uint32_t part = 0; part < 2 && kept; part++)
        {
            kept = core::push(&offsets, texts->count);
            for (uint32_t at = 0; at < parts[part].length && kept; at++)
            {
                kept = core::push(texts, parts[part].data[at]);
            }
            kept = kept && core::push(texts, '\0');
        }
    }
    for (uint32_t file = 0; file < program->files.count && kept; file++)
    {
        kept = core::push(files, ir_file_t{.path = texts->data + offsets.data[2 * file], .text = texts->data + offsets.data[2 * file + 1]});
    }
    core::destroy(&offsets);
    return kept;
}

// ---- Q11's constants that trap (R11) --------------------------------------------------------------------------------

// A constant `R_n :: <call>` the compile runs traps where its call traps, unplanted, as a run may: its E1802 names the
// trap. The program is then judged again with each trapping constant's definition taken out and its use in `main`
// written as its call, `(<call>)`, and that twin's O0 run must trap with the kind the first one's E1802 names, `main`
// asserting the constants in the order they are numbered.
//
// One whose call's work passes compile-time evaluation's steps or memory is E9903 (AQ593), and rightly: a loop over a
// string that its body appends to doubles it each time. It is judged the same way, written as its call, and that call's
// run must have ended at a limit of its own or made LIMITED_STEPS_LEAST steps or LIMITED_BYTES_LEAST bytes. The two are
// counted apart (a run's step is a loop's turn or a call, a constant's an operation and the units of its work), so the
// floor is far under what either limit takes: a constant refused under it did not earn its refusal. E9903 comes once a
// compile and leaves the constants after it quietly in error, so its twin holds every constant written as its call.
static constexpr uint64_t LIMITED_STEPS_LEAST = 256;
static constexpr uint64_t LIMITED_BYTES_LEAST = uint64_t{1} << 20;

struct _constant_trap_t
{
    uint32_t number;
    ir::trap_t trap; // `none` for one that met E9903, or none itself
    bool quiet;      // it has no error of its own: written as its call beside one that met E9903
    core::string_view_t call; // in the program's main.pyco
};

static bool _identifier_byte(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
}

// The number of `R_<n>` at `at` in `text`, a whole word, and where it ends; false for anything else.
static bool _constant_name(core::string_view_t text, uint32_t at, uint32_t *number, uint32_t *end)
{
    if (text.length - at < 3 || text.data[at] != 'R' || text.data[at + 1] != '_' || (at > 0 && _identifier_byte(text.data[at - 1])))
    {
        return false;
    }
    uint64_t value = 0;
    uint32_t past = at + 2;
    while (past < text.length && text.data[past] >= '0' && text.data[past] <= '9' && value <= UINT32_MAX)
    {
        value = value * 10 + static_cast<uint64_t>(text.data[past] - '0');
        past++;
    }
    *number = static_cast<uint32_t>(value);
    *end = past;
    return past > at + 2 && value <= UINT32_MAX && (past == text.length || !_identifier_byte(text.data[past]));
}

// The number of a line `R_<n> :: <call>`, Q11's constant, and its call; false for any other line.
static bool _constant_line(core::string_view_t line, uint32_t *number, core::string_view_t *call)
{
    static const char DEFINES[] = " :: ";
    uint32_t end = 0;
    bool defined = _constant_name(line, 0, number, &end) && line.length - end > sizeof(DEFINES) - 1 && memcmp(line.data + end, DEFINES, sizeof(DEFINES) - 1) == 0;
    *call = defined ? core::slice(line, end + static_cast<uint32_t>(sizeof(DEFINES) - 1), line.length) : core::string_view_t{};
    return defined;
}

// Where the definition whose first line ends at `line_end` in `text` ends: past every line after it that starts
// indented, since a call that spans lines (a match among its arguments) is copied from `main`'s body.
static uint32_t _definition_end(core::string_view_t text, uint32_t line_end)
{
    while (line_end + 1 < text.length && (text.data[line_end + 1] == ' ' || text.data[line_end + 1] == '\t'))
    {
        line_end++;
        while (line_end < text.length && text.data[line_end] != '\n')
        {
            line_end++;
        }
    }
    return line_end;
}

// The constant whose line `range` starts on.
static bool _constant_at(const source::registry_t *registry, source::range_t range, uint32_t *number)
{
    uint32_t file = 0;
    core::string_view_t call = {};
    return range.start._value != 0 && source::file_of(registry, range.start, &file) && _constant_line(source::line_text(registry, file, source::line_of(registry, range.start)), number, &call);
}

// The trap E1802's message names between its backquotes.
static bool _named_trap(core::string_view_t message, ir::trap_t *trap)
{
    uint32_t open = 0;
    uint32_t close = 0;
    if (!core::find(message, core::text("`"), &open) || !core::find(core::slice(message, open + 1, message.length), core::text("`"), &close))
    {
        return false;
    }
    core::string_view_t name = core::slice(message, open + 1, open + 1 + close);
    for (uint32_t kind = 1; kind < ir::TRAP_COUNT; kind++)
    {
        if (core::equal(name, ir::trap_name(static_cast<ir::trap_t>(kind))))
        {
            *trap = static_cast<ir::trap_t>(kind);
            return true;
        }
    }
    return false;
}

// Whether E9903's message names the step limit or the memory limit, which a call's work passes; its depth and its
// value's nesting are bounded by the generator, so passing either is a diagnostic like any other.
static bool _work_limit(core::string_view_t message)
{
    uint32_t at = 0;
    return core::find(message, core::text("step limit"), &at) || core::find(message, core::text("memory limit"), &at);
}

// Each error of a compile that failed, when every one is at a constant `R_n`, E1802 or E9903 for its work: at its
// range, or at its stack's outermost label on a constant's line (R8, a trap inside the call). False when any error is
// otherwise, or the allocator refused.
static bool _constants_trapped(const built_program_t *built, core::array_t<_constant_trap_t> *trapped)
{
    bool every = true;
    for (uint32_t index = 0; index < diagnostics::count(&built->diagnostics) && every; index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&built->diagnostics, index);
        if (shown.severity != diagnostics::severity_t::error)
        {
            continue;
        }
        _constant_trap_t constant = {.number = 0, .trap = ir::trap_t::none, .quiet = false, .call = {}};
        bool at = shown.code == diagnostics::code_t::e1802 ? _named_trap(shown.message, &constant.trap) : shown.code == diagnostics::code_t::e9903 && _work_limit(shown.message);
        bool found = at && _constant_at(&built->registry, shown.range, &constant.number);
        for (uint32_t label = shown.labels.count; at && !found && label > 0; label--)
        {
            found = _constant_at(&built->registry, shown.labels.data[label - 1].range, &constant.number);
        }
        every = found && core::push(trapped, constant);
    }
    return every && trapped->count > 0;
}

// Appends one file to `program`, as program_of_text does.
static bool _add_file(generator::program_t *program, core::string_view_t path, core::string_view_t text)
{
    generator::file_t file = {.path_first = program->bytes.count, .path_length = path.length, .text_first = program->bytes.count + path.length, .text_length = text.length};
    bool kept = core::push(&program->files, file);
    for (uint32_t at = 0; kept && at < path.length; at++)
    {
        kept = core::push(&program->bytes, path.data[at]);
    }
    for (uint32_t at = 0; kept && at < text.length; at++)
    {
        kept = core::push(&program->bytes, text.data[at]);
    }
    return kept;
}

// `program` with each trapping constant's definition taken out of main.pyco and each use of its name written
// `(<call>)`, into `twin`, which the caller destroys: its other files, its pressure functions and its generics' pairs
// as they are, and no folded twins, which the program's own judge runs. False when a constant's definition is not
// found, with `detail` written, or the allocator refused, with nothing written.
static bool _constants_as_calls(const generator::program_t *program, core::array_t<_constant_trap_t> *trapped, generator::program_t *twin, core::string_builder_t *detail)
{
    core::string_view_t main_text = generator::text(program, 0);
    for (uint32_t start = 0; start < main_text.length;)
    {
        uint32_t end = start;
        while (end < main_text.length && main_text.data[end] != '\n')
        {
            end++;
        }
        uint32_t number = 0;
        core::string_view_t call = {};
        if (_constant_line(core::slice(main_text, start, end), &number, &call))
        {
            end = _definition_end(main_text, end);
            call = core::slice(main_text, static_cast<uint32_t>(call.data - main_text.data), end);
            for (uint32_t index = 0; index < trapped->count; index++)
            {
                trapped->data[index].call = trapped->data[index].number == number ? call : trapped->data[index].call;
            }
        }
        start = end + 1;
    }
    for (uint32_t index = 0; index < trapped->count; index++)
    {
        if (trapped->data[index].call.data == nullptr)
        {
            PYCO_SCRIPT_UNUSED(core::append(detail, core::text("Q11: a constant's error at R_")) && core::append_unsigned(detail, trapped->data[index].number) && core::append(detail, core::text(", whose line `R_n :: <call>` main.pyco does not hold")));
            return false;
        }
    }
    core::array_t<char> written = {.allocator = program->allocator};
    bool kept = true;
    for (uint32_t at = 0; at < main_text.length && kept;)
    {
        uint32_t number = 0;
        uint32_t end = 0;
        core::string_view_t call = {};
        const _constant_trap_t *named = nullptr;
        bool line_start = at == 0 || main_text.data[at - 1] == '\n';
        uint32_t line_end = at;
        while (line_start && line_end < main_text.length && main_text.data[line_end] != '\n')
        {
            line_end++;
        }
        bool defines = line_start && _constant_line(core::slice(main_text, at, line_end), &number, &call);
        bool names = !defines && _constant_name(main_text, at, &number, &end);
        for (uint32_t index = 0; (defines || names) && index < trapped->count; index++)
        {
            named = trapped->data[index].number == number ? &trapped->data[index] : named;
        }
        if (defines && named != nullptr)
        {
            line_end = _definition_end(main_text, line_end);
            at = line_end < main_text.length ? line_end + 1 : line_end;
        }
        else if (names && named != nullptr)
        {
            kept = core::push(&written, '(');
            for (uint32_t index = 0; index < named->call.length && kept; index++)
            {
                kept = core::push(&written, named->call.data[index]);
            }
            kept = kept && core::push(&written, ')');
            at = end;
        }
        else
        {
            kept = core::push(&written, main_text.data[at]);
            at++;
        }
    }
    kept = kept && generator::copy(program, twin);
    if (kept)
    {
        twin->bytes.count = 0;
        twin->files.count = 0;
        twin->ranges.count = 0;
        twin->twins.count = 0;
        twin->twin_bytes.count = 0;
        for (uint32_t file = 0; file < program->files.count && kept; file++)
        {
            kept = _add_file(twin, generator::path(program, file), file == 0 ? core::string_view_t{.data = written.data, .length = written.count} : generator::text(program, file));
        }
    }
    core::destroy(&written);
    return kept;
}

// ---- where a run of Q11's calls traps (AQ498) -----------------------------------------------------------------------

// Q11's assertions in `main`, `assert(R_n == <call>)` or with `bit_cast[uintN](R_n)`, each a statement of main's body,
// in the order written: its constant's number and where its statement ends, at the newline after its last line. A
// statement's lines after its first are those indented deeper, or as deep and starting with a closer (a match's `}`
// among its call's arguments, then the call's and the assertion's parentheses), as the generator writes them.
struct _constant_assertion_t
{
    uint32_t number;
    uint32_t end;
    uint32_t indent;
};

static uint32_t _indent_of(core::string_view_t text, uint32_t at)
{
    uint32_t indent = 0;
    while (at + indent < text.length && text.data[at + indent] == ' ')
    {
        indent++;
    }
    return indent;
}

static bool _starts(core::string_view_t text, uint32_t at, const char *prefix)
{
    uint32_t length = static_cast<uint32_t>(strlen(prefix));
    return text.length - at >= length && memcmp(text.data + at, prefix, length) == 0;
}

static uint32_t _line_end(core::string_view_t text, uint32_t at)
{
    while (at < text.length && text.data[at] != '\n')
    {
        at++;
    }
    return at;
}

static bool _constant_assertions(core::string_view_t text, core::array_t<_constant_assertion_t> *found)
{
    uint32_t at = 0;
    while (at < text.length && !_starts(text, at, "main :: function("))
    {
        at = _line_end(text, at) + 1;
    }
    at = at < text.length ? _line_end(text, at) + 1 : at;
    bool kept = true;
    while (kept && at < text.length && text.data[at] != '}')
    {
        uint32_t indent = _indent_of(text, at);
        uint32_t end = _line_end(text, at);
        while (end + 1 < text.length)
        {
            uint32_t next = end + 1;
            uint32_t next_indent = _indent_of(text, next);
            char first = next + next_indent < text.length ? text.data[next + next_indent] : '\n';
            if (first == '\n' || !(next_indent > indent || (next_indent == indent && (first == '}' || first == ')' || first == ']'))))
            {
                break;
            }
            end = _line_end(text, next);
        }
        uint32_t name = at + indent;
        if (indent > 0 && _starts(text, name, "assert("))
        {
            name += 7;
            name += _starts(text, name, "bit_cast[uint32](") || _starts(text, name, "bit_cast[uint64](") ? 17 : 0;
            uint32_t number = 0;
            uint32_t past = 0;
            if (_constant_name(text, name, &number, &past))
            {
                kept = core::push(found, _constant_assertion_t{.number = number, .end = end, .indent = indent});
            }
        }
        at = end + 1;
    }
    return kept;
}

// The message of the marker the oracle writes after a Q11 assertion, which no program of the generator's writes. It
// names no `R_n`, so a twin's rewriting of the trapping constants leaves it as it is.
static const char _MARKER[] = "the oracle's Q11 marker";

// `program` with `assert(false, "<marker>")` written after the statement that ends at `end` of main.pyco, at its
// indent, into `marked`, which the caller destroys. False when the allocator refused.
static bool _marked(const generator::program_t *program, uint32_t end, uint32_t indent, generator::program_t *marked)
{
    core::string_view_t main_text = generator::text(program, 0);
    core::array_t<char> written = {.allocator = program->allocator};
    bool kept = true;
    for (uint32_t at = 0; at < main_text.length && kept; at++)
    {
        kept = core::push(&written, main_text.data[at]);
        if (at == end)
        {
            for (uint32_t space = 0; space < indent && kept; space++)
            {
                kept = core::push(&written, ' ');
            }
            static const char ASSERT[] = "assert(false, \"";
            for (uint32_t index = 0; index + 1 < sizeof(ASSERT) && kept; index++)
            {
                kept = core::push(&written, ASSERT[index]);
            }
            for (uint32_t index = 0; index + 1 < sizeof(_MARKER) && kept; index++)
            {
                kept = core::push(&written, _MARKER[index]);
            }
            kept = kept && core::push(&written, '"') && core::push(&written, ')') && core::push(&written, '\n');
        }
    }
    kept = kept && generator::copy(program, marked);
    if (kept)
    {
        marked->bytes.count = 0;
        marked->files.count = 0;
        marked->ranges.count = 0;
        marked->twins.count = 0;
        marked->twin_bytes.count = 0;
        for (uint32_t file = 0; file < program->files.count && kept; file++)
        {
            kept = _add_file(marked, generator::path(program, file), file == 0 ? core::string_view_t{.data = written.data, .length = written.count} : generator::text(program, file));
        }
    }
    core::destroy(&written);
    return kept;
}

// How a marked program's O0 run, by the interpreter, ended: at the marker, so every statement before it returned; by
// a trap of a limit or by a cap of the tests' own, which a constant's run at compile time meets by other limits than
// the oracle's runs (`LIMITS`), so it places nothing; by another trap, `trap`; or it did not build or run, as `why`
// says. With the steps it took, and the bytes it allocated and those its forms walked besides.
enum class _marker_t : uint8_t
{
    reached,
    limited,
    trapped,
    unbuilt,
};

struct _marked_run_t
{
    _marker_t ended;
    ir::trap_t trap;
    const char *why;
    uint64_t steps;
    uint64_t bytes;
};

static bool _limit_trap(ir::trap_t trap)
{
    return trap == ir::trap_t::budget_exhausted || trap == ir::trap_t::stack_overflow || trap == ir::trap_t::out_of_memory;
}

// The host a program is compiled and run with: its own, where it was drawn with one, on the heap's allocator, so a
// refusal of the oracle's is never the host's; else none, and then the runner's test host is its compiler's.
struct _offered_t
{
    const host::declarations_t *declared;
    differential::compared_host_t *hosted;
};

static _offered_t _offer(const generator::program_t *program, differential::offered_module_t *module, oracle_report_t *report, bool named_alone = false)
{
    if (program->module.count == 0)
    {
        return {.declared = nullptr, .hosted = nullptr};
    }
    core::string_builder_t refused = {.bytes = {.allocator = heap_allocator()}};
    if (!differential::make_offered_module(heap_allocator(), program->module.data, named_alone, module, &refused) && report != nullptr)
    {
        _fail(report, oracle_check_t::host, core::view(&refused));
    }
    core::destroy(&refused.bytes);
    return {.declared = &module->declared, .hosted = &module->hosted};
}

static void _give_back(const generator::program_t *program, differential::offered_module_t *module)
{
    if (program->module.count > 0)
    {
        differential::destroy(module);
    }
}

static _marked_run_t _marker_run(const allocator_t *allocator, const generator::program_t *program)
{
    core::array_t<char> texts = {.allocator = allocator};
    core::array_t<ir_file_t> files = {.allocator = allocator};
    _marked_run_t marked = {.ended = _marker_t::unbuilt, .trap = ir::trap_t::none, .why = "the allocator refused its files", .steps = 0, .bytes = 0};
    if (_files_of(program, &texts, &files))
    {
        built_program_t built = {};
        differential::offered_module_t module;
        const _offered_t offered = _offer(program, &module, nullptr);
        build_program(allocator, files.data, files.count, true, &built, {}, offered.declared);
        marked.why = "it did not compile";
        if (built.compiled && built.built)
        {
            interpreter::outcome_t run = {.allocator = allocator};
            differential::work_t made = {.limit = differential::WORK_BYTES_MOST * differential::WORK_INTERPRETER_TIMES, .made = 0, .refused = false};
            differential::work_allocator_t working = {.parent = allocator, .work = &made, .view = {}};
            uint64_t unpaid = 0;
            interpreter::ran_t ran = interpreter::ran_t::refused;
            core::string_builder_t difference = {.bytes = {.allocator = allocator}};
            const differential::compared_t generated = differential::interpret(allocator, &built.ir, &built.registry, static_cast<uint32_t>(built.ir.entry),
                                                      {.recursion_limit = LIMITS.recursion_limit, .step_budget = LIMITS.step_budget, .run_parent = differential::working(&working), .unpaid = &unpaid, .unpaid_limit = differential::UNPAID_BYTES_MOST * differential::WORK_INTERPRETER_TIMES}, offered.hosted, &run, &ran, &difference);
            core::destroy(&difference.bytes);
            ran = generated == differential::compared_t::alike ? ran : interpreter::ran_t::refused;
            marked.why = "its run did not end";
            marked.steps = run.steps;
            marked.bytes = made.made + unpaid;
            if (ran == interpreter::ran_t::ran)
            {
                bool marker = run.trap == ir::trap_t::assertion_failed && run.has_message && core::equal(core::view(&run.message), core::text(_MARKER));
                marked.trap = run.trap;
                marked.ended = marker ? _marker_t::reached : _limit_trap(run.trap) ? _marker_t::limited : _marker_t::trapped;
            }
            else if (ran == interpreter::ran_t::capped || ran == interpreter::ran_t::unpaid || made.refused)
            {
                marked.ended = _marker_t::limited;
            }
            else if (generated != differential::compared_t::alike)
            {
                // A program that calls a host is run beside its bytecode, which a pressure function's E9909 leaves it
                // without (AQ782): a run its own limit kept from being made places nothing, as one a limit ended.
                oracle_report_t pressed = empty_report(allocator);
                marked.ended = _pressure_limited(allocator, program, &built, &pressed) ? _marker_t::limited : _marker_t::unbuilt;
                destroy(&pressed);
            }
            interpreter::destroy(&run);
        }
        destroy(&built);
        _give_back(program, &module);
    }
    core::destroy(&files);
    core::destroy(&texts);
    return marked;
}

// Fails `report` with `holds`: Q11's constant R_<number> and its call's run disagree, as `what` says, and the marked
// run ended as `run` says.
static void _fail_placed(oracle_report_t *report, uint32_t number, const char *what, const _marked_run_t &run)
{
    core::string_builder_t difference = {.bytes = {.allocator = report->detail.bytes.allocator}};
    core::string_view_t ended = run.ended == _marker_t::unbuilt ? core::text(run.why) : run.ended == _marker_t::reached ? core::text("reached the marker") : run.trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(run.trap);
    PYCO_SCRIPT_UNUSED(core::append(&difference, core::text("Q11 (AQ498): the constant R_")) && core::append_unsigned(&difference, number) && core::append(&difference, core::text(what)) &&
                       core::append(&difference, core::text("; the marked run: ")) && core::append(&difference, ended) && core::append(&difference, core::text(", steps ")) && core::append_unsigned(&difference, run.steps) &&
                       core::append(&difference, core::text(", bytes ")) && core::append_unsigned(&difference, run.bytes));
    _fail(report, oracle_check_t::holds, core::view(&difference));
    core::destroy(&difference.bytes);
}

// A program that compiled, whose O0 run trapped with a kind no assertion and no limit is: when it holds Q11's
// assertions, its run with a marker after the last of them must reach the marker, since every constant returned, so
// each call's run returns the same value. A trap before the marker is a constant that returned where its call's run
// traps.
static void _judge_constants_returned(const allocator_t *allocator, const generator::program_t *program, oracle_report_t *report)
{
    core::array_t<_constant_assertion_t> assertions = {.allocator = allocator};
    if (!_constant_assertions(generator::text(program, 0), &assertions))
    {
        _fail(report, oracle_check_t::refused, core::text("the oracle's list of Q11's assertions"));
    }
    else if (assertions.count > 0)
    {
        const _constant_assertion_t &last = assertions.data[assertions.count - 1];
        generator::program_t marked = {};
        if (!_marked(program, last.end, last.indent, &marked))
        {
            _fail(report, oracle_check_t::refused, core::text("the oracle's marked program"));
        }
        else
        {
            _marked_run_t run = _marker_run(allocator, &marked);
            if (run.ended != _marker_t::reached && run.ended != _marker_t::limited)
            {
                _fail_placed(report, last.number, " and the constants before it returned, and the program's run traps before main passes their assertions", run);
            }
        }
        generator::destroy(&marked);
    }
    core::destroy(&assertions);
}

// The trapping constants' twin placed (AQ498): with a marker after the assertion before the first trapped constant's,
// its run must reach the marker, since every constant before it returned; with the marker after that constant's own
// assertion, it must trap there with the kind its E1802 names. So the twin's trap is that assertion's. The fault
// `constant_place` writes the second marker where the first is, so a twin that traps in its assertion is read as
// passing it. For a constant that met E9903 (`named` is `none`, AQ593) the second run ends as it may, at the marker or
// by a trap the constant's run never came to, and what it did past the first is held to the floor, unless a limit
// ended it; the fault `constant_limit` reads it as having done nothing.
static void _place_constants_trapped(const allocator_t *allocator, const generator::program_t *program, core::array_t<_constant_trap_t> *trapped, uint32_t first_number, ir::trap_t named, oracle_report_t *report, oracle_fault_t fault)
{
    core::array_t<_constant_assertion_t> assertions = {.allocator = allocator};
    bool listed = _constant_assertions(generator::text(program, 0), &assertions);
    uint32_t at = 0;
    while (listed && at < assertions.count && assertions.data[at].number != first_number)
    {
        at++;
    }
    if (!listed)
    {
        _fail(report, oracle_check_t::refused, core::text("the oracle's list of Q11's assertions"));
    }
    _marked_run_t before = {};
    for (uint32_t side = at == 0 ? 1u : 0u; listed && at < assertions.count && side < 2 && report->check == oracle_check_t::none; side++)
    {
        bool misplaced = side == 1 && fault == oracle_fault_t::constant_place && at > 0;
        const _constant_assertion_t &after = assertions.data[side == 0 || misplaced ? at - 1 : at];
        generator::program_t marked = {};
        generator::program_t twin = {};
        core::string_builder_t detail = {.bytes = {.allocator = allocator}};
        if (!_marked(program, after.end, after.indent, &marked) || !_constants_as_calls(&marked, trapped, &twin, &detail))
        {
            _fail(report, oracle_check_t::refused, core::text("the oracle's marked twin"));
        }
        else
        {
            _marked_run_t run = _marker_run(allocator, &twin);
            if (side == 0 && run.ended != _marker_t::reached && run.ended != _marker_t::limited)
            {
                _fail_placed(report, first_number, " is in error, and the twin's run traps before its assertion, where every constant before it returned", run);
            }
            else if (side == 1 && named != ir::trap_t::none && run.ended != _marker_t::limited && (run.ended != _marker_t::trapped || run.trap != named))
            {
                _fail_placed(report, first_number, " is E1802, and the twin's run does not trap with its kind in its assertion", run);
            }
            else if (side == 1 && named == ir::trap_t::none)
            {
                bool nothing = fault == oracle_fault_t::constant_limit;
                bool worked = run.steps - before.steps >= LIMITED_STEPS_LEAST || run.bytes - before.bytes >= LIMITED_BYTES_LEAST;
                if (run.ended == _marker_t::unbuilt || nothing || (run.ended != _marker_t::limited && !worked))
                {
                    _fail_placed(report, first_number, " is E9903, and its call's run ends at no limit and does little work", run);
                }
            }
            before = run;
        }
        core::destroy(&detail.bytes);
        generator::destroy(&twin);
        generator::destroy(&marked);
    }
    core::destroy(&assertions);
}

// Every constant `R_n` of main.pyco that is not among `trapped` pushed there, quiet. False when the allocator refused.
static bool _add_quiet_constants(const generator::program_t *program, core::array_t<_constant_trap_t> *trapped)
{
    core::string_view_t main_text = generator::text(program, 0);
    bool kept = true;
    for (uint32_t start = 0; start < main_text.length && kept;)
    {
        uint32_t end = _line_end(main_text, start);
        _constant_trap_t constant = {.number = 0, .trap = ir::trap_t::none, .quiet = true, .call = {}};
        bool listed = !_constant_line(core::slice(main_text, start, end), &constant.number, &constant.call);
        for (uint32_t index = 0; index < trapped->count && !listed; index++)
        {
            listed = trapped->data[index].number == constant.number;
        }
        kept = listed || core::push(trapped, constant);
        start = end + 1;
    }
    return kept;
}

// `judge`, for a program or for the twin of one whose constants trapped (`of_constants`). In a twin, the trap is
// placed by `_place_constants_trapped`, not by `_judge_constants_returned`: an assertion after the trapping constant's
// is never reached there.
static void _judge(const allocator_t *allocator, const generator::program_t *program, oracle_report_t *report, oracle_fault_t fault, bool of_constants, bool made);

// Judges the program whose constants `trapped` met E1802, or E9903 for their work (AQ593), by its twin with them
// written as their calls, into `report`: the twin's report, a constant run counted each, and `holds` when the twin's O0
// run does not trap with the kind the first constant's E1802 names, or did too little for its E9903. A twin whose
// pressure function meets E9909 has no such run (AQ782): its marked runs, on the IR alone where the program calls no
// host, hold it by themselves.
static void _judge_constants_trapped(const allocator_t *allocator, const generator::program_t *program, core::array_t<_constant_trap_t> *trapped, oracle_report_t *report, oracle_fault_t fault)
{
    generator::program_t twin = {};
    uint32_t errors = trapped->count;
    uint32_t limited = 0;
    for (uint32_t index = 0; index < errors; index++)
    {
        limited += trapped->data[index].trap == ir::trap_t::none ? 1 : 0;
    }
    if ((limited > 0 && !_add_quiet_constants(program, trapped)) || !_constants_as_calls(program, trapped, &twin, &report->detail))
    {
        bool refused = report->detail.bytes.count == 0;
        report->check = refused ? oracle_check_t::refused : oracle_check_t::holds;
        PYCO_SCRIPT_UNUSED(refused && core::append(&report->detail, core::text("the oracle's twin of the trapping constants")));
        return;
    }
    const _constant_trap_t *first = &trapped->data[0];
    for (uint32_t index = 1; index < errors; index++)
    {
        first = trapped->data[index].number < first->number ? &trapped->data[index] : first;
    }
    ir::trap_t named = first->trap;
    if (fault == oracle_fault_t::constant_trap && named != ir::trap_t::none)
    {
        named = named == ir::trap_t::integer_overflow ? ir::trap_t::division_by_zero : ir::trap_t::integer_overflow;
    }
    if (named == ir::trap_t::none)
    {
        // Before the twin's own judge, whose runs together may pass the program's work and end there, passed over.
        oracle_report_t placed = empty_report(allocator);
        _place_constants_trapped(allocator, program, trapped, first->number, named, &placed, fault);
        if (placed.check != oracle_check_t::none)
        {
            generator::destroy(&twin);
            destroy(report);
            *report = placed;
            return;
        }
        destroy(&placed);
    }
    oracle_report_t judged = {};
    bool own = fault == oracle_fault_t::constant_trap || fault == oracle_fault_t::constant_place || fault == oracle_fault_t::constant_limit;
    _judge(allocator, &twin, &judged, own ? oracle_fault_t::none : fault, true, false);
    generator::destroy(&twin);
    destroy(report);
    *report = judged;
    report->constants_trapped += errors - limited;
    report->constants_unrun += named != ir::trap_t::none && report->pressure_limited ? 1 : 0;
    report->constants_limited += limited;
    if (report->check != oracle_check_t::none)
    {
        PYCO_SCRIPT_UNUSED(core::append(&report->detail, core::text(" (Q11: the program with its trapping constants written as their calls)")));
    }
    else if (named != ir::trap_t::none && !report->pressure_limited && report->trap != named && !_limit_trap(report->trap))
    {
        core::string_builder_t difference = {.bytes = {.allocator = allocator}};
        core::string_view_t ran = report->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(report->trap);
        PYCO_SCRIPT_UNUSED(core::append(&difference, core::text("Q11: the constant R_")) && core::append_unsigned(&difference, first->number) && core::append(&difference, core::text(" traps with `")) && core::append(&difference, ir::trap_name(named)) &&
                           core::append(&difference, core::text("` (E1802), and its call's run at O0 ")) && core::append(&difference, report->trap == ir::trap_t::none ? core::text("") : core::text("traps with ")) && core::append(&difference, ran));
        _fail(report, oracle_check_t::holds, core::view(&difference));
        core::destroy(&difference.bytes);
    }
    else if (named != ir::trap_t::none)
    {
        _place_constants_trapped(allocator, program, trapped, first->number, named, report, fault);
    }
}

// A program whose block holds a constant whole (plans/006-abstraction 05 R16), judged again with none held, so code
// makes each before the outermost loop that reads it: it ends as `held` did, at O0 and optimized. No generated
// constant comes near the library's own limits, so nothing else that is drawn takes that path. One that a limit or its
// work ends then is passed over, and `made` says that it was held.
static void _judge_made(const allocator_t *allocator, const generator::program_t *program, core::view_t<const ir_file_t> files, const interpreter::outcome_t *held, oracle_report_t *report, oracle_fault_t fault, const _offered_t &offered)
{
    oracle_report_t made = empty_report(allocator);
    built_program_t built = {};
    build_program(allocator, files.data, files.count, true, &built, {.alone = 0, .base = 0, .total = 1, .walk = 0}, offered.declared);
    interpreter::outcome_t first = {.allocator = allocator};
    interpreter::outcome_t optimized = {.allocator = allocator};
    core::string_builder_t difference = {.bytes = {.allocator = allocator}};
    bool compared = false;
    if (!built.built)
    {
        _fail(&made, built.violation.bytes.count > 0 ? oracle_check_t::verifier : oracle_check_t::refused, core::view(&built.violation));
    }
    else if (_level(allocator, program, &built, "at O0, no constant held whole", &first, &made, oracle_fault_t::none, offered.hosted, false) && !_limit_trap(first.trap))
    {
        if (fault == oracle_fault_t::made_results)
        {
            _tamper(&first);
        }
        if (!interpreter::same(held, &first, &difference))
        {
            _fail(&made, oracle_check_t::made, core::view(&difference));
        }
        else if (!optimize_program(&built))
        {
            _fail(&made, oracle_check_t::passes, core::view(&built.violation));
        }
        else if (_level(allocator, program, &built, "optimized, no constant held whole", &optimized, &made, oracle_fault_t::none, offered.hosted, false))
        {
            compared = interpreter::same(&first, &optimized, &difference);
            if (!compared)
            {
                _fail(&made, oracle_check_t::optimized, core::view(&difference));
            }
        }
    }
    report->made = compared && built.ir._whole_bytes == 0 ? 1 : 0; // no constant held whole, as asked
    if (made.check != oracle_check_t::none && made.check != oracle_check_t::refused)
    {
        _fail(report, made.check, core::view(&made.detail));
    }
    core::destroy(&difference.bytes);
    interpreter::destroy(&optimized);
    interpreter::destroy(&first);
    destroy(&built);
    destroy(&made);
}

// The first line at which two listings differ, as each has it.
static void _append_first_difference(const core::string_builder_t (&listings)[2], core::string_builder_t *out)
{
    const core::string_view_t one = core::view(&listings[0]);
    const core::string_view_t other = core::view(&listings[1]);
    uint32_t start = 0;
    for (uint32_t at = 0; at < one.length && at < other.length && one.data[at] == other.data[at]; at++)
    {
        start = one.data[at] == '\n' ? at + 1 : start;
    }
    for (const core::string_builder_t &listing : listings)
    {
        const core::string_view_t text = core::view(&listing);
        uint32_t end = start;
        while (end < text.length && text.data[end] != '\n')
        {
            end++;
        }
        PYCO_SCRIPT_UNUSED(core::append(out, core::text("\n    ")) && core::append(out, {.data = text.data + start, .length = end - start}));
    }
}

// A program records what it uses of its host and nothing else (20, "Host modules"): its block over the module is the
// one it has over a host that never offered what the program doesn't name, whatever the order of the rows.
static void _judge_unnamed(const allocator_t *allocator, const generator::program_t *program, core::view_t<const ir_file_t> files, oracle_report_t *report)
{
    bytecode::verified_program_t blocks[2] = {};
    uint32_t made = 0;
    bool failed = false;
    for (uint32_t which = 0; which < 2 && report->check == oracle_check_t::none; which++)
    {
        differential::offered_module_t module;
        const _offered_t offered = _offer(program, &module, report, which == 1);
        built_program_t built = {};
        diagnostics::list_t list = {.allocator = allocator};
        core::string_builder_t message = {.bytes = {.allocator = allocator}};
        build_program(allocator, files.data, files.count, true, &built, {}, offered.declared);
        const bool optimized = built.built && optimize_program(&built);
        const codegen::generated_t ended = optimized ? codegen::generate(allocator, &built.ir, &built.registry, &list, &blocks[which], &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .unoptimized = plain_forms(&built)})
                                                     : codegen::generated_t::refused;
        made += ended == codegen::generated_t::generated ? 1 : 0;
        // No block is a failure but where the allocator refused: the program has one over its own host.
        failed = failed || diagnostics::has_errors(&built.diagnostics) || built.violation.bytes.count > 0 || (optimized && ended != codegen::generated_t::generated && ended != codegen::generated_t::refused);
        core::destroy(&message.bytes);
        diagnostics::destroy(&list);
        destroy(&built);
        _give_back(program, &module);
    }
    if (failed && report->check == oracle_check_t::none)
    {
        _fail(report, oracle_check_t::host, core::text("it gives no block over a host without what it never names")); // AQ771
    }
    const bytecode::program_t *one = bytecode::program(&blocks[0]);
    const bytecode::program_t *other = bytecode::program(&blocks[1]);
    if (made == 2 && (one->size != other->size || memcmp(one->block, other->block, one->size) != 0))
    {
        core::string_builder_t shown[2] = {{.bytes = {.allocator = allocator}}, {.bytes = {.allocator = allocator}}};
        _fail(report, oracle_check_t::host, core::text("the block is another over a host without what the program never names"));
        if (bytecode::disassemble(one, nullptr, &shown[0]) && bytecode::disassemble(other, nullptr, &shown[1]))
        {
            _append_first_difference(shown, &report->detail);
        }
        core::destroy(&shown[0].bytes);
        core::destroy(&shown[1].bytes);
    }
    bytecode::destroy(&blocks[0]);
    bytecode::destroy(&blocks[1]);
}

void judge(const allocator_t *allocator, const generator::program_t *program, oracle_report_t *report, oracle_fault_t fault, bool made)
{
    _judge(allocator, program, report, fault, false, made);
}

static void _judge(const allocator_t *allocator, const generator::program_t *program, oracle_report_t *report, oracle_fault_t fault, bool of_constants, bool made)
{
    *report = empty_report(allocator);
    core::array_t<char> texts = {.allocator = allocator};
    core::array_t<ir_file_t> files = {.allocator = allocator};
    if (!_files_of(program, &texts, &files))
    {
        _fail(report, oracle_check_t::refused, core::text("the oracle's copy of the files"));
        core::destroy(&files);
        core::destroy(&texts);
        return;
    }
    differential::offered_module_t module;
    const _offered_t offered = _offer(program, &module, report);
    built_program_t built = {};
    build_program(allocator, files.data, files.count, true, &built, {}, offered.declared);
    report->constant_steps = built.constant_steps;
    interpreter::outcome_t built_run = {.allocator = allocator};
    interpreter::outcome_t optimized_run = {.allocator = allocator};
    core::array_t<_constant_trap_t> trapped = {.allocator = allocator};
    // A compiled program whose run trapped with a kind no assertion and no limit is: Q11's constants, which all
    // returned, are placed before that trap (AQ498) once this build is given back.
    bool returned_trapped = false;
    // Q11's constants that trap: judged below, by the program with them written as their calls, once this build is
    // given back.
    bool constants_trapped = !built.compiled && _constants_trapped(&built, &trapped);
    if (built.model.run_faulted)
    {
        PYCO_SCRIPT_UNUSED(diagnostics::render_text(&built.diagnostics, &built.registry, &report->detail));
        _fail(report, oracle_check_t::faulted, core::text("a constant's run broke on a fault of ours"));
    }
    else if (!built.compiled && !constants_trapped)
    {
        // The first error, by its code, each code once, and every diagnostic rendered.
        bool every = true;
        for (uint32_t index = 0; index < diagnostics::count(&built.diagnostics); index++)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&built.diagnostics, index);
            uint32_t code = shown.severity == diagnostics::severity_t::error ? static_cast<uint32_t>(shown.code) : 0;
            report->errors += code != 0 ? 1u : 0u;
            report->code = report->code == 0 ? code : report->code;
            bool held = code == 0;
            for (uint32_t kept = 0; kept < report->codes.count && !held; kept++)
            {
                held = report->codes.data[kept] == code;
            }
            every = (held || core::push(&report->codes, code)) && every;
            every = (code == 0 || core::push(&report->places, error_place_t{.code = code, .offset = source::position(&built.registry, shown.range.start).offset})) && every;
            for (uint32_t label = 0; label < shown.labels.count && code == static_cast<uint32_t>(diagnostics::code_t::e0603); label++)
            {
                every = core::push(&report->places, error_place_t{.code = code, .offset = source::position(&built.registry, shown.labels.data[label].range.start).offset}) && every;
            }
        }
        PYCO_SCRIPT_UNUSED(diagnostics::render_text(&built.diagnostics, &built.registry, &report->detail));
        bool unsupported = built.model.status == semantic::status_t::unsupported;
        report->check = !every ? oracle_check_t::refused : unsupported ? oracle_check_t::unsupported : oracle_check_t::diagnostic;
    }
    else if (!built.built)
    {
        bool violated = built.violation.bytes.count > 0;
        if (!violated)
        {
            PYCO_SCRIPT_UNUSED(diagnostics::render_text(&built.diagnostics, &built.registry, &report->detail));
        }
        _fail(report, violated ? oracle_check_t::verifier : oracle_check_t::diagnostic, core::view(&built.violation));
    }
    else if (_level(allocator, program, &built, "at O0", &built_run, report, fault, offered.hosted, true))
    {
        report->trap = built_run.trap;
        const bool raised = built_run.trap == ir::trap_t::host_trap;
        // One that a limit ended inside a function its host had called ends by the module's trap too, which is how the
        // module gives back a function of the script's that trapped.
        const bool limited = built_run.steps >= LIMITS.step_budget || built_run.deepest >= LIMITS.recursion_limit;
        if (raised && !program->host_raises && !limited)
        {
            _fail(report, oracle_check_t::holds, core::text("the module's trap was raised, and no call of the program's raises it"));
        }
        returned_trapped = !raised && built_run.trap != ir::trap_t::none && built_run.trap != ir::trap_t::assertion_failed && !_limit_trap(built_run.trap);
        report->steps = built_run.steps;
        report->deepest = built_run.deepest;
        bool copied = true;
        for (uint32_t result = 0; result < built_run.results.count && copied; result++)
        {
            copied = core::push(&report->results, built_run.results.data[result]);
        }
        if (!copied)
        {
            _fail(report, oracle_check_t::refused, core::text("the O0 run's results"));
        }
        if (built_run.trap == ir::trap_t::assertion_failed && program->planted[static_cast<uint32_t>(ir::trap_t::assertion_failed)] == 0)
        {
            // An assertion the generator writes holds unless it planted its trap: one that fails is the program's own
            // answer wrong at every level alike, which no comparison of the levels sees (AQ442's kind).
            _fail(report, oracle_check_t::holds, core::text("an assertion trapped, and the program planted no assertion trap"));
        }
        core::string_builder_t difference = {.bytes = {.allocator = allocator}};
        // Seven programs in sixteen without one or more of 008/02's passes (Z4, S17), told by its bytes: where one is
        // wrong, what fails with it left out isn't its work.
        constexpr uint32_t NUMBERING = 1u << static_cast<uint32_t>(ir::pass_t::numbering);
        constexpr uint32_t FORWARDING = 1u << static_cast<uint32_t>(ir::pass_t::forwarding);
        constexpr uint32_t PROMOTION = 1u << static_cast<uint32_t>(ir::pass_t::promotion);
        static const char *const FORMS[] = {"optimized", "optimized, without numbering", "optimized, without forwarding", "optimized, without numbering and forwarding", "optimized, without promotion", "optimized, without numbering and promotion", "optimized, without forwarding and promotion", "optimized, without numbering, forwarding and promotion"};
        const uint32_t left = program->bytes.count % 16;
        const uint32_t masked = left % 2 == 1 && left < 15 ? left / 2 + 1 : 0; // the text's place, a bit for each pass
        const uint32_t without = ((masked & 1) != 0 ? NUMBERING : 0) | ((masked & 2) != 0 ? FORWARDING : 0) | ((masked & 4) != 0 ? PROMOTION : 0);
        report->left_out = without != 0;
        if (!optimize_program(&built, without))
        {
            _fail(report, oracle_check_t::passes, core::view(&built.violation));
        }
        else if (_level(allocator, program, &built, FORMS[masked], &optimized_run, report, fault, offered.hosted, false))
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
    bool whole = made && built.built && built.ir._whole_bytes > 0;
    destroy(&built);
    if (whole && report->check == oracle_check_t::none && !report->pressure_limited && !_limit_trap(built_run.trap))
    {
        _judge_made(allocator, program, {.data = files.data, .count = files.count}, &built_run, report, fault, offered);
    }
    // One in four, by its bytes, since it is compiled twice more for it.
    if (program->module.count > 0 && !of_constants && report->check == oracle_check_t::none && !report->pressure_limited && program->bytes.count % 4 == 0)
    {
        _judge_unnamed(allocator, program, {.data = files.data, .count = files.count}, report);
    }
    report->wrote = program->module.count > 0 ? module.runs[differential::HOSTED_RUN_VM].wrote : drawn_module::writings_t{};
    _give_back(program, &module);
    interpreter::destroy(&optimized_run);
    interpreter::destroy(&built_run);
    core::destroy(&files);
    core::destroy(&texts);
    if (constants_trapped)
    {
        _judge_constants_trapped(allocator, program, &trapped, report, fault);
    }
    else if (returned_trapped && !of_constants && report->check == oracle_check_t::none)
    {
        _judge_constants_returned(allocator, program, report);
    }
    core::destroy(&trapped);
    // R15: then each folded twin, beside the program.
    for (uint32_t twin = 0; twin < program->twins.count && report->check == oracle_check_t::none; twin++)
    {
        judge_twin(allocator, program->twins.data[twin].type, generator::twin_literal(program, twin), generator::twin_opaque(program, twin), report);
    }
}

void destroy(oracle_report_t *report)
{
    core::destroy(&report->results);
    core::destroy(&report->codes);
    core::destroy(&report->places);
    core::destroy(&report->detail.bytes);
}

// ---- the twins (R15) ------------------------------------------------------------------------------------------------

// Whether bits of `type` are a float's infinity or NaN, and whether they are a NaN.
static bool _non_finite(ir::type_t type, uint64_t bits)
{
    if (ir::same(type, ir::TYPE_FLOAT32))
    {
        return (bits & 0x7F800000u) == 0x7F800000u;
    }
    return ir::same(type, ir::TYPE_FLOAT64) && (bits & 0x7FF0000000000000ull) == 0x7FF0000000000000ull;
}

static bool _nan(ir::type_t type, uint64_t bits)
{
    uint64_t fraction = ir::same(type, ir::TYPE_FLOAT32) ? bits & 0x007FFFFFu : bits & 0x000FFFFFFFFFFFFFull;
    return _non_finite(type, bits) && fraction != 0;
}

// Two values of `type` as bit_cast reads them (03): bit for bit, so the signed zeros differ, and every NaN is the
// canonical NaN, whose bits are no part of a value.
static bool _same_value(ir::type_t type, uint64_t first, uint64_t second)
{
    return first == second || (_nan(type, first) && _nan(type, second));
}

// The trap a folding error pairs with (R15, diagnostics.md and 03's "Constant expressions"), as the outcome counts it;
// `alike` for a code no trap pairs with.
static twin_outcome_t _paired(diagnostics::code_t code, ir::trap_t *trap)
{
    switch (code)
    {
    case diagnostics::code_t::e0308:
        *trap = ir::trap_t::integer_overflow;
        return twin_outcome_t::integer_overflow;
    case diagnostics::code_t::e0304:
        *trap = ir::trap_t::conversion_out_of_range;
        return twin_outcome_t::conversion_out_of_range;
    case diagnostics::code_t::e0306:
        *trap = ir::trap_t::division_by_zero;
        return twin_outcome_t::division_by_zero;
    case diagnostics::code_t::e0307:
        *trap = ir::trap_t::shift_out_of_range;
        return twin_outcome_t::shift_out_of_range;
    default:
        *trap = ir::trap_t::none;
        return twin_outcome_t::alike;
    }
}

// An error of a literal copy: its code and where it is, from the copy's first byte.
struct _twin_error_t
{
    diagnostics::code_t code;
    uint32_t first;
    uint32_t end;
};

constexpr uint32_t _TWIN_ERRORS_MOST = 16;

struct _twin_errors_t
{
    _twin_error_t errors[_TWIN_ERRORS_MOST];
    uint32_t count;
};

static void _add_error(_twin_errors_t *errors, diagnostics::code_t code, uint32_t first, uint32_t end)
{
    if (errors->count < _TWIN_ERRORS_MOST)
    {
        errors->errors[errors->count++] = {.code = code, .first = first, .end = end};
    }
}

static bool _append_text(core::string_builder_t *out, const char *text)
{
    return core::append(out, core::text(text));
}

// The folded side program's errors, each at one of its two literal copies, into `constant` and `local`; false, with
// why in `why`, when one is anywhere else.
static bool _twin_errors(const built_program_t *built, const generator::twin_spans_t &spans, _twin_errors_t *constant, _twin_errors_t *local, core::string_builder_t *why)
{
    for (uint32_t index = 0; index < diagnostics::count(&built->diagnostics); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&built->diagnostics, index);
        if (shown.severity != diagnostics::severity_t::error)
        {
            continue;
        }
        uint32_t first = source::position(&built->registry, shown.range.start).offset;
        uint32_t end = source::position(&built->registry, shown.range.end).offset;
        if (first >= spans.constant_first && end <= spans.constant_first + spans.length)
        {
            _add_error(constant, shown.code, first - spans.constant_first, end - spans.constant_first);
        }
        else if (first >= spans.local_first && end <= spans.local_first + spans.length)
        {
            _add_error(local, shown.code, first - spans.local_first, end - spans.local_first);
        }
        else
        {
            PYCO_SCRIPT_UNUSED(_append_text(why, "an error outside the literal copies: ") && core::append(why, diagnostics::code_text(shown.code)) && _append_text(why, " at `") && core::append(why, source::text(&built->registry, shown.range)) && _append_text(why, "`"));
            return false;
        }
    }
    return true;
}

// The twin's root operation, its text without the parentheses that enclose all of it, as the checker's range gives an
// operation: `[first, end)` of `literal`.
static void _root(core::string_view_t literal, uint32_t *first, uint32_t *end)
{
    *first = 0;
    *end = literal.length;
    bool enclosed = true;
    while (enclosed && *end - *first >= 2 && literal.data[*first] == '(' && literal.data[*end - 1] == ')')
    {
        uint32_t depth = 0;
        for (uint32_t at = *first; at < *end && enclosed; at++)
        {
            depth += literal.data[at] == '(' ? 1 : 0;
            depth -= literal.data[at] == ')' ? 1 : 0;
            enclosed = depth > 0 || at == *end - 1;
        }
        *first += enclosed ? 1 : 0;
        *end -= enclosed ? 1 : 0;
    }
}

// What a twin that erred must run to: the first error that pairs with a trap, its trap; else, every error E0309, an
// infinity or NaN when one is at the twin's root, and nothing more when they are all inside it, since a run carries an
// infinity on. False, with why, for an error no trap pairs with.
static bool _expected(const _twin_errors_t *errors, core::string_view_t literal, twin_outcome_t *outcome, ir::trap_t *trap, core::string_builder_t *why)
{
    *outcome = twin_outcome_t::non_finite_inside;
    *trap = ir::trap_t::none;
    uint32_t root_first = 0;
    uint32_t root_end = 0;
    _root(literal, &root_first, &root_end);
    for (uint32_t index = 0; index < errors->count; index++)
    {
        const _twin_error_t &error = errors->errors[index];
        if (error.code == diagnostics::code_t::e0309)
        {
            bool at_root = (error.first == 0 && error.end == literal.length) || (error.first == root_first && error.end == root_end);
            *outcome = at_root ? twin_outcome_t::non_finite : *outcome;
            continue;
        }
        *outcome = _paired(error.code, trap);
        if (*outcome == twin_outcome_t::alike)
        {
            PYCO_SCRIPT_UNUSED(_append_text(why, "an error no trap pairs with: ") && core::append(why, diagnostics::code_text(error.code)));
            return false;
        }
        return true;
    }
    return true;
}

static bool _same_errors(const _twin_errors_t *first, const _twin_errors_t *second)
{
    bool same = first->count == second->count;
    for (uint32_t index = 0; index < first->count && same; index++)
    {
        same = first->errors[index].code == second->errors[index].code && first->errors[index].first == second->errors[index].first && first->errors[index].end == second->errors[index].end;
    }
    return same;
}

static bool _append_value(core::string_builder_t *out, uint64_t bits)
{
    char text[32];
    snprintf(text, sizeof(text), "0x%llx", static_cast<unsigned long long>(bits));
    return core::append(out, core::text(text));
}

// The first error that is not E0309 is the trap the run meets first: the checker computes nothing past an operation
// that erred, so a twin's errors are of disjoint subtrees; finish() puts them in the order of their places; and a run
// evaluates left to right, so the first by place is the first it reaches. The generator plants no trap where a run may
// not reach it (generator.cpp, _planted).
void judge_twin(const allocator_t *allocator, ir::type_t type, core::string_view_t literal, core::string_view_t opaque, oracle_report_t *report)
{
    generator::program_t folded = {.allocator = allocator};
    generator::program_t alone = {.allocator = allocator};
    generator::twin_spans_t spans = {};
    generator::twin_spans_t alone_spans = {};
    core::array_t<char> texts = {.allocator = allocator};
    core::array_t<ir_file_t> files = {.allocator = allocator};
    core::string_builder_t why = {.bytes = {.allocator = allocator}};
    oracle_report_t run = empty_report(allocator);
    built_program_t built = {};
    twin_outcome_t outcome = twin_outcome_t::alike;
    bool written = generator::write_twin_program(type, literal, opaque, true, &folded, &spans);
    bool kept = written && _files_of(&folded, &texts, &files);
    if (kept)
    {
        build_program(allocator, files.data, files.count, true, &built);
    }
    if (!kept)
    {
        _fail(report, oracle_check_t::refused, core::text("a twin's side program"));
    }
    else if (built.compiled)
    {
        // It folded: X, the local and the opaque twin's run are one value, on every engine and level the oracle holds
        // the program to.
        judge(allocator, &folded, &run);
        report->runs += run.runs;
        if (run.check == oracle_check_t::refused)
        {
            _fail(report, oracle_check_t::refused, core::text("a twin's side program"));
        }
        else if (run.check != oracle_check_t::none)
        {
            PYCO_SCRIPT_UNUSED(_append_text(&why, "its side program failed the oracle's ") && _append_text(&why, oracle_check_name(run.check)) && _append_text(&why, ": ") && core::append(&why, core::view(&run.detail)));
        }
        else if (run.trap != ir::trap_t::none)
        {
            PYCO_SCRIPT_UNUSED(_append_text(&why, "it folded, but its run trapped with ") && core::append(&why, ir::trap_name(run.trap)));
        }
        else if (run.results.count != 3 || !_same_value(type, run.results.data[0], run.results.data[2]) || !_same_value(type, run.results.data[1], run.results.data[2]))
        {
            PYCO_SCRIPT_UNUSED(_append_text(&why, "X, the folded local and the run differ:"));
            for (uint32_t result = 0; result < run.results.count; result++)
            {
                PYCO_SCRIPT_UNUSED(_append_text(&why, " ") && _append_value(&why, run.results.data[result]));
            }
        }
    }
    else
    {
        // It erred: at both literal copies alike, and the opaque twin alone runs to the trap the first error pairs
        // with (or, for E0309, to an infinity or NaN).
        _twin_errors_t constant = {};
        _twin_errors_t local = {};
        ir::trap_t trap = ir::trap_t::none;
        bool judged = _twin_errors(&built, spans, &constant, &local, &why);
        if (judged && (constant.count == 0 || !_same_errors(&constant, &local)))
        {
            PYCO_SCRIPT_UNUSED(_append_text(&why, constant.count == 0 ? "it did not compile, and no error is at X" : "X and the folded local erred unlike"));
            judged = false;
        }
        judged = judged && _expected(&constant, literal, &outcome, &trap, &why);
        if (judged)
        {
            judged = generator::write_twin_program(type, literal, opaque, false, &alone, &alone_spans);
            destroy(&run);
            if (judged)
            {
                judge(allocator, &alone, &run);
                report->runs += run.runs;
            }
            if (!judged || run.check == oracle_check_t::refused)
            {
                _fail(report, oracle_check_t::refused, core::text("a twin's side program"));
            }
            else if (run.check != oracle_check_t::none)
            {
                PYCO_SCRIPT_UNUSED(_append_text(&why, "the opaque twin alone failed the oracle's ") && _append_text(&why, oracle_check_name(run.check)) && _append_text(&why, ": ") && core::append(&why, core::view(&run.detail)));
            }
            else if (trap != ir::trap_t::none && run.trap != trap)
            {
                PYCO_SCRIPT_UNUSED(_append_text(&why, "it erred with ") && core::append(&why, diagnostics::code_text(constant.errors[0].code)) && _append_text(&why, ", but the opaque twin's run ended with ") && core::append(&why, run.trap == ir::trap_t::none ? core::text("a return") : ir::trap_name(run.trap)));
            }
            else if (outcome == twin_outcome_t::non_finite && (run.trap != ir::trap_t::none || run.results.count != 1 || !_non_finite(type, run.results.data[0])))
            {
                PYCO_SCRIPT_UNUSED(_append_text(&why, "it erred with E0309 at its root, but the opaque twin's run gave no infinity or NaN"));
            }
        }
    }
    if (why.bytes.count > 0)
    {
        core::string_view_t side = written ? generator::text(&folded, 0) : core::string_view_t{};
        PYCO_SCRIPT_UNUSED(_append_text(&why, "\n--- the twins\n") && core::append(&why, side) && _append_text(&why, "---"));
        _fail(report, oracle_check_t::twins, core::view(&why));
    }
    else if (report->check == oracle_check_t::none)
    {
        report->twin_types[type._value]++;
        report->twin_outcomes[static_cast<uint32_t>(outcome)]++;
    }
    destroy(&run);
    destroy(&built);
    generator::destroy(&alone);
    generator::destroy(&folded);
    core::destroy(&files);
    core::destroy(&texts);
    core::destroy(&why.bytes);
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
    *report = empty_report(allocator);
    if (!generator::generate(&random, generator::HOSTED_OPTIONS, program))
    {
        return false;
    }
    destroy(report);
    judge(allocator, program, report, oracle_fault_t::none, (seed >> 32) % MADE_EVERY == 0);
    return true;
}

bool fails_alike(const oracle_report_t *first, const oracle_report_t *second)
{
    return first->check == second->check && (first->check != oracle_check_t::diagnostic || first->code == second->code);
}
