#pragma once
// tests/generator/oracle.h - the generator's oracle (plans/003 10 R1, R12): a generated program compiled through the
// resolver and the checker with `main` required, built into the IR and verified, and run alike by the IR interpreter,
// the trusting evaluator and the VM in both stack modes, at O0 and optimized, on a ladder of budgets and recursion
// limits around its own steps and depth; generated twice to the same bytes. E9909 is the one diagnostic it allows,
// and only at a function the generator marked as a pressure function. Then each of its folded twins (R15) is judged
// as a side program of its own: what the checker folds held to what the runs compute.

#include "generator/generator.h"

#include "../ir/programs.h"
#include "differential/differential.h"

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
    twins,       // a folded twin's side program: what the checker folded is not what the runs computed (R15)
    bounds,      // a function's frame or code, or the block, past codegen's bound of it (005/05 AQ136)
    refused,     // an allocator refused, which skips the program
    holds,       // the program's own check failed: an assertion trapped where no assertion trap was planted (AQ442)
    generics,    // an instance's bytecode is not its twin's written by hand (plans/006-abstraction 03 X7, R10)
    faulted,     // a constant's run broke on a fault of ours, whatever the compile reported beside it (AQ577)
    made,        // the program ran unlike itself with no constant held whole, each made by code (006/05 R16)
    host,        // its host's module was refused, or its block depends on what of the module it never names (007/07-4)
};

// How a twin's side programs ended (R15), for the census: its folded copies alike with its run, or an error of the
// checker's at both and the run that error pairs with.
enum class twin_outcome_t : uint32_t
{
    alike = 0,               // it folded, and X, the local and the run are one value
    integer_overflow,        // E0308, and the run trapped with integer_overflow
    conversion_out_of_range, // E0304, a conversion that would trap
    division_by_zero,        // E0306
    shift_out_of_range,      // E0307
    non_finite,              // E0309 at the twin's root, and the run gave an infinity or NaN
    non_finite_inside,       // E0309 inside it alone, which a run carries on from, so it is held to its engines alone
    count,
};

constexpr uint32_t TWIN_OUTCOMES = static_cast<uint32_t>(twin_outcome_t::count);

// Where an error stands, by its offset in its file: its own place, and for a struct that contains itself (E0603) the
// place of every other struct on the cycle too, which its labels give.
struct error_place_t
{
    uint32_t code;
    uint32_t offset;
};

struct oracle_report_t
{
    oracle_check_t check;
    uint32_t code;                                // the diagnostic's, for `diagnostic`
    uint32_t errors;                              // for `diagnostic`, the errors the compile gave, the code's among them
    pyco_script::core::array_t<uint32_t> codes;   // for `diagnostic`, each of those errors' codes once
    pyco_script::core::array_t<error_place_t> places; // and where each of them stands
    bool pressure_limited;                        // E9909 at a pressure function, which passes
    bool left_out;                                // optimized without one of 008/02's passes (Z4)
    pyco_script::ir::trap_t trap;                 // the O0 run's trap, `none` when it returned
    uint64_t steps;                               // the O0 run's
    uint32_t deepest;                             // the O0 run's
    uint32_t frame_most;                          // the largest frame codegen made, at O0
    double bound_most[3];                         // the most of its bound a frame, a code and a block took (AQ136)
    uint32_t runs;                                // runs held to each other, the ladder's included
    bool capped;                                  // an interpreter run its cap ended (AQ198), passed over as refused
    pyco_script::differential::input_work_t work; // the program's work, every run of it on one count a side (AQ200)
    bool work_capped;                             // a run that work ended, passed over as refused
    bool unpaid;                                  // a run its unpaid work ended (AQ201), passed over as refused
    pyco_script::core::array_t<uint64_t> results; // the O0 run's, when it returned
    uint32_t twin_types[pyco_script::ir::TYPE_COUNT];
    uint32_t twin_outcomes[TWIN_OUTCOMES];
    uint32_t constants_trapped;                 // Q11's constants met E1802, each held to its call's run (R11)
    uint32_t constants_unrun;                   // 1 where E9909 kept that run from being made, its marked runs alone made (AQ782)
    uint32_t constants_limited;                 // and those met E9903 for their work, each held to its call's (AQ593)
    uint64_t constant_steps;                    // its constants' runs' steps at compile time, summed (006/05 R4)
    pyco_script::drawn_module::writings_t wrote; // by its module's functions, in the VM's last run of them (AQ775)
    uint32_t made;                              // 1 when it was held to itself with no constant held whole (006/05 R16)
    pyco_script::core::string_builder_t detail; // what failed, for the report
};

// A fault the oracle's own case injects, so each check is seen to report what it is there for: a run's results changed
// where a check compares them. (E9909 at a function no one marked is the case's own, a program with its marks cleared.)
enum class oracle_fault_t : uint32_t
{
    none = 0,
    ladder_results,    // the ladder's interpreter run, a result bit flipped
    optimized_results, // the optimized interpreter run, a result bit flipped
    constant_trap,     // a Q11 constant's E1802 read as naming another trap than it does
    constant_place,    // a trapped Q11 constant's own marker written before its assertion, not after it (AQ498)
    constant_limit,    // the run of a Q11 constant's call that met E9903 read as having done nothing (AQ593)
    made_results,      // the interpreter's run with no constant held whole, a result bit flipped
    host_told,         // what its host was told by the optimized program's run forgotten (AQ768)
};

const char *oracle_check_name(oracle_check_t check);
// A report with nothing in it yet, its arrays and detail on `allocator`.
oracle_report_t empty_report(const pyco_script::allocator_t *allocator);
const char *twin_outcome_name(twin_outcome_t outcome);
// A case that draws its programs has one in this many judged with `made`. A program that holds a constant whole is
// among the longest to judge, so with every one judged twice 400 programs took 56 s on `release`, and 22 s before.
constexpr uint32_t MADE_EVERY = 4;
// Judges `program` into `report`, whose `detail` takes `allocator` and which the caller destroys. With `made`, one
// whose block holds a constant whole is judged again with none held, each made by code (006/05 R16).
void judge(const pyco_script::allocator_t *allocator, const pyco_script::generator::program_t *program, oracle_report_t *report, oracle_fault_t fault = oracle_fault_t::none, bool made = true);
void destroy(oracle_report_t *report);
// Judges one folded twin of `type` (R15), its two copies `literal` and `opaque`, into `report`, as judge() does each
// of a program's: its folded side program compiled and run, X, the local and the opaque twin's run one value; or an
// error at both copies alike, and the opaque twin alone run to the trap it pairs with. A failure is `twins`, its detail
// the side program in the corpus's form (`# twins: T`); else its outcome is counted.
void judge_twin(const pyco_script::allocator_t *allocator, pyco_script::ir::type_t type, pyco_script::core::string_view_t literal, pyco_script::core::string_view_t opaque, oracle_report_t *report);
// One input of the generator's fuzz (R6, R13): `data`'s bytes seed the generator, which draws a program into `program`
// under a mask of its own, and the oracle judges it into `report`, one in MADE_EVERY with `made`, by the bytes; the
// caller destroys both. The step is pure, so the same bytes are the same program and the same verdict, for the suite's
// loop and for a coverage-guided engine alike.
// False when an allocator refused the program.
bool fuzz_one(const pyco_script::allocator_t *allocator, const uint8_t *data, size_t size, pyco_script::generator::program_t *program, oracle_report_t *report);
// Whether two reports fail alike, for the reducer: the same check, and for a diagnostic the same code.
bool fails_alike(const oracle_report_t *first, const oracle_report_t *second);
