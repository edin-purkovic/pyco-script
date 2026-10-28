#pragma once
// tests/api/cases.h - the cases of pyco-api-tests by the file that holds them, and what they share (programs.cpp): a
// host's files in memory, as the public API's source_files_t reads them, and a text compiled through the API.

#include "test/test.h"

#include <pyco/pyco.h>
#include <pyco/src/internal.h>

// A host's file: its path from the program's root and its text.
struct api_file_t
{
    const char *path;
    const char *text;
};

struct api_files_t
{
    const api_file_t *files;
    uint32_t count;
};

// `files` as the API reads a host's: a listing of each directory, and each file's text.
pyco::source_files_t source_files(const api_files_t *files);
pyco::text_t text_of(const char *text);
bool same_text(pyco::text_t text, const char *expected);
// `text` compiled by `compiler` as one file through compile_text (plans/003 09 R16), its status into `compiled`: the
// program, or null when it did not compile, which is printed with the compiler's diagnostics.
pyco::program_t *compile_printed(pyco::compiler_t *compiler, const char *text, const pyco::compile_options_t &options = {}, pyco::compiled_t *compiled = nullptr);

// compile_tests.cpp: compiling through the API, its diagnostics, an unsupported construct, and the float environment
// at compile (plans/003 09 R13).
void a_host_compiles_a_program_of_its_files(pyco::test::context_t *context);
void one_text_compiles_as_its_files_do(pyco::test::context_t *context);
void diagnostics_read_back_as_structs_text_and_json(pyco::test::context_t *context);
void an_unsupported_construct_is_named(pyco::test::context_t *context);
void compiling_runs_in_pycos_float_environment(pyco::test::context_t *context);

// call_tests.cpp: lookup and calls, the boundary, write-backs, traps with their stacks and positions (R15), the
// interrupt, the limits between entries, and a refusal anywhere in the API.
void a_program_of_no_function_is_made(pyco::test::context_t *context);
void a_lookup_checks_the_signature(pyco::test::context_t *context);
void a_call_runs_and_writes_back(pyco::test::context_t *context);
void a_call_checks_its_arguments(pyco::test::context_t *context);
void a_trap_reads_back_with_its_stack(pyco::test::context_t *context);
void a_trap_after_multibyte_characters_renders_the_diagnostics_column(pyco::test::context_t *context);
void a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden(pyco::test::context_t *context);
void an_interrupt_from_another_thread_stops_a_run(pyco::test::context_t *context);
void limits_change_between_entries(pyco::test::context_t *context);
void a_refusal_anywhere_in_the_api_ends_clean(pyco::test::context_t *context);
void a_refusal_anywhere_in_a_failing_compile_ends_clean(pyco::test::context_t *context);
void a_refused_listing_ends_the_compile_refused_whatever_the_host_answers(pyco::test::context_t *context);

// api/fuzz_tests.cpp: random operations over pools of compilers, programs and contexts, interrupted at random (R9), and
// a call into a mutant judged as the mutant runs (AQ41).
void api_operations_fuzzed(pyco::test::context_t *context);
void a_call_into_a_mutant_is_judged_as_it_runs(pyco::test::context_t *context);
