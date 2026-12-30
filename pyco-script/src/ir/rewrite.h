#pragma once
// ir/rewrite.h - the seams between the passes' files (passes.cpp, numbering.cpp), which no other module sees: the graph
// and the dominators a pass reads, and the rewrite it leaves for the one rebuild every pass ends in (R9).

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        template <typename T>
        static bool _fill(core::array_t<T> *array, uint32_t count, const T &value)
        {
            if (!core::resize(array, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                array->data[index] = value;
            }
            return true;
        }

        inline uint32_t _terminator(const function_t *function, uint32_t block)
        {
            const block_t &row = function->blocks.data[block];
            return row.first_instruction + row.instruction_count - 1;
        }

        // The function's graph as the passes read it: each edge's terminator, and each block's incoming edges in CSR
        // form, in the order of their terminators' blocks.
        struct _graph_t
        {
            core::array_t<uint32_t> owner;          // each edge's terminator; UINT32_MAX for an edge no block holds
            core::array_t<uint32_t> first_incoming; // each block's first in `incoming`, and one entry past the last
            core::array_t<uint32_t> incoming;       // edges
        };

        void _destroy(_graph_t *graph);
        bool _read_graph(const function_t *function, _graph_t *graph);

        // Which blocks stand before which on every way from the entry: each block's numbers as the dominators' tree is
        // entered and left, so a query is two comparisons; and the blocks in reverse postorder.
        struct _dominance_t
        {
            core::array_t<uint32_t> order;
            core::array_t<uint32_t> entered;
            core::array_t<uint32_t> left;
        };

        void _destroy(_dominance_t *dominance);
        bool _read_dominance(const function_t *function, const _graph_t *graph, _dominance_t *dominance);

        inline bool _dominates(const _dominance_t *dominance, uint32_t first, uint32_t second)
        {
            return dominance->entered.data[first] <= dominance->entered.data[second] && dominance->left.data[second] <= dominance->left.data[first];
        }

        // What a value becomes where it is used: itself, another value, or a constant of its type.
        struct _becomes_t
        {
            uint32_t value;
            bool constant;
            uint64_t bits;
        };

        struct _rewrite_t
        {
            core::array_t<_becomes_t> becomes; // each value's
            core::array_t<uint8_t> dropped;    // each value: a block parameter that goes, and its arguments with it
            core::array_t<uint8_t> removed;    // each instruction: it goes
            core::array_t<uint32_t> taken;     // each instruction: the edge a terminator becomes a jump along, or UINT32_MAX
            core::array_t<uint8_t> unreached;  // each block: it goes, since no edge reaches it
            core::array_t<uint32_t> appended;  // each block: the block merged into its end, its terminator gone, or NO_BLOCK
            core::array_t<uint32_t> into;      // each region: itself when kept, or the kept region it is dissolved into
            core::array_t<uint32_t> stands;    // each slot: itself, or the element slot whose binding stands for its own
            core::array_t<uint8_t> writes;     // each instruction: a binding that is for writing from now on
        };

        // 008/02's first pass (numbering.cpp).
        bool _numbering(const program_t *program, const function_t *function, _rewrite_t *rewrite);
    } // namespace ir
} // namespace pyco_script
