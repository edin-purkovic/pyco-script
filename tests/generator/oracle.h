#pragma once
// tests/generator/oracle.h - the generator's oracle (plans/003 10 R1, R12): a generated program compiled through the
// resolver and the checker with `main` required, built into the IR and verified, and run alike by the IR interpreter,
// the trusting evaluator and the VM in both stack modes, at O0 and optimized, on a ladder of budgets and recursion
// limits around its own steps and depth; generated twice to the same bytes. E9909 is the one diagnostic it allows,
// and only at a function the generator marked as a pressure function.

#include "generator/generator.h"

#include "../ir/programs.h"

// Which check a program failed; `none` when it passed.
enum class oracle_check_t : uint32_t
{
    none = 0,
    diagnostic,  // the compiler reported an error, or E9909 at another function
    unsupported, // the checker ended `unsupported` on what the generator emits
    verifier,    // the IR's verifier refused the built or optimized IR
    passes,      // a pass broke the IR
    interpreter, // the interpreter could not run it
    optimized,   // the optimized IR ran unlike the built
    bytecode,    // codegen's two generations differed, or the evaluator or the VM ran unlike the IR
    ladder,      // a run under a budget or a recursion limit of the ladder ran unlike the others
    refused,     // an allocator refused, which skips the program
};

struct oracle_report_t
{
    oracle_check_t check;
    uint32_t code;                       // the diagnostic's, for `diagnostic`
    bool pressure_limited;               // E9909 at a pressure function, which passes
    pyco::ir::trap_t trap;               // the O0 run's trap, `none` when it returned
    uint64_t steps;                      // the O0 run's
    uint32_t deepest;                    // the O0 run's
    uint32_t frame_most;                 // the largest frame codegen made, at O0
    uint32_t runs;                       // runs held to each other, the ladder's included
    pyco::core::string_builder_t detail; // what failed, for the report
};

// A fault the oracle's own case injects, so each check is seen to report what it is there for: a run's results changed
// where a check compares them. (E9909 at a function no one marked is the case's own, a program with its marks cleared.)
enum class oracle_fault_t : uint32_t
{
    none = 0,
    ladder_results,    // the ladder's interpreter run, a result bit flipped
    optimized_results, // the optimized interpreter run, a result bit flipped
};

const char *oracle_check_name(oracle_check_t check);
// Judges `program` into `report`, whose `detail` takes `allocator` and which the caller destroys.
void judge(const pyco::allocator_t *allocator, const pyco::generator::program_t *program, oracle_report_t *report, oracle_fault_t fault = oracle_fault_t::none);
void destroy(oracle_report_t *report);
// One input of the generator's fuzz (R6, R13): `data`'s bytes seed the generator, which draws a program into `program`
// under a mask of its own, and the oracle judges it into `report`; the caller destroys both. The step is pure, so the
// same bytes are the same program and the same verdict, for the suite's loop and for a coverage-guided engine alike.
// False when an allocator refused the program.
bool fuzz_one(const pyco::allocator_t *allocator, const uint8_t *data, size_t size, pyco::generator::program_t *program, oracle_report_t *report);
// Whether two reports fail alike, for the reducer: the same check, and for a diagnostic the same code.
bool fails_alike(const oracle_report_t *first, const oracle_report_t *second);
