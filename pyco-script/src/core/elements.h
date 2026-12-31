#pragma once
// core/elements.h - 09's `sum`, `min`, `max` and `fill` over a whole run of elements (plans/008-speed 06 V7), each what
// a loop of core/scalars.h's operation over them gives, to the bit, for the VM's rows. An element is one number, or the
// components of a vector, a quaternion or a matrix side by side, each component its own. internal.h includes this file
// after vectors.h; include internal.h, not this.

namespace pyco_script
{
    namespace core
    {
        // `count` elements of `components` numbers of `kind` at `at` added in their order to a zero, the sum written at
        // `to`. An integer's `integer_overflow`, with nothing written, when a component's total passes its type at any
        // element, though a later one would bring it back.
        scalar_trap_t sum_of_elements(scalar_kind_t kind, uint32_t components, const uint8_t *at, uint64_t count, uint8_t *to);
        // The least of `count` elements, one at least, or the greatest: the first, then `min(least, element)` in order,
        // component by component, written at `to`.
        void bound_of_elements(scalar_kind_t kind, uint32_t components, bool greatest, const uint8_t *at, uint64_t count, uint8_t *to);
        // The `size` bytes at `from`, which lie in none of them, written into each of `count` elements at `to`.
        void fill_elements(uint8_t *to, uint64_t count, const uint8_t *from, uint64_t size);
    } // namespace core
} // namespace pyco_script
