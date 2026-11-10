#pragma once
// differential/differential.h - bytecode held to the IR (plans/003 07 R7, R8, R10): a program's IR generated into
// bytecode, its entry run by the bytecode evaluator and compared with the IR interpreter's run by interpreter::same's
// rule, then run by the VM and compared with the evaluator's (09 R8), and the generation itself held to R8's
// determinism and R7's debug info. A test library, as the interpreter and the evaluator are, never part of
// libpyco_script.a, which the dependency check holds; the spec, codegen and VM suites share it.

#include "evaluator/evaluator.h"
#include "interpreter/interpreter.h"

#include <pyco-script/src/codegen/codegen.h>
#include <pyco-script/src/vm/vm.h>

namespace pyco_script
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

        // ---- refusals, as a host meets them (refusals.cpp, plans/003 10 R7) ---------------------------------------

        // One file of a hosted input: its path from the root, `/` between names, and its text.
        struct hosted_file_t
        {
            core::string_view_t path;
            core::string_view_t text;
        };

        constexpr uint32_t HOSTED_RESULTS_MOST = 3;

        // A fuzzed input as a host compiles it, its root first, and `main`'s results when the host is to call it.
        struct hosted_input_t
        {
            core::view_t<const hosted_file_t> files;
            bool calls;
            ir::type_t results[HOSTED_RESULTS_MOST];
            uint32_t result_count;
        };

        // How a refused run ended.
        struct refusal_report_t
        {
            uint64_t allocations; // the whole run's
            uint64_t refused_at;  // the allocation refused, from 1
            const char *ended;    // how the refused run ended, or what went wrong
            uint32_t compiled;    // its pyco_script::compiled_t and pyco_script::call_status_t, when it ended otherwise
            uint32_t status;
        };

        // `input` compiled with `main` required, and called when it says so, through pyco_script.h as a host does, once
        // to count the run's allocations, then again with one of them refused, `draw` choosing the compile, the
        // context's making or the call, then an allocation of it: true when the refused run ended as the API says a
        // refusal ends (no compiler, the compile refused, no context, or a trap with out_of_memory) and nothing leaked
        // either time.
        bool refuses_cleanly(const allocator_t *allocator, const hosted_input_t *input, uint64_t draw, refusal_report_t *report);

        // An allocator over `parent` that sets every byte it hands out fresh, a block's and a grown block's new tail:
        // the k-th fill is `seed + k`, complemented when `complement` says. Two runs that allocate alike, one on each,
        // then differ at every byte either leaves unwritten. filling() makes the allocator, which lives in `view`.
        struct filling_t
        {
            const allocator_t *parent;
            uint8_t seed;
            bool complement;
            uint32_t count;
            allocator_t view;
        };

        const allocator_t *filling(filling_t *filling);

        // Generates `ir` into bytecode with debug info twice, on allocators that set every fresh byte to complementary
        // fills, so a byte either leaves unwritten differs, the two blocks the same bytes (R8); then on `allocator`,
        // the same bytes again, into `program`, which the caller destroys; and once without debug info, every
        // function's code the same words (R7). Anything but alike leaves `program` empty.
        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::verified_program_t *program, core::string_builder_t *difference);

        // Whether a VM run, which `ran` and `context`'s report and `results` give, ended as an evaluator's run of the
        // same entry did: the same trap in the same function at the same offset and range, or the same results, after
        // as many steps and at the same depth. Else the first difference is appended to `difference`.
        bool same(const evaluator::outcome_t *bytecode, vm::ran_t ran, const vm::context_t *context, const uint64_t *results, core::string_builder_t *difference);

        // A struct's scalars in field order from its bytes, laid out by its record in `program`, appended to `leaves`,
        // each its field's canonical bits, as the IR's interpreter holds them: an enum's tag and then every case's
        // payload, all but its tag's case zero (005/03 R9); the records' walk on a stack of RECORD_DEPTH_MAXIMUM levels
        // (R21, K3). A string's bytes go into `text`, its leaf their first offset there above its length, as the IR's
        // interpreter gives one (005/05). False when the allocator refused.
        [[nodiscard]] bool record_leaves(const bytecode::verified_program_t *program, uint32_t record, const uint8_t *bytes, core::array_t<uint64_t> *leaves, core::array_t<uint8_t> *text);
        // The entry's arguments as a host gives them when it passes none: a zero for each of its bytecode parameters,
        // a struct parameter's or result's address among them, which the runs replace with an area of their own (01-3,
        // R10). False when the allocator refused.
        [[nodiscard]] bool entry_arguments(const bytecode::program_t *program, uint32_t entry, core::array_t<uint64_t> *arguments);

        // N16 (plans/005-data README): each run the fuzzes make takes its strings from a run allocator of its own, a
        // tracker whose live bytes are capped here, so no input holds more; a run past it traps with out_of_memory, a
        // refusal, and a block of it still live once the run's result areas are released is a leak, a difference.
        constexpr size_t RUN_BYTES_MOST = size_t{64} << 20;

        // `entry` of `program` run by the VM with `arguments`, under `limits`, each at least 1, which the VM reads as
        // the evaluator does, and held to `expected`, the evaluator's run of it: once as a host would run it, and once
        // with both stacks moved at every call (09 R2's test mode), so a pointer one kept past a call is a use after
        // free on `sanitize`. That run starts from one register, so its calls grow the stacks too (plans/003 09 AQ16).
        // Each run's strings come from a run allocator capped at RUN_BYTES_MOST, which a run leaves holding nothing. A
        // VM context refused, or a run trapped with out_of_memory, is `refused`.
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
} // namespace pyco_script
