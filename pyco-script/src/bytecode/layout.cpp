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
                return {.size = 1, .alignment = 1};
            case type_t::int16:
            case type_t::uint16:
                return {.size = 2, .alignment = 2};
            case type_t::int32:
            case type_t::uint32:
            case type_t::float32:
                return {.size = 4, .alignment = 4};
            case type_t::int64:
            case type_t::uint64:
            case type_t::float64:
                return {.size = 8, .alignment = 8};
            }
            return {.size = 0, .alignment = 1};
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

        layout_t lay_out(core::view_t<const layout_t> fields, uint64_t *offsets)
        {
            uint64_t size = 0;
            uint32_t alignment = 1;
            for (uint32_t index = 0; index < fields.count; index++)
            {
                const layout_t &field = fields.data[index];
                size = _aligned(size, field.alignment);
                if (offsets)
                {
                    offsets[index] = size;
                }
                size = _saturating_add(size, field.size);
                alignment = field.alignment > alignment ? field.alignment : alignment;
            }
            size = fields.count == 0 ? 1 : _aligned(size, alignment);
            return {.size = size, .alignment = alignment};
        }
    } // namespace bytecode
} // namespace pyco_script
