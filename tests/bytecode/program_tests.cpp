// tests/bytecode/program_tests.cpp - the program and its builder (plans/003 07 R6, R7, R8, R9): what a block holds read
// back as it was built, its names found by a binary search, the same input giving the same bytes, debug info changing
// no byte of the code, the encoding's limits at their numbers, and the builder under a refusal sweep.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

// An allocator over another that fills each block it gives with `fill`, so a byte the builder leaves as allocated
// differs from one built over another allocator.
struct _filling_t
{
    const allocator_t *parent;
    uint8_t fill;
};

static void *_filling_allocate(void *user_data, size_t size, size_t alignment)
{
    const _filling_t *filling = static_cast<const _filling_t *>(user_data);
    void *block = core::allocate(filling->parent, size, alignment);
    if (block)
    {
        memset(block, filling->fill, size);
    }
    return block;
}

static void _filling_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    core::free(static_cast<const _filling_t *>(user_data)->parent, pointer, size, alignment);
}

static const type_t INT32[] = {type_t::int32};
static const type_t INT32_INT32[] = {type_t::int32, type_t::int32};
static const type_t RESULTS[] = {type_t::int32, type_t::boolean};

// `twice`: r0 = r0 + r0, checked. `main`: a constant, a table and a call. `swap`: two parameters written back.
static const instruction_t TWICE[] = {
    {.opcode = opcode_t::add_int32, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t MAIN[] = {
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::load_constant, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::call, .a = 0, .b = 1, .c = 1, .d = 0, .word = 0},
    {.opcode = opcode_t::jump_table, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::boolean), .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::return_values, .a = 0, .b = 2, .c = 0, .d = 0, .word = 0},
};
static const instruction_t SWAP[] = {
    {.opcode = opcode_t::move, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0},
};
static const uint64_t MAIN_CONSTANTS[] = {21, 0xFFFFFFFFFFFFFFFFull};
// From the switch's end, at word 7: the load at 7, the constant's load at 1 and the call at 3; the default, the step at
// 0. So the return at 9 is reached only through the load of r1 at 7, and reads no register unset.
static const int32_t MAIN_TABLE[] = {0, -6, -4};

static const hand_function_t FUNCTIONS[] = {
    {.name = "twice", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TWICE, PYCO_SCRIPT_COUNT_OF(TWICE)}, .name_range = {{1}, {6}}},
    {.name = "main", .parameters = {}, .results = {RESULTS, 2}, .write_back_count = 0, .frame_size = 2, .constants = {MAIN_CONSTANTS, 2}, .table = {MAIN_TABLE, 3}, .table_low = 5, .table_default = -7, .code = {MAIN, PYCO_SCRIPT_COUNT_OF(MAIN)}, .name_range = {{7}, {11}}},
    {.name = "swap", .parameters = {INT32_INT32, 2}, .results = {INT32_INT32, 2}, .write_back_count = 2, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SWAP, PYCO_SCRIPT_COUNT_OF(SWAP)}, .name_range = {{12}, {16}}},
};

static bool _code_is(const bytecode::function_t &shown, const instruction_t *code, uint32_t count)
{
    uint32_t at = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        uint32_t words[2] = {};
        uint32_t length = bytecode::encode(code[index], words);
        if (at + length > shown.code.count || shown.code.data[at] != words[0] || (length == 2 && shown.code.data[at + 1] != words[1]))
        {
            return false;
        }
        at += length;
    }
    return at == shown.code.count;
}

void a_program_reads_as_it_was_built(test::context_t *context)
{
    _filling_t zeros = {.parent = context->allocator, .fill = 0};
    const allocator_t zeroed = {.allocate = _filling_allocate, .reallocate = nullptr, .free = _filling_free, .user_data = &zeros};
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(&zeroed, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), true, &program));
    PYCO_SCRIPT_REQUIRE(context, bytecode::function_count(&program) == 3);
    // Each function's signature, frame, code, constants and table, as given.
    const instruction_t *const codes[3] = {TWICE, MAIN, SWAP};
    for (uint32_t index = 0; index < 3; index++)
    {
        bytecode::function_t shown = bytecode::function(&program, index);
        const hand_function_t &hand = FUNCTIONS[index];
        bool held = core::equal(shown.name, core::text(hand.name)) && shown.parameters.count == hand.parameters.count && shown.results.count == hand.results.count &&
                    shown.write_back_count == hand.write_back_count && shown.frame_size == hand.frame_size && shown.constants.count == hand.constants.count && _code_is(shown, codes[index], hand.code.count);
        for (uint32_t type = 0; held && type < hand.parameters.count; type++)
        {
            held = shown.parameters.data[type] == hand.parameters.data[type];
        }
        for (uint32_t type = 0; held && type < hand.results.count; type++)
        {
            held = shown.results.data[type] == hand.results.data[type];
        }
        for (uint32_t constant = 0; held && constant < hand.constants.count; constant++)
        {
            held = shown.constants.data[constant] == hand.constants.data[constant];
        }
        held = held && shown.table_count == (hand.table.count > 0 ? 1u : 0u) && shown.name_range.start._value == hand.name_range.start._value;
        if (!held)
        {
            printf("function %u reads back otherwise than built\n", index);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
    bytecode::table_t table = bytecode::table(&program, 1, 0);
    PYCO_SCRIPT_CHECK(context, table.low == 5 && table.count == 3 && table.default_offset == -7 && table.offsets[0] == 0 && table.offsets[1] == -6 && table.offsets[2] == -4);
    // Names by a binary search of the sorted ones; a missing name and a prefix are no function's.
    uint32_t found = UINT32_MAX;
    PYCO_SCRIPT_CHECK(context, bytecode::find(&program, core::text("main"), &found) && found == 1);
    PYCO_SCRIPT_CHECK(context, bytecode::find(&program, core::text("swap"), &found) && found == 2);
    PYCO_SCRIPT_CHECK(context, bytecode::find(&program, core::text("twice"), &found) && found == 0);
    PYCO_SCRIPT_CHECK(context, !bytecode::find(&program, core::text("mai"), &found) && !bytecode::find(&program, core::text("zebra"), &found) && !bytecode::find(&program, core::text(""), &found));
    // The same input gives the same bytes (R8, V13), the two built over allocators that fill what they give with
    // zeros and with 0xA5, so no byte is left as allocated: the padding between sections included.
    _filling_t filling = {.parent = context->allocator, .fill = 0xA5};
    const allocator_t filled = {.allocate = _filling_allocate, .reallocate = nullptr, .free = _filling_free, .user_data = &filling};
    bytecode::program_t again = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(&filled, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), true, &again));
    PYCO_SCRIPT_CHECK(context, again.size == program.size && memcmp(again.block, program.block, program.size) == 0);
    bytecode::destroy(&again);
    bytecode::destroy(&program);
    // A constant is interned by its bits in its function's pool. Of two functions of one name, `find` gives the one a
    // host can call, though it is the second: a function no host can call is never found, whatever its name (AQ8).
    bytecode::builder_t builder = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
    uint32_t first = 0;
    uint32_t second = 0;
    uint32_t third = 0;
    for (uint32_t index = 0; index < 2; index++)
    {
        PYCO_SCRIPT_CHECK(context, bytecode::begin_function(&builder, core::text("same"), {}, {}, {}, {}, 0, index == 1) == bytecode::built_t::kept);
        PYCO_SCRIPT_CHECK(context, bytecode::add_constant(&builder, 7, &first) && bytecode::add_constant(&builder, 9, &second) && bytecode::add_constant(&builder, 7, &third));
        PYCO_SCRIPT_CHECK(context, first == 0 && second == 1 && third == 0);
        PYCO_SCRIPT_CHECK(context, bytecode::emit(&builder, {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {}) == bytecode::built_t::kept);
        PYCO_SCRIPT_CHECK(context, bytecode::end_function(&builder, 0, 0) == bytecode::built_t::kept);
    }
    PYCO_SCRIPT_REQUIRE(context, bytecode::finish(&builder, &program) == bytecode::built_t::kept);
    PYCO_SCRIPT_CHECK(context, bytecode::find(&program, core::text("same"), &found) && found == 1 && bytecode::function(&program, 0).constants.count == 2);
    bytecode::destroy(&program);
    bytecode::destroy(&builder);
}

void debug_info_changes_no_code(test::context_t *context)
{
    // R7: built with debug info and without, the code is the same, word for word; with it, every instruction that can
    // trap, every step and every call has its range, and nothing else has one.
    bytecode::program_t with = {};
    bytecode::program_t without = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), true, &with));
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), false, &without));
    PYCO_SCRIPT_CHECK(context, bytecode::has_debug(&with) && !bytecode::has_debug(&without));
    for (uint32_t index = 0; index < 3; index++)
    {
        bytecode::function_t first = bytecode::function(&with, index);
        bytecode::function_t second = bytecode::function(&without, index);
        PYCO_SCRIPT_CHECK(context, first.code.count == second.code.count && memcmp(first.code.data, second.code.data, first.code.count * sizeof(uint32_t)) == 0);
        PYCO_SCRIPT_CHECK(context, second.entries.count == 0 && second.name_range.start._value == 0);
    }
    // `main`: its step at 0, its call at 3, and nothing else of its can trap; `twice`'s checked add at 0. A step and a
    // call have their entries by their trap kinds, the budget's, and the depth's and the room's (R7, 09 R2).
    PYCO_SCRIPT_CHECK(context, bytecode::opcode_info(opcode_t::step).traps == bytecode::TRAP_BUDGET_EXHAUSTED &&
                                   bytecode::opcode_info(opcode_t::call).traps == (bytecode::TRAP_BUDGET_EXHAUSTED | bytecode::TRAP_STACK_OVERFLOW | bytecode::TRAP_OUT_OF_MEMORY));
    source::range_t range = {};
    PYCO_SCRIPT_CHECK(context, bytecode::function(&with, 1).entries.count == 2 && bytecode::debug_range(&with, 1, 0, &range) && range.start._value == 10);
    PYCO_SCRIPT_CHECK(context, bytecode::debug_range(&with, 1, 3, &range) && range.start._value == 12 && !bytecode::debug_range(&with, 1, 1, &range));
    PYCO_SCRIPT_CHECK(context, bytecode::debug_range(&with, 0, 0, &range) && range.start._value == 10 && !bytecode::debug_range(&with, 0, 1, &range));
    PYCO_SCRIPT_CHECK(context, bytecode::function(&with, 2).entries.count == 0 && !bytecode::debug_range(&without, 1, 0, &range));
    bytecode::destroy(&with);
    bytecode::destroy(&without);
}

void the_builder_meets_the_encodings_limits(test::context_t *context)
{
    // R9: a function's parameters and its results, write-backs included, each at most 255, a call's counts' bytes; its
    // frame at most 256 registers, the parallel moves' temporary at most the 256th (R13); and its code at most 2^30
    // words, within a branch offset's reach both ways. Each is limited one past its number, and kept at it.
    static type_t many[bytecode::PARAMETERS_MAXIMUM + 1] = {};
    bytecode::builder_t builder = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
    PYCO_SCRIPT_CHECK(context, bytecode::begin_function(&builder, core::text("over"), {}, {many, bytecode::PARAMETERS_MAXIMUM + 1}, {}, {}, 0, true) == bytecode::built_t::limited);
    PYCO_SCRIPT_CHECK(context, bytecode::begin_function(&builder, core::text("over"), {}, {}, {}, {many, bytecode::RESULTS_MAXIMUM + 1}, 0, true) == bytecode::built_t::limited);
    PYCO_SCRIPT_CHECK(context, bytecode::begin_function(&builder, core::text("at"), {}, {many, bytecode::PARAMETERS_MAXIMUM}, {}, {many, bytecode::RESULTS_MAXIMUM}, 0, true) == bytecode::built_t::kept);
    PYCO_SCRIPT_CHECK(context, bytecode::end_function(&builder, bytecode::FRAME_REGISTERS_MAXIMUM + 1, 0) == bytecode::built_t::limited);
    PYCO_SCRIPT_CHECK(context, bytecode::end_function(&builder, bytecode::FRAME_REGISTERS_MAXIMUM, 0) == bytecode::built_t::kept);
    bytecode::destroy(&builder);
    PYCO_SCRIPT_CHECK(context, bytecode::function_fits(bytecode::FUNCTION_WORDS_MAXIMUM) && !bytecode::function_fits(bytecode::FUNCTION_WORDS_MAXIMUM + 1ull));
    // The farthest branch in a function at the limit reaches its start and its end.
    PYCO_SCRIPT_CHECK(context, bytecode::target_of(bytecode::FUNCTION_WORDS_MAXIMUM - 2, 2, static_cast<uint32_t>(-static_cast<int32_t>(bytecode::FUNCTION_WORDS_MAXIMUM))) == 0);
    PYCO_SCRIPT_CHECK(context, bytecode::target_of(0, 2, bytecode::FUNCTION_WORDS_MAXIMUM - 3) == bytecode::FUNCTION_WORDS_MAXIMUM - 1);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<uint32_t>(bytecode::TEMPORARY_REGISTER), bytecode::VALUE_REGISTERS_MAXIMUM);
}

static bytecode::builder_t _builder(const allocator_t *allocator, uint32_t function_words, uint64_t program_bytes)
{
    return bytecode::make_builder(allocator, false, nullptr, function_words, program_bytes, 0);
}

// One function of `steps` one-word steps and a return, finished into `program`: how the builder ended.
static bytecode::built_t _build_steps(bytecode::builder_t *builder, uint32_t steps, bytecode::program_t *program)
{
    bytecode::built_t built = bytecode::begin_function(builder, core::text("steps"), {}, {}, {}, {}, 0, true);
    for (uint32_t step = 0; step < steps && built == bytecode::built_t::kept; step++)
    {
        built = bytecode::emit(builder, {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {});
    }
    built = built == bytecode::built_t::kept ? bytecode::emit(builder, {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {}) : built;
    built = built == bytecode::built_t::kept ? bytecode::end_function(builder, 1, 0) : built;
    return built == bytecode::built_t::kept ? bytecode::finish(builder, program) : built;
}

void the_builders_maxima_only_lower_the_encodings(test::context_t *context)
{
    // R14: the builder's code-word and block-byte maxima are the encoding's when 0 or larger, and a smaller one limits
    // a function's code or the block at it, through the same checks as the encoding's: kept at the maximum, limited one
    // past it, so codegen's tests reach E9912 and E9913 at small numbers.
    bytecode::builder_t defaults = _builder(context->allocator, 0, 0);
    bytecode::builder_t larger = _builder(context->allocator, UINT32_MAX, UINT64_MAX);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::function_words_maximum(&defaults), bytecode::FUNCTION_WORDS_MAXIMUM);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::program_bytes_maximum(&defaults), bytecode::PROGRAM_BYTES_MAXIMUM);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::function_words_maximum(&larger), bytecode::FUNCTION_WORDS_MAXIMUM);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::program_bytes_maximum(&larger), bytecode::PROGRAM_BYTES_MAXIMUM);
    bytecode::destroy(&defaults);
    bytecode::destroy(&larger);
    // Four steps and a return are five words: kept at five, limited at four.
    bytecode::program_t program = {};
    bytecode::builder_t at = _builder(context->allocator, 5, 0);
    PYCO_SCRIPT_CHECK(context, _build_steps(&at, 4, &program) == bytecode::built_t::kept && bytecode::function(&program, 0).code.count == 5);
    uint64_t size = program.size;
    bytecode::destroy(&program);
    bytecode::destroy(&at);
    bytecode::builder_t under = _builder(context->allocator, 4, 0);
    PYCO_SCRIPT_CHECK(context, _build_steps(&under, 4, &program) == bytecode::built_t::limited && program.block == nullptr);
    bytecode::destroy(&under);
    // The same function's block: kept at its own size, limited a byte under it.
    bytecode::builder_t fits = _builder(context->allocator, 0, size);
    PYCO_SCRIPT_CHECK(context, _build_steps(&fits, 4, &program) == bytecode::built_t::kept && program.size == size);
    bytecode::destroy(&program);
    bytecode::destroy(&fits);
    bytecode::builder_t small = _builder(context->allocator, 0, size - 1);
    PYCO_SCRIPT_CHECK(context, _build_steps(&small, 4, &program) == bytecode::built_t::limited && program.block == nullptr);
    bytecode::destroy(&small);
}

void a_refused_build_leaks_nothing(test::context_t *context)
{
    // D8: refused at each of its allocations in turn, building the three functions with debug info, and the host's
    // program with its records, its text forms and what it uses of its host, ends false with nothing leaked, and once
    // nothing is refused it is built whole, as without the sweep. build_hand verifies with its scratch from the heap,
    // so the sweep counts the builder's allocations alone (AQ11).
    for (uint32_t base = 0; base < 2; base++)
    {
        const hand_function_t *functions = base == 0 ? FUNCTIONS : HOST_FUNCTIONS;
        const uint32_t count = base == 0 ? PYCO_SCRIPT_COUNT_OF(FUNCTIONS) : 1;
        const hand_memory_t *memory = base == 0 ? nullptr : &HOST_MEMORY;
        bytecode::program_t whole = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, functions, count, true, &whole, memory));
        bool clean = true;
        uint64_t refused = 1;
        for (; refused < 10000 && clean; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
            bytecode::program_t program = {};
            bool built = build_hand(core::allocator_of(&tracking), functions, count, true, &program, memory);
            bool reached = tracking.fail_at <= core::allocation_count(&tracking);
            tracking.fail_at = 0;
            clean = built != reached && (!built || (program.size == whole.size && memcmp(program.block, whole.block, whole.size) == 0));
            if (built)
            {
                bytecode::destroy(&program);
            }
            clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
            core::destroy(&tracking);
            if (!reached)
            {
                break;
            }
        }
        PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 10000);
        bytecode::destroy(&whole);
    }
}

void the_block_is_bounded(test::context_t *context)
{
    // On 07-1's AO1: the block's layout over its sections' sizes, worked out in 64 bits, at fake sizes no test could
    // build, as the ladder's fake measures are. Each section at the next multiple of 16 after the header; a block that
    // fits PROGRAM_BYTES_MAXIMUM exactly is laid out, and one byte more, a section of 2^32 bytes, or two that pass 2^32
    // together are limited, never wrapped to a small block.
    uint64_t sizes[bytecode::SECTION_COUNT] = {};
    bytecode::block_layout_t layout = {};
    PYCO_SCRIPT_REQUIRE(context, bytecode::lay_out_block(sizes, &layout));
    uint32_t header = layout.size;
    PYCO_SCRIPT_CHECK(context, header % bytecode::PLACE_ALIGNMENT == 0 && header > 0 && layout.offsets[0] == header && layout.offsets[bytecode::SECTION_COUNT - 1] == header);
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT; section++)
    {
        sizes[section] = 13;
    }
    PYCO_SCRIPT_REQUIRE(context, bytecode::lay_out_block(sizes, &layout));
    bool spaced = true;
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT; section++)
    {
        spaced = spaced && layout.offsets[section] == header + 16 * section && layout.sizes[section] == 13;
    }
    PYCO_SCRIPT_CHECK(context, spaced && layout.size == header + 16 * bytecode::SECTION_COUNT);
    // The most one section can hold: the block then ends at the last multiple of 16 within the limit.
    uint64_t room = bytecode::PROGRAM_BYTES_MAXIMUM + 1 - bytecode::PLACE_ALIGNMENT - header;
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT; section++)
    {
        sizes[section] = 0;
    }
    sizes[3] = room;
    PYCO_SCRIPT_CHECK(context, bytecode::lay_out_block(sizes, &layout) && layout.size == bytecode::PROGRAM_BYTES_MAXIMUM + 1 - bytecode::PLACE_ALIGNMENT && layout.sizes[3] == room);
    sizes[3] = room + 1;
    PYCO_SCRIPT_CHECK(context, !bytecode::lay_out_block(sizes, &layout));
    sizes[3] = 0;
    sizes[0] = 1ull << 32;
    PYCO_SCRIPT_CHECK(context, !bytecode::lay_out_block(sizes, &layout));
    sizes[0] = 0;
    sizes[2] = 1ull << 31;
    sizes[5] = 1ull << 31;
    PYCO_SCRIPT_CHECK(context, !bytecode::lay_out_block(sizes, &layout));
}

// A function of the compile-time program's into `builder`: no host's to call, returning `value` (R19).
static bool _grown_function(bytecode::builder_t *builder, uint32_t value)
{
    uint32_t constant = 0;
    return bytecode::begin_function(builder, core::text("made"), {.start = {1}, .end = {1}}, {}, {}, {INT32, 1}, 0, false) == bytecode::built_t::kept && bytecode::add_constant(builder, value, &constant) &&
           bytecode::emit(builder, {.opcode = opcode_t::load_constant, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = constant}, {}) == bytecode::built_t::kept &&
           bytecode::emit(builder, {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}, {}) == bytecode::built_t::kept && bytecode::end_function(builder, 1, 0) == bytecode::built_t::kept;
}

void a_compile_time_program_lists_nothing_of_a_host(test::context_t *context)
{
    // plans/007-boundary 01: a constant's program may hold a struct a host declares and a handle, and lists neither,
    // since no host is ever given it; one that lists a type is refused, as a program for a host that lists none is.
    const uint32_t fields[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t layout[] = {32, 16, 4};
    const bytecode::text_child_input_t children[] = {{core::text("x"), 0, 0}};
    for (uint32_t listed = 0; listed < 2; listed++)
    {
        for (uint32_t room = 0; room < 2; room++)
        {
            bytecode::builder_t builder = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
            uint32_t record = 0;
            uint32_t forms[3] = {};
            bool built = bytecode::add_declared_record(&builder, {fields, 1}, {layout, 3}, &record) == bytecode::built_t::kept &&
                         bytecode::add_text_form(&builder, bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int32), {}, &forms[0]) == bytecode::built_t::kept &&
                         bytecode::add_text_form(&builder, bytecode::text_kind_t::structure, core::text("test.spot"), record, {children, 1}, &forms[1]) == bytecode::built_t::kept &&
                         bytecode::add_text_form(&builder, bytecode::text_kind_t::handle, core::text("test.object"), static_cast<uint32_t>(type_t::uint64), {}, &forms[2]) == bytecode::built_t::kept;
            built = built && (listed == 0 || (bytecode::add_host_type(&builder, forms[1]) && bytecode::add_host_type(&builder, forms[2])));
            PYCO_SCRIPT_REQUIRE(context, built && _grown_function(&builder, 7));
            bytecode::program_t program = {};
            bytecode::block_room_t rooms = {};
            PYCO_SCRIPT_REQUIRE(context, (room == 1 ? bytecode::finish_room(&builder, &program, &rooms) : bytecode::finish(&builder, &program)) == bytecode::built_t::kept);
            bytecode::rejection_t rejection = {};
            bytecode::verified_program_t verified = {};
            bytecode::resumable_t *resumable = nullptr;
            bytecode::verified_t verdict = room == 1 ? bytecode::verify_resumable(context->allocator, &program, &rejection, &verified, &resumable) : bytecode::verify(context->allocator, &program, &rejection);
            PYCO_SCRIPT_CHECK(context, room != listed ? verdict == bytecode::verified_t::accepted : verdict == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::host_type);
            bytecode::destroy(resumable);
            bytecode::destroy(&verified);
            bytecode::destroy(&program);
            bytecode::destroy(&builder);
        }
    }
}

void the_block_with_room_is_the_compile_time_programs_alone(test::context_t *context)
{
    // plans/006-abstraction 04 R19: the compile-time program's block, laid out with room, is refused where a host's
    // block is verified (`layout`), and verified only by the resumable verification; a growth writes into its room and
    // changes no standing byte, `verify_more` holds what it adds and stays equal to a verification from nothing; past
    // its room, `extend` refuses and the block is laid out anew.
    bytecode::builder_t builder = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
    PYCO_SCRIPT_REQUIRE(context, _grown_function(&builder, 7) && _grown_function(&builder, 8));
    bytecode::program_t laid = {};
    bytecode::block_room_t room = {};
    PYCO_SCRIPT_REQUIRE(context, bytecode::finish_room(&builder, &laid, &room) == bytecode::built_t::kept);
    bytecode::rejection_t rejection = {};
    PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &laid, &rejection) == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::layout);
    bytecode::verified_program_t verified = {};
    bytecode::resumable_t *resumable = nullptr;
    PYCO_SCRIPT_REQUIRE(context, bytecode::verify_resumable(context->allocator, &laid, &rejection, &verified, &resumable) == bytecode::verified_t::accepted);
    uint32_t size = bytecode::program(&verified)->size;
    core::array_t<uint8_t> before = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::resize(&before, size));
    memcpy(before.data, bytecode::grown_block(&verified), size);
    // Grown in place until a section's room runs out: each growth's standing bytes as they were, its verification
    // equal to one from nothing.
    uint32_t growths = 0;
    bytecode::extended_t extended = bytecode::extended_t::kept;
    while (extended == bytecode::extended_t::kept && growths < 64)
    {
        PYCO_SCRIPT_REQUIRE(context, _grown_function(&builder, 9 + growths));
        extended = bytecode::extend(&builder, bytecode::grown_block(&verified), &room);
        if (extended != bytecode::extended_t::kept)
        {
            break;
        }
        growths++;
        PYCO_SCRIPT_CHECK(context, bytecode::verify_more(resumable, &verified, &rejection) == bytecode::verified_t::accepted && bytecode::function_count(bytecode::program(&verified)) == 2 + growths);
        PYCO_SCRIPT_CHECK(context, memcmp(before.data, bytecode::grown_block(&verified), sizeof(uint32_t) * 3) == 0); // the header's magic, version, flags
        bytecode::function_t first = bytecode::function(bytecode::program(&verified), 0);
        PYCO_SCRIPT_CHECK(context, first.constants.count == 1 && first.constants.data[0] == 7);
        bytecode::verified_program_t whole = {};
        bytecode::resumable_t *again = nullptr;
        bytecode::program_t view = {.allocator = context->allocator, .block = bytecode::grown_block(&verified), .size = size};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_CHECK(context, bytecode::verify_resumable(context->allocator, &view, &rejection, &whole, &again) == bytecode::verified_t::accepted && bytecode::verified_alike(&whole, &verified, &message));
        bytecode::destroy(again);
        whole._program = {};
        bytecode::destroy(&whole);
        core::destroy(&message.bytes);
    }
    PYCO_SCRIPT_CHECK(context, extended == bytecode::extended_t::no_room && growths > 0);
    // Anew, the room grown with the block.
    bytecode::program_t anew = {};
    bytecode::block_room_t grown = {};
    PYCO_SCRIPT_CHECK(context, bytecode::finish_room(&builder, &anew, &grown) == bytecode::built_t::kept && anew.size > size);
    bytecode::verified_program_t again_verified = {};
    bytecode::resumable_t *again_resumable = nullptr;
    PYCO_SCRIPT_CHECK(context, bytecode::verify_resumable(context->allocator, &anew, &rejection, &again_verified, &again_resumable) == bytecode::verified_t::accepted &&
                                   bytecode::function_count(bytecode::program(&again_verified)) == builder.functions.count);
    bytecode::destroy(again_resumable);
    bytecode::destroy(&again_verified);
    bytecode::destroy(&anew);
    bytecode::destroy(resumable);
    bytecode::destroy(&verified);
    core::destroy(&before);
    bytecode::destroy(&laid);
    bytecode::destroy(&builder);
    // A growth's function is held as the whole verification holds one (R3: a skipped check for an added function is
    // put back by a row): its code broken after `extend` wrote it, `verify_more` rejects it, by the rule a whole
    // verification gives.
    bytecode::builder_t broken = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
    PYCO_SCRIPT_REQUIRE(context, _grown_function(&broken, 1));
    bytecode::program_t first_laid = {};
    bytecode::block_room_t first_room = {};
    PYCO_SCRIPT_REQUIRE(context, bytecode::finish_room(&broken, &first_laid, &first_room) == bytecode::built_t::kept);
    bytecode::verified_program_t held = {};
    bytecode::resumable_t *held_resumable = nullptr;
    PYCO_SCRIPT_REQUIRE(context, bytecode::verify_resumable(context->allocator, &first_laid, &rejection, &held, &held_resumable) == bytecode::verified_t::accepted);
    PYCO_SCRIPT_REQUIRE(context, _grown_function(&broken, 2) && bytecode::extend(&broken, bytecode::grown_block(&held), &first_room) == bytecode::extended_t::kept);
    bytecode::function_t added = bytecode::function(bytecode::program(&held), 1);
    const_cast<uint32_t *>(added.code.data)[0] = 0xFFFFFFFFu; // no instruction's word
    bytecode::rejection_t added_rejection = {};
    PYCO_SCRIPT_CHECK(context, bytecode::verify_more(held_resumable, &held, &added_rejection) == bytecode::verified_t::rejected && added_rejection.function == 1);
    bytecode::destroy(held_resumable);
    bytecode::destroy(&held);
    bytecode::destroy(&first_laid);
    bytecode::destroy(&broken);
}
