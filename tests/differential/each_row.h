#pragma once
// differential/each_row.h - the VM that charges (vm/vm_charging.h) built once more for the suites, with two counts
// of its own beside its work (plans/007-boundary 06 G5): what it adds where a run arrives, a stretch's sum, and what
// each row it executes costs alone. A run that returns has counted both alike, and one that a row ends counted the rest
// of that row's stretch besides, so a stretch summed wrongly, or an arrival that adds none, is a difference in any
// program.

#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    namespace vm
    {
        namespace each_row
        {
            // The count a context of this VM is given: vm.h's own, first, and the two.
            struct counts_t
            {
                counter_t counter;
                uint64_t arrived;
                uint64_t rows;
            };

            // As vm.h's of the same names.
            [[nodiscard]] bool create(const options_t &options, context_t *context);
            void destroy(context_t *context);
            void release_area(const context_t *context, uint32_t record, uint8_t *area);

            // Runs `function` with `counts` for its context's count, whose two counts it leaves, held to `work_budget`.
            [[nodiscard]] ran_t run_counted(context_t *context, counts_t *counts, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results,
                                            const allocator_t *run_allocator = nullptr, uint64_t work_budget = UINT64_MAX);
            // What the last run counted for rows it did not come to: 0 for one that returned, and for one a row ended
            // the rest of that row's stretch.
            [[nodiscard]] uint64_t not_reached(const context_t *context, ran_t ran);
        } // namespace each_row
    } // namespace vm
} // namespace pyco_script
