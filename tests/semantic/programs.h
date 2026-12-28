#pragma once
// tests/semantic/programs.h - programs of files in memory for the semantic suite's cases (programs.cpp): resolved from
// main.pyco by the standard resolver, checked, and shown as their diagnostics' listing or with a fix applied.

#include "cases.h"

#include <pyco-script/src/codegen/codegen.h>

#include <time.h>

struct program_file_t
{
    const char *path;
    const char *text;
};

// A source over files in memory, listed in the order given, which need not be path order: the resolver sorts.
struct memory_source_t
{
    const program_file_t *files;
    uint32_t count;
    uint32_t *reads; // each file's reads, by its index in `files`, counted when a case asks
    // Built once, so a program of many files costs the source no scan per call: each file by its path, and each
    // directory's `.pyco` files directly in it, as a chain through `next_in`.
    pyco_script::core::hash_map_t<pyco_script::core::string_view_t, uint32_t> by_path;
    pyco_script::core::hash_map_t<pyco_script::core::string_view_t, uint32_t> first_in; // a directory to 1 + its first file
    pyco_script::core::array_t<uint32_t> next_in;                                       // a file to 1 + the next of its directory, 0 for none
};

// A program resolved from `main.pyco` and checked, with everything it needs.
struct compiled_program_t
{
    memory_source_t memory;
    pyco_script::source::registry_t registry;
    pyco_script::core::interner_t interner;
    pyco_script::diagnostics::list_t diagnostics;
    pyco_script::semantic::program_t program;
    pyco_script::semantic::model_t model;
    bool resolved;
    bool checked;
    // The processor time each phase took, for the long-input cases that hold one to growing linearly: the resolver's,
    // its parsing included, and the checker's, `finish` included.
    clock_t resolve_ticks;
    clock_t check_ticks;
};

// A row of a case's table: a program, and what it reports.
struct program_case_t
{
    const char *name;
    program_file_t files[5];
    uint32_t count;
    const char *listing;
};

// `host` is what the host declares, the runner's test host's when null.
// `reads`, when given, holds a count for each file, which each read of it adds to.
// `plant` sets the checker's test plant (plans/006-abstraction 03 R3): its first instance's check reports once.
void compile_hosted(const pyco_script::allocator_t *allocator, const pyco_script::allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, const pyco_script::host::declarations_t *host, compiled_program_t *compiled, uint32_t *reads = nullptr,
                    bool plant = false);
// The compile-time program after a compile (plans/006-abstraction 04 R3 (b), R19): its IR's functions, each built once,
// and its block's layouts anew and growths in place.
struct grown_counts_t
{
    uint32_t functions;
    uint32_t laid_out;
    uint32_t extended;
};
// As compile_program, the compile-time program under `options` (the growth cases' own, with no equality, or the test
// mode's), its counts in `*counts`.
void compile_grown(const pyco_script::allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, const pyco_script::codegen::grown_options_t &options, compiled_program_t *compiled, grown_counts_t *counts);
// As compile_program, with a list no limit closes, so the check never ends before its work does (AQ595): a growth case
// whose every item is an error.
void compile_open(const pyco_script::allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled);
// As compile_program, with the checker's plant set (03 R3).
void compile_planted(const pyco_script::allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled);
// As compile_hosted, with the runner's test host alone.
void compile_program(const pyco_script::allocator_t *allocator, const pyco_script::allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled, uint32_t *reads = nullptr);
void destroy_program(compiled_program_t *compiled);
bool same_text(pyco_script::core::string_view_t text, const char *expected);
// Each diagnostic as `E1711 first.pyco:1 \`second\``, in the final order, with its labels and notes below it.
bool program_listing(const compiled_program_t *compiled, pyco_script::core::string_builder_t *out);
// Whether the listing is `expected`, printed when it is not, and what the model holds in error accounted for (V3,
// accounting.h).
bool lists_as(pyco_script::test::context_t *context, const compiled_program_t *compiled, const char *expected, const char *name);
// The program's modules as `main: main.pyco | gfx: gfx/mesh.pyco gfx/scale.pyco`.
bool modules_are(pyco_script::test::context_t *context, const compiled_program_t *compiled, const char *expected);
// Whether every file's module in the registry is its module's index in the program (semantic.h).
bool registry_agrees(const compiled_program_t *compiled);
// The value of the first module-level constant declared as `name`, as the dump writes it.
bool value_is(pyco_script::test::context_t *context, const compiled_program_t *compiled, const char *name, const char *expected);
// Each program of a table compiled with `entry` required, its listing held to the row's, a failure named at `file`
// and `line`.
void run_programs(pyco_script::test::context_t *context, const program_case_t *programs, uint32_t count, const char *entry, const char *file, int32_t line);
// Diagnostic `index`'s fixes, each as its kind and message, then its file's text with the fix's edits applied, and
// then each other file the fix edits, after a `# path` line.
bool fixed_text(const compiled_program_t *compiled, uint32_t index, pyco_script::core::string_builder_t *out);
