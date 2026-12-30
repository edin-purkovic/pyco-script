// differential/each_row.cpp - each_row.h: vm.cpp built a third time, as vm_charging.cpp builds it, in a namespace
// of its own, by the switch, which every compiler has.

#define PYCO_SCRIPT_VM_CHARGING 1
#define PYCO_SCRIPT_VM_SWITCH_DISPATCH 1
#define charging each_row
#include <pyco-script/src/vm/vm_charging.h>

#include "each_row.h"

#define PYCO_SCRIPT_VM_COUNT(name) reinterpret_cast<each_row::counts_t *>(context->counter)->rows += bytecode::instruction_steps(opcode_t::name, pc);
#define PYCO_SCRIPT_VM_PASSED(name) PYCO_SCRIPT_VM_COUNT(name)
#define PYCO_SCRIPT_VM_ARRIVAL_COUNT(steps) reinterpret_cast<each_row::counts_t *>(context->counter)->arrived += (steps);
#include <pyco-script/src/vm/vm.cpp>

namespace pyco_script
{
    namespace vm
    {
        namespace each_row
        {
            ran_t run_counted(context_t *context, counts_t *counts, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator, uint64_t work_budget)
            {
                *counts = {.counter = entry_counter(0, work_budget, nullptr), .arrived = 0, .rows = 0}; // as an entry's, which may free what its host made
                context->counter = &counts->counter;
                return run(context, program, function, arguments, results, run_allocator);
            }

            uint64_t not_reached(const context_t *context, ran_t ran)
            {
                if (ran == ran_t::returned || context->trap_at_entry)
                {
                    return 0;
                }
                const uint32_t *code = bytecode::callee(context->program, context->trap_function).code + context->trap_offset;
                bytecode::instruction_t row = {};
                uint32_t words = 0;
                PYCO_SCRIPT_UNUSED(bytecode::decode(code, 2, 0, &row, &words));
                return bytecode::stretch_steps(bytecode::stretch_bias(context->program), code) - bytecode::instruction_steps(row.opcode, code);
            }
        } // namespace each_row
    } // namespace vm
} // namespace pyco_script
