// differential/differential.cpp - bytecode held to the IR (differential.h).

#include "differential.h"

#include "each_row.h"
#include "host_bridge.h"

#include <string.h>

namespace pyco_script
{
    namespace differential
    {
        static bool _fill_zero(core::array_t<uint64_t> *values, uint32_t count)
        {
            if (!core::resize(values, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                values->data[index] = 0;
            }
            return true;
        }

        static bool _trap(core::string_builder_t *out, uint32_t trap, source::range_t range, uint32_t function)
        {
            return core::append(out, core::text("trap ")) && core::append_unsigned(out, trap) && core::append(out, core::text(" at ")) && core::append_unsigned(out, range.start._value) && core::append(out, core::text("-")) &&
                   core::append_unsigned(out, range.end._value) && core::append(out, core::text(" in function ")) && core::append_unsigned(out, function);
        }

        bool same(const interpreter::outcome_t *ir, const evaluator::outcome_t *bytecode, core::string_builder_t *difference)
        {
            bool alike = static_cast<uint32_t>(ir->trap) == static_cast<uint32_t>(bytecode->trap);
            if (alike && ir->trap != ir::trap_t::none)
            {
                alike = ir->range.start._value == bytecode->range.start._value && ir->range.end._value == bytecode->range.end._value && ir->function == bytecode->function;
            }
            if (!alike)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the IR's run ends ")) && _trap(difference, static_cast<uint32_t>(ir->trap), ir->range, ir->function) && core::append(difference, core::text(", bytecode's ")) &&
                                   _trap(difference, static_cast<uint32_t>(bytecode->trap), bytecode->range, bytecode->function));
                return false;
            }
            // A trap's message (005/05 R28), byte for byte.
            bool messages = ir->has_message == bytecode->has_message && ir->message.bytes.count == bytecode->message.count &&
                            (bytecode->message.count == 0 || memcmp(ir->message.bytes.data, bytecode->message.data, bytecode->message.count) == 0);
            if (!messages)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the traps' messages differ: the IR's \"")) && core::append(difference, core::view(&ir->message)) &&
                                   core::append(difference, core::text("\", bytecode's \"")) && core::append(difference, {.data = reinterpret_cast<const char *>(bytecode->message.data), .length = bytecode->message.count}) &&
                                   core::append(difference, core::text("\"")));
                return false;
            }
            if (ir->trap == ir::trap_t::none)
            {
                // The IR's results in its declared order, a struct's scalars inline, against bytecode's: its scalar
                // results and write-backs in order, and its struct results' scalars, each from its area (01-3, R10).
                uint32_t leaf = 0;
                uint32_t scalar = 0;
                uint32_t area = 0;
                for (uint32_t index = 0; alike && index < ir->types.count; index++)
                {
                    if (ir::is_structure(ir->types.data[index]))
                    {
                        alike = area < bytecode->area_leaf_first.count;
                        uint32_t first = alike ? bytecode->area_leaf_first.data[area] : 0;
                        uint32_t end = area + 1 < bytecode->area_leaf_first.count ? bytecode->area_leaf_first.data[area + 1] : bytecode->area_leaves.count;
                        for (uint32_t at = first; alike && at < end; at++)
                        {
                            alike = leaf < ir->results.count && ir->results.data[leaf++] == bytecode->area_leaves.data[at];
                        }
                        area++;
                        continue;
                    }
                    alike = leaf < ir->results.count && scalar < bytecode->results.count && ir->results.data[leaf] == bytecode->results.data[scalar] && codegen::type_of(ir->types.data[index]) == bytecode->types.data[scalar];
                    leaf++;
                    scalar++;
                }
                alike = alike && leaf == ir->results.count && scalar == bytecode->results.count && area == bytecode->area_leaf_first.count;
                // A string's bytes, each at the place its leaf names, appended in leaf order by both (005/05).
                alike = alike && ir->text.count == bytecode->text.count && (ir->text.count == 0 || memcmp(ir->text.data, bytecode->text.data, ir->text.count) == 0);
                // An array's elements likewise (005/06).
                alike = alike && ir->elements.count == bytecode->elements.count && (ir->elements.count == 0 || memcmp(ir->elements.data, bytecode->elements.data, sizeof(uint64_t) * ir->elements.count) == 0);
                if (!alike)
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the results differ: the IR's")));
                    for (uint32_t index = 0; index < ir->results.count; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, ir->results.data[index]));
                    }
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text(", bytecode's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, bytecode->results.data[index]));
                    }
                    // Its struct results' scalars too, each area's, so a struct's difference is seen (09-4).
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text(", its areas'")));
                    for (uint32_t index = 0; index < bytecode->area_leaves.count; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, bytecode->area_leaves.data[index]));
                    }
                    return false;
                }
            }
            if (ir->steps != bytecode->steps || ir->deepest != bytecode->deepest)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the counts differ: the IR's ")) && core::append_unsigned(difference, ir->steps) && core::append(difference, core::text(" steps at depth ")) &&
                                   core::append_unsigned(difference, ir->deepest) && core::append(difference, core::text(", bytecode's ")) && core::append_unsigned(difference, bytecode->steps) && core::append(difference, core::text(" at ")) &&
                                   core::append_unsigned(difference, bytecode->deepest));
                return false;
            }
            return true;
        }

        static bool _is_float32_nan(uint64_t bits)
        {
            return bits >> 32 == 0 && (bits & 0x7FFFFFFFu) > 0x7F800000u;
        }

        // Whether the VM's result of `type` is the evaluator's: its bits, or for a `float32` a NaN each, since no
        // program sees which NaN a result is (03) and a target's own instruction may give another (008/06 W22).
        static bool _one_result(bytecode::type_t type, uint64_t one, uint64_t other)
        {
            return one == other || (type == bytecode::type_t::float32 && _is_float32_nan(one) && _is_float32_nan(other));
        }

        // The same of a value inside a struct or an array, whose type isn't asked: its bits, or a `float32`'s NaN that
        // the VM has made quiet, which is the one bit.
        static bool _one_leaf(uint64_t one, uint64_t other)
        {
            return one == other || (_is_float32_nan(one) && _is_float32_nan(other) && (one ^ other) == 0x00400000u);
        }

        static bool _vm_trap(core::string_builder_t *out, uint32_t trap, source::range_t range, uint32_t function, uint32_t offset)
        {
            return _trap(out, trap, range, function) && core::append(out, core::text(" offset ")) && core::append_unsigned(out, offset);
        }

        bool same(const evaluator::outcome_t *bytecode, vm::ran_t ran, const vm::context_t *context, const uint64_t *results, core::string_builder_t *difference)
        {
            bool trapped = ran == vm::ran_t::trapped;
            bool alike = trapped == (bytecode->trap != bytecode::trap_t::none);
            // The VM's trap where it is reported, the innermost frame with a source (006/01 R24), as the evaluator's.
            vm::trap_place_t place = trapped ? vm::trap_place(context) : vm::trap_place_t{};
            if (alike && trapped)
            {
                alike = context->trap == bytecode->trap && place.function == bytecode->function && place.offset == bytecode->offset && place.range.start._value == bytecode->range.start._value &&
                        place.range.end._value == bytecode->range.end._value;
            }
            if (!alike)
            {
                bytecode::trap_t vm_trap = trapped ? context->trap : bytecode::trap_t::none;
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the evaluator's run ends ")) && _vm_trap(difference, static_cast<uint32_t>(bytecode->trap), bytecode->range, bytecode->function, bytecode->offset) &&
                                   core::append(difference, core::text(", the VM's ")) && _vm_trap(difference, static_cast<uint32_t>(vm_trap), place.range, place.function, place.offset));
                return false;
            }
            // A trap's message (005/05 R28): the VM's copied out, byte for byte, and present as the evaluator's is.
            bool messages = !trapped || (context->has_message == bytecode->has_message && context->message_length == bytecode->message.count &&
                                         (bytecode->message.count == 0 || memcmp(context->message, bytecode->message.data, bytecode->message.count) == 0));
            if (!messages)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the traps' messages differ: the evaluator's \"")) &&
                                   core::append(difference, {.data = reinterpret_cast<const char *>(bytecode->message.data), .length = bytecode->message.count}) && core::append(difference, core::text("\", the VM's \"")) &&
                                   core::append(difference, {.data = context->message, .length = context->message_length}) && core::append(difference, core::text("\"")));
                return false;
            }
            if (!trapped)
            {
                for (uint32_t index = 0; alike && index < bytecode->results.count; index++)
                {
                    alike = _one_result(bytecode->types.data[index], bytecode->results.data[index], results[index]);
                }
                if (!alike)
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the results differ: the evaluator's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, bytecode->results.data[index]));
                    }
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text(", the VM's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, results[index]));
                    }
                    return false;
                }
            }
            if (bytecode->steps != context->steps || bytecode->deepest != context->deepest)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the counts differ: the evaluator's ")) && core::append_unsigned(difference, bytecode->steps) && core::append(difference, core::text(" steps at depth ")) &&
                                   core::append_unsigned(difference, bytecode->deepest) && core::append(difference, core::text(", the VM's ")) && core::append_unsigned(difference, context->steps) &&
                                   core::append(difference, core::text(" at ")) && core::append_unsigned(difference, context->deepest));
                return false;
            }
            return true;
        }

        // A scalar's bits from its bytes, sign-extended as the IR holds it.
        static uint64_t _scalar_bits(const uint8_t *bytes, bytecode::type_t scalar)
        {
            uint32_t width = static_cast<uint32_t>(bytecode::scalar_layout(scalar).size);
            uint64_t bits = 0;
            memcpy(&bits, bytes, width);
            if (bytecode::is_signed(scalar) && width < 8 && ((bits >> (8 * width - 1)) & 1) != 0)
            {
                bits |= ~uint64_t{0} << (8 * width);
            }
            return bits;
        }

        // A record's leaves as the IR's interpreter gives them, appended to `leaves`. A string's bytes into `text`,
        // its leaf their first offset there above its length. An array's (005/06) each element's leaves gathered,
        // its own arrays going to `elements` as they close, then the gathered leaves after them, its leaf their first
        // there above its length (post-order). An optional's (005/04 R5) its payload's leaves, then its presence. An
        // enum's (005/03 R9) its tag, then every case's payload, its tag's case from the union and every other zero.
        // A fixed array's (005/06 R2) its elements' leaves in order. An interface slot's (006/02, AQ434) whether it
        // holds a value, its table's index plus 1, both 0 for a zero slot, then its held value's leaves.
        //
        // One loop over a walk of its own (06 R46: a type that holds an array of itself nests as deep as its data, so
        // no walk over a value recurses). An entry is a record at its bytes and its next field, or an open array and
        // its next element. An open array's elements' leaves are gathered in a scratch stack, each array's above its
        // parent's, and its own leaf goes at the place it was met: in the scratch while another array is open, else
        // in `leaves`.
        struct _leaf_entry_t
        {
            const bytecode::array_header_t *array; // an open array's, else nullptr
            uint32_t record;                       // a record's
            uint32_t field;                        // a record's next field, an array's next element, a map's next part
            const uint8_t *at;                     // a record's bytes, nullptr for an inactive case's (its leaves zero)
            uint32_t start;                        // an array's or a map's: its gathered leaves' first in the scratch
            uint32_t place;                        // an array's or a map's: its own leaf's
            const bytecode::map_header_t *map;     // an open map's (005/07): its live entries' keys and values, in order
        };

        bool record_leaves(const bytecode::verified_program_t *program, uint32_t record, const uint8_t *bytes, core::array_t<uint64_t> *leaves, core::array_t<uint8_t> *text, core::array_t<uint64_t> *elements)
        {
            const bytecode::program_t *block = bytecode::program(program);
            core::array_t<_leaf_entry_t> walk = {.allocator = elements->allocator};
            core::array_t<uint64_t> scratch = {.allocator = elements->allocator};
            uint32_t arrays = 0; // the arrays open, whose leaves go to the scratch
            bool kept = core::push(&walk, _leaf_entry_t{.array = nullptr, .record = record, .field = 0, .at = bytes, .start = 0, .place = 0, .map = nullptr});
            while (kept && walk.count > 0)
            {
                _leaf_entry_t top = walk.data[walk.count - 1];
                core::array_t<uint64_t> *into = arrays > 0 ? &scratch : leaves;
                if (top.map != nullptr)
                {
                    // Its live entries in order, each key's leaves then its value's, as an array's elements; a dead
                    // entry's two parts passed together.
                    const bytecode::map_header_t *map = top.map;
                    const uint8_t *entries = reinterpret_cast<const uint8_t *>(map + 1);
                    uint32_t position = top.field / 2;
                    uint64_t stored = 0;
                    while (top.field % 2 == 0 && position < map->used && (memcpy(&stored, entries + uint64_t{position} * map->entry_bytes, sizeof(stored)), stored == bytecode::MAP_DEAD))
                    {
                        position++;
                        top.field += 2;
                        walk.data[walk.count - 1].field = top.field;
                    }
                    if (position == map->used)
                    {
                        uint32_t first = elements->count;
                        for (uint32_t leaf = top.start; leaf < scratch.count && kept; leaf++)
                        {
                            kept = core::push(elements, scratch.data[leaf]);
                        }
                        scratch.count = top.start;
                        walk.count--;
                        arrays--;
                        (arrays > 0 ? &scratch : leaves)->data[top.place] = uint64_t{first} << 32 | map->length;
                        continue;
                    }
                    walk.data[walk.count - 1].field++;
                    bool key = top.field % 2 == 0;
                    uint32_t type = key ? map->key : map->value;
                    const uint8_t *at = entries + uint64_t{position} * map->entry_bytes + (key ? bytecode::MAP_KEY_OFFSET : map->value_offset);
                    if (type < bytecode::TYPE_COUNT)
                    {
                        kept = core::push(&scratch, _scalar_bits(at, static_cast<bytecode::type_t>(type)));
                        continue;
                    }
                    kept = core::push(&walk, _leaf_entry_t{.array = nullptr, .record = type - bytecode::RECORD_BASE, .field = 0, .at = at, .start = 0, .place = 0, .map = nullptr});
                    continue;
                }
                if (top.array != nullptr)
                {
                    if (top.field == top.array->length)
                    {
                        // Closed: its gathered leaves to `elements`, its own leaf at its place.
                        uint32_t first = elements->count;
                        for (uint32_t leaf = top.start; leaf < scratch.count && kept; leaf++)
                        {
                            kept = core::push(elements, scratch.data[leaf]);
                        }
                        scratch.count = top.start;
                        walk.count--;
                        arrays--;
                        (arrays > 0 ? &scratch : leaves)->data[top.place] = uint64_t{first} << 32 | top.array->length;
                        continue;
                    }
                    walk.data[walk.count - 1].field++;
                    uint32_t element = top.array->element;
                    if (element < bytecode::TYPE_COUNT)
                    {
                        bytecode::type_t scalar = static_cast<bytecode::type_t>(element);
                        kept = core::push(&scratch, _scalar_bits(top.array->elements + uint64_t{top.field} * bytecode::scalar_layout(scalar).size, scalar));
                        continue;
                    }
                    uint32_t held = element - bytecode::RECORD_BASE;
                    kept = core::push(&walk, _leaf_entry_t{.array = nullptr, .record = held, .field = 0, .at = top.array->elements + uint64_t{top.field} * bytecode::record_layout(program, held).size, .start = 0, .place = 0, .map = nullptr});
                    continue;
                }
                uint32_t held = top.record;
                const uint8_t *base = top.at;
                bytecode::record_t row = bytecode::record(block, held);
                core::view_t<const uint32_t> types = row.fields;
                if (row.kind == bytecode::record_kind_t::string)
                {
                    // Its word the VM's header's address, or 0 for "", as an inactive case's is.
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    const bytecode::string_header_t *header = reinterpret_cast<const bytecode::string_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t length = header == nullptr ? 0 : header->length;
                    uint32_t offset = text->count;
                    kept = core::resize(text, offset + length) && core::push(into, uint64_t{offset} << 32 | length);
                    if (kept && length > 0)
                    {
                        memcpy(text->data + offset, header + 1, length);
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::array)
                {
                    // Its word the VM's header's address, or 0 for the empty array, as an inactive case's is.
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    const bytecode::array_header_t *header = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t place = into->count;
                    kept = core::push(into, uint64_t{elements->count} << 32); // the empty array's leaf as it stands
                    if (kept && header != nullptr && header->length > 0)
                    {
                        kept = core::push(&walk, _leaf_entry_t{.array = header, .record = 0, .field = 0, .at = nullptr, .start = scratch.count, .place = place, .map = nullptr});
                        arrays += kept ? 1 : 0;
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::map)
                {
                    // Its word the VM's block's address, or 0 for the empty map, as an inactive case's is.
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    const bytecode::map_header_t *header = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(word));
                    // Every block a run gives holds R15's rules, the tests' one check of it (plans/005-data 07 R15).
                    PYCO_SCRIPT_ASSERT(header == nullptr || bytecode::map_block_holds(program, header), "a map's block holds its rules (map_block_holds)");
                    uint32_t place = into->count;
                    kept = core::push(into, uint64_t{elements->count} << 32); // the empty map's leaf as it stands
                    if (kept && header != nullptr && header->length > 0)
                    {
                        kept = core::push(&walk, _leaf_entry_t{.array = nullptr, .record = 0, .field = 0, .at = nullptr, .start = scratch.count, .place = place, .map = header});
                        arrays += kept ? 1 : 0;
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::interface)
                {
                    // An interface slot (006/02 R2, AQ434), as the evaluator and the IR's interpreter give it:
                    // whether it holds a value, its table's index plus 1, 0 for a zero slot, then the held value's
                    // leaves. The block's address is no leaf, nor the table's: its index is found by it.
                    walk.count--;
                    bytecode::interface_slot_t slot = {};
                    if (base != nullptr)
                    {
                        memcpy(&slot, base, sizeof(slot));
                    }
                    const bytecode::interface_block_t *slot_block = slot.block;
                    uint32_t table = 0;
                    for (uint32_t index = 0; slot_block != nullptr && index < bytecode::method_table_count(block); index++)
                    {
                        table = bytecode::method_table(block, index).functions.data == slot.table ? index + 1 : table;
                    }
                    kept = core::push(into, slot_block == nullptr ? uint64_t{0} : uint64_t{1}) && core::push(into, uint64_t{table});
                    if (kept && slot_block != nullptr)
                    {
                        const uint8_t *value = reinterpret_cast<const uint8_t *>(slot_block) + bytecode::INTERFACE_VALUE_OFFSET;
                        kept = slot_block->held < bytecode::TYPE_COUNT
                                   ? core::push(into, _scalar_bits(value, static_cast<bytecode::type_t>(slot_block->held)))
                                   : core::push(&walk, _leaf_entry_t{.array = nullptr, .record = slot_block->held - bytecode::RECORD_BASE, .field = 0, .at = value, .start = 0, .place = 0, .map = nullptr});
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::optional && top.field == types.count)
                {
                    walk.data[walk.count - 1].field++;
                    kept = core::push(into, base == nullptr ? uint64_t{0} : uint64_t{base[bytecode::presence_offset(program, held)]});
                    continue;
                }
                bool fixed = row.kind == bytecode::record_kind_t::fixed;
                if (top.field >= (fixed ? row.length : types.count))
                {
                    walk.count--;
                    continue;
                }
                uint32_t field = top.field;
                walk.data[walk.count - 1].field++;
                uint32_t type = types.data[fixed ? 0 : field];
                uint64_t stride = type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(program, type - bytecode::RECORD_BASE).size;
                const uint8_t *at = base == nullptr ? nullptr : base + (fixed ? uint64_t{field} * stride : bytecode::field_offset(program, held, field));
                if (row.kind == bytecode::record_kind_t::enumeration)
                {
                    uint32_t tag = 0;
                    if (base != nullptr)
                    {
                        memcpy(&tag, base, sizeof(tag));
                    }
                    kept = (field != 0 || core::push(into, uint64_t{tag})) &&
                           core::push(&walk, _leaf_entry_t{.array = nullptr, .record = type - bytecode::RECORD_BASE, .field = 0, .at = field == tag ? at : nullptr, .start = 0, .place = 0, .map = nullptr});
                    continue;
                }
                if (type >= bytecode::TYPE_COUNT)
                {
                    kept = core::push(&walk, _leaf_entry_t{.array = nullptr, .record = type - bytecode::RECORD_BASE, .field = 0, .at = at, .start = 0, .place = 0, .map = nullptr});
                    continue;
                }
                kept = core::push(into, at == nullptr ? uint64_t{0} : _scalar_bits(at, static_cast<bytecode::type_t>(type)));
            }
            core::destroy(&scratch);
            core::destroy(&walk);
            return kept;
        }

        bool entry_arguments(const bytecode::program_t *program, uint32_t entry, core::array_t<uint64_t> *arguments)
        {
            return _fill_zero(arguments, bytecode::function(program, entry).parameters.count);
        }

        static uint64_t _work_bytes = WORK_BYTES_MOST;

        void set_work_bytes(uint64_t bytes)
        {
            _work_bytes = bytes;
        }

        uint64_t work_bytes()
        {
            return _work_bytes;
        }

        static uint64_t _unpaid_bytes = UNPAID_BYTES_MOST;

        void set_unpaid_bytes(uint64_t bytes)
        {
            _unpaid_bytes = bytes;
        }

        uint64_t unpaid_bytes()
        {
            return _unpaid_bytes;
        }

        input_work_t input_work()
        {
            return {.evaluator = {.limit = _work_bytes, .made = 0, .refused = false},
                    .vm = {.limit = _work_bytes, .made = 0, .refused = false},
                    .interpreter = {.limit = _work_bytes * WORK_INTERPRETER_TIMES, .made = 0, .refused = false},
                    .evaluator_unpaid = {.limit = _unpaid_bytes, .made = 0, .refused = false},
                    .interpreter_unpaid = {.limit = _unpaid_bytes * WORK_INTERPRETER_TIMES, .made = 0, .refused = false}};
        }

        // Whether `work` takes `size` more bytes: added, or refused past its limit, which it then remembers. The
        // count never passes the limit, so a later allocation that fits what is left is still made: a later run that
        // makes no more than its machine's own tables still runs and compares.
        static bool _takes(work_t *work, size_t size)
        {
            if (work->limit != 0 && size > work->limit - (work->made < work->limit ? work->made : work->limit))
            {
                work->refused = true;
                return false;
            }
            work->made += size;
            return true;
        }

        static void *_work_allocate(void *user_data, size_t size, size_t alignment)
        {
            work_allocator_t *allocator = static_cast<work_allocator_t *>(user_data);
            return _takes(allocator->work, size) ? core::allocate(allocator->parent, size, alignment) : nullptr;
        }

        static void *_work_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            work_allocator_t *allocator = static_cast<work_allocator_t *>(user_data);
            bool move = PYCO_SCRIPT_MOVED_BELOW > 0 && new_size == old_size; // the setting's (core/containers.h), no work of the run's
            return move || _takes(allocator->work, new_size) ? core::reallocate(allocator->parent, pointer, old_size, new_size, alignment) : nullptr;
        }

        static void _work_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            core::free(static_cast<work_allocator_t *>(user_data)->parent, pointer, size, alignment);
        }

        const allocator_t *working(work_allocator_t *allocator)
        {
            if (allocator->work == nullptr)
            {
                return allocator->parent;
            }
            allocator->view = {.allocate = _work_allocate, .reallocate = _work_reallocate, .free = _work_free, .user_data = allocator};
            return &allocator->view;
        }

        evaluator::ran_t run_evaluator(core::tracking_allocator_t *run, const bytecode::program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, evaluator::outcome_t *outcome,
                                       evaluator::mode_t mode)
        {
            outcome->allocator = core::allocator_of(run);
            return evaluator::run(program, entry, arguments, limits, outcome, mode);
        }

        static core::array_t<float> *_work_ratios = nullptr;

        void set_work_ratios(core::array_t<float> *ratios)
        {
            _work_ratios = ratios;
        }

        // Whether two runs that `trap` ended were ended alike by the host's functions, called as often.
        static bool _ends_alike(bytecode::trap_t trap, const hosted_end_t &one, const hosted_end_t &other)
        {
            return one.calls == other.calls && (trap != bytecode::trap_t::host_trap || one.host_trap == other.host_trap) &&
                   (trap != bytecode::trap_t::host_breach || (one.breach == other.breach && one.breach_value == other.breach_value));
        }

        static core::string_view_t _mode_text(uint32_t mode)
        {
            return mode == 0 ? core::text("") : mode == 1 ? core::text(" (moving the stacks at every call)") : core::text(" (the VM that charges)");
        }

        compared_t vm_alike(const allocator_t *allocator, const bytecode::verified_program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const evaluator::outcome_t *expected,
                            size_t expected_peak, core::string_builder_t *difference, input_work_t *work, uint64_t expected_made, compared_host_t *hosted)
        {
            // Each struct parameter or result of the entry an area of the caller's, zeroed, its address the argument
            // (01-3, R10): the struct parameters' in order, then the results', as the entry's slots number them.
            const bytecode::function_t function = bytecode::function(bytecode::program(program), entry);
            core::array_t<uint64_t> passed = {.allocator = allocator};
            core::array_t<place_t> places = {.allocator = allocator};
            core::array_t<uint32_t> area_first = {.allocator = allocator};
            core::array_t<uint32_t> area_record = {.allocator = allocator};
            core::array_t<uint64_t> leaves = {.allocator = allocator};
            core::array_t<uint8_t> text = {.allocator = allocator};
            core::array_t<uint64_t> elements = {.allocator = allocator};
            uint64_t size = 0;
            bool ready = core::resize(&passed, function.parameters.count);
            for (uint32_t index = 0; ready && index < function.parameters.count; index++)
            {
                passed.data[index] = index < arguments.count ? arguments.data[index] : 0;
            }
            for (uint32_t slot = 0; ready && slot < function.slots.count; slot++)
            {
                if (function.slots.data[slot].kind == bytecode::slot_kind_t::memory)
                {
                    continue;
                }
                size = bytecode::place_aligned(size);
                ready = size <= UINT32_MAX && core::push(&area_first, static_cast<uint32_t>(size)) && core::push(&area_record, function.slots.data[slot].record);
                size += bytecode::record_layout(program, function.slots.data[slot].record).size;
            }
            size = bytecode::place_aligned(size == 0 ? 1 : size);
            ready = ready && size <= UINT32_MAX && core::resize(&places, static_cast<uint32_t>(size / sizeof(place_t)));
            uint8_t *areas = reinterpret_cast<uint8_t *>(places.data);
            if (!ready)
            {
                core::destroy(&passed);
                core::destroy(&places);
                core::destroy(&area_first);
                core::destroy(&area_record);
                return compared_t::refused;
            }
            if (limits.recursion_limit == 0 || limits.step_budget == 0)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("a limit of 0, which the VM reads as its default")));
                return compared_t::different;
            }
            compared_t compared = compared_t::alike;
            core::array_t<uint64_t> results = {.allocator = allocator};
            if (!core::resize(&results, expected->results.count + 1))
            {
                compared = compared_t::refused;
            }
            // A third run, by the VM that charges, its stretches held to the rows it executes (each_row.h): where they
            // are summed. Its steps are every run's, whatever it charges beside them, and so is where a step budget
            // ends it (06 B1). Where that returned, and calls no host's function, three more: held to the work it did,
            // it returns, and held to one less, or to a drawn part of it, it ends by its budget (06 G8).
            uint32_t modes = bytecode::has_stretches(program) ? 3 : 2;
            uint64_t worked = 0;
            uint64_t part = 0;
            constexpr uint32_t CHARGING = 2;
            constexpr uint32_t ONE_LESS = 4;
            constexpr uint32_t IN_PART = 5;
            for (uint32_t mode = 0; mode < modes && compared == compared_t::alike; mode++)
            {
                memset(areas, 0, static_cast<size_t>(size));
                for (uint32_t index = 0, address = 0; index < function.parameters.count; index++)
                {
                    if (function.parameters.data[index] == bytecode::type_t::address)
                    {
                        passed.data[index] = reinterpret_cast<uint64_t>(areas + area_first.data[address++]);
                    }
                }
                // The context's stacks from a tracker of their own, uncapped, so a refusal there, as a sweep makes, is
                // told from R1's out_of_memory as the run's is (AQ161).
                core::tracking_allocator_t stacks = {.parent = allocator};
                context_t machine = {.allocator = allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = allocator}}, .user_data = hosted == nullptr || hosted->begin == nullptr ? nullptr : hosted->begin(hosted->user, 2 + mode)};
                vm::context_t &context = machine.machine;
                // The second run's maps hash their keys under a seed of the program's own bytes (plans/005-data 07 R3,
                // R21), so every program compared runs under seed 0 and another, each alike the oracles, which hash
                // nothing.
                const bytecode::program_t *block = bytecode::program(program);
                uint64_t map_seed = mode == 1 ? core::hash_bytes(block->block, block->size, 0) : 0;
                vm::options_t options = {.allocator = core::allocator_of(&stacks),
                                         .recursion_limit = limits.recursion_limit,
                                         .step_budget = limits.step_budget,
                                         .register_capacity = mode == 1 ? 1u : 0u,
                                         .relocate_at_every_call = mode == 1,
                                         .map_seed = map_seed};
                const bool charging = mode >= CHARGING;
                vm::each_row::counts_t counts = {};
                if (!(charging ? vm::each_row::create(options, &context) : vm::create(options, &context)))
                {
                    core::destroy(&stacks);
                    compared = compared_t::refused;
                    break;
                }
                // N16: the run's strings from a tracker of its own, capped, so an input holds no more than
                // RUN_BYTES_MOST and leaves none.
                // AQ200: and through the input's VM side, when it has one.
                work_allocator_t vm_work = {.parent = allocator, .work = work == nullptr || charging ? nullptr : &work->vm, .view = {}};
                core::tracking_allocator_t run = {.parent = working(&vm_work), .limit_bytes = RUN_BYTES_MOST};
                uint64_t made_before = work == nullptr ? 0 : work->vm.made;
                const core::view_t<const uint64_t> given = {.data = passed.data, .count = passed.count};
                vm::ran_t ran = charging ? vm::each_row::run_counted(&context, &counts, program, entry, given, results.data, core::allocator_of(&run), mode == CHARGING ? UINT64_MAX : mode == ONE_LESS ? worked - 1 : mode == IN_PART ? part : worked) : vm::run(&context, program, entry, given, results.data, core::allocator_of(&run));
                // AQ293: this run's bytes made against the evaluator's run of it, each mode alone.
                uint64_t run_made = work == nullptr ? 0 : work->vm.made - made_before;
                if (work != nullptr && expected_made >= WORK_RATIO_FLOOR)
                {
                    double ratio = static_cast<double>(run_made) / static_cast<double>(expected_made);
                    work->vm_ratio_most = ratio > work->vm_ratio_most ? ratio : work->vm_ratio_most;
                    if (_work_ratios != nullptr)
                    {
                        PYCO_SCRIPT_UNUSED(core::push(_work_ratios, static_cast<float>(ratio)));
                    }
                }
                if (ran == vm::ran_t::trapped && context.trap == bytecode::trap_t::out_of_memory && core::past_limit(&run) > 0)
                {
                    // The cap's end, not the language's (AQ161); one the evaluator's peak can't explain is a
                    // difference.
                    compared = expected_peak >= CAPPED_PEAK_LEAST ? compared_t::capped : compared_t::different;
                    if (compared == compared_t::different)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the VM's run passed the cap at ")) && core::append_unsigned(difference, core::peak_bytes(&run)) &&
                                           core::append(difference, core::text(" bytes live, the evaluator's peak ")) && core::append_unsigned(difference, expected_peak) &&
                                           core::append(difference, _mode_text(mode)));
                    }
                }
                else if (ran == vm::ran_t::trapped && context.trap == bytecode::trap_t::out_of_memory && core::refused_count(&run) > 0 && work != nullptr && work->vm.refused)
                {
                    // The input's VM side spent (AQ200): passed over, unless this run made more than WORK_RUN_TIMES
                    // times what the evaluator's run of it made (AQ293), a difference.
                    compared = run_made <= WORK_RUN_TIMES * expected_made ? compared_t::work_capped : compared_t::different;
                    if (compared == compared_t::different)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the VM's run made ")) && core::append_unsigned(difference, run_made) && core::append(difference, core::text(" bytes at the work cap, past ")) &&
                                           core::append_unsigned(difference, WORK_RUN_TIMES) && core::append(difference, core::text(" times the evaluator's run's ")) && core::append_unsigned(difference, expected_made) &&
                                           core::append(difference, _mode_text(mode)));
                    }
                }
                else if (ran == vm::ran_t::trapped && context.trap == bytecode::trap_t::out_of_memory && (core::refused_count(&run) > 0 || core::refused_count(&stacks) > 0))
                {
                    compared = compared_t::refused; // its allocator's refusal, which a sweep makes (AQ161)
                }
                else if (work != nullptr && expected_made >= WORK_RATIO_FLOOR && run_made > WORK_RUN_TIMES * expected_made)
                {
                    // AQ296: a run the cap did not cut is judged too, cap or no cap: past WORK_RUN_TIMES times what the
                    // evaluator's run of it made, a difference.
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the VM's run made ")) && core::append_unsigned(difference, run_made) && core::append(difference, core::text(" bytes, past ")) &&
                                       core::append_unsigned(difference, WORK_RUN_TIMES) && core::append(difference, core::text(" times the evaluator's run's ")) && core::append_unsigned(difference, expected_made) &&
                                       core::append(difference, _mode_text(mode)));
                    compared = compared_t::different;
                }
                else if (mode >= ONE_LESS)
                {
                    const uint64_t held = mode == ONE_LESS ? worked - 1 : part;
                    if (ran != vm::ran_t::trapped || context.trap != bytecode::trap_t::budget_exhausted || counts.counter.work <= held)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("a run that returned after work of ")) && core::append_unsigned(difference, worked) && core::append(difference, core::text(" ends otherwise than by its budget of ")) &&
                                           core::append_unsigned(difference, held) && core::append(difference, core::text(", after ")) && core::append_unsigned(difference, counts.counter.work));
                        compared = compared_t::different;
                    }
                }
                else if (!same(expected, ran, &context, results.data, difference))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, _mode_text(mode)));
                    compared = compared_t::different;
                }
                else if (charging && counts.arrived != counts.rows + vm::each_row::not_reached(&context, ran))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the charging VM's stretches add ")) && core::append_unsigned(difference, counts.arrived) && core::append(difference, core::text(" steps, its rows ")) &&
                                       core::append_unsigned(difference, counts.rows) && core::append(difference, core::text(" and ")) && core::append_unsigned(difference, vm::each_row::not_reached(&context, ran)) &&
                                       core::append(difference, core::text(" not reached")));
                    compared = compared_t::different;
                }
                else if (hosted != nullptr && ran == vm::ran_t::trapped &&
                         !_ends_alike(context.trap, {.calls = hosted->ends[1].calls, .host_trap = context.host_trap, .breach = context.breach, .breach_value = context.breach_value}, hosted->ends[1]))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the host's function ended the VM's run by another trap or breach than the evaluator's")));
                    compared = compared_t::different;
                }
                else if (ran != vm::ran_t::trapped)
                {
                    modes = mode == CHARGING && program->_host_callee_count == 0 ? IN_PART + 1 : modes;
                    worked = counts.counter.work;
                    part = 1 + core::hash_bytes(&worked, sizeof(worked), 0) % (worked - 1); // one that returns has worked for its call and its return
                    // The struct results' scalars, from the VM's areas, against the evaluator's, a string's bytes too.
                    core::clear(&leaves);
                    core::clear(&text);
                    core::clear(&elements);
                    bool decoded = true;
                    for (uint32_t slot = 0, area = 0; slot < function.slots.count && decoded; slot++)
                    {
                        bytecode::slot_kind_t kind = function.slots.data[slot].kind;
                        if (kind == bytecode::slot_kind_t::memory)
                        {
                            continue;
                        }
                        decoded = kind != bytecode::slot_kind_t::result || record_leaves(program, area_record.data[area], areas + area_first.data[area], &leaves, &text, &elements);
                        area++;
                    }
                    bool alike = decoded && leaves.count == expected->area_leaves.count && text.count == expected->text.count && (text.count == 0 || memcmp(text.data, expected->text.data, text.count) == 0) &&
                                 elements.count == expected->elements.count;
                    for (uint32_t index = 0; alike && index < elements.count; index++)
                    {
                        alike = _one_leaf(elements.data[index], expected->elements.data[index]);
                    }
                    for (uint32_t index = 0; alike && index < leaves.count; index++)
                    {
                        alike = _one_leaf(leaves.data[index], expected->area_leaves.data[index]);
                    }
                    if (!decoded)
                    {
                        compared = compared_t::refused;
                    }
                    else if (!alike)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the struct results differ: the evaluator's and the VM's")) && core::append(difference, _mode_text(mode)));
                        compared = compared_t::different;
                    }
                }
                // The areas' strings are the host's once the run ends, returned or trapped (005/05 R3).
                for (uint32_t area = 0; area < area_first.count; area++)
                {
                    charging ? vm::each_row::release_area(&context, area_record.data[area], areas + area_first.data[area]) : vm::release_area(&context, area_record.data[area], areas + area_first.data[area]);
                }
                charging ? vm::each_row::destroy(&context) : vm::destroy(&context);
                if (compared != compared_t::refused && (core::live_count(&run) != 0 || core::error_count(&run) != 0))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the VM's run left a string of its allocator's, or misused it")) && core::append(difference, _mode_text(mode)));
                    compared = compared_t::different;
                }
                core::destroy(&run);
                core::destroy(&stacks);
            }
            core::destroy(&results);
            core::destroy(&passed);
            core::destroy(&places);
            core::destroy(&area_first);
            core::destroy(&area_record);
            core::destroy(&leaves);
            core::destroy(&text);
            core::destroy(&elements);
            return compared;
        }

        static compared_t _generated(codegen::generated_t generated, core::string_builder_t *difference)
        {
            switch (generated)
            {
            case codegen::generated_t::generated:
                return compared_t::alike;
            case codegen::generated_t::refused:
                return compared_t::refused;
            case codegen::generated_t::limited:
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("codegen met a limit")));
                return compared_t::limited;
            case codegen::generated_t::faulted:
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" (codegen's structural check)")));
                return compared_t::different;
            }
            return compared_t::different;
        }

        static uint8_t _next_fill(filling_t *filling)
        {
            uint8_t fill = static_cast<uint8_t>(filling->seed + filling->count++);
            return filling->complement ? static_cast<uint8_t>(~fill) : fill;
        }

        static void *_filling_allocate(void *user_data, size_t size, size_t alignment)
        {
            filling_t *filling = static_cast<filling_t *>(user_data);
            void *block = core::allocate(filling->parent, size, alignment);
            if (block != nullptr)
            {
                memset(block, _next_fill(filling), size);
            }
            return block;
        }

        static void *_filling_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            filling_t *filling = static_cast<filling_t *>(user_data);
            void *block = core::reallocate(filling->parent, pointer, old_size, new_size, alignment);
            if (block != nullptr && new_size > old_size)
            {
                memset(static_cast<uint8_t *>(block) + old_size, _next_fill(filling), new_size - old_size);
            }
            return block;
        }

        static void _filling_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            core::free(static_cast<filling_t *>(user_data)->parent, pointer, size, alignment);
        }

        const allocator_t *filling(filling_t *filling)
        {
            filling->view = {.allocate = _filling_allocate, .reallocate = _filling_reallocate, .free = _filling_free, .user_data = filling};
            return &filling->view;
        }

        static bool _same_block(const bytecode::program_t *one, const bytecode::program_t *other)
        {
            return one->size == other->size && memcmp(one->block, other->block, one->size) == 0;
        }

        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::verified_program_t *program, core::string_builder_t *difference,
                                   core::view_t<const ir::function_t> plain, codegen::placing_t placing)
        {
            // Codegen's diagnostics are its limits', which `limited` says.
            diagnostics::list_t diagnostics = {.allocator = allocator};
            filling_t first_fill = {.parent = allocator, .seed = 0x3C, .complement = false, .count = 0, .view = {}};
            filling_t second_fill = {.parent = allocator, .seed = 0x3C, .complement = true, .count = 0, .view = {}};
            const allocator_t *first_filling = filling(&first_fill);
            const allocator_t *second_filling = filling(&second_fill);
            bytecode::verified_program_t first = {};
            bytecode::verified_program_t second = {};
            bytecode::verified_program_t undebugged = {};
            compared_t compared = _generated(codegen::generate(first_filling, ir, registry, &diagnostics, &first, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .placing = placing, .stretches = true, .unoptimized = plain}), difference);
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(second_filling, ir, registry, &diagnostics, &second, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .placing = placing, .stretches = true, .unoptimized = plain}), difference);
            }
            if (compared == compared_t::alike && !_same_block(bytecode::program(&first), bytecode::program(&second)))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the same IR generated twice gives different bytes")));
                compared = compared_t::different;
            }
            // The caller's copy, on its own allocator, is the same bytes again.
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, program, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .placing = placing, .stretches = true, .unoptimized = plain}), difference);
            }
            if (compared == compared_t::alike && !_same_block(bytecode::program(program), bytecode::program(&first)))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the same IR generated on another allocator gives different bytes")));
                compared = compared_t::different;
            }
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, &undebugged, difference, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .placing = placing, .unoptimized = plain}), difference);
            }
            for (uint32_t function = 0; compared == compared_t::alike && function < bytecode::function_count(bytecode::program(program)); function++)
            {
                bytecode::function_t with = bytecode::function(bytecode::program(program), function);
                bytecode::function_t without = bytecode::function(bytecode::program(&undebugged), function);
                if (with.code.count != without.code.count || memcmp(with.code.data, without.code.data, with.code.count * sizeof(uint32_t)) != 0 || with.frame_size != without.frame_size)
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("debug info changes function ")) && core::append_unsigned(difference, function) && core::append(difference, core::text("'s code")));
                    compared = compared_t::different;
                }
            }
            if (compared != compared_t::alike)
            {
                bytecode::destroy(program);
                *program = {};
            }
            bytecode::destroy(&first);
            bytecode::destroy(&second);
            bytecode::destroy(&undebugged);
            diagnostics::destroy(&diagnostics);
            return compared;
        }

        compared_t interpret(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, compared_host_t *hosted, interpreter::outcome_t *outcome,
                             interpreter::ran_t *ran, core::string_builder_t *difference, core::view_t<const ir::function_t> plain)
        {
            if (ir->host_functions.count == 0 || hosted == nullptr)
            {
                *ran = interpreter::run(ir, entry, {.data = nullptr, .count = 0}, limits, outcome);
                return compared_t::alike;
            }
            diagnostics::list_t diagnostics = {.allocator = allocator};
            bytecode::verified_program_t program = {};
            host_bridge_t bridge = {};
            compared_t compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, &program, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .stretches = true, .unoptimized = plain}), difference);
            if (compared == compared_t::alike)
            {
                bool bridged = hosted->give(&program, hosted->user) && make_bridge(allocator, &program, &bridge, hosted->begin == nullptr ? nullptr : hosted->begin(hosted->user, 0));
                if (bridged)
                {
                    interpreter::limits_t interpreting = limits;
                    interpreting.host = &bridge.caller;
                    *ran = interpreter::run(ir, entry, {.data = nullptr, .count = 0}, interpreting, outcome);
                    hosted->ends[0] = end_of(&bridge);
                    destroy(&bridge);
                }
                compared = bridged ? compared_t::alike : compared_t::refused;
                bytecode::destroy(&program);
            }
            diagnostics::destroy(&diagnostics);
            return compared;
        }

        compared_t run_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, const interpreter::outcome_t *expected,
                             bytecode::verified_program_t *program, core::string_builder_t *difference, input_work_t *work, core::view_t<const ir::function_t> plain, compared_host_t *hosted, codegen::placing_t placing)
        {
            compared_t compared = generates_alike(allocator, ir, registry, program, difference, plain, placing);
            hosted = ir->host_functions.count == 0 ? nullptr : hosted;
            host_bridge_t bridge = {};
            bool bridged = compared == compared_t::alike && hosted != nullptr && hosted->give(program, hosted->user) && make_bridge(allocator, program, &bridge, hosted->begin == nullptr ? nullptr : hosted->begin(hosted->user, 1));
            compared = compared == compared_t::alike && hosted != nullptr && !bridged ? compared_t::refused : compared;
            if (compared == compared_t::alike)
            {
                work_allocator_t evaluator_work = {.parent = allocator, .work = work == nullptr ? nullptr : &work->evaluator, .view = {}};
                core::tracking_allocator_t evaluated = {.parent = working(&evaluator_work), .limit_bytes = RUN_BYTES_MOST};
                evaluator::outcome_t outcome = {.allocator = allocator};
                // A verified program, so the evaluator trusts it (09 R8): an assumption broken is the verifier's gap.
                // The entry takes no declared argument; a struct parameter or result is an address its caller gives.
                core::array_t<uint64_t> arguments = {.allocator = allocator};
                if (!entry_arguments(bytecode::program(program), entry, &arguments))
                {
                    evaluator::destroy(&outcome);
                    core::destroy(&evaluated);
                    if (bridged)
                    {
                        destroy(&bridge);
                    }
                    return compared_t::refused;
                }
                evaluator::limits_t evaluating = {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .unpaid = work == nullptr ? nullptr : &work->evaluator_unpaid.made,
                                                  .unpaid_limit = work == nullptr ? 0 : work->evaluator_unpaid.limit,
                                                  .host = bridged ? &bridge.caller : nullptr};
                uint64_t evaluator_before = work == nullptr ? 0 : work->evaluator.made;
                evaluator::ran_t ran = run_evaluator(&evaluated, bytecode::program(program), entry, {.data = arguments.data, .count = arguments.count}, evaluating, &outcome, evaluator::mode_t::trusting);
                uint64_t evaluator_made = work == nullptr ? 0 : work->evaluator.made - evaluator_before;
                if (ran == evaluator::ran_t::unpaid)
                {
                    work->evaluator_unpaid.refused = true;
                    compared = compared_t::unpaid;
                }
                else if (ran == evaluator::ran_t::refused)
                {
                    compared = core::past_limit(&evaluated) > 0 ? compared_t::capped : work != nullptr && work->evaluator.refused ? compared_t::work_capped : compared_t::refused;
                }
                else if (ran != evaluator::ran_t::ran)
                {
                    core::string_view_t broken = evaluator::assumption_name(outcome.broken);
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the evaluator found a gap of the verifier's: ")) && core::append(difference, broken));
                    compared = compared_t::different;
                }
                else if (!same(expected, &outcome, difference))
                {
                    compared = compared_t::different;
                }
                else if (bridged && !_ends_alike(outcome.trap, end_of(&bridge), hosted->ends[0]))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the host was called otherwise from the IR than from the bytecode")));
                    compared = compared_t::different;
                }
                else
                {
                    if (bridged)
                    {
                        hosted->ends[1] = end_of(&bridge);
                    }
                    compared = vm_alike(allocator, program, entry, {.data = arguments.data, .count = arguments.count}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, core::peak_bytes(&evaluated), difference, work,
                                        evaluator_made, hosted);
                }
                if (compared == compared_t::alike && bridged && hosted->alike != nullptr && !hosted->alike(hosted->user, difference))
                {
                    compared = compared_t::different;
                }
                core::destroy(&arguments);
                evaluator::destroy(&outcome);
                core::destroy(&evaluated);
            }
            if (bridged)
            {
                destroy(&bridge);
            }
            return compared;
        }

        bool named_alike(const bytecode::program_t *built, const bytecode::program_t *optimized, core::string_builder_t *difference)
        {
            uint32_t count = bytecode::function_count(built);
            if (bytecode::function_count(optimized) != count)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the optimized program has another number of functions")));
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                core::string_view_t name = bytecode::function(built, index).name;
                uint32_t found_built = UINT32_MAX;
                uint32_t found_optimized = UINT32_MAX;
                bool in_built = bytecode::find(built, name, &found_built);
                bool in_optimized = bytecode::find(optimized, name, &found_optimized);
                if (!core::equal(bytecode::function(optimized, index).name, name) || in_built != in_optimized || found_built != found_optimized)
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("function ")) && core::append_unsigned(difference, index) && core::append(difference, core::text(", `")) && core::append(difference, name) &&
                                       core::append(difference, core::text("` at O0, is named or found otherwise optimized")));
                    return false;
                }
            }
            return true;
        }

        // ---- an instance and its twin -------------------------------------------------------------------------------

        // Whether `text` at its start holds `prefix` and then digits, within `length`; the whole, prefix and digits, in
        // `*taken`.
        static bool _digits_after(const char *text, uint32_t length, const char *prefix, uint32_t *taken)
        {
            uint32_t size = static_cast<uint32_t>(strlen(prefix));
            if (size > length || memcmp(text, prefix, size) != 0)
            {
                return false;
            }
            uint32_t count = 0;
            while (size + count < length && text[size + count] >= '0' && text[size + count] <= '9')
            {
                count++;
            }
            *taken = size + count;
            return count > 0;
        }

        bool bytecode_normal_form(core::string_view_t listing, core::string_builder_t *out)
        {
            static const char *const NUMBERED[] = {"function ", "record ", "constant ", "call "};
            bool kept = listing.length > 0 && listing.data[listing.length - 1] == '\n';
            uint32_t at = 0;
            while (at < listing.length && kept)
            {
                uint32_t end = at;
                while (end < listing.length && listing.data[end] != '\n')
                {
                    end++;
                }
                for (uint32_t index = at; index < end && kept;)
                {
                    const char *here = listing.data + index;
                    uint32_t left = end - index;
                    uint32_t taken = 0;
                    bool numbered = false;
                    for (uint32_t word = 0; word < sizeof(NUMBERED) / sizeof(NUMBERED[0]) && !numbered; word++)
                    {
                        numbered = (index == at || here[-1] == ' ') && _digits_after(here, left, NUMBERED[word], &taken);
                        if (numbered)
                        {
                            kept = core::append(out, core::text(NUMBERED[word])) && core::append(out, core::text("N"));
                        }
                    }
                    if (numbered)
                    {
                        index += taken;
                        continue;
                    }
                    uint32_t line = 0;
                    uint32_t column = 0;
                    if (_digits_after(here, left, " @", &line) && _digits_after(here + line, left - line, ":", &column))
                    {
                        index += line + column; // ` @line:column`
                        continue;
                    }
                    kept = core::append_byte(out, *here);
                    index++;
                }
                kept = kept && core::append_byte(out, '\n');
                at = end + 1;
            }
            return kept;
        }

        core::string_view_t function_block(core::string_view_t normal, core::string_view_t name)
        {
            static const char HEAD[] = "function N ";
            uint32_t head = sizeof(HEAD) - 1;
            for (uint32_t index = 0; index + head + name.length + 2 <= normal.length; index++)
            {
                bool starts = (index == 0 || normal.data[index - 1] == '\n') && memcmp(normal.data + index, HEAD, head) == 0 && memcmp(normal.data + index + head, name.data, name.length) == 0 &&
                              memcmp(normal.data + index + head + name.length, " (", 2) == 0;
                if (!starts)
                {
                    continue;
                }
                uint32_t end = index + 1;
                while (end < normal.length && !(normal.data[end - 1] == '\n' && end + head <= normal.length && memcmp(normal.data + end, HEAD, head) == 0))
                {
                    end++;
                }
                return {.data = normal.data + index, .length = end - index};
            }
            return {.data = nullptr, .length = 0};
        }

        bool compiles_as_twin(core::string_view_t normal, core::string_view_t instance, core::string_view_t twin, const core::string_view_t *names, const core::string_view_t *twins, uint32_t count,
                              core::string_builder_t *difference)
        {
            core::string_view_t made = function_block(normal, instance);
            core::string_view_t written = function_block(normal, twin);
            core::string_builder_t renamed = {.bytes = {.allocator = difference->bytes.allocator}};
            bool kept = true;
            for (uint32_t index = 0; index < made.length && kept;)
            {
                bool replaced = false;
                for (uint32_t name = 0; name < count && !replaced; name++)
                {
                    replaced = index + names[name].length <= made.length && memcmp(made.data + index, names[name].data, names[name].length) == 0;
                    if (replaced)
                    {
                        kept = core::append(&renamed, twins[name]);
                        index += names[name].length;
                    }
                }
                if (!replaced)
                {
                    kept = core::append_byte(&renamed, made.data[index]);
                    index++;
                }
            }
            bool alike = kept && made.length > 0 && written.length > 0 && core::equal(core::view(&renamed), written);
            if (!alike)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the instance `")) && core::append(difference, instance) && core::append(difference, core::text("`, its twin's names in it:\n")) &&
                                   core::append(difference, made.length > 0 ? core::view(&renamed) : core::text("(not in the listing)\n")) && core::append(difference, core::text("and its twin `")) &&
                                   core::append(difference, twin) && core::append(difference, core::text("`:\n")) && core::append(difference, written.length > 0 ? written : core::text("(not in the listing)\n")));
            }
            core::destroy(&renamed);
            return alike;
        }
    } // namespace differential
} // namespace pyco_script
