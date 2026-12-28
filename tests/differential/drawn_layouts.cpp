// differential/drawn_layouts.cpp - layouts drawn for a script's structs (drawn_layouts.h).

#include "drawn_layouts.h"

namespace pyco_script
{
    namespace differential
    {
        // A struct past this many bytes keeps its own layout, so few programs near a limit of 20's pass it by a draw.
        constexpr uint64_t _DRAWN_BYTES_MOST = 4096;

        // The next number below `bound` of a struct's own draw.
        static uint32_t _below(uint64_t *state, uint32_t bound)
        {
            *state += 0x9E3779B97F4A7C15ull;
            return static_cast<uint32_t>((core::mix64(*state) >> 32) * bound >> 32);
        }

        static uint64_t _rounded(uint64_t bytes, uint32_t alignment)
        {
            return (bytes + alignment - 1) / alignment * alignment;
        }

        // `type` onto the types still to look at, once.
        static bool _look(core::array_t<semantic::type_t> *types, semantic::type_t type)
        {
            for (uint32_t index = 0; index < types->count; index++)
            {
                if (semantic::same(types->data[index], type))
                {
                    return true;
                }
            }
            return core::push(types, type);
        }

        // The types of `count` fields from the symbol `first` on.
        static bool _look_at_fields(const semantic::model_t *model, core::array_t<semantic::type_t> *types, uint32_t first, uint32_t count)
        {
            bool kept = true;
            for (uint32_t field = 0; field < count && kept; field++)
            {
                kept = _look(types, semantic::symbol(model, {first + field}).type);
            }
            return kept;
        }

        // Whether every type `record` holds, by any path, has a text form: no function value, no interface value, no
        // parameter of a generic, and none the check has yet to type. False when an allocator refuses.
        static bool _has_form(const semantic::model_t *model, semantic::symbol_t record, bool *has)
        {
            const semantic::type_table_t *table = &model->types;
            core::array_t<semantic::type_t> types = {.allocator = model->allocator};
            bool kept = _look_at_fields(model, &types, record._value + 1, semantic::symbol(model, record).field_count);
            *has = true;
            for (uint32_t at = 0; at < types.count && kept && *has; at++)
            {
                semantic::type_t type = types.data[at];
                switch (semantic::kind_of(table, type))
                {
                case semantic::type_kind_t::boolean:
                case semantic::type_kind_t::int8:
                case semantic::type_kind_t::int16:
                case semantic::type_kind_t::int32:
                case semantic::type_kind_t::int64:
                case semantic::type_kind_t::uint8:
                case semantic::type_kind_t::uint16:
                case semantic::type_kind_t::uint32:
                case semantic::type_kind_t::uint64:
                case semantic::type_kind_t::float32:
                case semantic::type_kind_t::float64:
                case semantic::type_kind_t::string:
                case semantic::type_kind_t::vector:
                case semantic::type_kind_t::quaternion:
                case semantic::type_kind_t::matrix:
                case semantic::type_kind_t::handle:
                    break;
                case semantic::type_kind_t::structure:
                {
                    uint32_t symbol = semantic::structure_symbol(table, type);
                    kept = _look_at_fields(model, &types, symbol + 1, semantic::symbol(model, {symbol}).field_count);
                    break;
                }
                case semantic::type_kind_t::enumeration:
                {
                    uint32_t symbol = semantic::enumeration_symbol(table, type);
                    for (uint32_t index = 0; index < semantic::symbol(model, {symbol}).field_count && kept; index++)
                    {
                        const semantic::symbol_row_t &found = semantic::symbol(model, {symbol + 1 + index});
                        kept = _look_at_fields(model, &types, found.first_field, found.field_count);
                    }
                    break;
                }
                case semantic::type_kind_t::distinct:
                    kept = _look(&types, semantic::distinct_base(table, type));
                    break;
                case semantic::type_kind_t::optional:
                    kept = _look(&types, semantic::optional_value(table, type));
                    break;
                case semantic::type_kind_t::array:
                    kept = _look(&types, semantic::array_element(table, type));
                    break;
                case semantic::type_kind_t::fixed:
                    kept = _look(&types, semantic::fixed_element(table, type));
                    break;
                case semantic::type_kind_t::map:
                    kept = _look(&types, semantic::map_key(table, type)) && _look(&types, semantic::map_value(table, type));
                    break;
                case semantic::type_kind_t::none:
                case semantic::type_kind_t::error:
                case semantic::type_kind_t::untyped_integer:
                case semantic::type_kind_t::untyped_float:
                case semantic::type_kind_t::signature:
                case semantic::type_kind_t::results:
                case semantic::type_kind_t::result:
                case semantic::type_kind_t::span:
                case semantic::type_kind_t::interface:
                case semantic::type_kind_t::parameter:
                    *has = false;
                    break;
                }
            }
            core::destroy(&types);
            return kept;
        }

        static bool _give(void *user_data, const semantic::model_t *model, semantic::symbol_t record, core::view_t<const bytecode::layout_t> fields, core::array_t<uint32_t> *words)
        {
            layout_draw_t *draw = static_cast<layout_draw_t *>(user_data);
            if (draw->left.count < model->symbols.count && !core::resize(&draw->left, model->symbols.count))
            {
                return false;
            }
            if (draw->left.data[record._value])
            {
                return true; // asked again, answered as before
            }
            bytecode::layout_t own = bytecode::lay_out(fields, nullptr);
            bool formed = false;
            if (!_has_form(model, record, &formed))
            {
                return false;
            }
            uint64_t state = core::mix64(draw->seed ^ core::mix64(record._value));
            uint32_t choice = _below(&state, 6); // one left as it is, one given its own, four drawn
            if (!formed || choice == 0 || own.size > _DRAWN_BYTES_MOST)
            {
                draw->left.data[record._value] = true;
                return true;
            }
            uint32_t alignment = own.alignment;
            while (choice > 1 && alignment < bytecode::PLACE_ALIGNMENT && _below(&state, 2) == 0)
            {
                alignment *= 2;
            }
            uint32_t first = words->count;
            if (!core::push(words, 0u) || !core::push(words, alignment))
            {
                return false;
            }
            uint64_t end = 0;
            for (uint32_t field = 0; field < fields.count; field++)
            {
                const bytecode::layout_t &held = fields.data[field];
                uint64_t gap = choice > 1 && _below(&state, 3) == 0 ? 1 + _below(&state, 20) : 0;
                uint64_t offset = _rounded(end + gap, held.alignment);
                if (!core::push(words, static_cast<uint32_t>(offset)))
                {
                    return false;
                }
                end = offset + held.size;
            }
            uint64_t after = choice > 1 && _below(&state, 3) == 0 ? 1 + _below(&state, 20) : 0;
            uint64_t size = _rounded(end + after, alignment);
            words->data[first] = static_cast<uint32_t>(size == 0 ? alignment : size);
            draw->drawn += choice > 1 ? 1 : 0;
            draw->raised += alignment == bytecode::PLACE_ALIGNMENT && own.alignment < alignment ? 1 : 0;
            draw->plain += choice == 1 ? 1 : 0;
            return true;
        }

        semantic::layout_giver_t drawn_layouts(layout_draw_t *draw)
        {
            return {.user_data = draw, .give = _give};
        }

        void destroy(layout_draw_t *draw)
        {
            core::destroy(&draw->left);
        }
    } // namespace differential
} // namespace pyco_script
