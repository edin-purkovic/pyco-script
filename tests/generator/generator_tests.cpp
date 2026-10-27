// tests/generator/generator_tests.cpp - the generator's cases (cases.h): its table against the IR's, every production
// compiling, the fuzz over generated programs with its census and its hang bound, the pressure function, the reducer
// on a planted trap, and the corpus of past failures.

#include "cases.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco;

uint64_t now_milliseconds()
{
    struct timespec now = {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<uint64_t>(now.tv_sec) * 1000 + static_cast<uint64_t>(now.tv_nsec) / 1000000;
}

// Appends one file, `path` and `text`, to `program`.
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

static const char _FILE_MARK[] = "# file: ";

bool program_of_text(const allocator_t *allocator, core::string_view_t text, generator::program_t *program)
{
    *program = {.allocator = allocator, .bytes = {.allocator = allocator}, .files = {.allocator = allocator}, .ranges = {.allocator = allocator}, .pressure = {.allocator = allocator}, .features = 0, .constructs = {}, .operations = {}, .types = {}, .planted = {}, .most_live = 0};
    const uint32_t mark_length = static_cast<uint32_t>(strlen(_FILE_MARK));
    core::string_view_t path = core::text("main.pyco");
    uint32_t first = 0;
    bool kept = true;
    // A file ends where a line opens with the mark, or at the text's end; the mark's line names the next.
    for (uint32_t at = 0; kept && at <= text.length; at++)
    {
        bool line_start = at == 0 || text.data[at - 1] == '\n';
        bool marked = at < text.length && line_start && text.length - at >= mark_length && memcmp(text.data + at, _FILE_MARK, mark_length) == 0;
        if (!marked && at < text.length)
        {
            continue;
        }
        kept = _add_file(program, path, {.data = text.data + first, .length = at - first});
        if (!marked)
        {
            break;
        }
        uint32_t name = at + mark_length;
        uint32_t name_end = name;
        while (name_end < text.length && text.data[name_end] != '\n')
        {
            name_end++;
        }
        path = {.data = text.data + name, .length = name_end - name};
        for (uint32_t index = 0; kept && index < program->files.count; index++)
        {
            kept = !core::equal(generator::path(program, index), path);
        }
        first = name_end < text.length ? name_end + 1 : name_end;
        at = first - 1;
    }
    if (!kept)
    {
        generator::destroy(program);
    }
    return kept;
}

bool text_of_program(const generator::program_t *program, core::array_t<char> *text)
{
    const uint32_t mark_length = static_cast<uint32_t>(strlen(_FILE_MARK));
    bool kept = true;
    for (uint32_t file = 0; kept && file < program->files.count; file++)
    {
        core::string_view_t path = generator::path(program, file);
        core::string_view_t written = generator::text(program, file);
        // A module's mark on a line of its own, so the text before it ends its line.
        bool ended = text->count == 0 || text->data[text->count - 1] == '\n';
        kept = file == 0 || ended || core::push(text, '\n');
        for (uint32_t at = 0; kept && file > 0 && at < mark_length; at++)
        {
            kept = core::push(text, _FILE_MARK[at]);
        }
        for (uint32_t at = 0; kept && file > 0 && at < path.length; at++)
        {
            kept = core::push(text, path.data[at]);
        }
        kept = kept && (file == 0 || core::push(text, '\n'));
        for (uint32_t at = 0; kept && at < written.length; at++)
        {
            kept = core::push(text, written.data[at]);
        }
    }
    return kept;
}

void print_program(const generator::program_t *program)
{
    core::array_t<char> text = {.allocator = program->allocator};
    if (text_of_program(program, &text))
    {
        printf("--- the program\n%.*s---\n", static_cast<int>(text.count), text.data);
    }
    else
    {
        printf("--- the program could not be printed: the allocator refused\n");
    }
    core::destroy(&text);
}

// ---- the table ------------------------------------------------------------------------------------------------------

void the_generators_table_is_the_irs(test::context_t *context)
{
    // R1: every operation of the IR's table that an evaluator computes has a production, written on the operand types
    // the IR's row takes; `T(x)` is convert or convert_checked exactly where 03's table makes it so; and each
    // deliberate conversion is written for exactly the pairs the IR converts.
    core::view_t<const generator::production_t> productions = generator::productions();
    for (uint32_t opcode = 0; opcode < ir::opcode_count(); opcode++)
    {
        const ir::operation_info_t &row = ir::operation_info(static_cast<ir::opcode_t>(opcode));
        uint32_t written = 0;
        for (uint32_t index = 0; index < productions.count; index++)
        {
            const generator::production_t &production = productions.data[index];
            if (static_cast<uint32_t>(production.opcode) == opcode)
            {
                written++;
                if (production.operand_types != row.operand_types)
                {
                    printf("%.*s: written on other operand types than the IR's row takes\n", static_cast<int>(row.name.length), row.name.data);
                    test::fail_at(context, __FILE__, __LINE__, "a production on its row's operand types");
                }
            }
        }
        if (row.evaluated && written != 1)
        {
            printf("%.*s: %u productions\n", static_cast<int>(row.name.length), row.name.data, written);
            test::fail_at(context, __FILE__, __LINE__, "one production for each operation an evaluator computes");
        }
    }
    const ir::opcode_t deliberate[] = {ir::opcode_t::saturating_convert, ir::opcode_t::wrapping_convert, ir::opcode_t::bit_cast};
    for (uint32_t from = 1; from < ir::TYPE_COUNT; from++)
    {
        for (uint32_t to = 1; to < ir::TYPE_COUNT; to++)
        {
            ir::type_t source = {from};
            ir::type_t target = {to};
            ir::opcode_t conversion = generator::conversion_of(source, target);
            if (from != to && to != ir::TYPE_BOOL._value)
            {
                bool converts = ir::converts(ir::opcode_t::convert, source, target);
                bool checked = ir::converts(ir::opcode_t::convert_checked, source, target);
                bool agrees = conversion == ir::opcode_t::convert ? converts && !checked : conversion == ir::opcode_t::convert_checked && checked && !converts;
                if (!agrees)
                {
                    printf("%.*s to %.*s: the generator's conversion is not the IR's\n", static_cast<int>(ir::type_name(source).length), ir::type_name(source).data, static_cast<int>(ir::type_name(target).length), ir::type_name(target).data);
                    test::fail_at(context, __FILE__, __LINE__, "T(x) as 03's table converts");
                }
            }
            for (ir::opcode_t opcode : deliberate)
            {
                if (from != to && generator::deliberate_of(opcode, source, target) != ir::converts(opcode, source, target))
                {
                    printf("%.*s to %.*s: the generator writes a deliberate conversion %u where the IR does not, or not where it does\n", static_cast<int>(ir::type_name(source).length), ir::type_name(source).data, static_cast<int>(ir::type_name(target).length), ir::type_name(target).data,
                           static_cast<uint32_t>(opcode));
                    test::fail_at(context, __FILE__, __LINE__, "each deliberate conversion for exactly the IR's pairs");
                }
            }
        }
    }
}

// ---- the census -----------------------------------------------------------------------------------------------------

// What a run of the fuzz reached, summed over its programs.
struct _census_t
{
    uint32_t programs;
    uint64_t bytes;
    uint64_t constructs[generator::CONSTRUCT_COUNT];
    uint64_t operations[generator::OPCODE_SLOTS];
    uint64_t types[ir::TYPE_COUNT];
    uint64_t planted[generator::TRAP_KINDS];
    uint64_t trapped[generator::TRAP_KINDS]; // by the O0 run's trap, none its returns
    uint32_t pressure_limited;
    uint32_t pressure_values[3]; // the pressure functions keeping 1 to 128 values live, 129 to 254, and more (AQ25)
    uint32_t most_live;
    uint32_t frame_most;
    uint64_t runs;
    uint64_t slowest;    // milliseconds, one program's oracle
    uint64_t steps_most; // the most steps an O0 run that returned took
};

static void _add(_census_t *census, const generator::program_t *program, const oracle_report_t *report, uint64_t milliseconds)
{
    census->programs++;
    census->bytes += program->bytes.count;
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        census->constructs[index] += program->constructs[index];
    }
    for (uint32_t index = 0; index < generator::OPCODE_SLOTS; index++)
    {
        census->operations[index] += program->operations[index];
    }
    for (uint32_t index = 0; index < ir::TYPE_COUNT; index++)
    {
        census->types[index] += program->types[index];
    }
    for (uint32_t index = 0; index < generator::TRAP_KINDS; index++)
    {
        census->planted[index] += program->planted[index];
    }
    census->pressure_limited += report->pressure_limited ? 1 : 0;
    if (program->most_live > 0)
    {
        census->pressure_values[program->most_live <= 128 ? 0 : program->most_live <= 254 ? 1
                                                                                          : 2]++;
    }
    if (!report->pressure_limited)
    {
        census->trapped[static_cast<uint32_t>(report->trap)]++;
    }
    census->most_live = program->most_live > census->most_live ? program->most_live : census->most_live;
    census->frame_most = report->frame_most > census->frame_most ? report->frame_most : census->frame_most;
    census->runs += report->runs;
    census->steps_most = report->trap == ir::trap_t::none && !report->pressure_limited && report->steps > census->steps_most ? report->steps : census->steps_most;
    census->slowest = milliseconds > census->slowest ? milliseconds : census->slowest;
}

static const char *const _TRAP_NAMES[] = {"returned", "integer_overflow", "division_by_zero", "shift_out_of_range", "conversion_out_of_range", "assertion_failed", "budget_exhausted", "stack_overflow", "out_of_memory"};
static_assert(PYCO_COUNT_OF(_TRAP_NAMES) == generator::TRAP_KINDS, "a name for each trap kind");

static void _print_census(const char *program_name, const _census_t *census)
{
    printf("%s: the generator's census: %u programs, %llu bytes, %llu runs held alike, the slowest %llu ms, the most steps a run that returned took %llu, the most values live %u, the largest frame %u, E9909 at a pressure function %u\n", program_name, census->programs, static_cast<unsigned long long>(census->bytes),
           static_cast<unsigned long long>(census->runs), static_cast<unsigned long long>(census->slowest), static_cast<unsigned long long>(census->steps_most), census->most_live, census->frame_most, census->pressure_limited);
    printf("%s: the generator's census, the pressure functions by the values they keep live: 1 to 128 %u, 129 to 254 %u, past 254 %u\n", program_name, census->pressure_values[0], census->pressure_values[1], census->pressure_values[2]);
    printf("%s: the generator's census, the O0 runs:", program_name);
    for (uint32_t index = 0; index < generator::TRAP_KINDS; index++)
    {
        printf(" %s %llu", _TRAP_NAMES[index], static_cast<unsigned long long>(census->trapped[index]));
    }
    printf("\n%s: the generator's census, the traps planted:", program_name);
    for (uint32_t index = 1; index < generator::TRAP_KINDS; index++)
    {
        printf(" %s %llu", _TRAP_NAMES[index], static_cast<unsigned long long>(census->planted[index]));
    }
    printf("\n%s: the generator's census, the constructs:", program_name);
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(index));
        printf("%s %.*s %llu", index > 0 ? "," : "", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->constructs[index]));
    }
    printf("\n%s: the generator's census, the values by type:", program_name);
    for (uint32_t index = 1; index < ir::TYPE_COUNT; index++)
    {
        core::string_view_t name = ir::type_name({index});
        printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->types[index]));
    }
    printf("\n%s: the generator's census, the operations:", program_name);
    for (uint32_t index = 0; index < generator::OPCODE_SLOTS; index++)
    {
        if (census->operations[index] > 0)
        {
            core::string_view_t name = ir::operation_info(static_cast<ir::opcode_t>(index)).name;
            printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->operations[index]));
        }
    }
    printf("\n");
}

// ---- reduction ------------------------------------------------------------------------------------------------------

struct _failure_t
{
    const allocator_t *allocator;
    const oracle_report_t *report;
};

static bool _fails_alike(void *user_data, const generator::program_t *candidate)
{
    const _failure_t *failure = static_cast<const _failure_t *>(user_data);
    oracle_report_t report = {};
    judge(failure->allocator, candidate, &report);
    bool alike = fails_alike(&report, failure->report);
    destroy(&report);
    return alike;
}

// A failing program reduced and printed, with the seed and the input that repeat it (R4).
static void _report_failure(test::context_t *context, uint64_t seed, uint32_t input, generator::program_t *program, const oracle_report_t *report)
{
    printf("the generator's fuzz, seed %llu, input %u (--seed=%llu --input=%u): %s %u: %.*s\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input, oracle_check_name(report->check), report->code, static_cast<int>(report->detail.bytes.count), report->detail.bytes.data);
    print_program(program);
    uint32_t before = program->bytes.count;
    _failure_t failure = {.allocator = context->allocator, .report = report};
    generator::reduced_t reduced = {};
    if (generator::reduce(program, _fails_alike, &failure, generator::REDUCE_CANDIDATES_MOST, generator::REDUCE_MILLISECONDS_MOST, &reduced))
    {
        printf("reduced from %u bytes to %u, %u of %u candidates kept, in %llu ms%s:\n", before, program->bytes.count, reduced.kept, reduced.candidates, static_cast<unsigned long long>(reduced.milliseconds), reduced.finished ? "" : ", stopped at its bounds");
        print_program(program);
    }
    test::fail_at(context, __FILE__, __LINE__, "a generated program the oracle refused");
}

// ---- the fuzz -------------------------------------------------------------------------------------------------------

void generated_programs_run_alike(test::context_t *context)
{
    // R1-R3, R10: generated programs, each under a mask drawn for it, judged by the oracle; a failure printed with its
    // seed and its input's index, which `--seed=N --input=K` repeats alone, and reduced; an input slower than the hang
    // bound fails as V3's hang. The census says what the run reached.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 500);
    uint32_t only = test::input(context);
    _census_t census = {};
    bool sound = true;
    for (uint32_t input = 0; input < count && sound; input++)
    {
        // Each input is 8 bytes of the run's sequence, which fuzz_one turns into a program and judges.
        uint64_t word = test::next(&random);
        if (only != test::NO_INPUT && input != only)
        {
            continue;
        }
        uint8_t data[sizeof(word)];
        memcpy(data, &word, sizeof(word));
        generator::program_t program = {};
        oracle_report_t report = {};
        uint64_t started = now_milliseconds();
        PYCO_REQUIRE(context, fuzz_one(context->allocator, data, sizeof(data), &program, &report));
        uint64_t taken = now_milliseconds() - started;
        if (report.check != oracle_check_t::none && report.check != oracle_check_t::refused)
        {
            _report_failure(context, seed, input, &program, &report);
            sound = false;
        }
        else if (taken > GENERATOR_INPUT_MILLISECONDS)
        {
            printf("the generator's fuzz, seed %llu, input %u (--seed=%llu --input=%u): %llu ms, past the bound of %llu ms (a hang, V3)\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(taken),
                   static_cast<unsigned long long>(GENERATOR_INPUT_MILLISECONDS));
            print_program(&program);
            test::fail_at(context, __FILE__, __LINE__, "an input inside the hang bound");
            sound = false;
        }
        _add(&census, &program, &report, taken);
        destroy(&report);
        generator::destroy(&program);
    }
    _print_census("pyco-generator-tests", &census);
    PYCO_CHECK(context, sound && census.programs > 0);
    // R2: guarded, most runs return, and the planted traps are the rest; a guard lost would make most of them trap.
    // A mix needs a sample: one input alone (`--input=K`), the run a failure says repeats it, may well trap.
    PYCO_CHECK(context, !sound || census.programs < MIX_PROGRAMS_LEAST || census.trapped[0] * 2 > census.programs);
    // AQ25: most pressure functions keep 129 to 254 values live, past r127 inside the frame, over a sample of them.
    uint32_t pressured = census.pressure_values[0] + census.pressure_values[1] + census.pressure_values[2];
    PYCO_CHECK(context, !sound || pressured < PRESSURE_SAMPLE_LEAST || census.pressure_values[1] * 2 > pressured);
}

void every_production_compiles(test::context_t *context)
{
    // R1: programs under every feature but planted traps and pressure each compile with no diagnostic and run alike,
    // and together they write every production and every construct those features hold.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    _census_t census = {};
    uint32_t count = test::iterations(context, 150);
    bool sound = true;
    for (uint32_t input = 0; input < count && sound; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        if (report.check != oracle_check_t::none)
        {
            _report_failure(context, seed, input, &program, &report);
            sound = false;
        }
        _add(&census, &program, &report, 0);
        destroy(&report);
        generator::destroy(&program);
    }
    core::view_t<const generator::production_t> productions = generator::productions();
    for (uint32_t index = 0; index < productions.count && sound; index++)
    {
        if (census.operations[static_cast<uint32_t>(productions.data[index].opcode)] == 0)
        {
            core::string_view_t name = ir::operation_info(productions.data[index].opcode).name;
            printf("no program wrote %.*s\n", static_cast<int>(name.length), name.data);
            test::fail_at(context, __FILE__, __LINE__, "every production written");
        }
    }
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT && sound; index++)
    {
        if (census.constructs[index] == 0 && index != static_cast<uint32_t>(generator::construct_t::pressure))
        {
            core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(index));
            printf("no program wrote %.*s\n", static_cast<int>(name.length), name.data);
            test::fail_at(context, __FILE__, __LINE__, "every construct written");
        }
    }
    PYCO_CHECK(context, sound);
}

void a_pressure_function_meets_e9909_or_compiles(test::context_t *context)
{
    // D19, R12: a pressure function of up to 300 values live across a call either compiles and runs alike, or meets
    // E9909 at its own name, which the oracle allows there alone; across these programs, half of them past the frame,
    // both happen.
    test::random_t random = {.state = 20261027};
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_PRESSURE | generator::FEATURE_CALLS;
    options.pressure_past_per_hundred = 50;
    uint32_t limited = 0;
    uint32_t compiled = 0;
    uint32_t most = 0;
    for (uint32_t input = 0; input < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        if (report.check != oracle_check_t::none)
        {
            _report_failure(context, 20261027, input, &program, &report);
            destroy(&report);
            generator::destroy(&program);
            return;
        }
        limited += report.pressure_limited ? 1 : 0;
        compiled += report.pressure_limited ? 0 : 1;
        most = program.most_live > most ? program.most_live : most;
        destroy(&report);
        generator::destroy(&program);
    }
    printf("pyco-generator-tests: the pressure function: %u programs met E9909, %u compiled, the most values live %u\n", limited, compiled, most);
    PYCO_CHECK(context, limited > 0 && compiled > 0);
}

// What the reducer's case keeps: a run that compiles, runs alike and traps with `trap`.
struct _trapping_t
{
    const allocator_t *allocator;
    ir::trap_t trap;
};

static bool _traps_alike(void *user_data, const generator::program_t *candidate)
{
    const _trapping_t *wanted = static_cast<const _trapping_t *>(user_data);
    oracle_report_t found = {};
    judge(wanted->allocator, candidate, &found);
    bool alike = found.check == oracle_check_t::none && !found.pressure_limited && found.trap == wanted->trap;
    destroy(&found);
    return alike;
}

void the_reducer_keeps_the_failure(test::context_t *context)
{
    // R4: a generated program whose run traps, reduced while it still compiles, runs alike and traps the same way:
    // smaller, and still trapping so.
    test::random_t random = {.state = 20261027};
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_ALL & ~generator::FEATURE_PRESSURE;
    options.trap_per_thousand = 300;
    for (uint32_t input = 0; input < 200; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        // A trap of an operation's, cheap to judge again: a budget's or a depth's costs each candidate its whole run.
        bool cheap = report.trap != ir::trap_t::none && report.trap != ir::trap_t::budget_exhausted && report.trap != ir::trap_t::stack_overflow;
        if (report.check == oracle_check_t::none && !report.pressure_limited && cheap)
        {
            // The "failure" kept is this trap: the oracle's check is none, and the trap's kind is the same.
            _trapping_t trapping = {.allocator = context->allocator, .trap = report.trap};
            uint32_t before = program.bytes.count;
            generator::reduced_t reduced = {};
            PYCO_CHECK(context, generator::reduce(&program, _traps_alike, &trapping, generator::REDUCE_CANDIDATES_MOST, generator::REDUCE_MILLISECONDS_MOST, &reduced));
            oracle_report_t after = {};
            judge(context->allocator, &program, &after);
            printf("pyco-generator-tests: the reducer: a program trapping with %s, from %u bytes to %u, %u of %u candidates kept, in %llu ms\n", _TRAP_NAMES[static_cast<uint32_t>(report.trap)], before, program.bytes.count, reduced.kept, reduced.candidates, static_cast<unsigned long long>(reduced.milliseconds));
            print_program(&program);
            PYCO_CHECK(context, reduced.finished && program.bytes.count < before && after.check == oracle_check_t::none && after.trap == report.trap);
            destroy(&after);
            destroy(&report);
            generator::destroy(&program);
            return;
        }
        destroy(&report);
        generator::destroy(&program);
    }
    test::fail_at(context, __FILE__, __LINE__, "a generated program that traps");
}

// What a pressure function's reduction judges with.
struct _limited_t
{
    const allocator_t *allocator;
};

// Whether `candidate` still meets E9909 at its pressure function, and nothing else.
static bool _still_limited(void *user_data, const generator::program_t *candidate)
{
    const _limited_t *limited = static_cast<const _limited_t *>(user_data);
    oracle_report_t found = {};
    judge(limited->allocator, candidate, &found);
    bool alike = found.check == oracle_check_t::none && found.pressure_limited;
    destroy(&found);
    return alike;
}

// The pressure function's values in `program`'s main.pyco, by their declarations.
static uint32_t _pressure_values(const generator::program_t *program)
{
    core::string_view_t text = generator::text(program, 0);
    core::string_view_t declaration = core::text(" := wrapping_add(v_");
    uint32_t found = 0;
    for (uint32_t at = 0; at + 7 + declaration.length <= text.length; at++)
    {
        bool line = (at == 0 || text.data[at - 1] == '\n') && memcmp(text.data + at, "    _v_", 7) == 0;
        for (uint32_t end = at + 7; line && end < text.length && text.data[end] != '\n'; end++)
        {
            if (end + declaration.length <= text.length && memcmp(text.data + end, declaration.data, declaration.length) == 0)
            {
                found++;
                break;
            }
        }
    }
    return found;
}

void the_reducer_takes_a_pressure_function_to_what_its_failure_needs(test::context_t *context)
{
    // R4, AQ26: a failure that needs pressure reduces as any other. A program whose pressure function keeps more values
    // than its frame holds, reduced while it still meets E9909 there: each value the frame does not need goes, its read
    // taken to zero and then its declaration, so fewer values are left, and the rest of the program goes too.
    test::random_t random = {.state = 20261027};
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_PRESSURE;
    options.pressure_most = 262;
    options.pressure_past_per_hundred = 100;
    for (uint32_t input = 0; input < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        uint32_t values = _pressure_values(&program);
        // Past the frame by one value at least, so one can go and E9909 still be met; few past it, so each candidate's
        // compile is short.
        if (report.check == oracle_check_t::none && report.pressure_limited && values > 255)
        {
            _limited_t limited = {.allocator = context->allocator};
            uint32_t before = program.bytes.count;
            generator::reduced_t reduced = {};
            PYCO_CHECK(context, generator::reduce(&program, _still_limited, &limited, generator::REDUCE_CANDIDATES_MOST, generator::REDUCE_MILLISECONDS_MOST, &reduced));
            uint32_t left = _pressure_values(&program);
            printf("pyco-generator-tests: the reducer: a program meeting E9909 at %u values live, from %u bytes to %u and %u values, %u of %u candidates kept, in %llu ms\n", values, before, program.bytes.count, left, reduced.kept, reduced.candidates,
                   static_cast<unsigned long long>(reduced.milliseconds));
            PYCO_CHECK(context, reduced.finished && program.bytes.count < before && left < values && _still_limited(&limited, &program));
            destroy(&report);
            generator::destroy(&program);
            return;
        }
        destroy(&report);
        generator::destroy(&program);
    }
    test::fail_at(context, __FILE__, __LINE__, "a generated program meeting E9909 with values to spare");
}

// ---- the corpus -----------------------------------------------------------------------------------------------------

void the_corpus_still_holds(test::context_t *context)
{
    // R4: each file of tests/corpus/generator, a reduced failure, opens with `# broke: ` and what it broke, and the
    // program it holds, its modules after their marks (program_of_text), now passes the oracle.
    const char *names = PYCO_CORPUS_FILES;
    uint32_t files = 0;
    for (const char *at = names; *at != '\0';)
    {
        const char *end = strchr(at, ' ');
        size_t length = end ? static_cast<size_t>(end - at) : strlen(at);
        char path[1024];
        snprintf(path, sizeof(path), "%s/%.*s", PYCO_CORPUS_DIRECTORY, static_cast<int>(length), at);
        FILE *opened = fopen(path, "rb");
        PYCO_REQUIRE(context, opened != nullptr);
        core::array_t<char> text = {.allocator = context->allocator};
        char buffer[4096];
        size_t read = 0;
        bool kept = true;
        while ((read = fread(buffer, 1, sizeof(buffer), opened)) > 0 && kept)
        {
            for (size_t index = 0; index < read && kept; index++)
            {
                kept = core::push(&text, buffer[index]);
            }
        }
        fclose(opened);
        PYCO_REQUIRE(context, kept);
        const char *broke = "# broke: ";
        PYCO_CHECK(context, text.count > strlen(broke) && memcmp(text.data, broke, strlen(broke)) == 0);
        generator::program_t program = {};
        PYCO_REQUIRE(context, program_of_text(context->allocator, {.data = text.data, .length = text.count}, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        if (report.check != oracle_check_t::none)
        {
            printf("%s: %s %u: %.*s\n", path, oracle_check_name(report.check), report.code, static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, "a corpus file the oracle passes");
        }
        destroy(&report);
        generator::destroy(&program);
        core::destroy(&text);
        files++;
        at = end ? end + 1 : at + length;
    }
    printf("pyco-generator-tests: the corpus: %u files\n", files);
}

void a_corpus_file_holds_every_file_of_its_program(test::context_t *context)
{
    // R4: a failure of a program of modules is kept whole: the fuzz prints a program as text_of_program() writes it,
    // and the corpus reads that text back, by program_of_text(), as the same files the oracle judges alike. A path a
    // mark gives twice, or main.pyco's, is refused.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    uint32_t count = test::iterations(context, 40);
    uint32_t modules = 0;
    for (uint32_t input = 0; input < count; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_REQUIRE(context, generator::generate(&random, options, &program));
        core::array_t<char> text = {.allocator = context->allocator};
        PYCO_REQUIRE(context, text_of_program(&program, &text));
        generator::program_t read = {};
        PYCO_REQUIRE(context, program_of_text(context->allocator, {.data = text.data, .length = text.count}, &read));
        bool same = read.files.count == program.files.count;
        for (uint32_t file = 0; same && file < program.files.count; file++)
        {
            same = core::equal(generator::path(&read, file), generator::path(&program, file)) && core::equal(generator::text(&read, file), generator::text(&program, file));
        }
        if (!same)
        {
            printf("seed %llu, input %u: the program read back is not the one written\n", static_cast<unsigned long long>(seed), input);
            print_program(&program);
            test::fail_at(context, __FILE__, __LINE__, "a program read back as it was written");
        }
        oracle_report_t report = {};
        judge(context->allocator, &read, &report);
        PYCO_CHECK(context, report.check == oracle_check_t::none);
        modules += program.files.count - 1;
        destroy(&report);
        generator::destroy(&read);
        core::destroy(&text);
        generator::destroy(&program);
    }
    printf("pyco-generator-tests: the corpus's form: %u programs, %u modules among them, read back as written\n", count, modules);
    PYCO_CHECK(context, count == 0 || modules > 0);
    const char *const refused[] = {"main :: function() int {\n    return 0\n}\n# file: m_0.pyco\n# file: m_0.pyco\n", "main :: function() int {\n    return 0\n}\n# file: main.pyco\n"};
    for (const char *written : refused)
    {
        generator::program_t read = {};
        PYCO_CHECK(context, !program_of_text(context->allocator, core::text(written), &read));
    }
}

// ---- the oracle
// -------------------------------------------------------------------------------------------------------

// The first program under `options`, from a fixed seed, that the oracle passes, its pressure function meeting E9909 or
// not as `pressure_limited` says, and returning when it does not.
static bool _first_passing(test::context_t *context, const generator::options_t &options, bool pressure_limited, generator::program_t *program)
{
    test::random_t random = {.state = 20261027};
    for (uint32_t input = 0; input < 200; input++)
    {
        if (!generator::generate(&random, options, program))
        {
            return false;
        }
        oracle_report_t report = {};
        judge(context->allocator, program, &report);
        bool found = report.check == oracle_check_t::none && report.pressure_limited == pressure_limited && (pressure_limited || report.trap == ir::trap_t::none);
        destroy(&report);
        if (found)
        {
            return true;
        }
        generator::destroy(program);
    }
    return false;
}

// What `judge` reports on `program` with `fault` injected.
static oracle_check_t _judged(test::context_t *context, const generator::program_t *program, oracle_fault_t fault, uint32_t *code)
{
    oracle_report_t report = {};
    judge(context->allocator, program, &report, fault);
    oracle_check_t check = report.check;
    *code = report.code;
    destroy(&report);
    return check;
}

void the_oracle_reports_each_fault(test::context_t *context)
{
    // Each of the oracle's checks against what it is there to find, so a check removed is a failing case: a run of the
    // ladder unlike the interpreter's, the optimized run unlike the built one, E9909 at a function no one marked, a
    // diagnostic, and a construct beyond M3's subset.
    generator::options_t options = generator::DEFAULT_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    generator::program_t returning = {};
    PYCO_REQUIRE(context, _first_passing(context, options, false, &returning));
    uint32_t code = 0;
    PYCO_CHECK(context, _judged(context, &returning, oracle_fault_t::none, &code) == oracle_check_t::none);
    PYCO_CHECK(context, _judged(context, &returning, oracle_fault_t::ladder_results, &code) == oracle_check_t::ladder);
    PYCO_CHECK(context, _judged(context, &returning, oracle_fault_t::optimized_results, &code) == oracle_check_t::optimized);
    generator::destroy(&returning);
    options.features = generator::FEATURE_PRESSURE | generator::FEATURE_CALLS;
    generator::program_t pressed = {};
    PYCO_REQUIRE(context, _first_passing(context, options, true, &pressed));
    // The same program with its pressure function no longer marked: its E9909 is now a diagnostic like any other.
    pressed.pressure.count = 0;
    PYCO_CHECK(context, _judged(context, &pressed, oracle_fault_t::none, &code) == oracle_check_t::diagnostic && code == static_cast<uint32_t>(diagnostics::code_t::e9909));
    generator::destroy(&pressed);
    generator::program_t wrong = {};
    PYCO_REQUIRE(context, program_of_text(context->allocator, core::text("main :: function() int {\n    return missing\n}\n"), &wrong));
    PYCO_CHECK(context, _judged(context, &wrong, oracle_fault_t::none, &code) == oracle_check_t::diagnostic && code == static_cast<uint32_t>(diagnostics::code_t::e0202));
    generator::destroy(&wrong);
    generator::program_t beyond = {};
    PYCO_REQUIRE(context, program_of_text(context->allocator, core::text("point :: struct {\n    x int\n}\n\nmain :: function() int {\n    return 0\n}\n"), &beyond));
    PYCO_CHECK(context, _judged(context, &beyond, oracle_fault_t::none, &code) == oracle_check_t::unsupported);
    generator::destroy(&beyond);
}
