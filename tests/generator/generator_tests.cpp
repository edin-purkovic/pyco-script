// tests/generator/generator_tests.cpp - the generator's cases (cases.h): its table against the IR's, every production
// compiling, the fuzz over generated programs with its census and its hang bound, the pressure function, the reducer
// on a planted trap, and the corpus of past failures.

#include "cases.h"

#include "differential/differential.h"
#include "differential/offered_module.h"
#include "ir/programs.h"

#include <pyco-script/src/compile_time/compile_time.h>
#if PYCO_SCRIPT_COVERAGE
#include <pyco-script/src/vm/vm.h>
#include <pyco-script/src/vm/vm_charging.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#include <io.h>
#else
#include <unistd.h>
#endif

using namespace pyco_script;

uint32_t planted_slow_input = UINT32_MAX;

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
// A pressure function's name (AQ363), after the last file: the oracle passes E9909 at a pressure function alone, so a
// program read back without its pressure functions' names is judged otherwise than it was.
static const char _PRESSURE_MARK[] = "# pressure: ";
// And the table of the module its host offers it, in numbers, on a line after its files (007/07-4).
static const char _HOST_MARK[] = "# host: ";

// Whether `text` holds `mark` at `at`, at a line's start.
static bool _marked_at(core::string_view_t text, uint32_t at, const char *mark)
{
    uint32_t length = static_cast<uint32_t>(strlen(mark));
    return at < text.length && (at == 0 || text.data[at - 1] == '\n') && text.length - at >= length && memcmp(text.data + at, mark, length) == 0;
}

// The pressure marks from `at` to the text's end, each a line `# pressure: <name>`, their names into `program`; false
// when a line there is no pressure mark or the allocator refused.
static bool _pressure_marks(core::string_view_t text, uint32_t at, generator::program_t *program)
{
    const uint32_t mark_length = static_cast<uint32_t>(strlen(_PRESSURE_MARK));
    bool kept = true;
    while (kept && at < text.length)
    {
        kept = _marked_at(text, at, _PRESSURE_MARK);
        uint32_t name = at + mark_length;
        uint32_t end = name;
        while (kept && end < text.length && text.data[end] != '\n')
        {
            end++;
        }
        for (uint32_t index = name; kept && index < end; index++)
        {
            kept = core::push(&program->pressure, text.data[index]);
        }
        kept = kept && end > name && core::push(&program->pressure, '\0');
        at = end + 1;
    }
    return kept;
}

bool program_of_text(const allocator_t *allocator, core::string_view_t text, generator::program_t *program)
{
    *program = {.allocator = allocator, .bytes = {.allocator = allocator}, .files = {.allocator = allocator}, .ranges = {.allocator = allocator}, .pressure = {.allocator = allocator}, .features = 0, .constructs = {}, .operations = {}, .types = {}, .planted = {}, .float_constants = {}, .most_live = 0, .main_results = {}, .main_result_count = 0, .twins = {.allocator = allocator}, .twin_bytes = {.allocator = allocator}, .generic_pairs = {.allocator = allocator}, .module = {.allocator = allocator}};
    const uint32_t mark_length = static_cast<uint32_t>(strlen(_FILE_MARK));
    core::string_view_t path = core::text("main.pyco");
    uint32_t first = 0;
    bool kept = true;
    // A file ends where a line opens with the mark, or at the text's end; the mark's line names the next.
    for (uint32_t at = 0; kept && at <= text.length; at++)
    {
        bool marked = _marked_at(text, at, _FILE_MARK);
        bool pressure = _marked_at(text, at, _PRESSURE_MARK);
        bool hosted = _marked_at(text, at, _HOST_MARK);
        if (!marked && !pressure && !hosted && at < text.length)
        {
            continue;
        }
        kept = _add_file(program, path, {.data = text.data + first, .length = at - first});
        if (hosted)
        {
            uint32_t end = at;
            while (end < text.length && text.data[end] != '\n')
            {
                end++;
            }
            kept = kept && core::resize(&program->module, 1) && generator::read_module(core::slice(text, at + static_cast<uint32_t>(strlen(_HOST_MARK)), end), program->module.data, &program->host_raises) && _pressure_marks(text, end + 1, program);
            break;
        }
        if (pressure)
        {
            kept = kept && _pressure_marks(text, at, program);
            break;
        }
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
    // Its host's module on a line of its own after the last file, that file's last line ended first.
    if (program->module.count > 0)
    {
        core::string_builder_t table = {.bytes = {.allocator = program->allocator}};
        kept = kept && (text->count == 0 || text->data[text->count - 1] == '\n' || core::push(text, '\n'));
        kept = kept && core::append(&table, core::text(_HOST_MARK)) && generator::write_module(&table, program->module.data, program->host_raises) && core::append_byte(&table, '\n');
        for (uint32_t at = 0; kept && at < table.bytes.count; at++)
        {
            kept = core::push(text, table.bytes.data[at]);
        }
        core::destroy(&table.bytes);
    }
    // Each pressure function's name on a mark's line after the last file (AQ363), the file's last line ended first.
    const uint32_t pressure_length = static_cast<uint32_t>(strlen(_PRESSURE_MARK));
    for (uint32_t at = 0, start = 0; kept && at < program->pressure.count; at++)
    {
        if (program->pressure.data[at] != '\0')
        {
            continue;
        }
        kept = text->count == 0 || text->data[text->count - 1] == '\n' || core::push(text, '\n');
        for (uint32_t index = 0; kept && index < pressure_length; index++)
        {
            kept = core::push(text, _PRESSURE_MARK[index]);
        }
        for (uint32_t index = start; kept && index < at; index++)
        {
            kept = core::push(text, program->pressure.data[index]);
        }
        kept = kept && core::push(text, '\n');
        start = at + 1;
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
    uint64_t planted[ir::TRAP_COUNT];
    uint64_t trapped[ir::TRAP_COUNT]; // by the O0 run's trap, none its returns
    uint32_t pressure_limited;
    uint32_t left_out; // optimized without one of 008/02's passes
    uint32_t pressure_values[3]; // the pressure functions keeping 1 to 128 values live, 129 to 254, and more (AQ25)
    uint32_t refusals[5];        // R7: no compiler, the compile refused, no context, out_of_memory, a trap's message lost (AQ156)
    uint32_t most_live;
    uint32_t frame_most;
    double bound_most[3]; // the most of codegen's bound a frame, a code and a block took (005/05 AQ136)
    uint64_t runs;
    uint32_t capped; // the programs an interpreter run's cap passed over (AQ198)
    uint32_t work_capped; // the programs whose work passed a run over (AQ200)
    double vm_ratio_most; // the most a VM run made over its evaluator's run, past differential::WORK_RATIO_FLOOR (AQ293)
    uint32_t unpaid;      // and whose unpaid work did (AQ201)
    uint64_t slowest;    // milliseconds, one program's oracle
    uint32_t slowest_input; // its input's number in the fuzz's run, so `--seed=N --input=K` reruns it (11 R17)
    uint64_t steps_most; // the most steps an O0 run that returned took
    uint64_t twin_types[ir::TYPE_COUNT];
    uint64_t twin_outcomes[TWIN_OUTCOMES];
    uint64_t pairs[generator::PLACE_COUNT][generator::USE_COUNT]; // the places family's, by the place and the use
    uint64_t cycles[generator::CYCLE_STEP_COUNT][2][2];
    uint64_t constants_trapped; // Q11's constants met E1802, each held to its call's run
    uint64_t constants_unrun;   // programs whose call's run E9909 kept from being made (AQ782)
    uint64_t constants_limited; // and those met E9903 for their work, each held to its call's (AQ593)
    uint64_t constant_steps_most; // the most a program's constants ran at compile time (006/05 R4)
    uint64_t made;                // programs held to themselves with no constant held whole (006/05 R16)
};

// A program's pairs and texts of the places family added to a run's; how many pairs it had.
static uint32_t _add_pairs(const generator::program_t *program, uint64_t (*pairs)[generator::USE_COUNT], uint64_t (*cycles)[2][2])
{
    uint32_t added = 0;
    for (uint32_t place = 0; place < generator::PLACE_COUNT; place++)
    {
        for (uint32_t use = 0; use < generator::USE_COUNT; use++)
        {
            pairs[place][use] += program->pairs[place][use];
            added += program->pairs[place][use];
        }
    }
    for (uint32_t cell = 0; cell < generator::CYCLE_STEP_COUNT * 4; cell++)
    {
        cycles[cell / 4][cell / 2 % 2][cell % 2] += program->cycles[cell / 4][cell / 2 % 2][cell % 2];
    }
    return added;
}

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
    for (uint32_t index = 0; index < ir::TRAP_COUNT; index++)
    {
        census->planted[index] += program->planted[index];
    }
    _add_pairs(program, census->pairs, census->cycles);
    census->pressure_limited += report->pressure_limited ? 1 : 0;
    census->left_out += report->left_out ? 1 : 0;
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
    for (uint32_t which = 0; which < 3; which++)
    {
        census->bound_most[which] = report->bound_most[which] > census->bound_most[which] ? report->bound_most[which] : census->bound_most[which];
    }
    census->runs += report->runs;
    census->capped += report->capped ? 1 : 0;
    census->work_capped += report->work_capped ? 1 : 0;
    census->vm_ratio_most = report->work.vm_ratio_most > census->vm_ratio_most ? report->work.vm_ratio_most : census->vm_ratio_most;
    census->unpaid += report->unpaid ? 1 : 0;
    for (uint32_t index = 0; index < ir::TYPE_COUNT; index++)
    {
        census->twin_types[index] += report->twin_types[index];
    }
    for (uint32_t index = 0; index < TWIN_OUTCOMES; index++)
    {
        census->twin_outcomes[index] += report->twin_outcomes[index];
    }
    census->constants_trapped += report->constants_trapped;
    census->constants_unrun += report->constants_unrun;
    census->constants_limited += report->constants_limited;
    census->made += report->made;
    census->constant_steps_most = report->constant_steps > census->constant_steps_most ? report->constant_steps : census->constant_steps_most;
    census->steps_most = report->trap == ir::trap_t::none && !report->pressure_limited && report->steps > census->steps_most ? report->steps : census->steps_most;
    census->slowest = milliseconds > census->slowest ? milliseconds : census->slowest;
}

// How a run ended, by its trap: the IR's name of it.
static core::string_view_t _ending_name(ir::trap_t trap)
{
    return trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(trap);
}

// The mix's gates over a run of the fuzz.
enum class _mix_gate_t : uint32_t
{
    returns,  // R2: guarded, most runs return, the planted traps the rest; a guard lost makes most of them trap
    refusals, // R7: refusals land in each part of a run, the compile's, the context's making and the call's
    twins,    // R15: twins fold alike with their runs, and twins err at both copies and run to the paired trap
    made,     // 006/05 R16: programs are held to themselves with their constants made by code
};

// Whether a run's mix passes `gate`. Each gate needs a sample, so a run of fewer than MIX_PROGRAMS_LEAST programs, one
// input alone (`--input=K`) among them, passes them all, whatever its programs drew (AQ103: MX1, this sample's guard
// dropped, was caught only when the input its ctest entry runs drew a trap).
static bool _mix_holds(const _census_t &census, _mix_gate_t gate)
{
    if (census.programs < MIX_PROGRAMS_LEAST)
    {
        return true;
    }
    uint64_t trapping_twins = 0;
    for (uint32_t index = static_cast<uint32_t>(twin_outcome_t::integer_overflow); index <= static_cast<uint32_t>(twin_outcome_t::shift_out_of_range); index++)
    {
        trapping_twins += census.twin_outcomes[index];
    }
    switch (gate)
    {
    case _mix_gate_t::returns:
        return census.trapped[0] * 2 > census.programs;
    case _mix_gate_t::refusals:
        return census.refusals[1] > 0 && census.refusals[2] > 0 && census.refusals[3] > 0;
    case _mix_gate_t::twins:
        return census.twin_outcomes[static_cast<uint32_t>(twin_outcome_t::alike)] > 0 && trapping_twins > 0;
    case _mix_gate_t::made:
        return census.programs < MADE_PROGRAMS_LEAST || census.made > 0;
    }
    return false;
}

// The places family's pairs, how many no program drew and which was drawn least, and its texts, printed; whether every
// pair the language takes was drawn, and every text of a type that holds itself.
static bool _print_pairs(const char *program_name, const uint64_t (*pairs)[generator::USE_COUNT], const uint64_t (*cycles)[2][2])
{
    uint32_t taken = 0;
    uint32_t missing = 0;
    uint64_t least = UINT64_MAX;
    uint32_t least_place = 0;
    uint32_t least_use = 0;
    for (uint32_t place = 0; place < generator::PLACE_COUNT; place++)
    {
        for (uint32_t use = 0; use < generator::USE_COUNT; use++)
        {
            if (!generator::pair_exists(place, use))
            {
                continue;
            }
            taken++;
            if (pairs[place][use] < least)
            {
                least = pairs[place][use];
                least_place = place;
                least_use = use;
            }
            missing += pairs[place][use] == 0 ? 1 : 0;
        }
    }
    core::string_view_t place = generator::place_name(least_place);
    core::string_view_t use = generator::use_name(least_use);
    printf("%s: the generator's census, the pairs of a place and a use of it: %u, %u of them drawn by no program, the least %llu of %.*s by %.*s\n", program_name, taken, missing,
           static_cast<unsigned long long>(least), static_cast<int>(place.length), place.data, static_cast<int>(use.length), use.data);
    printf("%s: the generator's census, the texts of a type that holds itself, by the type written (in a struct, as a constant; in an enum, as a constant):", program_name);
    uint32_t untold = 0;
    for (uint32_t step = 0; step < generator::CYCLE_STEP_COUNT; step++)
    {
        core::string_view_t name = generator::cycle_step_name(step);
        const uint64_t (*drawn)[2] = cycles[step];
        printf("%s %.*s %llu, %llu; %llu, %llu", step > 0 ? ";" : "", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(drawn[0][0]),
               static_cast<unsigned long long>(drawn[0][1]), static_cast<unsigned long long>(drawn[1][0]), static_cast<unsigned long long>(drawn[1][1]));
        untold += (drawn[0][0] == 0 ? 1 : 0) + (drawn[0][1] == 0 ? 1 : 0) + (drawn[1][0] == 0 ? 1 : 0) + (drawn[1][1] == 0 ? 1 : 0);
    }
    printf("\n");
    return missing == 0 && untold == 0;
}

static void _print_census(const char *program_name, const _census_t *census)
{
    printf("%s: the generator's census: %u programs, %llu bytes, %llu runs held alike, the slowest %llu ms (input %u), the most steps a run that returned took %llu, the most values live %u, the largest frame %u, E9909 at a pressure function %u, optimized without a pass %u\n", program_name, census->programs, static_cast<unsigned long long>(census->bytes),
           static_cast<unsigned long long>(census->runs), static_cast<unsigned long long>(census->slowest), census->slowest_input, static_cast<unsigned long long>(census->steps_most), census->most_live, census->frame_most, census->pressure_limited, census->left_out);
    printf("%s: the generator's census, the pressure functions by the values they keep live: 1 to 128 %u, 129 to 254 %u, past 254 %u\n", program_name, census->pressure_values[0], census->pressure_values[1], census->pressure_values[2]);
    printf("%s: the generator's census, the most of codegen's bounds taken (AQ136): registers %.3f, words %.3f, bytes %.3f\n", program_name, census->bound_most[0], census->bound_most[1], census->bound_most[2]);
    printf("%s: the generator's census, the refusals (one each, R7): no compiler %u, the compile refused %u, no context %u, out_of_memory %u, a trap's message lost %u\n", program_name, census->refusals[0], census->refusals[1], census->refusals[2], census->refusals[3], census->refusals[4]);
    printf("%s: the generator's census, the programs passed over at the interpreter's cap (AQ198): %u, at the work cap (AQ200): %u, at the unpaid work cap (AQ201): %u\n", program_name, census->capped, census->work_capped, census->unpaid);
    printf("%s: the generator's census, the most a VM run made over its evaluator's run (AQ293, past %llu bytes): %.2f, the bound %llu\n", program_name, static_cast<unsigned long long>(differential::WORK_RATIO_FLOOR), census->vm_ratio_most,
           static_cast<unsigned long long>(differential::WORK_RUN_TIMES));
    printf("%s: the generator's census, the O0 runs:", program_name);
    for (uint32_t index = 0; index < ir::TRAP_COUNT; index++)
    {
        core::string_view_t name = _ending_name(static_cast<ir::trap_t>(index));
        printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->trapped[index]));
    }
    printf("\n%s: the generator's census, the traps planted:", program_name);
    for (uint32_t index = 1; index < ir::TRAP_COUNT; index++)
    {
        core::string_view_t name = _ending_name(static_cast<ir::trap_t>(index));
        printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->planted[index]));
    }
    printf("\n%s: the generator's census, the constructs:", program_name);
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(index));
        printf("%s %.*s %llu", index > 0 ? "," : "", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->constructs[index]));
    }
    printf("\n%s: the generator's census, Q11's constants that met E1802, each held to its call's run trapping alike: %llu (in %llu programs E9909 kept that run from being made, AQ782), and E9903, each held to its call's work (AQ593): %llu; the most steps a program's constants ran, %llu of the tests' %llu; held again with their constants made by code (R16): %llu", program_name,
           static_cast<unsigned long long>(census->constants_trapped), static_cast<unsigned long long>(census->constants_unrun), static_cast<unsigned long long>(census->constants_limited), static_cast<unsigned long long>(census->constant_steps_most), static_cast<unsigned long long>(compile_time::TEST_STEPS),
           static_cast<unsigned long long>(census->made));
    printf("\n");
    PYCO_SCRIPT_UNUSED(_print_pairs(program_name, census->pairs, census->cycles)); // a run may draw too few to meet each
    printf("%s: the generator's census, the values by type:", program_name);
    for (uint32_t index = 1; index < ir::TYPE_COUNT; index++)
    {
        core::string_view_t name = ir::type_name({index});
        printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->types[index]));
    }
    printf("\n%s: the generator's census, the twins by type:", program_name);
    for (uint32_t index = 1; index < ir::TYPE_COUNT; index++)
    {
        core::string_view_t name = ir::type_name({index});
        printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census->twin_types[index]));
    }
    printf("\n%s: the generator's census, the twins by outcome:", program_name);
    for (uint32_t index = 0; index < TWIN_OUTCOMES; index++)
    {
        printf("%s %s %llu", index > 0 ? "," : "", twin_outcome_name(static_cast<twin_outcome_t>(index)), static_cast<unsigned long long>(census->twin_outcomes[index]));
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

// A candidate that fails as the program does (fails_alike), and, for a diagnostic, with no more errors than the
// program gave, so a reduction never deletes a definition a use still needs: its entry is a valid program but for its
// defect (AQ377: an entry reduced by the first error's code alone kept a use whose definition it had deleted).
static bool _fails_alike(void *user_data, const generator::program_t *candidate)
{
    const _failure_t *failure = static_cast<const _failure_t *>(user_data);
    oracle_report_t report = {};
    judge(failure->allocator, candidate, &report);
    bool alike = fails_alike(&report, failure->report) && (report.check != oracle_check_t::diagnostic || report.errors <= failure->report->errors);
    destroy(&report);
    return alike;
}

// `--corpus-out=<directory>` (005/11 R11): where a failing run writes its reduced failure as a corpus entry; none when
// null.
const char *corpus_out = nullptr;

// A failure written as a corpus entry of tests/corpus/generator's form (its README), `<directory>/<check>_<seed>_
// <input>.pyco`: its first line `# broke: ` with the check, its code and the seed and input that drew it, then the
// program (a twin's side program, which its detail holds in that form, for a `twins` failure). It joins the corpus by
// hand once its fix is in, the fix's snapshot then named on that line. False when it can't be written.
static bool write_corpus_entry(const char *directory, const oracle_report_t *report, uint64_t seed, uint32_t input, const generator::program_t *program)
{
    core::array_t<char> text = {.allocator = program->allocator};
    bool made = report->check != oracle_check_t::twins ? text_of_program(program, &text) : true;
    for (uint32_t at = 0; report->check == oracle_check_t::twins && made && at < report->detail.bytes.count; at++)
    {
        made = core::push(&text, report->detail.bytes.data[at]);
    }
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s_%llu_%u.pyco", directory, oracle_check_name(report->check), static_cast<unsigned long long>(seed), input);
    FILE *file = made ? fopen(path, "wb") : nullptr;
    bool written = file != nullptr && fprintf(file, "# broke: %s %u, --seed=%llu --input=%u (the fix's snapshot named when it joins the corpus)\n", oracle_check_name(report->check), report->code,
                                              static_cast<unsigned long long>(seed), input) > 0 &&
                   fwrite(text.data, 1, text.count, file) == text.count;
    written = file != nullptr && fclose(file) == 0 && written;
    if (written)
    {
        printf("the generator's fuzz: the failure written as a corpus entry: %s\n", path);
    }
    core::destroy(&text);
    return written;
}

// A case that holds a reduction to its end gives it ten times a failure's bound, its own time limit ending a hang: on
// the sanitize preset, where small containers move at every growth, a whole one took 60 s of processor time.
static constexpr uint64_t _REDUCED_WHOLE_MILLISECONDS = 10 * generator::REDUCE_MILLISECONDS_MOST;

// A failing program reduced and printed, with the seed and the input that repeat it (R4), and written as a corpus
// entry where `--corpus-out=` names a directory (R11).
static void _report_failure(test::context_t *context, uint64_t seed, uint32_t input, generator::program_t *program, const oracle_report_t *report)
{
    printf("the generator's fuzz, seed %llu, input %u (--seed=%llu --input=%u): %s %u: %.*s\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input, oracle_check_name(report->check), report->code, static_cast<int>(report->detail.bytes.count), report->detail.bytes.data);
    if (report->check == oracle_check_t::twins)
    {
        // The detail holds the failing twin's side program, in the corpus's form (`# twins: T`): it is its own
        // reduction, and the program around it plays no part.
        PYCO_SCRIPT_UNUSED(corpus_out != nullptr && write_corpus_entry(corpus_out, report, seed, input, program));
        test::fail_at(context, __FILE__, __LINE__, "a folded twin the oracle refused");
        return;
    }
    print_program(program);
    uint32_t before = program->bytes.count;
    _failure_t failure = {.allocator = context->allocator, .report = report};
    generator::reduced_t reduced = {};
    if (generator::reduce(program, _fails_alike, &failure, generator::REDUCE_CANDIDATES_MOST, generator::REDUCE_MILLISECONDS_MOST, &reduced))
    {
        printf("reduced from %u bytes to %u, %u of %u candidates kept, in %llu ms%s:\n", before, program->bytes.count, reduced.kept, reduced.candidates, static_cast<unsigned long long>(reduced.milliseconds), reduced.finished ? "" : ", stopped at its bounds");
        print_program(program);
    }
    PYCO_SCRIPT_UNUSED(corpus_out != nullptr && write_corpus_entry(corpus_out, report, seed, input, program));
    test::fail_at(context, __FILE__, __LINE__, "a generated program the oracle refused");
}

// ---- the fuzz -------------------------------------------------------------------------------------------------------

void calls_keep_their_lent_roots_apart(test::context_t *context)
{
    // The generator's rule (005/06-3d): a call's `&mutable` roots and element arguments' arrays are lent while its
    // arguments are written, a nested call's added to its caller's, and no other argument's mutation picks one. At 3c
    // the coverage preset's fuzz, seed 20261027, input 2317, wrote `f_19(&mutable v_30[0], (if v_30.length() > 0 then
    // v_30.pop() else 0), ...)`, E0511. Here that seed's inputs 2200 to 2399, input 2317 among them, each judged
    // alike, the element arguments they wrote counted.
    constexpr uint64_t SEED = 20261027;
    test::random_t random = {.state = SEED};
    _census_t census = {};
    bool sound = true;
    for (uint32_t input = 0; input < 2400 && sound; input++)
    {
        uint64_t word = test::next(&random);
        if (input < 2200)
        {
            continue;
        }
        uint8_t data[sizeof(word)];
        memcpy(data, &word, sizeof(word));
        generator::program_t program = {};
        oracle_report_t report = {};
        PYCO_SCRIPT_REQUIRE(context, fuzz_one(context->allocator, data, sizeof(data), &program, &report));
        if (report.check != oracle_check_t::none && report.check != oracle_check_t::refused)
        {
            _report_failure(context, SEED, input, &program, &report);
            sound = false;
        }
        _add(&census, &program, &report, 0);
        destroy(&report);
        generator::destroy(&program);
    }
    uint64_t elements = census.constructs[static_cast<uint32_t>(generator::construct_t::element_argument)];
    printf("pyco-script-generator-tests: seed %llu's inputs 2200 to 2399: element arguments %llu, every program judged alike\n", static_cast<unsigned long long>(SEED), static_cast<unsigned long long>(elements));
    PYCO_SCRIPT_CHECK(context, sound && elements > 0);
}

static int _by_ratio(const void *first, const void *second)
{
    float a = *static_cast<const float *>(first);
    float b = *static_cast<const float *>(second);
    return a < b ? -1 : a > b ? 1 : 0;
}

bool work_ratios_measure = false;

#if PYCO_SCRIPT_COVERAGE
// 005/11 R4: each row's, built-in's and parser type's count of the programs that dispatched it, counted inside this
// process as the coverage run's counts are (test.cpp, PYCO_SCRIPT_CODE_COUNTS), by the counts' growth over each input.
// Its names are the counts file's: a row's, `string_call.<built-in>`, `string_call.parse_int.<T>`, and each of them
// again after `compile_time.` for the charging VM's (006/05 R1): a program's constants run while it compiles,
// inside its input, so what they dispatch counts for it.
struct _program_counts_t
{
    core::array_t<uint64_t> before; // the process's counts as the input began: rows, built-ins, parsers, for each VM
    core::array_t<uint64_t> programs;
    uint32_t inputs;
};

// The process's counts, rows then built-ins then parsers, the run's VM's and then the charging VM's, into `into`.
static bool _all_counts(core::array_t<uint64_t> *into)
{
    core::view_t<const uint64_t> parts[6] = {vm::code_counts(), vm::built_in_counts(), vm::parse_counts(), vm::charging::code_counts(), vm::charging::built_in_counts(), vm::charging::parse_counts()};
    core::clear(into);
    for (uint32_t part = 0; part < 6; part++)
    {
        for (uint32_t at = 0; at < parts[part].count; at++)
        {
            if (!core::push(into, parts[part].data[at]))
            {
                return false;
            }
        }
    }
    return true;
}

// Counts one input: each count that grew since `before` was taken, a program more.
static bool _count_program(_program_counts_t *counts)
{
    core::array_t<uint64_t> now = {.allocator = counts->before.allocator};
    bool kept = _all_counts(&now) && (counts->programs.count == now.count || core::resize(&counts->programs, now.count));
    for (uint32_t at = 0; kept && at < now.count && at < counts->before.count; at++)
    {
        counts->programs.data[at] += now.data[at] > counts->before.data[at] ? 1 : 0;
    }
    counts->inputs++;
    core::destroy(&now);
    return kept;
}

// Writes `<PYCO_SCRIPT_CODE_COUNTS>.programs`: a line `programs N`, then a line per name with its programs, in the
// counts file's names. Nothing when the variable is not set.
static bool _write_program_counts(const _program_counts_t *counts)
{
    const char *path = getenv("PYCO_SCRIPT_CODE_COUNTS");
    if (!path)
    {
        return true;
    }
    char named[1024];
    snprintf(named, sizeof(named), "%s.programs", path);
    FILE *file = fopen(named, "w");
    if (!file)
    {
        return false;
    }
    fprintf(file, "programs %u\n", counts->inputs);
    uint32_t rows = vm::code_counts().count;
    uint32_t built_ins = vm::built_in_counts().count;
    // One VM's counts, as many for each: the two objects are one source's.
    uint32_t whole = rows + built_ins + vm::parse_counts().count;
    for (uint32_t index = 0; index < counts->programs.count; index++)
    {
        uint64_t programs = counts->programs.data[index];
        const char *prefix = index < whole ? "" : "compile_time.";
        uint32_t at = index % whole;
        if (at < rows)
        {
            core::string_view_t name = bytecode::opcode_info(static_cast<bytecode::opcode_t>(at)).name;
            fprintf(file, "%s%.*s %llu\n", prefix, static_cast<int>(name.length), name.data, static_cast<unsigned long long>(programs));
        }
        else if (at < rows + built_ins)
        {
            core::string_view_t name = bytecode::built_in_name(static_cast<bytecode::built_in_t>(at - rows));
            fprintf(file, "%sstring_call.%.*s %llu\n", prefix, static_cast<int>(name.length), name.data, static_cast<unsigned long long>(programs));
        }
        else
        {
            uint32_t parse = at - rows - built_ins;
            bool floats = parse >= bytecode::TYPE_COUNT;
            bytecode::type_t type = static_cast<bytecode::type_t>(parse % bytecode::TYPE_COUNT);
            if (floats ? bytecode::is_float(type) : bytecode::is_integer(type))
            {
                core::string_view_t name = bytecode::type_name(type);
                fprintf(file, "%sstring_call.%s.%.*s %llu\n", prefix, floats ? "parse_float" : "parse_int", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(programs));
            }
        }
    }
    return fclose(file) == 0;
}
#endif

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
    // The hang bound is this thread's processor time, as the coverage-guided fuzzer's is (pyco-62's ruling at 10-3-2):
    // a hang spins, and a machine that stalls the process ends no input.
    test::thread_clock_t clock = test::this_thread_clock();
    // AQ293's measure (`--work-ratios`): every VM run's ratio over its evaluator's run, past the floor.
    core::array_t<float> ratios = {.allocator = context->allocator};
    differential::set_work_ratios(work_ratios_measure ? &ratios : nullptr);
    double ratio_most = 0;
    uint32_t ratio_input = UINT32_MAX;
#if PYCO_SCRIPT_COVERAGE
    _program_counts_t program_counts = {.before = {.allocator = context->allocator}, .programs = {.allocator = context->allocator}, .inputs = 0};
#endif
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
#if PYCO_SCRIPT_COVERAGE
        PYCO_SCRIPT_REQUIRE(context, _all_counts(&program_counts.before));
#endif
        uint64_t started = test::thread_nanoseconds(clock);
        PYCO_SCRIPT_REQUIRE(context, fuzz_one(context->allocator, data, sizeof(data), &program, &report));
        // The planted slow input (cases.h): the processor spun past the bound, as a hang spins.
        while (input == planted_slow_input && (test::thread_nanoseconds(clock) - started) / 1000000 <= GENERATOR_INPUT_MILLISECONDS)
        {
        }
        uint64_t taken = (test::thread_nanoseconds(clock) - started) / 1000000;
        if (report.check != oracle_check_t::none && report.check != oracle_check_t::refused)
        {
            _report_failure(context, seed, input, &program, &report);
            sound = false;
        }
        else if (taken > GENERATOR_INPUT_MILLISECONDS)
        {
            printf("the generator's fuzz, seed %llu, input %u (--seed=%llu --input=%u): %llu ms of processor time, past the bound of %llu ms (a hang, V3)\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(taken),
                   static_cast<unsigned long long>(GENERATOR_INPUT_MILLISECONDS));
            print_program(&program);
            test::fail_at(context, __FILE__, __LINE__, "an input inside the hang bound");
            sound = false;
        }
        // R7: compiled and run once more as a host would, one allocation refused, the count drawn from the input's
        // own bytes, so `--input=K` repeats it.
        differential::refusal_report_t refusal = {};
        core::array_t<differential::hosted_file_t> hosted_files = {.allocator = context->allocator};
        for (uint32_t file = 0; file < program.files.count; file++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&hosted_files, {.path = generator::path(&program, file), .text = generator::text(&program, file)}));
        }
        // The whole run held to the oracle's O0 outcome (AQ287), when the oracle passed it with its results whole.
        differential::hosted_input_t hosted = {.files = {.data = hosted_files.data, .count = hosted_files.count}, .calls = true, .results = {}, .result_count = program.main_result_count,
                                               .judged = report.check == oracle_check_t::none && (report.trap != ir::trap_t::none || report.results.count == program.main_result_count), .trap = report.trap, .result_bits = {}};
        // What the oracle passed compiles whole, but for one that a limit or a constant's trap ends as it should.
        hosted.compiles = report.check == oracle_check_t::none && !report.pressure_limited && report.constants_trapped + report.constants_limited == 0;
        differential::offered_module_t offered;
        if (program.module.count > 0)
        {
            core::string_builder_t words = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_REQUIRE(context, differential::make_offered_module(context->allocator, program.module.data, false, &offered, &words));
            core::destroy(&words.bytes);
            hosted.host = offered.offered.host;
            hosted.hosted = &offered.hosted;
        }
        for (uint32_t result = 0; result < program.main_result_count; result++)
        {
            hosted.results[result] = program.main_results[result];
            hosted.result_bits[result] = result < report.results.count ? report.results.data[result] : 0;
        }
        if (sound && report.check == oracle_check_t::none && !differential::refuses_cleanly(context->allocator, &hosted, word * 0x9E3779B97F4A7C15ull, &refusal))
        {
            printf("the generator's fuzz, seed %llu, input %u (--seed=%llu --input=%u): allocation %llu of %llu refused: %s (compiled %u, called %u)\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(refusal.refused_at),
                   static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled, refusal.status);
            print_program(&program);
            test::fail_at(context, __FILE__, __LINE__, "a refused run that ends as a refusal, nothing leaked");
            sound = false;
        }
        static const char *const ENDINGS[] = {"no compiler", "the compile refused", "no context", "out_of_memory", "the trap's message lost"};
        for (uint32_t ending = 0; ending < PYCO_SCRIPT_COUNT_OF(ENDINGS) && refusal.ended != nullptr; ending++)
        {
            census.refusals[ending] += strcmp(refusal.ended, ENDINGS[ending]) == 0 ? 1 : 0;
        }
        if (program.module.count > 0)
        {
            differential::destroy(&offered);
        }
        core::destroy(&hosted_files);
        if (report.work.vm_ratio_most > ratio_most)
        {
            ratio_most = report.work.vm_ratio_most;
            ratio_input = input;
        }
        census.slowest_input = taken > census.slowest ? input : census.slowest_input;
        _add(&census, &program, &report, taken);
#if PYCO_SCRIPT_COVERAGE
        PYCO_SCRIPT_REQUIRE(context, _count_program(&program_counts));
#endif
        destroy(&report);
        generator::destroy(&program);
    }
#if PYCO_SCRIPT_COVERAGE
    PYCO_SCRIPT_CHECK(context, _write_program_counts(&program_counts));
    core::destroy(&program_counts.before);
    core::destroy(&program_counts.programs);
#endif
    test::release_thread_clock(clock);
    differential::set_work_ratios(nullptr);
    _print_census("pyco-script-generator-tests", &census);
    if (ratio_input != UINT32_MAX)
    {
        printf("pyco-script-generator-tests: the most a VM run made over its evaluator's run, %.2f, at input %u (--seed=%llu --input=%u)\n", ratio_most, ratio_input, static_cast<unsigned long long>(seed), ratio_input);
    }
    if (work_ratios_measure && ratios.count > 0)
    {
        qsort(ratios.data, ratios.count, sizeof(float), _by_ratio);
        printf("pyco-script-generator-tests: AQ293's measure: %u VM runs past %llu bytes of their evaluator's run: least %.3f, median %.3f, most %.3f\n", ratios.count, static_cast<unsigned long long>(differential::WORK_RATIO_FLOOR),
               static_cast<double>(ratios.data[0]), static_cast<double>(ratios.data[ratios.count / 2]), static_cast<double>(ratios.data[ratios.count - 1]));
    }
    core::destroy(&ratios);
    PYCO_SCRIPT_CHECK(context, sound && census.programs > 0);
    PYCO_SCRIPT_CHECK(context, !sound || census.programs < 100 || census.left_out > 0);
    // The mix, over a sample: one input alone (`--input=K`), the run a failure says repeats it, may well trap.
    PYCO_SCRIPT_CHECK(context, !sound || _mix_holds(census, _mix_gate_t::returns));
    PYCO_SCRIPT_CHECK(context, !sound || _mix_holds(census, _mix_gate_t::refusals));
    PYCO_SCRIPT_CHECK(context, !sound || _mix_holds(census, _mix_gate_t::twins));
    PYCO_SCRIPT_CHECK(context, !sound || _mix_holds(census, _mix_gate_t::made));
    // AQ25: most pressure functions keep 129 to 254 values live, past r127 inside the frame, over a sample of them.
    uint32_t pressured = census.pressure_values[0] + census.pressure_values[1] + census.pressure_values[2];
    PYCO_SCRIPT_CHECK(context, !sound || pressured < PRESSURE_SAMPLE_LEAST || census.pressure_values[1] * 2 > pressured);
}

// AQ103: the mix's gates on censuses made for them, so their sample's guard is held whatever a run draws. A lone
// input that trapped, refused nothing and made no twin passes every gate; the sample's least, the same, fails each; and
// the sample's least with the mix each gate asks passes it.
void the_mix_needs_a_sample(test::context_t *context)
{
    static const _mix_gate_t GATES[] = {_mix_gate_t::returns, _mix_gate_t::refusals, _mix_gate_t::twins};
    _census_t *census = static_cast<_census_t *>(core::allocate(context->allocator, sizeof(_census_t), alignof(_census_t)));
    PYCO_SCRIPT_REQUIRE(context, census != nullptr);
    *census = {};
    census->programs = 1;
    census->trapped[1] = 1;
    for (_mix_gate_t gate : GATES)
    {
        PYCO_SCRIPT_CHECK(context, _mix_holds(*census, gate));
    }
    census->programs = MIX_PROGRAMS_LEAST;
    census->trapped[1] = MIX_PROGRAMS_LEAST;
    for (_mix_gate_t gate : GATES)
    {
        PYCO_SCRIPT_CHECK(context, !_mix_holds(*census, gate));
    }
    census->trapped[0] = MIX_PROGRAMS_LEAST / 2 + 1;
    census->trapped[1] = MIX_PROGRAMS_LEAST - census->trapped[0];
    census->refusals[1] = census->refusals[2] = census->refusals[3] = 1;
    census->twin_outcomes[static_cast<uint32_t>(twin_outcome_t::alike)] = 1;
    census->twin_outcomes[static_cast<uint32_t>(twin_outcome_t::shift_out_of_range)] = 1;
    for (_mix_gate_t gate : GATES)
    {
        PYCO_SCRIPT_CHECK(context, _mix_holds(*census, gate));
    }
    // The constants' gate, whose sample is larger.
    PYCO_SCRIPT_CHECK(context, _mix_holds(*census, _mix_gate_t::made));
    census->programs = MADE_PROGRAMS_LEAST;
    PYCO_SCRIPT_CHECK(context, !_mix_holds(*census, _mix_gate_t::made));
    census->made = 1;
    PYCO_SCRIPT_CHECK(context, _mix_holds(*census, _mix_gate_t::made));
    core::free(context->allocator, census, sizeof(_census_t), alignof(_census_t));
}

// The productions and constructs no program of `census` wrote (pressure's aside, which this case's features leave
// out), each said when `say`; `unwritten` marked by index, the productions' first and the constructs' after.
static uint32_t _unwritten(const _census_t *census, bool say, uint8_t *unwritten)
{
    core::view_t<const generator::production_t> productions = generator::productions();
    uint32_t count = 0;
    for (uint32_t index = 0; index < productions.count + generator::CONSTRUCT_COUNT; index++)
    {
        bool production = index < productions.count;
        uint32_t construct = production ? 0 : index - productions.count;
        bool none = production ? census->operations[static_cast<uint32_t>(productions.data[index].opcode)] == 0
                               : census->constructs[construct] == 0 && construct != static_cast<uint32_t>(generator::construct_t::pressure);
        if (unwritten != nullptr)
        {
            unwritten[index] = none ? 1 : 0;
        }
        count += none ? 1 : 0;
        if (none && say)
        {
            core::string_view_t name = production ? ir::operation_info(productions.data[index].opcode).name : generator::construct_name(static_cast<generator::construct_t>(construct));
            printf("no program wrote %.*s\n", static_cast<int>(name.length), name.data);
        }
    }
    return count;
}

// Whether `program` writes a production or a construct that no program of `census` wrote, by `_unwritten`'s rule.
static bool _writes_unwritten(const _census_t *census, const generator::program_t *program)
{
    core::view_t<const generator::production_t> productions = generator::productions();
    for (uint32_t index = 0; index < productions.count; index++)
    {
        uint32_t opcode = static_cast<uint32_t>(productions.data[index].opcode);
        if (census->operations[opcode] == 0 && program->operations[opcode] > 0)
        {
            return true;
        }
    }
    for (uint32_t construct = 0; construct < generator::CONSTRUCT_COUNT; construct++)
    {
        if (census->constructs[construct] == 0 && program->constructs[construct] > 0 && construct != static_cast<uint32_t>(generator::construct_t::pressure))
        {
            return true;
        }
    }
    return false;
}

// A production's or a construct's name, by `_unwritten`'s index.
static core::string_view_t _written_name(uint32_t index)
{
    core::view_t<const generator::production_t> productions = generator::productions();
    return index < productions.count ? ir::operation_info(productions.data[index].opcode).name : generator::construct_name(static_cast<generator::construct_t>(index - productions.count));
}

static int _by_count(const void *first, const void *second)
{
    uint32_t a = *static_cast<const uint32_t *>(first);
    uint32_t b = *static_cast<const uint32_t *>(second);
    return a < b ? -1 : a > b ? 1 : 0;
}

uint32_t production_needs_seeds = 0;

// The programs `seed`'s run of every_production_compiles needs before every production and construct is written,
// by generation alone (the oracle draws nothing from the seed's sequence), or 0 past `limit`; each written last
// counted in `last`, by `_unwritten`'s index, when it is given. `before` and `after` hold that many items each.
static uint32_t _production_need(const allocator_t *allocator, uint64_t seed, generator::options_t options, uint32_t limit, uint8_t *before, uint8_t *after, uint32_t *last, bool *made)
{
    core::view_t<const generator::production_t> productions = generator::productions();
    uint32_t items = productions.count + generator::CONSTRUCT_COUNT;
    test::random_t random = {.state = seed};
    _census_t census = {};
    *made = true;
    PYCO_SCRIPT_UNUSED(_unwritten(&census, false, before));
    for (uint32_t input = 0; input < limit; input++)
    {
        generator::program_t program = {.allocator = allocator};
        *made = generator::generate(&random, options, &program);
        if (!*made)
        {
            generator::destroy(&program);
            return 0;
        }
        oracle_report_t report = {};
        _add(&census, &program, &report, 0);
        generator::destroy(&program);
        if (_unwritten(&census, false, after) == 0)
        {
            for (uint32_t index = 0; index < items && last != nullptr; index++)
            {
                last[index] += before[index] != 0 ? 1 : 0;
            }
            return input + 1;
        }
        memcpy(before, after, items);
    }
    return 0;
}

// The productions and constructs still unwritten after `count` programs of `seed`, by a census of its own (AQ321's
// check of _production_need).
static uint32_t _unwritten_after(const allocator_t *allocator, uint64_t seed, generator::options_t options, uint32_t count, bool *made)
{
    test::random_t random = {.state = seed};
    _census_t census = {};
    *made = true;
    for (uint32_t input = 0; input < count && *made; input++)
    {
        generator::program_t program = {.allocator = allocator};
        *made = generator::generate(&random, options, &program);
        oracle_report_t report = {};
        _add(&census, &program, &report, 0);
        generator::destroy(&program);
    }
    return _unwritten(&census, false, nullptr);
}

// AQ292's measure (`--production-needs=N`): for N seeds drawn from the case's, `_production_need` to twice
// PRODUCTIONS_BOUND; then the least, the median and the most, and how often each was the last written.
static void _measure_production_needs(test::context_t *context, generator::options_t options)
{
    test::random_t seeds = {.state = test::seed(context)};
    core::view_t<const generator::production_t> productions = generator::productions();
    uint32_t items = productions.count + generator::CONSTRUCT_COUNT;
    core::array_t<uint32_t> needs = {.allocator = context->allocator};
    core::array_t<uint32_t> last = {.allocator = context->allocator};
    core::array_t<uint8_t> before = {.allocator = context->allocator};
    core::array_t<uint8_t> after = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::resize(&last, items) && core::resize(&before, items) && core::resize(&after, items));
    uint64_t most_seed = 0;
    uint32_t most = 0;
    uint32_t unreached = 0;
    for (uint32_t which = 0; which < production_needs_seeds; which++)
    {
        uint64_t seed = test::next(&seeds);
        bool made = true;
        uint32_t needed = _production_need(context->allocator, seed, options, 2 * PRODUCTIONS_BOUND, before.data, after.data, last.data, &made);
        PYCO_SCRIPT_REQUIRE(context, made);
        unreached += needed == 0 ? 1 : 0;
        needed = needed == 0 ? 2 * PRODUCTIONS_BOUND + 1 : needed;
        if (needed > most)
        {
            most = needed;
            most_seed = seed;
        }
        PYCO_SCRIPT_REQUIRE(context, core::push(&needs, needed));
    }
    qsort(needs.data, needs.count, sizeof(uint32_t), _by_count);
    printf("pyco-script-generator-tests: production needs over %u seeds from %llu: least %u, median %u, most %u (seed %llu), %u past %u\n", production_needs_seeds, static_cast<unsigned long long>(test::seed(context)), needs.data[0],
           needs.data[needs.count / 2], needs.data[needs.count - 1], static_cast<unsigned long long>(most_seed), unreached, 2 * PRODUCTIONS_BOUND);
    for (uint32_t index = 0; index < items; index++)
    {
        if (last.data[index] > 0)
        {
            core::string_view_t name = _written_name(index);
            printf("pyco-script-generator-tests: last written: %.*s %u\n", static_cast<int>(name.length), name.data, last.data[index]);
        }
    }
    core::destroy(&needs);
    core::destroy(&last);
    core::destroy(&before);
    core::destroy(&after);
}

// What `_every_production`, and the drawn work's case, make of a program's report (AQ358): a run a cap ended (the
// interpreter's, AQ198; the program's work, AQ200; its unpaid work, AQ201) holds no comparison, so the program is
// passed over, counted by its cap, and writes nothing to the census; any other refusal, of a compile that has no trap
// and no pressure to meet, is a fault, as every other check's report is.
enum class _production_t
{
    compared,
    passed_over,
    faulted,
};

static _production_t _production_judged(const oracle_report_t *report)
{
    if (report->check == oracle_check_t::none)
    {
        return _production_t::compared;
    }
    bool capped = report->capped || report->work_capped || report->unpaid;
    return report->check == oracle_check_t::refused && capped ? _production_t::passed_over : _production_t::faulted;
}

// The programs `_every_production` passed over, by their cap, and the work each made against its limits.
struct _passed_over_t
{
    uint32_t capped;
    uint32_t work_capped;
    uint32_t unpaid;
};

static void _say_passed_over(const char *what, uint64_t seed, uint32_t input, const oracle_report_t *report, _passed_over_t *passed)
{
    passed->capped += report->capped ? 1 : 0;
    passed->work_capped += report->work_capped ? 1 : 0;
    passed->unpaid += report->unpaid ? 1 : 0;
    const differential::input_work_t &work = report->work;
    printf("pyco-script-generator-tests: %s: input %u of seed %llu passed over, %s (--seed=%llu --input=%u): work made of its limit, the evaluator %llu of %llu, the VM %llu of %llu, the interpreter %llu of %llu; "
           "unpaid, the evaluator's %llu of %llu, the interpreter's %llu of %llu\n",
           what, input, static_cast<unsigned long long>(seed), report->capped ? "the interpreter's cap (AQ198)" : report->unpaid ? "its unpaid work (AQ201)" : "its work (AQ200)", static_cast<unsigned long long>(seed), input,
           static_cast<unsigned long long>(work.evaluator.made), static_cast<unsigned long long>(work.evaluator.limit), static_cast<unsigned long long>(work.vm.made), static_cast<unsigned long long>(work.vm.limit),
           static_cast<unsigned long long>(work.interpreter.made), static_cast<unsigned long long>(work.interpreter.limit), static_cast<unsigned long long>(work.evaluator_unpaid.made),
           static_cast<unsigned long long>(work.evaluator_unpaid.limit), static_cast<unsigned long long>(work.interpreter_unpaid.made), static_cast<unsigned long long>(work.interpreter_unpaid.limit));
}

// One program's report taken by `_every_production`: a compared program added to the census, one passed over counted
// by its cap and said with its work, a fault left to the caller to report.
static _production_t _take_production(_census_t *census, _passed_over_t *passed, const generator::program_t *program, const oracle_report_t *report, uint64_t seed, uint32_t input)
{
    _production_t judged = _production_judged(report);
    if (judged == _production_t::passed_over)
    {
        _say_passed_over("every production", seed, input, report, passed);
    }
    else if (judged == _production_t::compared)
    {
        _add(census, program, report, 0);
    }
    return judged;
}

// R1: programs of `seed` under every feature but planted traps and pressure each compile with no diagnostic and run
// alike, and together they write every production and every construct those features hold: at least `count`
// programs, for the census's shares, and then until every production and construct has been written, to
// PRODUCTIONS_BOUND (AQ292): a rare one written late is a figure on the end line, not a failure. At a fixed 400, seed
// 13207895163034105976 wrote no bound index. A program whose run a cap ended is passed over and counts for nothing
// (AQ358, `_production_judged`). Past `count` a program is judged only when it writes a production or a construct no
// compared program has (`_writes_unwritten`), and the rest are drawn and counted unjudged: every production and
// construct is still written by a program that compiles and runs alike, so a seed that writes a rare one late costs
// what it draws and not what it would judge (AQ650). The drawn seeds' case holds that alone, with a `count` of 0
// (AQ417: judging all 705 programs of its seed was 99.5% of its time); the shares are every_production_compiles'.
static void _every_production(test::context_t *context, uint64_t seed, uint32_t count)
{
    test::random_t random = {.state = seed};
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    _census_t census = {};
    _passed_over_t passed = {};
    bool sound = true;
    uint32_t needed = 0;
    uint32_t input = 0;
    uint32_t judged = 0;
    uint32_t left = _unwritten(&census, false, nullptr);
    for (; input < PRODUCTIONS_BOUND && sound && (input < count || needed == 0); input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        if (input >= count && !_writes_unwritten(&census, &program))
        {
            generator::destroy(&program);
            continue;
        }
        judged++;
        oracle_report_t report = {};
        judge(context->allocator, &program, &report, oracle_fault_t::none, input % MADE_EVERY == 0);
        _production_t taken = _take_production(&census, &passed, &program, &report, seed, input);
        if (taken == _production_t::faulted)
        {
            _report_failure(context, seed, input, &program, &report);
            sound = false;
        }
        destroy(&report);
        generator::destroy(&program);
        uint32_t before = left;
        left = _unwritten(&census, false, nullptr);
        PYCO_SCRIPT_REQUIRE(context, input < count || taken != _production_t::compared || left < before);
        needed = needed == 0 && left == 0 ? input + 1 : needed;
    }
    printf("pyco-script-generator-tests: every production: programs passed over at the interpreter's cap (AQ198) %u, at their work (AQ200) %u, at their unpaid work (AQ201) %u\n", passed.capped, passed.work_capped, passed.unpaid);
    // Each construct's count, so a share near none is seen before a seed misses it (005/06-2a).
    printf("pyco-script-generator-tests: every production's census:");
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(index));
        printf("%s %.*s %llu", index == 0 ? "" : ",", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(census.constructs[index]));
    }
    printf("\n");
    if (sound)
    {
        printf("pyco-script-generator-tests: every production and construct written by program %u of %u drawn, %u of them judged (at least %u, the bound %u), %llu again with their constants made by code\n", needed, input, judged,
               count, PRODUCTIONS_BOUND, static_cast<unsigned long long>(census.made));
        if (_unwritten(&census, true, nullptr) > 0)
        {
            test::fail_at(context, __FILE__, __LINE__, "every production and construct written within the bound");
        }
    }
    PYCO_SCRIPT_CHECK(context, sound && (count < MADE_PROGRAMS_LEAST || census.made > 0));
}

// AQ292, AQ321: the census reached within PRODUCTIONS_BOUND on every one of 40 seeds drawn from 20261119 (as
// `--production-needs=40 --seed=20261119` draws them), required at each seed, so a census left short ends the case at
// that seed and not after the rest (AQ417: under FVG1's edit it ran on to its time limit); the needs of the seeds that
// need most and least held exact by a census of their own (every production and construct written at it, not at one
// fewer), which the extremes bound for the rest; the most and its seed printed; then the most-needing seed's programs
// drawn as every_production_compiles draws them, each judged that writes what no compared program has (AQ417: judging
// every one of 705 was 99.5% of the case's time, past half the limit on debug, sanitize and fuzz). No seed is held to a
// figure: the generator's draws move with each production added (09-1's and 09-3's math moved the earlier witness from
// 452 to 229), so the case finds its own. PN1, the count alone in that loop, is caught by its first program, which a
// count of 0 never draws.
void the_drawn_seeds_write_every_production(test::context_t *context)
{
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    uint32_t items = generator::productions().count + generator::CONSTRUCT_COUNT;
    core::array_t<uint8_t> before = {.allocator = context->allocator};
    core::array_t<uint8_t> after = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::resize(&before, items) && core::resize(&after, items));
    test::random_t seeds = {.state = 20261119};
    uint32_t most = 0;
    uint64_t most_seed = 0;
    uint32_t least = UINT32_MAX;
    uint64_t least_seed = 0;
    for (uint32_t which = 0; which < 40; which++)
    {
        uint64_t seed = test::next(&seeds);
        bool made = true;
        uint32_t needed = _production_need(context->allocator, seed, options, PRODUCTIONS_BOUND, before.data, after.data, nullptr, &made);
        PYCO_SCRIPT_REQUIRE(context, made);
        if (needed == 0)
        {
            printf("pyco-script-generator-tests: seed %llu: the census not complete within the bound %u\n", static_cast<unsigned long long>(seed), PRODUCTIONS_BOUND);
        }
        PYCO_SCRIPT_REQUIRE(context, needed != 0);
        if (needed > most)
        {
            most = needed;
            most_seed = seed;
        }
        if (needed < least)
        {
            least = needed;
            least_seed = seed;
        }
    }
    // The extremes' needs held exact by a census of their own, apart from _production_need's: complete at the need,
    // not at one fewer.
    const uint64_t extremes[] = {most_seed, least_seed};
    const uint32_t needs[] = {most, least};
    for (uint32_t which = 0; which < 2; which++)
    {
        bool made = true;
        uint32_t at_need = _unwritten_after(context->allocator, extremes[which], options, needs[which], &made);
        uint32_t before_need = needs[which] <= 1 ? 1 : _unwritten_after(context->allocator, extremes[which], options, needs[which] - 1, &made);
        PYCO_SCRIPT_REQUIRE(context, made);
        if (at_need != 0 || before_need == 0)
        {
            printf("pyco-script-generator-tests: seed %llu: need %u; %u unwritten at it, %u at one fewer\n", static_cast<unsigned long long>(extremes[which]), needs[which], at_need, before_need);
        }
        PYCO_SCRIPT_CHECK(context, at_need == 0 && before_need != 0);
    }
    printf("pyco-script-generator-tests: the most of 40 seeds from 20261119 needs %u programs (seed %llu), the least %u (seed %llu)\n", most, static_cast<unsigned long long>(most_seed), least,
           static_cast<unsigned long long>(least_seed));
    core::destroy(&before);
    core::destroy(&after);
    _every_production(context, most_seed, 0);
}

// 005/11 R3 (AQ321): every construct of the census written over CENSUS_SEEDS seeds drawn from the run's seed, each
// CENSUS_PROGRAMS programs drawn as generated_programs_run_alike draws its inputs (8 bytes of the seed's sequence,
// made a program by fuzz_one's FNV-1a), generation alone. The constructs are required over the seeds together; each
// one's least count on a seed is printed, the least of all first, so a construct grown thin is seen before a seed
// draws none of it. No seed is held to a figure: the generator's draws move with each production added.
// `text` written after what `out` holds, a number after it when `number` is not 0.
static bool _put(core::array_t<char> *out, core::string_view_t text, uint32_t number = 0)
{
    bool kept = true;
    for (uint32_t at = 0; at < text.length && kept; at++)
    {
        kept = core::push(out, text.data[at]);
    }
    char digits[16] = "";
    snprintf(digits, sizeof(digits), "%u", number);
    for (uint32_t at = 0; number != 0 && digits[at] != 0 && kept; at++)
    {
        kept = core::push(out, digits[at]);
    }
    return kept;
}

// Where `piece` first stands in `text` from `from` on, or the text's length.
static uint32_t _place_of(core::string_view_t text, uint32_t from, const char *piece)
{
    uint32_t length = static_cast<uint32_t>(strlen(piece));
    for (uint32_t at = from; at + length <= text.length; at++)
    {
        if (memcmp(text.data + at, piece, length) == 0)
        {
            return at;
        }
    }
    return text.length;
}

// Whether the type written from `from` to `end` is a map's: its first bracket holds a key's type and closes at its end.
// `[int: string] or fault_1`, a result whose success is a map, closes it sooner.
static bool _map_written(core::string_view_t text, uint32_t from, uint32_t end)
{
    if (_place_of(text, from, "[int: ") != from && _place_of(text, from, "[string: ") != from)
    {
        return false;
    }
    uint32_t depth = 0;
    for (uint32_t at = from; at < end; at++)
    {
        depth += text.data[at] == '[' ? 1 : 0;
        depth -= text.data[at] == ']' ? 1 : 0;
        if (depth == 0)
        {
            return at + 1 == end;
        }
    }
    return false;
}

void a_drawn_constant_is_compared_bit_for_bit(test::context_t *context)
{
    // 006/05 R4, R12: `same_<n>`, which a drawn constant's assertion holds the two runs by, over the functions drawn
    // programs write. A value made twice is one value, a NaN's too, so an assertion fails by the compiler alone; and a
    // map is not the map of its entries turned about, which 09 lets a program tell. Each program is one drawn, its
    // `main` exported under another name and one of the case's own in its place.
    generator::options_t options = generator::DEFAULT_OPTIONS;
    // No constant is drawn beside a planted trap, and the case's program is one file, read from its text alone, so
    // with no module of a host's.
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_PRESSURE | generator::FEATURE_TRAPS | generator::FEATURE_MODULES);
    test::random_t random = {.state = test::seed(context)};
    uint32_t floats = 0;
    uint32_t maps = 0;
    for (uint32_t input = 0; input < 400 && (floats < 4 || maps < 4); input++)
    {
        generator::program_t drawn = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &drawn));
        core::string_view_t text = generator::text(&drawn, 0);
        // One whose constant's run traps or passes a limit is no program of the case's: that is E1802 or E9903,
        // whatever `main` does.
        oracle_report_t whole = {};
        judge(context->allocator, &drawn, &whole);
        bool usable = whole.check == oracle_check_t::none && whole.constants_trapped + whole.constants_limited == 0;
        destroy(&whole);
        if (!usable)
        {
            generator::destroy(&drawn);
            continue;
        }
        core::array_t<char> written = {.allocator = context->allocator};
        core::array_t<char> body = {.allocator = context->allocator};
        uint32_t entry = _place_of(text, 0, "\nmain :: function(");
        bool kept = entry < text.length;
        kept = kept && _put(&written, {.data = text.data, .length = entry}) && _put(&written, core::text("\nexport main_drawn")) && _put(&written, {.data = text.data + entry + 5, .length = text.length - entry - 5});
        kept = kept && _put(&body, core::text("\n\nmain :: function() int {\n    turned := 0\n    for seed in 0 ..< 15 {\n"));
        bool float_held = false;
        bool map_held = false;
        for (uint32_t at = _place_of(text, 0, "\nsame_"); kept && at < text.length; at = _place_of(text, at + 1, "\nsame_"))
        {
            uint32_t number = static_cast<uint32_t>(strtoul(text.data + at + 6, nullptr, 10));
            uint32_t type = _place_of(text, at, "(a ") + 3;
            uint32_t type_end = _place_of(text, type, ", b ");
            uint32_t end = _place_of(text, at, "\n}\n");
            char made[32];
            snprintf(made, sizeof(made), "\nmake_%u ::", number);
            uint32_t maker = _place_of(text, 0, made);
            if (maker == text.length)
            {
                continue; // a struct's of the root, compared by its fields, which no function makes from a seed
            }
            float_held = float_held || _place_of(text, at, "bit_cast[") < end;
            kept = _put(&body, core::text("        assert(same_"), number) && _put(&body, core::text("(make_"), number) && _put(&body, core::text("(seed), make_"), number) && _put(&body, core::text("(seed)))\n"));
            // A map of one entry at most, its count `seed % 2`, has no other order.
            uint32_t maker_end = _place_of(text, maker, "\n}\n");
            bool map = _map_written(text, type, type_end) && _place_of(text, maker, "0 ..< seed % 2 {") > maker_end;
            if (kept && map)
            {
                core::string_view_t map_type = {.data = text.data + type, .length = type_end - type};
                map_held = true;
                kept = _put(&written, core::text("\n\nturned_"), number) && _put(&written, core::text(" :: function(given ")) && _put(&written, map_type) && _put(&written, core::text(") ")) && _put(&written, map_type);
                kept = kept && _put(&written, core::text(" {\n    out := ")) && _put(&written, map_type) && _put(&written, core::text("{}\n    keys := given.keys()\n    for index in 0 ..< keys.length() {\n        key := keys[keys.length() - 1 - index]\n"
                                                                                                                                     "        if value := given[key] {\n            out[key] = value\n        }\n    }\n    return out\n}"));
                kept = kept && _put(&body, core::text("        if make_"), number) && _put(&body, core::text("(seed).length() > 1 {\n            assert(!same_"), number) && _put(&body, core::text("(make_"), number);
                kept = kept && _put(&body, core::text("(seed), turned_"), number) && _put(&body, core::text("(make_"), number) && _put(&body, core::text("(seed))))\n            turned += 1\n        }\n"));
            }
        }
        kept = kept && _put(&body, core::text(map_held ? "    }\n    assert(turned > 0)\n    return turned\n}\n" : "    }\n    return turned\n}\n")) && _put(&written, {.data = body.data, .length = body.count});
        PYCO_SCRIPT_REQUIRE(context, kept);
        if (float_held || map_held)
        {
            generator::program_t program = {.allocator = context->allocator};
            oracle_report_t report = {};
            PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, {.data = written.data, .length = written.count}, &program));
            judge(context->allocator, &program, &report);
            bool held = report.check == oracle_check_t::none && report.trap == ir::trap_t::none;
            if (!held)
            {
                printf("drawn program %u: %s %u: %.*s\n%.*s\n", input, oracle_check_name(report.check), report.code, static_cast<int>(report.detail.bytes.count), report.detail.bytes.data, static_cast<int>(written.count), written.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            floats += float_held ? 1 : 0;
            maps += map_held ? 1 : 0;
            destroy(&report);
            generator::destroy(&program);
        }
        core::destroy(&body);
        core::destroy(&written);
        generator::destroy(&drawn);
    }
    PYCO_SCRIPT_CHECK(context, floats >= 4 && maps >= 4);
}

void the_drawn_work_ends_far_under_the_limit(test::context_t *context)
{
    // 006/05 R4: each shape of a drawn constant's charged work, at the most its draw gives, compiles and takes at most
    // a sixteenth of the tests' step limit, so an E9903 at one is the generator's fault. The figures are
    // generator.md's.
    static const char *const NAMES[generator::WORK_SHAPES] = {"a string searched", "a map filled", "a sort", "floats written", "a parse", "an optional stepped into"};
    for (uint32_t which = 0; which < 2 * generator::WORK_SHAPES; which++)
    {
        generator::work_shape_t shape = static_cast<generator::work_shape_t>(which / 2);
        bool other = which % 2 == 1;
        if (other && shape != generator::work_shape_t::sort && shape != generator::work_shape_t::parse && shape != generator::work_shape_t::step)
        {
            continue; // the others have one form
        }
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, generator::work_at_its_bound(shape, other, &text) && core::append_byte(&text, 0));
        built_program_t built;
        build_text(context->allocator, text.bytes.data, &built);
        const char *name = NAMES[which / 2];
        printf("pyco-script-generator-tests: %s%s at its bound: %s, %llu constant steps, of the tests' %llu\n", name, !other ? "" : shape == generator::work_shape_t::sort ? " by a key" : shape == generator::work_shape_t::parse ? " of floats" : " for an array's own method", built.built ? "built" : "NOT BUILT",
               static_cast<unsigned long long>(built.constant_steps), static_cast<unsigned long long>(compile_time::TEST_STEPS));
        PYCO_SCRIPT_CHECK(context, built.built && built.constant_steps > 0 && built.constant_steps <= compile_time::TEST_STEPS / 16);
        destroy(&built);
        core::destroy(&text.bytes);
    }
    // AQ670: every operation of each scalar type on every pair of the type's two edges, so no operation's guard lets it
    // trap: a sum passes the type only where both operands are one edge, a difference only where they differ.
    uint64_t most = 0;
    for (uint32_t which = 0; which < generator::EDGE_PAIRS * generator::OPERATION_TYPES; which++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, generator::operations_at_the_edges(which / generator::EDGE_PAIRS, which % generator::EDGE_PAIRS, &text) && core::append_byte(&text, 0));
        built_program_t built;
        build_text(context->allocator, text.bytes.data, &built);
        if (!built.built)
        {
            printf("pyco-script-generator-tests: every operation of %s, NOT BUILT:\n%s\n", generator::operation_type_name(which / generator::EDGE_PAIRS), text.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, built.built && built.constant_steps > 0 && built.constant_steps <= compile_time::TEST_STEPS / 16);
        most = built.constant_steps > most ? built.constant_steps : most;
        destroy(&built);
        core::destroy(&text.bytes);
    }
    printf("pyco-script-generator-tests: every operation of a type, at the types' edges: at most %llu constant steps\n", static_cast<unsigned long long>(most));
    // The most that a family's statement takes: the fixed family's `f_H`, 5,010 elements that hold nothing, compared
    // with its copy, whose one int was written what it was, so the walk goes to its end. A draw meets it now and then
    // (AQ810), and it stays under a fourth of the limit.
    {
        const char *const HOLLOW = "nothing :: struct {}\n\nhollow :: struct { blanks [2000][0]int, n int = 6, gaps [10]nothing, tail [3000]nothing }\n\nsame :: function(n int) int {\n    first := hollow{}\n    second := first\n    second.n = n\n"
                                   "    return if first == second then 1 else 2\n}\n\nR_3 :: same(6)\n\nmain :: function() int {\n    return R_3\n}\n";
        built_program_t built = {};
        build_text(context->allocator, HOLLOW, &built);
        printf("pyco-script-generator-tests: a hollow struct compared to its end: %s, %llu constant steps\n", built.built ? "built" : "NOT BUILT", static_cast<unsigned long long>(built.constant_steps));
        PYCO_SCRIPT_CHECK(context, built.built && built.constant_steps > 5010 && built.constant_steps <= compile_time::TEST_STEPS / 4);
        destroy(&built);
    }
    // And each family's statement as drawn programs hold it, in programs whose other constants are the operations'
    // alone.
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE | generator::FEATURE_CALLS | generator::FEATURE_PLACES);
    test::random_t random = {.state = test::seed(context)};
    _passed_over_t passed = {};
    for (uint32_t family = 0; family < generator::CONSTANT_FAMILIES; family++)
    {
        options.constant_families = 1u << family;
        uint32_t held = 0;
        const uint32_t before = passed.capped + passed.work_capped + passed.unpaid;
        most = 0;
        for (uint32_t input = 0; input < 60 && held < 6; input++)
        {
            generator::program_t program = {.allocator = context->allocator};
            PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
            if (program.constructs[static_cast<uint32_t>(generator::construct_t::constant_families)] > 0)
            {
                oracle_report_t report = {};
                judge(context->allocator, &program, &report);
                const bool sound = report.check == oracle_check_t::none && report.constants_limited == 0 && report.constant_steps <= compile_time::TEST_STEPS / 4;
                if (_production_judged(&report) == _production_t::passed_over)
                {
                    // A run that a cap ended says nothing of the constants' work.
                    char what[64] = {};
                    snprintf(what, sizeof(what), "the %s family's work", generator::constant_family_name(family));
                    _say_passed_over(what, test::seed(context), input, &report, &passed);
                }
                else
                {
                    if (!sound)
                    {
                        printf("the %s family's program %u: %s %u: %.*s; %u constants limited, %llu constant steps\n", generator::constant_family_name(family), input, oracle_check_name(report.check), report.code, static_cast<int>(report.detail.bytes.count), report.detail.bytes.data, report.constants_limited, static_cast<unsigned long long>(report.constant_steps));
                        print_program(&program);
                    }
                    PYCO_SCRIPT_CHECK(context, sound);
                    most = report.constant_steps > most ? report.constant_steps : most;
                    held++;
                }
                destroy(&report);
            }
            generator::destroy(&program);
        }
        printf("pyco-script-generator-tests: the %s family's statement run by a constant, in %u programs, %u more passed over: at most %llu constant steps a program\n", generator::constant_family_name(family), held, passed.capped + passed.work_capped + passed.unpaid - before, static_cast<unsigned long long>(most));
        PYCO_SCRIPT_CHECK(context, held == 6);
    }
}

void the_census_holds_over_drawn_seeds(test::context_t *context)
{
    test::random_t seeds = {.state = test::seed(context)};
    uint64_t totals[generator::CONSTRUCT_COUNT] = {};
    uint64_t least[generator::CONSTRUCT_COUNT];
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        least[index] = UINT64_MAX;
    }
    for (uint32_t which = 0; which < CENSUS_SEEDS; which++)
    {
        test::random_t random = {.state = test::next(&seeds)};
        uint64_t counts[generator::CONSTRUCT_COUNT] = {};
        for (uint32_t input = 0; input < CENSUS_PROGRAMS; input++)
        {
            uint64_t word = test::next(&random);
            uint8_t data[sizeof(word)];
            memcpy(data, &word, sizeof(word));
            uint64_t drawn = 0xCBF29CE484222325ull;
            for (uint32_t at = 0; at < sizeof(data); at++)
            {
                drawn = (drawn ^ data[at]) * 0x100000001B3ull;
            }
            test::random_t program_random = {.state = drawn};
            generator::program_t program = {.allocator = context->allocator};
            PYCO_SCRIPT_REQUIRE(context, generator::generate(&program_random, generator::HOSTED_OPTIONS, &program));
            for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
            {
                counts[index] += program.constructs[index];
            }
            generator::destroy(&program);
        }
        for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
        {
            totals[index] += counts[index];
            least[index] = counts[index] < least[index] ? counts[index] : least[index];
        }
    }
    uint32_t thinnest = 0;
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        thinnest = least[index] < least[thinnest] ? index : thinnest;
        if (totals[index] == 0)
        {
            core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(index));
            printf("pyco-script-generator-tests: no program of %u seeds drew %.*s\n", CENSUS_SEEDS, static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, totals[index] > 0);
    }
    core::string_view_t name = generator::construct_name(static_cast<generator::construct_t>(thinnest));
    printf("pyco-script-generator-tests: the census over %u seeds of %u programs from %llu: the least a seed drew, %llu of %.*s; each construct's least:", CENSUS_SEEDS, CENSUS_PROGRAMS,
           static_cast<unsigned long long>(test::seed(context)), static_cast<unsigned long long>(least[thinnest]), static_cast<int>(name.length), name.data);
    for (uint32_t index = 0; index < generator::CONSTRUCT_COUNT; index++)
    {
        core::string_view_t each = generator::construct_name(static_cast<generator::construct_t>(index));
        printf("%s %.*s %llu", index == 0 ? "" : ",", static_cast<int>(each.length), each.data, static_cast<unsigned long long>(least[index]));
    }
    printf("\n");
}

void every_place_meets_every_use_of_it(test::context_t *context)
{
    // 006/05: how two forms meet, not whether each is drawn. Programs of the places family alone, from the run's seed,
    // until each pair is due 21 times: every pair the language takes is drawn, and every text of a type that holds
    // itself. A pair is left out by chance less than once in a million runs. Generation alone; the programs run in
    // generated_programs_run_alike, as part of its own.
    constexpr uint32_t DUE = 21;
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_PLACES;
    test::random_t random = {.state = test::seed(context)};
    uint64_t pairs[generator::PLACE_COUNT][generator::USE_COUNT] = {};
    uint64_t cycles[generator::CYCLE_STEP_COUNT][2][2] = {};
    uint32_t taken = 0;
    for (uint32_t place = 0; place < generator::PLACE_COUNT; place++)
    {
        for (uint32_t use = 0; use < generator::USE_COUNT; use++)
        {
            taken += generator::pair_exists(place, use) ? 1 : 0;
        }
    }
    uint64_t drawn = 0;
    uint32_t programs = 0;
    for (; drawn < uint64_t{DUE} * taken; programs++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        drawn += _add_pairs(&program, pairs, cycles);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %u programs of the places family\n", programs);
    PYCO_SCRIPT_CHECK(context, _print_pairs("pyco-script-generator-tests", pairs, cycles));
}

const char *chapter_path = nullptr;

// 005/11 R7: a seed's programs of one file, drawn as generated_programs_run_alike draws its inputs (`--seed=N`, its
// count `--iterations=N`, 500 by default), written as a chapter the bytecode fuzz reads by `--corpus=<directory>`: a
// heading, then each program in a ```pyco block of its own. A program that imports a module of its own is left out,
// since a chapter's block is one file. Its form is checked (no program holds a fence line, so each block ends where
// its program does) and the chapter written to `--chapter=<path>` when given.
void the_programs_written_as_a_chapter(test::context_t *context)
{
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 500);
    core::string_builder_t chapter = {.bytes = {.allocator = context->allocator}};
    char heading[160];
    snprintf(heading, sizeof(heading), "# Generated programs: seed %llu's of one file, one block each\n\n", static_cast<unsigned long long>(seed));
    PYCO_SCRIPT_REQUIRE(context, core::append(&chapter, core::text(heading)));
    uint32_t written = 0;
    for (uint32_t input = 0; input < count; input++)
    {
        uint64_t word = test::next(&random);
        uint8_t data[sizeof(word)];
        memcpy(data, &word, sizeof(word));
        uint64_t drawn = 0xCBF29CE484222325ull;
        for (uint32_t at = 0; at < sizeof(data); at++)
        {
            drawn = (drawn ^ data[at]) * 0x100000001B3ull;
        }
        test::random_t program_random = {.state = drawn};
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&program_random, generator::DEFAULT_OPTIONS, &program));
        if (program.files.count == 1)
        {
            core::string_view_t text = generator::text(&program, 0);
            bool fenced = false;
            for (uint32_t at = 0; at + 3 <= text.length && !fenced; at++)
            {
                fenced = (at == 0 || text.data[at - 1] == '\n') && memcmp(text.data + at, "```", 3) == 0;
            }
            PYCO_SCRIPT_CHECK(context, !fenced);
            bool ended = text.length > 0 && text.data[text.length - 1] == '\n';
            PYCO_SCRIPT_REQUIRE(context, core::append(&chapter, core::text("```pyco\n")) && core::append(&chapter, text) && core::append(&chapter, core::text(ended ? "```\n\n" : "\n```\n\n")));
            written++;
        }
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: a chapter of seed %llu's programs: %u of %u of one file%s%s\n", static_cast<unsigned long long>(seed), written, count, chapter_path ? ", written to " : "", chapter_path ? chapter_path : "");
    PYCO_SCRIPT_CHECK(context, written > 0);
    if (chapter_path != nullptr)
    {
        FILE *file = fopen(chapter_path, "wb");
        bool wrote = file != nullptr && fwrite(chapter.bytes.data, 1, chapter.bytes.count, file) == chapter.bytes.count;
        wrote = file != nullptr && fclose(file) == 0 && wrote;
        PYCO_SCRIPT_CHECK(context, wrote);
    }
    core::destroy(&chapter.bytes);
}

void an_identity_assertion_reads_its_value_once(test::context_t *context)
{
    // AQ461: the assertion that holds for every value, an integer exclusive-or'ed with itself, reads one local twice,
    // the drawn expression bound to it once, so an expression that changes what it reads (a `pop()`) can't make it
    // false (l0620: sanitize's generator fuzz, seed 2751480363, input 12244). Over 200 programs drawn from the run's
    // seed, traps planted too: every assertion is the planted one or reads `v_N ^ v_N`.
    test::random_t random = {.state = test::seed(context)};
    generator::options_t options = generator::HOSTED_OPTIONS;
    uint32_t identities = 0;
    bool held = true;
    for (uint32_t input = 0; input < 200 && held; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        for (uint32_t file = 0; file < program.files.count && held; file++)
        {
            core::string_view_t text = generator::text(&program, file);
            core::string_view_t rest = text;
            uint32_t at = 0;
            while (held && core::find(rest, core::text("assert(("), &at))
            {
                core::string_view_t from = core::slice(rest, at + 8, rest.length);
                uint32_t end = 0;
                core::string_view_t line = core::find(from, core::text("\n"), &end) ? core::slice(from, 0, end) : from;
                uint32_t gap = 0;
                bool planted = core::find(line, core::text(" & 0) == 1)"), &gap);
                bool identity = false;
                if (!planted && core::starts_with(line, core::text("v_")) && core::find(line, core::text(" ^ "), &gap))
                {
                    core::string_view_t first = core::slice(line, 0, gap);
                    core::string_view_t second = core::slice(line, gap + 3, line.length);
                    identity = core::starts_with(second, first) && second.length > first.length && second.data[first.length] == ')';
                    identities += identity ? 1 : 0;
                }
                if (!planted && !identity)
                {
                    printf("input %u: an assertion that reads no one local twice: assert((%.*s\n", input, static_cast<int>(line.length), line.data);
                    held = false;
                }
                rest = from;
            }
        }
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %u identity assertions over 200 programs, each reading one local\n", identities);
    PYCO_SCRIPT_CHECK(context, held && identities > 0);
}

void every_production_compiles(test::context_t *context)
{
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    if (production_needs_seeds > 0)
    {
        _measure_production_needs(context, options);
        return;
    }
    _every_production(context, test::seed(context), test::iterations(context, 200));
}

void every_production_compiles_from_another_seed(test::context_t *context)
{
    // As many programs again, in a case of their own: the two as one had grown past half its limit on sanitize.
    test::random_t random = {.state = test::seed(context)};
    _every_production(context, test::next(&random), test::iterations(context, 200));
}

void a_pressure_function_meets_e9909_or_compiles(test::context_t *context)
{
    // D19, R12: a pressure function of up to 300 values live across a call either compiles and runs alike, or meets
    // E9909 at its own name, which the oracle allows there alone; across these programs, half of them past the frame,
    // both happen.
    test::random_t random = {.state = 20261027};
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_PRESSURE | generator::FEATURE_CALLS;
    options.pressure_past_per_hundred = 50;
    uint32_t limited = 0;
    uint32_t compiled = 0;
    uint32_t most = 0;
    for (uint32_t input = 0; input < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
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
    printf("pyco-script-generator-tests: the pressure function: %u programs met E9909, %u compiled, the most values live %u\n", limited, compiled, most);
    PYCO_SCRIPT_CHECK(context, limited > 0 && compiled > 0);
}

// What a program of literal leaves converts to a float, read from its text (AQ52): each `float(`, `float32(` and
// `float64(`, the spellings the generator writes, of a literal, by spelling; and each of anything else, which its rule
// should have taken back, with every `bit_cast[float...]` and `saturating_convert[float...]`. A literal is what
// `_literal` writes, the whole argument: the spelling, then a decimal with its sign inside the parentheses, then the
// closing parenthesis (`float32(-2.25)`, `float(1.0e-40)`), an untyped constant from a fixed list, finite in the type.
// Anything else is by what it begins with: a production in parentheses (an infix one, `float((a + b))`), the negation
// the generator writes as a production (`-(`), or a name, a call or another type's literal (`float32(int64(5))`).
struct _float_conversions_t
{
    uint64_t literals[3]; // by spelling: float, float32, float64
    uint64_t others;
    uint64_t parenthesized; // of the others, by what they begin with
    uint64_t negated;
    uint64_t named;
    uint64_t deliberate; // bit_cast and saturating_convert to a float
};

static bool _identifier_byte(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
}

static bool _starts(core::string_view_t text, uint32_t at, const char *prefix)
{
    uint32_t length = static_cast<uint32_t>(strlen(prefix));
    return at + length <= text.length && memcmp(text.data + at, prefix, length) == 0;
}

// Whether a decimal literal, its sign first, runs from `at` to a closing parenthesis.
static bool _literal_argument(core::string_view_t text, uint32_t at)
{
    at += at < text.length && text.data[at] == '-' ? 1 : 0;
    uint32_t first = at;
    while (at < text.length)
    {
        char byte = text.data[at];
        bool exponent_sign = (byte == '-' || byte == '+') && at > first && text.data[at - 1] == 'e';
        if (!((byte >= '0' && byte <= '9') || byte == '.' || byte == 'e' || exponent_sign))
        {
            break;
        }
        at++;
    }
    return at > first && text.data[first] >= '0' && text.data[first] <= '9' && at < text.length && text.data[at] == ')';
}

static void _count_float_conversions(core::string_view_t text, _float_conversions_t *found)
{
    static const char *const SPELLINGS[] = {"float(", "float32(", "float64("};
    for (uint32_t at = 0; at < text.length; at++)
    {
        if (at > 0 && _identifier_byte(text.data[at - 1]))
        {
            continue;
        }
        if (_starts(text, at, "bit_cast[float") || _starts(text, at, "saturating_convert[float"))
        {
            found->others++;
            found->deliberate++;
            continue;
        }
        for (uint32_t spelling = 0; spelling < PYCO_SCRIPT_COUNT_OF(SPELLINGS); spelling++)
        {
            if (!_starts(text, at, SPELLINGS[spelling]))
            {
                continue;
            }
            uint32_t argument = at + static_cast<uint32_t>(strlen(SPELLINGS[spelling]));
            if (_literal_argument(text, argument))
            {
                found->literals[spelling]++;
                continue;
            }
            found->others++;
            char first = argument < text.length ? text.data[argument] : 0;
            found->parenthesized += first == '(' ? 1 : 0;
            found->negated += first == '-' ? 1 : 0;
            found->named += first != '(' && first != '-' ? 1 : 0;
        }
    }
}

void a_float_production_over_constants_is_taken_back(test::context_t *context)
{
    // AQ52: a float production over constants alone is folded, and one that makes an infinity or a NaN from finite
    // operands is E0309, so the generator takes each back, whatever its shape. The standing fuzz once met
    // `float(bit_cast[float64](...))` of integer constants, folded past float32's range; that error is too rare to
    // meet here (about once in 500,000 programs), so the rule itself is held on the output. With every leaf a literal,
    // never a variable or a call, every expression is over constants alone, so no program's text may convert anything
    // but a literal to a float, while it holds such literals in every spelling; each program compiles and runs alike;
    // and conversions and bit_casts to a float are among the productions taken back. Calls are in the mask so that a
    // call left as a leaf would show.
    test::random_t random = {.state = 20261029};
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_FLOATS | generator::FEATURE_WIDE_INTEGERS | generator::FEATURE_CONVERSIONS | generator::FEATURE_BITS | generator::FEATURE_BUILT_INS | generator::FEATURE_CALLS;
    options.literal_leaves = true;
    uint64_t taken_back[generator::OPCODE_SLOTS] = {};
    _float_conversions_t found = {};
    uint32_t offending_programs = 0;
    uint32_t programs = 0;
    bool sound = true;
    for (uint32_t input = 0; input < FLOAT_CONSTANT_PROGRAMS && sound; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        uint64_t others = found.others;
        for (uint32_t file = 0; file < program.files.count; file++)
        {
            _count_float_conversions(generator::text(&program, file), &found);
        }
        if (found.others > others && offending_programs++ == 0)
        {
            printf("pyco-script-generator-tests: the first program converting more than a literal to a float, input %u:\n", input);
            print_program(&program);
        }
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        // A refused program ends the draw, and what the text held up to it is still said and checked.
        if (report.check != oracle_check_t::none)
        {
            _report_failure(context, 20261029, input, &program, &report);
            sound = false;
        }
        for (uint32_t index = 0; index < generator::OPCODE_SLOTS; index++)
        {
            taken_back[index] += program.float_constants[index];
        }
        programs++;
        destroy(&report);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %u programs of literal leaves: literals converted to a float: float %llu, float32 %llu, float64 %llu; anything else converted to a float %llu, in %u programs (a production in parentheses %llu, a negation %llu, a name, a call or another type's literal %llu, a "
           "bit_cast or saturating_convert %llu)\n",
           programs, static_cast<unsigned long long>(found.literals[0]), static_cast<unsigned long long>(found.literals[1]), static_cast<unsigned long long>(found.literals[2]), static_cast<unsigned long long>(found.others), offending_programs, static_cast<unsigned long long>(found.parenthesized),
           static_cast<unsigned long long>(found.negated), static_cast<unsigned long long>(found.named), static_cast<unsigned long long>(found.deliberate));
    printf("pyco-script-generator-tests: the float productions over constants taken back:");
    for (uint32_t index = 0; index < generator::OPCODE_SLOTS; index++)
    {
        if (taken_back[index] > 0)
        {
            core::string_view_t name = ir::operation_info(static_cast<ir::opcode_t>(index)).name;
            printf(" %.*s %llu", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(taken_back[index]));
        }
    }
    printf("\n");
    PYCO_SCRIPT_CHECK(context, sound);
    PYCO_SCRIPT_CHECK_EQUAL(context, found.others, 0u);
    PYCO_SCRIPT_CHECK(context, found.literals[0] > 0 && found.literals[1] > 0 && found.literals[2] > 0);
    PYCO_SCRIPT_CHECK(context, taken_back[static_cast<uint32_t>(ir::opcode_t::convert)] > 0);
    PYCO_SCRIPT_CHECK(context, taken_back[static_cast<uint32_t>(ir::opcode_t::bit_cast)] > 0);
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
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~generator::FEATURE_PRESSURE;
    options.trap_per_thousand = 300;
    for (uint32_t input = 0; input < 200; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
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
            PYCO_SCRIPT_CHECK(context, generator::reduce(&program, _traps_alike, &trapping, generator::REDUCE_CANDIDATES_MOST, _REDUCED_WHOLE_MILLISECONDS, &reduced));
            oracle_report_t after = {};
            judge(context->allocator, &program, &after);
            core::string_view_t name = _ending_name(report.trap);
            printf("pyco-script-generator-tests: the reducer: a program trapping with %.*s, from %u bytes to %u, %u of %u candidates kept, in %llu ms\n", static_cast<int>(name.length), name.data, before, program.bytes.count, reduced.kept, reduced.candidates, static_cast<unsigned long long>(reduced.milliseconds));
            print_program(&program);
            PYCO_SCRIPT_CHECK(context, reduced.finished && program.bytes.count < before && after.check == oracle_check_t::none && after.trap == report.trap);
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
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_PRESSURE;
    options.pressure_most = 262;
    options.pressure_past_per_hundred = 100;
    for (uint32_t input = 0; input < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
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
            PYCO_SCRIPT_CHECK(context, generator::reduce(&program, _still_limited, &limited, generator::REDUCE_CANDIDATES_MOST, _REDUCED_WHOLE_MILLISECONDS, &reduced));
            uint32_t left = _pressure_values(&program);
            printf("pyco-script-generator-tests: the reducer: a program meeting E9909 at %u values live, from %u bytes to %u and %u values, %u of %u candidates kept, in %llu ms\n", values, before, program.bytes.count, left, reduced.kept, reduced.candidates,
                   static_cast<unsigned long long>(reduced.milliseconds));
            PYCO_SCRIPT_CHECK(context, reduced.finished && program.bytes.count < before && left < values && _still_limited(&limited, &program));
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

// A corpus file judged as the fuzz judged it: under a line `# twins: T`, a folded twin's side programs (R15), since
// judged as a plain program its folded X would be held to nothing; else the program it holds. False when it is no
// program, or the allocator refused.
static bool _replay(const allocator_t *allocator, core::string_view_t text, oracle_report_t *report)
{
    ir::type_t type = {};
    core::string_view_t literal = {};
    core::string_view_t opaque = {};
    if (generator::twin_of_text(text, &type, &literal, &opaque))
    {
        *report = empty_report(allocator);
        judge_twin(allocator, type, literal, opaque, report);
        return true;
    }
    generator::program_t program = {};
    if (!program_of_text(allocator, text, &program))
    {
        return false;
    }
    judge(allocator, &program, report);
    generator::destroy(&program);
    return true;
}

void the_corpus_still_holds(test::context_t *context)
{
    // R4: each file of tests/corpus/generator, a reduced failure, opens with `# broke: ` and what it broke, and the
    // program it holds, its modules after their marks (program_of_text), now passes the oracle.
    // The corpus is listed at run time (test::list_files), so a file added to it changes no binary.
    test::file_names_t names = {};
    PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, PYCO_SCRIPT_CORPUS_DIRECTORY, ".pyco", &names));
    uint32_t files = 0;
    const char *at = names.bytes;
    for (uint32_t file = 0; file < names.count; file++, at += strlen(at) + 1)
    {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_CORPUS_DIRECTORY, at);
        FILE *opened = test::open_input(path, "rb");
        if (opened == nullptr)
        {
            test::fail_at(context, __FILE__, __LINE__, "a corpus file that can be opened");
            continue;
        }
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
        PYCO_SCRIPT_REQUIRE(context, kept);
        const char *broke = "# broke: ";
        PYCO_SCRIPT_CHECK(context, text.count > strlen(broke) && memcmp(text.data, broke, strlen(broke)) == 0);
        oracle_report_t report = {};
        PYCO_SCRIPT_REQUIRE(context, _replay(context->allocator, {.data = text.data, .length = text.count}, &report));
        if (report.check != oracle_check_t::none)
        {
            printf("%s: %s %u: %.*s\n", path, oracle_check_name(report.check), report.code, static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, "a corpus file the oracle passes");
        }
        destroy(&report);
        core::destroy(&text);
        files++;
    }
    test::destroy(&names);
    printf("pyco-script-generator-tests: the corpus: %u files\n", files);
}

// One side pair's text, as a corpus file holds it, replayed (R15): its check, and its outcome when it passed.
static oracle_check_t _replayed(test::context_t *context, const char *text, twin_outcome_t *outcome)
{
    oracle_report_t report = {};
    oracle_check_t check = oracle_check_t::refused;
    if (_replay(context->allocator, core::text(text), &report))
    {
        check = report.check;
        for (uint32_t index = 0; index < TWIN_OUTCOMES; index++)
        {
            *outcome = report.twin_outcomes[index] > 0 ? static_cast<twin_outcome_t>(index) : *outcome;
        }
        if (check != oracle_check_t::none)
        {
            printf("replayed: %s: %.*s\n", oracle_check_name(check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
        }
    }
    destroy(&report);
    return check;
}

// A side program's text of `literal` and `opaque`, folded, as the fuzz prints a failing one and the corpus keeps it.
static void _side_text(test::context_t *context, ir::type_t type, const char *literal, const char *opaque, core::array_t<char> *text)
{
    generator::program_t side = {.allocator = context->allocator};
    generator::twin_spans_t spans = {};
    PYCO_SCRIPT_REQUIRE(context, generator::write_twin_program(type, core::text(literal), core::text(opaque), true, &side, &spans));
    core::string_view_t written = generator::text(&side, 0);
    for (uint32_t at = 0; at < written.length; at++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(text, written.data[at]));
    }
    PYCO_SCRIPT_REQUIRE(context, core::push(text, '\0'));
    generator::destroy(&side);
}

void a_twins_entry_replays_as_a_side_pair(test::context_t *context)
{
    // R15: a corpus file under `# twins: T` replays as its side pair, not as a plain program, under which its folded
    // X would be held to nothing. An entry whose copies differ fails replay as `twins`; one that folds alike, one that
    // errs and runs to the paired trap, and one whose E0309 is at its root, giving an infinity, each pass, with their
    // outcomes.
    static const char *const ENTRIES[][4] = {
        // type, literal, opaque, what replay gives
        {"int32", "(int32(3) + int32(4))", "(_opaque_int32(int32(3)) + _opaque_int32(int32(4)))", "alike"},
        {"int32", "(int32(3) + int32(4))", "(_opaque_int32(int32(3)) + _opaque_int32(int32(5)))", "twins"},
        {"int8", "(int8(127) + int8(1))", "(_opaque_int8(int8(127)) + _opaque_int8(int8(1)))", "integer_overflow"},
        {"int8", "(int8(127) + int8(1))", "(_opaque_int8(int8(1)) + _opaque_int8(int8(1)))", "twins"},
        {"int32", "(int32(9) / (int32(5) & 0))", "(_opaque_int32(int32(9)) / (_opaque_int32(int32(5)) & 0))", "division_by_zero"},
        {"float32", "(float32(3.0e30) * float32(3.0e30))", "(_opaque_float32(float32(3.0e30)) * _opaque_float32(float32(3.0e30)))", "non_finite"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ENTRIES); index++)
    {
        ir::type_t type = {};
        for (uint32_t value = 1; value < ir::TYPE_COUNT; value++)
        {
            type = core::equal(ir::type_name({value}), core::text(ENTRIES[index][0])) ? ir::type_t{value} : type;
        }
        core::array_t<char> text = {.allocator = context->allocator};
        _side_text(context, type, ENTRIES[index][1], ENTRIES[index][2], &text);
        twin_outcome_t outcome = twin_outcome_t::count;
        oracle_check_t check = _replayed(context, text.data, &outcome);
        const char *expected = ENTRIES[index][3];
        bool failing = strcmp(expected, "twins") == 0;
        static const char *const OUTCOMES[] = {"alike", "integer_overflow", "conversion_out_of_range", "division_by_zero", "shift_out_of_range", "non_finite", "non_finite_inside"};
        static_assert(PYCO_SCRIPT_COUNT_OF(OUTCOMES) == TWIN_OUTCOMES, "a word for each outcome");
        bool held = failing ? check == oracle_check_t::twins : check == oracle_check_t::none && outcome != twin_outcome_t::count && strcmp(OUTCOMES[static_cast<uint32_t>(outcome)], expected) == 0;
        if (!held)
        {
            printf("entry %u (%s): replayed as %s, not %s\n%s", index, ENTRIES[index][1], oracle_check_name(check), expected, text.data);
            test::fail_at(context, __FILE__, __LINE__, "a twins entry replayed as its side pair");
        }
        core::destroy(&text);
    }
}

void a_corpus_file_holds_every_file_of_its_program(test::context_t *context)
{
    // R4: a failure of a program of modules is kept whole: the fuzz prints a program as text_of_program() writes it,
    // and the corpus reads that text back, by program_of_text(), as the same files the oracle judges alike. A path a
    // mark gives twice, or main.pyco's, is refused.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    uint32_t count = test::iterations(context, 40);
    uint32_t modules = 0;
    for (uint32_t input = 0; input < count; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        core::array_t<char> text = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, text_of_program(&program, &text));
        generator::program_t read = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, {.data = text.data, .length = text.count}, &read));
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
        PYCO_SCRIPT_CHECK(context, report.check == oracle_check_t::none);
        modules += program.files.count - 1;
        destroy(&report);
        generator::destroy(&read);
        core::destroy(&text);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: the corpus's form: %u programs, %u modules among them, read back as written\n", count, modules);
    PYCO_SCRIPT_CHECK(context, count == 0 || modules > 0);
    const char *const refused[] = {"main :: function() int {\n    return 0\n}\n# file: m_0.pyco\n# file: m_0.pyco\n", "main :: function() int {\n    return 0\n}\n# file: main.pyco\n"};
    for (const char *written : refused)
    {
        generator::program_t read = {};
        PYCO_SCRIPT_CHECK(context, !program_of_text(context->allocator, core::text(written), &read));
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

// A host's module of one function, `game.f_0() int`, which gives 3.
static void _offer_three(drawn_module::table_t *table)
{
    *table = {};
    table->types[table->type_count++] = {.kind = drawn_module::kind_t::int32, .index = 0, .length = 0, .element = 0, .key = 0};
    table->expressions[table->expression_count++] = {.node = drawn_module::node_t::literal, .type = 0, .count = 0, .parts = {}, .bits = 3};
    drawn_module::function_t &function = table->functions[table->function_count++];
    function.role = drawn_module::role_t::function;
    function.effect = effect_t::reads;
    function.named = true;
    function.result_count = 1; // the type 0, by the expression 0
}

void the_oracle_reports_each_fault(test::context_t *context)
{
    // Each of the oracle's checks against what it is there to find, so a check removed is a failing case: a run of the
    // ladder unlike the interpreter's, the optimized run unlike the built one, E9909 at a function no one marked, a
    // diagnostic, a construct beyond M3's subset, and Q11's constant whose trap is not its call's.
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    generator::program_t returning = {};
    PYCO_SCRIPT_REQUIRE(context, _first_passing(context, options, false, &returning));
    uint32_t code = 0;
    PYCO_SCRIPT_CHECK(context, _judged(context, &returning, oracle_fault_t::none, &code) == oracle_check_t::none);
    PYCO_SCRIPT_CHECK(context, _judged(context, &returning, oracle_fault_t::ladder_results, &code) == oracle_check_t::ladder);
    PYCO_SCRIPT_CHECK(context, _judged(context, &returning, oracle_fault_t::optimized_results, &code) == oracle_check_t::optimized);
    generator::destroy(&returning);
    options.features = generator::FEATURE_PRESSURE | generator::FEATURE_CALLS;
    generator::program_t pressed = {};
    PYCO_SCRIPT_REQUIRE(context, _first_passing(context, options, true, &pressed));
    // The same program with its pressure function no longer marked: its E9909 is now a diagnostic like any other.
    pressed.pressure.count = 0;
    PYCO_SCRIPT_CHECK(context, _judged(context, &pressed, oracle_fault_t::none, &code) == oracle_check_t::diagnostic && code == static_cast<uint32_t>(diagnostics::code_t::e9909));
    generator::destroy(&pressed);
    generator::program_t wrong = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text("main :: function() int {\n    return missing\n}\n"), &wrong));
    PYCO_SCRIPT_CHECK(context, _judged(context, &wrong, oracle_fault_t::none, &code) == oracle_check_t::diagnostic && code == static_cast<uint32_t>(diagnostics::code_t::e0202));
    generator::destroy(&wrong);
    // 006/05 R16: a program whose block holds a table whole is held to itself with the table made by code.
    generator::program_t whole = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator,
                                                 core::text("unit :: struct {\n    x int = 7\n}\n\nTABLE :: [300]unit{}\n\nmain :: function() int {\n    at := 4\n    return TABLE[at].x\n}\n"), &whole));
    oracle_report_t twice = {};
    judge(context->allocator, &whole, &twice);
    PYCO_SCRIPT_CHECK(context, twice.check == oracle_check_t::none && twice.made == 1);
    destroy(&twice);
    PYCO_SCRIPT_CHECK(context, _judged(context, &whole, oracle_fault_t::made_results, &code) == oracle_check_t::made);
    generator::destroy(&whole);
    generator::program_t beyond = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text("pending :: async[int]\n\nmain :: function() int {\n    return 0\n}\n"), &beyond));
    PYCO_SCRIPT_CHECK(context, _judged(context, &beyond, oracle_fault_t::none, &code) == oracle_check_t::unsupported);
    generator::destroy(&beyond);
    // Q11 (R11): a constant `R_n :: <call>` that traps where its call traps is E1802, and judged by the program with
    // it written as its call, whose run traps the same; read as naming another trap (the fault), it is `holds`. The
    // call on one line, and over three (a match among its arguments, input 235 of seed 20261027). A constant E1802
    // that is no `R_n` is a diagnostic as any other.
    static const char *const CALLS[2] = {"f_1(1)", "f_1((match (true) {\n        true => 1\n        _ => 2\n    }))"};
    for (uint32_t which = 0; which < 2; which++)
    {
        char text[512];
        snprintf(text, sizeof text, "f_1 :: function(x int) int {\n    return x + 2147483647\n}\n\nmain :: function() int {\n    assert(R_2 == %s)\n    return 0\n}\n\nR_2 :: %s\n", CALLS[which], CALLS[which]);
        generator::program_t trapping = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(text), &trapping));
        oracle_report_t constant_run = {};
        judge(context->allocator, &trapping, &constant_run);
        if (constant_run.check != oracle_check_t::none)
        {
            printf("Q11's trapping constant judged %s: %.*s\n", oracle_check_name(constant_run.check), static_cast<int>(constant_run.detail.bytes.count), constant_run.detail.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, constant_run.check == oracle_check_t::none && constant_run.trap == ir::trap_t::integer_overflow && constant_run.constants_trapped == 1);
        destroy(&constant_run);
        PYCO_SCRIPT_CHECK(context, _judged(context, &trapping, oracle_fault_t::constant_trap, &code) == oracle_check_t::holds);
        generator::destroy(&trapping);
    }
    // AQ593: a constant whose call's work passes compile-time evaluation's step limit is E9903, judged as its call too,
    // whose run ends at a limit of its own (`f_5(400000)`) or returns having done the work (`f_3(1500)`); read as
    // having done none (the fault), it is `holds`, also where the program's runs together pass its work and it is
    // passed over (`f_2`, a string that doubles with each byte of `held`). The constants after it, in error quietly,
    // are calls in its twin, and one that traps before it is judged as ever. A trapping one's twin may end at a run's
    // own limit first (`f_5(25000)`, turns a constant may take), which places nothing. One past the depth limit, which
    // the generator's calls never come near, is a diagnostic as any other.
    static const char LIMITED[] = "f_1 :: function(x int) int {\n    return x + 2147483647\n}\n\n"
                                  "f_2 :: function(x int) int {\n    text := \"0123456789abcdef\"\n    held := text\n    for outer in held {\n        for inner in text {\n            text = (text + \"a\")\n        }\n    }\n    return text.length() + x\n}\n\n"
                                  "f_3 :: function(turns int) int {\n    out := \"\"\n    for index in 0 ..< turns {\n        x7 := float64(index) / 7.0\n        x9 := float64(index) / 9.0\n        out = \"{x7} {x9} {x7 * x9} {x7 + x9} {x7 - x9} {x9 * 3.0} {x7 * 5.0} {x9 * x9} {out.length()}\"\n    }\n    return out.length()\n}\n\n"
                                  "f_4 :: function(x int) int {\n    return if x == 0 then 0 else f_4(x - 1) + 1\n}\n\n"
                                  "f_5 :: function(turns int) int {\n    total := 0\n    for index in 0 ..< turns {\n        total = total ^ index\n    }\n    return total\n}\n\nmain :: function() int {\n";
    struct limited_t
    {
        const char *body;
        oracle_check_t check;
        ir::trap_t trap;
        uint32_t trapped;
        uint32_t limited;
    };
    static const limited_t PAST_A_LIMIT[] = {
        {"    assert(R_2 == f_2(1))\n    return 0\n}\n\nR_2 :: f_2(1)\n", oracle_check_t::refused, ir::trap_t::none, 0, 1},
        {"    assert(R_2 == f_5(400000))\n    return 0\n}\n\nR_2 :: f_5(400000)\n", oracle_check_t::none, ir::trap_t::budget_exhausted, 0, 1},
        {"    assert(R_2 == f_3(1500))\n    return 0\n}\n\nR_2 :: f_3(1500)\n", oracle_check_t::none, ir::trap_t::none, 0, 1},
        {"    assert(R_2 == f_1(0))\n    assert(R_3 == f_3(1500))\n    assert(R_4 == f_1(1))\n    return 0\n}\n\nR_2 :: f_1(0)\nR_3 :: f_3(1500)\nR_4 :: f_1(1)\n", oracle_check_t::none, ir::trap_t::integer_overflow, 0, 1},
        {"    assert(R_2 == f_1(1))\n    assert(R_3 == f_3(1500))\n    assert(R_4 == f_1(1))\n    return 0\n}\n\nR_2 :: f_1(1)\nR_3 :: f_3(1500)\nR_4 :: f_1(1)\n", oracle_check_t::none, ir::trap_t::integer_overflow, 1, 1},
        {"    assert(R_2 == f_5(25000))\n    assert(R_3 == f_1(1))\n    return 0\n}\n\nR_2 :: f_5(25000)\nR_3 :: f_1(1)\n", oracle_check_t::none, ir::trap_t::budget_exhausted, 1, 0},
        {"    assert(R_2 == f_4(2000))\n    return 0\n}\n\nR_2 :: f_4(2000)\n", oracle_check_t::diagnostic, ir::trap_t::none, 0, 0},
    };
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(PAST_A_LIMIT); which++)
    {
        const limited_t &expected = PAST_A_LIMIT[which];
        char text[2048];
        snprintf(text, sizeof text, "%s%s", LIMITED, expected.body);
        generator::program_t limited = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(text), &limited));
        oracle_report_t constant_run = {};
        judge(context->allocator, &limited, &constant_run);
        bool as_expected = constant_run.check == expected.check && constant_run.trap == expected.trap && constant_run.constants_trapped == expected.trapped && constant_run.constants_limited == expected.limited && constant_run.work_capped == (expected.check == oracle_check_t::refused);
        if (!as_expected)
        {
            printf("AQ593, program %u judged %s, `%.*s`, %u trapped, %u limited: %.*s\n", which, oracle_check_name(constant_run.check), static_cast<int>(ir::trap_name(constant_run.trap).length), ir::trap_name(constant_run.trap).data,
                   constant_run.constants_trapped, constant_run.constants_limited, static_cast<int>(constant_run.detail.bytes.count), constant_run.detail.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, as_expected);
        destroy(&constant_run);
        if (expected.limited == 1 && expected.trapped == 0)
        {
            PYCO_SCRIPT_CHECK(context, _judged(context, &limited, oracle_fault_t::constant_limit, &code) == oracle_check_t::holds);
        }
        generator::destroy(&limited);
    }
    // AQ498: Q11 held both ways. A constant that returned holds its call's run to return before main passes the
    // assertions: a trap of the program's own after them passes, and a call that traps in its assertion, written
    // otherwise than its constant, is `holds`. A trapped constant's twin must trap in that constant's assertion: an
    // assertion before it whose call traps alike is `holds`, and a twin that traps in place passes, but is `holds`
    // when its marker is read before the assertion (the fault). `f_1(0)` returns; `f_1(1)` overflows.
    static const char F_1[] = "f_1 :: function(x int) int {\n    return x + 2147483647\n}\n\nmain :: function() int {\n";
    struct placed_t
    {
        const char *body;
        oracle_fault_t fault;
        oracle_check_t check;
        ir::trap_t trap;
    };
    static const placed_t PLACED[] = {
        {"    assert(R_2 == f_1(0))\n    return f_1(1)\n}\n\nR_2 :: f_1(0)\n", oracle_fault_t::none, oracle_check_t::none, ir::trap_t::integer_overflow},
        {"    assert(R_2 == f_1(1))\n    return 0\n}\n\nR_2 :: f_1(0)\n", oracle_fault_t::none, oracle_check_t::holds, ir::trap_t::none},
        {"    assert(R_1 == f_1(1))\n    assert(R_2 == f_1(1))\n    return 0\n}\n\nR_1 :: f_1(0)\nR_2 :: f_1(1)\n", oracle_fault_t::none, oracle_check_t::holds, ir::trap_t::none},
        {"    assert(R_1 == f_1(0))\n    assert(R_2 == f_1(1))\n    return 0\n}\n\nR_1 :: f_1(0)\nR_2 :: f_1(1)\n", oracle_fault_t::none, oracle_check_t::none, ir::trap_t::integer_overflow},
        {"    assert(R_1 == f_1(0))\n    assert(R_2 == f_1(1))\n    return 0\n}\n\nR_1 :: f_1(0)\nR_2 :: f_1(1)\n", oracle_fault_t::constant_place, oracle_check_t::holds, ir::trap_t::none},
    };
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(PLACED); which++)
    {
        char text[512];
        snprintf(text, sizeof text, "%s%s", F_1, PLACED[which].body);
        generator::program_t placed = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(text), &placed));
        oracle_report_t report = {};
        judge(context->allocator, &placed, &report, PLACED[which].fault);
        bool held = report.check == PLACED[which].check && (PLACED[which].check != oracle_check_t::none || report.trap == PLACED[which].trap);
        if (!held)
        {
            printf("AQ498's program %u judged %s, trap %u: %.*s\n", which, oracle_check_name(report.check), static_cast<uint32_t>(report.trap), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        destroy(&report);
        generator::destroy(&placed);
    }
    // AQ782: the same beside a pressure function past its frame, whose E9909 keeps the twin from running: a constant
    // that traps as its call does passes, and one after an assertion whose call traps is `holds` still. The last calls
    // its host, so no run of its twin is made at all, on the IR neither, and it passes by that alone (AQ800).
    static const placed_t PRESSED[] = {
        {"    assert(R_2 == f_1(1))\n    return f_9(3)\n}\n\nR_2 :: f_1(1)\n", oracle_fault_t::none, oracle_check_t::none, ir::trap_t::none},
        {"    assert(R_2 == f_1(1))\n    return f_9(3)\n}\n\nR_2 :: f_1(1)\n", oracle_fault_t::constant_trap, oracle_check_t::holds, ir::trap_t::none},
        {"    assert(R_1 == f_1(1))\n    assert(R_2 == f_1(1))\n    return f_9(3)\n}\n\nR_1 :: f_1(0)\nR_2 :: f_1(1)\n", oracle_fault_t::none, oracle_check_t::holds, ir::trap_t::none},
        {"    assert(R_2 == f_1(1))\n    return f_9(game.f_0())\n}\n\nR_2 :: f_1(1)\n", oracle_fault_t::none, oracle_check_t::none, ir::trap_t::none},
    };
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(PRESSED); which++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const bool hosted = strstr(PRESSED[which].body, "game.") != nullptr;
        bool written = core::append(&text, core::text(hosted ? "import game\n\n" : "")) && core::append(&text, core::text("f_9 :: function(x int) int {\n"));
        for (uint32_t value = 0; value < 300; value++)
        {
            written = written && core::append(&text, core::text("    v_")) && core::append_unsigned(&text, value) && core::append(&text, core::text(" := wrapping_add(x, ")) && core::append_unsigned(&text, value) && core::append(&text, core::text(")\n"));
        }
        written = written && core::append(&text, core::text("    _ = f_1(0)\n    return 0"));
        for (uint32_t value = 0; value < 300; value++)
        {
            written = written && core::append(&text, core::text(" ^ v_")) && core::append_unsigned(&text, value);
        }
        written = written && core::append(&text, core::text("\n}\n\n")) && core::append(&text, core::text(F_1)) && core::append(&text, core::text(PRESSED[which].body)) && core::append(&text, core::text("\n# pressure: f_9\n"));
        PYCO_SCRIPT_REQUIRE(context, written);
        generator::program_t beside = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::view(&text), &beside) && (!hosted || core::resize(&beside.module, 1)));
        if (hosted)
        {
            _offer_three(beside.module.data);
        }
        oracle_report_t report = {};
        judge(context->allocator, &beside, &report, PRESSED[which].fault);
        const bool held = report.check == PRESSED[which].check && (report.check != oracle_check_t::none || (report.pressure_limited && report.constants_trapped == 1 && report.constants_unrun == 1));
        if (!held)
        {
            printf("AQ782's program %u judged %s: %.*s\n", which, oracle_check_name(report.check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        destroy(&report);
        generator::destroy(&beside);
        core::destroy(&text.bytes);
    }
    generator::program_t other = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text("f_1 :: function(x int) int {\n    return x + 2147483647\n}\n\nmain :: function() int {\n    return C\n}\n\nC :: f_1(1)\n"), &other));
    PYCO_SCRIPT_CHECK(context, _judged(context, &other, oracle_fault_t::none, &code) == oracle_check_t::diagnostic && code == static_cast<uint32_t>(diagnostics::code_t::e1802));
    generator::destroy(&other);
    // X7 (plans/006-abstraction 03 R10): an instance named in the pairs, beside a twin that compiles alike, passes;
    // beside a twin written otherwise, `>=` for `>`, it is `generics`.
    static const char *const TWINS[2] = {"first > second", "first >= second"};
    for (uint32_t which = 0; which < 2; which++)
    {
        char text[512];
        snprintf(text, sizeof text,
                 "larger :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\n"
                 "larger_0 :: function(first int, second int) int {\n    return if %s then first else second\n}\n\n"
                 "main :: function() int {\n    return larger[int](3, 7) + larger_0(3, 7)\n}\n",
                 TWINS[which]);
        generator::program_t paired = {};
        PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(text), &paired));
        static const char PAIRS[] = "larger[int]\0larger_0";
        for (uint32_t at = 0; at < sizeof(PAIRS); at++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&paired.generic_pairs, PAIRS[at]));
        }
        PYCO_SCRIPT_CHECK(context, _judged(context, &paired, oracle_fault_t::none, &code) == (which == 0 ? oracle_check_t::none : oracle_check_t::generics));
        generator::destroy(&paired);
    }
}

// plans/006-abstraction 03 R10: the generics part draws each of its nine kinds, and writes a pair of an instance and
// its twin for each type it draws, over 200 programs with every feature but the traps and the pressure function, drawn
// by the run's seed: so a kind the census never counts fails here at once, where the production sweeps above would
// draw on to their time limit.
void the_generics_part_draws_every_kind(test::context_t *context)
{
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_ALL & ~(generator::FEATURE_TRAPS | generator::FEATURE_PRESSURE);
    test::random_t random = {.state = test::seed(context)};
    static const generator::construct_t KINDS[] = {generator::construct_t::generic_ordered,    generator::construct_t::generic_numeric,   generator::construct_t::generic_integer,
                                                   generator::construct_t::generic_comparable, generator::construct_t::generic_hashable,  generator::construct_t::generic_defaulted,
                                                   generator::construct_t::generic_printable,  generator::construct_t::generic_interface, generator::construct_t::generic_struct};
    uint64_t counts[PYCO_SCRIPT_COUNT_OF(KINDS)] = {};
    uint32_t paired = 0;
    for (uint32_t input = 0; input < 200; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        for (uint32_t kind = 0; kind < PYCO_SCRIPT_COUNT_OF(KINDS); kind++)
        {
            counts[kind] += program.constructs[static_cast<uint32_t>(KINDS[kind])];
        }
        paired += program.generic_pairs.count > 0 ? 1 : 0;
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: the generics part over 200 programs: %u with pairs; by kind", paired);
    bool every = true;
    for (uint32_t kind = 0; kind < PYCO_SCRIPT_COUNT_OF(KINDS); kind++)
    {
        core::string_view_t name = generator::construct_name(KINDS[kind]);
        printf("%s %.*s %llu", kind == 0 ? ":" : ",", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(counts[kind]));
        every = every && counts[kind] > 0;
    }
    printf("\n");
    PYCO_SCRIPT_CHECK(context, every && paired > 0);
}

// AQ156: a run whose allocation is refused ends as a refusal, or, where the refused allocation was the copy of a trap's
// message into the context's allocator (R28), as the unrefused run's own trap with its message lost; nothing leaked
// either way. Every allocation of the call is refused in turn, on a call that traps with a message.
void a_refused_message_copy_ends_as_its_trap(test::context_t *context)
{
    static const char TEXT[] = "main :: function() int {\n    health := 5\n    health -= 10\n    assert(health > 0, \"health must stay positive, is {health}\")\n    return health\n}\n";
    const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = {.data = TEXT, .length = sizeof(TEXT) - 1}};
    differential::hosted_input_t hosted = {.files = {.data = &file, .count = 1}, .calls = true, .results = {ir::TYPE_INT32}, .result_count = 1, .judged = true, .trap = ir::trap_t::assertion_failed, .result_bits = {}};
    bool clean = true;
    uint32_t lost = 0;
    uint32_t ran_out = 0;
    // Draws of 2 mod 3 refuse an allocation of the call, the k-th of its allocations for a draw of 2 + 3k.
    for (uint64_t k = 0; k < 64 && clean; k++)
    {
        differential::refusal_report_t refusal = {};
        clean = differential::refuses_cleanly(context->allocator, &hosted, 2 + 3 * k, &refusal);
        if (!clean)
        {
            printf("allocation %llu of %llu refused: %s (compiled %u, called %u)\n", static_cast<unsigned long long>(refusal.refused_at), static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled, refusal.status);
        }
        lost += clean && strcmp(refusal.ended, "the trap's message lost") == 0 ? 1 : 0;
        ran_out += clean && strcmp(refusal.ended, "out_of_memory") == 0 ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK(context, clean);
    PYCO_SCRIPT_CHECK(context, lost > 0 && ran_out > 0);
}

// AQ287: a refused run's whole run, through the API as a host makes it, is held to the oracle's O0 outcome. `main`
// returns 7 and is judged against 7 (clean), against 8 (refused), against a NaN's bits (refused), and against a trap
// it does not raise (refused); a float's NaN is alike with any NaN of its type.
void a_hosted_run_is_held_to_the_oracle(test::context_t *context)
{
    static const char TEXT[] = "main :: function() (int, float) {\n    zero := 0.0\n    return 7, zero / zero\n}\n";
    const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = {.data = TEXT, .length = sizeof(TEXT) - 1}};
    struct judged_t
    {
        uint64_t seven;
        uint64_t nan;
        ir::trap_t trap;
        bool clean;
    };
    // 0x7FC00001 a NaN other than the one the division makes, alike all the same.
    const judged_t JUDGED[] = {
        {7, 0x7FC00001u, ir::trap_t::none, true},
        {8, 0x7FC00001u, ir::trap_t::none, false},
        {7, 0x3F800000u, ir::trap_t::none, false},
        {7, 0x7FC00001u, ir::trap_t::integer_overflow, false},
    };
    for (const judged_t &judged : JUDGED)
    {
        differential::hosted_input_t hosted = {.files = {.data = &file, .count = 1}, .calls = true, .results = {ir::TYPE_INT32, ir::TYPE_FLOAT32}, .result_count = 2, .judged = true, .trap = judged.trap,
                                               .result_bits = {judged.seven, judged.nan}};
        differential::refusal_report_t refusal = {};
        bool clean = differential::refuses_cleanly(context->allocator, &hosted, 0, &refusal);
        bool held = clean == judged.clean && (clean || strcmp(refusal.ended, "the whole run's outcome is not the oracle's (AQ287)") == 0);
        if (!held)
        {
            printf("judged against %llu, %#llx, trap %u: clean %d, %s\n", static_cast<unsigned long long>(judged.seven), static_cast<unsigned long long>(judged.nan), static_cast<uint32_t>(judged.trap), clean ? 1 : 0, refusal.ended ? refusal.ended : "");
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
}

void a_run_past_the_interpreters_cap_is_passed_over(test::context_t *context)
{
    // AQ198: a program whose run the interpreter's cap ends (interpreter::RUN_BYTES_MOST: a `reserve` of 300,000,000
    // `int`s asks 4 GiB of it) holds no comparison: the oracle passes it over as a refusal, counted as capped for the
    // census, never a failure of the interpreter's.
    static const char TEXT[] = "main :: function() int {\n    values := []int{}\n    values.reserve(int64(300_000_000))\n    return values.length()\n}\n";
    oracle_report_t report = {};
    PYCO_SCRIPT_REQUIRE(context, _replay(context->allocator, core::text(TEXT), &report));
    if (report.check != oracle_check_t::refused || !report.capped)
    {
        printf("a run past the interpreter's cap: %s, capped %u: %.*s\n", oracle_check_name(report.check), report.capped ? 1u : 0u, static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, report.check == oracle_check_t::refused && report.capped);
    destroy(&report);
}

// AQ358: `_every_production` passes over a program whose run a cap ended, counting it by its cap and adding nothing to
// the census, and fails any other refusal: a run the interpreter's cap really ends (a reserve past it, as
// `a_run_past_the_interpreters_cap_is_passed_over` holds), then its report marked as the program's work's end and as
// its unpaid work's, then as a refusal no cap made, a compile's, and last as a program compared.
void a_capped_production_is_passed_over(test::context_t *context)
{
    static const char TEXT[] = "main :: function() int {\n    values := []int{}\n    values.reserve(int64(300_000_000))\n    return values.length()\n}\n";
    oracle_report_t report = {};
    PYCO_SCRIPT_REQUIRE(context, _replay(context->allocator, core::text(TEXT), &report));
    PYCO_SCRIPT_REQUIRE(context, report.check == oracle_check_t::refused && report.capped);
    test::random_t random = {.state = test::seed(context)};
    generator::program_t program = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, generator::HOSTED_OPTIONS, &program));
    _census_t census = {};
    _passed_over_t passed = {};
    PYCO_SCRIPT_CHECK(context, _take_production(&census, &passed, &program, &report, 0, 1) == _production_t::passed_over);
    report.capped = false;
    report.work_capped = true;
    PYCO_SCRIPT_CHECK(context, _take_production(&census, &passed, &program, &report, 0, 2) == _production_t::passed_over);
    report.work_capped = false;
    report.unpaid = true;
    PYCO_SCRIPT_CHECK(context, _take_production(&census, &passed, &program, &report, 0, 3) == _production_t::passed_over);
    PYCO_SCRIPT_CHECK(context, census.programs == 0 && passed.capped == 1 && passed.work_capped == 1 && passed.unpaid == 1);
    report.unpaid = false;
    PYCO_SCRIPT_CHECK(context, _take_production(&census, &passed, &program, &report, 0, 4) == _production_t::faulted);
    PYCO_SCRIPT_CHECK(context, census.programs == 0);
    report.check = oracle_check_t::none;
    PYCO_SCRIPT_CHECK(context, _take_production(&census, &passed, &program, &report, 0, 5) == _production_t::compared);
    PYCO_SCRIPT_CHECK(context, census.programs == 1);
    destroy(&report);
    generator::destroy(&program);
}

// A directory of this process's own under TMPDIR (or /tmp), made new (AQ356): two suites at once never share it.
static bool _own_directory(char *made, size_t size)
{
    const char *scratch = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(made, size, "%s/pyco_script_generator_XXXXXX", scratch);
#if defined(_WIN32)
    return _mktemp_s(made, strlen(made) + 1) == 0 && _mkdir(made) == 0;
#else
    return mkdtemp(made) != nullptr;
#endif
}

// `program` written by write_corpus_entry as if it had failed, into a directory of the process's own (AQ356: at a
// fixed name in TMPDIR, two suites at once could read each other's half-written entry), read back, removed with its
// directory, its first line held to `# broke: `, and its program replayed as the corpus replays one, into `replayed`.
static bool _written_and_replayed(test::context_t *context, generator::program_t *program, oracle_report_t *replayed)
{
    oracle_report_t report = empty_report(context->allocator);
    report.check = oracle_check_t::optimized;
    char scratch[1024];
    bool made = _own_directory(scratch, sizeof(scratch));
    bool written = made && write_corpus_entry(scratch, &report, 7, 11, program);
    destroy(&report);
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s_7_11.pyco", scratch, oracle_check_name(oracle_check_t::optimized));
    FILE *entry = written ? test::open_input(path, "rb") : nullptr;
    core::array_t<char> text = {.allocator = context->allocator};
    char buffer[4096];
    size_t read = 0;
    bool kept = entry != nullptr;
    while (entry != nullptr && (read = fread(buffer, 1, sizeof(buffer), entry)) > 0 && kept)
    {
        for (size_t index = 0; index < read && kept; index++)
        {
            kept = core::push(&text, buffer[index]);
        }
    }
    if (entry != nullptr)
    {
        fclose(entry);
    }
    if (made)
    {
        remove(path);
#if defined(_WIN32)
        _rmdir(scratch);
#else
        rmdir(scratch);
#endif
    }
    const char *broke = "# broke: optimized 0, --seed=7 --input=11 ";
    bool marked = kept && text.count > strlen(broke) && memcmp(text.data, broke, strlen(broke)) == 0;
    PYCO_SCRIPT_CHECK(context, marked);
    bool replayed_whole = marked && _replay(context->allocator, {.data = text.data, .length = text.count}, replayed);
    core::destroy(&text);
    return replayed_whole;
}

// Whether two reports judge alike: the same check, and, where refused, the same cap.
static bool _judged_alike(const oracle_report_t &first, const oracle_report_t &second)
{
    return first.check == second.check && first.capped == second.capped && first.work_capped == second.work_capped && first.unpaid == second.unpaid;
}

// R11: a failure written by write_corpus_entry is a corpus entry `the_corpus_still_holds` reads: its first line
// `# broke: `, and its program read back and judged as the program itself is judged. A drawn program, traps and
// pressure in, is written as if it had failed and its replay held to its own direct judgement (AQ363: a drawn program
// whose pressure function met E9909 replayed as a diagnostic, the entry having lost which function was its pressure
// function); then, so each judgement is seen every run, a program refused by construction (a reserve past the
// interpreter's cap), and one whose pressure function meets E9909, passed at it alone.
void a_failure_is_written_as_a_corpus_entry(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    generator::program_t drawn = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, generator::HOSTED_OPTIONS, &drawn));
    oracle_report_t direct = {};
    judge(context->allocator, &drawn, &direct);
    printf("pyco-script-generator-tests: the drawn program judged directly: %s, pressure limited %u, capped %u, work capped %u, unpaid %u\n", oracle_check_name(direct.check), direct.pressure_limited ? 1u : 0u, direct.capped ? 1u : 0u,
           direct.work_capped ? 1u : 0u, direct.unpaid ? 1u : 0u);
    oracle_report_t replayed = {};
    bool round_trip = _written_and_replayed(context, &drawn, &replayed);
    if (!round_trip || !_judged_alike(replayed, direct))
    {
        printf("the entry replayed %s: %s, capped %u, work capped %u, unpaid %u: %.*s\n", round_trip ? "otherwise" : "not at all", oracle_check_name(replayed.check), replayed.capped ? 1u : 0u, replayed.work_capped ? 1u : 0u, replayed.unpaid ? 1u : 0u,
               static_cast<int>(replayed.detail.bytes.count), replayed.detail.bytes.data);
        print_program(&drawn);
    }
    PYCO_SCRIPT_CHECK(context, round_trip && _judged_alike(replayed, direct));
    destroy(&replayed);
    destroy(&direct);
    generator::destroy(&drawn);
    static const char RESERVED[] = "main :: function() int {\n    values := []int{}\n    values.reserve(int64(300_000_000))\n    return values.length()\n}\n";
    generator::program_t refused = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(RESERVED), &refused));
    oracle_report_t refused_direct = {};
    judge(context->allocator, &refused, &refused_direct);
    PYCO_SCRIPT_CHECK(context, refused_direct.check == oracle_check_t::refused && refused_direct.capped);
    oracle_report_t refused_replayed = {};
    PYCO_SCRIPT_CHECK(context, _written_and_replayed(context, &refused, &refused_replayed) && _judged_alike(refused_replayed, refused_direct));
    destroy(&refused_replayed);
    destroy(&refused_direct);
    generator::destroy(&refused);
    // A program whose pressure function meets E9909, which the oracle passes at that function alone (AQ363): its entry
    // names the function after its files, and its replay passes as the program does.
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_PRESSURE | generator::FEATURE_CALLS;
    generator::program_t pressed = {};
    PYCO_SCRIPT_REQUIRE(context, _first_passing(context, options, true, &pressed));
    oracle_report_t pressed_direct = {};
    judge(context->allocator, &pressed, &pressed_direct);
    PYCO_SCRIPT_CHECK(context, pressed_direct.check == oracle_check_t::none && pressed_direct.pressure_limited);
    oracle_report_t pressed_replayed = {};
    PYCO_SCRIPT_CHECK(context, _written_and_replayed(context, &pressed, &pressed_replayed) && _judged_alike(pressed_replayed, pressed_direct) && pressed_replayed.pressure_limited);
    destroy(&pressed_replayed);
    destroy(&pressed_direct);
    generator::destroy(&pressed);
}

// AQ377: a diagnostic failure reduces to a program valid but for its defect. A planted E0415 (`_ = planted++`) before
// two statements the reducer may delete, the first a definition the last statement uses: deleting it keeps E0415 the
// first error, but adds E0202, so it is refused, while the other's deletion is kept. With the plant's line gone, the
// reduced program passes the oracle.
void a_diagnostic_failure_reduces_to_a_valid_program(test::context_t *context)
{
    static const char PLANTED[] = "main :: function() int {\n    planted := 0\n    _ = planted++\n    total := 1\n    total += 2\n    return total\n}\n";
    static const char PLANT[] = "    _ = planted++\n";
    generator::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, core::text(PLANTED), &program));
    const generator::file_t &main_file = program.files.data[0];
    core::string_view_t text = {.data = program.bytes.data + main_file.text_first, .length = main_file.text_length};
    static const char *const DELETABLE[] = {"    total := 1\n", "    total += 2\n"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(DELETABLE); index++)
    {
        uint32_t at = 0;
        PYCO_SCRIPT_REQUIRE(context, core::find(text, core::text(DELETABLE[index]), &at));
        generator::range_t range = {.file = 0, .first = at, .end = at + static_cast<uint32_t>(strlen(DELETABLE[index])), .kind = generator::range_kind_t::statement, .type = {}};
        PYCO_SCRIPT_REQUIRE(context, core::push(&program.ranges, range));
    }
    oracle_report_t planted = {};
    judge(context->allocator, &program, &planted);
    PYCO_SCRIPT_CHECK(context, planted.check == oracle_check_t::diagnostic && planted.code == static_cast<uint32_t>(diagnostics::code_t::e0415) && planted.errors == 1);
    _failure_t failure = {.allocator = context->allocator, .report = &planted};
    generator::reduced_t reduced = {};
    PYCO_SCRIPT_REQUIRE(context, generator::reduce(&program, _fails_alike, &failure, generator::REDUCE_CANDIDATES_MOST, _REDUCED_WHOLE_MILLISECONDS, &reduced));
    core::array_t<char> written = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, text_of_program(&program, &written));
    core::string_view_t reduced_text = {.data = written.data, .length = written.count};
    uint32_t plant = 0;
    uint32_t unused = 0;
    bool planted_kept = core::find(reduced_text, core::text(PLANT), &plant);
    bool kept_definition = core::find(reduced_text, core::text("    total := 1\n"), &unused);
    bool deleted_other = !core::find(reduced_text, core::text("    total += 2\n"), &unused);
    if (!planted_kept || !kept_definition || !deleted_other)
    {
        printf("the planted program reduced to: %.*s\n", static_cast<int>(written.count), written.data);
    }
    PYCO_SCRIPT_CHECK(context, planted_kept && kept_definition && deleted_other);
    core::array_t<char> healed = {.allocator = context->allocator};
    bool made = planted_kept;
    for (uint32_t at = 0; made && at < written.count; at++)
    {
        bool in_plant = at >= plant && at < plant + static_cast<uint32_t>(strlen(PLANT));
        made = in_plant || core::push(&healed, written.data[at]);
    }
    generator::program_t without = {};
    made = made && program_of_text(context->allocator, {.data = healed.data, .length = healed.count}, &without);
    oracle_report_t passed = {};
    if (made)
    {
        judge(context->allocator, &without, &passed);
    }
    if (!made || passed.check != oracle_check_t::none)
    {
        printf("the reduced program without its plant: %.*s judged %s: %.*s\n", static_cast<int>(healed.count), healed.data, oracle_check_name(passed.check), static_cast<int>(passed.detail.bytes.count), passed.detail.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, made && passed.check == oracle_check_t::none);
    destroy(&passed);
    generator::destroy(&without);
    core::destroy(&healed);
    core::destroy(&written);
    destroy(&planted);
    generator::destroy(&program);
}
