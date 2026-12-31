// tests/bytecode/programs.cpp - hand-built programs for the bytecode suite's cases (cases.h).

#include "cases.h"
#include "host_types.h"

#include <stdio.h>

using namespace pyco_script;

// The source a hand-built program's ranges are in (plans/003 09 R15): one file of HAND_SOURCE_SIZE bytes, lines of 15
// characters and a line feed, so every range build_unverified gives has a position, from its file and its lines.
constexpr uint32_t HAND_SOURCE_SIZE = 4096;

// Lists a hand-built function of scalars alone among those a host can call, each value's form its type's, made once.
static bool _listed(bytecode::builder_t *builder, uint32_t index, const hand_function_t &hand)
{
    uint32_t forms[bytecode::PARAMETERS_MAXIMUM + bytecode::RESULTS_MAXIMUM] = {};
    uint32_t declared = hand.results.count - hand.write_back_count;
    for (uint32_t at = 0; at < hand.parameters.count + declared; at++)
    {
        bytecode::type_t type = at < hand.parameters.count ? hand.parameters.data[at] : hand.results.data[at - hand.parameters.count];
        if (type == bytecode::type_t::address)
        {
            return true;
        }
        uint32_t form = 0;
        while (form < builder->text_forms.count && !(builder->text_forms.data[form].kind == bytecode::text_kind_t::scalar && builder->text_forms.data[form].operand == static_cast<uint32_t>(type)))
        {
            form++;
        }
        if (form == builder->text_forms.count && bytecode::add_text_form(builder, bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type), {}, &form) != bytecode::built_t::kept)
        {
            return false;
        }
        forms[at] = form;
    }
    return bytecode::add_callable(builder, index, {.data = forms, .count = hand.parameters.count + declared});
}

bool build_unverified(const allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, bytecode::program_t *program, const hand_memory_t *memory, bool every_row, bool work_rows)
{
    // The registry from the heap, so a sweep of the builder's allocations counts the builder's alone.
    char text[HAND_SOURCE_SIZE];
    for (uint32_t index = 0; index < HAND_SOURCE_SIZE; index++)
    {
        text[index] = index % 16 == 15 ? '\n' : 'x';
    }
    source::registry_t registry = {.allocator = nullptr};
    uint32_t file = 0;
    if (debug && source::add_file(&registry, core::text("hand.pyco"), {.data = text, .length = HAND_SOURCE_SIZE}, 0, &file) != source::add_result_t::added)
    {
        source::destroy(&registry);
        return false;
    }
    bytecode::builder_t builder = bytecode::make_builder(allocator, debug, &registry, 0, 0, 0);
    builder.every_row = every_row;
    builder.work_rows = work_rows;
    bool kept = true;
    // The records, then the strings, the arrays and the struct constants, each at the index its place gives it.
    // A function value's record (006/01 R1) once the signatures up to its own are added, each at its place.
    uint32_t signatures_added = 0;
    for (uint32_t index = 0; memory && index < memory->records.count && kept; index++)
    {
        uint32_t at = 0;
        const hand_record_t &record = memory->records.data[index];
        bytecode::built_t built = bytecode::built_t::kept;
        if (record.kind == bytecode::record_kind_t::function)
        {
            for (; signatures_added <= record.length && signatures_added < memory->signatures.count && built == bytecode::built_t::kept; signatures_added++)
            {
                uint32_t made = 0;
                built = bytecode::add_signature(&builder, memory->signatures.data[signatures_added], &made);
                built = built == bytecode::built_t::kept && made != signatures_added ? bytecode::built_t::refused : built;
            }
            built = built == bytecode::built_t::kept ? bytecode::add_function_record(&builder, record.length, &at) : built;
        }
        else
        {
            built = record.kind == bytecode::record_kind_t::fixed ? bytecode::add_fixed_record(&builder, record.fields.data[0], record.length, &at)
                    : record.layout.count > 0                             ? bytecode::add_declared_record(&builder, record.fields, record.layout, &at)
                                                                          : bytecode::add_record(&builder, record.kind, record.fields, &at);
        }
        kept = built == bytecode::built_t::kept && at == index;
    }
    for (; memory && signatures_added < memory->signatures.count && kept; signatures_added++)
    {
        uint32_t made = 0;
        kept = bytecode::add_signature(&builder, memory->signatures.data[signatures_added], &made) == bytecode::built_t::kept && made == signatures_added;
    }
    for (uint32_t index = 0; memory && index < memory->records.count && kept; index++)
    {
        if (memory->records.data[index].element_later != 0)
        {
            bytecode::set_array_element(&builder, index, memory->records.data[index].element_later); // 06 R25
        }
    }
    for (uint32_t index = 0; memory && index < memory->strings.count && kept; index++)
    {
        uint32_t at = 0;
        kept = bytecode::add_string(&builder, memory->strings.data[index], &at) && at == index;
    }
    // The arrays and the maps in their one order (005/07 R22): a map once as many arrays as it says are added.
    uint32_t arrays_added = 0;
    for (uint32_t index = 0; memory && index < memory->maps.count && kept; index++)
    {
        const hand_map_t &map = memory->maps.data[index];
        for (; arrays_added < map.arrays_before && arrays_added < memory->arrays.count && kept; arrays_added++)
        {
            uint32_t at = 0;
            kept = bytecode::add_array(&builder, memory->arrays.data[arrays_added].element, memory->arrays.data[arrays_added].length, memory->arrays.data[arrays_added].bytes, &at) && at == arrays_added;
        }
        uint32_t at = 0;
        kept = kept && bytecode::add_map(&builder, map.record, map.length, map.bytes, &at) && at == index;
    }
    for (; memory && arrays_added < memory->arrays.count && kept; arrays_added++)
    {
        uint32_t at = 0;
        kept = bytecode::add_array(&builder, memory->arrays.data[arrays_added].element, memory->arrays.data[arrays_added].length, memory->arrays.data[arrays_added].bytes, &at) && at == arrays_added;
    }
    for (uint32_t index = 0; memory && index < memory->constants.count && kept; index++)
    {
        uint32_t at = 0;
        kept = bytecode::add_memory_constant(&builder, memory->constants.data[index].record, memory->constants.data[index].bytes, memory->constants.data[index].references, &at) && at == index;
    }
    for (uint32_t index = 0; memory && index < memory->method_tables.count && kept; index++)
    {
        const hand_method_table_t &table = memory->method_tables.data[index];
        uint32_t at = 0;
        kept = bytecode::add_method_table(&builder, table.record, table.held, table.functions, &at) == bytecode::built_t::kept && at == index;
    }
    for (uint32_t index = 0; memory && index < memory->text_forms.count && kept; index++)
    {
        const hand_text_form_t &form = memory->text_forms.data[index];
        uint32_t at = 0;
        kept = bytecode::add_text_form(&builder, form.kind, form.name, form.operand, form.children, &at) == bytecode::built_t::kept && at == index;
    }
    for (uint32_t index = 0; memory && index < memory->text_formats.count && kept; index++)
    {
        uint32_t at = 0;
        kept = bytecode::add_text_format(&builder, memory->text_formats.data[index].form, memory->text_formats.data[index].specifier, &at) == bytecode::built_t::kept && at == index;
    }
    for (uint32_t index = 0; memory && index + 3 < memory->type_defaults.count && kept; index += 4)
    {
        const uint32_t *words = memory->type_defaults.data + index;
        kept = bytecode::add_type_default(&builder, {.form = words[0], .field = words[1], .value = uint64_t{words[3]} << 32 | words[2]});
    }
    for (uint32_t index = 0; memory && index < memory->host_types.count && kept; index++)
    {
        kept = bytecode::add_host_type(&builder, memory->host_types.data[index]);
    }
    for (uint32_t index = 0; memory && index < memory->host_constants.count && kept; index++)
    {
        kept = bytecode::add_host_constant(&builder, memory->host_constants.data[index]);
    }
    for (uint32_t index = 0; memory && index < memory->host_functions.count && kept; index++)
    {
        kept = bytecode::add_host_function(&builder, memory->host_functions.data[index]);
    }
    for (uint32_t index = 0; memory && index < memory->host_traps.count && kept; index++)
    {
        kept = bytecode::add_host_trap(&builder, memory->host_traps.data[index]);
    }
    for (uint32_t index = 0; index < count && kept; index++)
    {
        const hand_function_t &hand = functions[index];
        bytecode::parameter_mode_t modes[bytecode::PARAMETERS_MAXIMUM] = {};
        uint32_t parameters = hand.parameters.count < bytecode::PARAMETERS_MAXIMUM ? hand.parameters.count : bytecode::PARAMETERS_MAXIMUM;
        for (uint32_t parameter = 0; parameter < parameters; parameter++)
        {
            bool written_back = parameter + hand.write_back_count >= parameters;
            modes[parameter] = hand.modes.count > 0 ? hand.modes.data[parameter] : (written_back ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::value);
        }
        // A compiled function always has its name's range, which debug info places (R15): one given none takes the
        // empty range at the file's start.
        source::range_t name_range = debug && hand.name_range.start._value == 0 ? source::range_t{.start = {1}, .end = {1}} : hand.name_range;
        kept = bytecode::begin_function(&builder, core::text(hand.name), name_range, hand.parameters, {modes, parameters}, hand.results, hand.write_back_count) == bytecode::built_t::kept;
        for (uint32_t constant = 0; constant < hand.constants.count && kept; constant++)
        {
            uint32_t at = 0;
            kept = bytecode::add_constant(&builder, hand.constants.data[constant], &at) && at == constant;
        }
        uint32_t table = 0;
        kept = kept && (hand.table.count == 0 || bytecode::add_table(&builder, hand.table_low, hand.table, hand.table_default, &table));
        for (uint32_t slot = 0; slot < hand.slots.count && kept; slot++)
        {
            kept = bytecode::add_slot(&builder, hand.slots.data[slot]);
        }
        for (uint32_t instruction = 0; instruction < hand.code.count && kept; instruction++)
        {
            source::range_t range = {.start = {instruction + 10}, .end = {instruction + 11}};
            kept = bytecode::emit(&builder, hand.code.data[instruction], range) == bytecode::built_t::kept;
        }
        kept = kept && bytecode::end_function(&builder, hand.frame_size, hand.memory_size, hand.counted_first, hand.counted_count) == bytecode::built_t::kept;
    }
    for (uint32_t index = 0; index < count && kept && !(memory && memory->unlisted); index++)
    {
        kept = _listed(&builder, index, functions[index]);
    }
    kept = kept && ((memory && memory->unlisted) || bytecode::set_root_path(&builder, core::text("main")));
    kept = kept && bytecode::finish(&builder, program) == bytecode::built_t::kept;
    bytecode::destroy(&builder);
    source::destroy(&registry);
    return kept;
}

bool build_hand(const allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, bytecode::program_t *program, const hand_memory_t *memory)
{
    if (!build_unverified(allocator, functions, count, debug, program, memory))
    {
        return false;
    }
    // AQ11: the verifier's scratch from the heap, so a sweep of the builder's allocations counts the builder's alone.
    bytecode::rejection_t rejection = {};
    bytecode::verified_t verified = bytecode::verify(nullptr, program, &rejection);
    if (verified == bytecode::verified_t::accepted)
    {
        return true;
    }
    core::string_view_t rule = bytecode::rule_name(rejection.rule);
    const char *function = rejection.function < count ? functions[rejection.function].name : "none";
    printf("the verifier rejects a hand-built program%s: %.*s at function %u (%s), offset %u\n", debug ? " with debug info" : "", static_cast<int>(rule.length), rule.data, rejection.function, function, rejection.offset);
    bytecode::destroy(program);
    return false;
}

bool disassembles_as(test::context_t *context, const bytecode::program_t *program, const char *expected, const char *name)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = bytecode::disassemble(program, nullptr, &out);
    bool same = written && core::equal(core::view(&out), core::text(expected));
    if (!same)
    {
        printf("%s: the disassembly is:\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// ---- a struct program (plans/005-data 01 R17) -----------------------------------------------------------------------
//
// Records: 0 point { int32 x, int32 y }, 8 bytes; 1 pair { point a, float64 f, bool flag }, 24 bytes aligned to 8.
// Constants: 0 point { 1, 2 }; 1 pair { point { 3, 4 }, 2.5, true }.
// `shift(p point, &mutable q point) (point, int32)`: q.x = p.y, its result p, and q.x returned.
// `main() (bool, int32)`: point s0 at 0 from constant 0, point s1 at 8 zeroed, shift(s0, &mutable s1) into point s3 at
// 40, s0.y = s1.x, pair s2 at 16 from constant 1 and its f loaded, s3 != s0 too, then s3 == s0 and shift's int32:
// (true, 2).

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint8_t INT32_BYTE = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t FLOAT64_BYTE = static_cast<uint8_t>(type_t::float64);

    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t PAIR_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::float64), static_cast<uint32_t>(type_t::boolean)};
    const hand_record_t STRUCT_RECORDS[] = {{{POINT_FIELDS, 2}}, {{PAIR_FIELDS, 3}}};
    const uint8_t POINT_BYTES[] = {1, 0, 0, 0, 2, 0, 0, 0};
    const uint8_t PAIR_BYTES[] = {3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0x40, 1, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t STRUCT_CONSTANTS[] = {{0, {POINT_BYTES, 8}}, {1, {PAIR_BYTES, 24}}};

    const type_t SHIFT_PARAMETERS[] = {type_t::address, type_t::address, type_t::address};
    const bytecode::parameter_mode_t SHIFT_MODES[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::value};
    const type_t SHIFT_RESULTS[] = {type_t::int32};
    const bytecode::slot_t SHIFT_SLOTS[] = {{slot_kind_t::parameter, 0, 0}, {slot_kind_t::parameter, 0, 1}, {slot_kind_t::result, 0, 0}};
    const instruction_t SHIFT_CODE[] = {
        {.opcode = opcode_t::load_through, .a = 3, .b = 0, .c = INT32_BYTE, .d = 0, .word = 4},
        {.opcode = opcode_t::store_through, .a = 3, .b = 1, .c = INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::copy, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_through, .a = 4, .b = 1, .c = INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 4, .b = 1, .c = 0, .d = 0, .word = 0},
    };

    const type_t MAIN_RESULTS[] = {type_t::boolean, type_t::int32};
    const bytecode::slot_t MAIN_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 8}, {slot_kind_t::memory, 1, 16}, {slot_kind_t::memory, 0, 40}};
    const instruction_t MAIN_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::move, .a = 5, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 6, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 7, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::call, .a = 5, .b = 3, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 8, .b = INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 9, .b = INT32_BYTE, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::store_frame, .a = 9, .b = INT32_BYTE, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::address_of, .a = 10, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::copy_constant, .a = 10, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_frame, .a = 11, .b = FLOAT64_BYTE, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 12, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::address_of, .a = 13, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::equal_records, .a = 14, .b = 12, .c = 13, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::not_equal_records, .a = 15, .b = 12, .c = 13, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::move, .a = 0, .b = 14, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 1, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 2, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t STRUCT_MEMORY = {{STRUCT_RECORDS, 2}, {STRUCT_CONSTANTS, 2}};
const hand_function_t STRUCT_FUNCTIONS[2] = {
    {.name = "shift", .parameters = {SHIFT_PARAMETERS, 3}, .results = {SHIFT_RESULTS, 1}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {SHIFT_CODE, PYCO_SCRIPT_COUNT_OF(SHIFT_CODE)}, .name_range = {}, .modes = {SHIFT_MODES, 3}, .slots = {SHIFT_SLOTS, 3}, .memory_size = 0},
    {.name = "main", .parameters = {}, .results = {MAIN_RESULTS, 2}, .write_back_count = 0, .frame_size = 16, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MAIN_CODE, PYCO_SCRIPT_COUNT_OF(MAIN_CODE)}, .name_range = {}, .modes = {}, .slots = {MAIN_SLOTS, 4}, .memory_size = 48},
};

// ---- an enum program (plans/005-data 03 R9, C6) --------------------------------------------------------------------
//
// Records: 0 a { int32 }, 1 b { int64, int64 }, 2 c {}, 3 the enum shape [a, b, c], its tag at 0 and its union at 8,
// 24 bytes; 4 d { int32 }, 5 the enum other [d], its union at 4, 8 bytes; 6 holder { int32 n, shape s }, s at 8, 32
// bytes. Constants: 0 shape's b { 7, 9 }; 1 shape's a { 5 }, the rest of its union zero.
// `main() (uint32, int64, bool, int32, uint32)`: shape s0 at 0 from constant 0; b p1 at 24 unpacked from it, its first
// field loaded; shape s2 at 40 made from p1; s2 == s0; s0's tag loaded; a p3 at 64 unpacked from s0, whose tag is b's,
// so zeros, and its field loaded (R9's (i)); holder h at 72 zeroed, its s addressed and made from p1, and its tag
// loaded; a jump_table on s0's tag, its cases 0 and 2 running a move of h's tag into the first result, case 1 passing
// it, so the bytecode fuzz swaps a switch on a tag (C10): (1, 7, true, 0, 1).

namespace
{
    constexpr uint8_t INT64_BYTE = static_cast<uint8_t>(type_t::int64);
    constexpr uint8_t UINT32_BYTE = static_cast<uint8_t>(type_t::uint32);

    const uint32_t A_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t B_FIELDS[] = {static_cast<uint32_t>(type_t::int64), static_cast<uint32_t>(type_t::int64)};
    const uint32_t SHAPE_CASES[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 2};
    const uint32_t D_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t OTHER_CASES[] = {bytecode::RECORD_BASE + 4};
    const uint32_t HOLDER_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 3};
    const hand_record_t ENUM_RECORDS[] = {{{A_FIELDS, 1}},
                                          {{B_FIELDS, 2}},
                                          {{nullptr, 0}},
                                          {{SHAPE_CASES, 3}, bytecode::record_kind_t::enumeration},
                                          {{D_FIELDS, 1}},
                                          {{OTHER_CASES, 1}, bytecode::record_kind_t::enumeration},
                                          {{HOLDER_FIELDS, 2}}};
    const uint8_t SHAPE_B_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t SHAPE_A_BYTES[] = {0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t ENUM_CONSTANTS[] = {{3, {SHAPE_B_BYTES, 24}}, {3, {SHAPE_A_BYTES, 24}}};
    const int32_t ENUM_TABLE[] = {0, 1, 0};

    const type_t ENUM_RESULTS[] = {type_t::uint32, type_t::int64, type_t::boolean, type_t::int32, type_t::uint32};
    const bytecode::slot_t ENUM_SLOTS[] = {{slot_kind_t::memory, 3, 0}, {slot_kind_t::memory, 1, 24}, {slot_kind_t::memory, 3, 40}, {slot_kind_t::memory, 0, 64}, {slot_kind_t::memory, 6, 72}};
    const instruction_t ENUM_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::unpack_case, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_frame, .a = 2, .b = INT64_BYTE, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::make_case, .a = 3, .b = 1, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::equal_records, .a = 4, .b = 3, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::load_frame, .a = 5, .b = UINT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 64},
        {.opcode = opcode_t::unpack_case, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_frame, .a = 7, .b = INT32_BYTE, .c = 0, .d = 0, .word = 64},
        {.opcode = opcode_t::address_of, .a = 8, .b = 0, .c = 0, .d = 0, .word = 72},
        {.opcode = opcode_t::zero, .a = 8, .b = 0, .c = 0, .d = 0, .word = 6u << 8},
        {.opcode = opcode_t::address_field, .a = 9, .b = 8, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::make_case, .a = 9, .b = 1, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_frame, .a = 10, .b = UINT32_BYTE, .c = 0, .d = 0, .word = 80},
        {.opcode = opcode_t::jump_table, .a = 5, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 5, .b = 10, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 0, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 2, .b = 4, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 3, .b = 7, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 4, .b = 10, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 5, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t ENUM_MEMORY = {{ENUM_RECORDS, 7}, {ENUM_CONSTANTS, 2}};
const hand_function_t ENUM_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {ENUM_RESULTS, 5}, .write_back_count = 0, .frame_size = 11, .constants = {}, .table = {ENUM_TABLE, 3}, .table_low = 0, .table_default = 1,
     .code = {ENUM_CODE, PYCO_SCRIPT_COUNT_OF(ENUM_CODE)}, .name_range = {}, .modes = {}, .slots = {ENUM_SLOTS, 5}, .memory_size = 104},
};

// ---- an optional program (plans/005-data 04 R5) --------------------------------------------------------------------
//
// Records: 0 point { int32, int32 }; 1 some { point }, its payload; 2 the optional ?point [some], its presence at 8,
// 12 bytes; 3 holder { int32 n, ?point o }, o at 4, 16 bytes. Constants: 0 ?point present { 3, 4 }; 1 ?point empty,
// all zero. `main() (int32, bool, bool, int32, int32)`: s0 at 0 from constant 0, its value's x loaded and its
// presence, a bool; some s1 at 12 zeroed, its x stored; s2 at 20 made `some` from s1; s2 == s0; holder h at 32 zeroed,
// its o addressed and made from s1, its value's x loaded; s0's value addressed, read-only, and its y loaded through
// it: (3, true, false, 3, 4).

namespace
{
    constexpr uint8_t OPTIONAL_INT32_BYTE = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t OPTIONAL_BOOL_BYTE = static_cast<uint8_t>(type_t::boolean);

    const uint32_t SPOT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t SOME_FIELDS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t MAYBE_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t BOX_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 2};
    const hand_record_t OPTIONAL_RECORDS[] = {{{SPOT_FIELDS, 2}}, {{SOME_FIELDS, 1}}, {{MAYBE_FIELDS, 1}, bytecode::record_kind_t::optional}, {{BOX_FIELDS, 2}}};
    const uint8_t PRESENT_BYTES[] = {3, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0};
    const uint8_t EMPTY_BYTES[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t OPTIONAL_CONSTANTS[] = {{2, {PRESENT_BYTES, 12}}, {2, {EMPTY_BYTES, 12}}};

    const type_t OPTIONAL_RESULTS[] = {type_t::int32, type_t::boolean, type_t::boolean, type_t::int32, type_t::int32};
    const bytecode::slot_t OPTIONAL_SLOTS[] = {{slot_kind_t::memory, 2, 0}, {slot_kind_t::memory, 1, 12}, {slot_kind_t::memory, 2, 20}, {slot_kind_t::memory, 3, 32}};
    const instruction_t OPTIONAL_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 1, .b = OPTIONAL_INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 2, .b = OPTIONAL_BOOL_BYTE, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 12},
        {.opcode = opcode_t::zero, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::store_frame, .a = 1, .b = OPTIONAL_INT32_BYTE, .c = 0, .d = 0, .word = 12},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 20},
        {.opcode = opcode_t::make_case, .a = 4, .b = 3, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::equal_records, .a = 5, .b = 4, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::zero, .a = 6, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_field, .a = 7, .b = 6, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::make_case, .a = 7, .b = 3, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_frame, .a = 8, .b = OPTIONAL_INT32_BYTE, .c = 0, .d = 0, .word = 36},
        {.opcode = opcode_t::address_field, .a = 9, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_through, .a = 10, .b = 9, .c = OPTIONAL_INT32_BYTE, .d = 0, .word = 4},
        {.opcode = opcode_t::move, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 2, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 3, .b = 8, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 4, .b = 10, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 5, .c = 0, .d = 0, .word = 0},
    };

    // AQ122: s0 from constant 0, then `some` made into s0 from its own value, read-only through address_field at 0:
    // the payload is read before the optional is written, so (3, 4, true) stays.
    const type_t SELF_SOME_RESULTS[] = {type_t::int32, type_t::int32, type_t::boolean};
    const bytecode::slot_t SELF_SOME_SLOTS[] = {{slot_kind_t::memory, 2, 0}};
    const instruction_t SELF_SOME_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::make_case, .a = 0, .b = 1, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_frame, .a = 2, .b = OPTIONAL_INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 3, .b = OPTIONAL_INT32_BYTE, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::load_frame, .a = 4, .b = OPTIONAL_BOOL_BYTE, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::move, .a = 0, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 1, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 2, .b = 4, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 3, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t OPTIONAL_MEMORY = {{OPTIONAL_RECORDS, 4}, {OPTIONAL_CONSTANTS, 2}};
const hand_function_t SELF_SOME_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {SELF_SOME_RESULTS, 3}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {SELF_SOME_CODE, PYCO_SCRIPT_COUNT_OF(SELF_SOME_CODE)}, .name_range = {}, .modes = {}, .slots = {SELF_SOME_SLOTS, 1}, .memory_size = 12},
};
const hand_function_t OPTIONAL_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {OPTIONAL_RESULTS, 5}, .write_back_count = 0, .frame_size = 11, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {OPTIONAL_CODE, PYCO_SCRIPT_COUNT_OF(OPTIONAL_CODE)}, .name_range = {}, .modes = {}, .slots = {OPTIONAL_SLOTS, 4}, .memory_size = 48},
};

// ---- an empty optional string in a constant (AQ152, AQ157) ----------------------------------------------------------

// Records: 0 a string; 1 the `some` payload holding it; 2 the `?string`, 16 bytes, its presence at 8. The program's
// string 0 is "hello", and constant 0 the empty `?string`, all zero, which names string 0 by its zero. `main(&result)`
// copies it into its result area and returns: the area's string word must stay 0, never string 0's word, which a
// translation that skipped no inactive part would write (AQ152's skip).

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t HELD_FIELDS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t MAYBE_STRING_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t EMPTY_STRING_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{HELD_FIELDS, 1}}, {{MAYBE_STRING_FIELDS, 1}, bytecode::record_kind_t::optional}};
    const core::string_view_t EMPTY_STRING_TEXTS[] = {core::text("hello")};
    const uint8_t EMPTY_STRING_BYTES[16] = {};
    const hand_constant_t EMPTY_STRING_CONSTANTS[] = {{2, {EMPTY_STRING_BYTES, 16}}};
    const type_t EMPTY_STRING_PARAMETERS[] = {type_t::address};
    const bytecode::parameter_mode_t EMPTY_STRING_MODES[] = {bytecode::parameter_mode_t::value};
    const bytecode::slot_t EMPTY_STRING_SLOTS[] = {{slot_kind_t::result, 2, 0}};
    const instruction_t EMPTY_STRING_CODE[] = {
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t EMPTY_STRING_MEMORY = {{EMPTY_STRING_RECORDS, 3}, {EMPTY_STRING_CONSTANTS, 1}, {EMPTY_STRING_TEXTS, 1}};
const hand_function_t EMPTY_STRING_FUNCTIONS[1] = {
    {.name = "main", .parameters = {EMPTY_STRING_PARAMETERS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {EMPTY_STRING_CODE, PYCO_SCRIPT_COUNT_OF(EMPTY_STRING_CODE)}, .name_range = {}, .modes = {EMPTY_STRING_MODES, 1}, .slots = {EMPTY_STRING_SLOTS, 1}, .memory_size = 0},
};

// ---- an empty optional string in a program array (AQ164) -----------------------------------------------------------

// Records: 0 a string; 1 the `some` payload holding it; 2 the `?string`, 16 bytes; 3 `[]?string`; 4 holder { ?string,
// int32 }, 24 bytes; 5 `[]holder`. The program's string 0 is "hello"; its arrays: 0 one empty `?string`, 1 one holder
// of an empty `?string` and 7; constants 0 and 1 those arrays. `main(&first, &second)` copies element 0 of each into
// its result areas: their string words must stay 0, which the verified copy's walk keeps by skipping an empty
// optional's value (`_translate_words`).

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t HELD_STRING_FIELDS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t OPTIONAL_STRING_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t OPTIONAL_ELEMENT[] = {bytecode::RECORD_BASE + 2};
    const uint32_t HOLDER_OF_FIELDS[] = {bytecode::RECORD_BASE + 2, static_cast<uint32_t>(type_t::int32)};
    const uint32_t HOLDER_OF_ELEMENT[] = {bytecode::RECORD_BASE + 4};
    const hand_record_t ARRAY_STRING_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                                  {{HELD_STRING_FIELDS, 1}},
                                                  {{OPTIONAL_STRING_FIELDS, 1}, bytecode::record_kind_t::optional},
                                                  {{OPTIONAL_ELEMENT, 1}, bytecode::record_kind_t::array},
                                                  {{HOLDER_OF_FIELDS, 2}},
                                                  {{HOLDER_OF_ELEMENT, 1}, bytecode::record_kind_t::array}};
    const core::string_view_t ARRAY_STRING_TEXTS[] = {core::text("hello")};
    const uint8_t EMPTY_OPTIONAL_BYTES[16] = {};
    const uint8_t HOLDER_OF_BYTES[24] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0};
    const hand_array_t ARRAY_STRING_ARRAYS[] = {{bytecode::RECORD_BASE + 2, 1, {EMPTY_OPTIONAL_BYTES, 16}}, {bytecode::RECORD_BASE + 4, 1, {HOLDER_OF_BYTES, 24}}};
    // A constant's array word: 0 the empty one, else its index plus 1 (rule 1, 06-2b).
    const uint8_t ARRAY_FIRST_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ARRAY_SECOND_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t ARRAY_STRING_CONSTANTS[] = {{3, {ARRAY_FIRST_WORD, 8}}, {5, {ARRAY_SECOND_WORD, 8}}};
    const type_t ARRAY_STRING_PARAMETERS[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t ARRAY_STRING_MODES[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::value};
    const bytecode::slot_t ARRAY_STRING_SLOTS[] = {{slot_kind_t::memory, 3, 0}, {slot_kind_t::memory, 5, 8}, {slot_kind_t::result, 2, 0}, {slot_kind_t::result, 4, 1}};
    const instruction_t ARRAY_STRING_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 4, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_load_record, .a = 0, .b = 2, .c = 4, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::array_load_record, .a = 1, .b = 3, .c = 4, .d = 0, .word = 4u << 8},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t ARRAY_STRING_MEMORY = {{ARRAY_STRING_RECORDS, 6}, {ARRAY_STRING_CONSTANTS, 2}, {ARRAY_STRING_TEXTS, 1}, {}, {}, {ARRAY_STRING_ARRAYS, 2}};
const hand_function_t ARRAY_STRING_FUNCTIONS[1] = {
    {.name = "main", .parameters = {ARRAY_STRING_PARAMETERS, 2}, .results = {}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {ARRAY_STRING_CODE, PYCO_SCRIPT_COUNT_OF(ARRAY_STRING_CODE)}, .name_range = {}, .modes = {ARRAY_STRING_MODES, 2}, .slots = {ARRAY_STRING_SLOTS, 4}, .memory_size = 16, .counted_first = 0,
     .counted_count = 2},
};

// ---- a string program (plans/005-data 05) ---------------------------------------------------------------------------
//
// Records: 0 a string; 1 named { string name, int32 count }, 16 bytes. Strings: 0 "héllo", 1 "ab". Constants: 0 the
// string 0; 1 named { "ab", 7 }. `main`'s slots, every one counted: s0, s1, s2 strings at 0, 8 and 16, s3 named at 24
// and s4 a string at 40, which nothing writes. Its words: address_of r0..r3 at 0, 2, 4 and 6, and r7 at 8;
// load_immediate r8 an int64 at 10; copy_constant s0 at 12; copy s1 = s0 at 14; string_join s2 = s0 + s1 at 16;
// string_append s1 += s0 at 18; string_length r10 of s2 at 19; offsets 1, 3 and 0 into r4, r5 and r6 at 20, 22 and
// 24; string_byte r11 of s2 at r4 at 26; string_slice s0 = s2[r4 ..< r5] at 28; string_decode r12 and string_next r13
// of s0 at r6 at 30 and 32; string_compare r14 = s1 < s2 at 34; copy_constant s3 at 36; move_record s2 = s1 at 38;
// string_length r15 of s1 at 40; load_frame r16 of s3's count at 41; and the return at 43: (12, 195, 233, 2, false, 0,
// 7). `drain(&text string) int32`: s0 at 0 a copy of its parameter at 2, its length at 4.

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint8_t STRING_INT32_BYTE = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t STRING_INT64_BYTE = static_cast<uint8_t>(type_t::int64);

    const uint32_t NAMED_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const hand_record_t STRING_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{NAMED_FIELDS, 2}}};
    // The empty string last, named by no word (rule 1, 06-2b: a word names a string that is not empty).
    const core::string_view_t STRING_TEXTS[] = {core::text("h\xc3\xa9llo"), core::text("ab"), core::text("")};
    // A constant's string word: 0 for "", else its index plus 1 (rule 1, 06-2b).
    const uint8_t FIRST_STRING_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t NAMED_BYTES[] = {2, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t STRING_CONSTANTS[] = {{0, {FIRST_STRING_BYTES, 8}}, {1, {NAMED_BYTES, 16}}};

    const type_t STRING_RESULTS[] = {type_t::int32, type_t::uint8, type_t::int32, type_t::int32, type_t::boolean, type_t::int32, type_t::int32};
    const bytecode::slot_t STRING_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 8}, {slot_kind_t::memory, 0, 16}, {slot_kind_t::memory, 1, 24}, {slot_kind_t::memory, 0, 40}};
    const instruction_t STRING_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 7, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::load_immediate, .a = 8, .b = STRING_INT64_BYTE, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_join, .a = 2, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::string_append, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 10, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 4, .b = STRING_INT32_BYTE, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 5, .b = STRING_INT32_BYTE, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = STRING_INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_byte, .a = 11, .b = 2, .c = 4, .d = 0, .word = 0},
        {.opcode = opcode_t::string_slice, .a = 0, .b = 2, .c = 0, .d = 0, .word = 4u | 5u << 8},
        {.opcode = opcode_t::string_decode, .a = 12, .b = 0, .c = 6, .d = 0, .word = 0},
        {.opcode = opcode_t::string_next, .a = 13, .b = 0, .c = 6, .d = 0, .word = 0},
        {.opcode = opcode_t::string_compare, .a = 14, .b = 1, .c = 2, .d = 0, .word = static_cast<uint32_t>(bytecode::string_condition_t::less) << 8},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::move_record, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_length, .a = 15, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 16, .b = STRING_INT32_BYTE, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::return_values, .a = 10, .b = 7, .c = 0, .d = 0, .word = 0},
    };

    const type_t DRAIN_PARAMETERS[] = {type_t::address};
    const bytecode::parameter_mode_t DRAIN_MODES[] = {bytecode::parameter_mode_t::reference};
    const type_t DRAIN_RESULTS[] = {type_t::int32};
    const bytecode::slot_t DRAIN_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::parameter, 0, 0}};
    const instruction_t DRAIN_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_length, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t STRING_MEMORY = {{STRING_RECORDS, 2}, {STRING_CONSTANTS, 2}, {STRING_TEXTS, 3}};
const hand_function_t STRING_FUNCTIONS[2] = {
    {.name = "main", .parameters = {}, .results = {STRING_RESULTS, 7}, .write_back_count = 0, .frame_size = 17, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {STRING_CODE, PYCO_SCRIPT_COUNT_OF(STRING_CODE)}, .name_range = {}, .modes = {}, .slots = {STRING_SLOTS, 5}, .memory_size = 48, .counted_first = 0, .counted_count = 5},
    {.name = "drain", .parameters = {DRAIN_PARAMETERS, 1}, .results = {DRAIN_RESULTS, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {DRAIN_CODE, PYCO_SCRIPT_COUNT_OF(DRAIN_CODE)}, .name_range = {}, .modes = {DRAIN_MODES, 1}, .slots = {DRAIN_SLOTS, 2}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
};

// ---- an array program (plans/005-data 06 R1) -----------------------------------------------------------------------
//
// Records: 0 a string; 1 []int32; 2 []string; 3 []bool; 4 [][]int32; 5 holder { []int32 values, int32 count }, 16
// bytes; 6 []holder. Strings: 0 "héllo", 1 "ab", 2 "a,b", 3 ",". Arrays, their bytes at 0, 16, 32, 32 and 48 of the
// section, 56 bytes: 0 [1, 2, 3] of int32; 1 ["héllo", "ab"]; 2 the empty []int32; 3 [array 0, array 2] of []int32; 4
// [true, false]. Constants: 0 holder { array 0, 3 } at 0; 1 the []int32 array 0 at 16; 2 "a,b" at 24; 3 "," at 32;
// 4 the [][]int32 array 3 at 40. `main`'s slots, every one counted: s0 and s1 []int32 at 0 and 8, s2 []string at 16,
// s3 holder at 24, s4 []holder at 40, s5 and s6 strings at 48 and 56, s7 [][]int32 at 64. It copies array 0 into s0
// and s1, pushes 7 onto s1 (a copy of the program's), measures it (4), loads s1[1] (2), stores 7 there, pops (7),
// slices s0 = s1[1 ..< 3] and stores 5 at s0[0] (the slice's copy), loads s1[1] again (7), pushes s3's holder onto
// s4, copies it out and in and pops it, measures s4 (0), splits "a,b" by "," into s2 and measures it (2), compares
// s0 with s1 (false), copies s7's element 0 into s1 and measures it (3), and appends s0's text form and, s1 zeroed,
// its empty one to s5 by format 0 (form 1, `[]int32`), "a,b[5, 3][]int32{}", and measures it (18):
// (4, 2, 7, 7, 0, 2, false, 3, 18).

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t INT32_ELEMENT[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t STRING_ELEMENT[] = {bytecode::RECORD_BASE + 0};
    const uint32_t BOOL_ELEMENT[] = {static_cast<uint32_t>(type_t::boolean)};
    const uint32_t ARRAY_ELEMENT[] = {bytecode::RECORD_BASE + 1};
    const uint32_t ARRAY_HOLDER_FIELDS[] = {bytecode::RECORD_BASE + 1, static_cast<uint32_t>(type_t::int32)};
    const uint32_t HOLDER_ELEMENT[] = {bytecode::RECORD_BASE + 5};
    const hand_record_t ARRAY_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                           {{INT32_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{STRING_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{BOOL_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{ARRAY_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{ARRAY_HOLDER_FIELDS, 2}},
                                           {{HOLDER_ELEMENT, 1}, bytecode::record_kind_t::array}};
    // The empty string last, named by no word (rule 1, 06-2b).
    const core::string_view_t ARRAY_TEXTS[] = {core::text("h\xc3\xa9llo"), core::text("ab"), core::text("a,b"), core::text(","), core::text("")};
    const uint8_t INT32_BYTES[] = {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0};
    // A constant's or a program array's element's word: 0 the empty one (array 2), else its index plus 1 (rule 1,
    // 06-2b).
    const uint8_t STRING_WORDS[] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ARRAY_WORDS[] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t BOOL_BYTES[] = {1, 0};
    const hand_array_t ARRAY_ARRAYS[] = {{static_cast<uint32_t>(type_t::int32), 3, {INT32_BYTES, 12}},
                                         {bytecode::RECORD_BASE + 0, 2, {STRING_WORDS, 16}},
                                         {static_cast<uint32_t>(type_t::int32), 0, {nullptr, 0}},
                                         {bytecode::RECORD_BASE + 1, 2, {ARRAY_WORDS, 16}},
                                         {static_cast<uint32_t>(type_t::boolean), 2, {BOOL_BYTES, 2}}};
    const uint8_t HOLDER_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ARRAY_0_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t STRING_2_WORD[] = {3, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t STRING_3_WORD[] = {4, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ARRAY_3_WORD[] = {4, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t ARRAY_CONSTANTS[] = {{5, {HOLDER_BYTES, 16}}, {1, {ARRAY_0_WORD, 8}}, {0, {STRING_2_WORD, 8}}, {0, {STRING_3_WORD, 8}}, {4, {ARRAY_3_WORD, 8}}};
    constexpr uint8_t ARRAY_INT32 = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t ARRAY_INT64 = static_cast<uint8_t>(type_t::int64);
    const type_t ARRAY_RESULTS[] = {type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::boolean, type_t::int32, type_t::int32};
    // Text forms: 0 int32's, 1 `[]int32`'s, its child form 0; format 0 of form 1 (plans/005-data 06 R12).
    const bytecode::text_child_input_t ARRAY_FORM_CHILDREN[] = {{{}, 0, 0}};
    const hand_text_form_t ARRAY_FORMS[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int32), {}}, {bytecode::text_kind_t::array, core::text("[]int32"), 1, {ARRAY_FORM_CHILDREN, 1}}};
    const hand_text_format_t ARRAY_FORMATS[] = {{1, {}}};
    const bytecode::slot_t ARRAY_SLOTS[] = {{slot_kind_t::memory, 1, 0},  {slot_kind_t::memory, 1, 8},  {slot_kind_t::memory, 2, 16}, {slot_kind_t::memory, 5, 24},
                                            {slot_kind_t::memory, 6, 40}, {slot_kind_t::memory, 0, 48}, {slot_kind_t::memory, 0, 56}, {slot_kind_t::memory, 4, 64}};
    const instruction_t ARRAY_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 48},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 56},
        {.opcode = opcode_t::address_of, .a = 7, .b = 0, .c = 0, .d = 0, .word = 64},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::copy, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 9, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::array_push, .a = 1, .b = 9, .c = ARRAY_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::array_length, .a = 10, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 11, .b = ARRAY_INT64, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::array_load, .a = 12, .b = 1, .c = 11, .d = 0, .word = ARRAY_INT32},
        {.opcode = opcode_t::array_store, .a = 9, .b = 1, .c = 11, .d = 0, .word = ARRAY_INT32},
        {.opcode = opcode_t::array_pop, .a = 13, .b = 1, .c = ARRAY_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 14, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 15, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::array_slice, .a = 0, .b = 1, .c = 0, .d = 0, .word = 14u | 15u << 8},
        {.opcode = opcode_t::load_immediate, .a = 16, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 17, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::array_store, .a = 17, .b = 0, .c = 16, .d = 0, .word = ARRAY_INT32},
        {.opcode = opcode_t::array_load, .a = 18, .b = 1, .c = 11, .d = 0, .word = ARRAY_INT32},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 4, .b = 0, .c = 0, .d = 0, .word = 6u << 8},
        {.opcode = opcode_t::array_push_record, .a = 4, .b = 3, .c = 0, .d = 0, .word = 5u << 8},
        {.opcode = opcode_t::array_load_record, .a = 3, .b = 4, .c = 16, .d = 0, .word = 5u << 8},
        {.opcode = opcode_t::array_store_record, .a = 3, .b = 4, .c = 16, .d = 0, .word = 5u << 8},
        {.opcode = opcode_t::array_pop_record, .a = 3, .b = 4, .c = 0, .d = 0, .word = 5u << 8},
        {.opcode = opcode_t::array_length, .a = 19, .b = 4, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 5, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::copy_constant, .a = 6, .b = 0, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::array_split, .a = 2, .b = 5, .c = 6, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::array_length, .a = 20, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::equal_records, .a = 21, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::copy_constant, .a = 7, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::array_load_record, .a = 1, .b = 7, .c = 16, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::array_length, .a = 22, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_call, .a = 5, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::string_call, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_length, .a = 31, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 23, .b = 10, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 24, .b = 12, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 25, .b = 13, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 26, .b = 18, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 27, .b = 19, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 28, .b = 20, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 29, .b = 21, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 30, .b = 22, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 23, .b = 9, .c = 0, .d = 0, .word = 0},
    };
} // namespace

// A shared array stored out of bounds (the auditor's addition at 06-1's design, R16): s0 the program's [1, 2, 3], 4
// pushed (its own copy, the run's), s1 a copy of it (its count 2), and r2 stored at s1[5]: `index_out_of_bounds`,
// decided before the copy the store would make, so a run allocator that refuses that copy changes no trap.
namespace
{
    const bytecode::slot_t BOUNDS_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 1, 8}};
    const type_t BOUNDS_RESULTS[] = {type_t::int32};
    const instruction_t BOUNDS_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = ARRAY_INT32, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::array_push, .a = 0, .b = 2, .c = ARRAY_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::copy, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 3, .b = ARRAY_INT64, .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::array_store, .a = 2, .b = 1, .c = 3, .d = 0, .word = ARRAY_INT32},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t ARRAY_MEMORY = {{ARRAY_RECORDS, 7}, {ARRAY_CONSTANTS, 5}, {ARRAY_TEXTS, 5}, {ARRAY_FORMS, 2}, {ARRAY_FORMATS, 1}, {ARRAY_ARRAYS, 5}};
const hand_function_t ARRAY_BOUNDS_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {BOUNDS_RESULTS, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {BOUNDS_CODE, PYCO_SCRIPT_COUNT_OF(BOUNDS_CODE)}, .name_range = {}, .modes = {}, .slots = {BOUNDS_SLOTS, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 2},
};
const hand_function_t ARRAY_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {ARRAY_RESULTS, 9}, .write_back_count = 0, .frame_size = 32, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {ARRAY_CODE, PYCO_SCRIPT_COUNT_OF(ARRAY_CODE)}, .name_range = {}, .modes = {}, .slots = {ARRAY_SLOTS, 8}, .memory_size = 72, .counted_first = 0, .counted_count = 8},
};

// ---- a map program (plans/005-data 07)
// -------------------------------------------------------------------------------
//
// Records: 0 a string; 1 [string: int32]; 2 the payload { int32 }; 3 ?int32; 4 []string; 5 []int32. Strings: 0 "ab", 1
// "c", 2 "" (named by no word). Map 0 ["ab": 3, "c": 5], its keys' words at 0 and its values at 16 of the maps' bytes,
// 24 bytes, made after no array. Constants: 0 the map 0 word, 1 the "c" word. `main`'s slots: s0 the map at 0, s1 a
// string at 8, s2 []string at 16, s3 []int32 at 24, counted; s4 ?int32 at 32. It copies map 0 into s0 and "c" into s1,
// looks "c" up (5), replaces its value by 7 (a copy of the program's), measures it (2), asks for "c" (true), takes its
// keys and its values and measures the values (2), finds the first live position (0) and its value (3), removes "c"
// (7), clears the map and measures it (0): (5, 2, true, 2, 0, 3, 7, 0). Its words: s0's lookup at 14, its load at 16,
// the insert at 20, the length at 22, `contains` at 24, `keys` at 26, `values` at 28, `map_next` at 33, `map_value_at`
// at 35, the removal at 37, the clear at 41 and the length at 43.

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t MAP_STRING_INT[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const uint32_t MAP_PAYLOAD[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t MAP_OPTIONAL[] = {bytecode::RECORD_BASE + 2};
    const uint32_t MAP_KEYS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t MAP_VALUES[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t MAP_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},   {{MAP_STRING_INT, 2}, bytecode::record_kind_t::map}, {{MAP_PAYLOAD, 1}},
                                         {{MAP_OPTIONAL, 1}, bytecode::record_kind_t::optional}, {{MAP_KEYS, 1}, bytecode::record_kind_t::array},       {{MAP_VALUES, 1}, bytecode::record_kind_t::array}};
    const core::string_view_t MAP_TEXTS[] = {core::text("ab"), core::text("c"), core::text("")};
    // The keys' words, "ab" and "c" (their indexes plus 1), then the values 3 and 5 from the next multiple of 8 (R15).
    const uint8_t MAP_0_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 5, 0, 0, 0};
    const hand_map_t MAP_MAPS[] = {{1, 2, {MAP_0_BYTES, 24}, 0}};
    const uint8_t MAP_0_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t MAP_C_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t MAP_CONSTANTS[] = {{1, {MAP_0_WORD, 8}}, {0, {MAP_C_WORD, 8}}};
    constexpr uint8_t MAP_INT32 = static_cast<uint8_t>(type_t::int32);
    const type_t MAP_RESULTS[] = {type_t::int32, type_t::int32, type_t::boolean, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32};
    const bytecode::slot_t MAP_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 0, 8}, {slot_kind_t::memory, 4, 16}, {slot_kind_t::memory, 5, 24}, {slot_kind_t::memory, 3, 32}};
    const instruction_t MAP_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::map_lookup, .a = 4, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_through, .a = 5, .b = 4, .c = MAP_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = MAP_INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::map_insert, .a = 0, .b = 1, .c = 6, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_length, .a = 7, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_contains, .a = 8, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_keys, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_values, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::array_length, .a = 9, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 10, .b = MAP_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::map_next, .a = 11, .b = 0, .c = 10, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_value_at, .a = 12, .b = 0, .c = 11, .d = 0, .word = MAP_INT32 | 1u << 8},
        {.opcode = opcode_t::map_remove, .a = 4, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_through, .a = 13, .b = 4, .c = MAP_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::map_clear, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_length, .a = 14, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::move, .a = 20, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 21, .b = 7, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 22, .b = 8, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 23, .b = 9, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 24, .b = 11, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 25, .b = 12, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 26, .b = 13, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 27, .b = 14, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 20, .b = 8, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t MAP_MEMORY = {.records = {MAP_RECORDS, 6}, .constants = {MAP_CONSTANTS, 2}, .strings = {MAP_TEXTS, 3}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {MAP_MAPS, 1}};
const hand_function_t MAP_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {MAP_RESULTS, 8}, .write_back_count = 0, .frame_size = 28, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MAP_CODE, PYCO_SCRIPT_COUNT_OF(MAP_CODE)}, .name_range = {}, .modes = {}, .slots = {MAP_SLOTS, 5}, .memory_size = 40, .counted_first = 0, .counted_count = 4},
};

// ---- a vector program (005/08) --------------------------------------------------------------------------------------

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t VECTOR_VEC3[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32)};
    const hand_record_t VECTOR_RECORDS[] = {{{VECTOR_VEC3, 3}, bytecode::record_kind_t::vector}, {{nullptr, 0}}};
    // A vec3 of 1.0s, a splat's program constant read in place (R23).
    const uint8_t VECTOR_ONES[] = {0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f};
    const hand_constant_t VECTOR_CONSTANTS[] = {{0, {VECTOR_ONES, 12}, {}}};
    const type_t VECTOR_RESULTS[] = {type_t::float32};
    const bytecode::slot_t VECTOR_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 16}, {slot_kind_t::memory, 0, 32}, {slot_kind_t::memory, 1, 44}};
    const instruction_t VECTOR_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 44},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::vector_add, .a = 0, .b = 1, .c = 2, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::load_through, .a = 3, .b = 0, .c = static_cast<uint8_t>(type_t::float32), .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t VECTOR_MEMORY = {.records = {VECTOR_RECORDS, 2}, .constants = {VECTOR_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}};
const hand_function_t VECTOR_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {VECTOR_RESULTS, 1}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {VECTOR_CODE, PYCO_SCRIPT_COUNT_OF(VECTOR_CODE)}, .name_range = {}, .modes = {}, .slots = {VECTOR_SLOTS, 4}, .memory_size = 45, .counted_first = 0, .counted_count = 0},
};

// ---- a matrix program (005/09-4, R26, AQ325) ------------------------------------------------------------------

// s0 a `quat` at 0, s1 a `vec3` at 16, s2 a `quat` at 32; each zeroed; r3 0.5; then at word 14 `matrix_math` writes
// `quat_axis_angle(s1, r3)` into s0, read back through r0. Constant 0 a `vec3` read in place (a `quat` has no place),
// for a destination made a constant's.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t MATRIX_VEC3[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32)};
    const uint32_t MATRIX_QUAT[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32),
                                    static_cast<uint32_t>(type_t::float32)};
    const hand_record_t MATRIX_RECORDS[] = {{{MATRIX_VEC3, 3}, bytecode::record_kind_t::vector}, {{MATRIX_QUAT, 4}, bytecode::record_kind_t::quaternion}, {{nullptr, 0}}};
    const uint8_t MATRIX_ONES[] = {0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f};
    const hand_constant_t MATRIX_CONSTANTS[] = {{0, {MATRIX_ONES, 12}, {}}};
    const type_t MATRIX_RESULTS[] = {type_t::float32};
    const bytecode::slot_t MATRIX_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 0, 16}, {slot_kind_t::memory, 1, 32}};
    const instruction_t MATRIX_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(type_t::float32), .c = 0, .d = 0, .word = 0x3f000000u},
        {.opcode = opcode_t::matrix_math, .a = 0, .b = 1, .c = 0, .d = 0, .word = 4u << 8 | 3u << 16 | static_cast<uint32_t>(core::matrix_function_t::quat_axis_angle) << 24},
        {.opcode = opcode_t::load_through, .a = 4, .b = 0, .c = static_cast<uint8_t>(type_t::float32), .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 4, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t MATRIX_MEMORY = {.records = {MATRIX_RECORDS, 3}, .constants = {MATRIX_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}};
const hand_function_t MATRIX_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {MATRIX_RESULTS, 1}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MATRIX_CODE, PYCO_SCRIPT_COUNT_OF(MATRIX_CODE)}, .name_range = {}, .modes = {}, .slots = {MATRIX_SLOTS, 3}, .memory_size = 48, .counted_first = 0, .counted_count = 0},
};

// ---- a strings program (005-data 10 R5) ----------------------------------------------------------------------------
//
// Records: 0 a string; 1 the `some` payload holding one; 2 the `?string`, 16 bytes; 3 `[]string`; 4 `[]uint8`; 5 the
// payload holding one int32; 6 the `?int32`, 8 bytes. Strings: 0 "ab", 1 ",". Arrays: 0 the `[]string` ["ab", ","], 1
// the `[]uint8` [104, 105]. Constants: 0 the string 0, 1 the string 1, 2 array 0, 3 array 1. `main`'s slots, the first
// seven counted: s0 a string at 0, s1 one at 8, s2 one at 16, s3 the `[]string` at 24, s4 the `[]uint8` at 32, s5 the
// `?string` at 40, s6 a `[]uint8` at 56, s7 the `?int32` at 64. Its words: address_of r0..r6 at 0 to 12; zero s0, s5
// and s6 at 14 to 18; copy_constant s1..s4 at 20 to 26; 2 into r7 at 28 and '.' into r8 at 30; then a `string_call` of
// each of 22's functions: `to_upper` of s1 into s0 at 32, `repeat` of s1 by r7 at 34, `join` of s3 by s2 at 36,
// `pad_left` of s1 to r7 by r8 at 38, `from_bytes` of s4 into s5 at 40, `to_bytes` of s1 into s6 at 42; address_of r9
// at 44 and s7 zeroed at 46, then `parse_int` of s1 as an int32 into s7 at 48 (10-2); the return at 50.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    const uint32_t STRINGS_HELD[] = {bytecode::RECORD_BASE + 0};
    const uint32_t STRINGS_SOME[] = {bytecode::RECORD_BASE + 1};
    const uint32_t STRINGS_TEXT_ELEMENT[] = {bytecode::RECORD_BASE + 0};
    const uint32_t STRINGS_BYTE_ELEMENT[] = {static_cast<uint32_t>(type_t::uint8)};
    const uint32_t STRINGS_INT_HELD[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t STRINGS_INT_SOME[] = {bytecode::RECORD_BASE + 5};
    const hand_record_t STRINGS_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                             {{STRINGS_HELD, 1}},
                                             {{STRINGS_SOME, 1}, bytecode::record_kind_t::optional},
                                             {{STRINGS_TEXT_ELEMENT, 1}, bytecode::record_kind_t::array},
                                             {{STRINGS_BYTE_ELEMENT, 1}, bytecode::record_kind_t::array},
                                             {{STRINGS_INT_HELD, 1}},
                                             {{STRINGS_INT_SOME, 1}, bytecode::record_kind_t::optional}};
    const core::string_view_t STRINGS_TEXTS[] = {core::text("ab"), core::text(",")};
    // A string's or an array's word: its index plus 1 (rule 1, 06-2b).
    const uint8_t STRINGS_PART_WORDS[] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t STRINGS_BYTE_VALUES[] = {104, 105};
    const hand_array_t STRINGS_ARRAYS[] = {{bytecode::RECORD_BASE + 0, 2, {STRINGS_PART_WORDS, 16}}, {static_cast<uint32_t>(type_t::uint8), 2, {STRINGS_BYTE_VALUES, 2}}};
    const uint8_t STRINGS_FIRST_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t STRINGS_SECOND_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t STRINGS_CONSTANTS[] = {{0, {STRINGS_FIRST_WORD, 8}}, {0, {STRINGS_SECOND_WORD, 8}}, {3, {STRINGS_FIRST_WORD, 8}}, {4, {STRINGS_SECOND_WORD, 8}}};
    const bytecode::slot_t STRINGS_SLOTS[] = {{slot_kind_t::memory, 0, 0},  {slot_kind_t::memory, 0, 8},  {slot_kind_t::memory, 0, 16}, {slot_kind_t::memory, 3, 24},
                                              {slot_kind_t::memory, 4, 32}, {slot_kind_t::memory, 2, 40}, {slot_kind_t::memory, 4, 56}, {slot_kind_t::memory, 6, 64}};
    constexpr uint32_t STRINGS_CALL_REPEAT = static_cast<uint32_t>(bytecode::built_in_t::repeat) | 7u << 8;
    constexpr uint32_t STRINGS_CALL_JOIN = static_cast<uint32_t>(bytecode::built_in_t::join) | 2u << 8;
    constexpr uint32_t STRINGS_CALL_PAD = static_cast<uint32_t>(bytecode::built_in_t::pad_left) | 7u << 8 | 8u << 16;
    constexpr uint32_t STRINGS_CALL_PARSE = static_cast<uint32_t>(bytecode::built_in_t::parse_int) | static_cast<uint32_t>(type_t::int32) << 8;
    const instruction_t STRINGS_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 56},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::zero, .a = 6, .b = 0, .c = 0, .d = 0, .word = 4u << 8},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::copy_constant, .a = 4, .b = 0, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::load_immediate, .a = 7, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::load_immediate, .a = 8, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = '.'},
        {.opcode = opcode_t::string_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::to_upper)},
        {.opcode = opcode_t::string_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = STRINGS_CALL_REPEAT},
        {.opcode = opcode_t::string_call, .a = 0, .b = 3, .c = 0, .d = 0, .word = STRINGS_CALL_JOIN},
        {.opcode = opcode_t::string_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = STRINGS_CALL_PAD},
        {.opcode = opcode_t::string_call, .a = 5, .b = 4, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::from_bytes)},
        {.opcode = opcode_t::string_call, .a = 6, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::to_bytes)},
        {.opcode = opcode_t::address_of, .a = 9, .b = 0, .c = 0, .d = 0, .word = 64},
        {.opcode = opcode_t::zero, .a = 9, .b = 0, .c = 0, .d = 0, .word = 6u << 8},
        {.opcode = opcode_t::string_call, .a = 9, .b = 1, .c = 0, .d = 0, .word = STRINGS_CALL_PARSE},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t STRINGS_MEMORY = {{STRINGS_RECORDS, 7}, {STRINGS_CONSTANTS, 4}, {STRINGS_TEXTS, 2}, {}, {}, {STRINGS_ARRAYS, 2}};
const hand_function_t STRINGS_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 10, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {STRINGS_CODE, PYCO_SCRIPT_COUNT_OF(STRINGS_CODE)}, .name_range = {}, .modes = {}, .slots = {STRINGS_SLOTS, 8}, .memory_size = 72, .counted_first = 0, .counted_count = 7},
};

// ---- a fixed program (005/06-2b) ------------------------------------------------------------------------------------

// s0 a `[4]int32` at 0, s1 a `point` at 16, s2 a `[3]point` at 24, s3 a `[]int32` at 48, counted. `main`: s0 zeroed, 7
// stored at s0[2] and loaded back (r3 7) at 8 and 10; s1 zeroed and its y 7, then s2 zeroed and filled with s1 at 22;
// s1's x 5, stored at s2[2] at 28; s2[0] loaded into s1 at 32; s2[2].x by its offset 16 (r8 5) at 34, s1.y (r9 7) at
// 36; s0 filled with 5 at 38 and s0[3] by its offset 12 (r10 5) at 40; a reference to s2[1] at 42 and its y (r12 7) at
// 44; s3 = s0[1 ..< 3] at 52 (AQ184) and its length (r22 2) at 54; returned (7, 5, 7, 5, 7, 2).
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint32_t FIXED_INT32 = static_cast<uint32_t>(type_t::int32);
    const uint32_t FIXED_INT32_ELEMENT[] = {FIXED_INT32};
    const uint32_t FIXED_POINT_FIELDS[] = {FIXED_INT32, FIXED_INT32};
    const uint32_t FIXED_POINT_ELEMENT[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t FIXED_RECORDS[] = {{{FIXED_INT32_ELEMENT, 1}, bytecode::record_kind_t::fixed, 4},
                                           {{FIXED_POINT_FIELDS, 2}},
                                           {{FIXED_POINT_ELEMENT, 1}, bytecode::record_kind_t::fixed, 3},
                                           {{FIXED_INT32_ELEMENT, 1}, bytecode::record_kind_t::array}};
    constexpr uint32_t FIXED_INT64 = static_cast<uint32_t>(type_t::int64);
    const type_t FIXED_RESULTS[] = {type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32};
    const bytecode::slot_t FIXED_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 16}, {slot_kind_t::memory, 2, 24}, {slot_kind_t::memory, 3, 48}};
    const instruction_t FIXED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = FIXED_INT32, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = FIXED_INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::fixed_store, .a = 2, .b = 0, .c = 1, .d = 0, .word = FIXED_INT32 | 0u << 8},
        {.opcode = opcode_t::fixed_load, .a = 3, .b = 0, .c = 1, .d = 0, .word = FIXED_INT32 | 0u << 8},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::zero, .a = 4, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::store_through, .a = 2, .b = 4, .c = FIXED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::fixed_fill_record, .a = 5, .b = 4, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = FIXED_INT32, .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::store_through, .a = 6, .b = 4, .c = FIXED_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::fixed_store_record, .a = 4, .b = 5, .c = 1, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_immediate, .a = 7, .b = FIXED_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::fixed_load_record, .a = 4, .b = 5, .c = 7, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_through, .a = 8, .b = 5, .c = FIXED_INT32, .d = 0, .word = 16},
        {.opcode = opcode_t::load_through, .a = 9, .b = 4, .c = FIXED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::fixed_fill, .a = 0, .b = 6, .c = 0, .d = 0, .word = FIXED_INT32 | 0u << 8},
        {.opcode = opcode_t::load_through, .a = 10, .b = 0, .c = FIXED_INT32, .d = 0, .word = 12},
        {.opcode = opcode_t::address_field, .a = 11, .b = 5, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::load_through, .a = 12, .b = 11, .c = FIXED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::address_of, .a = 19, .b = 0, .c = 0, .d = 0, .word = 48},
        {.opcode = opcode_t::load_immediate, .a = 20, .b = FIXED_INT64, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 21, .b = FIXED_INT64, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::fixed_slice, .a = 19, .b = 0, .c = 20, .d = 0, .word = 21u | 0u << 8},
        {.opcode = opcode_t::array_length, .a = 22, .b = 19, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 13, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 14, .b = 8, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 15, .b = 9, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 16, .b = 10, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 17, .b = 12, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 18, .b = 22, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 13, .b = 6, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t FIXED_MEMORY = {{FIXED_RECORDS, 4}, {}, {}, {}, {}, {}};
const hand_function_t FIXED_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {FIXED_RESULTS, 6}, .write_back_count = 0, .frame_size = 23, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {FIXED_CODE, PYCO_SCRIPT_COUNT_OF(FIXED_CODE)}, .name_range = {}, .modes = {}, .slots = {FIXED_SLOTS, 4}, .memory_size = 56, .counted_first = 3, .counted_count = 1},
};

// A fixed array filled with a counted element (005/06-2b): records 0 []int32 and 1 [3][]int32; s0 a []int32 at 0, s1
// the fixed array at 8, both counted. `main`: s0 zeroed and 7 pushed (the run's array, its count 1); s1 zeroed and
// filled with s0, each copy retained (its count 4); 8 pushed onto s0, a copy on write, so s1[2], reached by its
// offset, keeps one element: returned (1, 2). The compiler fills only with a constant, whose arrays and strings no
// count moves, so only a hand program reaches the fill's retain.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint32_t COUNTED_INT32 = static_cast<uint32_t>(type_t::int32);
    const uint32_t COUNTED_INT32_ELEMENT[] = {COUNTED_INT32};
    const uint32_t COUNTED_ARRAY_ELEMENT[] = {bytecode::RECORD_BASE + 0};
    const hand_record_t COUNTED_RECORDS[] = {{{COUNTED_INT32_ELEMENT, 1}, bytecode::record_kind_t::array}, {{COUNTED_ARRAY_ELEMENT, 1}, bytecode::record_kind_t::fixed, 3}};
    const type_t COUNTED_RESULTS[] = {type_t::int32, type_t::int32};
    const bytecode::slot_t COUNTED_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}};
    const instruction_t COUNTED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = COUNTED_INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::array_push, .a = 0, .b = 2, .c = COUNTED_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::fixed_fill_record, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 3, .b = COUNTED_INT32, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::array_push, .a = 0, .b = 3, .c = COUNTED_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::address_field, .a = 4, .b = 1, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::array_length, .a = 5, .b = 4, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_length, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 5, .b = 2, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t FIXED_COUNTED_MEMORY = {{COUNTED_RECORDS, 2}, {}, {}, {}, {}, {}};
const hand_function_t FIXED_COUNTED_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {COUNTED_RESULTS, 2}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {COUNTED_CODE, PYCO_SCRIPT_COUNT_OF(COUNTED_CODE)}, .name_range = {}, .modes = {}, .slots = {COUNTED_SLOTS, 2}, .memory_size = 32, .counted_first = 0, .counted_count = 2},
};

// ---- a fixed array's place pinned (005/06 R43, the counts' own-count answer) ----------------------------------------

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint32_t PINNED_INT32 = static_cast<uint32_t>(type_t::int32);
    const uint32_t PINNED_POINT[] = {PINNED_INT32, PINNED_INT32};
    const uint32_t PINNED_POINTS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t PINNED_BIN[] = {bytecode::RECORD_BASE + 1, PINNED_INT32};
    const uint32_t PINNED_BINS[] = {bytecode::RECORD_BASE + 2};
    const hand_record_t PINNED_RECORDS[] = {{{PINNED_POINT, 2}}, {{PINNED_POINTS, 1}, bytecode::record_kind_t::array}, {{PINNED_BIN, 2}}, {{PINNED_BINS, 1}, bytecode::record_kind_t::fixed, 2}};
    const type_t PINNED_RESULTS[] = {type_t::int32};
    const bytecode::slot_t PINNED_SLOTS[] = {{slot_kind_t::memory, 3, 0}, {slot_kind_t::memory, 3, 32}, {slot_kind_t::memory, 0, 64}};
    const instruction_t PINNED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_of, .a = 7, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::zero, .a = 7, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 64},
        {.opcode = opcode_t::zero, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = PINNED_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::fixed_element_mutable, .a = 3, .b = 0, .c = 2, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_field, .a = 4, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_push_record, .a = 4, .b = 6, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::array_element_mutable, .a = 5, .b = 4, .c = 2, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = PINNED_INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::store_through, .a = 1, .b = 7, .c = PINNED_INT32, .d = 0, .word = 24},
        {.opcode = opcode_t::address_field, .a = 6, .b = 7, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::store_through, .a = 1, .b = 6, .c = PINNED_INT32, .d = 0, .word = 8},
        {.opcode = opcode_t::store_through, .a = 1, .b = 5, .c = PINNED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::load_through, .a = 1, .b = 5, .c = PINNED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t FIXED_PINNED_MEMORY = {{PINNED_RECORDS, 4}, {}, {}, {}, {}, {}};
const hand_function_t FIXED_PINNED_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {PINNED_RESULTS, 1}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {PINNED_CODE, PYCO_SCRIPT_COUNT_OF(PINNED_CODE)}, .name_range = {}, .modes = {}, .slots = {PINNED_SLOTS, 3}, .memory_size = 72, .counted_first = 0, .counted_count = 2},
};

// ---- a case made of a payload holding a pinned array (005/06 AQ214) -------------------------------------------------

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint32_t CASED_INT32 = static_cast<uint32_t>(type_t::int32);
    const uint32_t CASED_POINT[] = {CASED_INT32, CASED_INT32};
    const uint32_t CASED_POINTS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t CASED_PAYLOAD[] = {bytecode::RECORD_BASE + 1};
    const uint32_t CASED_CASES[] = {bytecode::RECORD_BASE + 2};
    const hand_record_t CASED_RECORDS[] = {{{CASED_POINT, 2}}, {{CASED_POINTS, 1}, bytecode::record_kind_t::array}, {{CASED_PAYLOAD, 1}}, {{CASED_CASES, 1}, bytecode::record_kind_t::enumeration}};
    const type_t CASED_RESULTS[] = {type_t::int32};
    const bytecode::slot_t CASED_SLOTS[] = {{slot_kind_t::memory, 2, 0}, {slot_kind_t::memory, 2, 8}, {slot_kind_t::memory, 3, 16}, {slot_kind_t::memory, 0, 32}};
    const instruction_t CASED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::zero, .a = 6, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_of, .a = 7, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::zero, .a = 7, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::address_field, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_push_record, .a = 2, .b = 7, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 3, .b = CASED_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_element_mutable, .a = 4, .b = 2, .c = 3, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::make_case, .a = 6, .b = 1, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_immediate, .a = 5, .b = CASED_INT32, .c = 0, .d = 0, .word = 9},
        {.opcode = opcode_t::store_through, .a = 5, .b = 4, .c = CASED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::load_through, .a = 5, .b = 4, .c = CASED_INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t CASE_PINNED_MEMORY = {{CASED_RECORDS, 4}, {}, {}, {}, {}, {}};
const hand_function_t CASE_PINNED_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {CASED_RESULTS, 1}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {CASED_CODE, PYCO_SCRIPT_COUNT_OF(CASED_CODE)}, .name_range = {}, .modes = {}, .slots = {CASED_SLOTS, 4}, .memory_size = 40, .counted_first = 0, .counted_count = 3},
};

// ---- a methods program (005/06-2c) ----------------------------------------------------------------------------------

// Records: 0 []int32; 1 point { int32 x, int32 y }; 2 []point; 3 { int32 } and 4 ?int32 over it; 5 { point } and 6
// ?point over it; 7 [4]int32. Slots: s0 []int32 at 0, s1 []point at 8, s2 []int32 at 16, counted; s3 point at 24, s4
// ?int32 at 32, s5 ?point at 40, s6 [4]int32 at 56. `main`: s0 gets 5, 3, 9; insert 7 before an int64 index 1
// ([5, 7, 3, 9]); remove at a uint8 0 (r13 5; [7, 3, 9]); swap 0 and 2 ([9, 3, 7]); reserve a uint32 10; contains 3
// (r18 true); index_of 7 into s4 (r21 2); reversed into s2 ([7, 3, 9]); sort ([3, 7, 9]); s0[0] (r23 3) and s2[0] (r25
// 7). s1 gets point { 4 }, then point { 8 } inserted at 0; last into s5 (r28 4); remove_record at 0 into s3 (r30 8);
// clear, its length (r31 0). s6 [0, 6, 0, 2]: contains 6 (r35 true), index_of 2 into s4 (r37 3), swap 0 and 3
// ([2, 6, 0, 0]), reversed into itself ([0, 0, 6, 2], r41 0), sort ([0, 0, 2, 6], r43 6); s0's length (r44 3).
// Returned (5, true, 2, 3, 7, 4, 8, 0, true, 3, 0, 6, 3).
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint32_t METHOD_INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint8_t METHOD_INT32_BYTE = static_cast<uint8_t>(type_t::int32);
    const uint32_t METHOD_INT32_ELEMENT[] = {METHOD_INT32};
    const uint32_t METHOD_POINT_FIELDS[] = {METHOD_INT32, METHOD_INT32};
    const uint32_t METHOD_POINT_ELEMENT[] = {bytecode::RECORD_BASE + 1};
    const uint32_t METHOD_INT_PAYLOAD[] = {bytecode::RECORD_BASE + 3};
    const uint32_t METHOD_POINT_PAYLOAD[] = {bytecode::RECORD_BASE + 5};
    const hand_record_t METHOD_RECORDS[] = {{{METHOD_INT32_ELEMENT, 1}, bytecode::record_kind_t::array},
                                            {{METHOD_POINT_FIELDS, 2}},
                                            {{METHOD_POINT_ELEMENT, 1}, bytecode::record_kind_t::array},
                                            {{METHOD_INT32_ELEMENT, 1}},
                                            {{METHOD_INT_PAYLOAD, 1}, bytecode::record_kind_t::optional},
                                            {{METHOD_POINT_ELEMENT, 1}},
                                            {{METHOD_POINT_PAYLOAD, 1}, bytecode::record_kind_t::optional},
                                            {{METHOD_INT32_ELEMENT, 1}, bytecode::record_kind_t::fixed, 4}};
    const type_t METHOD_RESULTS[] = {type_t::int32, type_t::boolean, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32,
                                     type_t::int32, type_t::boolean, type_t::int32, type_t::int32, type_t::int32, type_t::int32};
    const bytecode::slot_t METHOD_SLOTS[] = {{slot_kind_t::memory, 0, 0},  {slot_kind_t::memory, 2, 8},  {slot_kind_t::memory, 0, 16}, {slot_kind_t::memory, 1, 24},
                                             {slot_kind_t::memory, 4, 32}, {slot_kind_t::memory, 6, 40}, {slot_kind_t::memory, 7, 56}};
    constexpr uint32_t REMOVE = static_cast<uint32_t>(bytecode::array_method_t::remove);
    constexpr uint32_t REMOVE_RECORD = static_cast<uint32_t>(bytecode::array_method_t::remove_record);
    constexpr uint32_t SWAP = static_cast<uint32_t>(bytecode::array_method_t::swap);
    constexpr uint32_t CONTAINS = static_cast<uint32_t>(bytecode::array_method_t::contains);
    constexpr uint32_t INDEX_OF = static_cast<uint32_t>(bytecode::array_method_t::index_of);
    constexpr uint32_t REVERSED = static_cast<uint32_t>(bytecode::array_method_t::reversed);
    constexpr uint32_t SORT = static_cast<uint32_t>(bytecode::array_method_t::sort);
    constexpr uint32_t LAST = static_cast<uint32_t>(bytecode::array_method_t::last);
    constexpr uint32_t CLEAR = static_cast<uint32_t>(bytecode::array_method_t::clear);
    const instruction_t METHOD_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::zero, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::zero, .a = 4, .b = 0, .c = 0, .d = 0, .word = 4u << 8},
        {.opcode = opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = 6u << 8},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 56},
        {.opcode = opcode_t::zero, .a = 6, .b = 0, .c = 0, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::load_immediate, .a = 10, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::array_push, .a = 0, .b = 10, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 10, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::array_push, .a = 0, .b = 10, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 10, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 9},
        {.opcode = opcode_t::array_push, .a = 0, .b = 10, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 11, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::load_immediate, .a = 12, .b = static_cast<uint8_t>(type_t::int64), .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::array_insert, .a = 0, .b = 11, .c = 12, .d = 0, .word = METHOD_INT32 << 8},
        {.opcode = opcode_t::load_immediate, .a = 14, .b = static_cast<uint8_t>(type_t::uint8), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_call, .a = 13, .b = 0, .c = 0, .d = 0, .word = REMOVE | 14u << 8 | METHOD_INT32 << 16},
        {.opcode = opcode_t::load_immediate, .a = 15, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 16, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::array_call, .a = 0, .b = 15, .c = 0, .d = 0, .word = SWAP | 16u << 8},
        {.opcode = opcode_t::load_immediate, .a = 17, .b = static_cast<uint8_t>(type_t::uint32), .c = 0, .d = 0, .word = 10},
        {.opcode = opcode_t::array_reserve, .a = 0, .b = 17, .c = 0, .d = 0, .word = bytecode::RESERVE_UNSIGNED | METHOD_INT32 << 8},
        {.opcode = opcode_t::load_immediate, .a = 19, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::array_call, .a = 18, .b = 0, .c = 0, .d = 0, .word = CONTAINS | 19u << 8},
        {.opcode = opcode_t::load_immediate, .a = 20, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::array_call, .a = 4, .b = 0, .c = 0, .d = 0, .word = INDEX_OF | 20u << 8},
        {.opcode = opcode_t::load_through, .a = 21, .b = 4, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::array_call, .a = 2, .b = 0, .c = 0, .d = 0, .word = REVERSED},
        {.opcode = opcode_t::array_call, .a = 0, .b = 0, .c = 0, .d = 0, .word = SORT},
        {.opcode = opcode_t::load_immediate, .a = 22, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_load, .a = 23, .b = 0, .c = 22, .d = 0, .word = METHOD_INT32},
        {.opcode = opcode_t::array_load, .a = 25, .b = 2, .c = 22, .d = 0, .word = METHOD_INT32},
        {.opcode = opcode_t::load_immediate, .a = 26, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::store_through, .a = 26, .b = 3, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::array_push_record, .a = 1, .b = 3, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 26, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::store_through, .a = 26, .b = 3, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::array_insert_record, .a = 1, .b = 3, .c = 22, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::array_call, .a = 5, .b = 1, .c = 0, .d = 0, .word = LAST | 6u << 8},
        {.opcode = opcode_t::load_through, .a = 28, .b = 5, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::array_call, .a = 3, .b = 1, .c = 0, .d = 0, .word = REMOVE_RECORD | 22u << 8},
        {.opcode = opcode_t::load_through, .a = 30, .b = 3, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::array_call, .a = 1, .b = 0, .c = 0, .d = 0, .word = CLEAR},
        {.opcode = opcode_t::array_length, .a = 31, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 32, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 6},
        {.opcode = opcode_t::load_immediate, .a = 33, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::fixed_store, .a = 32, .b = 6, .c = 33, .d = 0, .word = METHOD_INT32 | 7u << 8},
        {.opcode = opcode_t::load_immediate, .a = 32, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::load_immediate, .a = 33, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::fixed_store, .a = 32, .b = 6, .c = 33, .d = 0, .word = METHOD_INT32 | 7u << 8},
        {.opcode = opcode_t::load_immediate, .a = 34, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 6},
        {.opcode = opcode_t::fixed_contains, .a = 35, .b = 6, .c = 34, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::load_immediate, .a = 36, .b = METHOD_INT32_BYTE, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::fixed_index_of, .a = 4, .b = 6, .c = 36, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::load_through, .a = 37, .b = 4, .c = METHOD_INT32_BYTE, .d = 0, .word = 0},
        {.opcode = opcode_t::fixed_swap, .a = 6, .b = 22, .c = 33, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::fixed_reversed, .a = 6, .b = 6, .c = 0, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::fixed_load, .a = 41, .b = 6, .c = 22, .d = 0, .word = METHOD_INT32 | 7u << 8},
        {.opcode = opcode_t::fixed_sort, .a = 6, .b = 0, .c = 0, .d = 0, .word = 7u << 8},
        {.opcode = opcode_t::fixed_load, .a = 43, .b = 6, .c = 33, .d = 0, .word = METHOD_INT32 | 7u << 8},
        {.opcode = opcode_t::array_length, .a = 44, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 50, .b = 13, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 51, .b = 18, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 52, .b = 21, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 53, .b = 23, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 54, .b = 25, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 55, .b = 28, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 56, .b = 30, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 57, .b = 31, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 58, .b = 35, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 59, .b = 37, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 60, .b = 41, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 61, .b = 43, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 62, .b = 44, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 50, .b = 13, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t METHOD_MEMORY = {{METHOD_RECORDS, 8}, {}, {}, {}, {}, {}};
const hand_function_t METHOD_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {METHOD_RESULTS, 13}, .write_back_count = 0, .frame_size = 63, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {METHOD_CODE, PYCO_SCRIPT_COUNT_OF(METHOD_CODE)}, .name_range = {}, .modes = {}, .slots = {METHOD_SLOTS, 7}, .memory_size = 72, .counted_first = 0, .counted_count = 3},
};

// ---- a text program (plans/005-data 05 R25, R27) -------------------------------------------------------------------
//
// Records: 0 a string; 1 point { int32 x, string name }, 16 bytes; 2 circle { float64 radius } and 3 dot {}, the
// payloads of 4 shape { circle, dot }, 16 bytes; 5 the payload { int32 } of 6 ?int32, 8 bytes. Strings: 0 `a"b`, 1
// TEXT_EXPECTED. Constants: 0 point { 7, string 0 }; 1 shape.circle(2.5); 2 some(5); 3 the string 1. Forms: 0 int32,
// 1 string, 2 point, 3 float64, 4 circle's payload, 5 dot's, 6 shape, 7 ?int32, 8 level { low = 0, high = 5 } over
// int32, 9 meters over float64. Formats: 0 point, 1 shape, 2 ?int32, 3 int32 `05x`, 4 level, 5 meters. `main`'s slots,
// the first three counted: s0 a string at 0, s1 point at 8, s2 a string at 24, s3 shape at 32 and s4 ?int32 at 48.
// Its words: address_of r0..r4 at 0 to 8; zero s0 at 10; copy_constant s1, s2, s3 and s4 at 12 to 18; string_call r0
// of r1, r3 and r4 by formats 0, 1 and 2 at 20, 22 and 24; 255 into r5 at 26 and its call by format 3 at 28; 5 into r6
// at 30 and its call by format 4 at 32; 2.5 into r7 at 34 and its call by format 5 at 36; equal_records r8 = s0 == s2
// at 38; string_length r9 of s0 at 40; then 10's methods (005/05-2): s2 made " \tab c\n" at 41, r16 s5's address at
// 43, a ?int32 at 56, r10 whether s0 contains s2, r11 whether s0 starts with itself, r12 whether s2 ends with itself,
// s5 s0's offset in itself, its value and presence loaded into r13 and r14, s2 trimmed in place and its length into
// r15; the return at 60: (true, its length, false, true, true, 0, 1, 4).

const char TEXT_EXPECTED[] = "point { .x = 7, .name = \"a\\\"b\" }shape.circle(2.5)5000fflevel.highmeters(2.5)";

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::text_kind_t;
    using bytecode::type_t;

    constexpr uint32_t TEXT_INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint32_t TEXT_FLOAT64 = static_cast<uint32_t>(type_t::float64);

    const uint32_t TEXT_POINT_FIELDS[] = {TEXT_INT32, bytecode::RECORD_BASE + 0};
    const uint32_t TEXT_CIRCLE_FIELDS[] = {TEXT_FLOAT64};
    const uint32_t TEXT_SHAPE_FIELDS[] = {bytecode::RECORD_BASE + 2, bytecode::RECORD_BASE + 3};
    const uint32_t TEXT_INT_FIELDS[] = {TEXT_INT32};
    const uint32_t TEXT_OPTIONAL_FIELDS[] = {bytecode::RECORD_BASE + 5};
    const uint32_t TEXT_VEC2_FIELDS[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32)};
    const hand_record_t TEXT_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                          {{TEXT_POINT_FIELDS, 2}},
                                          {{TEXT_CIRCLE_FIELDS, 1}},
                                          {{nullptr, 0}},
                                          {{TEXT_SHAPE_FIELDS, 2}, bytecode::record_kind_t::enumeration},
                                          {{TEXT_INT_FIELDS, 1}},
                                          {{TEXT_OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional},
                                          {{TEXT_VEC2_FIELDS, 2}, bytecode::record_kind_t::vector}};
    const core::string_view_t TEXT_STRINGS[] = {core::text("a\"b"), {.data = TEXT_EXPECTED, .length = sizeof(TEXT_EXPECTED) - 1}, core::text(" \tab c\n")};
    // String words: 0 for "", else the string's index plus 1 (rule 1, 06-2b).
    const uint8_t TEXT_POINT_BYTES[] = {7, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t TEXT_SHAPE_BYTES[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0x40};
    const uint8_t TEXT_SOME_BYTES[] = {5, 0, 0, 0, 1, 0, 0, 0};
    const uint8_t TEXT_EXPECTED_BYTES[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t TEXT_BLANKS_BYTES[] = {3, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t TEXT_CONSTANTS[] = {{1, {TEXT_POINT_BYTES, 16}}, {4, {TEXT_SHAPE_BYTES, 16}}, {6, {TEXT_SOME_BYTES, 8}}, {0, {TEXT_EXPECTED_BYTES, 8}}, {0, {TEXT_BLANKS_BYTES, 8}}};

    const bytecode::text_child_input_t TEXT_POINT_CHILDREN[] = {{core::text("x"), 0, 0}, {core::text("name"), 1, 0}};
    const bytecode::text_child_input_t TEXT_CIRCLE_CHILDREN[] = {{{}, 3, 0}};
    const bytecode::text_child_input_t TEXT_SHAPE_CHILDREN[] = {{core::text("circle"), 4, 0}, {core::text("dot"), 5, 0}};
    const bytecode::text_child_input_t TEXT_OPTIONAL_CHILDREN[] = {{{}, 0, 0}};
    const bytecode::text_child_input_t TEXT_LEVEL_CHILDREN[] = {{core::text("low"), 0, 0}, {core::text("high"), 0, 5}};
    const bytecode::text_child_input_t TEXT_VEC2_CHILDREN[] = {{{}, 10, 0}, {{}, 10, 0}};
    const hand_text_form_t TEXT_FORMS[] = {
        {text_kind_t::scalar, {}, TEXT_INT32, {}},
        {text_kind_t::string, {}, 0, {}},
        {text_kind_t::structure, core::text("point"), 1, {TEXT_POINT_CHILDREN, 2}},
        {text_kind_t::scalar, {}, TEXT_FLOAT64, {}},
        {text_kind_t::payload, {}, 2, {TEXT_CIRCLE_CHILDREN, 1}},
        {text_kind_t::payload, {}, 3, {}},
        {text_kind_t::cases, core::text("shape"), 4, {TEXT_SHAPE_CHILDREN, 2}},
        {text_kind_t::optional, {}, 6, {TEXT_OPTIONAL_CHILDREN, 1}},
        {text_kind_t::enumeration, core::text("level"), TEXT_INT32, {TEXT_LEVEL_CHILDREN, 2}},
        {text_kind_t::distinct, core::text("meters"), 3, {}},
        {text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::float32), {}},
        {text_kind_t::vector, core::text("vec2"), 7, {TEXT_VEC2_CHILDREN, 2}}, // 005/08 R14: its format takes no part
    };
    const hand_text_format_t TEXT_FORMATS[] = {
        {2, {}},
        {6, {}},
        {7, {}},
        {0, {.zero_pad = true, .has_width = true, .has_precision = false, .letter = core::specifier_letter_t::hexadecimal, .width = 5, .precision = 0, .padding_end = 0, .precision_end = 0}},
        {8, {}},
        {9, {}},
        {11, {}},
    };

    const uint64_t TEXT_POOL[] = {0x4004000000000000ull}; // 2.5
    const type_t TEXT_RESULTS[] = {type_t::boolean, type_t::int32, type_t::boolean, type_t::boolean, type_t::boolean, type_t::int32, type_t::uint8, type_t::int32};
    const bytecode::slot_t TEXT_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}, {slot_kind_t::memory, 0, 24}, {slot_kind_t::memory, 4, 32}, {slot_kind_t::memory, 6, 48}, {slot_kind_t::memory, 6, 56}};
    constexpr uint32_t TEXT_CALL = static_cast<uint32_t>(bytecode::built_in_t::text);
    const instruction_t TEXT_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 32},
        {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 48},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 2, .b = 0, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::copy_constant, .a = 4, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::string_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = TEXT_CALL | 0u << 8},
        {.opcode = opcode_t::string_call, .a = 0, .b = 3, .c = 0, .d = 0, .word = TEXT_CALL | 1u << 8},
        {.opcode = opcode_t::string_call, .a = 0, .b = 4, .c = 0, .d = 0, .word = TEXT_CALL | 2u << 8},
        {.opcode = opcode_t::load_immediate, .a = 5, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 255},
        {.opcode = opcode_t::string_call, .a = 0, .b = 5, .c = 0, .d = 0, .word = TEXT_CALL | 3u << 8},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::string_call, .a = 0, .b = 6, .c = 0, .d = 0, .word = TEXT_CALL | 4u << 8},
        {.opcode = opcode_t::load_constant, .a = 7, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_call, .a = 0, .b = 7, .c = 0, .d = 0, .word = TEXT_CALL | 5u << 8},
        {.opcode = opcode_t::equal_records, .a = 8, .b = 0, .c = 2, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 9, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 2, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::address_of, .a = 16, .b = 0, .c = 0, .d = 0, .word = 56},
        {.opcode = opcode_t::string_call, .a = 10, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::contains) | 2u << 8},
        {.opcode = opcode_t::string_call, .a = 11, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::starts_with) | 0u << 8},
        {.opcode = opcode_t::string_call, .a = 12, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::ends_with) | 2u << 8},
        {.opcode = opcode_t::string_call, .a = 16, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::find) | 0u << 8},
        {.opcode = opcode_t::load_frame, .a = 13, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 56},
        {.opcode = opcode_t::load_frame, .a = 14, .b = static_cast<uint8_t>(type_t::uint8), .c = 0, .d = 0, .word = 60},
        {.opcode = opcode_t::string_call, .a = 2, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::trim)},
        {.opcode = opcode_t::string_length, .a = 15, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 8, .b = 8, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t TEXT_MEMORY = {{TEXT_RECORDS, 8}, {TEXT_CONSTANTS, 5}, {TEXT_STRINGS, 3}, {TEXT_FORMS, 12}, {TEXT_FORMATS, 7}};
const hand_function_t TEXT_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {TEXT_RESULTS, 8}, .write_back_count = 0, .frame_size = 17, .constants = {TEXT_POOL, 1}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {TEXT_CODE, PYCO_SCRIPT_COUNT_OF(TEXT_CODE)}, .name_range = {}, .modes = {}, .slots = {TEXT_SLOTS, 6}, .memory_size = 64, .counted_first = 0, .counted_count = 3},
};

// plans/005-data 05 R28: a trap's message over the text program's memory. 0 makes the string slot the text program's
// constant 4, " \tab c\n", and traps with assertion_failed and it as its message; 1 traps with division_by_zero, which
// carries no message (trap_code); 2 names an int32 register for the message (a string slot's reference).
namespace
{
    const bytecode::slot_t MESSAGE_SLOTS[] = {{slot_kind_t::memory, 0, 0}};
    constexpr uint8_t MESSAGE_ASSERTION = static_cast<uint8_t>(bytecode::trap_t::assertion_failed);
    const instruction_t MESSAGE_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::trap_message, .a = MESSAGE_ASSERTION, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t MESSAGE_OTHER_TRAP[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::trap_message, .a = static_cast<uint8_t>(bytecode::trap_t::division_by_zero), .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t MESSAGE_OF_AN_INT[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 5},
        {.opcode = opcode_t::trap_message, .a = MESSAGE_ASSERTION, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const char MESSAGE_EXPECTED[] = " \tab c\n";
const hand_function_t MESSAGE_FUNCTIONS[3] = {
    {.name = "fails", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MESSAGE_CODE, PYCO_SCRIPT_COUNT_OF(MESSAGE_CODE)}, .name_range = {}, .modes = {}, .slots = {MESSAGE_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    {.name = "fails", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MESSAGE_OTHER_TRAP, PYCO_SCRIPT_COUNT_OF(MESSAGE_OTHER_TRAP)}, .name_range = {}, .modes = {}, .slots = {MESSAGE_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    {.name = "fails", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {MESSAGE_OF_AN_INT, PYCO_SCRIPT_COUNT_OF(MESSAGE_OF_AN_INT)}, .name_range = {}, .modes = {}, .slots = {MESSAGE_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
};

// ---- a function value program (plans/006-abstraction 01 R1, R5, R17; AQ381) ----------------------------------------
//
// Records: 0 captures { int32 }, 4 bytes; 1 a function value of signature 0, `function(int32) int32`, 16 bytes.
// `twice(x int32) int32`: x + x, a module function's value. `add_captured(x int32, &captures) int32`: x + its captures'
// int32, an inline function's, its captures slot its last. `apply(v int32, &f function(int32) int32) int32`: f(v), a
// value called through its parameter, `d` its parameter's register, below the window. `main() (int32, int32, int32)`:
// s0 a function value at 0, s1 captures at 16. twice made and called by `main` itself (`d` = r0, below the window): 40;
// s1 = {2}, add_captured made with s1 and passed to apply(20): 22; then a loop of three turns, each making add_captured
// with s1 again in its own block and calling it with the turn's index, its captures filled once before the loop (AQ381:
// a made value is consumed by its call, so a value a frame calls at every turn is made at every turn), summed: 2 + 3 +
// 4 = 9. So (40, 22, 9).

namespace
{
    constexpr uint8_t FN_INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t FN_CAPTURES_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t FN_RECORDS[] = {{{FN_CAPTURES_FIELDS, 1}}, {{}, bytecode::record_kind_t::function, 0}};
    const type_t FN_ONE_INT[] = {type_t::int32};
    const type_t FN_INT_AND_ADDRESS[] = {type_t::int32, type_t::address};
    const bytecode::parameter_mode_t FN_VALUE_MODE[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t FN_VALUE_AND_READ[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::reference};
    // Signature 1, `function(int32, &captures) int32`, no record's: a signature slot for the bytecode fuzz's mutations
    // (Q11), which nothing here calls.
    const bytecode::slot_t FN_SIGNATURE_SLOTS[] = {{slot_kind_t::parameter, 0, 0}};
    const bytecode::signature_t FN_SIGNATURES[] = {{.parameters = {FN_ONE_INT, 1}, .modes = {FN_VALUE_MODE, 1}, .results = {FN_ONE_INT, 1}, .write_back_count = 0, .slots = {}},
                                                   {.parameters = {FN_INT_AND_ADDRESS, 2}, .modes = {FN_VALUE_AND_READ, 2}, .results = {FN_ONE_INT, 1}, .write_back_count = 0, .slots = {FN_SIGNATURE_SLOTS, 1}}};
    const type_t FN_THREE_INTS[] = {type_t::int32, type_t::int32, type_t::int32};

    constexpr instruction_t _fn(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
    }

    // twice (function 1), add_captured (2), apply (3).
    const instruction_t FN_TWICE_CODE[] = {_fn(opcode_t::add_int32, 1, 0, 0, 0, 0), _fn(opcode_t::return_values, 1, 1, 0, 0, 0)};
    const bytecode::slot_t FN_CAPTURED_SLOTS[] = {{slot_kind_t::captures, 0, 0}};
    const instruction_t FN_CAPTURED_CODE[] = {_fn(opcode_t::load_through, 2, 1, FN_INT32, 0, 0), _fn(opcode_t::add_int32, 3, 0, 2, 0, 0), _fn(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const bytecode::slot_t FN_APPLY_SLOTS[] = {{slot_kind_t::parameter, 1, 0}};
    const instruction_t FN_APPLY_CODE[] = {_fn(opcode_t::move, 2, 0, 0, 0, 0), _fn(opcode_t::call_function, 2, 1, 1, 1, 0 << 8), _fn(opcode_t::return_values, 2, 1, 0, 0, 0)};

    // main (function 0): its rows by index as the header gives them; the loop's back edge from row 24 (word 41) to its
    // step, row 18 (word 32): an offset of 32 - 43.
    const bytecode::slot_t FN_MAIN_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 0, 16}};
    const instruction_t FN_MAIN_CODE[] = {
        _fn(opcode_t::address_of, 0, 0, 0, 0, 0),                // 0: r0 = &s0
        _fn(opcode_t::function_make, 0, 0, 0, 0, 1),             // 1: s0 = twice
        _fn(opcode_t::load_immediate, 1, FN_INT32, 0, 0, 20),    // 2
        _fn(opcode_t::move, 2, 1, 0, 0, 0),                      // 3
        _fn(opcode_t::call_function, 2, 1, 1, 0, 0 << 8),        // 4: r2 = s0(20), d = r0
        _fn(opcode_t::move, 4, 2, 0, 0, 0),                      // 5: r4 = 40
        _fn(opcode_t::address_of, 5, 0, 0, 0, 16),               // 6: r5 = &s1
        _fn(opcode_t::zero, 5, 0, 0, 0, 0 << 8),                 // 7
        _fn(opcode_t::load_immediate, 6, FN_INT32, 0, 0, 2),     // 8
        _fn(opcode_t::store_through, 6, 5, FN_INT32, 0, 0),      // 9: s1 = {2}
        _fn(opcode_t::function_make_captures, 0, 5, 0, 0, 2),    // 10: s0 = add_captured with s1
        _fn(opcode_t::load_immediate, 6, FN_INT32, 0, 0, 20),    // 11
        _fn(opcode_t::move, 7, 0, 0, 0, 0),                      // 12
        _fn(opcode_t::call, 6, 2, 1, 0, 3),                      // 13: r6 = apply(20, &s0)
        _fn(opcode_t::move, 1, 6, 0, 0, 0),                      // 14: r1 = 22
        _fn(opcode_t::load_immediate, 6, FN_INT32, 0, 0, 0),     // 15: the sum
        _fn(opcode_t::load_immediate, 7, FN_INT32, 0, 0, 0),     // 16: the turn
        _fn(opcode_t::load_immediate, 8, FN_INT32, 0, 0, 3),     // 17: the turns
        _fn(opcode_t::step, 0, 0, 0, 0, 0),                      // 18: the loop's head
        _fn(opcode_t::function_make_captures, 0, 5, 0, 0, 2),    // 19: made again at every turn
        _fn(opcode_t::move, 9, 7, 0, 0, 0),                      // 20
        _fn(opcode_t::call_function, 9, 1, 1, 0, 0 << 8),        // 21: r9 = s0(turn), consuming it
        _fn(opcode_t::add_int32, 6, 6, 9, 0, 0),                 // 22
        _fn(opcode_t::add_immediate_int32, 7, 7, 0, 0, 1),       // 23
        _fn(opcode_t::branch_less_signed, 7, 8, 0, 0, static_cast<uint32_t>(32 - 43)), // 24
        _fn(opcode_t::move, 10, 4, 0, 0, 0),                     // 25
        _fn(opcode_t::move, 11, 1, 0, 0, 0),                     // 26
        _fn(opcode_t::move, 12, 6, 0, 0, 0),                     // 27
        _fn(opcode_t::return_values, 10, 3, 0, 0, 0),            // 28
    };
} // namespace

const hand_memory_t FUNCTION_MEMORY = {.records = {FN_RECORDS, 2}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {FN_SIGNATURES, 2}};

const hand_function_t FUNCTION_FUNCTIONS[4] = {
    {.name = "main", .parameters = {}, .results = {FN_THREE_INTS, 3}, .write_back_count = 0, .frame_size = 13, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {FN_MAIN_CODE, PYCO_SCRIPT_COUNT_OF(FN_MAIN_CODE)}, .name_range = {}, .modes = {}, .slots = {FN_MAIN_SLOTS, 2}, .memory_size = 20, .counted_first = 0, .counted_count = 0},
    {.name = "twice", .parameters = {FN_ONE_INT, 1}, .results = {FN_ONE_INT, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {FN_TWICE_CODE, 2}, .name_range = {}, .modes = {FN_VALUE_MODE, 1}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    {.name = "add_captured", .parameters = {FN_INT_AND_ADDRESS, 2}, .results = {FN_ONE_INT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {FN_CAPTURED_CODE, 3}, .name_range = {}, .modes = {FN_VALUE_AND_READ, 2}, .slots = {FN_CAPTURED_SLOTS, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    {.name = "apply", .parameters = {FN_INT_AND_ADDRESS, 2}, .results = {FN_ONE_INT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {FN_APPLY_CODE, 3}, .name_range = {}, .modes = {FN_VALUE_AND_READ, 2}, .slots = {FN_APPLY_SLOTS, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
};

// ---- an interface value program (plans/006-abstraction 02 R1 to R6) ------------------------------------------------
//
// Records: 0 point { int32, int32 }; 1 an interface of `sum :: function() int32` (signature 0) and `grow :: mutable
// function(int32)` (signature 1); 2 a wrapper { int32 }, a held int32's receiver (R5). Tables: 0 point's, sum (1) and
// grow (2); 1 a held int32's, sum_wrapped (3) and grow_wrapped (4). `main`'s slots: s0 a point at 0, s1 and s2
// interface values at 8 and 24, its counted run. It makes the point (3, 4) into s1, copies s1 into s2, grows s1 by 10
// (its block copied first, s2's kept), sums s1 (17) and s2 (7, so a block grown where another slot shares it shows),
// makes 5 into s2 (its old block released), sums s2 (5): 29. Each of the four rows met, each allocating one.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint8_t IF_INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t IF_POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t IF_MEMBERS[] = {0, 1 | bytecode::MEMBER_MUTABLE};
    const uint32_t IF_WRAPPER_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t IF_RECORDS[] = {{{IF_POINT_FIELDS, 2}}, {{IF_MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{IF_WRAPPER_FIELDS, 1}}};
    const type_t IF_ONE_INT[] = {type_t::int32};
    const type_t IF_ONE_ADDRESS[] = {type_t::address};
    const type_t IF_ADDRESS_AND_INT[] = {type_t::address, type_t::int32};
    const bytecode::parameter_mode_t IF_VALUE[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t IF_READ[] = {bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t IF_MUTABLE_AND_VALUE[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::value};
    const bytecode::signature_t IF_SIGNATURES[] = {{.parameters = {}, .modes = {}, .results = {IF_ONE_INT, 1}, .write_back_count = 0, .slots = {}},
                                                   {.parameters = {IF_ONE_INT, 1}, .modes = {IF_VALUE, 1}, .results = {}, .write_back_count = 0, .slots = {}}};
    const uint32_t IF_POINT_TABLE[] = {1, 2};
    const uint32_t IF_INT_TABLE[] = {3, 4};
    const hand_method_table_t IF_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {IF_POINT_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {IF_INT_TABLE, 2}}};

    constexpr instruction_t _if(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
    }

    const bytecode::slot_t IF_POINT_RECEIVER[] = {{slot_kind_t::parameter, 0, 0}};
    const bytecode::slot_t IF_WRAPPER_RECEIVER[] = {{slot_kind_t::parameter, 2, 0}};
    const instruction_t IF_SUM_CODE[] = {_if(opcode_t::load_through, 1, 0, IF_INT32, 0, 0), _if(opcode_t::load_through, 2, 0, IF_INT32, 0, 4), _if(opcode_t::add_int32, 3, 1, 2, 0, 0),
                                         _if(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const instruction_t IF_GROW_CODE[] = {_if(opcode_t::load_through, 2, 0, IF_INT32, 0, 0), _if(opcode_t::add_int32, 2, 2, 1, 0, 0), _if(opcode_t::store_through, 2, 0, IF_INT32, 0, 0),
                                          _if(opcode_t::return_values, 0, 0, 0, 0, 0)};
    const instruction_t IF_SUM_WRAPPED_CODE[] = {_if(opcode_t::load_through, 1, 0, IF_INT32, 0, 0), _if(opcode_t::return_values, 1, 1, 0, 0, 0)};

    // A member call's second word above `d`: the member, then the signature (the ruling of 2026-11-23).
    constexpr uint32_t IF_MEMBER(uint32_t member, uint32_t signature)
    {
        return signature << 16 | member << 8;
    }

    const bytecode::slot_t IF_MAIN_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}, {slot_kind_t::memory, 1, 24}};
    const instruction_t IF_MAIN_CODE[] = {
        _if(opcode_t::address_of, 0, 0, 0, 0, 0),                          // 0: r0 = &s0
        _if(opcode_t::zero, 0, 0, 0, 0, 0 << 8),                           // 1
        _if(opcode_t::load_immediate, 1, IF_INT32, 0, 0, 3),               // 2
        _if(opcode_t::store_through, 1, 0, IF_INT32, 0, 0),                // 3
        _if(opcode_t::load_immediate, 1, IF_INT32, 0, 0, 4),               // 4
        _if(opcode_t::store_through, 1, 0, IF_INT32, 0, 4),                // 5: s0 = (3, 4)
        _if(opcode_t::address_of, 2, 0, 0, 0, 8),                          // 6: r2 = &s1
        _if(opcode_t::interface_make, 2, 0, 0, 0, 0),                      // 7: s1 = s0 as table 0
        _if(opcode_t::address_of, 3, 0, 0, 0, 24),                         // 8: r3 = &s2
        _if(opcode_t::copy, 3, 2, 0, 0, 1 << 8),                           // 9: s2 = s1, the block shared
        _if(opcode_t::load_immediate, 5, IF_INT32, 0, 0, 10),              // 10
        _if(opcode_t::member_call_mutable, 4, 2, 0, 2, IF_MEMBER(1, 1)),   // 11: s1.grow(10), its block copied
        _if(opcode_t::member_call, 4, 1, 1, 2, IF_MEMBER(0, 0)),           // 12: r4 = s1.sum() = 17
        _if(opcode_t::member_call, 5, 1, 1, 3, IF_MEMBER(0, 0)),           // 13: r5 = s2.sum() = 7, the copy kept
        _if(opcode_t::add_int32, 4, 4, 5, 0, 0),                           // 14: r4 = 24
        _if(opcode_t::load_immediate, 6, IF_INT32, 0, 0, 5),               // 15
        _if(opcode_t::interface_make_scalar, 3, 6, 0, 0, 1),               // 16: s2 = 5 as table 1
        _if(opcode_t::member_call, 5, 1, 1, 3, IF_MEMBER(0, 0)),           // 17: r5 = s2.sum() = 5
        _if(opcode_t::add_int32, 4, 4, 5, 0, 0),                           // 18
        _if(opcode_t::return_values, 4, 1, 0, 0, 0),                       // 19: 29
    };
} // namespace

const hand_memory_t INTERFACE_MEMORY = {.records = {IF_RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {IF_SIGNATURES, 2}, .method_tables = {IF_TABLES, 2}};

const hand_function_t INTERFACE_FUNCTIONS[5] = {
    {.name = "main", .parameters = {}, .results = {IF_ONE_INT, 1}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {IF_MAIN_CODE, PYCO_SCRIPT_COUNT_OF(IF_MAIN_CODE)}, .name_range = {}, .modes = {}, .slots = {IF_MAIN_SLOTS, 3}, .memory_size = 40, .counted_first = 1, .counted_count = 2},
    {.name = "sum", .parameters = {IF_ONE_ADDRESS, 1}, .results = {IF_ONE_INT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {IF_SUM_CODE, 4}, .name_range = {}, .modes = {IF_READ, 1}, .slots = {IF_POINT_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    {.name = "grow", .parameters = {IF_ADDRESS_AND_INT, 2}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {IF_GROW_CODE, 4}, .name_range = {}, .modes = {IF_MUTABLE_AND_VALUE, 2}, .slots = {IF_POINT_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    {.name = "sum_wrapped", .parameters = {IF_ONE_ADDRESS, 1}, .results = {IF_ONE_INT, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {IF_SUM_WRAPPED_CODE, 2}, .name_range = {}, .modes = {IF_READ, 1}, .slots = {IF_WRAPPER_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    {.name = "grow_wrapped", .parameters = {IF_ADDRESS_AND_INT, 2}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {IF_GROW_CODE, 4}, .name_range = {}, .modes = {IF_MUTABLE_AND_VALUE, 2}, .slots = {IF_WRAPPER_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
};

// ---- a `sort_by` program (plans/006-abstraction 01 R13) -------------------------------------------------------------
//
// Records: 0 []int32, 1 [3]int32. Arrays: 0 [10, 20, 30], 1 the keys [3, 1, 2]. Constants: 0 array 0's word, 1 array
// 1's, 2 the fixed [10, 20, 30]. `main`'s slots: s0 and s1 []int32 at 0 and 8, counted, s2 [3]int32 at 16. It sorts s0
// by s1 (`array_call`'s `sort_by`) and s2 by s1 (`fixed_sort_by`), each to [20, 30, 10], the keys called once an
// element before, in index order, as 01-2's loop will have made them: (20, 10, 20), s0's first and last and s2's first.

namespace
{
    constexpr uint8_t SORT_INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t SORT_INT32_ELEMENT[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t SORT_RECORDS[] = {{{SORT_INT32_ELEMENT, 1}, bytecode::record_kind_t::array}, {{SORT_INT32_ELEMENT, 1}, bytecode::record_kind_t::fixed, 3}};
    const uint8_t SORT_ELEMENT_BYTES[] = {10, 0, 0, 0, 20, 0, 0, 0, 30, 0, 0, 0};
    const uint8_t SORT_KEY_BYTES[] = {3, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};
    const hand_array_t SORT_ARRAYS[] = {{static_cast<uint32_t>(type_t::int32), 3, {SORT_ELEMENT_BYTES, 12}}, {static_cast<uint32_t>(type_t::int32), 3, {SORT_KEY_BYTES, 12}}};
    const uint8_t SORT_ARRAY_0_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t SORT_ARRAY_1_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t SORT_CONSTANTS[] = {{0, {SORT_ARRAY_0_WORD, 8}}, {0, {SORT_ARRAY_1_WORD, 8}}, {1, {SORT_ELEMENT_BYTES, 12}}};
    const type_t SORT_RESULTS[] = {type_t::int32, type_t::int32, type_t::int32};
    const bytecode::slot_t SORT_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 8}, {slot_kind_t::memory, 1, 16}};
    constexpr uint32_t SORT_BY = static_cast<uint32_t>(bytecode::array_method_t::sort_by);
    const instruction_t SORT_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::array_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = SORT_BY},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = SORT_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_load, .a = 3, .b = 0, .c = 2, .d = 0, .word = SORT_INT32},
        {.opcode = opcode_t::load_immediate, .a = 4, .b = SORT_INT32, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::array_load, .a = 5, .b = 0, .c = 4, .d = 0, .word = SORT_INT32},
        {.opcode = opcode_t::address_of, .a = 6, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::copy_constant, .a = 6, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::fixed_sort_by, .a = 6, .b = 1, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::fixed_load, .a = 7, .b = 6, .c = 2, .d = 0, .word = SORT_INT32 | 1u << 8},
        {.opcode = opcode_t::move, .a = 8, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 9, .b = 5, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move, .a = 10, .b = 7, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 8, .b = 3, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t SORT_BY_MEMORY = {.records = {SORT_RECORDS, 2}, .constants = {SORT_CONSTANTS, 3}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {SORT_ARRAYS, 2}, .maps = {}, .signatures = {}};

const hand_function_t SORT_BY_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {SORT_RESULTS, 3}, .write_back_count = 0, .frame_size = 11, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {SORT_CODE, PYCO_SCRIPT_COUNT_OF(SORT_CODE)}, .name_range = {}, .modes = {}, .slots = {SORT_SLOTS, 3}, .memory_size = 28, .counted_first = 0, .counted_count = 2},
};

// ---- rounds over an array (plans/008-speed 04 E) --------------------------------------------------------------------
//
// Records: 0 point { int32 }, 1 []int32, 2 []point. Constants: 0 the array [10, 20, 30], 1 the same of points. Three
// functions of `(start int32) (int32, int32)`, by ROUNDS_OVER_AN_ARRAY: each comes into its loop at the round, so its
// counter is any int before the first, and returns the sum of the elements from `start + 1` on, and its counter. Their
// words: the array's address at 0, its constant at 2, the sum's 0 at 4, the jump to the round at 6, the step at 8, the
// element at 9, the sum at 11, the round at 12, the counter beside the sum at 14 and the return at 15; a point's
// field is loaded at 11 first, and what follows stands 2 on.

namespace
{
    const uint32_t WALKED_POINT_ELEMENT[] = {bytecode::RECORD_BASE};
    const hand_record_t WALKED_RECORDS[] = {{{SORT_INT32_ELEMENT, 1}}, {{SORT_INT32_ELEMENT, 1}, bytecode::record_kind_t::array}, {{WALKED_POINT_ELEMENT, 1}, bytecode::record_kind_t::array}};
    const hand_array_t WALKED_ARRAYS[] = {{static_cast<uint32_t>(type_t::int32), 3, {SORT_ELEMENT_BYTES, 12}}, {bytecode::RECORD_BASE, 3, {SORT_ELEMENT_BYTES, 12}}};
    const hand_constant_t WALKED_CONSTANTS[] = {{1, {SORT_ARRAY_0_WORD, 8}}, {2, {SORT_ARRAY_1_WORD, 8}}};
    const type_t WALKED_TYPES[] = {type_t::int32, type_t::int32};
    const bytecode::slot_t WALKED_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 2, 0}};
    const instruction_t WALKED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = SORT_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_load, .a = 3, .b = 1, .c = 0, .d = 0, .word = SORT_INT32},
        {.opcode = opcode_t::add_int32, .a = 2, .b = 2, .c = 3, .d = 0, .word = 0},
        {.opcode = opcode_t::round_array_load, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(-6)},
        {.opcode = opcode_t::move, .a = 3, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},
    };
    template <opcode_t element, opcode_t round> constexpr instruction_t WALKED_POINT_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = SORT_INT32, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 6},
        {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = element, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_through, .a = 4, .b = 3, .c = SORT_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::add_int32, .a = 2, .b = 2, .c = 4, .d = 0, .word = 0},
        {.opcode = round, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(-8)},
        {.opcode = opcode_t::move, .a = 3, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t WALKED_MEMORY = {.records = {WALKED_RECORDS, 3}, .constants = {WALKED_CONSTANTS, 2}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {WALKED_ARRAYS, 2}, .maps = {}, .signatures = {}};

const hand_function_t WALKED_FUNCTIONS[3] = {
    {.name = "loaded", .parameters = {WALKED_TYPES, 1}, .results = {WALKED_TYPES, 2}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {WALKED_CODE, PYCO_SCRIPT_COUNT_OF(WALKED_CODE)}, .name_range = {}, .modes = {}, .slots = {WALKED_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    {.name = "read", .parameters = {WALKED_TYPES, 1}, .results = {WALKED_TYPES, 2}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {WALKED_POINT_CODE<opcode_t::array_element, opcode_t::round_array_element>, 11}, .name_range = {}, .modes = {}, .slots = {WALKED_SLOTS + 1, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    {.name = "written", .parameters = {WALKED_TYPES, 1}, .results = {WALKED_TYPES, 2}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {WALKED_POINT_CODE<opcode_t::array_element_mutable, opcode_t::round_array_element_mutable>, 11}, .name_range = {}, .modes = {}, .slots = {WALKED_SLOTS + 1, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
};

// ---- a host's program (plans/007-boundary 01) -----------------------------------------------------------------------
//
// Of a host's module `test`. Records: 0 a string; 1 vec3; 2 spot { int32 x at 0, int32 y at 12 }, 16 bytes; 3 the
// payload { uint64 } of 4 ?object; 5 [2]int32; 6 []spot; 7 particle { vec3 position at 0, vec3 velocity at 16, float32
// life at 28, level rank at 32, string name at 40, [2]int32 marks at 48, []spot spots at 56, spot home at 64, bool
// active at 80 }, 96 bytes aligned to 16; 8 holder { ?object owner at 0, object self at 24 }, 40 bytes. Strings: 0
// `boss`, 1 HOST_EXPECTED. Constants: 0 spot { 3, 4 }; 1 a particle; 2 vec3 (0, 1, 0); 3 holder { 2, 5 }; 4 the string
// 1. Forms: 0 float32, 1 vec3, 2 int32, 3 spot, 4 object, 5 ?object, 6 string, 7 [2]int, 8 []spot, 9 level { low = 10,
// medium = 20, high = 30 } over int32, 10 bool, 11 particle, 12 holder, the host's 3, 4, 9, 11 and 12. Formats: 0
// particle, 1 holder, 2 level, 3 object. `main`'s slots, the first three counted: s0 a string at 0, s1 particle at 16,
// s2 a string at 112, s3 holder at 120. Its words: address_of r0..r3 at 0 to 6; zero s0 at 8; copy_constant s1, s2 and
// s3 at 10 to 14; string_call r0 of r1 and r3 by formats 0 and 1 at 16 and 18; 30 into r4 at 20 and its call by format
// 2 at 22; s3's self into r5 at 24 and its call by format 3 at 26; equal_records r6 = s0 == s2 at 28; s1's rank into r7
// at 30; the return at 32: (true, 20).

const char HOST_EXPECTED[] = "test.particle { .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(0.0, 0.0, 0.5), .life = 0.25, .rank = test.level.medium, .name = \"boss\", .marks = [7, 8], .spots = []test.spot{}, .home = test.spot { .x = 3, .y = 4 }, .active = true }test.holder { .owner = test.object(0x0000000000000002), .self = test.object(0x0000000000000005) }test.level.hightest.object(0x0000000000000005)";

namespace
{
    constexpr uint32_t HOST_INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint32_t HOST_FLOAT32 = static_cast<uint32_t>(type_t::float32);
    constexpr uint32_t HOST_UINT64 = static_cast<uint32_t>(type_t::uint64);

    const uint32_t HOST_VEC3_FIELDS[] = {HOST_FLOAT32, HOST_FLOAT32, HOST_FLOAT32};
    const uint32_t HOST_SPOT_FIELDS[] = {HOST_INT32, HOST_INT32};
    const uint32_t HOST_OBJECT_FIELDS[] = {HOST_UINT64};
    const uint32_t HOST_OPTIONAL_FIELDS[] = {bytecode::RECORD_BASE + 3};
    const uint32_t HOST_MARKS_FIELDS[] = {HOST_INT32};
    const uint32_t HOST_SPOTS_FIELDS[] = {bytecode::RECORD_BASE + 2};
    const uint32_t HOST_PARTICLE_FIELDS[] = {bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 1, HOST_FLOAT32, HOST_INT32, bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 5, bytecode::RECORD_BASE + 6, bytecode::RECORD_BASE + 2, static_cast<uint32_t>(type_t::boolean)};
    const uint32_t HOST_HOLDER_FIELDS[] = {bytecode::RECORD_BASE + 4, HOST_UINT64};
    const uint32_t HOST_SPOT_LAYOUT[] = {16, 4, 0, 12};
    const uint32_t HOST_PARTICLE_LAYOUT[] = {96, 16, 0, 16, 28, 32, 40, 48, 56, 64, 80};
    const uint32_t HOST_HOLDER_LAYOUT[] = {40, 8, 0, 24};
    const hand_record_t HOST_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                          {{HOST_VEC3_FIELDS, 3}, bytecode::record_kind_t::vector},
                                          {.fields = {HOST_SPOT_FIELDS, 2}, .layout = {HOST_SPOT_LAYOUT, 4}},
                                          {{HOST_OBJECT_FIELDS, 1}},
                                          {{HOST_OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional},
                                          {{HOST_MARKS_FIELDS, 1}, bytecode::record_kind_t::fixed, 2},
                                          {{HOST_SPOTS_FIELDS, 1}, bytecode::record_kind_t::array},
                                          {.fields = {HOST_PARTICLE_FIELDS, 9}, .layout = {HOST_PARTICLE_LAYOUT, 11}},
                                          {.fields = {HOST_HOLDER_FIELDS, 2}, .layout = {HOST_HOLDER_LAYOUT, 4}}};
    const core::string_view_t HOST_STRINGS[] = {core::text("boss"), {.data = HOST_EXPECTED, .length = sizeof(HOST_EXPECTED) - 1}};
    const uint8_t HOST_SPOT_BYTES[] = {3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0};
    const uint8_t HOST_PARTICLE_BYTES[] = {
        0, 0, 0x80, 0x3F, 0, 0, 0, 0x40, 0, 0, 0x40, 0x40, 0, 0, 0, 0, // position (1, 2, 3)
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x3F, 0, 0, 0x80, 0x3E,       // velocity (0, 0, 0.5), life 0.25
        20, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,               // rank medium, name string 0
        7, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                // marks { 7, 8 }, spots none
        3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0,                // home { 3, 4 }
        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                // active
    };
    const uint8_t HOST_UP_BYTES[] = {0, 0, 0, 0, 0, 0, 0x80, 0x3F, 0, 0, 0, 0};
    const uint8_t HOST_HOLDER_BYTES[] = {2, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t HOST_EXPECTED_BYTES[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t HOST_CONSTANTS[] = {{2, {HOST_SPOT_BYTES, 16}}, {7, {HOST_PARTICLE_BYTES, 96}}, {1, {HOST_UP_BYTES, 12}}, {8, {HOST_HOLDER_BYTES, 40}}, {0, {HOST_EXPECTED_BYTES, 8}}};

    const bytecode::text_child_input_t HOST_VEC3_CHILDREN[] = {{{}, 0, 0}, {{}, 0, 0}, {{}, 0, 0}};
    const bytecode::text_child_input_t HOST_SPOT_CHILDREN[] = {{core::text("x"), 2, 0}, {core::text("y"), 2, 0}};
    const bytecode::text_child_input_t HOST_OPTIONAL_CHILDREN[] = {{{}, 4, 0}};
    const bytecode::text_child_input_t HOST_MARKS_CHILDREN[] = {{{}, 2, 0}};
    const bytecode::text_child_input_t HOST_SPOTS_CHILDREN[] = {{{}, 3, 0}};
    const bytecode::text_child_input_t HOST_LEVEL_CHILDREN[] = {{core::text("low"), 0, 10}, {core::text("medium"), 0, 20}, {core::text("high"), 0, 30}};
    const bytecode::text_child_input_t HOST_PARTICLE_CHILDREN[] = {{core::text("position"), 1, 0}, {core::text("velocity"), 1, 0}, {core::text("life"), 0, 0},  {core::text("rank"), 9, 0},   {core::text("name"), 6, 0},
                                                                   {core::text("marks"), 7, 0},    {core::text("spots"), 8, 0},    {core::text("home"), 3, 0}, {core::text("active"), 10, 0}};
    const bytecode::text_child_input_t HOST_HOLDER_CHILDREN[] = {{core::text("owner"), 5, 0}, {core::text("self"), 4, 0}};
    const hand_text_form_t HOST_FORMS[] = {
        {text_kind_t::scalar, {}, HOST_FLOAT32, {}},
        {text_kind_t::vector, core::text("vec3"), 1, {HOST_VEC3_CHILDREN, 3}},
        {text_kind_t::scalar, {}, HOST_INT32, {}},
        {text_kind_t::structure, core::text("test.spot"), 2, {HOST_SPOT_CHILDREN, 2}},
        {text_kind_t::handle, core::text("test.object"), HOST_UINT64, {}},
        {text_kind_t::optional, {}, 4, {HOST_OPTIONAL_CHILDREN, 1}},
        {text_kind_t::string, {}, 0, {}},
        {text_kind_t::fixed, core::text("[2]int"), 5, {HOST_MARKS_CHILDREN, 1}},
        {text_kind_t::array, core::text("[]test.spot"), 6, {HOST_SPOTS_CHILDREN, 1}},
        {text_kind_t::enumeration, core::text("test.level"), HOST_INT32, {HOST_LEVEL_CHILDREN, 3}},
        {text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::boolean), {}},
        {text_kind_t::structure, core::text("test.particle"), 7, {HOST_PARTICLE_CHILDREN, 9}},
        {text_kind_t::structure, core::text("test.holder"), 8, {HOST_HOLDER_CHILDREN, 2}},
    };
    const hand_text_format_t HOST_FORMATS[] = {{11, {}}, {12, {}}, {9, {}}, {4, {}}};
    const uint32_t HOST_TYPES[] = {3, 4, 9, 11, 12};
    const bytecode::host_constant_t HOST_NAMED[] = {{core::text("test.LIMIT"), 2, 100},  {core::text("test.NAME"), 6, 0}, {core::text("test.ORIGIN"), 3, 0},
                                                    {core::text("test.START"), 11, 1}, {core::text("test.UP"), 1, 2},   {core::text("test.WARNING"), 9, 1}};

    const type_t HOST_RESULTS[] = {type_t::boolean, type_t::int32};
    const bytecode::slot_t HOST_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 7, 16}, {slot_kind_t::memory, 0, 112}, {slot_kind_t::memory, 8, 120}};
    const instruction_t HOST_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 112},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 120},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::copy_constant, .a = 2, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::copy_constant, .a = 3, .b = 0, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::string_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = TEXT_CALL | 0u << 8},
        {.opcode = opcode_t::string_call, .a = 0, .b = 3, .c = 0, .d = 0, .word = TEXT_CALL | 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 4, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 30},
        {.opcode = opcode_t::string_call, .a = 0, .b = 4, .c = 0, .d = 0, .word = TEXT_CALL | 2u << 8},
        {.opcode = opcode_t::load_frame, .a = 5, .b = static_cast<uint8_t>(type_t::uint64), .c = 0, .d = 0, .word = 144},
        {.opcode = opcode_t::string_call, .a = 0, .b = 5, .c = 0, .d = 0, .word = TEXT_CALL | 3u << 8},
        {.opcode = opcode_t::equal_records, .a = 6, .b = 0, .c = 2, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 7, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 48},
        {.opcode = opcode_t::return_values, .a = 6, .b = 2, .c = 0, .d = 0, .word = 0},
    };
} // namespace

const hand_memory_t HOST_MEMORY = {.records = {HOST_RECORDS, 9}, .constants = {HOST_CONSTANTS, 5}, .strings = {HOST_STRINGS, 2}, .text_forms = {HOST_FORMS, 13}, .text_formats = {HOST_FORMATS, 4}, .arrays = {}, .maps = {}, .signatures = {}, .host_types = {HOST_TYPES, 5}, .host_constants = {HOST_NAMED, 6}};
const hand_function_t HOST_FUNCTIONS[1] = {
    {.name = "main", .parameters = {}, .results = {HOST_RESULTS, 2}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
     .code = {HOST_CODE, PYCO_SCRIPT_COUNT_OF(HOST_CODE)}, .name_range = {}, .modes = {}, .slots = {HOST_SLOTS, 4}, .memory_size = 160, .counted_first = 0, .counted_count = 3},
};

// ---- the host's callers (plans/007-boundary 02)
// ----------------------------------------------------------------------
//
// `main`, its memory: `text` string at 0, `levels` []level at 8, `table` [string: level] at 16, `other` likewise at 24
// and `either` string or level at 32, its counted slots; then `maybe` ?level at 48, `flags` [3]bool at 52, `spot` at 56
// and `seen` span[bool] at 72. It calls `give() (string, ?level, int)`, `lend(&text, &mutable levels, &mutable count,
// &mutable seen) level`, `map(table) ([string: level], string or level)`, `object(5).touch(&mutable spot)` and
// `sum(count, count) int`.

namespace
{
    using host_types::R;
    using bytecode::parameter_mode_t;
    constexpr type_t HOST_ADDRESS = type_t::address;
    constexpr type_t HOST_INT = type_t::int32;

    const type_t HOST_TOUCH_TYPES[] = {type_t::uint64, HOST_ADDRESS};
    const type_t HOST_GIVE_TYPES[] = {HOST_ADDRESS, HOST_ADDRESS};
    const type_t HOST_LEND_TYPES[] = {HOST_ADDRESS, HOST_ADDRESS, HOST_INT, HOST_ADDRESS};
    const type_t HOST_MAP_TYPES[] = {HOST_ADDRESS, HOST_ADDRESS, HOST_ADDRESS};
    const type_t HOST_SUM_TYPES[] = {HOST_INT, HOST_INT};
    const type_t HOST_LEND_RESULTS[] = {type_t::uint8, HOST_INT};
    const parameter_mode_t HOST_TOUCH_MODES[] = {parameter_mode_t::value, parameter_mode_t::mutable_reference};
    const parameter_mode_t HOST_VALUES[] = {parameter_mode_t::value, parameter_mode_t::value, parameter_mode_t::value};
    const parameter_mode_t HOST_LEND_MODES[] = {parameter_mode_t::reference, parameter_mode_t::mutable_reference, parameter_mode_t::mutable_reference, parameter_mode_t::mutable_reference};
    constexpr bytecode::slot_kind_t HOST_PARAMETER = bytecode::slot_kind_t::parameter;
    constexpr bytecode::slot_kind_t HOST_RESULT = bytecode::slot_kind_t::result;
    const bytecode::slot_t HOST_TOUCH_SLOTS[] = {{HOST_PARAMETER, 6, 0}};
    const bytecode::slot_t HOST_GIVE_SLOTS[] = {{HOST_RESULT, 0, 0}, {HOST_RESULT, 2, 1}};
    const bytecode::slot_t HOST_LEND_SLOTS[] = {{HOST_PARAMETER, 0, 0}, {HOST_PARAMETER, 4, 1}, {HOST_PARAMETER, 11, 2}};
    const bytecode::slot_t HOST_MAP_SLOTS[] = {{HOST_PARAMETER, 5, 0}, {HOST_RESULT, 5, 0}, {HOST_RESULT, 18, 1}};
    const bytecode::signature_t HOST_CALL_SIGNATURES[] = {
        {.parameters = {HOST_TOUCH_TYPES, 2}, .modes = {HOST_TOUCH_MODES, 2}, .results = {}, .write_back_count = 0, .slots = {HOST_TOUCH_SLOTS, 1}},
        {.parameters = {HOST_GIVE_TYPES, 2}, .modes = {HOST_VALUES, 2}, .results = {&HOST_INT, 1}, .write_back_count = 0, .slots = {HOST_GIVE_SLOTS, 2}},
        {.parameters = {HOST_LEND_TYPES, 4}, .modes = {HOST_LEND_MODES, 4}, .results = {HOST_LEND_RESULTS, 2}, .write_back_count = 1, .slots = {HOST_LEND_SLOTS, 3}},
        {.parameters = {HOST_MAP_TYPES, 3}, .modes = {HOST_VALUES, 3}, .results = {}, .write_back_count = 0, .slots = {HOST_MAP_SLOTS, 3}},
        {.parameters = {HOST_SUM_TYPES, 2}, .modes = {HOST_VALUES, 2}, .results = {&HOST_INT, 1}, .write_back_count = 0, .slots = {}},
    };
    const uint32_t HOST_TOUCH_FORMS[] = {host_types::OBJECT, host_types::SPOT};
    const uint32_t HOST_GIVE_FORMS[] = {host_types::STRING, host_types::MAYBE, host_types::INT32};
    const uint32_t HOST_LEND_FORMS[] = {host_types::STRING, host_types::LEVELS, host_types::INT32, host_types::BOOL_SPAN, host_types::LEVEL};
    const uint32_t HOST_MAP_FORMS[] = {host_types::BY_NAME, host_types::BY_NAME, host_types::STRING_OR};
    const uint32_t HOST_SUM_FORMS[] = {host_types::INT32, host_types::INT32, host_types::INT32};
    const uint32_t HOST_BOTH_TRAPS[] = {0, 1};
    const bytecode::host_function_t HOST_CALLED[] = {
        {.module = {}, .type_form = host_types::OBJECT, .name = core::text("touch"), .signature = 0, .effect = bytecode::host_effect_t::writes, .forms = {HOST_TOUCH_FORMS, 2}, .traps = {HOST_BOTH_TRAPS, 1}},
        {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("give"), .signature = 1, .effect = bytecode::host_effect_t::reads, .forms = {HOST_GIVE_FORMS, 3}, .traps = {}},
        {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("lend"), .signature = 2, .effect = bytecode::host_effect_t::writes, .forms = {HOST_LEND_FORMS, 5}, .traps = {HOST_BOTH_TRAPS, 2}},
        {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("map"), .signature = 3, .effect = bytecode::host_effect_t::reads, .forms = {HOST_MAP_FORMS, 3}, .traps = {HOST_BOTH_TRAPS + 1, 1}},
        {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("sum"), .signature = 4, .effect = bytecode::host_effect_t::pure, .forms = {HOST_SUM_FORMS, 3}, .traps = {}},
    };
    const bytecode::host_trap_t HOST_RAISED[] = {{.module = core::text("test"), .name = core::text("lost"), .whole = {}}, {.module = core::text("test"), .name = core::text("refused"), .whole = {}}};

    constexpr instruction_t _host(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
    }
    const instruction_t HOST_CALL_CODE[] = {
        _host(opcode_t::address_of, 1, 0, 0, 0), _host(opcode_t::address_of, 2, 0, 0, 48), _host(opcode_t::host_call, 1, 2, 1, 1), _host(opcode_t::move, 0, 1, 0, 0), // text, maybe, count = give()
        _host(opcode_t::address_of, 1, 0, 0, 52), _host(opcode_t::zero, 1, 0, 0, 3u << 8), _host(opcode_t::address_of, 2, 0, 0, 72), _host(opcode_t::span_make_mutable, 2, 1, 0, 3u << 8),
        _host(opcode_t::address_of, 1, 0, 0, 0), _host(opcode_t::address_of, 2, 0, 0, 8), _host(opcode_t::zero, 2, 0, 0, 4u << 8), _host(opcode_t::move, 3, 0, 0, 0), _host(opcode_t::address_of, 4, 0, 0, 72),
        _host(opcode_t::host_call, 1, 4, 2, 2), _host(opcode_t::move, 0, 2, 0, 0), // lend(&text, &mutable levels, &mutable count, &mutable seen)
        _host(opcode_t::address_of, 1, 0, 0, 16), _host(opcode_t::zero, 1, 0, 0, 5u << 8), _host(opcode_t::address_of, 2, 0, 0, 24), _host(opcode_t::address_of, 3, 0, 0, 32), _host(opcode_t::host_call, 1, 3, 0, 3), // other, either = map(table)
        _host(opcode_t::address_of, 1, 0, 0, 16), _host(opcode_t::address_of, 2, 0, 0, 24), _host(opcode_t::copy, 1, 2, 0, 5u << 8), // table = other
        _host(opcode_t::address_of, 2, 0, 0, 56), _host(opcode_t::zero, 2, 0, 0, 6u << 8), _host(opcode_t::load_immediate, 1, static_cast<uint8_t>(type_t::uint64), 0, 5), _host(opcode_t::host_call, 1, 2, 0, 0), // object(5).touch(&mutable spot)
        _host(opcode_t::move, 1, 0, 0, 0), _host(opcode_t::move, 2, 0, 0, 0), _host(opcode_t::host_call, 1, 2, 1, 4), // sum(count, count)
        _host(opcode_t::address_of, 2, 0, 0, 56), _host(opcode_t::load_through, 2, 2, static_cast<uint8_t>(type_t::int32), 4), _host(opcode_t::return_values, 1, 2, 0, 0), // and spot.count
    };
    const bytecode::slot_t HOST_CALL_SLOTS[] = {{bytecode::slot_kind_t::memory, 0, 0},  {bytecode::slot_kind_t::memory, 4, 8},  {bytecode::slot_kind_t::memory, 5, 16}, {bytecode::slot_kind_t::memory, 5, 24}, {bytecode::slot_kind_t::memory, 18, 32},
                                                {bytecode::slot_kind_t::memory, 2, 48}, {bytecode::slot_kind_t::memory, 3, 52}, {bytecode::slot_kind_t::memory, 6, 56}, {bytecode::slot_kind_t::memory, 11, 72}};
    const type_t HOST_CALL_RESULTS[] = {HOST_INT, HOST_INT};
} // namespace

const hand_function_t HOST_CALL_FUNCTIONS[1] = {{.name = "main", .parameters = {}, .results = {HOST_CALL_RESULTS, 2}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                                 .code = {HOST_CALL_CODE, PYCO_SCRIPT_COUNT_OF(HOST_CALL_CODE)}, .name_range = {}, .modes = {}, .slots = {HOST_CALL_SLOTS, 9}, .memory_size = 88, .counted_first = 0, .counted_count = 5}};
const hand_memory_t HOST_CALL_MEMORY = {.records = {host_types::RECORDS, PYCO_SCRIPT_COUNT_OF(host_types::RECORDS)}, .constants = {}, .strings = {}, .text_forms = {host_types::FORMS, host_types::FORM_COUNT}, .text_formats = {}, .arrays = {},
                                        .maps = {}, .signatures = {HOST_CALL_SIGNATURES, PYCO_SCRIPT_COUNT_OF(HOST_CALL_SIGNATURES)}, .method_tables = {}, .host_types = {host_types::HOST_TYPES, PYCO_SCRIPT_COUNT_OF(host_types::HOST_TYPES)}, .host_constants = {},
                                        .host_functions = {HOST_CALLED, PYCO_SCRIPT_COUNT_OF(HOST_CALLED)}, .host_traps = {HOST_RAISED, 2}};
