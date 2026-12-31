#pragma once
// tests/codegen/programs.h - programs for the codegen suite's cases (programs.cpp): compiled and built into the IR by
// the IR suite's helpers (ir/programs.h), generated into bytecode, and run by the bytecode evaluator against the IR
// interpreter, the two compared by interpreter::same's rule (plans/003 07 R10).

#include "cases.h"

#include "../ir/programs.h"
#include "differential/differential.h"
#include "evaluator/evaluator.h"

#include <pyco-script/src/codegen/codegen.h>

// Generates the built program's IR into `program`, under `options`; a fault's text goes to `message`. Codegen's
// diagnostics go to a list of their own, the program's being finished once its IR is built, and are appended to
// `listed`, when given, as ir/programs.h's listing() writes them.
pyco_script::codegen::generated_t generate_bytecode(pyco_script::test::context_t *context, built_program_t *built, const pyco_script::codegen::options_t &options, pyco_script::bytecode::verified_program_t *program, pyco_script::core::string_builder_t *message,
                                                    pyco_script::core::string_builder_t *listed = nullptr);
// Whether `main` ends alike on the bytecode the IR generates, by the evaluator, and on the IR, by the interpreter, by
// differential::run_alike: generated twice to the same bytes on allocators whose fresh bytes differ, and without debug
// info to the same code (R7, R8), then run and held by differential::same's rule. Else what differs is appended to
// `difference`. The bytecode is kept in `kept`, when given, which the caller destroys.
bool bytecode_runs_alike(pyco_script::test::context_t *context, built_program_t *built, const pyco_script::interpreter::limits_t &limits, pyco_script::core::string_builder_t *difference, pyco_script::bytecode::verified_program_t *kept = nullptr, pyco_script::codegen::placing_t placing = pyco_script::codegen::placing_t::cheaper);
// Whether `text`'s `main` ends alike on bytecode and on the IR, at O0 and optimized, and its bytecode at both names its
// functions alike (differential::named_alike), under `limits`; printed when not.
bool runs_alike(pyco_script::test::context_t *context, const char *text, const pyco_script::interpreter::limits_t &limits, const char *name);
bool runs_alike(pyco_script::test::context_t *context, const char *text, const char *name);
// The same, its optimized functions allocated by one way alone (plans/008-speed 01 L20).
bool runs_alike(pyco_script::test::context_t *context, const char *text, pyco_script::codegen::placing_t placing, const char *name);
// The same, its constants held whole within `whole` (ir.h's `whole_limits_t`), a limit of 0 the IR's own.
bool runs_alike(pyco_script::test::context_t *context, const char *text, const pyco_script::ir::whole_limits_t &whole, const char *name);
// The bytecode's disassembly, of `text` at O0 or optimized, is `expected`; printed when it is not. A case of this one
// and the next looks at a function's own code, so each call stands as it was written (plans/008-speed 03 I).
bool disassembles_as(pyco_script::test::context_t *context, const char *text, bool optimized, const char *expected, const char *name);
// How many instructions of `opcode` `text`'s bytecode holds, at O0 or optimized, or UINT32_MAX when it was not
// generated: `move`'s are the parallel moves coalescing left.
uint32_t opcodes_in(pyco_script::test::context_t *context, const char *text, bool optimized, pyco_script::bytecode::opcode_t opcode, pyco_script::codegen::placing_t placing = pyco_script::codegen::placing_t::cheaper);
// Whether generating `text`, its one file main.pyco, with `main` required when `entry`, at O0 or optimized, under
// `options`, ends as `expected` with codegen's diagnostics listed as `listed`; printed when not. A program generated is
// run alike on bytecode too.
bool generates_as(pyco_script::test::context_t *context, const char *text, bool entry, bool optimized, const pyco_script::codegen::options_t &options, pyco_script::codegen::generated_t expected, const char *listed, const char *name);
