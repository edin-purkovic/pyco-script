#pragma once
// spec/cases.h - the cases of pyco-script-spec-tests that live outside run_tests.cpp, which lists every case in its
// table, and what the case files share: docs/language as the build names it, and a fixture of one chapter.

#include "spec.h"

#include "fuzzer/fuzzer.h"

// run_tests.cpp: docs/language as CMake names it (PYCO_SCRIPT_DOCS_DIRECTORY and its glob, PYCO_SCRIPT_DOCS_FILES).
// False when a file can't be read.
bool read_docs(pyco_script::test::context_t *context, pyco_script::spec::specification_t *specification);
// A failure at `line` of `path`, through the runner's test::fail_at, which prints them where it prints a check's file
// and line, so it reads `docs/language/<file>:<line>: <message>` (plans/003 03 R1, AG3).
void fail_at(pyco_script::test::context_t *context, pyco_script::core::string_view_t path, uint32_t line, pyco_script::core::string_view_t message);

// reader_tests.cpp: a specification of one chapter, fixture.md with the text `chapter`, and a README whose chapter
// table lists it.
bool read_fixture(pyco_script::test::context_t *context, const char *chapter, pyco_script::spec::specification_t *specification);
// A specification of `chapters`, given without a README: the README made for them lists each in its chapter table, in
// the order given, with `readme_extra` after the table.
bool read_documents(pyco_script::test::context_t *context, const pyco_script::spec::document_source_t *chapters, uint32_t count, const char *readme_extra, pyco_script::spec::specification_t *specification);
void reader_orders_files_by_the_chapter_table(pyco_script::test::context_t *context);
void reader_splits_examples_into_files(pyco_script::test::context_t *context);
void reader_reads_every_kind_of_tag(pyco_script::test::context_t *context);
void reader_decodes_pyco_bytes(pyco_script::test::context_t *context);
void reader_reports_what_it_cannot_read(pyco_script::test::context_t *context);

// accounting_tests.cpp: the reach, compiling, the comparison, V16's verdicts, judging an example, whole or refused,
// accounting for errors, and the manifest.
void reach_tables_are_disjoint(pyco_script::test::context_t *context);
void examples_are_resolved_from_main(pyco_script::test::context_t *context);
void comparison_is_exact_within_the_reach(pyco_script::test::context_t *context);
void verdicts_follow_v16(pyco_script::test::context_t *context);
void examples_are_judged_whole(pyco_script::test::context_t *context);
void an_example_past_the_interpreters_cap_fails(pyco_script::test::context_t *context);
void a_deep_tree_is_written_whole(pyco_script::test::context_t *context);
void a_refused_judgement_is_no_mismatch(pyco_script::test::context_t *context);
void errors_are_accounted_for(pyco_script::test::context_t *context);
void manifest_hash_is_fnv1a_of_the_block_as_written(pyco_script::test::context_t *context);
void manifest_lines_are_read_against_the_specification(pyco_script::test::context_t *context);

// structure_tests.cpp: the structural checks (R5), each on a fixture that breaks it, and the counts they print.
void fences_have_known_info_strings(pyco_script::test::context_t *context);
void outcome_tags_stand_where_they_must(pyco_script::test::context_t *context);
void catalogue_and_tags_agree(pyco_script::test::context_t *context);
void traps_are_tagged_and_known(pyco_script::test::context_t *context);
void grammar_agrees_with_its_chapters(pyco_script::test::context_t *context);
void links_and_anchors_resolve(pyco_script::test::context_t *context);
void anchors_are_unique_in_a_file(pyco_script::test::context_t *context);
void prose_fits_120_columns(pyco_script::test::context_t *context);
void files_end_lines_with_line_feeds(pyco_script::test::context_t *context);
void structure_counts_count_each_kind(pyco_script::test::context_t *context);

// library_tests.cpp: the library held to the specification's own text (R6).
void codes_match_the_catalogue(pyco_script::test::context_t *context);
void json_is_the_readmes_example(pyco_script::test::context_t *context);
void parser_survives_mutated_examples(pyco_script::test::context_t *context);
void checker_survives_mutated_examples(pyco_script::test::context_t *context);
void a_listing_moves_nothing_of_the_code(pyco_script::test::context_t *context);
void a_closed_list_is_the_whole_ones_start(pyco_script::test::context_t *context);
// AQ361: a call's diagnostic ends `refused` at any allocation of its compile refused.
void a_calls_diagnostic_ends_refused_at_any_allocation(pyco_script::test::context_t *context);
void structs_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void compile_time_examples_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void functions_as_parameters_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void interfaces_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void generics_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void compile_time_runs_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void mutated_examples_end_refused_at_any_allocation(pyco_script::test::context_t *context);
void compilations_are_the_same_under_any_map_seed(pyco_script::test::context_t *context);
void every_program_ends_alike_over_drawn_layouts(pyco_script::test::context_t *context);
void a_host_calls_every_example_alike(pyco_script::test::context_t *context);
void every_place_holds_a_type_aligned_to_16(pyco_script::test::context_t *context);
void a_refusal_over_given_layouts_ends_clean(pyco_script::test::context_t *context);
void two_threads_count_one_value(pyco_script::test::context_t *context);
void a_functions_places_are_counted_as_the_verifier_counts_them(pyco_script::test::context_t *context);
void ir_survives_mutated_programs(pyco_script::test::context_t *context);
// The source target of the coverage-guided fuzzer (plans/003 10 R20), a fuzzer::target_t whose `user_data` is the
// case's test::context_t, and its structured mutator, a fuzzer::mutator_t of the same; the case runs the engine on it.
bool fuzz_source(void *user_data, const uint8_t *data, size_t size);
// Each target's hang bound (plans/003 10 R19), as R10's, on the input thread's processor time: three times the slowest
// input of a calibration under the long run's conditions, and at least 1 s. A bound built up from parts was tried at
// 10-3-2 and dropped (pyco-62's ruling): the block target's from each engine's cost of a step times 2,000 steps times
// its functions counted a run's setup into every step, and the source target's ten shapes built to the compiler's
// limits (at most 97.7 ms, --fuzz-source-cost) did not bound it, a fuzzed input taking 159.7 ms alone. The calibration
// is 10-3-2's step 2, the long run's conditions: eight processes at once on the fuzz preset, four a target, on a shared
// machine. Its slowest inputs are wall time, which processor time never passes: the block target's 540.9 ms of
// 54,000,000 inputs (seed 2959577450903466556), so 1,622.7 ms, rounded up to 1,700; the source target's 574.6 ms of
// 3,150,000 (seed 13211787200927124914), so 1,723.8 ms, rounded up to 1,800. The next calibration is M4a stage 11's,
// when the block target's bound is redone (plans/005-data).
//
// Since 005/07-1 (the auditor's ruling of 2026-11-17), each bound is also at least twice the worst whole time of any
// cost shape alone, floor included, at the largest input the target makes, rounded up to 100 ms, so a shape's own cost
// never eats the bound's margin. The calibration's fourth run, alone on `fuzz` (2026-11-18, 00:08:43 to 00:11:34): the
// source target's worst 1,115.9 ms (a long string key looked up, 32 KB; its floor at an unpaid bound of 0, 826.9 ms,
// the compile and the IR's passes of 32 KB), so 2,500, the bound 1,800 short of it since 06 (501a854's shapes ran
// alike); the block target's worst 889.0 ms (calls to the budget, 736 KB), so 1,800.
//
// M4a's calibration (005-data 11 R17, ruled 34dc4f6; r17, 2026-11-20): two processes at once on `fuzz` at pressure
// level 1, beside other sessions; each bound three times the largest slowest input seen under the long runs'
// conditions, in it or in a long run since stage 09, up to the next hundred, never under its floor above. The source
// target, 2 x 300,000 with tests/corpus/source's held programs among the seeds: 509.5 and 499.8 ms, so 1,600, under
// the floor's 2,500, which stands. The block target, 2 x 3,375,000: 934.3 and 168.6 ms; its first seed replayed under
// the same conditions (to keep that input, 1,000 bytes) took 1,049.7 ms, so 3,200.
// AQ354's shapes, 10-2's `strings` calls each to the unpaid cap (pad, parse, repeat, join, case, bytes), alone on
// `fuzz` at level 1 (2026-11-21, 00:46:54 to 00:47:23): the source target's worst 851.9 ms (a long text to bytes and
// back, 32 KB), the block target's 329.0 ms (the same); under each floor's shape, so 2,500 and the block's floor 1,800
// stand. Before AQ354's fix the pad shape cost the source target 15,348.0 ms: a pad wrote its fill a character at a
// time and the IR interpreter paid nothing for it.
constexpr uint32_t SOURCE_INPUT_MILLISECONDS = 2500;
// The source target's step budget for an input (AQ177): clamp(WORK / its bytes, SOURCE_FLOOR_STEPS,
// SOURCE_MOST_STEPS), one number for every run of the input, a function of its bytes alone, so a replay gets the same.
// A step's cost grows with what a loop's body or a called function runs, and a flat 10,000 steps made a 32 KB loop's
// input cost 76.5 s against the bound above. WORK is the calibration's (--fuzz-source-cost): the largest at which each
// shape that runs to its budget, at 2, 8, 16 and 32 KB, costs at most half the bound. The checker's and the IR's
// fuzzes keep SOURCE_MOST_STEPS.
constexpr uint64_t SOURCE_MOST_STEPS = 10000;
constexpr uint64_t SOURCE_FLOOR_STEPS = 64;
constexpr uint64_t SOURCE_WORK = 2700000;
uint64_t source_step_budget(size_t bytes, uint64_t work);
// The calibration's levers: another WORK for the source target's inputs, and the entries run so far, so a shape that
// reached no run fails the calibration rather than timing the checker alone (AQ178).
void set_source_work(uint64_t work);
uint64_t source_work();
uint32_t source_runs_made();
uint32_t source_runs_work_capped(); // the runs the input's work passed over (AQ200), so far
uint32_t source_runs_unpaid();      // and its unpaid work (AQ201)
uint32_t source_runs_unpaid_interpreter(); // of them the interpreter's side's
// The last source input's run, for a held corpus entry (tests/corpus/source, 11 R17): whether the interpreter ran its
// entry to an outcome, and its trap, `none` when it returned. A run a cap passed over is counted by the three above
// and by source_runs_capped.
bool source_last_trap(uint32_t *trap);
uint32_t source_runs_capped(); // the runs the interpreter's cap passed over (AQ198), so far
// coverage_runs.cpp: one text through the source target, its processor time and whether it reached a run; the cost
// calibration's measure, and its self-test's.
bool source_text_cost(pyco_script::test::context_t *context, pyco_script::fuzzer::target_t target, const char *text, uint32_t length, double *nanoseconds, bool *ran);
constexpr uint32_t BLOCK_INPUT_MILLISECONDS = 3200;
// The block target's step budget for each function it runs (AQ177, ruled for blocks as for sources): clamp(WORK / the
// block's bytes, BLOCK_FLOOR_STEPS, BLOCK_MOST_STEPS), one number a block. A function's cost grows with its loop's
// body, and a 603,240-byte block of loops calling 200-statement functions cost 7.8 s on debug at a flat 2,000. WORK is
// the calibration's (--fuzz-block-cost), as SOURCE_WORK's; the bytecode fuzz keeps BLOCK_MOST_STEPS.
constexpr uint64_t BLOCK_MOST_STEPS = 2000;
constexpr uint64_t BLOCK_FLOOR_STEPS = 16;
constexpr uint64_t BLOCK_WORK = 15000000;
uint64_t block_step_budget(size_t bytes, uint64_t work);
// AQ200's bound on the bytes each side of an input allocates (differential::WORK_BYTES_MOST, 2^28): the calibration's,
// alone on `fuzz` (2026-11-14, 23:47 to 23:50), the largest power of two at which AQ200's shapes cost at most half
// each target's bound, one constant for both, so the smaller. The block target: the wide text 108.4 ms at 2^30 and
// 29.6 ms at 2^28, the no-step texts 265.0 and 183.7 ms. The source target, 2 to 32 KB: the wide text 875.6 to
// 1,259.7 ms at 2^30 and 244.9 to 569.2 ms at 2^28; the `[]int8` grown and copied 1,091.3 to 1,228.9 ms and 307.2 to
// 488.9 ms. So 2^28; 2^29 was not tried. A run grown honestly to the live cap by doubling makes about 2^27.
// AQ201's bound on each oracle's unpaid work (differential::UNPAID_BYTES_MOST, 2^28) and its classes' weights
// (evaluator::UNPAID_WEIGHTS, interpreter::UNPAID_WEIGHTS), the calibration's alone on `fuzz` (2026-11-15, 00:18 to
// 00:30). Unweighted at 2^28: the block target's memcmp-like shapes 6 to 11 ms, a long text searched 2,985 ms, a large
// fixed array searched 6,333 ms, large fixed arrays' array searched 10,591 ms; the source target's memcmp-like 59 to
// 446 ms, the text searched about 27,000 ms, the fixed array searched about 28,000 ms, the fixed arrays' array 38,090
// ms. So the evaluator's weights copied 1, walked 16, searched 4, and the interpreter's 1, 64, 64. Weighted: the block
// target's most 714.9 ms (the text searched), the source target's 815.4 ms (the fixed arrays' array, 32 KB).
// AQ204's `counted` class, a record's counted leaves retained or released, weighted 4 in each oracle: alone on `fuzz`
// (2026-11-15, 02:57 and 03:33). At copied's 1, the block target's `[100000]string` copied and zeroed took 1,887.7
// ms and a `[50000]` struct of two strings 3,326.5 ms, the source target's 787.8 and 2,334.6 ms at 2 KB, passed over
// on the interpreter's side. At 4: 309.6 and 493.7 ms, and 161.4 to 400.7 and 265.0 to 586.1 ms, each at most 800
// and 846, half the bound less the 6 percent the old shapes spread between runs.
void set_block_work(uint64_t work);
uint64_t block_work();
size_t mutate_source(void *user_data, pyco_script::test::random_t *random, uint8_t *data, size_t size, size_t capacity);
void sources_fuzzed_by_coverage(pyco_script::test::context_t *context);
// AQ178: the cost calibration's measure tells a text that reaches no run (no `main`) from one that does, so a shape
// that times the checker alone fails the calibration.
void a_cost_shape_reaching_no_run_is_caught(pyco_script::test::context_t *context);
// AQ177: the source target's budget is SOURCE_MOST_STEPS for a small input, WORK / its bytes between, and
// SOURCE_FLOOR_STEPS for a large one.
void the_source_budget_falls_with_size(pyco_script::test::context_t *context);
// AQ675: the source fuzzes' host compiles run at the checker's own step limit, the tests', and end as it does.
void a_source_input_is_compiled_at_the_checkers_limit(pyco_script::test::context_t *context);
// bytecode_fuzz.cpp: the bytecode fuzz, and the block target of the coverage-guided fuzzer (plans/003 10 R20), a
// fuzzer::target_t whose `user_data` is the case's test::context_t, with its structured mutator; the case runs the
// engine on it.
void bytecode_survives_mutated_programs(pyco_script::test::context_t *context);
// `--corpus=<directory>` (005/11 R7): each chapter file there (`*.md`) read at run time, each ```pyco block of it a
// program the bytecode fuzz adds to its corpus, and nothing else does; ctest never gives it.
void set_corpus_directory(const char *directory);
// 005/11 R7: a write into a constant's bytes placed by the record offset, AQ336's, on its `?holder`, refused by the
// fuzz's one routine for a constant byte's place, which gives the stored place instead.
void a_constant_byte_is_placed_by_its_stored_form(pyco_script::test::context_t *context);
// AQ680: an aimed mutation claims a row's refusal by the paths that reach it, never by the order the rows stand in.
void an_aimed_mutation_is_asked_by_the_codes_paths(pyco_script::test::context_t *context);
// AQ391: every register rename of a function making and calling function values keeps the program valid.
void a_rename_keeps_a_call_through_a_value_valid(pyco_script::test::context_t *context);
bool fuzz_block(void *user_data, const uint8_t *data, size_t size);
// --fuzz-block-cost: blocks that run to their budget, at sizes up to the target's `maximum_size`, timed (AQ178).
void block_cost(pyco_script::test::context_t *context, uint32_t maximum_size);
// Its frame shape's arrays' bytes in all (AQ200, AQ251), half the run's cap unless set.
void set_frame_bytes(uint64_t bytes);
// The block and source costs' shapes measured: those whose name holds `text`, or every one when it is null.
void set_cost_shape(const char *text);
bool cost_shape_chosen(const char *name);
// AQ178 for blocks: the block cost's measure tells a shape whose functions return at once from one whose functions run
// to their budget; and the block target's budget falls with its size as the source target's does (AQ177).
void a_block_shape_not_run_to_its_budget_is_caught(pyco_script::test::context_t *context);
void the_block_budget_falls_with_size(pyco_script::test::context_t *context);
// The verifier's verdict on a block's bytes, as fuzz_block verifies them (AQ73); false when the copy was refused.
bool block_verdict(const uint8_t *data, size_t size, pyco_script::bytecode::verified_t *verified, pyco_script::bytecode::rule_t *rule);
size_t mutate_block(void *user_data, pyco_script::test::random_t *random, uint8_t *data, size_t size, size_t capacity);

// coverage_runs.cpp: the coverage-guided targets' long runs (plans/003 10 R21), by options the suite's main takes
// before the framework reads the rest (coverage_option, true when `argument` was one):
//   --fuzz-mapped=<file>      each input written to <file> before it runs, so whatever ends the process leaves it
//   --fuzz-progress=<n>       the engine's progress line every n inputs
//   --fuzz-corpus=<file>      the corpus at the end written to <file> (fuzzer::write_corpus), and the slowest input
//                             to <file>.slowest, a corpus of one for --fuzz-replay (AQ177)
//   --fuzz-merge=<file>,...   no run: those corpora merged through the target, the kept entries and the counters they
//                             reach printed, and the kept written to --fuzz-corpus when it is given
//   --fuzz-replay=<file>      no run: each entry of the corpus <file> run once, in order, under the case's hang bound
//   --fuzz-reduce=<file>      no run: the mapped <file>'s input replayed alone, so a failure is confirmed, then
//                             reduced, each candidate replayed by --fuzz-replay in a process of its own under the
//                             debugger --debugger=<lldb> names and kept only while it fails as the input did
//                             (fuzzer::reduce_in_processes), the result written to <file>.reduced as a corpus of one
//   --fuzz-verify-cost        no run: the verifier's processor time on blocks of the target's maximum size shaped to
//                             load it most, printed, never asserted, and not the hang bound's source
//                             (blocks_fuzzed_by_coverage)
//   --fuzz-block-cost         no run: the target's processor time on blocks that run to their budget, of sizes up to
//                             its maximum, printed, never asserted (blocks_fuzzed_by_coverage, AQ178), and on AQ200's
//                             shapes, which make bytes until the input's work ends them, and its frame shape
//   --fuzz-block-work=<n>,    another WORK for the block target's, or the source target's, step budget (AQ177)
//   --fuzz-source-work=<n>
//   --fuzz-work-bytes=<n>     another bound on each side's bytes over an input (differential's WORK_BYTES_MOST, AQ200)
//   --fuzz-unpaid-bytes=<n>   another bound on each oracle's unpaid work over an input (UNPAID_BYTES_MOST, AQ201)
//   --fuzz-frame-bytes=<n>    the block cost's frame shape at <n> bytes of fixed arrays, not half the run's cap
//                             (AQ200, AQ251)
//   --fuzz-cost-shape=<text>  the block or source cost's shapes whose name holds <text>, alone
//   --fuzz-source-cost        no run: the target's processor time on main.pyco texts of its maximum size built to each
//                             of the compiler's limits, printed, never asserted, and not the hang bound's source
//                             (sources_fuzzed_by_coverage)
// Each target's case builds its seeds and options and runs them through run_coverage_target, which does what those
// options ask, or else the case's run, with the mapped file, the progress lines and the corpus as given.
bool coverage_option(const char *program, const char *argument);
// The targets' corpora of past findings, reduced (tests/corpus/block/*.block, tests/corpus/source/*.pyco, R4), each
// file run through its target every time.
void the_block_corpus_still_holds(pyco_script::test::context_t *context);
void the_source_corpus_still_holds(pyco_script::test::context_t *context);
void a_block_that_lost_its_verdict_fails(pyco_script::test::context_t *context);
// 11 R17's programs held for their cost, each moved past what it holds and refused.
void a_held_program_off_its_trap_fails(pyco_script::test::context_t *context);
void run_coverage_target(pyco_script::test::context_t *context, const char *case_name, pyco_script::fuzzer::target_t target, pyco_script::fuzzer::options_t options, pyco_script::core::view_t<const pyco_script::fuzzer::seed_t> seeds);
void blocks_fuzzed_by_coverage(pyco_script::test::context_t *context);
