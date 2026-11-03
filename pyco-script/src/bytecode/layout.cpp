// bytecode/layout.cpp - the layout of values in memory (bytecode.h, 005/01 R6): one routine, which the compiler's
// checks of sizes and the loader's records both use, so the two never disagree on a struct's bytes.

#include "bytecode.h"

namespace pyco_script
{
    namespace bytecode
    {
        layout_t scalar_layout(type_t type)
        {
            switch (type)
            {
            case type_t::boolean:
            case type_t::int8:
            case type_t::uint8:
                return {.size = 1, .alignment = 1, .depth = 0};
            case type_t::int16:
            case type_t::uint16:
                return {.size = 2, .alignment = 2, .depth = 0};
            case type_t::int32:
            case type_t::uint32:
            case type_t::float32:
                return {.size = 4, .alignment = 4, .depth = 0};
            case type_t::int64:
            case type_t::uint64:
            case type_t::float64:
            case type_t::address: // a register's, never a field's
                return {.size = 8, .alignment = 8, .depth = 0};
            }
            return {.size = 0, .alignment = 1, .depth = 0};
        }

        static uint64_t _saturating_add(uint64_t first, uint64_t second)
        {
            return first > UINT64_MAX - second ? UINT64_MAX : first + second;
        }

        // `size` rounded up to a multiple of `alignment`, a power of two, saturating.
        static uint64_t _aligned(uint64_t size, uint32_t alignment)
        {
            uint64_t mask = static_cast<uint64_t>(alignment) - 1;
            return size > UINT64_MAX - mask ? UINT64_MAX : (size + mask) & ~mask;
        }

        // A struct being laid out: its fields' bytes so far, its largest alignment and its deepest field's depth. The
        // one place a field is placed and a struct finished, which lay_out and lay_out_records both call (R6).
        struct _placing_t
        {
            uint64_t size;
            uint32_t alignment;
            uint32_t depth;
        };

        // The next field placed at the next multiple of its alignment: its offset.
        static uint64_t _place(_placing_t *placing, const layout_t &field)
        {
            uint64_t offset = _aligned(placing->size, field.alignment);
            placing->size = _saturating_add(offset, field.size);
            placing->alignment = field.alignment > placing->alignment ? field.alignment : placing->alignment;
            placing->depth = field.depth > placing->depth ? field.depth : placing->depth;
            return offset;
        }

        // The struct of `count` placed fields: its size rounded up to its alignment, one byte for none, and one level
        // deeper than its deepest field.
        static layout_t _finish(const _placing_t &placing, uint32_t count)
        {
            return {.size = count == 0 ? 1 : _aligned(placing.size, placing.alignment), .alignment = placing.alignment, .depth = placing.depth + 1};
        }

        layout_t lay_out(core::view_t<const layout_t> fields, uint64_t *offsets)
        {
            _placing_t placing = {.size = 0, .alignment = 1, .depth = 0};
            for (uint32_t index = 0; index < fields.count; index++)
            {
                uint64_t offset = _place(&placing, fields.data[index]);
                if (offsets)
                {
                    offsets[index] = offset;
                }
            }
            return _finish(placing, fields.count);
        }

        void lay_out_records(const program_t *program, layout_t *layouts, uint64_t *offsets)
        {
            // Each field's layout from its type, a scalar's or an earlier record's (containment order), placed as
            // lay_out places it.
            uint32_t count = record_count(program);
            uint32_t at = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                core::view_t<const uint32_t> fields = record(program, index).fields;
                _placing_t placing = {.size = 0, .alignment = 1, .depth = 0};
                for (uint32_t field = 0; field < fields.count; field++)
                {
                    uint32_t type = fields.data[field];
                    offsets[at++] = _place(&placing, type < TYPE_COUNT ? scalar_layout(static_cast<type_t>(type)) : layouts[type - RECORD_BASE]);
                }
                layouts[index] = _finish(placing, fields.count);
            }
        }
    } // namespace bytecode
} // namespace pyco_script
