#pragma once
// vm/vm_charging.h - the charging VM (plans/006-abstraction 04 R25): vm.cpp built a second time, by
// vm_charging.cpp, with PYCO_SCRIPT_VM_CHARGING 1, so every definition of the file is in `vm::charging`
// and the run's VM, `vm.cpp.o`, keeps its code and its names. It runs a constant's program, for compile_time, and an
// entry of a host's that has a work budget or stands in one that has (plans/007-boundary 06 G2), for the API. Beside
// the steps, which it counts as the run's VM does, it counts work: each instruction, and what grows with a run's data
// (R24), at bytecode/charges.h's rates, each charge under one of the second list's forms (vm.cpp). It takes vm.h's
// types as they are: one context type serves both VMs, so a host's function is given the same context by either, and
// what the public header's functions do in its call is the run's VM's own (vm.h). Each function here is vm.h's of the
// same name.

#include <pyco-script/src/vm/vm.h>
#include <pyco-script/src/bytecode/charges.h>
// The parsers whose exact path counts its work (AQ510), which only this object calls.
#include <pyco-script/src/core/counted_numbers.h>

namespace pyco_script
{
    namespace vm
    {
        namespace charging
        {
            // What the second list's forms name (vm.cpp): the charges, data the library reads, and their sums.
            using bytecode::CHARGES;
            using bytecode::saturated_product;
            using bytecode::saturated_sum;
            using bytecode::steps_added;
            using bytecode::steps_of;

            // 18's memory limit over a compile, in bytes, and what each thing counts toward it (AQ664): by the
            // language's layout of its type (06, 20) and a fixed number for what its block holds besides, never an
            // allocator's sizes, so the count is the same on every machine. What a run holds from its allocator is at
            // most twice its count, but for its frames and stacks, which the depth bounds. A run's block goes through
            // these at each site that makes or frees it (vm.cpp), a fold's through the checker's (folding.cpp), and a
            // value the compile keeps through KEPT_VALUE (compile_time.cpp).
            constexpr uint64_t MEMORY = uint64_t{1} << 26;
            // What the near caches hold of a block whose reads are no further apart than any others', and what they
            // take of a larger one at a time (plans/007-boundary 06 G7).
            constexpr uint64_t FAR_BLOCK = uint64_t{4} << 20;
            constexpr uint64_t FAR_PAGE = 4096;
            // Each value inside a constant's value: an element, a field, a key, an entry's value, an optional's
            // presence and a case's tag.
            constexpr uint64_t KEPT_VALUE = 64;

            // A string the compile keeps: its bytes stand in the checker's model, in the IR and in the bytecode at
            // once.
            constexpr uint64_t kept_text(uint64_t length)
            {
                return 2 * length + 32;
            }

            constexpr uint64_t string_counted(uint64_t room)
            {
                return room + 16;
            }

            // An array's block with room for `room` elements of `size` bytes; a slice's own has none.
            constexpr uint64_t array_counted(uint64_t room, uint64_t size)
            {
                return room * size + 32;
            }

            // A map's, an entry's hash and its places in the index counted with its key and its value.
            constexpr uint64_t map_counted(uint64_t room, uint64_t key, uint64_t value)
            {
                return room * (key + value + 24) + 32;
            }

            [[nodiscard]] bool create(const options_t &options, context_t *context);
            void destroy(context_t *context);
            void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget);
            [[nodiscard]] bool shrink(context_t *context);
#if PYCO_SCRIPT_COVERAGE
            // The charging VM's own counts, by the same indexes as vm.h's: a row it dispatched is counted here
            // and not in the run's VM's.
            core::view_t<const uint64_t> code_counts();
            core::view_t<const uint64_t> built_in_counts();
            core::view_t<const uint64_t> parse_counts();
#endif
            [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr, uint64_t step_budget = 0);
            // An entry of a host's, by vm.h's words for each, whose program has its stretches
            // (`bytecode::has_stretches`) and whose context has its counter (`entry_counter`).
            [[nodiscard]] ran_t enter(context_t *context, const bytecode::verified_program_t *program, const entered_t &entered, const argument_t *values, const allocator_t *run_allocator, uint64_t step_budget);
            [[nodiscard]] ran_t enter_batch(context_t *context, const bytecode::verified_program_t *program, const entered_t &entered, const argument_t *values, const batch_value_t *spans, uint32_t count, const allocator_t *run_allocator, uint64_t step_budget, const refusing_t &refusing);
            void release_area(const context_t *context, uint32_t record, uint8_t *area);
            uint32_t call_offset(const context_t *context, const bytecode::verified_program_t *program, uint32_t frame);
            trap_place_t trap_place(const context_t *context);
        } // namespace charging
    } // namespace vm
} // namespace pyco_script
