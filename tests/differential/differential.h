#pragma once
// differential/differential.h - bytecode held to the IR (plans/003 07 R7, R8, R10): a program's IR generated into
// bytecode, its entry run by the bytecode evaluator and compared with the IR interpreter's run by interpreter::same's
// rule, then run by the VM and compared with the evaluator's (09 R8), and the generation itself held to R8's
// determinism and R7's debug info. A test library, as the interpreter and the evaluator are, never part of libpyco.a,
// which the dependency check holds; the spec, codegen and VM suites share it.

#include "evaluator/evaluator.h"
#include "interpreter/interpreter.h"

#include <pyco/src/codegen/codegen.h>
#include <pyco/src/vm/vm.h>

namespace pyco
{
    namespace differential
    {
        // Whether a bytecode run ended as an IR run did: the same trap at the same range in the same function, or the
        // same results of the same types, after as many steps and at the same depth. Else the first difference is
        // appended to `difference`.
        bool same(const interpreter::outcome_t *ir, const evaluator::outcome_t *bytecode, core::string_builder_t *difference);

        enum class compared_t : uint32_t
        {
            alike = 0,
            different, // `difference` says how: a run unlike the IR's, bytes unlike, debug info changing code, or
                       // codegen's fault
            limited,   // codegen met a limit (R9, R14), a diagnostic; `difference` says so
            refused,   // an allocator refused
        };

        // Generates `ir` into bytecode with debug info twice, on allocators that set every fresh byte to complementary
        // fills, so a byte either leaves unwritten differs, the two blocks the same bytes (R8); then on `allocator`,
        // the same bytes again, into `program`, which the caller destroys; and once without debug info, every
        // function's code the same words (R7). Anything but alike leaves `program` empty.
        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::verified_program_t *program, core::string_builder_t *difference);

        // Whether a VM run, which `ran` and `context`'s report and `results` give, ended as an evaluator's run of the
        // same entry did: the same trap in the same function at the same offset and range, or the same results, after
        // as many steps and at the same depth. Else the first difference is appended to `difference`.
        bool same(const evaluator::outcome_t *bytecode, vm::ran_t ran, const vm::context_t *context, const uint64_t *results, core::string_builder_t *difference);

        // `entry` of `program` run by the VM with `arguments`, under `limits`, each at least 1, which the VM reads as
        // the evaluator does, and held to `expected`, the evaluator's run of it: once as a host would run it, and once
        // with both stacks moved at every call (09 R2's test mode), so a pointer one kept past a call is a use after
        // free on `sanitize`. That run starts from one register, so its calls grow the stacks too (plans/003 09 AQ16).
        // A VM context refused, or a run trapped with out_of_memory, is `refused`.
        compared_t vm_alike(const allocator_t *allocator, const bytecode::verified_program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const evaluator::outcome_t *expected,
                            core::string_builder_t *difference);

        // generates_alike(), into `program`, then `entry` run on the program by the evaluator, trusting it since it is
        // verified, and held to `expected`, the IR interpreter's run on the same IR under the same limits, and by the
        // VM, held to the evaluator's (vm_alike).
        compared_t run_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, const interpreter::outcome_t *expected,
                             bytecode::verified_program_t *program, core::string_builder_t *difference);

        // Whether one program's bytecode at O0 and optimized names its functions alike (plans/003 08 AQ10): the same
        // functions by the same names, and each name found by `find` in both or in neither, at one index, since
        // neither depends on optimizing. Else the first difference is appended to `difference`.
        bool named_alike(const bytecode::program_t *built, const bytecode::program_t *optimized, core::string_builder_t *difference);
    } // namespace differential
} // namespace pyco
