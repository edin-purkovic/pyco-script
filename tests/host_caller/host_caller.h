#pragma once
// host_caller/host_caller.h - how the two oracles call a host's function (plans/007-boundary 02 B9). Neither holds a
// value as the VM does: the IR's interpreter has a struct's scalars, and the evaluator words that name entries of its
// own. A host's function is written over the public header, so it reads the VM's. So an oracle gives each argument as
// the scalars a value comes down to, and takes each result back so, and the caller it was given makes the VM's values
// of the one and reads the other (differential/host_bridge.cpp). Neither oracle links the VM for it.

#include <pyco-script/src/bytecode/bytecode.h>

namespace pyco_script
{
    namespace host_caller
    {
        // A value: its scalars in field order, as an outcome's struct results are given (interpreter.h, evaluator.h): a
        // string's its bytes' first offset in `text` above their length, an array's or a map's its elements' leaves'
        // first in `elements` above their count, a span's the same of what it views. A scalar is its bits alone. A
        // function's is its function's index, and then what it captured, as the struct of those is given.
        struct value_t
        {
            core::array_t<uint64_t> leaves;
            core::array_t<uint8_t> text;
            core::array_t<uint64_t> elements;
        };

        inline void clear(value_t *value)
        {
            core::clear(&value->leaves);
            core::clear(&value->text);
            core::clear(&value->elements);
        }

        inline void destroy(value_t *value)
        {
            core::destroy(&value->leaves);
            core::destroy(&value->text);
            core::destroy(&value->elements);
        }

        // Where a value's leaves are being read: its own, or an array's among its elements.
        struct reading_t
        {
            const value_t *value;
            const uint64_t *leaves;
        };

        inline reading_t reading(const value_t *value)
        {
            return {.value = value, .leaves = value->leaves.data};
        }

        inline uint64_t next(reading_t *reading)
        {
            return *reading->leaves++;
        }

        // The string, or the elements and their count, a leaf names.
        inline core::string_view_t text_at(const reading_t &reading, uint64_t leaf)
        {
            return {.data = reinterpret_cast<const char *>(reading.value->text.data) + (leaf >> 32), .length = static_cast<uint32_t>(leaf)};
        }

        inline reading_t elements_at(const reading_t &reading, uint64_t leaf, uint32_t *count)
        {
            *count = static_cast<uint32_t>(leaf);
            return {.value = reading.value, .leaves = reading.value->elements.data + (leaf >> 32)};
        }

        // Where the oracle's run stands as it calls, for an entry the host's function starts inside it
        // (plans/007-boundary 03-1): its levels and its limit on them, and its steps and its budget. The caller counts
        // that entry's own on.
        struct standing_t
        {
            uint32_t depth;
            uint32_t recursion_limit;
            uint32_t deepest;
            uint64_t steps;
            uint64_t step_budget;
        };

        // Calls the host's function at `index` of the program. `values` holds one for each parameter and then each
        // declared result, as `bytecode::host_function_t::forms` gives them: an argument goes in and, where the
        // function may write it, comes back as it left it; a result comes back. `function` and `range` say where the
        // program calls it from. False when an allocator refused; else `*trap` is how the call ended the entry, or
        // `none`.
        struct caller_t
        {
            void *state;
            bool (*call)(void *state, uint32_t function, source::range_t range, uint32_t index, value_t *values, standing_t *standing, bytecode::trap_t *trap);
        };

        // As many values as a hand-built or a generated program's functions have.
        constexpr uint32_t VALUES_MAXIMUM = 32;
    } // namespace host_caller
} // namespace pyco_script
