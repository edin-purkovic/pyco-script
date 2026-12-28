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

        layout_t lay_out_fixed(layout_t element, uint32_t length)
        {
            // Saturating as every size does, so a nesting of lengths past every limit is a size too large, never a
            // wrap.
            uint64_t size = element.size > UINT64_MAX / (length == 0 ? 1 : length) ? UINT64_MAX : element.size * length;
            return length == 0 ? layout_t{.size = 1, .alignment = 1, .depth = element.depth + 1} : layout_t{.size = size, .alignment = element.alignment, .depth = element.depth + 1};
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

        // 20's C layout of an enum with payloads: `struct { uint32_t tag; union { ... } payload; }`, the union as large
        // as its largest payload and as aligned as its most aligned, so the tag is a field and the union a field after
        // it. The union so far grown by a payload:
        static void _join(layout_t *joined, const layout_t &payload)
        {
            joined->size = payload.size > joined->size ? payload.size : joined->size;
            joined->alignment = payload.alignment > joined->alignment ? payload.alignment : joined->alignment;
            joined->depth = payload.depth > joined->depth ? payload.depth : joined->depth;
        }

        // The enum of a joined union: its layout, and the union's offset.
        static layout_t _enumeration(const layout_t &joined, uint64_t *payload_offset)
        {
            _placing_t placing = {.size = 0, .alignment = 1, .depth = 0};
            _place(&placing, scalar_layout(type_t::uint32));
            *payload_offset = _place(&placing, joined);
            return _finish(placing, 2);
        }

        layout_t lay_out_enumeration(core::view_t<const layout_t> payloads, uint64_t *payload_offset)
        {
            layout_t joined = {.size = 0, .alignment = 1, .depth = 0};
            for (uint32_t index = 0; index < payloads.count; index++)
            {
                _join(&joined, payloads.data[index]);
            }
            uint64_t offset = 0;
            layout_t layout = _enumeration(joined, &offset);
            if (payload_offset)
            {
                *payload_offset = offset;
            }
            return layout;
        }

        layout_t lay_out_optional(layout_t value, uint64_t *presence_offset)
        {
            const layout_t fields[] = {value, scalar_layout(type_t::uint8)};
            uint64_t offsets[2] = {};
            layout_t layout = lay_out({.data = fields, .count = 2}, offsets);
            if (presence_offset)
            {
                *presence_offset = offsets[1];
            }
            return layout;
        }

        void lay_out_records(const program_t *program, layout_t *layouts, uint64_t *offsets, uint32_t first)
        {
            // Each field's layout from its type, a scalar's or an earlier record's (containment order), placed as
            // lay_out places it; an enum's payloads each at its union's offset (plans/005-data 03 R9), an optional's
            // payload at 0 (plans/005-data 04 R5), a string one word (plans/005-data 05 R1), an array one word, its
            // element's field at 0 (06 R1), which no access reaches, and a fixed array its elements, its field at 0.
            uint32_t count = record_count(program);
            uint32_t at = 0; // `offsets` from the first record's first field
            for (uint32_t index = first; index < count; index++)
            {
                record_t row = record(program, index);
                // Every kind named, no default (AQ295): a kind added is a compile error here, never a struct's layout.
                switch (row.kind)
                {
                case record_kind_t::string:
                    layouts[index] = {.size = 8, .alignment = 8, .depth = 1};
                    break;
                case record_kind_t::array:
                    // A word that points at its header, one level deep whatever its element (plans/005-data 06 R1,
                    // R25, E9918): the element may be a later record, a type that holds an array of itself.
                    layouts[index] = {.size = 8, .alignment = 8, .depth = 1};
                    offsets[at++] = 0;
                    break;
                case record_kind_t::map:
                    // A word that points at its block, one level deep (plans/005-data 07 R1); its key's and its value's
                    // fields at 0, which no access reaches.
                    layouts[index] = {.size = 8, .alignment = 8, .depth = 1};
                    offsets[at++] = 0;
                    offsets[at++] = 0;
                    break;
                case record_kind_t::span:
                    // Two words, its first element's address, then its length and its element's size (07 R23, R28);
                    // its element's field at 0, which no access reaches.
                    layouts[index] = {.size = 16, .alignment = 8, .depth = 1};
                    offsets[at++] = 0;
                    break;
                case record_kind_t::function:
                    // Two words, its function's index and its captures' address (006/01 R1); no fields.
                    layouts[index] = {.size = 16, .alignment = 8, .depth = 1};
                    break;
                case record_kind_t::interface:
                    // Two words, its block's address and its table's (006/02 R1), one level deep whatever it holds, as
                    // an array's elements are; its fields its members (R3), at 0, which no access reaches.
                    layouts[index] = {.size = 16, .alignment = 8, .depth = 1};
                    for (uint32_t field = 0; field < row.fields.count; field++)
                    {
                        offsets[at++] = 0;
                    }
                    break;
                case record_kind_t::fixed:
                {
                    // Its elements in place from 0, by the element's layout alone (005/06 R2).
                    uint32_t element = row.fields.data[0];
                    layouts[index] = lay_out_fixed(element < TYPE_COUNT ? scalar_layout(static_cast<type_t>(element)) : layouts[element - RECORD_BASE], row.length);
                    offsets[at++] = 0;
                    break;
                }
                case record_kind_t::optional:
                    layouts[index] = lay_out_optional(layouts[row.fields.data[0] - RECORD_BASE], nullptr);
                    offsets[at++] = 0;
                    break;
                case record_kind_t::enumeration:
                {
                    layout_t joined = {.size = 0, .alignment = 1, .depth = 0};
                    for (uint32_t field = 0; field < row.fields.count; field++)
                    {
                        _join(&joined, layouts[row.fields.data[field] - RECORD_BASE]);
                    }
                    uint64_t offset = 0;
                    layouts[index] = _enumeration(joined, &offset);
                    for (uint32_t field = 0; field < row.fields.count; field++)
                    {
                        offsets[at++] = offset;
                    }
                    break;
                }
                case record_kind_t::structure:
                case record_kind_t::vector:
                case record_kind_t::quaternion:
                case record_kind_t::matrix:
                {
                    // Its fields in order, each at its alignment; or, a host's struct, as its host declares it, its
                    // fields' types giving its depth alone (plans/007-boundary 01 H5).
                    core::view_t<const uint32_t> declared = declared_layout(program, row);
                    _placing_t placing = {.size = 0, .alignment = 1, .depth = 0};
                    for (uint32_t field = 0; field < row.fields.count; field++, at++)
                    {
                        uint32_t type = row.fields.data[field];
                        offsets[at] = _place(&placing, type < TYPE_COUNT ? scalar_layout(static_cast<type_t>(type)) : layouts[type - RECORD_BASE]);
                        offsets[at] = declared.count > 0 ? declared.data[DECLARED_LAYOUT_WORDS + field] : offsets[at];
                    }
                    layouts[index] = _finish(placing, row.fields.count);
                    if (declared.count > 0)
                    {
                        layouts[index].size = declared.data[0];
                        layouts[index].alignment = declared.data[1];
                    }
                    break;
                }
                }
            }
        }
    } // namespace bytecode
} // namespace pyco_script
