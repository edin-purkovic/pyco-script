// ir/places.cpp - one question, one answer (plans/008-speed 02 M1): what a row does to one place, and what that means
// for another. The passes over memory ask it here alone, by `touch_of`, the places' paths and what each element is
// bound in.

#include "rewrite.h"

namespace pyco_script
{
    namespace ir
    {
        void _destroy(_bound_t *bound)
        {
            core::destroy(&bound->binding);
            core::destroy(&bound->root);
        }

        // A binding stands before what is bound in it in the blocks' order, so its container's root is known.
        bool _read_bound(const function_t *function, _bound_t *bound)
        {
            bound->function = function;
            if (!_fill(&bound->binding, function->slots.count, UINT32_MAX) || !core::resize(&bound->root, function->slots.count))
            {
                return false;
            }
            for (uint32_t slot = 0; slot < function->slots.count; slot++)
            {
                bound->root.data[slot] = slot;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (operation_info(row.opcode).form == form_t::element_reference)
                {
                    const uint32_t slot = function->accesses.data[row.first_access].slot;
                    bound->binding.data[slot] = instruction;
                    bound->root.data[slot] = bound->root.data[function->accesses.data[row.first_access + 1].slot];
                }
            }
            return true;
        }

        access_t _container(const _bound_t *bound, uint32_t slot)
        {
            return _place_of(bound->function, bound->rewrite, bound->function->instructions.data[bound->binding.data[slot]].first_access + 1);
        }

        bool _is_place(const _bound_t *bound, const access_t &first, const access_t &second)
        {
            const uint32_t *steps = _steps_of(bound->function, bound->rewrite);
            bool same = first.slot == second.slot && first.index_count == second.index_count;
            for (uint32_t step = 0; step < first.index_count && same; step++)
            {
                same = steps[first.first_index + step] == steps[second.first_index + step];
            }
            return same;
        }

        static bool _paths_meet(const _bound_t *bound, const access_t &first, const access_t &second)
        {
            const uint32_t *steps = _steps_of(bound->function, bound->rewrite);
            return paths_meet(0, {.data = steps + first.first_index, .count = first.index_count}, 0, {.data = steps + second.first_index, .count = second.index_count});
        }

        bears_t _bears(const _bound_t *bound, const access_t &touched, const access_t &kept)
        {
            if (bound->root.data[touched.slot] != bound->root.data[kept.slot])
            {
                return bears_t::nothing;
            }
            if (touched.slot == kept.slot)
            {
                return _paths_meet(bound, touched, kept) ? bears_t::meets : bears_t::nothing;
            }
            for (uint32_t at = kept.slot; bound->binding.data[at] != UINT32_MAX;)
            {
                const access_t container = _container(bound, at);
                at = container.slot;
                if (at == touched.slot)
                {
                    return _paths_meet(bound, touched, container) ? bears_t::leads : bears_t::nothing;
                }
            }
            for (uint32_t at = touched.slot; bound->binding.data[at] != UINT32_MAX;)
            {
                const access_t container = _container(bound, at);
                at = container.slot;
                if (at == kept.slot)
                {
                    return _paths_meet(bound, container, kept) ? bears_t::within : bears_t::nothing;
                }
            }
            // Two elements of one place, which may be one element: by the paths in them. Any others by nothing.
            const bool elements = bound->binding.data[touched.slot] != UINT32_MAX && bound->binding.data[kept.slot] != UINT32_MAX;
            return !elements || !_is_place(bound, _container(bound, touched.slot), _container(bound, kept.slot)) || _paths_meet(bound, touched, kept) ? bears_t::meets : bears_t::nothing;
        }

        bool _lies_in(const _bound_t *bound, const access_t &kept, uint32_t element)
        {
            uint32_t at = kept.slot;
            while (at != element && bound->binding.data[at] != UINT32_MAX)
            {
                at = _container(bound, at).slot;
            }
            return at == element;
        }

        bool _is_through_writing(const _bound_t *bound, const access_t &kept)
        {
            bool writing = false;
            for (uint32_t at = kept.slot; bound->binding.data[at] != UINT32_MAX && !writing; at = _container(bound, at).slot)
            {
                writing = binds_writable(bound->function->instructions.data[bound->binding.data[at]]);
            }
            return writing;
        }

        // Whether an element that `kept` lies in is bound, for writing or for reading as `writing` says, in what
        // `touched` may lead to.
        static bool _is_pinned(const _bound_t *bound, const access_t &touched, const access_t &kept, bool writing)
        {
            for (uint32_t at = kept.slot; bound->binding.data[at] != UINT32_MAX;)
            {
                const uint32_t binding = bound->binding.data[at];
                const access_t container = _container(bound, at);
                const bears_t bears = _bears(bound, touched, container);
                if (bears != bears_t::nothing && bears != bears_t::within && binds_writable(bound->function->instructions.data[binding]) == writing)
                {
                    return true;
                }
                at = container.slot;
            }
            return false;
        }

        bool _ends(const _bound_t *bound, touch_t touch, const access_t &touched, const access_t &kept)
        {
            const bears_t bears = _bears(bound, touched, kept);
            switch (touch)
            {
            case touch_t::reads:
            case touch_t::binds:
                return false;
            case touch_t::writes:
            case touch_t::refers_mutable:
                return bears != bears_t::nothing;
            case touch_t::binds_mutable:
                return bears == bears_t::leads ? _is_pinned(bound, touched, kept, false) : bears != bears_t::nothing;
            case touch_t::copies:
            case touch_t::refers:
                return _is_pinned(bound, touched, kept, true);
            }
            return true;
        }
    } // namespace ir
} // namespace pyco_script
