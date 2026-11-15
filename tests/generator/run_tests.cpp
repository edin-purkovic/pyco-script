// tests/generator/run_tests.cpp - pyco-script-generator-tests: the program generator and its oracle (plans/003 10
// R1-R4, R10, R12, R15): the generator's productions held to the IR's table and 03's conversions, every production
// compiling, generated programs run alike on every engine at both levels on a ladder of limits, with their census and
// their folded twins, the pressure function's E9909, the reducer, and the corpus of past failures. Each case's table
// row is here; the cases themselves are in the files cases.h names. `--planted-slow-input=K` runs the fuzz on input K
// alone, made to spin past the hang bound (cases.h), for the bound's ctest entry.

#include "cases.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_generators_table_is_the_irs", the_generators_table_is_the_irs},
    {"every_production_compiles", every_production_compiles},
    {"calls_keep_their_lent_roots_apart", calls_keep_their_lent_roots_apart},
    {"generated_programs_run_alike", generated_programs_run_alike},
    {"the_mix_needs_a_sample", the_mix_needs_a_sample},
    {"a_pressure_function_meets_e9909_or_compiles", a_pressure_function_meets_e9909_or_compiles},
    {"a_float_production_over_constants_is_taken_back", a_float_production_over_constants_is_taken_back},
    {"the_reducer_keeps_the_failure", the_reducer_keeps_the_failure},
    {"the_reducer_takes_a_pressure_function_to_what_its_failure_needs", the_reducer_takes_a_pressure_function_to_what_its_failure_needs},
    {"the_corpus_still_holds", the_corpus_still_holds},
    {"a_run_past_the_interpreters_cap_is_passed_over", a_run_past_the_interpreters_cap_is_passed_over},
    {"a_twins_entry_replays_as_a_side_pair", a_twins_entry_replays_as_a_side_pair},
    {"a_corpus_file_holds_every_file_of_its_program", a_corpus_file_holds_every_file_of_its_program},
    {"the_oracle_reports_each_fault", the_oracle_reports_each_fault},
    {"a_refused_message_copy_ends_as_its_trap", a_refused_message_copy_ends_as_its_trap},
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
        else
        {
            passed[count++] = arguments[index];
        }
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), count, passed);
}
