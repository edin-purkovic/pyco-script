#pragma once
// evaluator/evaluator.h - the bytecode evaluator (plans/003 07 R10): a test oracle, in the tests and never in the
// library, which the dependency check holds (no pyco::evaluator symbol may be in libpyco.a). It runs a program's
// function on scalar arguments, instruction by instruction, every operation through core's evaluator by the opcode
// table's evaluation column, with Lua-style windows of one register file (R2), the host's two limits as V14 counts
// them, and its frames on a stack of its own, not C's (K3).
//
// From 07-2 every example and both fuzzes run on bytecode by it, compared with the IR interpreter by its rule
// (interpreter::same). It shares nothing with the VM but core's scalar operations and the opcode table.

#include <pyco/src/bytecode/bytecode.h>

namespace pyco
{
    namespace evaluator
    {
        // The host's limits on one entry, as the IR interpreter takes them: a call that would nest deeper than
        // `recursion_limit` traps with `stack_overflow` instead of being made, and the entry traps with
        // `budget_exhausted` when its steps pass `step_budget`. The entry counts one level, then one step.
        struct limits_t
        {
            uint32_t recursion_limit;
            uint64_t step_budget;
        };

        // How an entry ended: its results' bits, the write-backs included, or the trap it raised, where, and in which
        // function: the trapping instruction's debug range, or the function's name for a trap at the entry, both
        // empty without debug info, and the instruction's word offset.
        struct outcome_t
        {
            const allocator_t *allocator; // 0 = the heap
            bytecode::trap_t trap;        // none: it returned
            source::range_t range;
            uint32_t function;
            uint32_t offset;
            core::array_t<uint64_t> results;
            core::array_t<bytecode::type_t> types;
            uint64_t steps;
            uint32_t deepest;
        };

        enum class ran_t : uint32_t
        {
            ran = 0,   // it returned or trapped, as `outcome` says
            refused,   // the allocator refused
            malformed, // an instruction did not decode, or read or wrote past its frame, its code or its tables, which
                       // stage 08's verifier refuses before a program runs
        };

        // Runs the function at `function` of `program` with `arguments`' bits, one per parameter, canonical for its
        // parameters' types.
        ran_t run(const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome);
        void destroy(outcome_t *outcome);
    } // namespace evaluator
} // namespace pyco
