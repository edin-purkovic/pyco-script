// tests/bytecode/table_tests.cpp - the opcode table (plans/003 07 R1, R3): each row's trap kinds against core's
// evaluator, the table against the IR's, operation by operation and type by type, and the two pages. Over operands at
// each type's edges and at random:
// - every kind a row gives is one the evaluator reports for some operands of its types, and the evaluator reports no
//   other (G3's rule, as 06's table case holds the IR's);
// - every operation the IR holds, of every type it takes, is one row's, which computes what core does with the IR's
//   kinds, bit for bit and trap for trap, or a conversion whose canonical bits are the same for every value of its
//   source, which is free; so the free set is derived, never listed, and no row is orphaned. Its trap kinds, over its
//   types, are the IR row's;
// - every row whose result is its class's writes, on operands of each set its class holds, a result in the set the
//   verifier's transfer gives it (plans/003 08 R25).

#include "cases.h"
#include "pairs.h"

#include <stdio.h>

using namespace pyco_script;
using bytecode::format_t;
using bytecode::type_class_t;
using bytecode::type_t;

// The concrete types of a class, in order.
static uint32_t _types_of(type_class_t type_class, type_t *types)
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

static bool _value_form(format_t format)
{
    return format == format_t::abc || format == format_t::abc_count || format == format_t::abcd || format == format_t::ab || (bytecode::is_narrow(format) && format != format_t::narrow_ab_immediate);
}

// ---- traps against the evaluator ------------------------------------------------------------------------------------

struct _trap_check_t
{
    test::random_t random;
    uint32_t reported; // every TRAP_* bit the evaluator reported for the row
    bool foreign;      // it reported one the row does not give
    uint32_t evaluations;
};

// `type` is the operands', which a narrow row names itself (plans/008-speed 01 L1), its count's bits an int64's.
static void _evaluate(_trap_check_t *check, const bytecode::opcode_info_t &info, type_t type, const uint64_t *operands, uint32_t count)
{
    uint64_t result = 0;
    bool narrow = bytecode::is_narrow(info.format);
    core::scalar_kind_t kind = narrow ? static_cast<core::scalar_kind_t>(type) : info.kind;
    core::scalar_kind_t other = narrow ? (info.format == format_t::narrow_abc_count ? core::scalar_kind_t::int64 : kind) : info.other;
    core::scalar_trap_t trap = core::evaluate(info.evaluation, kind, other, {.data = operands, .count = count}, &result);
    check->evaluations++;
    if (trap != core::scalar_trap_t::none)
    {
        uint32_t bit = bytecode::trap_bit(bytecode::trap_of(trap));
        check->reported |= bit;
        check->foreign = check->foreign || (info.traps & bit) == 0;
    }
}

// Every operand of each type the row takes, as its format reads them: a value and a count of every integer type, three
// of one type, an immediate canonical for the row's type, or a short one as its class extends it.
static void _check_row(_trap_check_t *check, bytecode::opcode_t opcode)
{
    const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
    type_t types[bytecode::TYPE_COUNT] = {};
    uint32_t type_count = _types_of(info.operands, types);
    uint64_t first[SAMPLES] = {};
    uint64_t second[SAMPLES] = {};
    for (uint32_t type_index = 0; type_index < type_count; type_index++)
    {
        uint32_t count = sample_values(types[type_index], &check->random, first);
        switch (info.format)
        {
        case format_t::ab:
        case format_t::narrow_ab:
            for (uint32_t index = 0; index < count; index++)
            {
                _evaluate(check, info, types[type_index], first + index, 1);
            }
            break;
        case format_t::abc:
        case format_t::abcd:
        case format_t::ab_immediate:
        case format_t::narrow_abc:
        case format_t::narrow_ab_immediate:
        case format_t::branch_registers:
        case format_t::branch_registers_unless:
            for (uint32_t left = 0; left < count; left++)
            {
                for (uint32_t right = 0; right < count; right++)
                {
                    if (!bytecode::takes_immediate(opcode, static_cast<uint32_t>(first[right])))
                    {
                        continue;
                    }
                    const uint64_t operands[3] = {first[left], first[right], first[right]};
                    _evaluate(check, info, types[type_index], operands, info.format == format_t::abcd ? 3 : 2);
                }
            }
            break;
        case format_t::abc_count:
        case format_t::narrow_abc_count:
            for (uint32_t count_index = static_cast<uint32_t>(type_t::int8); count_index <= static_cast<uint32_t>(type_t::uint64); count_index++)
            {
                uint32_t counts = sample_values(static_cast<type_t>(count_index), &check->random, second);
                for (uint32_t value = 0; value < count; value++)
                {
                    for (uint32_t shifted = 0; shifted < counts; shifted++)
                    {
                        const uint64_t operands[2] = {first[value], second[shifted]};
                        _evaluate(check, info, types[type_index], operands, 2);
                    }
                }
            }
            break;
        case format_t::branch_short:
        {
            const uint16_t shorts[] = {0, 1, 2, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0xFFFE};
            for (uint32_t value = 0; value < count; value++)
            {
                for (uint16_t bits : shorts)
                {
                    bytecode::instruction_t instruction = {.opcode = opcode, .a = 0, .b = static_cast<uint8_t>(bits), .c = static_cast<uint8_t>(bits >> 8), .d = 0, .word = 0};
                    const uint64_t operands[2] = {first[value], bytecode::short_immediate(instruction)};
                    _evaluate(check, info, types[type_index], operands, 2);
                }
            }
            break;
        }
        default:
            break;
        }
    }
}

void the_table_traps_as_the_evaluator_does(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        if (!info.evaluated)
        {
            // Only a step, a call, `trap` and `trap_message`, a string's rows and an array's raise a trap no evaluator
            // computes: the limits', `assert`'s and `must`'s, a string's `out_of_memory` and 10's two (005/05), and an
            // array's bounds, `array_empty` and `empty_separator` (06), a fixed array's bounds (06 R2), and `==`'s and
            // `!=`'s budget at each pair of array elements (R33), each only theirs; and the methods' (005/06-2c): the
            // budget of `contains`, `index_of` and `sort` (R33), and `reserve`'s `negative_count`; an element's
            // reference's bounds and a `_mutable` one's `out_of_memory` (R4); and 22's functions by `string_call`,
            // `repeat`'s `negative_count` and a padding's fill's `conversion_out_of_range` (005-data 10 R5).
            // An optional's value by reference raises `must`'s own, `none_unwrapped` (006/05, AQ626).
            // A call through a function value raises a call's (006/01 R1); `sort_by`'s fixed row a sort's and its keys'
            // length's.
            bool control = opcode == bytecode::opcode_t::step || opcode == bytecode::opcode_t::call_inlined || opcode == bytecode::opcode_t::call || opcode == bytecode::opcode_t::call_function || opcode == bytecode::opcode_t::member_call ||
                           opcode == bytecode::opcode_t::member_call_mutable || opcode == bytecode::opcode_t::host_call || opcode == bytecode::opcode_t::trap || opcode == bytecode::opcode_t::trap_message ||
                           (info.format == format_t::optional_at && info.traps == bytecode::TRAP_NONE_UNWRAPPED) ||
                           ((opcode == bytecode::opcode_t::equal_records || opcode == bytecode::opcode_t::not_equal_records) && info.traps == bytecode::TRAP_BUDGET_EXHAUSTED);
            uint32_t strings = bytecode::TRAP_OUT_OF_MEMORY | bytecode::TRAP_INDEX_OUT_OF_BOUNDS | bytecode::TRAP_STRING_BOUNDARY | bytecode::TRAP_ARRAY_EMPTY | bytecode::TRAP_EMPTY_SEPARATOR;
            bool array = (info.format >= format_t::array_measure && info.format <= format_t::fixed_slice) || info.format == format_t::element_at;
            bool searches = opcode == bytecode::opcode_t::array_call || opcode == bytecode::opcode_t::fixed_contains || opcode == bytecode::opcode_t::fixed_index_of || opcode == bytecode::opcode_t::fixed_sort ||
                            opcode == bytecode::opcode_t::fixed_sort_by;
            bool reserves = info.format == format_t::array_reserve;
            bool called = opcode == bytecode::opcode_t::string_call;
            uint32_t allowed = strings | (searches ? bytecode::TRAP_BUDGET_EXHAUSTED : 0u) | (reserves || called ? bytecode::TRAP_NEGATIVE_COUNT : 0u) | (called ? bytecode::TRAP_CONVERSION_OUT_OF_RANGE : 0u);
            bool string = (info.operands == bytecode::type_class_t::address || array) && (info.traps & ~allowed) == 0;
            // A vector's row raises its components' traps by core's routine (005/08 R10): an int vector's overflow and
            // division by zero, `vector_to_ivector`'s range, a float vector's none.
            bool integer_vector = info.format == format_t::vector && opcode != bytecode::opcode_t::vector_to_ivector && (info.traps & ~(bytecode::TRAP_INTEGER_OVERFLOW | bytecode::TRAP_DIVISION_BY_ZERO)) == 0 &&
                                  (info.traps == 0 || info.name.data[0] == 'i');
            bool converted = opcode == bytecode::opcode_t::vector_to_ivector && info.traps == bytecode::TRAP_CONVERSION_OUT_OF_RANGE;
            // 21's integer divisions by their code (005/09 R17): core's evaluator of each, the union of its traps.
            bool divided = opcode == bytecode::opcode_t::integer_division && info.traps == (bytecode::TRAP_INTEGER_OVERFLOW | bytecode::TRAP_DIVISION_BY_ZERO);
            // An interface value's make from a scalar allocates its block (006/02 R2), its one trap.
            bool made = opcode == bytecode::opcode_t::interface_make_scalar && info.traps == bytecode::TRAP_OUT_OF_MEMORY;
            // A sum over a whole array overflows as its additions do (008/06 V7); a fill makes its array its own.
            const bool summed = (opcode == bytecode::opcode_t::whole_sum || opcode == bytecode::opcode_t::whole_sum_record) && info.traps == bytecode::TRAP_INTEGER_OVERFLOW;
            const bool filled = (opcode == bytecode::opcode_t::whole_fill || opcode == bytecode::opcode_t::whole_fill_record) && info.traps == bytecode::TRAP_OUT_OF_MEMORY;
            PYCO_SCRIPT_CHECK(context, control || string || integer_vector || converted || divided || made || summed || filled || info.traps == 0);
            continue;
        }
        _trap_check_t check = {.random = random, .reported = 0, .foreign = false, .evaluations = 0};
        _check_row(&check, opcode);
        random = check.random;
        bool held = check.evaluations > 0 && !check.foreign && check.reported == info.traps;
        if (!held)
        {
            printf("%.*s: its row gives traps 0x%x, and the evaluator reported 0x%x over %u evaluations\n", static_cast<int>(info.name.length), info.name.data, info.traps, check.reported, check.evaluations);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
}

// ---- the table against the IR's -------------------------------------------------------------------------------------

struct _agreement_t
{
    bool chosen[1024];
    uint32_t traps[256]; // by the IR's opcode, its pairs' rows' trap kinds
    uint32_t pairs;
    uint32_t free;
    bool held;
    bool started;
    ir::opcode_t opcode;                // the operation whose pairs are being visited
    core::string_builder_t *free_pairs; // its free conversions, as `source->target`, for its line
};

// Each conversion's free pairs, derived, on a line of its own for the note and the audit to read.
static void _print_free_pairs(_agreement_t *agreement)
{
    if (agreement->started && agreement->free_pairs->bytes.count > 0)
    {
        const ir::operation_info_t &info = ir::operation_info(agreement->opcode);
        printf("pyco-script-bytecode-tests: free %.*s:%.*s\n", static_cast<int>(info.name.length), info.name.data, static_cast<int>(agreement->free_pairs->bytes.count), agreement->free_pairs->bytes.data);
        core::clear(agreement->free_pairs);
    }
}

// The pair's one row, or that it is free: printed when neither, or when several rows compute it.
static void _agree(void *user_data, const ir_pair_t &pair)
{
    _agreement_t *agreement = static_cast<_agreement_t *>(user_data);
    if (!agreement->started || pair.opcode != agreement->opcode)
    {
        _print_free_pairs(agreement);
        agreement->started = true;
        agreement->opcode = pair.opcode;
    }
    agreement->pairs++;
    core::string_view_t operand = bytecode::type_name(static_cast<type_t>(static_cast<uint32_t>(ir::scalar_kind(pair.operand))));
    core::string_view_t result = bytecode::type_name(static_cast<type_t>(static_cast<uint32_t>(ir::scalar_kind(pair.result))));
    if (pair.free)
    {
        agreement->free++;
        core::string_builder_t *out = agreement->free_pairs;
        agreement->held = agreement->held && core::append_byte(out, ' ') && core::append(out, operand) && core::append(out, core::text("->")) && core::append(out, result);
        return;
    }
    if (pair.rows != 1)
    {
        printf("%.*s of %.*s to %.*s: %u rows compute it\n", static_cast<int>(pair.operation->name.length), pair.operation->name.data, static_cast<int>(operand.length), operand.data, static_cast<int>(result.length), result.data, pair.rows);
        agreement->held = false;
        return;
    }
    agreement->chosen[static_cast<uint32_t>(pair.row)] = true;
    // A division's by its code (005/09 R17), any other row's by the table.
    bool division = pair.row == bytecode::opcode_t::integer_division;
    uint32_t function = static_cast<uint32_t>(pair.opcode) - static_cast<uint32_t>(ir::opcode_t::div_floor);
    agreement->traps[static_cast<uint32_t>(pair.opcode)] |= division ? bytecode::division_traps(function) : bytecode::opcode_info(pair.row).traps;
}

void the_table_agrees_with_the_irs(test::context_t *context)
{
    static _agreement_t agreement = {};
    core::string_builder_t free_pairs = {.bytes = {.allocator = context->allocator}};
    agreement = {.chosen = {}, .traps = {}, .pairs = 0, .free = 0, .held = true, .started = false, .opcode = {}, .free_pairs = &free_pairs};
    PYCO_SCRIPT_REQUIRE(context, bytecode::opcode_count() <= PYCO_SCRIPT_COUNT_OF(agreement.chosen) && ir::opcode_count() <= PYCO_SCRIPT_COUNT_OF(agreement.traps));
    test::random_t random = {.state = test::seed(context)};
    visit_ir_pairs(&random, _agree, &agreement);
    _print_free_pairs(&agreement);
    // Each operation's trap kinds, over its types, are its rows'.
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        const ir::operation_info_t &info = ir::operation_info(static_cast<ir::opcode_t>(index));
        if (info.evaluated && agreement.traps[index] != info.traps)
        {
            printf("%.*s: the IR's row gives traps 0x%x, and its opcodes 0x%x\n", static_cast<int>(info.name.length), info.name.data, info.traps, agreement.traps[index]);
            agreement.held = false;
        }
    }
    // Every value row computes some pair of the IR's.
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        const bytecode::opcode_info_t &info = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index));
        if (info.evaluated && _value_form(info.format) && !agreement.chosen[index])
        {
            printf("%.*s computes no operation of the IR's\n", static_cast<int>(info.name.length), info.name.data);
            agreement.held = false;
        }
    }
    printf("%s: %u pairs of the IR's operations and types, %u of them free conversions\n", "pyco-script-bytecode-tests", agreement.pairs, agreement.free);
    core::destroy(&free_pairs);
    PYCO_SCRIPT_CHECK(context, agreement.held);
}

// ---- the pages ------------------------------------------------------------------------------------------------------

void the_pages_hold_their_rows(test::context_t *context)
{
    // Each row has a code on its page, the next in the table's order, and the page gives the row back; `extended` is
    // primary, and every extended row is of a format the extended encoding has (R3): ab, abc, abc_count, a memory row's
    // (plans/005-data 01 R17, 03 R9), a string row's (05), an array's record row or split (06), a method's (06-2c), a
    // program constant's reference (06 R41), a vector's (005/08 R19), a function value's make (006/01 R1), an
    // interface value's (006/02 R2), or a row's of 8 and 16 bits (008/01 L1).
    uint32_t counts[2] = {};
    bool held = true;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        uint32_t page = static_cast<uint32_t>(info.page);
        bytecode::opcode_t found = bytecode::opcode_t::extended;
        held = held && info.code == counts[page] && bytecode::opcode_at(info.page, info.code, &found) && found == opcode;
        counts[page]++;
        held = held && (info.page == bytecode::page_t::primary || info.format == format_t::ab || info.format == format_t::abc || info.format == format_t::abc_count || info.format == format_t::memory_copy ||
                        info.format == format_t::memory_constant || info.format == format_t::memory_zero || info.format == format_t::memory_compare || info.format == format_t::memory_field ||
                        info.format == format_t::memory_case || info.format == format_t::string_pair || info.format == format_t::string_join || info.format == format_t::string_compare ||
                        info.format == format_t::string_measure || info.format == format_t::string_at || info.format == format_t::string_slice ||
                        info.format == format_t::string_call || info.format == format_t::trap_message || info.format == format_t::array_record_at || info.format == format_t::array_record_put ||
                        info.format == format_t::array_record_push || info.format == format_t::array_record_pop || info.format == format_t::array_split || info.format == format_t::fixed_record_at ||
                        info.format == format_t::fixed_record_put || info.format == format_t::fixed_fill || info.format == format_t::fixed_record_fill || info.format == format_t::array_call ||
                        info.format == format_t::array_insert || info.format == format_t::array_reserve || info.format == format_t::fixed_method || info.format == format_t::whole_method ||
                        info.format == format_t::constant_address || info.format == format_t::element_at || info.format == format_t::optional_at || info.format == format_t::map_method ||
                        info.format == format_t::vector || info.format == format_t::math_call || info.format == format_t::integer_division || info.format == format_t::function_make ||
                        info.format == format_t::function_make_captures || info.format == format_t::interface_make || info.format == format_t::interface_make_scalar || bytecode::is_narrow(info.format));
    }
    PYCO_SCRIPT_CHECK(context, held);
    PYCO_SCRIPT_CHECK(context, counts[0] == bytecode::page_count(bytecode::page_t::primary) && counts[1] == bytecode::page_count(bytecode::page_t::extended));
    PYCO_SCRIPT_CHECK(context, bytecode::opcode_info(bytecode::opcode_t::extended).page == bytecode::page_t::primary);
    bytecode::opcode_t none = bytecode::opcode_t::extended;
    PYCO_SCRIPT_CHECK(context, counts[0] == 256 || !bytecode::opcode_at(bytecode::page_t::primary, static_cast<uint8_t>(counts[0]), &none));
    PYCO_SCRIPT_CHECK(context, counts[1] == 256 || !bytecode::opcode_at(bytecode::page_t::extended, static_cast<uint8_t>(counts[1]), &none));
    // The counts, for the note to record, with the primary codes left for M4.
    printf("pyco-script-bytecode-tests: %u opcodes: %u primary, %u of 256 codes left; %u extended\n", bytecode::opcode_count(), counts[0], 256 - counts[0], counts[1]);
}

void types_and_traps_are_the_irs(test::context_t *context)
{
    // The traps by name and in order, and the types in core's order with their spellings (03).
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::TRAP_COUNT, ir::TRAP_COUNT);
    for (uint32_t index = 0; index < bytecode::TRAP_COUNT; index++)
    {
        PYCO_SCRIPT_CHECK(context, core::equal(bytecode::trap_name(static_cast<bytecode::trap_t>(index)), ir::trap_name(static_cast<ir::trap_t>(index))));
        PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::trap_bit(static_cast<bytecode::trap_t>(index)), ir::trap_bit(static_cast<ir::trap_t>(index)));
    }
    // The operations that raise a trap no evaluator computes, which codegen lowers each to the row of its name, raise
    // the same kinds in both tables (G3): a step the budget's, a call the depth's and the room's too, `trap` assert's,
    // and a host's function's its three ends (007-boundary 02).
    const ir::opcode_t controls[] = {ir::opcode_t::step, ir::opcode_t::call_inlined, ir::opcode_t::call, ir::opcode_t::trap, ir::opcode_t::host_call};
    const bytecode::opcode_t rows[] = {bytecode::opcode_t::step, bytecode::opcode_t::call_inlined, bytecode::opcode_t::call, bytecode::opcode_t::trap, bytecode::opcode_t::host_call};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(controls); index++)
    {
        PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::opcode_info(rows[index]).traps, ir::operation_info(controls[index]).traps);
    }
    for (uint32_t index = ir::TYPE_BOOL._value; index < ir::TYPE_COUNT; index++)
    {
        ir::type_t type = {index};
        PYCO_SCRIPT_CHECK(context, core::equal(bytecode::type_name(static_cast<type_t>(static_cast<uint32_t>(ir::scalar_kind(type)))), ir::type_name(type)));
    }
    // Canonical bits as the IR's constants hold them, and an immediate's extension.
    PYCO_SCRIPT_CHECK(context, bytecode::is_canonical(type_t::int8, UINT64_MAX) && !bytecode::is_canonical(type_t::int8, 0xFF) && bytecode::is_canonical(type_t::uint8, 0xFF) && !bytecode::is_canonical(type_t::uint8, UINT64_MAX));
    PYCO_SCRIPT_CHECK(context, bytecode::is_canonical(type_t::boolean, 1) && !bytecode::is_canonical(type_t::boolean, 2) && !bytecode::is_canonical(type_t::float32, 1ull << 32) && bytecode::is_canonical(type_t::float64, UINT64_MAX));
    PYCO_SCRIPT_CHECK(context, bytecode::extend(type_t::int32, 0xFFFFFFFF) == UINT64_MAX && bytecode::extend(type_t::uint32, 0xFFFFFFFF) == 0xFFFFFFFF && bytecode::extend(type_t::float32, 0x80000000) == 0x80000000);
}

// The first type of a class: the one of a row whose immediate it extends.
static type_t _first_of(bytecode::type_class_t type_class)
{
    uint32_t type = 0;
    while (type + 1 < bytecode::TYPE_COUNT && !bytecode::in_class(type_class, static_cast<type_t>(type)))
    {
        type++;
    }
    return static_cast<type_t>(type);
}

// Samples of a set's values: those of the type whose canonical bits it is, the first of type_t's order with that set,
// or, of the ninth, a uint32's without their highest bit, 0 and the largest int among them.
static uint32_t _samples_of(bytecode::type_set_t set, test::random_t *random, uint64_t *values)
{
    const bool natural = set == bytecode::type_set_t::natural;
    type_t type = natural ? type_t::uint32 : type_t::int64;
    for (uint32_t index = bytecode::TYPE_COUNT; index > 0 && !natural; index--)
    {
        type = bytecode::type_set(static_cast<type_t>(index - 1)) == set ? static_cast<type_t>(index - 1) : type;
    }
    const uint32_t count = sample_values(type, random, values);
    for (uint32_t index = 0; index < count && natural; index++)
    {
        values[index] &= INT32_MAX;
    }
    return count;
}

void class_rows_are_closed_on_their_sets(test::context_t *context)
{
    // R25: each evaluated row writes a result in the set that the verifier's transfer gives it from its operands' sets,
    // so the transfer is sound for the table as it stands: a class row's lift, and what makes a row of one type give a
    // value of `natural` (plans/008-speed 04 U13). Its first two operands are of each two sets that its class holds, a
    // third of the first's, and an immediate each sample that the row takes; each set's values its type's samples, as
    // G3's case takes them, at most 16 of each where there are two operands or more.
    test::random_t random = {.state = test::seed(context)};
    uint32_t rows = 0;
    uint32_t pairs = 0;
    uint32_t naturals = 0;
    uint64_t evaluations = 0;
    for (uint32_t code = 0; code < bytecode::opcode_count(); code++)
    {
        const bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(code);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        const bool immediate = info.format == format_t::ab_immediate;
        const uint32_t count = info.format == format_t::abcd ? 3 : info.format == format_t::abc || immediate ? 2 : info.format == format_t::ab ? 1 : 0;
        const bool moves = opcode == bytecode::opcode_t::move;
        if (count == 0 || (!info.evaluated && !moves))
        {
            // Not sampled here: a row that joins its operands' sets and is no such one is a round, which the
            // evaluator holds, or gives a reference, which the verifier's cases do (005/01 R22a, 06 R4, 006/05, 008/02
            // S15).
            const bool held = info.format == format_t::memory_field || info.format == format_t::element_at || info.format == format_t::optional_at || info.format == format_t::case_at || info.format == format_t::round_registers ||
                              info.format == format_t::round_short || info.format == format_t::round_array || info.format == format_t::abc_count;
            if (!held && bytecode::joined_reads({.opcode = opcode, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}) != 0)
            {
                printf("%.*s: a row of a format the case does not sample\n", static_cast<int>(info.name.length), info.name.data);
                PYCO_SCRIPT_CHECK(context, held);
            }
            continue;
        }
        rows++;
        for (uint32_t pair = 0; pair < bytecode::TYPE_SET_COUNT * bytecode::TYPE_SET_COUNT; pair++)
        {
            const bytecode::type_set_t operands[3] = {static_cast<bytecode::type_set_t>(pair % bytecode::TYPE_SET_COUNT), static_cast<bytecode::type_set_t>(pair / bytecode::TYPE_SET_COUNT), static_cast<bytecode::type_set_t>(pair % bytecode::TYPE_SET_COUNT)};
            const bool second = count > 1 && !immediate;
            if (!bytecode::set_in_class(info.operands, operands[0]) || (second && !bytecode::set_in_class(info.operands, operands[1])) || (!second && operands[1] != bytecode::type_set_t::all))
            {
                continue; // an immediate's row, and one of one operand, once for each set of that
            }
            pairs++;
            uint64_t firsts[SAMPLES] = {};
            uint64_t seconds[SAMPLES] = {};
            uint32_t first_count = _samples_of(operands[0], &random, firsts);
            uint32_t second_count = second ? _samples_of(operands[1], &random, seconds) : immediate ? _samples_of(bytecode::type_set_t::int32, &random, seconds) : 1;
            first_count = count > 1 && first_count > 16 ? 16 : first_count;
            second_count = second_count > 16 ? 16 : second_count;
            bool closed = true;
            for (uint32_t tuple = 0; tuple < first_count * second_count && closed; tuple++)
            {
                const uint32_t word = immediate ? static_cast<uint32_t>(seconds[tuple / first_count]) : 0;
                const bool shifts = opcode == bytecode::opcode_t::shift_right_immediate_uint32;
                const bytecode::instruction_t instruction = {.opcode = opcode, .a = 0, .b = 0, .c = 0, .d = 0, .word = shifts ? word % 32 : word};
                if (immediate && !bytecode::takes_immediate(opcode, instruction.word))
                {
                    continue;
                }
                bytecode::type_set_t written = bytecode::type_set_t::all;
                closed = bytecode::result_set(instruction, operands, bytecode::joined_reads(instruction), &written);
                const uint64_t read[3] = {firsts[tuple % first_count], !immediate ? seconds[tuple / first_count] : shifts || opcode == bytecode::opcode_t::bit_and_immediate ? instruction.word : bytecode::extend(_first_of(info.operands), instruction.word), firsts[(tuple + 1) % first_count]};
                uint64_t result = read[0];
                if (closed && !moves && core::evaluate(info.evaluation, info.kind, info.other, {.data = read, .count = count}, &result) != core::scalar_trap_t::none)
                {
                    continue;
                }
                evaluations++;
                naturals += written == bytecode::type_set_t::natural ? 1 : 0;
                closed = closed && bytecode::in_set(written, result);
                if (!closed)
                {
                    printf("%.*s on sets %u and %u: 0x%llx, 0x%llx, 0x%llx gave 0x%llx, outside set %u\n", static_cast<int>(info.name.length), info.name.data, static_cast<uint32_t>(operands[0]), static_cast<uint32_t>(operands[1]),
                           static_cast<unsigned long long>(read[0]), static_cast<unsigned long long>(read[1]), static_cast<unsigned long long>(read[2]), static_cast<unsigned long long>(result), static_cast<uint32_t>(written));
                }
            }
            PYCO_SCRIPT_CHECK(context, closed);
        }
    }
    printf("pyco-script-bytecode-tests: rows closed: %u rows over %u pairs of their sets, %llu evaluations, %u of them natural\n", rows, pairs, static_cast<unsigned long long>(evaluations), naturals);
    PYCO_SCRIPT_CHECK(context, rows > 0 && naturals > 0);
}
