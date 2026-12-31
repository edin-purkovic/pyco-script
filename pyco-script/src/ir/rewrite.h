#pragma once
// ir/rewrite.h - the seams between the passes' files (passes.cpp, numbering.cpp, forwarding.cpp), which no other module
// sees: the graph and the dominators a pass reads, what a row does to a place (places.cpp), and the rewrite it leaves
// for the one rebuild every pass ends in (R9).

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

        // What a row is from now on: its operation and its immediate, with the operands, the results and the accesses
        // that it has.
        struct _turned_t
        {
            opcode_t opcode;
            uint32_t immediate;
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
            core::array_t<_turned_t> turned;   // each instruction: itself, or what it becomes
            core::array_t<uint8_t> elements;   // each slot: an element slot from now on, which its one maker binds
            core::array_t<access_t> places;    // each access: the place it names from now on, by `steps`; none, for the function's own
            core::array_t<uint32_t> steps;
        };

        inline const uint32_t *_steps_of(const function_t *function, const _rewrite_t *rewrite)
        {
            return rewrite->places.count > 0 ? rewrite->steps.data : function->path.data;
        }

        // An access as the rows before have it.
        inline access_t _place_of(const function_t *function, const _rewrite_t *rewrite, uint32_t access)
        {
            access_t place = rewrite->places.count > 0 ? rewrite->places.data[access] : function->accesses.data[access];
            place.slot = rewrite->stands.data[place.slot];
            return place;
        }

        // ---- places (places.cpp) ------------------------------------------------------------------------------------

        // What each element slot is bound in, as a rewrite has it by now.
        struct _bound_t
        {
            const function_t *function;
            const _rewrite_t *rewrite;
            core::array_t<uint32_t> binding; // each element slot's `element_reference`, or UINT32_MAX
            core::array_t<uint32_t> root;    // each slot's: the slot that holds what it is bound in, itself for none
        };

        void _destroy(_bound_t *bound);
        bool _read_bound(const function_t *function, _bound_t *bound);
        access_t _container(const _bound_t *bound, uint32_t slot); // where an element slot is bound: its container's place
        bool _is_place(const _bound_t *bound, const access_t &first, const access_t &second);

        // How what a row does at one place, `touched`, bears on another, `kept`. Places in different slots meet through
        // elements alone.
        enum class bears_t : uint32_t
        {
            nothing = 0,
            within, // `touched` is in an element, however deep, that is bound in `kept`
            leads,  // `kept` is in an element, however deep, that is bound in `touched`
            meets,  // one holds the other, or both are in elements that may be one, whatever their numbers
        };

        bears_t _bears(const _bound_t *bound, const access_t &touched, const access_t &kept);
        bool _lies_in(const _bound_t *bound, const access_t &kept, uint32_t element); // it is in that slot, or in what is bound in it
        bool _is_through_writing(const _bound_t *bound, const access_t &kept); // an element that it lies in is bound for writing
        // Whether `kept`, read after a row that touches `touched`, may give something else than before it, stand
        // somewhere else, or be reached through an element's reference that may not live over the row (R43).
        bool _ends(const _bound_t *bound, touch_t touch, const access_t &touched, const access_t &kept);

        // ---- passes (008/02) ----------------------------------------------------------------------------------------

        bool _numbering(const program_t *program, const function_t *function, _rewrite_t *rewrite);
        bool _forwarding(const program_t *program, const function_t *function, _rewrite_t *rewrite);
    } // namespace ir
} // namespace pyco_script
