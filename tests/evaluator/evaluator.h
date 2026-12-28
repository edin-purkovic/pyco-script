#pragma once
// evaluator/evaluator.h - the bytecode evaluator (plans/003 07 R10): a test oracle, in the tests and never in the
// library, which the dependency check holds (no pyco_script::evaluator symbol may be in libpyco_script.a). It runs a
// program's function on scalar arguments, instruction by instruction, every operation through core's evaluator by the
// opcode table's evaluation column, with Lua-style windows of one register file (R2), the host's two limits as V14
// counts them, and its frames on a stack of its own, not C's (K3).
//
// From 07-2 every example and both fuzzes run on bytecode by it, compared with the IR interpreter by its rule
// (interpreter::same). It shares nothing with the VM but core's scalar operations and the opcode table.
//
// It checks every assumption plans/003 08 R1 lets the VM make, one list in two modes (R21): checking, for a program
// that may be malformed, where a broken assumption is `malformed`; and trusting, for a program the verifier accepted,
// where a broken one is a `gap`, the verifier's, in every build. Either way the outcome names the assumption.

#include "../host_caller/host_caller.h"

namespace pyco_script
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
            // AQ201: an input's count of the bytes its rows walk or move that no step and no counted allocation pays
            // for (`unpaid_of`), and its limit: each such row adds its bytes here before its work, at the row's upper
            // bound, and past the limit the run ends `unpaid`. Null for no count over runs; the run's own count is
            // the outcome's `unpaid_bytes` either way.
            uint64_t *unpaid;
            uint64_t unpaid_limit;
            // How it calls a host's functions (plans/007-boundary 02 B9); null for a program that calls none.
            const host_caller::caller_t *host;
        };

        // R1's twelve: what the VM assumes of a program the verifier accepted, each in R1's order.
        enum class assumption_t : uint8_t
        {
            none = 0,
            structure,  // 1: each function's record and views inside the block
            decoding,   // 2: every instruction decodes
            falls_off,  // 3: no instruction goes on past its function's end
            targets,    // 4: every target, entry and default an instruction's first word
            registers,  // 5: every register named inside the frame, and every frame at most 256
            operands,   // 6: a load's type, a constant's index and a table's index inside what the function has
            immediates, // 7: every immediate written canonical for its type
            calls,      // 8: a call's callee and counts its signature's, and a return's count its function's
            types,      // 9: every register read written on every path, its bits canonical for the type read
            traps,      // 10: a trap instruction's trap its row's
            counts,     // 11: every cycle passes a step or a call
            debug,      // 12: with debug info, every trapping instruction's range found, and each range in order
            // 13 (plans/005-data 01 R17): the records lie in containment order inside the block; each frame's access
            // lies in a memory slot at a field of its type; a reference is live, to a slot of the record its use
            // names, mutable where it is written through; a slot is written whole before a field store or any read;
            // a call's address arguments meet R17's call rules; and a return finds each result slot written.
            memory,
        };

        core::string_view_t assumption_name(assumption_t assumption);

        // AQ201's and AQ204's classes of unpaid work (unpaid_class_t, below).
        constexpr uint32_t UNPAID_CLASSES = 7;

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
            assumption_t broken; // the assumption a `malformed` or a `gap` broke, or none
            // The entry's struct results (plans/005-data 01 R5, R10): each result parameter's bytes, laid out by its
            // record, one after another, each at a multiple of 8, and each one's record.
            core::array_t<uint8_t> areas;
            core::array_t<uint32_t> area_records;
            // Each struct result's scalars in field order, as the IR's interpreter gives them (01-3, R10): the results
            // one after another, each from its `area_leaf_first` entry on, which the differential holds to the IR's.
            core::array_t<uint64_t> area_leaves;
            core::array_t<uint32_t> area_leaf_first;
            // A string in them, as the IR's interpreter gives one (plans/005-data 05): its bytes here, its leaf their
            // first offset in the high 32 bits and its length in the low 32, each appended in leaf order.
            core::array_t<uint8_t> text;
            // An array in them likewise (plans/005-data 06): its elements' leaves here, together, after each element's
            // own arrays, its leaf their first above its length.
            core::array_t<uint64_t> elements;
            // A `trap_message`'s message (plans/005-data 05 R28): its string's bytes, copied at the trap.
            core::array_t<uint8_t> message;
            bool has_message;
            uint64_t unpaid_bytes; // AQ201: the bytes this run's rows counted as unpaid work, each times its class's weight
            uint64_t unpaid_by_class[UNPAID_CLASSES]; // and each class's own bytes, unweighted (unpaid_class_t)
        };

        enum class mode_t : uint8_t
        {
            checking = 0, // the program may be malformed: a broken assumption is `malformed`
            trusting,     // the verifier accepted the program: a broken assumption is a `gap`, the verifier's
        };

        enum class ran_t : uint32_t
        {
            ran = 0,   // it returned or trapped, as `outcome` says
            refused,   // the allocator refused
            malformed, // checking mode: an assumption of R1's broke, `outcome->broken`, which the verifier refuses
            gap,       // trusting mode: an assumption broke on a program the verifier accepted, the verifier's gap
            unpaid,    // AQ201: a row's unpaid work would have passed the input's limit, so the run ended before it
        };

        // AQ201's closed table: what pays for each row's work. `constant` work needs nothing; `step` is a step the row
        // charges (R33's pairs, `sort`'s charge), counted besides wherever a pair holds more than a scalar;
        // `allocation` is one AQ200 counts, of at least the bytes walked; every other kind is counted, before the
        // row's work, by its formula: `record` the record's size (`copy`, `move_record`, `zero`, `copy_constant`),
        // `compare` the records' sizes at every depth and each string pair's shorter length, `payload` the case's
        // record's size, `element` one element's stride, `elements` the array's length times its stride, `moved`
        // the elements after the index times the stride, `text` the string's length (`<` and the rest by the shorter),
        // `search` the text and the pattern, `pattern` the pattern's length, `frame` the function's memory at a call
        // and at a return. `method` and `built_in` say their method's or built-in's own entry decides.
        enum class unpaid_t : uint8_t
        {
            unlisted = 0,
            constant,
            step,
            allocation,
            record,
            compare,
            payload,
            element,
            elements,
            moved,
            text,
            search,
            pattern,
            scan, // AQ203: `split`'s scans of every start, (the text - the separator + 1) x the separator, twice
            frame,
            method,
            built_in,
            map, // 005/07: a map's row, by its own formula (`_map_row`), in R13's classes
        };

        // AQ201's classes, by the code that works a counted byte and its rate, each with its weight: bytes moved or
        // compared by libc (`copied`, 1); leaves walked one by one through `core::evaluate` (`walked`); bytes searched
        // by `core::find_bytes` (`searched`); a record's counted leaves walked by `_count` to retain or release them
        // (`counted`, AQ204), wherever it is called from. A weight is the least power of two at which its class's worst
        // shape, run through the block target to UNPAID_BYTES_MOST, costs at most half the smaller hang bound with the
        // runs' spread (tests/spec/cases.h carries the figures).
        //
        // A map's work (plans/005-data 07 R13) in three classes of its own, counted as the VM does the work, whatever
        // the oracle's own model: a key's strings' bytes hashed (`hashed`); the keys a search compares, at most every
        // live one's bytes, a known seed's worst (`probed`); and an entry's bytes moved by a removal or appended, and
        // the index's slots an insert's growth remakes, two a key amortized (`rebuilt`). A copy on write and `keys()`
        // and `values()` are `copied`. Their weights are the calibration's (005/07-1, the auditor's ruling of
        // 2026-11-17): each the least power of two at which every shape's unpaid part, its time alone less its floor
        // (the same text at an unpaid bound of 0), at every size, is at most UNPAID_PART_MOST_*_MILLISECONDS. Here
        // `probed` 4: the block target's growing map looked up for an absent key, its scan `_map_find`, 547.4 ms at 2
        // and 281.8 to 283.2 ms at 4 (tests/spec/cases.h carries the rest).
        enum class unpaid_class_t : uint8_t
        {
            copied = 0,
            walked,
            searched,
            counted,
            hashed,
            probed,
            rebuilt,
        };

        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 16, 4, 4, 1, 4, 1};
        // The most a shape's unpaid part may cost alone on `fuzz`, both oracles' weights held to it: a quarter of each
        // target's hang bound as it stood when R13's weights were set (1,800 and 1,700 ms), fixed, so a bound raised
        // later does not raise what the weights allow (the auditor's ruling of 2026-11-17).
        constexpr uint32_t UNPAID_PART_MOST_SOURCE_MILLISECONDS = 450;
        constexpr uint32_t UNPAID_PART_MOST_BLOCK_MILLISECONDS = 425;

        unpaid_t unpaid_of(bytecode::opcode_t opcode);
        unpaid_t unpaid_of(bytecode::array_method_t method);
        unpaid_t unpaid_of(bytecode::built_in_t built_in);

        // Runs the function at `function` of `program` with `arguments`' bits, one per parameter, canonical for its
        // parameters' types, holding every step to R1's twelve and the memory assumption in `mode`. An address
        // parameter's argument is not read: the evaluator gives a struct parameter a zeroed struct of its own and a
        // struct result an area of its own, whose bytes the outcome then holds.
        ran_t run(const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome, mode_t mode = mode_t::checking);
        void destroy(outcome_t *outcome);
    } // namespace evaluator
} // namespace pyco_script
