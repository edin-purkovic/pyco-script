#pragma once
// vm/vm_compile_time.h - the compile-time VM (plans/006-abstraction 04 R25): vm.cpp built a second time, by
// vm_compile_time.cpp, with PYCO_SCRIPT_VM_COMPILE_TIME 1, so every definition of the file is in `vm::compile_time`
// and the run's VM, `vm.cpp.o`, keeps its code and its names. It runs a constant's program, which compile_time alone
// calls, and charges as steps the work that grows with a run's data (R24), at bytecode/charges.h's rates, each charge
// under one of the second list's forms (vm.cpp). It takes vm.h's types as they are: one context type serves both VMs,
// and the compile-time VM reads the same counter (R6). Each function here is vm.h's of the same name; `interrupt` and
// `dispatch_name` are the run's VM's alone, since no host reaches a constant's run.

#include <pyco-script/src/vm/vm.h>
#include <pyco-script/src/bytecode/charges.h>
// The parsers whose exact path counts its work (AQ510), which only this object calls.
#include <pyco-script/src/core/counted_numbers.h>

namespace pyco_script
{
    namespace vm
    {
        namespace compile_time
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
            // The compile-time VM's own counts, by the same indexes as vm.h's: a row it dispatched is counted here
            // and not in the run's VM's.
            core::view_t<const uint64_t> code_counts();
            core::view_t<const uint64_t> built_in_counts();
            core::view_t<const uint64_t> parse_counts();
#endif
            [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr, uint64_t step_budget = 0);
            void release_area(const context_t *context, uint32_t record, uint8_t *area);
            uint32_t call_offset(const context_t *context, const bytecode::verified_program_t *program, uint32_t frame);
            trap_place_t trap_place(const context_t *context);
        } // namespace compile_time
    } // namespace vm
} // namespace pyco_script
