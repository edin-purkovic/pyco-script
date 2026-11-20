#pragma once
// tests/fuzzer/cases.h - the cases of pyco-script-fuzzer-tests (plans/003 10-3, R22): the fuzzer's engine held to its
// planted targets, its dictionary, its merge and its reducer. The mapped file's case is a ctest entry, since its target
// ends the process (tests/CMakeLists.txt, cmake/pyco_script_fuzzer_crash.cmake).

#include "test/test.h"

// The inputs each seed of the planted target's cases runs: five times the most any of seeds 1 to 32 needed with
// feedback and the compares on the fuzz preset (R22's margin), measured at 10-3-1 by --calibrate-planted=32: median
// 3101, the most 26021 (seed 19). A run is a function of its seed and the binary (R17), so the cases' eight seeds pass
// or fail every time; the margin is against a change elsewhere moving the search, and the tail is heavy, so it is
// taken over more seeds than the cases run. Blind search would need about 2^64 inputs for its 64 bits, so the cases
// without feedback or without the compares can't pass by chance.
constexpr uint32_t PLANTED_INPUTS = 5 * 26021;

// The inputs each seed of the planted keyword's cases runs, by the same rule as PLANTED_INPUTS, with the dictionary:
// measured at 10-3-1 by --calibrate-keyword=32, median 228, the most 2043 (seed 14).
constexpr uint32_t KEYWORD_INPUTS = 5 * 2043;

// The inputs each seed of a calibration gets (--calibrate-planted=K, --calibrate-keyword=K), far past any seed's need.
constexpr uint32_t CALIBRATION_INPUTS = 4000000;

// self_tests.cpp
void the_planted_target_is_reached_with_feedback(pyco_script::test::context_t *context);
void without_feedback_the_planted_target_is_not(pyco_script::test::context_t *context);
void without_compares_its_magic_is_not(pyco_script::test::context_t *context);
void each_counter_is_registered_once(pyco_script::test::context_t *context);
void the_dictionary_is_the_token_tables(pyco_script::test::context_t *context);
void a_merge_keeps_what_adds_coverage(pyco_script::test::context_t *context);
void a_corpus_file_reads_back(pyco_script::test::context_t *context);
void the_slowest_input_is_written_beside_the_corpus(pyco_script::test::context_t *context);
void a_run_is_its_seed_whatever_the_clock(pyco_script::test::context_t *context);
void the_corpus_merges_at_its_bytes(pyco_script::test::context_t *context);
void the_corpus_merges_past_its_entries_rarely(pyco_script::test::context_t *context);
void a_failure_signature_names_one_failure(pyco_script::test::context_t *context);
void a_sleeping_input_is_not_ended(pyco_script::test::context_t *context);
void a_quick_input_is_never_ended(pyco_script::test::context_t *context);
void an_input_begun_between_the_watchs_reads_is_not_ended(pyco_script::test::context_t *context);
void a_spinning_input_under_its_bound_is_not_ended(pyco_script::test::context_t *context);
void a_failing_input_is_reduced(pyco_script::test::context_t *context);
void the_planted_keyword_is_reached_with_the_dictionary(pyco_script::test::context_t *context);
void without_the_dictionary_the_keyword_is_not(pyco_script::test::context_t *context);
// Runs the planted target, or the planted keyword with the dictionary, with feedback and the compares on seeds 1 to
// `seeds`, and prints what PLANTED_INPUTS or KEYWORD_INPUTS must be.
int calibrate_planted(uint32_t seeds, bool keyword);
