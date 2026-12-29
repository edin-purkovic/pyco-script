// tests/generator/run_tests.cpp - pyco-script-generator-tests: the program generator and its oracle (plans/003 10
// R1-R4, R10, R12, R15): the generator's productions held to the IR's table and 03's conversions, every production
// compiling, generated programs run alike on every engine at both levels on a ladder of limits, with their census and
// their folded twins, the pressure function's E9909, the reducer, and the corpus of past failures. Each case's table
// row is here; the cases themselves are in the files cases.h names. `--planted-slow-input=K` runs the fuzz on input K
// alone, made to spin past the hang bound (cases.h), for the bound's ctest entry;
// `--production-needs=N` measures every_production_compiles's needs over N seeds (AQ292); `--work-ratios` makes
// generated_programs_run_alike give AQ293's measure; `--chapter=<path>` makes the_programs_written_as_a_chapter write
// its chapter there (005/11 R7), for the bytecode fuzz's `--corpus=`.

#include "cases.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_generators_table_is_the_irs", the_generators_table_is_the_irs},
    {"the_generics_part_draws_every_kind", the_generics_part_draws_every_kind},
    {"a_host_calls_every_program_alike", a_host_calls_every_program_alike},
    {"the_walk_sees_each_difference", the_walk_sees_each_difference},
    {"the_host_family_draws_every_pair", the_host_family_draws_every_pair},
    {"a_lent_value_is_written_in_every_way", a_lent_value_is_written_in_every_way},
    {"a_module_refused_memory_ends_its_entry", a_module_refused_memory_ends_its_entry},
    {"a_module_that_does_otherwise_is_found", a_module_that_does_otherwise_is_found},
    {"a_call_that_raises_ends_its_program", a_call_that_raises_ends_its_program},
    {"no_constant_reaches_the_host", no_constant_reaches_the_host},
    {"a_call_let_go_at_one_level_is_found", a_call_let_go_at_one_level_is_found},
    {"a_module_is_written_and_read_whole", a_module_is_written_and_read_whole},
    {"every_production_compiles", every_production_compiles},
    {"every_production_compiles_from_another_seed", every_production_compiles_from_another_seed},
    {"calls_keep_their_lent_roots_apart", calls_keep_their_lent_roots_apart},
    {"generated_programs_run_alike", generated_programs_run_alike},
    {"the_mix_needs_a_sample", the_mix_needs_a_sample},
    {"a_pressure_function_meets_e9909_or_compiles", a_pressure_function_meets_e9909_or_compiles},
    {"a_float_production_over_constants_is_taken_back", a_float_production_over_constants_is_taken_back},
    {"the_reducer_keeps_the_failure", the_reducer_keeps_the_failure},
    {"the_reducer_takes_a_pressure_function_to_what_its_failure_needs", the_reducer_takes_a_pressure_function_to_what_its_failure_needs},
    {"the_corpus_still_holds", the_corpus_still_holds},
    {"a_failure_is_written_as_a_corpus_entry", a_failure_is_written_as_a_corpus_entry},
    {"a_diagnostic_failure_reduces_to_a_valid_program", a_diagnostic_failure_reduces_to_a_valid_program},
    {"a_run_past_the_interpreters_cap_is_passed_over", a_run_past_the_interpreters_cap_is_passed_over},
    {"a_capped_production_is_passed_over", a_capped_production_is_passed_over},
    {"a_twins_entry_replays_as_a_side_pair", a_twins_entry_replays_as_a_side_pair},
    {"a_corpus_file_holds_every_file_of_its_program", a_corpus_file_holds_every_file_of_its_program},
    {"the_oracle_reports_each_fault", the_oracle_reports_each_fault},
    {"a_refused_message_copy_ends_as_its_trap", a_refused_message_copy_ends_as_its_trap},
    {"a_hosted_run_is_held_to_the_oracle", a_hosted_run_is_held_to_the_oracle},
    {"a_drawn_constant_is_compared_bit_for_bit", a_drawn_constant_is_compared_bit_for_bit},
    {"the_drawn_work_ends_far_under_the_limit", the_drawn_work_ends_far_under_the_limit},
    {"the_drawn_seeds_write_every_production", the_drawn_seeds_write_every_production},
    {"the_census_holds_over_drawn_seeds", the_census_holds_over_drawn_seeds},
    {"every_place_meets_every_use_of_it", every_place_meets_every_use_of_it},
    {"the_programs_written_as_a_chapter", the_programs_written_as_a_chapter},
    {"an_identity_assertion_reads_its_value_once", an_identity_assertion_reads_its_value_once},
    {"a_program_with_generics_ends_as_its_twin", a_program_with_generics_ends_as_its_twin},
    {"a_program_ends_alike_in_any_order", a_program_ends_alike_in_any_order},
    {"a_pairs_difference_is_seen", a_pairs_difference_is_seen},
};

int main(int argument_count, char **arguments)
{
    const char *passed[64] = {};
    int32_t count = 0;
    static char input[32] = {};
    for (int32_t index = 0; index < argument_count && count < 61; index++)
    {
        const char *planted = "--planted-slow-input=";
        if (index > 0 && strncmp(arguments[index], planted, strlen(planted)) == 0)
        {
            planted_slow_input = static_cast<uint32_t>(strtoul(arguments[index] + strlen(planted), nullptr, 10));
            snprintf(input, sizeof(input), "--input=%u", planted_slow_input);
            passed[count++] = "generated_programs_run_alike";
            passed[count++] = input;
        }
        else if (index > 0 && strcmp(arguments[index], "--work-ratios") == 0)
        {
            work_ratios_measure = true;
        }
        else if (index > 0 && strncmp(arguments[index], "--corpus-out=", strlen("--corpus-out=")) == 0)
        {
            corpus_out = arguments[index] + strlen("--corpus-out=");
        }
        else if (index > 0 && strncmp(arguments[index], "--chapter=", strlen("--chapter=")) == 0)
        {
            chapter_path = arguments[index] + strlen("--chapter=");
            passed[count++] = "the_programs_written_as_a_chapter";
        }
        else if (index > 0 && strncmp(arguments[index], "--production-needs=", strlen("--production-needs=")) == 0)
        {
            production_needs_seeds = static_cast<uint32_t>(strtoul(arguments[index] + strlen("--production-needs="), nullptr, 10));
            passed[count++] = "every_production_compiles";
        }
        else
        {
            passed[count++] = arguments[index];
        }
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), count, passed);
}
