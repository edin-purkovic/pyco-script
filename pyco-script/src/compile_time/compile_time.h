#pragma once
// compile_time/compile_time.h - a compile's compile-time program and its one context (plans/006-abstraction 04 R4,
// R18): the module between codegen and api that runs a constant's expression for the checker. The checker declares
// what it asks (`semantic::runner_t`); this module answers it from the model as the check left it, through the
// builder, the IR's verifier, codegen and the VM. A compile makes a state, hands `runner(state)` to `check`, and
// destroys the state once the check returns.
//
// The run only reads the model (R18): every body of a run's closure was checked by the check's walk before it asked.
// What the state keeps from one run to the next is its own: the compile-time program, which grows by what each run's
// closure adds (R3 (b), R19), its generation, its context and its allocator's record, never a pointer into the model's
// or the checker's tables, which grow between runs.

#include <pyco-script/src/codegen/codegen.h>
#include <pyco-script/src/ir/ir.h>
#include <pyco-script/src/semantic/semantic.h>
#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    namespace compile_time
    {
        // 18's limits of a constant expression's run (plans/006-abstraction 04 R7, R27): its steps, work charged among
        // them at compile time (vm_charging.h), and the depth of its calls. The steps' limit is the measure's to
        // set (R27); the tests read it here.
        constexpr uint64_t STEPS = uint64_t{1} << 32;
        constexpr uint32_t DEPTH = 1024;
        // The tests' lowered step limit (`compile_options_t::compile_time_steps`, R30's test mode): a case that passes
        // the limit by its steps runs there, quick on every preset; one edge case on release holds the language's.
        constexpr uint64_t TEST_STEPS = uint64_t{1} << 20;

        // The compile's allocator behind a wrapper that records a refusal (R4, R5), so a run that traps with
        // `out_of_memory` is told from the compile's allocator refusing, which ends the compile `refused`.
        struct recording_allocator_t
        {
            const allocator_t *parent; // 0 = the heap
            bool refused;
            allocator_t _view;
        };

        // A compile's compile-time state: what the builder reads beside the model, the compile-time program and its
        // open generation, made at the first run and grown by each (R3 (b)), and the one VM context its runs share
        // (R4), made at the first run. It does not move while the check runs: the context points at its allocator, and
        // the generation at the program.
        struct state_t
        {
            const allocator_t *allocator; // 0 = the heap
            const semantic::program_t *program;
            const source::registry_t *registry;
            uint64_t steps; // its runs' step limit: STEPS, or the tests' lowered one (`compile_time_steps`)
            uint64_t map_seed; // every map the compile-time program holds (V13)
            codegen::grown_options_t options; // the tests' (R19): a layout anew at every growth, and the equality
            ir::program_t ir;
            codegen::open_generation_t *generation;
            bool program_made;
            // A growth that did not end whole (a limit beneath it, the allocator refusing, a fault of ours): the
            // compile has its error, and every later run ends the constant in error quietly.
            bool spent;
            recording_allocator_t recording;
            vm::far_pages_t *far;  // the runs' table of pages, null until one reads a large block (007/06 G7)
            vm::counter_t counter; // the context's compile-time count (R6), 18's memory limit
            vm::context_t machine;
            bool machine_made;
            // What a verifier or codegen said of the growth that faulted, for the compile's own reason; empty when the
            // builder faulted, which says nothing (AQ648).
            core::string_builder_t fault;
            // Every run's steps, summed, saturating: the count R30's case holds alike under every compile option, since
            // the compile-time program is generated one way whatever the host asked.
            uint64_t steps_run;
        };

        // A state for one compile, nothing made yet. `options` are the tests' alone (R19): the API's compile sets none.
        // `steps` is the step limit, 0 for the language's (STEPS); a test's lowered one otherwise.
        state_t state(const allocator_t *allocator, const semantic::program_t *program, const source::registry_t *registry, uint64_t map_seed, const codegen::grown_options_t &options = {}, uint64_t steps = 0);
        // The compile-time program's growths so far (the growth cases'): its block laid out anew, and grown in place.
        void growths(const state_t *state, uint32_t *laid_out, uint32_t *extended);
        // The runner the check asks (semantic::check_options_t::runner): `state` its user data.
        semantic::runner_t runner(state_t *state);
        void destroy(state_t *state);
    } // namespace compile_time
} // namespace pyco_script
