// tests/vm/row_tests.cpp - the VM's handlers against the opcode table (plans/003 09 R1, R8): the codes it dispatches
// by are the table's, and every row that computes a value, loads one or branches is run on the VM and by the trusting
// evaluator on samples of every type it serves, its function computing the row on its parameters and returning the
// result, or which way it went. A handler generated from a row's columns otherwise than the evaluator reads them, a
// wrong operation, kind, operand or immediate, is found at its row. The control rows are the limit cases'. Each run is
// made on the charging VM too (plans/006-abstraction 04 R25), the same file built a second time, so a row that
// object runs otherwise than the run's is found at its row.

#include "cases.h"

#include "../bytecode/pairs.h"

#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/vm/vm_charging.h>

#include <stdio.h>

using namespace pyco_script;
using bytecode::format_t;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_class_t;
using bytecode::type_t;

void the_vms_codes_are_the_tables(test::context_t *context)
{
    // The VM's labels and cases are each row's code_of, worked out at compile time from the table's pages; the
    // table's own codes, its decoder's, must be the same.
    bool alike = true;
    for (uint32_t index = 0; index < bytecode::opcode_count() && alike; index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        opcode_t found = opcode_t::extended;
        alike = bytecode::code_of(opcode) == info.code && bytecode::_PAGES[index] == info.page && bytecode::opcode_at(info.page, info.code, &found) && found == opcode;
        if (!alike)
        {
            printf("the row `%.*s`: code %u, the table's %u\n", static_cast<int>(info.name.length), info.name.data, bytecode::code_of(opcode), info.code);
        }
    }
    PYCO_SCRIPT_CHECK(context, alike);
    core::string_view_t dispatch = vm::dispatch_name();
    printf("the VM dispatches by %.*s\n", static_cast<int>(dispatch.length), dispatch.data);
}

static const evaluator::limits_t LIMITS = {.recursion_limit = 4, .step_budget = 100};

// The most samples a parameter of a three-parameter row takes, so clamp's runs are 12 cubed.
constexpr uint32_t TERNARY_SAMPLES = 12;

// `--step-costs` (step_costs_are_measured_when_asked): each row program's whole run timed on this thread's processor
// clock, a run's setup and its return included, the most of each engine's kept. Null when not asked.
static step_costs_t *_costs = nullptr;
constexpr uint32_t _TIMED_RUNS = 200;

struct _rows_t
{
    test::context_t *context;
    test::random_t random;
    vm::context_t vm;
    vm::context_t compile_time; // vm::charging's (R25)
    vm::counter_t counter;      // its count, with no limit (R6, R30's block made)
    uint32_t programs;
    uint64_t runs;
    uint32_t failures; // printed, up to a few
    bool alike;
};

// The types of a class, in type_t's order.
static uint32_t _types_in(type_class_t type_class, type_t *types)
{
    uint32_t count = 0;
    for (uint32_t index = 0; index < bytecode::TYPE_COUNT; index++)
    {
        if (bytecode::in_class(type_class, static_cast<type_t>(index)))
        {
            types[count++] = static_cast<type_t>(index);
        }
    }
    return count;
}

static void _fail(_rows_t *rows, const char *row, const char *how, const uint64_t *arguments, uint32_t count)
{
    rows->alike = false;
    if (rows->failures++ < 8)
    {
        printf("the row `%s` %s, its arguments", row, how);
        for (uint32_t index = 0; index < count; index++)
        {
            printf(" 0x%llx", static_cast<unsigned long long>(arguments[index]));
        }
        printf("\n");
    }
}

// A row's fixed charge at compile time (plans/006-abstraction 04 R30), stated here apart from the VM's selection by
// its operands: the math rows by their function's table, a row of 8 and 16 bits by its type's entry, every other row by
// its opcode (bytecode/charges.h).
static uint64_t _row_fixed(const instruction_t &row)
{
    if (bytecode::is_narrow(bytecode::opcode_info(row.opcode).format))
    {
        const uint32_t place = static_cast<uint32_t>(row.opcode) - static_cast<uint32_t>(opcode_t::add_narrow);
        const type_t type = static_cast<type_t>(row.word >> 16);
        const uint32_t of = type == type_t::int8 ? 0 : type == type_t::int16 ? 1 : type == type_t::uint8 ? 2 : 3;
        return bytecode::CHARGES.narrow[4 * place + of];
    }
    switch (row.opcode)
    {
    case opcode_t::math_float32:
        return bytecode::CHARGES.math_float32[(row.word >> 16) & 0xFF];
    case opcode_t::math_float64:
        return bytecode::CHARGES.math_float64[(row.word >> 16) & 0xFF];
    default:
        return bytecode::CHARGES.rows[static_cast<uint32_t>(row.opcode)];
    }
}

// One function of `parameters` returning one `result`, of `code` and `constants` in a frame of `frame`, built with
// debug info and verified, and run with every combination of its parameters' samples on both.
static void _run(_rows_t *rows, const char *row, const type_t *parameters, uint32_t parameter_count, type_t result, uint32_t frame, core::view_t<const instruction_t> code, core::view_t<const uint64_t> constants)
{
    const hand_function_t function = {.name = "row",
                                      .parameters = {parameters, parameter_count},
                                      .results = {&result, 1},
                                      .write_back_count = 0,
                                      .frame_size = frame,
                                      .constants = constants,
                                      .table = {},
                                      .table_low = 0,
                                      .table_default = 0,
                                      .code = code,
                                      .name_range = {}};
    bytecode::verified_program_t program = {};
    if (!verify_hand(rows->context->allocator, &function, 1, true, &program))
    {
        _fail(rows, row, "is not verified", nullptr, 0);
        return;
    }
    rows->programs++;
    uint64_t samples[3][SAMPLES] = {};
    uint32_t counts[3] = {1, 1, 1};
    for (uint32_t index = 0; index < parameter_count; index++)
    {
        counts[index] = sample_values(parameters[index], &rows->random, samples[index]);
        counts[index] = parameter_count == 3 && counts[index] > TERNARY_SAMPLES ? TERNARY_SAMPLES : counts[index];
    }
    core::string_builder_t difference = {.bytes = {.allocator = rows->context->allocator}};
    for (uint32_t first = 0; first < counts[0] && rows->alike; first++)
    {
        for (uint32_t second = 0; second < counts[1] && rows->alike; second++)
        {
            for (uint32_t third = 0; third < counts[2] && rows->alike; third++)
            {
                const uint64_t arguments[3] = {samples[0][first], samples[1][second], samples[2][third]};
                evaluator::outcome_t outcome = {.allocator = rows->context->allocator};
                evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {arguments, parameter_count}, LIMITS, &outcome, evaluator::mode_t::trusting);
                uint64_t results[1] = {};
                vm::ran_t vm_ran = vm::run(&rows->vm, &program, 0, {arguments, parameter_count}, results);
                core::clear(&difference);
                if (ran != evaluator::ran_t::ran || !differential::same(&outcome, vm_ran, &rows->vm, results, &difference))
                {
                    _fail(rows, row, ran != evaluator::ran_t::ran ? "is not run by the evaluator" : "runs otherwise", arguments, parameter_count);
                    printf("  %.*s\n", static_cast<int>(difference.bytes.count), difference.bytes.data);
                }
                uint64_t compile_time_results[1] = {};
                rows->counter.work = 0;
                vm::ran_t compile_time_ran = vm::charging::run(&rows->compile_time, &program, 0, {arguments, parameter_count}, compile_time_results);
                core::clear(&difference);
                // The charging VM's steps are the evaluator's, and its work is as many and each instruction executed,
                // the row's fixed charge with it (R30): the row and the return, one stretch counted as it is entered,
                // so a row that traps counts it whole (007/06 G5); or with a branch the row, a load and the return.
                uint64_t executed = code.count == 2 ? 2 : 3;
                uint64_t work = outcome.steps + executed + _row_fixed(code.data[0]);
                bool compile_time_alike = differential::same(&outcome, compile_time_ran, &rows->compile_time, compile_time_results, &difference);
                if (compile_time_alike && rows->counter.work != work)
                {
                    compile_time_alike = false;
                    PYCO_SCRIPT_UNUSED(core::append(&difference, core::text("its work is ")) && core::append_unsigned(&difference, rows->counter.work) && core::append(&difference, core::text(", not ")) &&
                                       core::append_unsigned(&difference, work));
                }
                if (ran == evaluator::ran_t::ran && rows->alike && !compile_time_alike)
                {
                    _fail(rows, row, "runs otherwise on the charging VM", arguments, parameter_count);
                    printf("  %.*s\n", static_cast<int>(difference.bytes.count), difference.bytes.data);
                }
                rows->runs++;
                evaluator::destroy(&outcome);
            }
        }
    }
    // The row's cost: one argument tuple's whole run, each engine's, over _TIMED_RUNS runs.
    if (_costs && rows->alike)
    {
        const uint64_t arguments[3] = {samples[0][0], samples[1][0], samples[2][0]};
        test::thread_clock_t clock = test::this_thread_clock();
        uint64_t started = test::thread_nanoseconds(clock);
        for (uint32_t run = 0; run < _TIMED_RUNS; run++)
        {
            evaluator::outcome_t outcome = {.allocator = rows->context->allocator};
            PYCO_SCRIPT_UNUSED(evaluator::run(bytecode::program(&program), 0, {arguments, parameter_count}, LIMITS, &outcome, evaluator::mode_t::trusting));
            evaluator::destroy(&outcome);
        }
        uint64_t evaluated = test::thread_nanoseconds(clock);
        for (uint32_t run = 0; run < _TIMED_RUNS; run++)
        {
            uint64_t results[1] = {};
            PYCO_SCRIPT_UNUSED(vm::run(&rows->vm, &program, 0, {arguments, parameter_count}, results));
        }
        uint64_t ended = test::thread_nanoseconds(clock);
        test::release_thread_clock(clock);
        keep_step_cost(&_costs->evaluator, static_cast<double>(evaluated - started) / _TIMED_RUNS, row);
        keep_step_cost(&_costs->vm, static_cast<double>(ended - evaluated) / _TIMED_RUNS, row);
    }
    core::destroy(&difference.bytes);
    bytecode::destroy(&program);
}

static instruction_t _instruction(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
{
    return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
}

static instruction_t _return(uint8_t first)
{
    return _instruction(opcode_t::return_values, first, 1, 0, 0, 0);
}

static instruction_t _load(uint8_t to, type_t type, uint32_t word)
{
    return _instruction(opcode_t::load_immediate, to, static_cast<uint8_t>(type), 0, 0, word);
}

// A value row of operands `type`: its parameters, the row's into the register past them, and that returned.
// 21's coded rows (plans/005-data 09 R17): `math_float32` and `math_float64` with each function's code and the operands
// it takes, the others register 0; `integer_division` with each division of each integer kind; each against the
// evaluator, so a wrong wiring of the operands, the code or the kind shows (R17's case).
static void _coded_rows(_rows_t *rows, const bytecode::opcode_info_t &info, opcode_t opcode)
{
    if (info.format == format_t::math_call)
    {
        type_t type = opcode == opcode_t::math_float32 ? type_t::float32 : type_t::float64;
        for (uint32_t function = 0; function < core::MATH_FUNCTION_COUNT; function++) // every code, each type's (09-3)
        {
            uint32_t taken = core::math_operands(static_cast<core::math_function_t>(function));
            const type_t parameters[3] = {type, type, type};
            uint32_t word = (taken == 3 ? 2u << 8 : 0u) | function << 16;
            const instruction_t code[2] = {_instruction(opcode, static_cast<uint8_t>(taken), 0, taken >= 2 ? 1 : 0, 0, word), _return(static_cast<uint8_t>(taken))};
            _run(rows, info.name.data, parameters, taken, type, taken + 1, {code, 2}, {});
        }
        return;
    }
    for (uint32_t kind = static_cast<uint32_t>(type_t::int8); kind <= static_cast<uint32_t>(type_t::uint64); kind++)
    {
        for (uint32_t function = 0; function < 4; function++)
        {
            const type_t parameters[2] = {static_cast<type_t>(kind), static_cast<type_t>(kind)};
            const instruction_t code[2] = {_instruction(opcode, 2, 0, 1, 0, function << 8 | kind << 16), _return(2)};
            _run(rows, info.name.data, parameters, 2, static_cast<type_t>(kind), 3, {code, 2}, {});
        }
    }
}

static void _value_row(_rows_t *rows, const bytecode::opcode_info_t &info, opcode_t opcode, type_t type)
{
    const char *row = info.name.data;
    // A narrow row names the type (plans/008-speed 01 L1), beside `c` or an immediate.
    const bool narrow = bytecode::is_narrow(info.format);
    const uint32_t named = narrow ? static_cast<uint32_t>(type) << 16 : 0;
    type_t result = info.result == type_class_t::scalar || static_cast<uint32_t>(info.result) > static_cast<uint32_t>(type_class_t::float64) ? type : static_cast<type_t>(static_cast<uint32_t>(info.result) - 1);
    switch (info.format)
    {
    case format_t::abc:
    case format_t::narrow_abc:
    {
        const type_t parameters[2] = {type, type};
        const instruction_t code[2] = {_instruction(opcode, 2, 0, 1, 0, named), _return(2)};
        _run(rows, row, parameters, 2, result, 3, {code, 2}, {});
        break;
    }
    case format_t::abc_count:
    case format_t::narrow_abc_count:
    {
        // Counts of a narrow and a wide type of each signedness, read as the row's `other`.
        const type_t counts[] = {type_t::int8, type_t::uint16, type_t::int64, type_t::uint64};
        for (type_t count : counts)
        {
            const type_t parameters[2] = {type, count};
            const instruction_t code[2] = {_instruction(opcode, 2, 0, 1, 0, named), _return(2)};
            _run(rows, row, parameters, 2, result, 3, {code, 2}, {});
        }
        break;
    }
    case format_t::abcd:
    {
        const type_t parameters[3] = {type, type, type};
        const instruction_t code[2] = {_instruction(opcode, 3, 0, 1, 2, 0), _return(3)};
        _run(rows, row, parameters, 3, result, 4, {code, 2}, {});
        break;
    }
    case format_t::ab:
    case format_t::narrow_ab:
    {
        const type_t parameters[1] = {type};
        const instruction_t code[2] = {_instruction(opcode, 1, 0, 0, 0, named), _return(1)};
        _run(rows, row, parameters, 1, result, 2, {code, 2}, {});
        break;
    }
    case format_t::ab_immediate:
    case format_t::narrow_ab_immediate:
    {
        // Each sample an immediate's bits extend to, 32 or a narrow row's 16, as an immediate of the type.
        uint64_t immediates[SAMPLES] = {};
        uint32_t count = sample_values(type, &rows->random, immediates);
        for (uint32_t index = 0; index < count; index++)
        {
            uint32_t word = narrow ? static_cast<uint16_t>(immediates[index]) | named : static_cast<uint32_t>(immediates[index]);
            if (narrow || (bytecode::extend(type, word) == immediates[index] && bytecode::takes_immediate(opcode, word)))
            {
                const type_t parameters[1] = {type};
                const instruction_t code[2] = {_instruction(opcode, 1, 0, 0, 0, word), _return(1)};
                _run(rows, row, parameters, 1, result, 2, {code, 2}, {});
            }
        }
        break;
    }
    default:
        break;
    }
}

// A branch row of operands `type`: 1 when it is taken, else 0, as an int32.
static void _branch_row(_rows_t *rows, const bytecode::opcode_info_t &info, opcode_t opcode, type_t type)
{
    const char *row = info.name.data;
    // The branch at 0, its words 2, to the load at 5: offsets 2, 4, 5 and 7 after it.
    const uint32_t taken = 3;
    switch (info.format)
    {
    case format_t::branch_registers:
    case format_t::branch_registers_unless:
    {
        const type_t parameters[2] = {type, type};
        const instruction_t code[5] = {_instruction(opcode, 0, 1, 0, 0, taken), _load(2, type_t::int32, 0), _return(2), _load(2, type_t::int32, 1), _return(2)};
        _run(rows, row, parameters, 2, type_t::int32, 3, {code, 5}, {});
        break;
    }
    case format_t::branch_bool:
    case format_t::branch_bool_unless:
    {
        const type_t parameters[1] = {type};
        const instruction_t code[5] = {_instruction(opcode, 0, 0, 0, 0, taken), _load(1, type_t::int32, 0), _return(1), _load(1, type_t::int32, 1), _return(1)};
        _run(rows, row, parameters, 1, type_t::int32, 2, {code, 5}, {});
        break;
    }
    case format_t::branch_short:
    {
        // Each sample the 16 bits extend to, as the row's operands extend them.
        bool is_signed = info.operands == type_class_t::signed_integer;
        uint64_t immediates[SAMPLES] = {};
        uint32_t count = sample_values(type, &rows->random, immediates);
        for (uint32_t index = 0; index < count; index++)
        {
            uint16_t bits = static_cast<uint16_t>(immediates[index]);
            uint64_t extended = is_signed ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits))) : bits;
            if (extended != immediates[index])
            {
                continue;
            }
            const type_t parameters[1] = {type};
            const instruction_t code[5] = {_instruction(opcode, 0, static_cast<uint8_t>(bits), static_cast<uint8_t>(bits >> 8), 0, taken), _load(1, type_t::int32, 0), _return(1), _load(1, type_t::int32, 1), _return(1)};
            _run(rows, row, parameters, 1, type_t::int32, 2, {code, 5}, {});
        }
        break;
    }
    default:
        break;
    }
}

// A loop's round (plans/008-speed 01 C1), its `step` at 5: 1 when it goes back, else 0; and again its counter, one
// more either way, which the row's own compare read. By its short form, each sample that 16 bits hold; by the other,
// also with one register for both, whose end is then the counter written, so no round goes back (AQ805).
static void _round_row(_rows_t *rows, const bytecode::opcode_info_t &info, opcode_t opcode)
{
    const char *row = info.name.data;
    const uint32_t step = 3;
    const type_t parameters[2] = {type_t::int32, type_t::int32};
    uint64_t ends[SAMPLES] = {};
    const bool is_short = info.format == format_t::round_short;
    const uint32_t count = is_short ? sample_values(type_t::int32, &rows->random, ends) : 1;
    const uint8_t frame = is_short ? 2 : 3;
    for (uint32_t index = 0; index < count; index++)
    {
        const uint16_t bits = static_cast<uint16_t>(ends[index]);
        if (is_short && static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits))) != ends[index])
        {
            continue;
        }
        const uint8_t to = static_cast<uint8_t>(frame - 1);
        const instruction_t round = is_short ? _instruction(opcode, 0, static_cast<uint8_t>(bits), static_cast<uint8_t>(bits >> 8), 0, step) : _instruction(opcode, 0, 1, 0, 0, step);
        const instruction_t way[6] = {round, _load(to, type_t::int32, 0), _return(to), _instruction(opcode_t::step, 0, 0, 0, 0, 0), _load(to, type_t::int32, 1), _return(to)};
        const instruction_t counter[6] = {round, _load(to, type_t::int32, 0), _return(0), _instruction(opcode_t::step, 0, 0, 0, 0, 0), _load(to, type_t::int32, 1), _return(0)};
        _run(rows, row, parameters, is_short ? 1 : 2, type_t::int32, frame, {way, 6}, {});
        _run(rows, row, parameters, is_short ? 1 : 2, type_t::int32, frame, {counter, 6}, {});
        if (!is_short)
        {
            const instruction_t alone[6] = {_instruction(opcode, 0, 0, 0, 0, step), _load(to, type_t::int32, 0), _return(to), _instruction(opcode_t::step, 0, 0, 0, 0, 0), _load(to, type_t::int32, 1), _return(to)};
            _run(rows, row, parameters, 2, type_t::int32, frame, {alone, 6}, {});
        }
    }
}

// A load of `type`: each sample, as an immediate when its 32 bits extend to it, and as the pool's second constant
// under another sample, so a load that reads the wrong entry returns the other.
static void _load_row(_rows_t *rows, const bytecode::opcode_info_t &info, opcode_t opcode, type_t type)
{
    uint64_t values[SAMPLES] = {};
    uint32_t count = sample_values(type, &rows->random, values);
    for (uint32_t index = 0; index < count; index++)
    {
        uint32_t word = static_cast<uint32_t>(values[index]);
        if (info.format == format_t::a_type_immediate && bytecode::extend(type, word) == values[index])
        {
            const instruction_t code[2] = {_instruction(opcode, 0, static_cast<uint8_t>(type), 0, 0, word), _return(0)};
            _run(rows, info.name.data, nullptr, 0, type, 1, {code, 2}, {});
        }
        else if (info.format == format_t::a_type_constant)
        {
            // The pool interns constants by their bits, so the one below is the next sample of other bits; with none,
            // the sample is the pool's one constant.
            uint32_t other = (index + 1) % count;
            while (other != index && values[other] == values[index])
            {
                other = (other + 1) % count;
            }
            const uint64_t pool[2] = {values[other], values[index]};
            const bool alone = other == index;
            const instruction_t code[2] = {_instruction(opcode, 0, static_cast<uint8_t>(type), 0, 0, alone ? 0 : 1), _return(0)};
            _run(rows, info.name.data, nullptr, 0, type, 1, {code, 2}, {alone ? pool + 1 : pool, alone ? 1u : 2u});
        }
    }
}

void every_row_runs_as_the_evaluator_runs_it(test::context_t *context)
{
    _rows_t rows = {.context = context, .random = {.state = test::seed(context)}, .vm = {}, .compile_time = {}, .counter = vm::run_counter(UINT64_MAX, compile_time::TEST_STEPS), .programs = 0, .runs = 0, .failures = 0, .alike = true};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = LIMITS.recursion_limit, .step_budget = LIMITS.step_budget, .register_capacity = 0, .relocate_at_every_call = false}, &rows.vm));
    // Its work is held to the tests' step limit, since a row's fixed charge alone may pass the evaluator's budget
    // (remainder_float64's).
    PYCO_SCRIPT_REQUIRE(context, vm::charging::create({.allocator = context->allocator, .recursion_limit = LIMITS.recursion_limit, .step_budget = LIMITS.step_budget, .register_capacity = 0, .relocate_at_every_call = false}, &rows.compile_time));
    rows.compile_time.counter = &rows.counter;
    uint32_t value_rows = 0;
    for (uint32_t index = 0; index < bytecode::opcode_count() && rows.alike; index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        type_t types[bytecode::TYPE_COUNT] = {};
        uint32_t count = 0;
        switch (info.format)
        {
        case format_t::abc:
        case format_t::abc_count:
        case format_t::abcd:
        case format_t::ab:
        case format_t::ab_immediate:
        case format_t::narrow_abc:
        case format_t::narrow_abc_count:
        case format_t::narrow_ab:
        case format_t::narrow_ab_immediate:
            count = _types_in(info.operands, types);
            for (uint32_t type = 0; type < count; type++)
            {
                _value_row(&rows, info, opcode, types[type]);
            }
            value_rows++;
            break;
        case format_t::round_registers:
        case format_t::round_short:
            if (opcode != opcode_t::round_less_int32_counted) // whose loop has an inlined call: the API suite's programs
            {
                _round_row(&rows, info, opcode);
                value_rows++;
            }
            break;
        case format_t::branch_registers:
        case format_t::branch_registers_unless:
        case format_t::branch_short:
        case format_t::branch_bool:
        case format_t::branch_bool_unless:
            count = _types_in(info.operands, types);
            for (uint32_t type = 0; type < count; type++)
            {
                _branch_row(&rows, info, opcode, types[type]);
            }
            value_rows++;
            break;
        case format_t::a_type_immediate:
        case format_t::a_type_constant:
            for (uint32_t type = 0; type < bytecode::TYPE_COUNT; type++)
            {
                _load_row(&rows, info, opcode, static_cast<type_t>(type));
            }
            value_rows++;
            break;
        case format_t::math_call:
        case format_t::integer_division:
            _coded_rows(&rows, info, opcode);
            value_rows++;
            break;
        case format_t::jump:
        case format_t::switch_table:
        case format_t::call:
        // A host's function's needs one, which host_tests.cpp's programs give it (007-boundary 02).
        case format_t::host_call:
        // A function value's rows need a value's slot and a signature, which function_tests.cpp's programs build
        // (006/01 R1).
        case format_t::call_function:
        case format_t::function_make:
        case format_t::function_make_captures:
        // An interface value's rows need its slot, a method table and an interface's record, which
        // interface_tests.cpp's programs build (006/02).
        case format_t::member_call:
        case format_t::interface_make:
        case format_t::interface_make_scalar:
        case format_t::return_values:
        case format_t::step:
        case format_t::inlined: // api/inlined_tests.cpp's programs
        case format_t::trap:
        case format_t::extended:
            break;
        // The memory rows need a frame's slots, which their own case builds (plans/005-data 01-2), an array's rows
        // (06) the array program's.
        case format_t::frame_load:
        case format_t::frame_store:
        case format_t::through_load:
        case format_t::through_store:
        case format_t::address_of:
        case format_t::frame_release:
        case format_t::memory_copy:
        case format_t::memory_constant:
        case format_t::constant_address:
        case format_t::memory_zero:
        case format_t::memory_compare:
        case format_t::memory_field:
        case format_t::memory_case:
        // An enum's payload where it lies: case_tests.cpp's programs.
        case format_t::case_load:
        case format_t::case_at:
        case format_t::case_make:
        case format_t::string_pair:
        case format_t::string_join:
        case format_t::string_compare:
        case format_t::string_measure:
        case format_t::string_at:
        case format_t::string_slice:
        case format_t::string_call:
        case format_t::trap_message:
        case format_t::round_array: // memory_tests.cpp's own program
        case format_t::array_measure:
        case format_t::array_at:
        case format_t::array_put:
        case format_t::array_push:
        case format_t::array_pop:
        case format_t::array_slice:
        case format_t::array_record_at:
        case format_t::element_at:
        case format_t::optional_at:
        case format_t::array_record_put:
        case format_t::array_record_push:
        case format_t::array_record_pop:
        case format_t::array_split:
        case format_t::fixed_at:
        case format_t::fixed_put:
        case format_t::fixed_record_at:
        case format_t::fixed_record_put:
        case format_t::fixed_fill:
        case format_t::fixed_record_fill:
        case format_t::fixed_slice:
        case format_t::array_call:
        case format_t::array_insert:
        case format_t::array_reserve:
        case format_t::fixed_method:
        case format_t::whole_method:
        case format_t::map_at:
        case format_t::map_method:
        case format_t::vector: // memory rows, run by the vector programs (005/08)
            break;
        }
    }
    vm::destroy(&rows.vm);
    vm::charging::destroy(&rows.compile_time);
    PYCO_SCRIPT_CHECK(context, rows.alike);
    printf("%u rows of %u, in %u programs, %llu runs alike on both objects\n", value_rows, bytecode::opcode_count(), rows.programs, static_cast<unsigned long long>(rows.runs));
}

bool step_costs_asked = false;

void keep_step_cost(step_cost_t *cost, double nanoseconds, const char *what)
{
    if (nanoseconds > cost->nanoseconds)
    {
        *cost = {.nanoseconds = nanoseconds, .what = what};
    }
}

void step_costs_are_measured_when_asked(test::context_t *context)
{
    // `--step-costs` (10-3-2): each engine's worst cost of a step on this build, an informative figure, not the block
    // target's hang bound's source (tests/spec/cases.h). A row that computes a value, loads one or branches is timed as
    // a whole run of its one-instruction program, so its figure is a run's setup and return as much as a step; the
    // control rows (jump, the table's jump, call, return, step and trap) per step over the limit cases' loops and
    // calls, and the widest windows and frames, whose one-step runs are a run's setup, under the block target's limits
    // (calls_and_steps_cost). Printed, never asserted; without the option nothing is measured.
    if (!step_costs_asked)
    {
        printf("pyco-script-vm-tests: step costs: not asked (--step-costs)\n");
        return;
    }
    step_costs_t costs = {};
    _costs = &costs;
    every_row_runs_as_the_evaluator_runs_it(context);
    _costs = nullptr;
    step_costs_t rows = costs;
    calls_and_steps_cost(context, &costs);
    printf("pyco-script-vm-tests: step costs, the rows' whole runs: the evaluator's most %.0f ns (%s), the VM's %.0f ns (%s)\n", rows.evaluator.nanoseconds, rows.evaluator.what, rows.vm.nanoseconds, rows.vm.what);
    printf("pyco-script-vm-tests: step costs, a step of each engine at most: the evaluator %.0f ns (%s), the VM %.0f ns (%s)\n", costs.evaluator.nanoseconds, costs.evaluator.what, costs.vm.nanoseconds, costs.vm.what);
}
