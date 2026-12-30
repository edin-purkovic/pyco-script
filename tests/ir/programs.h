#pragma once
// tests/ir/programs.h - programs in memory for the IR suite's cases (programs.cpp): resolved from main.pyco by the
// standard resolver, checked with `main` required when asked, built into the IR, every function verified, and run by
// the interpreter.

#include "cases.h"

#include "interpreter/interpreter.h"

struct ir_file_t
{
    const char *path;
    const char *text;
};

struct built_program_t
{
    const ir_file_t *files; // while it is resolved
    uint32_t count;
    pyco_script::source::registry_t registry;
    pyco_script::core::interner_t interner;
    pyco_script::diagnostics::list_t diagnostics;
    pyco_script::semantic::program_t program;
    pyco_script::semantic::model_t model;
    pyco_script::ir::program_t ir;
    pyco_script::ir::whole_limits_t whole_limits;  // the IR's, none lowered unless a case does before `build_ir`
    bool listed;                                   // whether the IR has what the program declares too (007/05-3)
    uint64_t constant_steps;                       // its constants' runs' steps, summed (compile_time::state_t)
    bool compiled;                                 // checked, with no error
    bool built;                                    // and built, every function verified
    pyco_script::core::string_builder_t violation; // the verifier's first, when one failed
    // Optimized: each function's form before its passes, as the compiler keeps it for codegen's limits and its plain
    // level (005/05 AQ136, 005/06 R41), `plain_count` of them; none at O0.
    pyco_script::core::array_t<pyco_script::ir::function_t> plain;
    uint32_t plain_count;
};

// Resolves and checks `files` from `allocator`, `main` the required entry when `entry`: `compiled` says whether it
// compiled with no error. `host` is the runner's test host when not given. Its IR, not yet built, allocates from
// `ir_allocator`, so a refusal there is the IR's alone.
void compile_program(const pyco_script::allocator_t *allocator, const pyco_script::allocator_t *ir_allocator, const ir_file_t *files, uint32_t count, bool entry, built_program_t *built, const pyco_script::host::declarations_t *host = nullptr);
// Builds a compiled program's IR, then finishes its diagnostics, E9908's included. False when an allocator refused.
bool build_ir(built_program_t *built);
// Compiles and builds `files`, `main` the required entry when `entry`, every function verified. Each step runs only if
// the one before it held. Their constants are held whole within `limits`, when given, and `host` is
// the runner's test host when not given.
void build_program(const pyco_script::allocator_t *allocator, const ir_file_t *files, uint32_t count, bool entry, built_program_t *built, const pyco_script::ir::whole_limits_t &limits = {}, const pyco_script::host::declarations_t *host = nullptr);
// One file, main.pyco, with `main` required; its constants held whole within `limits`, when given.
void build_text(const pyco_script::allocator_t *allocator, const char *text, built_program_t *built, const pyco_script::ir::whole_limits_t &limits = {});
// The same of a program compiled with a host of the case's own, in place of the runner's.
void build_hosted(const pyco_script::allocator_t *allocator, const ir_file_t *files, uint32_t count, const pyco_script::host::declarations_t *host, built_program_t *built);
void destroy(built_program_t *built);

// R36's constants held by their structure, every builder path of them (programs.cpp), for the IR's and codegen's
// refusal sweeps.
extern const char NODE_PATHS_TEXT[];

// The program's IR dump.
bool ir_dump(const built_program_t *built, pyco_script::core::string_builder_t *out);
// Whether the dump is `expected`, printed when it is not.
bool dumps_as(pyco_script::test::context_t *context, const built_program_t *built, const char *expected, const char *name);

// What `main` does under the runner's limits, or these: `returned 1, 2`, or `trapped with integer_overflow at 4:12`.
bool run_text(pyco_script::test::context_t *context, const built_program_t *built, const pyco_script::interpreter::limits_t &limits, pyco_script::core::string_builder_t *out);
// R7's passes on every built function, the verifier after each; false with its text in `violation`.
// Optimizes every built function, each copied first as it was built (`plain`), as the compiler does. False when a pass
// failed or an allocator refused. `without` leaves passes out, as `ir::optimize` does (008 Z4).
bool optimize_program(built_program_t *built, uint32_t without = 0);
// The plain forms an optimized program is generated with, as the compiler gives them (AQ286): every function's, or
// none at O0.
pyco_script::core::view_t<const pyco_script::ir::function_t> plain_forms(const built_program_t *built);
// How many instructions of `opcode` the program's function `name` has.
uint32_t count_operations(const built_program_t *built, const char *name, pyco_script::ir::opcode_t opcode);

// A reason that a pass has to change a function, or to leave it: a body for one of a program's two functions, `own` or
// `lent`, and how many of an operation stand in that function optimized, and optimized without the pass.
struct pass_shape_t
{
    const char *what;
    const char *function;
    const char *body;
    pyco_script::ir::opcode_t counted;
    uint32_t with;
    uint32_t without;
};

// The program that the bodies stand in: `head`, `lent`'s, `middle`, `own`'s, `end`; and what each has when the other's
// is asked of.
struct shaped_program_t
{
    const char *head;
    const char *middle;
    const char *end;
    const char *own;
    const char *lent;
};
// Each shape counted with `pass` and without it, and its program run alike at both levels.
void check_shapes(pyco_script::test::context_t *context, const shaped_program_t &program, pyco_script::core::view_t<const pass_shape_t> shapes, pyco_script::ir::pass_t pass);
// One pass on every built function, then the verifier.
bool run_pass_on(built_program_t *built, pyco_script::ir::pass_t pass);
// Whether `main` runs alike at O0 and optimized (V5, R10): run, then optimized in place, then run again, the two
// outcomes the same after as many steps and at the same depth, bytecode lacking no capability the program uses and the
// optimized program using none the built one does not (R8). Else what differs is appended to `difference`.
bool optimizes_alike(pyco_script::test::context_t *context, built_program_t *built, const pyco_script::interpreter::limits_t &limits, pyco_script::core::string_builder_t *difference);
// Whether `main` of `text` does `expected`, and does it alike optimized, printed when it does not.
bool runs_as(pyco_script::test::context_t *context, const char *text, const char *expected, const char *name);
bool runs_as(pyco_script::test::context_t *context, const char *text, const pyco_script::interpreter::limits_t &limits, const char *expected, const char *name);
// The diagnostics as `E9908 main.pyco 1:1`, one per line.
bool listing(const built_program_t *built, pyco_script::core::string_builder_t *out);
// A program of one function returning a fixed array of `length` elements listed, each `value` but the last, `last`,
// and `main` reading its first and its last after writing its second, 1 (005/07-1: `fixed_fill`'s scalar source).
bool listed_fixed_program(pyco_script::core::string_builder_t *out, uint32_t length, int32_t value, int32_t last);
