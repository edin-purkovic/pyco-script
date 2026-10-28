// tests/generator/run_tests.cpp - pyco-generator-tests: the program generator and its oracle (plans/003 10 R1-R4,
// R10, R12, R15): the generator's productions held to the IR's table and 03's conversions, every production
// compiling, generated programs run alike on every engine at both levels on a ladder of limits, with their census and
// their folded twins, the pressure function's E9909, the reducer, and the corpus of past failures. Each case's table
// row is here; the cases themselves are in the files cases.h names.

#include "cases.h"

using namespace pyco;

static const test::case_t CASES[] = {
    {"the_generators_table_is_the_irs", the_generators_table_is_the_irs},
    {"every_production_compiles", every_production_compiles},
    {"generated_programs_run_alike", generated_programs_run_alike},
    {"a_pressure_function_meets_e9909_or_compiles", a_pressure_function_meets_e9909_or_compiles},
    {"the_reducer_keeps_the_failure", the_reducer_keeps_the_failure},
    {"the_reducer_takes_a_pressure_function_to_what_its_failure_needs", the_reducer_takes_a_pressure_function_to_what_its_failure_needs},
    {"the_corpus_still_holds", the_corpus_still_holds},
    {"a_twins_entry_replays_as_a_side_pair", a_twins_entry_replays_as_a_side_pair},
    {"a_corpus_file_holds_every_file_of_its_program", a_corpus_file_holds_every_file_of_its_program},
    {"the_oracle_reports_each_fault", the_oracle_reports_each_fault},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
