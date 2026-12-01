// tests/semantic/compile_time_tests.cpp - the walk a constant's computation makes (18, plans/006-abstraction 04
// R14 to R17): bodies and signatures checked by need, at the walk's early times as at their phases, each judged as
// it would be there; the cycles through a function's body or a record's layout, one E0210 by the one rule. The
// examples of 18 are the spec suite's; these hold what no example shows.

#include "cases.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void early_checks_are_judged_as_late_ones(test::context_t *context)
{
    // R17: a body the walk checks before containment has laid the records out, reached through a field's length,
    // judges what it writes as phase 13 would: an optional of a struct 63 deep is E9918, a fixed array of a large
    // struct E9915, each at the type written, the same report with the body checked early and late. And a body that
    // holds the record whose field's length it computes is E0210 at the field, the cycle's first member.
    static char chain[4096];
    uint32_t at = static_cast<uint32_t>(snprintf(chain, sizeof chain, "s0 :: struct { x int }\n"));
    for (uint32_t level = 1; level < 64; level++)
    {
        at += static_cast<uint32_t>(snprintf(chain + at, sizeof chain - at, "s%u :: struct { a s%u }\n", level, level - 1));
    }
    static char texts[4][8192];
    snprintf(texts[0], sizeof texts[0], "%sholder :: struct { cells [N]int }\nN :: deep()\ndeep :: function() int {\n    held := ?s63{}\n    return 0\n}\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", chain);
    snprintf(texts[1], sizeof texts[1], "%sholder :: struct { cells [3]int }\nN :: 3\ndeep :: function() int {\n    held := ?s63{}\n    return 0\n}\nmain :: function() int {\n    return holder{}.cells.length() + deep()\n}\n", chain);
    snprintf(texts[2], sizeof texts[2], "big :: struct { a [1000000]int }\nholder :: struct { cells [N]int }\nN :: wide()\nwide :: function() int {\n    held := [600]big{}\n    return 0\n}\nmain :: function() int {\n    return holder{}.cells.length()\n}\n");
    snprintf(texts[3], sizeof texts[3], "big :: struct { a [1000000]int }\nholder :: struct { cells [3]int }\nN :: 3\nwide :: function() int {\n    held := [600]big{}\n    return 0\n}\nmain :: function() int {\n    return holder{}.cells.length() + wide()\n}\n");
    const program_case_t PROGRAMS[] = {
        _one("an optional 65 deep in a body a field's length reaches", texts[0], "E9918 main.pyco:68 `?s63`\n"),
        _one("an optional 65 deep in a body phase 13 checks", texts[1], "E9918 main.pyco:68 `?s63`\n"),
        _one("a fixed array past 2^31 bytes in a body a field's length reaches", texts[2], "E9915 main.pyco:5 `[600]big`\n"),
        _one("a fixed array past 2^31 bytes in a body phase 13 checks", texts[3], "E9915 main.pyco:5 `[600]big`\n"),
        _one("the cycle through a layout",
             "buffer :: struct { data [N]int }\n\nN :: fill()\n\nfill :: function() int {\n    held := buffer{}\n    return held.data.length()\n}\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `data`\n  label main.pyco:3 `N` in the cycle\n  label main.pyco:5 `fill` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instance_in_a_cycle_is_e0210(test::context_t *context)
{
    // AQ473 (R14, AQ472's condition e): an instance needed while its own fields are being typed is in a cycle, E0210
    // by the one rule at the cycle's first member in program order, as 09's `holder` is; a length that is another
    // instance's default, with no cycle, compiles.
    const program_case_t PROGRAMS[] = {
        _one("a struct's length its own default", "holder :: struct { cells [N]int, size int = 4 }\n\nN :: holder{}.size\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n"),
        _one("an instance's length its own default, the generic first", "box[T] :: struct { cells [N]T, size int = 4 }\n\nN :: box[int]{}.size\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n"),
        _one("an instance's length its own default, the constant first", "N :: box[int]{}.size\n\nbox[T] :: struct { cells [N]T, size int = 4 }\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `N`\n  label main.pyco:3 `cells` in the cycle\n"),
        _one("a length no parameter's, its own default", "box[T] :: struct { cells [N]int, size int = 4 }\n\nN :: box[int]{}.size\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `cells`\n  label main.pyco:3 `N` in the cycle\n"),
        _one("an instance's layout through a function", "box[T] :: struct { data [N]T }\n\nN :: fill()\n\nfill :: function() int {\n    held := box[int]{}\n    return held.data.length()\n}\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `data`\n  label main.pyco:3 `N` in the cycle\n  label main.pyco:5 `fill` in the cycle\n"),
        _one("a length another instance's default", "box[T] :: struct { cells [N]T, size int = 4 }\n\nsized[T] :: struct { size int = 3 }\n\nN :: sized[int]{}.size\n\nmain :: function() int {\n    return box[int]{}.cells.length() + N\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// The module constant `name` of a compiled program's root file; 0 when there is none.
static semantic::symbol_t _constant_named(const compiled_program_t *compiled, const char *name)
{
    const semantic::model_t *model = &compiled->model;
    for (uint32_t symbol = model->first_declared; symbol < model->symbols.count; symbol++)
    {
        const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
        if (row.kind != semantic::symbol_kind_t::constant || row.file != 0)
        {
            continue;
        }
        const syntax::tree_t *tree = core::at(&compiled->program.files, row.file);
        core::string_view_t written = source::text(&compiled->registry, syntax::range(tree, row.name_node));
        if (written.length == strlen(name) && memcmp(written.data, name, written.length) == 0)
        {
            return {symbol};
        }
    }
    return {0};
}

void module_constants_run_their_calls(test::context_t *context)
{
    // A module constant's expression that calls runs at compile time (18, plans/006-abstraction 04 R4, R18), its value
    // the call's at run time: an integer, a float bit for bit, a string, a struct passed in, a generic's instance, and
    // a constant that reads another's run. The checker reads it back by its type (R4's way back).
    struct ran_t
    {
        const char *name;
        const char *text;
        const char *constant;
        uint64_t bits;       // a scalar's
        const char *string;  // or a string's text
    };
    const ran_t RUNS[] = {
        {"an integer", "N :: square(5)\n\nsquare :: function(x int) int {\n    return x * x\n}\n\nmain :: function() int {\n    return N\n}\n", "N", 25, nullptr},
        {"a float bit for bit", "HALF :: halve(6.5)\n\nhalve :: function(x float) float {\n    return x / 3.0\n}\n\nmain :: function() int {\n    return int(HALF)\n}\n", "HALF", 0x400aaaabull, nullptr},
        {"a string built in a loop", "WORD :: repeat(\"py\", 3)\n\nrepeat :: function(word string, times int) string {\n    made := \"\"\n    for _ in 0 ..< times {\n        made = made + word\n    }\n    return made\n}\n\nmain :: function() int {\n    return WORD.length()\n}\n", "WORD", 0, "pypypy"},
        {"a struct passed in", "point :: struct { x int, y int }\n\nSUM :: add(point{ .x = 3, .y = 4 })\n\nadd :: function(p point) int {\n    return p.x + p.y\n}\n\nmain :: function() int {\n    return SUM\n}\n", "SUM", 7, nullptr},
        {"a generic's instance", "empty :: function[T]() ?T {\n    return none\n}\n\nN :: if empty[int]() == none then 1 else 2\n\nmain :: function() int {\n    return N\n}\n", "N", 1, nullptr},
        // At the walk's early times: a constant a field's length needs, before the fields' phase, through a generic's
        // instance; one an alias's target and a distinct type's base need, before the methods' phase, finding its
        // receiver's method (R17: the methods collected at the first check that needs them).
        {"a field's length, through an instance", "holder :: struct { cells [N]int }\n\nempty :: function[T]() ?T {\n    return none\n}\n\nN :: if empty[int]() == none then 1 else 2\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", "N", 1, nullptr},
        {"an alias's length, through a method", "cells :: [N]int\n\nN :: tally()\n\npoint :: struct { x int = 2 }\n\npoint.get :: function() int {\n    return this.x\n}\n\ntally :: function() int {\n    return point{}.get()\n}\n\nmain :: function() int {\n    return cells{}.length()\n}\n", "N", 2, nullptr},
        {"a distinct type's length, through a method", "cells :: distinct [N]int\n\nN :: tally()\n\npoint :: struct { x int = 2 }\n\npoint.get :: function() int {\n    return this.x\n}\n\ntally :: function() int {\n    return point{}.get()\n}\n\nmain :: function() int {\n    _held := cells{}\n    return N\n}\n", "N", 2, nullptr},
        // Every kind on the way back (R4), each read by a constant the checker folds from the run's value: a struct's
        // field and its string's length, an array's element and length, an optional's value and its absence, a
        // fixed array's element, a vector's component, a map's length, a payload enum's case by its tag.
        {"a struct", "pair :: struct { name string, count int }\n\nP :: make()\n\nmake :: function() pair {\n    return pair{ .name = \"ab\", .count = 3 }\n}\n\nX :: P.name.length() + P.count\n\nmain :: function() int {\n    return X\n}\n", "X", 5, nullptr},
        {"an array", "squares :: function(count int) []int {\n    result := []int{}\n    for index in 0 ..< count {\n        result.push(index * index)\n    }\n    return result\n}\n\nSQUARES :: squares(8)\n\nX :: SQUARES[7] + SQUARES.length()\n\nmain :: function() int {\n    return X\n}\n", "X", 57, nullptr},
        {"an optional, present and absent", "find :: function(n int) ?int {\n    if n > 2 {\n        return n\n    }\n    return none\n}\n\nA :: find(5)\n\nB :: find(1)\n\nX :: (A ?? 0) + (B ?? 100)\n\nmain :: function() int {\n    return X\n}\n", "X", 105, nullptr},
        {"a fixed array and a vector", "grid :: function() [3]int {\n    made := [3]int{}\n    made[1] = 7\n    return made\n}\n\nGRID :: grid()\n\nAXIS :: axis()\n\naxis :: function() vec3 {\n    return vec3{ .x = 1.0, .y = 2.0, .z = 3.0 }\n}\n\nX :: GRID[1] + int(AXIS.z)\n\nmain :: function() int {\n    return X\n}\n", "X", 10, nullptr},
        {"a map", "counts :: function() [string: int] {\n    made := [\"a\": 1]\n    made[\"b\"] = 2\n    return made\n}\n\nCOUNTS :: counts()\n\nX :: COUNTS.length()\n\nmain :: function() int {\n    return X\n}\n", "X", 2, nullptr},
        {"a payload enum's case", "shape :: enum { circle(radius int), square(side int, extra int), empty }\n\nmake :: function() shape {\n    return shape.square(4, 5)\n}\n\nS :: make()\n\nX :: S is .square(_, _)\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        // The reading's findings (006-04-1-reading): a distinct type's scalar (AQ479), a script type's method, `math`
        // and `strings` (the plan's owed calls), an inline function as an argument (AQ480), and a string near the
        // memory limit returned, its copy counted once (AQ481).
        {"a distinct type's value (AQ479)", "meters :: distinct float\n\nfar :: function() meters {\n    return meters(2.5)\n}\n\nFAR :: far()\n\nmain :: function() int {\n    return int(float(FAR))\n}\n", "FAR", 0x40200000ull, nullptr},
        {"a script type's method", "square :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\nSEED :: square{ .side = 3 }\n\nAREA :: SEED.area()\n\nmain :: function() int {\n    return AREA\n}\n", "AREA", 9, nullptr},
        {"math", "import math\n\nROOT :: math.sqrt(4.0)\n\nmain :: function() int {\n    return int(ROOT)\n}\n", "ROOT", 0x40000000ull, nullptr},
        {"strings", "import strings\n\nSHOUT :: strings.to_upper(\"pyco\") + strings.repeat(\"!\", 2)\n\nmain :: function() int {\n    return SHOUT.length()\n}\n", "SHOUT", 0, "PYCO!!"},
        {"an inline function as an argument (AQ480)", "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\nADDED :: apply(5, function(value int) int { return value + 1 })\n\nmain :: function() int {\n    return ADDED\n}\n", "ADDED", 6, nullptr},
        // AQ486: an interface's member with no parameter, a block whose signatures hold no mode, laid out with room.
        {"an interface value in a run (AQ486)", "shape :: interface { area :: function() int }\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\ncircle :: struct { radius int }\n\n"
                                                "circle.area :: function() int {\n    return this.radius * LIMIT\n}\n\nmeasure :: function(given shape) int {\n    return given.area()\n}\n\nLIMIT :: measure(square{ .side = 3 })\n\n"
                                                "main :: function() (int, int) {\n    return LIMIT, measure(circle{ .radius = 2 })\n}\n",
         "LIMIT", 9, nullptr},
        {"a constant of another's run", "SUM :: twice(3)\n\nTOTAL :: SUM * twice(SUM)\n\ntwice :: function(n int) int {\n    return n + n\n}\n\nmain :: function() int {\n    return TOTAL\n}\n", "TOTAL", 72, nullptr},
    };
    // Each program twice: as the drivers compile it, every growth's verification held equal to one from nothing; and
    // in the test mode, its block laid out anew at every growth, so nothing points into it across one (R19).
    uint32_t rows = 0;
    for (uint32_t index = 0; index < 2 * PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const ran_t &run = RUNS[index % PYCO_SCRIPT_COUNT_OF(RUNS)];
        bool anew = index >= PYCO_SCRIPT_COUNT_OF(RUNS);
        const program_file_t files[] = {{"main.pyco", run.text}};
        compiled_program_t compiled = {};
        grown_counts_t counts = {};
        if (anew)
        {
            compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = true, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, &compiled, &counts);
        }
        else
        {
            compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        }
        semantic::symbol_t constant = _constant_named(&compiled, run.constant);
        bool same = lists_as(context, &compiled, "", run.name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0;
        semantic::value_t value = same ? semantic::symbol(&compiled.model, constant).value : semantic::value_t{0};
        if (same && run.string != nullptr)
        {
            core::string_view_t text = semantic::string_constant(&compiled.model, value);
            same = text.length == strlen(run.string) && memcmp(text.data, run.string, text.length) == 0;
        }
        else if (same)
        {
            same = semantic::constant(&compiled.model, value).bits == run.bits;
        }
        // In the test mode, every growth a layout anew.
        same = same && (!anew || (counts.extended == 0 && counts.laid_out > 0));
        if (!same)
        {
            printf("`%s`%s ends %u, its constant %s %s (laid out %u, extended %u)\n", run.name, anew ? " in the test mode" : "", static_cast<uint32_t>(compiled.model.status), run.constant,
                   constant._value != 0 ? "not the call's value" : "not found", counts.laid_out, counts.extended);
            test::fail_at(context, __FILE__, __LINE__, run.name);
        }
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, 2 * PYCO_SCRIPT_COUNT_OF(RUNS));
}

void a_growth_not_whole_spends_the_compile_time_program(test::context_t *context)
{
    // plans/006-abstraction 04 R3 (b): a growth that does not end whole, here a fault planted at the first, spends the
    // compile-time program: the compile ends `faulted`, and every later run ends its constant in error quietly, so the
    // trap the third would report is not, and nothing is reported. Unplanted, the third reports its trap. (A limit
    // beneath a run is held by the IR suite's `a_limit_beneath_a_run_is_reported_once`, a refusal by the spec suite's
    // sweep, `compile_time_runs_end_refused_at_any_allocation`.)
    const char *text = "A :: twice(1)\n\nB :: twice(2)\n\nC :: halve(B - 4)\n\ntwice :: function(n int) int {\n    return n + n\n}\n\nhalve :: function(n int) int {\n    return 8 / n\n}\n\n"
                       "main :: function() int {\n    return A + B + C\n}\n";
    const program_file_t files[] = {{"main.pyco", text}};
    compiled_program_t compiled = {};
    grown_counts_t counts = {};
    compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 1}, &compiled, &counts);
    PYCO_SCRIPT_CHECK(context, compiled.checked && compiled.model.status == semantic::status_t::faulted && diagnostics::count(&compiled.diagnostics) == 0);
    destroy_program(&compiled);
    compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, &compiled, &counts);
    PYCO_SCRIPT_CHECK(context, compiled.checked && compiled.model.status == semantic::status_t::failed && diagnostics::count(&compiled.diagnostics) == 1 &&
                                   diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::e1802);
    destroy_program(&compiled);
}

void a_member_past_the_figure_in_a_growth_is_e9913(test::context_t *context)
{
    // plans/006-abstraction 04 R3 (b), the ruling of 2026-12-01: an interface first met in a growth has its members'
    // signatures interned after the program's standing signatures, so past the member call's figure the compile-time
    // program passes a limit the final program, its members' signatures first, does not: E9913 at the constant's
    // expression, its note naming the constant's compile-time program, once. The figure is a test's bound here, 2:
    // the first run interns three function values' signatures, the second meets an interface.
    const char *text = "apply1 :: function(v int, f function(int) int) int {\n    return f(v)\n}\n\n"
                       "apply2 :: function(v int, f function(int, int) int) int {\n    return f(v, v)\n}\n\n"
                       "apply3 :: function(v int, f function(bool) int) int {\n    return f(true) + v\n}\n\n"
                       "A :: apply1(1, function(x int) int { return x }) + apply2(2, function(x int, y int) int { return x + y }) + apply3(3, function(b bool) int { return if b then 1 else 0 })\n\n"
                       "shape :: interface {\n    area :: function() int,\n}\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\n"
                       "measure :: function(held shape) int {\n    return held.area()\n}\n\nB :: measure(square{ .side = 3 })\n\nmain :: function() int {\n    return A + B\n}\n";
    const program_file_t files[] = {{"main.pyco", text}};
    compiled_program_t compiled = {};
    grown_counts_t counts = {};
    compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 2, .fault_at_growth = 0}, &compiled, &counts);
    PYCO_SCRIPT_CHECK(context, compiled.checked && lists_as(context, &compiled, "E9913 main.pyco:29 `measure(square{ .side = 3 })`\n  note in the constant's compile-time program\n", "a member past the figure"));
    destroy_program(&compiled);
    // With the member call's own figure, the same program compiles.
    compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, &compiled, &counts);
    PYCO_SCRIPT_CHECK(context, compiled.checked && lists_as(context, &compiled, "", "a member within the figure") && compiled.model.status == semantic::status_t::compiled);
    destroy_program(&compiled);
}

// The one error a compilation reports, at `line`, its code `code` and its one note the constant's compile-time
// program's.
static bool _compile_time_limit(const compiled_program_t *compiled, diagnostics::code_t code, uint32_t line)
{
    uint32_t errors = 0;
    bool found = false;
    for (uint32_t index = 0; index < diagnostics::count(&compiled->diagnostics); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled->diagnostics, index);
        if (shown.severity != diagnostics::severity_t::error)
        {
            continue;
        }
        errors++;
        found = shown.code == code && source::position(&compiled->registry, shown.range.start).line == line && shown.notes.count == 1 &&
                core::equal(shown.notes.data[0], core::text("in the constant's compile-time program"));
    }
    return errors == 1 && found;
}

void a_constants_expression_meets_a_functions_limits(test::context_t *context)
{
    // plans/006-abstraction 04 R3 (b), the auditor's ruling of 2026-12-01: a constant's expression that calls is
    // compiled for its run as a function of no parameters, so a function's limits hold for it, reported once, by the
    // walk, at the expression, its note naming the constant's compile-time program; the final program, whose constant
    // is its value, never meets them. E9909: an outer call's 199 arguments live while an inner call's 200 are made.
    // E9916: two values of a 2^30-byte struct live at once. E9917: 170 calls nested, each holding 199 struct values
    // live while the next is made. (E9910 needs parameters or results the made function cannot have; E9908 and E9912
    // are a function's too, the design note's list giving why no case reaches them.)
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("wide :: function("));
    for (uint32_t index = 0; index < 200; index++)
    {
        written = written && core::append(&text, core::text(index > 0 ? ", p" : "p")) && core::append_unsigned(&text, index) && core::append(&text, core::text(" int"));
    }
    written = written && core::append(&text, core::text(") int {\n    return p0 + p199\n}\n\none :: function(v int) int {\n    return v\n}\n\nN :: wide("));
    for (uint32_t index = 0; index < 199; index++)
    {
        written = written && core::append(&text, core::text("one(")) && core::append_unsigned(&text, index) && core::append(&text, core::text("), "));
    }
    written = written && core::append(&text, core::text("wide("));
    for (uint32_t index = 0; index < 200; index++)
    {
        written = written && core::append(&text, core::text(index > 0 ? ", one(" : "one(")) && core::append_unsigned(&text, index) && core::append(&text, core::text(")"));
    }
    written = written && core::append(&text, core::text("))\n\nmain :: function() int {\n    return N\n}\n")) && core::append_byte(&text, '\0');
    // E9917's: 170 levels, each `take` of 199 struct values and the level below.
    core::string_builder_t nested = {.bytes = {.allocator = context->allocator}};
    written = written && core::append(&nested, core::text("s :: struct { x int }\n\ntake :: function("));
    for (uint32_t index = 0; index < 200; index++)
    {
        written = written && core::append(&nested, core::text(index > 0 ? ", p" : "p")) && core::append_unsigned(&nested, index) && core::append(&nested, core::text(" s"));
    }
    written = written && core::append(&nested, core::text(") s {\n    return p199\n}\n\nN :: "));
    for (uint32_t level = 0; level < 170; level++)
    {
        written = written && core::append(&nested, core::text("take("));
        for (uint32_t index = 0; index < 199; index++)
        {
            written = written && core::append(&nested, core::text("s{ .x = 1 }, "));
        }
    }
    written = written && core::append(&nested, core::text("s{ .x = 1 }"));
    for (uint32_t level = 0; level < 170; level++)
    {
        written = written && core::append(&nested, core::text(")"));
    }
    written = written && core::append(&nested, core::text(".x\n\nmain :: function() int {\n    return N\n}\n")) && core::append_byte(&nested, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    struct limited_t
    {
        const char *name;
        const char *text;
        diagnostics::code_t code;
        uint32_t line;
    };
    const limited_t LIMITED[] = {
        {"E9909, registers", text.bytes.data, diagnostics::code_t::e9909, 9},
        {"E9916, the frame's memory", "big :: struct { cells [134217728]int64 }\n\npick :: function(first big, second big) int {\n    return int(first.cells[0] + second.cells[1])\n}\n\nN :: pick(big{}, big{})\n\nmain :: function() int {\n    return N\n}\n",
         diagnostics::code_t::e9916, 7},
        {"E9917, struct values live at once", nested.bytes.data, diagnostics::code_t::e9917, 7},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LIMITED); index++)
    {
        const program_file_t files[] = {{"main.pyco", LIMITED[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        if (!(compiled.checked && compiled.model.status == semantic::status_t::failed && _compile_time_limit(&compiled, LIMITED[index].code, LIMITED[index].line)))
        {
            printf("`%s` ends %u with %u diagnostics\n", LIMITED[index].name, static_cast<uint32_t>(compiled.model.status), diagnostics::count(&compiled.diagnostics));
            test::fail_at(context, __FILE__, __LINE__, LIMITED[index].name);
        }
        destroy_program(&compiled);
    }
    core::destroy(&text.bytes);
    core::destroy(&nested.bytes);
}

// A run reserving `count` elements, after a run 1,000 calls deep that holds a `[64]int` in each frame when `deep`.
static void _edge_text(char *text, size_t size, uint32_t count, bool deep)
{
    snprintf(text, size,
             "%sbig :: function() int {\n    made := []int{}\n    made.reserve(%u)\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N%s\n}\n",
             deep ? "deep :: function(depth int) int {\n    held := [64]int{}\n    held[0] = depth\n    if depth == 0 {\n        return held[0]\n    }\n    return deep(depth - 1) + held[0]\n}\n\nD :: deep(1000)\n\n" : "",
             count, deep ? " + D" : "");
}

// A reserve of `count` at the bottom of 300 frames, each holding a `[64]int`: past the first chunk of frames' memory.
static void _step_text(char *text, size_t size, uint32_t count)
{
    snprintf(text, size, "deep :: function(depth int) int {\n    held := [64]int{}\n    held[0] = depth\n    if depth == 0 {\n        made := []int{}\n        made.reserve(%u)\n        return made.length()\n    }\n    return deep(depth - 1) + held[0]\n}\n\nN :: deep(300)\n\nmain :: function() int {\n    return N\n}\n", count);
}

// A tree grown `times` over by a run, each node's children `kids` of the one before: one each nests two levels a
// time, two each share one node twice (its storage the context's, unfolded on the way back).
static void _grow_text(char *text, size_t size, const char *kids, uint32_t times)
{
    snprintf(text, size, "node :: struct { kids []node }\n\ngrow :: function(times int) node {\n    made := node{}\n    for _ in 0 ..< times {\n        made = node{ .kids = %s }\n    }\n    return made\n}\n\nTREE :: grow(%u)\n\nmain :: function() int {\n    return TREE.kids.length()\n}\n", kids, times);
}

void runs_end_at_their_limits(test::context_t *context)
{
    // A run's ends besides its value (18, R4, R5, R8, R18): a trap is E1802 at the constant's call toward it, or at
    // the trapping operation, as a run places it, when it is the expression's own; a limit is E9903 at the constant's
    // expression, naming it, once a compile, nothing made after it: the steps, the depth, the memory the run makes
    // (its context's count, R6) or its value's copy unfolds on the way back (shared storage, small in the context),
    // and a value nested past E9907's 256 levels. A value at the nesting bound comes back. A closure holding an error
    // leaves the constant in error quietly, the error reported where it stands (R1).
    static char texts[9][1024];
    _grow_text(texts[0], sizeof texts[0], "[made, made]", 60);
    // The memory limit's edge (AQ476): `reserve(count)` takes exactly `count` elements' room (09), and the first state,
    // its first chunk of frames' memory among it, counts nothing, so 2^24 elements fit and one more does not; the same
    // two numbers after a run that grew the context's stacks and frames' memory, which each run gives back, so the
    // limit is the program's alone. Past the first chunk, frames holding more than 64 KiB take 65,536 a chunk, and
    // the frame records' growth from 16 to 512 its 496: a reserve at the bottom of 300 frames each holding a `[64]int`
    // fits 2^24 - 66,032.
    _edge_text(texts[3], sizeof texts[3], 16777216, false);
    _edge_text(texts[4], sizeof texts[4], 16777217, false);
    _edge_text(texts[5], sizeof texts[5], 16777216, true);
    _edge_text(texts[6], sizeof texts[6], 16777217, true);
    _step_text(texts[7], sizeof texts[7], 16711184);
    _step_text(texts[8], sizeof texts[8], 16711185);
    _grow_text(texts[1], sizeof texts[1], "[made]", 128);
    _grow_text(texts[2], sizeof texts[2], "[made]", 127);
    const program_case_t PROGRAMS[] = {
        _one("a trap in a callee", "first_of :: function(values []int) int {\n    return values[0]\n}\n\nFIRST :: first_of([]int{})\n\nmain :: function() int {\n    return FIRST\n}\n", "E1802 main.pyco:5 `first_of([]int{})`\n"),
        _one("a trap in the expression", "zero :: function() int {\n    return 0\n}\n\nN :: 5 / zero()\n\nmain :: function() int {\n    return N\n}\n", "E1802 main.pyco:5 `/`\n"),
        _one("the steps", "count_up :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        total += 1\n    }\n    return total\n}\n\nN :: count_up(10000000)\n\nmain :: function() int {\n    return N\n}\n", "E9903 main.pyco:9 `count_up(10000000)`\n"),
        _one("the depth", "forever :: function(value int) int {\n    return forever(value + 1)\n}\n\nENDLESS :: forever(0)\n\nmain :: function() int {\n    return ENDLESS\n}\n", "E9903 main.pyco:5 `forever(0)`\n"),
        _one("a string under the limit returned, its copy counted once (AQ481)", "import strings\n\nbig :: function() string {\n    return strings.repeat(\"ab\", 4250000)\n}\n\nBIG :: big()\n\nmain :: function() int {\n    return BIG.length()\n}\n", ""),
        _one("the memory, made by the run", "big :: function() int {\n    made := []int{}\n    made.reserve(20000000)\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n", "E9903 main.pyco:7 `big()`\n"),
        _one("a run's own out_of_memory, a length past R1's bound", "big :: function() int {\n    made := []int{}\n    made.reserve(int64(3000000000))\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n", "E1802 main.pyco:7 `big()`\n"),
        _one("the memory, shared storage unfolded", texts[0], "E9903 main.pyco:11 `grow(60)`\n"),
        _one("once a compile, nothing made after it", "forever :: function(value int) int {\n    return forever(value + 1)\n}\n\nA :: forever(0)\n\nB :: forever(1)\n\nmain :: function() int {\n    return A + B\n}\n", "E9903 main.pyco:5 `forever(0)`\n"),
        _one("the nesting, past 256 levels", texts[1], "E9903 main.pyco:11 `grow(128)`\n"),
        _one("the nesting, at 255 levels", texts[2], ""),
        _one("the memory limit's edge, within", texts[3], ""),
        _one("the memory limit's edge, past", texts[4], "E9903 main.pyco:7 `big()`\n"),
        _one("the memory limit's edge after a deep run, within", texts[5], ""),
        _one("the memory limit's edge after a deep run, past", texts[6], "E9903 main.pyco:18 `big()`\n"),
        _one("the memory limit's edge past the first chunk, within", texts[7], ""),
        _one("the memory limit's edge past the first chunk, past", texts[8], "E9903 main.pyco:12 `deep(300)`\n"),
        _one("a closure holding an error", "area :: function(side int) int {\n    return side * missing\n}\n\nAREA :: area(3)\n\nmain :: function() int {\n    return AREA\n}\n", "E0202 main.pyco:2 `missing`\n"),
        // An error that leaves no error type behind, E0316 at a `return`: the body's check reported it, so the run is
        // not made (R1, AQ89), and nothing else is reported.
        _one("a closure whose body reported an error with no error type", "helper :: function() int {\n    return true\n}\n\nN :: helper()\n\nmain :: function() int {\n    return N\n}\n", "E0316 main.pyco:2 `true`\n"),
        // Refused by type before any run (R4): a result (U4), E1803, its author to unwrap it, as `??` does by the run;
        // a function value can't even be a function's result, E1103 at its signature.
        _one("a result in a constant (U4)", "error_kind :: enum { bad }\n\nparse :: function(v int) int or error_kind {\n    if v > 0 {\n        return v\n    }\n    fail error_kind.bad\n}\n\nR :: parse(3)\n\nmain :: function() int {\n    return 0\n}\n",
             "E1803 main.pyco:10 `parse(3)`\n  note `int or error_kind` is a result, which a constant does not hold: unwrap it with `??` or `must`\n"),
        _one("a function value's result (E1103)", "twice :: function(v int) int {\n    return v * 2\n}\n\npick :: function() function(int) int {\n    return twice\n}\n\nF :: pick()\n\nmain :: function() int {\n    return 0\n}\n",
             "E1103 main.pyco:5 `function(int) int`\n  label main.pyco:5 `function(int) int` a function type is written only as a parameter's own type\n"),
        _one("a result unwrapped by `??` (U4)", "error_kind :: enum { bad }\n\nparse :: function(v int) int or error_kind {\n    if v > 0 {\n        return v\n    }\n    fail error_kind.bad\n}\n\nN :: parse(3) ?? 0\n\nmain :: function() int {\n    return N\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void instances_are_complete_where_they_are_read(test::context_t *context)
{
    // AQ474, AQ475 (AQ472's condition a): an instance asked for inside another instance's field's type, its completion
    // waiting for the open drain, is complete wherever it is read: a constraint on it as a type argument (an
    // interface's, `comparable`'s, `defaulted`'s with a fixed array of it), an optional of it, and an interface
    // constraint met in a field's type before the methods' signatures are made. A program each, each compiling, as on
    // 87a7c63, but the interface constraint's, new; then the argument that does not meet it, E1403 at it.
    const program_case_t PROGRAMS[] = {
        _one("an interface constraint in a field's type", "weighted :: interface {\n    weight :: function() int,\n}\n\nitem :: struct { value int }\n\nitem.weight :: function() int {\n    return 3\n}\n\nscale[T: weighted] :: struct { held T }\n\nholder :: struct { inner scale[item] }\n\nmain :: function() int {\n    kept := holder{}\n    return kept.inner.held.weight()\n}\n", ""),
        _one("an interface constraint not met in a field's type", "weighted :: interface {\n    weight :: function() int,\n}\n\nitem :: struct { value int }\n\nscale[T: weighted] :: struct { held T }\n\nholder :: struct { inner scale[item] }\n\nmain :: function() int {\n    kept := holder{}\n    return kept.inner.held.value\n}\n", "E1403 main.pyco:9 `item`\n  label main.pyco:9 `item` this is `item`, which does not satisfy `weighted`\n  note `item` has no method `weight`, which is `function() int`\n"),
        _one("an interface constraint on an instance asked for there", "weighted :: interface {\n    weight :: function() int,\n}\n\npair[T] :: struct { first T, second T }\n\npair[T].weight :: function() int {\n    return 3\n}\n\nscale[T: weighted] :: struct { item T }\n\nholder[T] :: struct { inner scale[pair[T]] }\n\nmain :: function() int {\n    held := holder[int]{}\n    return held.inner.item.weight()\n}\n", ""),
        _one("comparable on an instance asked for there", "pair[T] :: struct { first T, second T }\n\nwrapper[T: comparable] :: struct { value T }\n\nholder[T: comparable] :: struct { inner wrapper[pair[T]] }\n\nmain :: function() int {\n    held := holder[int]{}\n    return held.inner.value.first\n}\n", ""),
        _one("defaulted and a fixed array of an instance asked for there", "pair[T] :: struct { value T, count int = 5 }\n\nslot[T: defaulted] :: struct { cells [2]T }\n\nholder[T: defaulted] :: struct { inner slot[pair[T]] }\n\nmain :: function() int {\n    held := holder[int]{}\n    return held.inner.cells[1].count\n}\n", ""),
        _one("an optional of an instance asked for there", "pair[T] :: struct { first T, second T }\n\nwrapper[T] :: struct { value ?T }\n\nholder[T] :: struct { inner wrapper[pair[T]], spare ?pair[T] }\n\nmain :: function() int {\n    held := holder[int]{}\n    return if held.inner.value == none && held.spare == none then 1 else 0\n}\n", ""),
        _one("a default of an instance asked for there, its argument made first", "pair[T] :: struct { first T, second T }\n\nwrapper[T] :: struct { value T }\n\nholder[T] :: struct { inner wrapper[pair[T]] }\n\nmain :: function() int {\n    held := holder[int]{}\n    other := wrapper[pair[int]]{}\n    return held.inner.value.first + other.value.second\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void exported_constants_are_places(test::context_t *context)
{
    // AQ478 (on 87a7c63 too): a module's exported constant array, a literal's or a run's, indexed in a body through
    // its module, `shapes.TABLE[2]`: the export's selector holds its value, the place the builder reads.
    const program_case_t PROGRAMS[] = {
        {.name = "a literal's", .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.TABLE[2]\n}\n"}, {"shapes.pyco", "export TABLE :: [1, 4, 9]\n"}}, .count = 2, .listing = ""},
        {.name = "a run's", .files = {{"main.pyco", "import shapes\n\nAREA :: shapes.area(3) + shapes.UNIT\n\nmain :: function() int {\n    return AREA + shapes.TABLE[2]\n}\n"},
                                      {"shapes.pyco", "export UNIT :: unit()\n\nexport TABLE :: table()\n\nexport area :: function(side int) int {\n    return side * side\n}\n\nunit :: function() int {\n    return 1\n}\n\ntable :: function() []int {\n    return [area(1), area(2), area(3)]\n}\n"}},
         .count = 2, .listing = ""},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
