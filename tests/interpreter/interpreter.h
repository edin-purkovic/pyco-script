#pragma once
// interpreter/interpreter.h - the IR interpreter (plans/003 06 R10): a test oracle, in the tests and never in the
// library, which the dependency check holds (no pyco_script::interpreter symbol may be in libpyco_script.a). It runs a
// built IR function on scalar arguments, every operation through core's evaluator (core/evaluate.h), the one the
// constant folder calls, with its frames on a stack of its own, not C's (K3), and the host's two limits as V14 counts
// them.
//
// The spec runner judges every example's run expectations by it, at O0 from 06-1 (V16, amended by R10), and stages 07
// to 09 are checked against it. It shares nothing with the VM but core's scalar operations.

#include "../host_caller/host_caller.h"

#include <pyco-script/src/ir/ir.h>

namespace pyco_script
{
    namespace interpreter
    {
        // The host's limits on one entry (05 "Limits the host sets", 20 "Steps and depth"), as V8's execution context
        // will take them: a call that would nest deeper than `recursion_limit` traps with `stack_overflow` instead of
        // being made, and the entry traps with `budget_exhausted` when its steps pass `step_budget`. The entry itself
        // counts one step and one level, as any call of a script function does (R5), and a call that meets both limits
        // traps with `stack_overflow`, since a call not made is no step.
        struct limits_t
        {
            uint32_t recursion_limit;
            uint64_t step_budget;
            // The allocator the run's capped tracker takes its blocks from, or null for the outcome's: a fuzz gives
            // the interpreter's side of an input's work here (differential's WORK_BYTES_MOST, AQ200), so a run it
            // refuses ends `refused`, which the fuzz reads from that side.
            const allocator_t *run_parent;
            // AQ201: an input's count of the bytes its forms walk or move that no step and no counted allocation pays
            // for (`unpaid_of`, a leaf 8 bytes), and its limit: each such form adds its bytes before its work, and past
            // the limit the run ends `unpaid`. Null for no count over runs; the run's own is the outcome's.
            uint64_t *unpaid;
            uint64_t unpaid_limit;
            // How it calls a host's functions (plans/007-boundary 02 B9); null for a program that calls none.
            const host_caller::caller_t *host;
        };

        // AQ201's and AQ204's classes of unpaid work (unpaid_class_t, below).
        constexpr uint32_t UNPAID_CLASSES = 7;

        // How an entry ended: its results' bits, the write-backs included, or the trap it raised and where. A struct
        // result is its scalars in field order, consecutive among the bits, beside its one type (005/01 R3). A string
        // in one is its bytes' first offset in `text`, in the high 32 bits, and its length, in the low 32 (005/05 R1),
        // each appended in leaf order, so two runs' results are alike when their bits and their texts are.
        struct outcome_t
        {
            const allocator_t *allocator; // 0 = the heap
            ir::trap_t trap;              // none: it returned
            source::range_t range;        // the trapping instruction's, or the entry's name for a trap at the entry
            uint32_t function;            // the function the trap is in
            core::array_t<uint64_t> results;
            core::array_t<uint8_t> text;      // a string result's bytes, its leaf their first offset above their length
            core::array_t<uint64_t> elements; // an array result's elements' leaves, its leaf likewise (005/06); a map's
                                              // entries', each its key's then its value's (005/07)
            core::array_t<ir::type_t> types;
            uint64_t steps;
            uint32_t deepest;
            // A `trap_message`'s message (005/05 R28), its bytes copied out at the trap.
            core::string_builder_t message;
            bool has_message;
            uint64_t unpaid_bytes;       // AQ201: the bytes this run's forms counted as unpaid work, each times its weight
            uint64_t unpaid_by_class[UNPAID_CLASSES]; // and each class's own bytes, unweighted (unpaid_class_t)
        };

        enum class ran_t : uint32_t
        {
            ran = 0, // it returned or trapped, as `outcome` says
            refused, // the allocator refused
            unbuilt, // a function it reached was not built, which no compiled program has
            capped,  // the run would have held more than RUN_BYTES_MOST: no comparison stands on it (AQ198)
            unpaid,  // AQ201: a form's unpaid work would have passed the input's limit, so the run ended before it
        };

        // What one run may hold (AQ198), the run's machine on a tracker of its own inside `run`, so no caller runs the
        // interpreter uncapped: the VM's and the evaluator's cap, differential's RUN_BYTES_MOST (64 MiB, N16, AQ161),
        // times 9. The interpreter holds 8 bytes a leaf where they hold an `int8` or a `bool` in one, and grows an
        // array by the same doubling, so 8 for the width and 1 for the headers and the machine's own tables: a run the
        // interpreter's cap ends would have ended at theirs.
        // The same reasoning sets the interpreter's side of a fuzz input's work at 9 times the others' (differential's
        // WORK_INTERPRETER_TIMES, AQ200), so a run that side refuses would have been refused on theirs.
        constexpr size_t RUN_BYTES_MOST = size_t{9} * (size_t{64} << 20);

        // Runs the function at `function` of `program` with `arguments`' bits, one per scalar parameter; a struct
        // parameter of the entry starts as its type's zero.
        ran_t run(const ir::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome);

        // AQ201's closed table, the IR's: what pays for each form's work, as the evaluator's `unpaid_of` says for a
        // row. `constant`; `step`; `allocation`; or counted: `leaves` its access's leaves (copy, move, zero,
        // copy_constant, cases, a record element), `compare` a walk's leaves at every depth and each string pair's
        // shorter length, `search` a string search's text and pattern (or its pattern, or its text for `trim`),
        // `method` 09's method's own (insert and remove the leaves moved, clear and a fixed array's reversal and
        // search its leaves, last and swap their elements'), `fill` a fixed array's leaves, `frame` a function's
        // slots' leaves at a call and at a return. Each leaf is 8 bytes.
        enum class unpaid_t : uint8_t
        {
            unlisted = 0,
            constant,
            step,
            allocation,
            leaves,
            compare,
            search,
            method,
            fill,
            frame,
            map, // 005/07: a map's operation, in R13's classes (`_map_unpaid`)
        };

        unpaid_t unpaid_of(ir::form_t form);

        // AQ201's classes, as the evaluator's (evaluator::unpaid_class_t), with the interpreter's own weights from its
        // figures on the source target: `copied` 1, `walked` (a leaf's compare through `core::evaluate`), `searched`
        // (`core::find_bytes`), `counted` (a type's counted leaves retained or released, `_retain_all` and
        // `_release_all`, AQ204).
        // A map's three (plans/005-data 07 R13), as the evaluator's: `hashed`, `probed` and `rebuilt`, by the
        // evaluator's rule (evaluator::UNPAID_PART_MOST_SOURCE_MILLISECONDS). `hashed` 8: a 16 MB key hashed a byte at
        // a time (`_key_hash`), its unpaid part 625 to 669 ms at 4 and 289 to 309 ms at 8. `rebuilt` 8: an index
        // rebuilt at each removal (`_map_reindex`), 626 to 633 ms at 2, 437 to 452 at 4 (452 inside the runs' spread of
        // 450), 236 to 244 at 8. `probed` 1: its probes are a hash table's, a few a search.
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

        constexpr uint64_t UNPAID_WEIGHTS[UNPAID_CLASSES] = {1, 64, 64, 4, 8, 1, 8};
        void destroy(outcome_t *outcome);
        // Whether two runs of one program ended alike, as V5 compares O0's and the optimized: the same trap at the same
        // range in the same function, or the same results of the same types, after as many steps and at the same depth
        // (R5: no pass changes a count). When they did not, the first difference is appended to `difference`.
        bool same(const outcome_t *first, const outcome_t *second, core::string_builder_t *difference);
    } // namespace interpreter
} // namespace pyco_script
