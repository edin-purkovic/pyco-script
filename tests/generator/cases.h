#pragma once
// tests/generator/cases.h - the cases of pyco-script-generator-tests by the file that holds them, and what they share.

#include "oracle.h"

// The longest one generated program's oracle may take, compile and every run, before it counts as a hang (R10), on
// the case thread's processor time (test::thread_nanoseconds, since 10-3-2): three times the largest slowest input
// seen under the long runs' conditions, up to the next hundred (005-data 11 R17, ruled 34dc4f6). The calibration (r17,
// 2026-11-20, two processes at once at pressure level 1, beside other sessions): `sanitize` 2 x 13,514 programs,
// slowest 5,466 and 996 ms, so 16,400; `release` 2 x 47,620, slowest 475 and 1,006 ms, under stage 09's 1,770 ms
// (l094), so 5,400. A build that is neither, debug's and the instrumented presets', was not calibrated and takes
// sanitize's, the larger: a bound set high ends a hang later and misses none.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PYCO_SCRIPT_GENERATOR_SANITIZED 1
#endif
#endif
#if defined(PYCO_SCRIPT_GENERATOR_SANITIZED) || !defined(__OPTIMIZE__)
constexpr uint64_t GENERATOR_INPUT_MILLISECONDS = 16400;
#else
constexpr uint64_t GENERATOR_INPUT_MILLISECONDS = 5400;
#endif
// The input `--planted-slow-input=K` makes spin past that bound, on the processor, so the bound's check is held by a
// ctest entry (pyco-script-generator-hang-is-bounded); UINT32_MAX when none.
extern uint32_t planted_slow_input;
// The most programs every_production_compiles draws before every production and construct is written (AQ292):
// over twice the most its measure saw (`--production-needs=1000`, 006-05-2, 1,000 seeds from 20261225 on `release`):
// least 30, median 124, most 933 (seed 9343291017673841903); the last written most often multiple assignments (489),
// result bindings (169) and matrices of four (49).
constexpr uint32_t PRODUCTIONS_BOUND = 2000;
// `--production-needs=N`: every_production_compiles measures N seeds' needs instead of judging (AQ292).
// the_census_holds_over_drawn_seeds's draw (005/11 R3): its seeds, each the census's own run of its programs, so the
// figures are the ones generated_programs_run_alike's census gives a seed, without judging a program.
constexpr uint32_t CENSUS_SEEDS = 6;
constexpr uint32_t CENSUS_PROGRAMS = 500;
// `--chapter=<path>` (005/11 R7): where the_programs_written_as_a_chapter writes its chapter, or nullptr.
extern const char *chapter_path;
// `--corpus-out=<directory>` (005/11 R11): where a failing run writes its reduced failure as a corpus entry.
extern const char *corpus_out;
extern uint32_t production_needs_seeds;
// `--work-ratios`: generated_programs_run_alike gives AQ293's measure, every VM run's ratio over its evaluator's run.
extern bool work_ratios_measure;
// The fewest programs whose mix the fuzz holds to most returning (R2). About 9 in 100 do not return (003-10-1's 500k,
// E9909 and the traps), so 20 programs, all guarded, fail it by chance about 3 times in a million.
constexpr uint32_t MIX_PROGRAMS_LEAST = 20;
// The fewest programs among which one is judged again with its constants made by code (oracle.h's `made`). About 35 in
// 100 hold a constant whole (006/05-2, six seeds of 500), and one in four of those is, so 200 programs have none by
// chance about once in 80 million.
constexpr uint32_t MADE_PROGRAMS_LEAST = 200;
// The fewest pressure functions whose draw the fuzz holds to most keeping 129 to 254 values live (AQ25). 70 in 100
// do, so 100 of them fail it by chance about twice in 100,000.
constexpr uint32_t PRESSURE_SAMPLE_LEAST = 100;
// The programs a_float_production_over_constants_is_taken_back draws (AQ52): at 003-10-3-3 they converted 2,753
// literals to a float, each spelling 666 times or more, and took 432 conversions and 421 bit_casts to a float back.
constexpr uint32_t FLOAT_CONSTANT_PROGRAMS = 400;

// The program `text` holds, as a corpus file holds one and print_program() prints it: main.pyco's text, then each
// module's after a line `# file: <path>`, which is no part of either file, then each pressure function's name on a
// line `# pressure: <name>` (AQ363). False when the allocator refused, a path is main.pyco or given twice, or a line
// after the first pressure mark is not one.
bool program_of_text(const pyco_script::allocator_t *allocator, pyco_script::core::string_view_t text, pyco_script::generator::program_t *program);
// `program` as program_of_text() reads it, appended to `text`; a file that does not end its last line has it ended,
// so its text read back gains that newline. False when the allocator refused.
bool text_of_program(const pyco_script::generator::program_t *program, pyco_script::core::array_t<char> *text);
// Prints text_of_program()'s text between a line `--- the program` and a line `---`.
void print_program(const pyco_script::generator::program_t *program);

// generator_tests.cpp: the generator's table against the IR's, every production compiling, the fuzz with its census,
// the pressure function, the reducer, the corpus, and the oracle against faults injected into it.
void the_generators_table_is_the_irs(pyco_script::test::context_t *context);
void every_production_compiles(pyco_script::test::context_t *context);
void every_production_compiles_from_another_seed(pyco_script::test::context_t *context);
void calls_keep_their_lent_roots_apart(pyco_script::test::context_t *context);
void generated_programs_run_alike(pyco_script::test::context_t *context);
void the_mix_needs_a_sample(pyco_script::test::context_t *context);
void a_pressure_function_meets_e9909_or_compiles(pyco_script::test::context_t *context);
void a_float_production_over_constants_is_taken_back(pyco_script::test::context_t *context);
void the_reducer_keeps_the_failure(pyco_script::test::context_t *context);
void the_reducer_takes_a_pressure_function_to_what_its_failure_needs(pyco_script::test::context_t *context);
void the_corpus_still_holds(pyco_script::test::context_t *context);
void a_failure_is_written_as_a_corpus_entry(pyco_script::test::context_t *context);
void a_diagnostic_failure_reduces_to_a_valid_program(pyco_script::test::context_t *context);
void a_run_past_the_interpreters_cap_is_passed_over(pyco_script::test::context_t *context);
// AQ358: a program whose run a cap ended is passed over by every_production_compiles, and any other refusal fails it.
void a_capped_production_is_passed_over(pyco_script::test::context_t *context);
void a_twins_entry_replays_as_a_side_pair(pyco_script::test::context_t *context);
void a_corpus_file_holds_every_file_of_its_program(pyco_script::test::context_t *context);
void the_oracle_reports_each_fault(pyco_script::test::context_t *context);
void the_generics_part_draws_every_kind(pyco_script::test::context_t *context);
void a_refused_message_copy_ends_as_its_trap(pyco_script::test::context_t *context);
void a_hosted_run_is_held_to_the_oracle(pyco_script::test::context_t *context);
void a_drawn_constant_is_compared_bit_for_bit(pyco_script::test::context_t *context);
void the_drawn_work_ends_far_under_the_limit(pyco_script::test::context_t *context);
void the_drawn_seeds_write_every_production(pyco_script::test::context_t *context);
void the_census_holds_over_drawn_seeds(pyco_script::test::context_t *context);
void every_place_meets_every_use_of_it(pyco_script::test::context_t *context);
void the_programs_written_as_a_chapter(pyco_script::test::context_t *context);
void an_identity_assertion_reads_its_value_once(pyco_script::test::context_t *context);

// twin_tests.cpp: how two forms of a program end, a program with generics and its twin, and a program in other orders.
void a_program_with_generics_ends_as_its_twin(pyco_script::test::context_t *context);
void a_program_ends_alike_in_any_order(pyco_script::test::context_t *context);
void a_pairs_difference_is_seen(pyco_script::test::context_t *context);
// walk_tests.cpp: a host that calls what each program declares.
void a_host_calls_every_program_alike(pyco_script::test::context_t *context);
void the_walk_sees_each_difference(pyco_script::test::context_t *context);
// module_tests.cpp: the module a program's host is drawn with (plans/007-boundary 07-4).
void the_host_family_draws_every_pair(pyco_script::test::context_t *context);
void a_lent_value_is_written_in_every_way(pyco_script::test::context_t *context);
void a_module_refused_memory_ends_its_entry(pyco_script::test::context_t *context);
void a_module_that_does_otherwise_is_found(pyco_script::test::context_t *context);
void a_call_that_raises_ends_its_program(pyco_script::test::context_t *context);
void no_constant_reaches_the_host(pyco_script::test::context_t *context);
void a_call_let_go_at_one_level_is_found(pyco_script::test::context_t *context);
void a_module_is_written_and_read_whole(pyco_script::test::context_t *context);
