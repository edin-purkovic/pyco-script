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
            capped,    // a run's tracker refused an allocation past RUN_BYTES_MOST (N16, AQ161), which a fuzz tallies
            work_capped, // a run's side of the input had made WORK_BYTES_MOST (AQ200), which a fuzz tallies apart
            unpaid,      // an oracle's run met the input's UNPAID_BYTES_MOST (AQ201), which a fuzz tallies apart
        };

        // ---- refusals, as a host meets them (refusals.cpp, plans/003 10 R7) ---------------------------------------

        // One file of a hosted input: its path from the root, `/` between names, and its text.
        struct hosted_file_t
        {
            core::string_view_t path;
            core::string_view_t text;
        };

        constexpr uint32_t HOSTED_RESULTS_MOST = 3;

        struct compared_host_t;

        // A fuzzed input as a host compiles it, its root first, and `main`'s results when the host is to call it.
        struct hosted_input_t
        {
            core::view_t<const hosted_file_t> files;
            bool calls;
            ir::type_t results[HOSTED_RESULTS_MOST];
            uint32_t result_count;
            // When `judged`, the whole run's outcome is the oracle's O0 run's (AQ287): its trap, `none` when it
            // returned, and then its results' canonical bits, a NaN alike with any NaN of its type.
            bool judged;
            ir::trap_t trap;
            uint64_t result_bits[HOSTED_RESULTS_MOST];
            // The host it is compiled with, and whose `begin` makes what each run's functions keep, anew; the test host
            // and a run of its own where both are null.
            host_t *host;
            const compared_host_t *hosted;
            bool compiles; // so a whole run that doesn't is a failure: else what it is here for is passed over (AQ777)
        };

        // How a refused run ended.
        struct refusal_report_t
        {
            uint64_t allocations; // the whole run's
            uint64_t refused_at;  // the allocation refused, from 1
            const char *ended;    // how the refused run ended, or what went wrong
            uint32_t whole;       // the whole run's pyco_script::compiled_t
            uint32_t compiled;    // its pyco_script::compiled_t and pyco_script::call_status_t, when it ended otherwise
            uint32_t status;
        };

        // `input` compiled with `main` required, and called when it says so, through pyco_script.h as a host does, once
        // to count the run's allocations, then again with one of them refused, `draw` choosing the compile, the
        // context's making or the call, then an allocation of it: true when the refused run ended as the API says a
        // refusal ends (no compiler, the compile refused, no context, or a trap with out_of_memory) and nothing leaked
        // either time, and the whole run, when `input` is judged, ended as the oracle's O0 run did (AQ287).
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
        // function's code the same words (R7). Anything but alike leaves `program` empty. An optimized program's
        // `plain` forms, each function as built, are given as the compiler gives them, so the bytecode is the one a
        // host gets, its constants read in place and its entry zeroing dropped (AQ286); none at O0.
        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::verified_program_t *program, core::string_builder_t *difference,
                                   core::view_t<const ir::function_t> plain = {}, codegen::placing_t placing = codegen::placing_t::cheaper);

        // Whether a VM run, which `ran` and `context`'s report and `results` give, ended as an evaluator's run of the
        // same entry did: the same trap in the same function at the same offset and range, or the same results, after
        // as many steps and at the same depth. Else the first difference is appended to `difference`.
        bool same(const evaluator::outcome_t *bytecode, vm::ran_t ran, const vm::context_t *context, const uint64_t *results, core::string_builder_t *difference);

        // A struct's scalars in field order from its bytes, laid out by its record in `program`, appended to `leaves`,
        // each its field's canonical bits, as the IR's interpreter holds them: an enum's tag and then every case's
        // payload, all but its tag's case zero (005/03 R9); one loop over a walk of its own, as deep as the data
        // (06 R46). A string's bytes go into `text`, its leaf their first offset there above its length, as the IR's
        // interpreter gives one (005/05); an array's elements' leaves go into `elements`, together, after each
        // element's own arrays, its leaf their first there above its length (005/06). False when the allocator refused.
        [[nodiscard]] bool record_leaves(const bytecode::verified_program_t *program, uint32_t record, const uint8_t *bytes, core::array_t<uint64_t> *leaves, core::array_t<uint8_t> *text, core::array_t<uint64_t> *elements);
        // Bytes at a multiple of 16, of which a run's areas for its entry's structs are made: an area's record may ask
        // for as much (plans/007-boundary 01 H6).
        struct place_t
        {
            alignas(bytecode::PLACE_ALIGNMENT) uint8_t bytes[bytecode::PLACE_ALIGNMENT];
        };

        // The entry's arguments as a host gives them when it passes none: a zero for each of its bytecode parameters,
        // a struct parameter's or result's address among them, which the runs replace with an area of their own (01-3,
        // R10). False when the allocator refused.
        [[nodiscard]] bool entry_arguments(const bytecode::program_t *program, uint32_t entry, core::array_t<uint64_t> *arguments);

        // N16 (plans/005-data README): each run the fuzzes make, the evaluator's and the VM's, takes its strings and
        // arrays from a run allocator of its own, a tracker whose live bytes are capped here, so no input holds more,
        // and a block of the VM's still live once the run's result areas are released is a leak, a difference. A run
        // the cap ends, its tracker having refused an allocation, is `capped`: a fuzz tallies it and passes it over
        // (AQ161: a string doubled to the cap within 2000 steps). One its tracker's parent refused, as a refusal sweep
        // makes, is `refused`; an out_of_memory trap with nothing refused at all is R1's length bound, the language's
        // own, compared as any trap. The VM capped while the evaluator's peak stayed
        // below CAPPED_PEAK_LEAST is a difference: a doubling at most doubles the live bytes, so the two runs' peaks
        // stand within a factor of 4 of each other unless one allocates past what it holds.
        constexpr size_t RUN_BYTES_MOST = size_t{64} << 20;
        constexpr size_t CAPPED_PEAK_LEAST = RUN_BYTES_MOST / 4;

        // AQ200: what one fuzz input may make. The live cap bounds what a run holds, not what it makes over its course:
        // an append into an empty string copies the piece whole, by R28's design, so a string grown by a wide `text`
        // each step and appended whole into an emptied one made 17 GB in 1,026 steps under both the budget and the
        // cap. Each side of an input's comparison, the evaluator's runs, the VM's and the IR interpreter's, counts
        // every byte its runs allocate over the whole input (every allocate's size and every reallocate's new size,
        // frees not subtracted), and past its limit refuses the allocation. A run so refused is `work_capped`, which a
        // fuzz tallies apart from the live cap's and passes over; a later run that allocates nothing still runs and
        // compares. The count is a function of the input alone, so a replay meets the bound at the same allocation.
        // The interpreter's side is 9 times the bound, as its RUN_BYTES_MOST is (AQ198), so it never ends a run the
        // others would not. A VM run its side cuts is judged against the evaluator's run of the same rung, never the
        // sides' sums (AQ293: the VM runs twice for each evaluator run, and copies a map at its table's capacity, so
        // its side made 5.9 times the evaluator's over an input that leaked nothing): a difference only when that run
        // made more than WORK_RUN_TIMES times what the evaluator's run made, each mode alone. Its size, the
        // calibration's (cases.h's comment on it): the largest power of two at which each target's worst shape, every
        // side at its bound, costs at most half that target's hang bound.
        constexpr uint64_t WORK_BYTES_MOST = uint64_t{1} << 28;
        constexpr uint64_t WORK_INTERPRETER_TIMES = 9;
        // AQ293: a power of two, no less than twice the most a VM run made over its evaluator's run, in the oracle's
        // sweep and in every known input together, among runs whose evaluator's made at least WORK_RATIO_FLOOR, so a
        // tiny run's ratio does not set it. The sweep (`--work-ratios`, 100,000 inputs on release from seed
        // 6066712523831049671, 005-08-2): 75,814 such runs, least 0.000, median 0.113, most 4.279 (input 68760);
        // AQ293's own input 2.96. Twice 4.279 is 8.56, so 16.
        constexpr uint64_t WORK_RUN_TIMES = 16;
        constexpr uint64_t WORK_RATIO_FLOOR = uint64_t{64} << 10;
        // AQ201: what one fuzz input's rows may walk or move that no step and no counted allocation pays for, each
        // oracle's count (evaluator::unpaid_of, interpreter::unpaid_of), the interpreter's side 9 times it as for the
        // live cap and AQ200's. A run past it ends `unpaid`, passed over and tallied apart; the VM is not counted, run
        // only after its evaluator run ended within it. Its size, the calibration's (cases.h's comment on it).
        constexpr uint64_t UNPAID_BYTES_MOST = uint64_t{1} << 28;

        // One side's count over an input: its limit (0: none), what its runs made, and whether it refused one.
        struct work_t
        {
            uint64_t limit;
            uint64_t made;
            bool refused;
        };

        // An input's three sides, each at its bound, and each oracle's unpaid work (AQ201).
        struct input_work_t
        {
            work_t evaluator;
            work_t vm;
            work_t interpreter;
            work_t evaluator_unpaid;
            work_t interpreter_unpaid;
            double vm_ratio_most; // the most a VM run made over its evaluator's run, past WORK_RATIO_FLOOR (AQ293)
        };

        // AQ293's measure: when set, every VM run's ratio past WORK_RATIO_FLOOR is pushed to it.
        void set_work_ratios(core::array_t<float> *ratios);

        input_work_t input_work();

        // The calibration's lever (`--fuzz-work-bytes=<n>`): the bound input_work() gives each side, WORK_BYTES_MOST
        // unless set, the interpreter's WORK_INTERPRETER_TIMES that.
        void set_work_bytes(uint64_t bytes);
        uint64_t work_bytes();
        // And `--fuzz-unpaid-bytes=<n>` for AQ201's bound, UNPAID_BYTES_MOST unless set.
        void set_unpaid_bytes(uint64_t bytes);
        uint64_t unpaid_bytes();

        // An allocator over `parent` that adds each allocation to `work` and refuses one past its limit; working()
        // makes it, which lives in `view`, or gives `parent` itself when `work` is null.
        struct work_allocator_t
        {
            const allocator_t *parent;
            work_t *work;
            allocator_t view;
        };

        const allocator_t *working(work_allocator_t *allocator);

        // The evaluator's run of `entry` in `mode`, its allocations from `run`, a tracker the caller makes over its own
        // allocator with `.limit_bytes = RUN_BYTES_MOST` and destroys after `outcome`, whose allocator this sets to it.
        evaluator::ran_t run_evaluator(core::tracking_allocator_t *run, const bytecode::program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, evaluator::outcome_t *outcome,
                                       evaluator::mode_t mode);

        // ---- a program that calls its host's functions (plans/007-boundary 02 B9) -----------------------------------

        // How the oracle's run with a host ended, by its bridge (host_bridge.h): the calls it made, and the last
        // trap of the host's own or breach, as the VM's context says them.
        struct hosted_end_t
        {
            uint32_t calls;
            uint32_t host_trap;
            vm::breach_t breach;
            uint32_t breach_value;
        };

        // The runs a program is compared over: the interpreter's, the evaluator's and the VM's three.
        constexpr uint32_t HOSTED_RUNS = 5;
        constexpr uint32_t HOSTED_RUN_VM = 2;

        // The host of a comparison. `give` gives a program the functions it calls, false when it could not. `begin`, or
        // null, gives run `run` what its context's `user_data` is, made anew; `alike`, or null, whether the runs begun
        // since the interpreter's left the same behind them, else how they differ. `keep`, or null, keeps aside what
        // the interpreter's run left, one level's, and `as_kept` says whether the last interpreter's run left the same:
        // a call that writes the host, or an event, is made at each level, and one the optimizer lets go shows in no
        // result (AQ768). They are asked by who runs one program at two levels, after `run_alike`.
        struct compared_host_t
        {
            bool (*give)(bytecode::verified_program_t *program, void *user);
            void *(*begin)(void *user, uint32_t run);
            bool (*alike)(void *user, core::string_builder_t *difference);
            void (*keep)(void *user);
            bool (*as_kept)(void *user, core::string_builder_t *difference);
            void *user;
            hosted_end_t ends[2]; // the interpreter's and the evaluator's, once they have run
        };

        // interpreter::run of `entry` of `ir`, as `*ran` says, with the host of `hosted` when the program calls one's
        // functions: the interpreter calls them through the program's bytecode, which is generated first, with `plain`
        // as `generates_alike` takes it. Anything but `alike` is codegen's or the allocator's word, and nothing ran.
        [[nodiscard]] compared_t interpret(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, compared_host_t *hosted,
                                           interpreter::outcome_t *outcome, interpreter::ran_t *ran, core::string_builder_t *difference, core::view_t<const ir::function_t> plain = {});

        // `entry` of `program` run by the VM with `arguments`, under `limits`, each at least 1, which the VM reads as
        // the evaluator does, and held to `expected`, the evaluator's run of it: once as a host would run it, and once
        // with both stacks moved at every call (09 R2's test mode), so a pointer one kept past a call is a use after
        // free on `sanitize`. That run starts from one register, so its calls grow the stacks too (plans/003 09 AQ16).
        // A third run is the VM's that charges, where the program's stretches are summed (each_row.h); and what a run
        // of it that returned has worked is the least budget it returns with, for a program that calls no host's.
        // Each run's strings and arrays come from a run allocator capped at RUN_BYTES_MOST, which a run leaves holding
        // nothing; a run the cap ends is `capped`, unless `expected_peak`, the evaluator's run's peak live bytes,
        // stayed below CAPPED_PEAK_LEAST, a difference. A VM context refused is `refused`.
        // With `work`, an input's (AQ200), the runs' trackers make their allocations through its VM side: a run it
        // refuses is `work_capped`, unless that run made more than WORK_RUN_TIMES times `expected_made`, what the
        // evaluator's run of it made on its side (AQ293), a difference; and a run it does not refuse is a difference
        // past that too, where `expected_made` is at least WORK_RATIO_FLOOR (AQ296).
        // With `hosted`, each run's context holds a `user_data` of its own from it, and ends as `hosted` says the
        // evaluator's did.
        compared_t vm_alike(const allocator_t *allocator, const bytecode::verified_program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const evaluator::outcome_t *expected,
                            size_t expected_peak, core::string_builder_t *difference, input_work_t *work = nullptr, uint64_t expected_made = 0, compared_host_t *hosted = nullptr);

        // generates_alike(), into `program`, then `entry` run on the program by the evaluator, trusting it since it is
        // verified, under the cap (run_evaluator), and held to `expected`, the IR interpreter's run on the same IR
        // under the same limits, and by the VM, held to the evaluator's (vm_alike). The evaluator capped is `capped`.
        // With `work`, an input's (AQ200), the evaluator's run takes its evaluator side and the VM's its VM side; one
        // its side refused is `work_capped`. A program that calls its host's functions is given them by `hosted`, and
        // `expected` is `interpret`'s run with it: the calls, the trap or the breach that ended each run and what the
        // runs left are held alike too.
        compared_t run_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, const interpreter::outcome_t *expected,
                             bytecode::verified_program_t *program, core::string_builder_t *difference, input_work_t *work = nullptr, core::view_t<const ir::function_t> plain = {}, compared_host_t *hosted = nullptr, codegen::placing_t placing = codegen::placing_t::cheaper);

        // Whether one program's bytecode at O0 and optimized names its functions alike (plans/003 08 AQ10): the same
        // functions by the same names, and each name found by `find` in both or in neither, at one index, since
        // neither depends on optimizing. Else the first difference is appended to `difference`.
        bool named_alike(const bytecode::program_t *built, const bytecode::program_t *optimized, core::string_builder_t *difference);

        // ---- an instance and its twin (plans/006-abstraction 03 X7, R10) --------------------------------------------

        // A disassembly (`bytecode::disassemble`) in kernel_code.py's normal form, appended to `out`: each line with a
        // source position dropped and a function's, a record's, a constant's and a call's number written N, so what
        // renumbers between an instance and its twin written by hand is no difference. False when the allocator
        // refused, or the listing does not end its last line.
        [[nodiscard]] bool bytecode_normal_form(core::string_view_t listing, core::string_builder_t *out);
        // The block of the function named `name` in a normal form, its `function N name (` line to the next function's;
        // empty when it has none.
        core::string_view_t function_block(core::string_view_t normal, core::string_view_t name);
        // Whether the function `instance`'s block in `normal` is `twin`'s, each of `names` in it written as the same
        // place's of `twins` (an instance's name as its twin's, those of the instances it calls too). Else the two
        // blocks, the instance's renamed, are appended to `difference`.
        bool compiles_as_twin(core::string_view_t normal, core::string_view_t instance, core::string_view_t twin, const core::string_view_t *names, const core::string_view_t *twins, uint32_t count,
                              core::string_builder_t *difference);
    } // namespace differential
} // namespace pyco_script
