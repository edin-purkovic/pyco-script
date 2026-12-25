// tests/semantic/compile_time_tests.cpp - the walk a constant's computation makes (18, plans/006-abstraction 04
// R14 to R17): bodies and signatures checked by need, at the walk's early times as at their phases, each judged as
// it would be there; the cycles through a function's body or a record's layout, one E0210 by the one rule. The
// examples of 18 are the spec suite's; these hold what no example shows.

#include "cases.h"
#include "programs.h"

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <stdlib.h>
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
        {"a float32 read from a text", "import strings\n\nREAD :: read(\"6.5\")\n\nread :: function(text string) float32 {\n    return strings.parse_float[float32](text) ?? 0.0\n}\n\nmain :: function() int {\n    return int(READ)\n}\n", "READ", 0x40d00000ull, nullptr},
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
        // A case with no payload, whose enum holds payloads, its value whole already: equal to the case as written,
        // alone and inside each kind that holds one. The struct constant before it moves where members stand.
        {"a payload enum's case with no payload (AQ518)", "point :: struct { x int, y int }\n\nP :: point{ .x = 1, .y = 2 }\n\nshape :: enum { circle(radius int), empty }\n\nmake :: function() shape {\n    return shape.empty\n}\n\nS :: make()\n\nX :: S == shape.empty\n\nmain :: function() int {\n    return if X then P.x else 0\n}\n", "X", 1, nullptr},
        {"such cases in an array (AQ518)", "point :: struct { x int, y int }\n\nP :: point{ .x = 1, .y = 2 }\n\nshape :: enum { circle(radius int), empty, nothing }\n\nmake :: function() []shape {\n    return [shape.empty, shape.circle(3), shape.nothing]\n}\n\nALL :: make()\n\nX :: ALL[0] == shape.empty && ALL[1] == shape.circle(3) && ALL[2] == shape.nothing\n\nmain :: function() int {\n    return if X then P.x else 0\n}\n", "X", 1, nullptr},
        {"such a case as another's payload (AQ518)", "point :: struct { x int, y int }\n\nP :: point{ .x = 1, .y = 2 }\n\nshape :: enum { circle(radius int), empty }\n\nplaced :: enum { nowhere, at(held shape, x int) }\n\nmake :: function() placed {\n    return placed.at(shape.empty, 4)\n}\n\nS :: make()\n\nX :: S == placed.at(shape.empty, 4)\n\nmain :: function() int {\n    return if X then P.x else 0\n}\n", "X", 1, nullptr},
        {"such cases in a struct, an optional and a map (AQ518)", "point :: struct { x int, y int }\n\nP :: point{ .x = 1, .y = 2 }\n\nshape :: enum { circle(radius int), empty }\n\nheld :: struct { one shape, maybe ?shape, all [string: shape] }\n\nmake :: function() held {\n    return held{ .one = shape.empty, .maybe = shape.empty, .all = [\"a\": shape.empty] }\n}\n\nH :: make()\n\nX :: H.one == shape.empty && (H.maybe ?? shape.circle(1)) == shape.empty && H.all == [\"a\": shape.empty]\n\nmain :: function() int {\n    return if X then P.x else 0\n}\n", "X", 1, nullptr},
        // The same of a generic enum's instance, whose cases are copied from the generic's own: a local, a returned
        // one, a constant made by a call, and among an array's elements, at two instances.
        {"a generic enum's case with no payload, not its first (AQ519)", "maybe[T] :: enum { some(value T), nothing }\n\nnone_of :: function[T]() maybe[T] {\n    return maybe[T].nothing\n}\n\nmade :: function() []maybe[string] {\n    return [maybe[string].nothing, maybe[string].some(\"a\"), none_of[string]()]\n}\n\nS :: none_of[int]()\n\nALL :: made()\n\nX :: count()\n\ncount :: function() int {\n    held := maybe[int].nothing\n    all := made()\n    alike := held == S && S == maybe[int].nothing && all == ALL && ALL[0] == maybe[string].nothing && all[1] != ALL[2]\n    return if alike then all.length() else 0\n}\n\nmain :: function() int {\n    return X\n}\n", "X", 3, nullptr},
        {"the same, its first (AQ519)", "maybe[T] :: enum { nothing, some(value T) }\n\nnone_of :: function[T]() maybe[T] {\n    return maybe[T].nothing\n}\n\nmade :: function() []maybe[string] {\n    return [maybe[string].nothing, maybe[string].some(\"a\"), none_of[string]()]\n}\n\nS :: none_of[int]()\n\nALL :: made()\n\nX :: count()\n\ncount :: function() int {\n    held := maybe[int].nothing\n    all := made()\n    alike := held == S && S == maybe[int].nothing && all == ALL && ALL[0] == maybe[string].nothing && all[1] != ALL[2]\n    return if alike then all.length() else 0\n}\n\nmain :: function() int {\n    return X\n}\n", "X", 3, nullptr},
        // An array constant that holds one, read by an index not known: a value made at run time from the constant's
        // leaves, which crashed the compiler with the case first too.
        {"an array constant holding a generic enum's case with no payload, its first (AQ519)", "maybe[T] :: enum { nothing, some(value T) }\n\nLIST :: [maybe[int].some(1), maybe[int].nothing]\n\nSECOND :: LIST[1]\n\nX :: count()\n\ncount :: function() int {\n    seen := 0\n    for at in 0 ..< LIST.length() {\n        seen += if LIST[at] == maybe[int].nothing then 10 else 1\n    }\n    return if SECOND == LIST[1] && LIST[0] == maybe[int].some(1) then seen else 0\n}\n\nmain :: function() int {\n    return X\n}\n", "X", 11, nullptr},
        {"the same, its last (AQ519)", "maybe[T] :: enum { some(value T), nothing }\n\nLIST :: [maybe[int].some(1), maybe[int].nothing]\n\nSECOND :: LIST[1]\n\nX :: count()\n\ncount :: function() int {\n    seen := 0\n    for at in 0 ..< LIST.length() {\n        seen += if LIST[at] == maybe[int].nothing then 10 else 1\n    }\n    return if SECOND == LIST[1] && LIST[0] == maybe[int].some(1) then seen else 0\n}\n\nmain :: function() int {\n    return X\n}\n", "X", 11, nullptr},
        // AQ521: a run that reads an enum's cases by their values, the enum never named before it: only a compound
        // alias above it leads there. A pattern's, over a parameter and over a default made; a text form's, through a
        // fixed array, and through an array, a struct, a payload and an optional.
        {"a pattern's cases, through an alias of an optional (AQ521)", "held :: ?level\n\nX :: read(none)\n\nread :: function(value held) int {\n    if found := value {\n        return match found {\n            .low => 1\n            .high => 2\n        }\n    }\n    return 7\n}\n\nlevel :: enum { low = BASE, high }\n\nBASE :: 4\n\nmain :: function() int {\n    return X + read(level.high)\n}\n", "X", 7, nullptr},
        {"a pattern's cases, through an alias of a fixed array (AQ521)", "two :: [2]level\n\nX :: read()\n\nread :: function() int {\n    made := two{}\n    return match made[1] {\n        .low => 10 + made.length()\n        .high => 20\n    }\n}\n\nlevel :: enum { low = BASE, high }\n\nBASE :: 4\n\nmain :: function() int {\n    return X\n}\n", "X", 12, nullptr},
        {"a text form's cases, through an alias (AQ521)", "two :: [2]level\n\nX :: read()\n\nread :: function() string {\n    made := two{}\n    return \"{made}\"\n}\n\nlevel :: enum { low = BASE, high }\n\nBASE :: 4\n\nmain :: function() int {\n    return X.length()\n}\n", "X", 0, "[level.low, level.low]"},
        {"a text form's cases, through a struct and a payload (AQ521)", "rows :: []row\n\nX :: read()\n\nread :: function() string {\n    made := rows{}\n    made.push(row{})\n    return \"{made}\"\n}\n\nrow :: struct { state wrapped }\n\nwrapped :: enum { one(l ?level), two }\n\nlevel :: enum { low = BASE, high }\n\nBASE :: 4\n\nmain :: function() int {\n    return X.length()\n}\n", "X", 0, "[row { .state = wrapped.one(none) }]"},
        // AQ528: an enum with payloads whose cases nothing had named when a type's zero value was made, `none`'s and a
        // default's: its first case's value was read before anything made it, so with a payload the value held itself,
        // and with none the compile ended refused with nothing said. Below its use and above it, since order never
        // matters (02).
        {"an optional of an enum with payloads below it, its first case with one (AQ528)", "make :: function() ?shape {\n    return none\n}\n\nS :: make()\n\nX :: S == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape :: enum { circle(radius float), empty }\n", "X", 1, nullptr},
        {"the same, its first case with none (AQ528)", "make :: function() ?shape {\n    return none\n}\n\nS :: make()\n\nX :: S == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape :: enum { empty, circle(radius float) }\n", "X", 1, nullptr},
        {"the same, above it, its first case with one (AQ528)", "shape :: enum { circle(radius float), empty }\n\nmake :: function() ?shape {\n    return none\n}\n\nS :: make()\n\nX :: S == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        {"the same, above it, its first case with none (AQ528)", "shape :: enum { empty, circle(radius float) }\n\nmake :: function() ?shape {\n    return none\n}\n\nS :: make()\n\nX :: S == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        {"such an optional in a struct, an array and a fixed array (AQ528)", "holder :: struct { size int, held ?shape, all []?shape, two [2]?shape }\n\nmake :: function() holder {\n    made := holder{ .size = 3 }\n    made.all.push(none)\n    return made\n}\n\nH :: make()\n\nX :: H.held == none && H.all[0] == none && H.two[1] == none && H.size == 3\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape :: enum { circle(at place), empty }\n\nplace :: struct { x int, y int }\n", "X", 1, nullptr},
        {"a generic one's optional (AQ528)", "make :: function() ?shape[int] {\n    return none\n}\n\nS :: make()\n\nX :: S == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape[T] :: enum { circle(radius T), empty }\n", "X", 1, nullptr},
        {"the default of an enum with payloads below it, its first case with one (AQ528)", "make :: function() shape {\n    return shape{}\n}\n\nS :: make()\n\nX :: S is .circle(_)\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape :: enum { circle(radius float), empty }\n", "X", 1, nullptr},
        {"the same, its first case with none (AQ528)", "make :: function() shape {\n    return shape{}\n}\n\nS :: make()\n\nX :: S is .empty\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n\nshape :: enum { empty, circle(radius float) }\n", "X", 1, nullptr},
        {"a pattern's cases of an enum with payloads below it (AQ528)", "X :: read(none) + read(shape.circle(2.0))\n\nread :: function(value ?shape) int {\n    if found := value {\n        return match found {\n            .circle(radius) => int(radius)\n            .empty => 5\n        }\n    }\n    return 7\n}\n\nmain :: function() int {\n    return X + read(shape.empty)\n}\n\nshape :: enum { circle(radius float), empty }\n", "X", 9, nullptr},
        // AQ530: a result held in what a run gives, which 18 lets a constant hold though none is one itself (U4): it
        // came back as no kind the checker knew.
        {"a result held in a struct, `ok` by default (AQ530)", "holder :: struct { r int or problem, n int }\n\nproblem :: enum { bad(code int), worse }\n\nbuild :: function() holder {\n    return holder{}\n}\n\nH :: build()\n\nX :: H == holder{} && H.n == 0\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        {"`ok` and each failure read by a match in a later run (AQ530)", "problem :: enum { bad(code int), worse }\n\nready :: function(n int) int or problem {\n    if n > 5 {\n        fail problem.worse\n    }\n    if n > 3 {\n        fail problem.bad(n)\n    }\n    return n\n}\n\nscore :: function(outcome int or problem) int {\n    return match outcome {\n        .ok(value) => value\n        .failed(why) => match why {\n            .bad(code) => 100 + code\n            .worse => 200\n        }\n    }\n}\n\nholder :: struct { r int or problem, n int }\n\nbuild :: function(n int) holder {\n    return holder{ .r = ready(n), .n = n }\n}\n\nA :: build(2)\n\nB :: build(4)\n\nC :: build(7)\n\nX :: score(A.r) * 1000000 + score(B.r) * 1000 + score(C.r)\n\nmain :: function() int {\n    return X\n}\n", "X", 2104200, nullptr},
        {"the same folded: by a pattern, by `??` and by `==` (AQ530)", "problem :: enum { bad(code int), worse }\n\nready :: function(n int) int or problem {\n    if n > 5 {\n        fail problem.worse\n    }\n    if n > 3 {\n        fail problem.bad(n)\n    }\n    return n\n}\n\nholder :: struct { r int or problem, n int }\n\nbuild :: function(n int) holder {\n    return holder{ .r = ready(n), .n = n }\n}\n\nA :: build(2)\n\nB :: build(4)\n\nC :: build(4)\n\nD :: build(5)\n\nX :: B.r is .failed(_) && !(A.r is .failed(_)) && (A.r ?? 9) == 2 && (B.r ?? 9) == 9 && A != B && B == C && B.r != D.r\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        {"results in an array, a fixed array, a map and an optional (AQ530)", "problem :: enum { bad(code int), worse }\n\nready :: function(n int) int or problem {\n    if n > 5 {\n        fail problem.worse\n    }\n    if n > 3 {\n        fail problem.bad(n)\n    }\n    return n\n}\n\nscore :: function(outcome int or problem) int {\n    return match outcome {\n        .ok(value) => value\n        .failed(why) => match why {\n            .bad(code) => 100 + code\n            .worse => 200\n        }\n    }\n}\n\nall :: function(count int) [](int or problem) {\n    made := [](int or problem){}\n    for index in 0 ..< count {\n        made.push(ready(index))\n    }\n    return made\n}\n\ntwo :: function() [2](int or problem) {\n    made := [2](int or problem){}\n    made[1] = ready(7)\n    return made\n}\n\nnamed :: function() [string: int or problem] {\n    made := [string: int or problem]{}\n    made[\"a\"] = ready(1)\n    made[\"b\"] = ready(4)\n    return made\n}\n\nmaybe :: function(n int) ?(int or problem) {\n    if n < 0 {\n        return none\n    }\n    return ready(n)\n}\n\nALL :: all(8)\n\nTWO :: two()\n\nNAMED :: named()\n\nSOME :: maybe(5)\n\nGONE :: maybe(-1)\n\nX :: ALL.length() == 8 && score(ALL[4]) == 104 && score(ALL[7]) == 200 && score(TWO[0]) == 0 && score(TWO[1]) == 200 && NAMED == named() && SOME == maybe(5) && SOME != maybe(4) && GONE == none\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        {"a result of an optional struct that holds one (AQ530)", "problem :: enum { bad(code int), worse }\n\nready :: function(n int) int or problem {\n    if n > 5 {\n        fail problem.worse\n    }\n    if n > 3 {\n        fail problem.bad(n)\n    }\n    return n\n}\n\nscore :: function(outcome int or problem) int {\n    return match outcome {\n        .ok(value) => value\n        .failed(why) => match why {\n            .bad(code) => 100 + code\n            .worse => 200\n        }\n    }\n}\n\nrow :: struct { each int or problem }\n\ndeep :: function(n int) ?row or problem {\n    held := ?row{}\n    if n > 0 {\n        held = row{ .each = ready(n) }\n    }\n    return held\n}\n\nholder :: struct { r ?row or problem }\n\nbuild :: function(n int) holder {\n    return holder{ .r = deep(n) }\n}\n\nH :: build(4)\n\nE :: build(0)\n\nread :: function(given holder) int {\n    if one := given.r ?? none {\n        return score(one.each)\n    }\n    return 7\n}\n\nX :: read(H) * 10 + read(E)\n\nmain :: function() int {\n    return X\n}\n", "X", 1047, nullptr},
        {"a result of several values, its type a generic's by inference (AQ530)", "problem :: enum { bad(code int), worse }\n\nbox[T] :: struct { held T }\n\nwrap :: function[T](value T) box[T] {\n    return box[T]{ .held = value }\n}\n\nboth :: function(n int) (int, string) or problem {\n    if n > 3 {\n        fail problem.bad(n)\n    }\n    return n, \"a\"\n}\n\nA :: wrap(both(1))\n\nB :: wrap(both(4))\n\nX :: A == wrap(both(1)) && B == wrap(both(4)) && A != B && A != wrap(both(2)) && B.held is .failed(_)\n\nmain :: function() int {\n    return if X then 1 else 0\n}\n", "X", 1, nullptr},
        // AQ532: a field's default that is a result's `ok`, made of a struct's or an enum's below it.
        {"a default's result of a struct below it, its written defaults kept (AQ532)", "holder :: struct { r size or fault, both [2](size or fault), n int }\n\nbuild :: function() holder {\n    return holder{}\n}\n\nMADE :: build()\n\nX :: read(MADE.r) * 10000 + read(MADE.both[1]) * 100 + read(holder{}.r)\n\nread :: function(given size or fault) int {\n    return match given {\n        .ok(value) => value.width * 10 + value.height\n        .failed(_) => 99\n    }\n}\n\nmain :: function() int {\n    return X\n}\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", "X", 303030, nullptr},
        // AQ536: a type's text keeps the parentheses of a result inside it, which make it the type it is.
        {"the text of empty arrays and maps of results, and of a span (AQ536)", "TEXT :: written()\n\nwritten :: function() string {\n    rows := [](int or fault){}\n    deep := []((int or fault) or fault){}\n    named := [int: int or fault]{}\n    maybe := [int: ?(int or fault)]{}\n    plain := [](?int or fault){}\n    fixed := [0](int or fault){}\n    return \"{rows} {deep} {named} {maybe} {plain} {fixed} {shown(rows)}\"\n}\n\nshown :: function(&rows span[int or fault]) string {\n    return \"{rows}\"\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return TEXT.length()\n}\n", "TEXT", 0,
         "[](int or fault){} []((int or fault) or fault){} [int: int or fault]{} [int: ?(int or fault)]{} [](?int or fault){} [0](int or fault){} [](int or fault){}"},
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
        _one("a trap in a callee", "first_of :: function(values []int) int {\n    return values[0]\n}\n\nFIRST :: first_of([]int{})\n\nmain :: function() int {\n    return FIRST\n}\n", "E1802 main.pyco:5 `first_of([]int{})`\n  label main.pyco:2 `values[0]` trapped here, in `first_of`\n"),
        _one("a trap in the expression", "zero :: function() int {\n    return 0\n}\n\nN :: 5 / zero()\n\nmain :: function() int {\n    return N\n}\n", "E1802 main.pyco:5 `/`\n"),
        _one("the steps", "count_up :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        total += 1\n    }\n    return total\n}\n\nN :: count_up(10000000)\n\nmain :: function() int {\n    return N\n}\n", "E9903 main.pyco:9 `count_up(10000000)`\n"),
        _one("the depth", "forever :: function(value int) int {\n    return forever(value + 1)\n}\n\nENDLESS :: forever(0)\n\nmain :: function() int {\n    return ENDLESS\n}\n", "E9903 main.pyco:5 `forever(0)`\n"),
        _one("a string under the limit returned, its copy counted once (AQ481)", "import strings\n\nbig :: function() string {\n    return strings.repeat(\"ab\", 4250000)\n}\n\nBIG :: big()\n\nmain :: function() int {\n    return BIG.length()\n}\n", ""),
        _one("the memory, made by the run", "big :: function() int {\n    made := []int{}\n    made.reserve(20000000)\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n", "E9903 main.pyco:7 `big()`\n"),
        _one("a run's own out_of_memory, a length past R1's bound", "big :: function() int {\n    made := []int{}\n    made.reserve(int64(3000000000))\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n", "E1802 main.pyco:7 `big()`\n  label main.pyco:3 `made.reserve(int64(3000000000))` trapped here, in `big`\n"),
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
        // An error that leaves every node typed, E0201 at a local shadowing a module name, where the run would trap:
        // the body's error alone holds the run off, so no trap is reported beside it (KT1).
        _one("a closure whose body reported an error with every node typed", "other :: function() int {\n    return 1\n}\n\nhelper :: function() int {\n    other := 2\n    empty := []int{}\n    return empty[other]\n}\n\nN :: helper()\n\nmain :: function() int {\n    return N\n}\n",
             "E0201 main.pyco:6 `other`\n  label main.pyco:1 `other` declared here first\n"),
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

void body_constants_run_at_their_place(test::context_t *context)
{
    // A body's own constant that calls (18, Q10, R15, R16, R20): a node of the walk, resolved nested at its place, its
    // run at its component's end. One whose run would reach a body still open is E0210 by the one rule, whichever
    // order phase 13 meets the bodies in (R20: a body checked at the walk's root keeps its closure open).
    static const program_case_t PROGRAMS[] = {
        _one("a body's constant that calls", "squares :: function(count int) []int {\n    result := []int{}\n    for index in 0 ..< count {\n        result.push(index * index)\n    }\n    return result\n}\n\nmain :: function() int {\n    TILE :: squares(5)[4]\n    return TILE\n}\n", ""),
        _one("a body's constant whose run reaches its own body", "f :: function() int {\n    K :: f()\n    return K\n}\n\nmain :: function() int {\n    return f()\n}\n", "E0210 main.pyco:2 `K`\n  label main.pyco:1 `f` in the cycle\n"),
        _one("a body's constant through another body, the caller first (R20)", "a :: function() int {\n    return b()\n}\n\nb :: function() int {\n    K :: g()\n    return K\n}\n\ng :: function() int {\n    return a()\n}\n\nmain :: function() int {\n    return a()\n}\n",
             "E0210 main.pyco:6 `K`\n  label main.pyco:1 `a` in the cycle\n  label main.pyco:5 `b` in the cycle\n  label main.pyco:10 `g` in the cycle\n"),
        _one("a body's constant through another body, the holder first (R20)", "b :: function() int {\n    K :: g()\n    return K\n}\n\na :: function() int {\n    return b()\n}\n\ng :: function() int {\n    return a()\n}\n\nmain :: function() int {\n    return a()\n}\n",
             "E0210 main.pyco:2 `K`\n  label main.pyco:1 `b` in the cycle\n  label main.pyco:6 `a` in the cycle\n  label main.pyco:10 `g` in the cycle\n"),
        _one("a body's constant through an instance (R20)", "a :: function() int {\n    return b()\n}\n\nb :: function() int {\n    K :: g()\n    return K\n}\n\ng :: function() int {\n    return pick(1)\n}\n\npick :: function[T](value T) int {\n    return a()\n}\n\nmain :: function() int {\n    return a()\n}\n",
             "E0210 main.pyco:6 `K`\n  label main.pyco:1 `a` in the cycle\n  label main.pyco:5 `b` in the cycle\n  label main.pyco:10 `g` in the cycle\n  label main.pyco:14 `pick` in the cycle\n"),
        _one("a body's constant through a resolved method (R20)", "a :: function() int {\n    return b()\n}\n\nb :: function() int {\n    K :: g()\n    return K\n}\n\nbox :: struct { side int }\n\nbox.run :: function() int {\n    return a()\n}\n\ng :: function() int {\n    seed := box{ .side = 1 }\n    return seed.run()\n}\n\nmain :: function() int {\n    return a()\n}\n",
             "E0210 main.pyco:6 `K`\n  label main.pyco:1 `a` in the cycle\n  label main.pyco:5 `b` in the cycle\n  label main.pyco:12 `run` in the cycle\n  label main.pyco:16 `g` in the cycle\n"),
        _one("two bodies whose constants run each other (R20)", "p :: function() int {\n    K :: q()\n    return K\n}\n\nq :: function() int {\n    J :: p()\n    return J\n}\n\nmain :: function() int {\n    return p()\n}\n",
             "E0210 main.pyco:2 `K`\n  label main.pyco:1 `p` in the cycle\n  label main.pyco:6 `q` in the cycle\n  label main.pyco:7 `J` in the cycle\n"),
        // An inline function in it is the constant's, whose made function holds it, as a module constant's is (AQ480).
        _one("an inline function in a body's constant", "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\npick :: function(_value int) int {\n    K :: apply(5, function(value int) int { return value + 1 })\n    return K\n}\n\nmain :: function() int {\n    return pick(1)\n}\n", ""),
        _one("a body a need checked, then met by phase 13, checked once (R20)", "f :: function() int {\n    spare := 3\n    return 4\n}\n\nN :: f()\n\nmain :: function() int {\n    return N\n}\n",
             "W0201 main.pyco:2 `spare`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void cycles_label_each_definition_once_in_program_order(test::context_t *context)
{
    // E0210's labels (18): one for each other definition in the cycle, in program order, files in path order and each
    // in source order. A generic's body and its instance's are one definition (AQ489: labelled twice), and a method
    // stands where it is written, though its symbol is made after every function's (AQ490: labelled after them).
    static const program_case_t PROGRAMS[] = {
        _one("a module constant's cycle through an instance (AQ489)", "g :: function() int {\n    return pick(1)\n}\n\npick :: function[T](value T) int {\n    return N\n}\n\nN :: g()\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:9 `N`\n  label main.pyco:1 `g` in the cycle\n  label main.pyco:5 `pick` in the cycle\n"),
        _one("a module constant's cycle through a method (AQ490)", "box :: struct { side int }\n\nbox.run :: function() int {\n    return N\n}\n\ng :: function() int {\n    seed := box{ .side = 1 }\n    return seed.run()\n}\n\nN :: g()\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:12 `N`\n  label main.pyco:3 `run` in the cycle\n  label main.pyco:7 `g` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void generic_constants_are_computed_once(test::context_t *context)
{
    // A generic's own constant (U5, R21): one that names no type parameter is computed once, at the generic, charged
    // once and reported once, and each instance's check reads its value; one that names a type parameter is no
    // constant expression in its generic, E0209 with a note, whether it would fold or run.
    const char *SQUARES = "squares :: function(count int) int {\n    total := 0\n    for index in 0 ..< count {\n        total += index * index\n    }\n    return total\n}\n\n";
    char once[1024];
    snprintf(once, sizeof once, "%spick :: function[T](_value T) int {\n    K :: squares(4)\n    return K\n}\n\nmain :: function() int {\n    return pick(1) + pick(true)\n}\n", SQUARES);
    // The runs counted (a growth is a run): its one run is the first growth, and no second is made for the second
    // instance.
    const program_file_t files[] = {{"main.pyco", once}};
    for (uint32_t fault = 1; fault <= 2; fault++)
    {
        compiled_program_t compiled = {};
        grown_counts_t counts = {};
        compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = fault}, &compiled, &counts);
        semantic::status_t wanted = fault == 1 ? semantic::status_t::faulted : semantic::status_t::compiled;
        if (!compiled.checked || compiled.model.status != wanted || diagnostics::count(&compiled.diagnostics) != 0)
        {
            printf("a fault planted at growth %u: the compile ends %u with %u diagnostics\n", fault, static_cast<uint32_t>(compiled.model.status), diagnostics::count(&compiled.diagnostics));
            test::fail_at(context, __FILE__, __LINE__, "a generic's constant runs once for two instances");
        }
        destroy_program(&compiled);
    }
    // Read by each instance, its body opened by the need of a module constant's run before phase 13 meets it.
    char read[1024];
    snprintf(read, sizeof read, "N :: pick(1) + pick(true)\n\npick :: function[T](_value T) int {\n    K :: squares(4)\n    return K\n}\n\n%smain :: function() int {\n    return N\n}\n", SQUARES);
    const program_file_t read_files[] = {{"main.pyco", read}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, read_files, 1, "main", &compiled);
    semantic::symbol_t constant = _constant_named(&compiled, "N");
    bool same = lists_as(context, &compiled, "", "an instance opened by a need") && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == 28;
    PYCO_SCRIPT_CHECK(context, same);
    destroy_program(&compiled);
    static char texts[4][2048];
    snprintf(texts[0], sizeof texts[0], "first_of :: function(values []int) int {\n    return values[0]\n}\n\npick :: function[T](value T) int {\n    K :: first_of([]int{})\n    return K\n}\n\nmain :: function() int {\n    return 0\n}\n");
    snprintf(texts[1], sizeof texts[1], "first_of :: function(values []int) int {\n    return values[0]\n}\n\npick :: function[T](value T) int {\n    K :: first_of([]int{})\n    return K\n}\n\nmain :: function() int {\n    return pick(1) + pick(true)\n}\n");
    static const char *const NOTE = "  note it names the type parameter `T`, so its value would differ by instance: a constant in a generic names none, and a variable (`:=`) holds it\n";
    static char named[3][512];
    snprintf(named[0], sizeof named[0], "E0209 main.pyco:2 `T.MAXIMUM`\n%s", NOTE);
    snprintf(named[1], sizeof named[1], "E0209 main.pyco:6 `slots[T]()`\n%s", NOTE);
    snprintf(named[2], sizeof named[2], "E0209 main.pyco:2 `[2]T{}.length()`\n%s", NOTE);
    const program_case_t PROGRAMS[] = {
        _one("a trap with no instance, at the generic", texts[0], "E1802 main.pyco:6 `first_of([]int{})`\n  label main.pyco:2 `values[0]` trapped here, in `first_of`\n"),
        _one("a trap with two instances, once at the generic", texts[1], "E1802 main.pyco:6 `first_of([]int{})`\n  label main.pyco:2 `values[0]` trapped here, in `first_of`\n"),
        _one("a type parameter's limit", "top :: function[T: numeric](value T) int {\n    K :: T.MAXIMUM\n    return 0\n}\n\nmain :: function() int {\n    return top(1)\n}\n", named[0]),
        _one("a call naming a type parameter", "slots :: function[T]() int {\n    return 1\n}\n\ncount :: function[T](value T) int {\n    K :: slots[T]()\n    return K\n}\n\nmain :: function() int {\n    return count(1)\n}\n", named[1]),
        _one("a fold naming a type parameter in a type", "count :: function[T: defaulted](value T) int {\n    K :: [2]T{}.length()\n    return K\n}\n\nmain :: function() int {\n    return count(1)\n}\n", named[2]),
        // An inline function in it is the generic's constant's (AQ480), made at the generic and in no instance.
        _one("an inline function in a generic's constant, two instances", "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\npick :: function[T](_value T) int {\n    K :: apply(5, function(value int) int { return value + 1 })\n    return K\n}\n\nmain :: function() int {\n    return pick(1) + pick(true)\n}\n", ""),
        _one("a cycle through an instance of its own generic (R20)", "pick :: function[T](value T) int {\n    K :: reach()\n    return K\n}\n\nreach :: function() int {\n    return pick(1)\n}\n\nmain :: function() int {\n    return pick(2)\n}\n",
             "E0210 main.pyco:2 `K`\n  label main.pyco:1 `pick` in the cycle\n  label main.pyco:6 `reach` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}


void defaults_and_cases_run_their_calls(test::context_t *context)
{
    // A field's default and an enum case's value that call run at compile time (06, 07, 18, Q10), as a constant's
    // expression does: its value the call's, read here by a constant that folds it; an inline function in it is its
    // own; a trap at the expression; a value the place refuses by its own code; a cycle through it E0210.
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"a field's default", "roll :: function() int {\n    return 4\n}\n\ndice :: struct { seed int = roll() }\n\nX :: dice{}.seed\n\nmain :: function() int {\n    return X\n}\n", 4},
        {"a case's value", "base :: function() uint8 {\n    return 3\n}\n\nlayer :: enum uint8 { ground, water = base() + 1 }\n\nX :: uint8(layer.water)\n\nmain :: function() uint8 {\n    return X\n}\n", 4},
        {"an inline function in a default", "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\nunit :: struct { health int = apply(5, function(value int) int { return value + 1 }) }\n\nX :: unit{}.health\n\nmain :: function() int {\n    return X\n}\n", 6},
        {"an optional default, its value wrapped", "roll :: function() int {\n    return 4\n}\n\ndice :: struct { seed ?int = roll() }\n\nX :: dice{}.seed ?? 0\n\nmain :: function() int {\n    return X\n}\n", 4},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
    static const program_case_t PROGRAMS[] = {
        _one("a default's trap", "first_of :: function(values []int) int {\n    return values[0]\n}\n\nunit :: struct { health int = first_of([]int{}) }\n\nmain :: function() int {\n    return unit{}.health\n}\n", "E1802 main.pyco:5 `first_of([]int{})`\n  label main.pyco:2 `values[0]` trapped here, in `first_of`\n"),
        _one("a case's trap", "divide :: function(value uint8, divisor uint8) uint8 {\n    return value / divisor\n}\n\nlayer :: enum uint8 { ground, water = divide(4, 0) }\n\nmain :: function() uint8 {\n    return uint8(layer.ground)\n}\n", "E1802 main.pyco:5 `divide(4, 0)`\n  label main.pyco:2 `/` trapped here, in `divide`\n"),
        _one("a case's value another case has, by a call", "base :: function() uint8 {\n    return 1\n}\n\nlayer :: enum uint8 { ground, water, sky = base() }\n\nmain :: function() uint8 {\n    return uint8(layer.ground)\n}\n", "E0703 main.pyco:5 `base()`\n  label main.pyco:5 `water` this case has the value first\n"),
        _one("a case's call of another type", "base :: function() int {\n    return 1\n}\n\nlayer :: enum uint8 { ground, sky = base() }\n\nmain :: function() uint8 {\n    return uint8(layer.ground)\n}\n", "E0703 main.pyco:5 `base()`\n"),
        _one("a default's cycle through its struct", "unit :: struct { health int = make() }\n\nmake :: function() int {\n    return unit{}.health\n}\n\nmain :: function() int {\n    return unit{}.health\n}\n", "E0210 main.pyco:1 `health`\n  label main.pyco:3 `make` in the cycle\n"),
        _one("a case's cycle through its enum", "layer :: enum uint8 { ground, water = next() }\n\nnext :: function() uint8 {\n    return uint8(layer.water) + 1\n}\n\nmain :: function() uint8 {\n    return uint8(layer.water)\n}\n", "E0210 main.pyco:1 `water`\n  label main.pyco:3 `next` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_signature_in_its_cycle_is_read_quietly(test::context_t *context)
{
    // A signature still being made in the cycle of the node being checked holds the error type from its visit, so a
    // body in the cycle reads it quietly as not known (AQ492): a parameter's length calls a function whose body names
    // the signature's function, called, as a value or a generic's, or the length calls it itself. The cycle is E0210
    // at the length, its first value in program order (04-2), never an assert or E0505.
    static const program_case_t PROGRAMS[] = {
        _one("a call in the body a length runs", "slots :: function() int {\n    return total([1, 2])\n}\n\ntotal :: function(values [slots()]int) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:5 `slots()`\n  label main.pyco:1 `slots` in the cycle\n  label main.pyco:5 `total` in the cycle\n"),
        _one("its name as a value there", "apply :: function(change function([2]int) int) int {\n    return change([1, 2])\n}\n\nslots :: function() int {\n    return apply(total)\n}\n\ntotal :: function(values [slots()]int) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:9 `slots()`\n  label main.pyco:5 `slots` in the cycle\n  label main.pyco:9 `total` in the cycle\n"),
        _one("a generic's call there", "slots :: function() int {\n    return total([1, 2])\n}\n\ntotal :: function[T](values [slots()]T) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:5 `slots()`\n  label main.pyco:1 `slots` in the cycle\n  label main.pyco:5 `total` in the cycle\n"),
        _one("its own length's call", "total :: function(values [total([1, 2])]int) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `total([1, 2])`\n  label main.pyco:1 `total` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_generic_types_defaults_and_cases_are_its_own(test::context_t *context)
{
    // R21 at a generic type: a default and a case's value are the generic's own code (03 R3), checked once at its own
    // instance, apart from any instance's check that first needs them, and every instance's copied from it
    // (`_instance_defaults`). One that names a type parameter, by a name, a call's type argument or an inline
    // function's type, is refused there by its place's code with U5's note; a trap is reported once at the place.
    static const program_case_t PROGRAMS[] = {
        _one("a default naming a parameter", "box[T: numeric] :: struct { value T = T.MAXIMUM }\n\nmain :: function() int8 {\n    return box[int8]{}.value\n}\n", "E0209 main.pyco:1 `T.MAXIMUM`\n  note it names the type parameter `T`, so its value would differ by instance: a default in a generic names none\n"),
        _one("a default of a parameter's type (03 R3)", "box[T: numeric] :: struct { value T = 3 }\n\nmain :: function() int8 {\n    return box[int8]{}.value\n}\n", "E0209 main.pyco:1 `3`\n"),
        _one("a default's call naming a parameter", "size_of :: function[T]() int {\n    return 4\n}\n\nbox[T] :: struct { count int = size_of[T](), value ?T }\n\nmain :: function() int {\n    return box[int]{}.count\n}\n", "E0209 main.pyco:5 `size_of[T]()`\n  note it names the type parameter `T`, so its value would differ by instance: a default in a generic names none\n"),
        _one("a default's inline function naming a parameter", "box[T] :: struct { count int = apply(function(v T) int { return 1 }), value ?T }\n\napply :: function[U](f function(U) int) int {\n    return 1\n}\n\nmain :: function() int {\n    return box[int]{}.count\n}\n", "E0209 main.pyco:1 `apply(function(v T) int { return 1 })`\n  note it names the type parameter `T`, so its value would differ by instance: a default in a generic names none\n"),
        _one("a case's call naming a parameter", "size_of :: function[T]() uint8 {\n    return 4\n}\n\nkind[T] :: enum uint8 { ground, water = size_of[T]() }\n\nmain :: function() uint8 {\n    return uint8(kind[int].water)\n}\n", "E0703 main.pyco:5 `size_of[T]()`\n  note it names the type parameter `T`, so its value would differ by instance: a case's value in a generic names none\n"),
        _one("a case's inline function naming a parameter", "apply :: function[U](f function(U) int) uint8 {\n    return 1\n}\n\nkind[T] :: enum uint8 { ground, water = apply(function(v T) int { return 1 }) }\n\nmain :: function() uint8 {\n    return uint8(kind[int].water)\n}\n", "E0703 main.pyco:5 `apply(function(v T) int { return 1 })`\n  note it names the type parameter `T`, so its value would differ by instance: a case's value in a generic names none\n"),
        _one("a body constant's inline function naming a parameter", "apply :: function[U](f function(U) int) int {\n    return 1\n}\n\ngrow :: function[T](value T) int {\n    C :: apply(function(v T) int { return 1 })\n    return C\n}\n\nmain :: function() int {\n    return grow(1)\n}\n", "E0209 main.pyco:6 `apply(function(v T) int { return 1 })`\n  note it names the type parameter `T`, so its value would differ by instance: a constant in a generic names none, and a variable (`:=`) holds it\n"),
        _one("a case in error, used through two instances (AQ493)", "kind[T] :: enum uint8 { ground, water = 300 }\n\nmain :: function() uint8 {\n    return uint8(kind[int].water) + uint8(kind[bool].water)\n}\n", "E0703 main.pyco:1 `300`\n"),
        _one("a default's trap, first needed by an instance's check", "first_of :: function(values []int) int {\n    return values[0]\n}\n\nbox[T] :: struct { count int = first_of([]int{}), value ?T }\n\nmake :: function[T](_value T) int {\n    return box[T]{}.count\n}\n\nX :: make(1)\n\nmain :: function() int {\n    return X\n}\n", "E1802 main.pyco:5 `first_of([]int{})`\n  label main.pyco:2 `values[0]` trapped here, in `first_of`\n"),
        _one("a default's run, first needed by an instance's check", "roll :: function() int {\n    return 4\n}\n\nbox[T] :: struct { count int = roll(), value ?T }\n\nmake :: function[T](_value T) int {\n    return box[T]{}.count\n}\n\nX :: make(1)\n\nmain :: function() int {\n    return X\n}\n", ""),
        _one("a default's trap, X first, needed by an instance's check", "X :: make(1)\n\nfirst_of :: function(values []int) int {\n    return values[0]\n}\n\nbox[T] :: struct { count int = first_of([]int{}), value ?T }\n\nmake :: function[T](_value T) int {\n    return box[T]{}.count\n}\n\nmain :: function() int {\n    return X\n}\n", "E1802 main.pyco:7 `first_of([]int{})`\n  label main.pyco:4 `values[0]` trapped here, in `first_of`\n"),
        _one("a default naming a parameter, X first, needed by an instance's check", "X :: make(1)\n\nbox[T: numeric] :: struct { value T = T.MAXIMUM }\n\nmake :: function[T: numeric](_value T) int {\n    return int(box[int8]{}.value)\n}\n\nmain :: function() int {\n    return X\n}\n", "E0209 main.pyco:3 `T.MAXIMUM`\n  note it names the type parameter `T`, so its value would differ by instance: a default in a generic names none\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // One run for any number of instances: a fault planted at the first growth ends the compile `faulted`, which
    // holds that no error was reported, and planted at the second it compiles (a warning for a type unused aside). A
    // case in error by its run is quiet at an instance's use (AQ493).
    const char *RUNS[] = {
        "roll :: function() int {\n    return 4\n}\n\nbox[T] :: struct { count int = roll(), value ?T }\n\nmain :: function() int {\n    return roll()\n}\n",
        "roll :: function() int {\n    return 4\n}\n\nbox[T] :: struct { count int = roll(), value ?T }\n\nmain :: function() int {\n    return box[int]{}.count\n}\n",
        "roll :: function() int {\n    return 4\n}\n\nbox[T] :: struct { count int = roll(), value ?T }\n\nmain :: function() int {\n    return box[int]{}.count + box[bool]{}.count\n}\n",
        "base :: function() uint8 {\n    return 3\n}\n\nkind[T] :: enum uint8 { ground, water = base() }\n\nmain :: function() uint8 {\n    return uint8(kind[int].water) + uint8(kind[bool].water)\n}\n",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index]}};
        compiled_program_t compiled = {};
        grown_counts_t counts = {};
        compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 1}, &compiled, &counts);
        bool faulted = compiled.model.status == semantic::status_t::faulted;
        destroy_program(&compiled);
        compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 2}, &compiled, &counts);
        bool once = compiled.model.status == semantic::status_t::compiled;
        destroy_program(&compiled);
        if (!faulted || !once)
        {
            printf("program %u: faulted at the first growth %d, compiled past the second %d\n", index, faulted, once);
            test::fail_at(context, __FILE__, __LINE__, "a generic type's default or case run once");
        }
    }
    // Folded and charged once: a default's fold at compile-time evaluation's memory limit has the same verdict with
    // no instance, one and two, under the limit and past it.
    static char text[8192];
    for (uint32_t levels = 11; levels <= 12; levels++)
    {
        for (uint32_t instances = 0; instances <= 2; instances++)
        {
            uint32_t at = static_cast<uint32_t>(snprintf(text, sizeof text, "A0 :: \""));
            for (uint32_t index = 0; index < 1024; index++)
            {
                text[at++] = 'x';
            }
            at += static_cast<uint32_t>(snprintf(text + at, sizeof text - at, "\"\n"));
            for (uint32_t level = 1; level <= levels; level++)
            {
                at += static_cast<uint32_t>(snprintf(text + at, sizeof text - at, "A%u :: A%u + A%u\n", level, level - 1, level - 1));
            }
            const char *uses = instances == 0 ? "" : instances == 1 ? "box[int]{}.count + " : "box[int]{}.count + box[bool]{}.count + ";
            at += static_cast<uint32_t>(snprintf(text + at, sizeof text - at, "\nbox[T] :: struct { count int = (A%u + A%u + A%u).length(), value ?T }\n\nmain :: function() int {\n    return ", levels, levels, levels));
            at += static_cast<uint32_t>(snprintf(text + at, sizeof text - at, "%sA%u.length()", uses, levels));
            snprintf(text + at, sizeof text - at, "\n}\n");
            const program_file_t files[] = {{"main.pyco", text}};
            compiled_program_t compiled = {};
            compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
            bool past = diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::e9903;
            bool verdict = levels == 11 ? compiled.model.status == semantic::status_t::compiled && diagnostics::count(&compiled.diagnostics) == (instances == 0 ? 1u : 0u) : past;
            if (!verdict)
            {
                printf("%u levels, %u instances: ends %u with %u diagnostics\n", levels, instances, static_cast<uint32_t>(compiled.model.status), diagnostics::count(&compiled.diagnostics));
                test::fail_at(context, __FILE__, __LINE__, "a generic type's default charged once");
            }
            destroy_program(&compiled);
        }
    }
}

void fixed_array_lengths_run_their_calls(test::context_t *context)
{
    // A fixed array's length that calls runs at compile time (18, 04-2): a node of the walk of its own, one a (file,
    // node), resolved nested where a type first reads it, in a local's, a field's, a parameter's and an alias's type;
    // a body's constant and an inline function in it. Its diagnostics stand at its expression: a trap, a limit, a value
    // no length takes (E0913), a cycle's E0210 at its first value in program order, and a generic's type parameter
    // named, E0209 with U5's note.
    static const program_case_t PROGRAMS[] = {
        _one("a local's length that calls (18's example)", "cells :: function(side int) int {\n    return side * side\n}\n\nmain :: function() int {\n    grid := [cells(2)]int{}\n    return grid.length()\n}\n", ""),
        _one("a field's", "width :: function() int {\n    return 3\n}\n\ngrid :: struct { values [width()]int }\n\nmain :: function() int {\n    return grid{}.values.length()\n}\n", ""),
        _one("a parameter's", "width :: function() int {\n    return 2\n}\n\ntotal :: function(values [width()]int) int {\n    return values.length()\n}\n\nmain :: function() int {\n    return total([1, 2])\n}\n", ""),
        _one("an alias's", "width :: function() int {\n    return 2\n}\n\npair :: [width()]int\n\nmain :: function() int {\n    return pair{}.length()\n}\n", ""),
        _one("a body's constant in it", "cells :: function(side int) int {\n    return side * side\n}\n\nmain :: function() int {\n    N :: 3\n    local := [cells(N)]int{}\n    return local.length()\n}\n", ""),
        _one("an inline function in it", "apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\nmain :: function() int {\n    local := [apply(2, function(v int) int { return v + 1 })]int{}\n    return local.length()\n}\n", ""),
        _one("a conversion alone, folded", "main :: function() int {\n    local := [int(2.0)]int{}\n    return local.length()\n}\n", ""),
        _one("a trap", "divide :: function(value int, divisor int) int {\n    return value / divisor\n}\n\nmain :: function() int {\n    local := [divide(4, 0)]int{}\n    return local.length()\n}\n", "E1802 main.pyco:6 `divide(4, 0)`\n  label main.pyco:2 `/` trapped here, in `divide`\n"),
        _one("a limit", "forever :: function(value int) int {\n    return forever(value + 1)\n}\n\nmain :: function() int {\n    local := [forever(0)]int{}\n    return local.length()\n}\n", "E9903 main.pyco:6 `forever(0)`\n"),
        _one("a negative value", "below :: function() int {\n    return -2\n}\n\ngrid :: struct { values [below()]int }\n\nmain :: function() int {\n    return 0\n}\n", "E0913 main.pyco:5 `below()`\n"),
        _one("a value of no integer type", "name :: function() string {\n    return \"a\"\n}\n\nmain :: function() int {\n    local := [name()]int{}\n    return local.length()\n}\n", "E0913 main.pyco:6 `name()`\n"),
        _one("a field's whose function holds its struct", "buffer :: struct { data [width()]int }\n\nwidth :: function() int {\n    held := buffer{}\n    return held.data.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `data`\n  label main.pyco:1 `width()` in the cycle\n  label main.pyco:3 `width` in the cycle\n"),
        _one("a local's whose function calls its body", "size :: function() int {\n    return main()\n}\n\nmain :: function() int {\n    local := [size()]int{}\n    return local.length()\n}\n", "E0210 main.pyco:6 `size()`\n  label main.pyco:1 `size` in the cycle\n  label main.pyco:5 `main` in the cycle\n"),
        _one("one naming a generic's type parameter", "size_of :: function[T]() int {\n    return 4\n}\n\ngrow :: function[T](value T) int {\n    local := [size_of[T]()]T{}\n    return local.length()\n}\n\nmain :: function() int {\n    return grow(1)\n}\n", "E0209 main.pyco:6 `size_of[T]()`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("a generic body's, two instances", "cells :: function(side int) int {\n    return side * side\n}\n\ngrow :: function[T: defaulted](_value T) int {\n    local := [cells(2)]T{}\n    return local.length()\n}\n\nmain :: function() int {\n    return grow(1) + grow(true)\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // The values the runs give, read by module constants that fold them: a local's type, a field's, a generic
    // struct's field's through two instances.
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"a type's length", "cells :: function(side int) int {\n    return side * side\n}\n\nX :: [cells(2)]int{}.length()\n\nmain :: function() int {\n    return X\n}\n", 4},
        {"a field's length", "width :: function() int {\n    return 3\n}\n\ngrid :: struct { values [width()]int }\n\nX :: grid{}.values.length()\n\nmain :: function() int {\n    return X\n}\n", 3},
        {"a generic struct's field's length", "cells :: function(side int) int {\n    return side * side\n}\n\nbox[T: defaulted] :: struct { values [cells(2)]T }\n\nX :: box[int]{}.values.length() + box[bool]{}.values.length()\n\nmain :: function() int {\n    return X\n}\n", 8},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
    // One run a length, however many instances or resolutions read it (R21): a generic body's and a generic struct's
    // field's, each through two instances, faulted at the first growth and whole past the second.
    const char *ONCE[] = {
        "cells :: function(side int) int {\n    return side * side\n}\n\ngrow :: function[T: defaulted](_value T) int {\n    local := [cells(2)]T{}\n    return local.length()\n}\n\nmain :: function() int {\n    return grow(1) + grow(true)\n}\n",
        "cells :: function(side int) int {\n    return side * side\n}\n\nbox[T: defaulted] :: struct { values [cells(2)]T }\n\nmain :: function() int {\n    return box[int]{}.values.length() + box[bool]{}.values.length()\n}\n",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ONCE); index++)
    {
        const program_file_t files[] = {{"main.pyco", ONCE[index]}};
        compiled_program_t compiled = {};
        grown_counts_t counts = {};
        compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 1}, &compiled, &counts);
        bool faulted = compiled.model.status == semantic::status_t::faulted;
        destroy_program(&compiled);
        compile_grown(context->allocator, files, 1, "main", {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 2}, &compiled, &counts);
        bool once = compiled.model.status == semantic::status_t::compiled;
        destroy_program(&compiled);
        if (!faulted || !once)
        {
            printf("program %u: faulted at the first growth %d, compiled past the second %d\n", index, faulted, once);
            test::fail_at(context, __FILE__, __LINE__, "a length run once");
        }
    }
}

void an_untyped_part_beside_a_parameter_is_each_instances(test::context_t *context)
{
    // R22's line is the type: an untyped part the generic's check folds beside a `T` takes the parameter's type there,
    // so it is no generic's value, and each instance folds it in its own type, an integer instance and a float one.
    // Read by a module constant that runs both instances.
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"a sum beside a parameter", "add :: function[T: numeric](value T) T {\n    return value + (1 + 2)\n}\n\nX :: add(4) * 10 + (if add(1.5) == 4.5 then 1 else 0)\n\nmain :: function() int {\n    return X\n}\n", 71},
        {"an element beside a parameter", "second :: function[T: numeric](value T) T {\n    return [value, 1 + 1][1]\n}\n\nX :: second(4) * 10 + (if second(0.5) == 2.0 then 1 else 0)\n\nmain :: function() int {\n    return X\n}\n", 21},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
}

// `f01` to `f{count}`, each calling the next and the last trapping, read by `DEEP`; and its E1802's listing: a label
// a frame from the innermost out, past sixteen the eight innermost and the eight outermost and a note (R8).
static void _trap_chain(char *text, size_t size, char *listing, size_t listing_size, uint32_t count)
{
    uint32_t at = 0;
    for (uint32_t index = 1; index < count; index++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "f%02u :: function() int {\n    return f%02u()\n}\n\n", index, index + 1));
    }
    snprintf(text + at, size - at, "f%02u :: function() int {\n    empty := []int{}\n    return empty[0]\n}\n\nDEEP :: f01()\n\nmain :: function() int {\n    return DEEP\n}\n", count);
    uint32_t written = static_cast<uint32_t>(snprintf(listing, listing_size, "E1802 main.pyco:%u `f01()`\n  label main.pyco:%u `empty[0]` trapped here, in `f%02u`\n", 4 * count + 2, 4 * count - 1, count));
    for (uint32_t index = count - 1; index >= 1; index--)
    {
        uint32_t place = count - index; // among the labels, the innermost 0
        if (count <= 16 || place < 8 || place >= count - 8)
        {
            written += static_cast<uint32_t>(snprintf(listing + written, listing_size - written, "  label main.pyco:%u `f%02u()` called here, in `f%02u`\n", 4 * index - 2, index + 1, index));
        }
    }
    if (count > 16)
    {
        snprintf(listing + written, listing_size - written, "  note %u %s between the eighth label and the ninth %s left out\n", count - 16, count - 16 == 1 ? "call" : "calls", count - 16 == 1 ? "is" : "are");
    }
}

void a_trap_labels_its_stack(test::context_t *context)
{
    // E1802's labels (R8, said exactly): one a function's frame from the innermost out, the innermost at the operation
    // that trapped and every other at the call toward it; none for the expression's own frame, so a trap in the
    // expression has none; a frame with no source none of its own, the call through the value that reached it naming
    // it; each frame by its function's name in bytecode; past sixteen, the eight innermost and the eight outermost and
    // a note with the count left out; a trap's own message in a note. Each place's E1802 the same way.
    static char chains[3][4096];
    static char listings[3][2048];
    const uint32_t COUNTS[] = {16, 17, 20};
    for (uint32_t index = 0; index < 3; index++)
    {
        _trap_chain(chains[index], sizeof chains[index], listings[index], sizeof listings[index], COUNTS[index]);
    }
    const program_case_t PROGRAMS[] = {
        _one("two calls deep", "inner :: function(values []int) int {\n    return values[3]\n}\n\nouter :: function() int {\n    return inner([1, 2])\n}\n\nVALUE :: outer()\n\nmain :: function() int {\n    return VALUE\n}\n",
             "E1802 main.pyco:9 `outer()`\n  label main.pyco:2 `values[3]` trapped here, in `inner`\n  label main.pyco:6 `inner([1, 2])` called here, in `outer`\n"),
        _one("five deep through itself", "down :: function(left int) int {\n    if left == 0 {\n        return 1 / left\n    }\n    return down(left - 1)\n}\n\nDEEP :: down(4)\n\nmain :: function() int {\n    return DEEP\n}\n",
             "E1802 main.pyco:8 `down(4)`\n  label main.pyco:3 `/` trapped here, in `down`\n  label main.pyco:5 `down(left - 1)` called here, in `down`\n  label main.pyco:5 `down(left - 1)` called here, in `down`\n"
             "  label main.pyco:5 `down(left - 1)` called here, in `down`\n  label main.pyco:5 `down(left - 1)` called here, in `down`\n"),
        _one("an instance", "span_of :: function[T: numeric]() T {\n    return T.MAXIMUM - T.MINIMUM\n}\n\nSPAN :: span_of[int8]()\n\nmain :: function() int8 {\n    return SPAN\n}\n",
             "E1802 main.pyco:5 `span_of[int8]()`\n  label main.pyco:2 `-` trapped here, in `span_of[int8]`\n"),
        _one("a method", "box :: struct { side int }\n\nbox.ratio :: function(divisor int) int {\n    return this.side / divisor\n}\n\nmeasure :: function() int {\n    held := box{ .side = 3 }\n    return held.ratio(0)\n}\n\nRATIO :: measure()\n\nmain :: function() int {\n    return RATIO\n}\n",
             "E1802 main.pyco:12 `measure()`\n  label main.pyco:4 `/` trapped here, in `box.ratio`\n  label main.pyco:9 `held.ratio(0)` called here, in `measure`\n"),
        _one("a built-in through a function value", "apply :: function(value int, transform function(int) int) int {\n    return transform(value)\n}\n\nthrough :: function() int {\n    return apply(int.MINIMUM, abs)\n}\n\nLEAST :: through()\n\nmain :: function() int {\n    return LEAST\n}\n",
             "E1802 main.pyco:9 `through()`\n  label main.pyco:2 `transform(value)` `abs` called here, in `apply`\n  label main.pyco:6 `apply(int.MINIMUM, abs)` called here, in `through`\n"),
        _one("an assert's message", "checked :: function(health int) int {\n    assert(health > 0, \"health must stay positive, is {health}\")\n    return health\n}\n\nSTART :: checked(-5)\n\nmain :: function() int {\n    return START\n}\n",
             "E1802 main.pyco:6 `checked(-5)`\n  label main.pyco:2 `assert(health > 0, \"health must stay positive, is {health}\")` trapped here, in `checked`\n  note its message: health must stay positive, is -5\n"),
        _one("a must's message", "pick :: function(maybe ?int) int {\n    return must(maybe, \"the count was set\")\n}\n\nCOUNT :: pick(none)\n\nmain :: function() int {\n    return COUNT\n}\n",
             "E1802 main.pyco:5 `pick(none)`\n  label main.pyco:2 `must(maybe, \"the count was set\")` trapped here, in `pick`\n  note its message: the count was set\n"),
        _one("a must in the expression", "find :: function() ?int {\n    return none\n}\n\nCOUNT :: must(find())\n\nmain :: function() int {\n    return COUNT\n}\n", "E1802 main.pyco:5 `must(find())`\n"),
        _one("a field's default", "make :: function() int {\n    empty := []int{}\n    return empty[0]\n}\n\nbox :: struct {\n    side int = make()\n}\n\nmain :: function() int {\n    held := box{}\n    return held.side\n}\n",
             "E1802 main.pyco:7 `make()`\n  label main.pyco:3 `empty[0]` trapped here, in `make`\n"),
        _one("sixteen frames, each labelled", chains[0], listings[0]),
        _one("seventeen, one left out", chains[1], listings[1]),
        _one("twenty, four left out", chains[2], listings[2]),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// A limit's call at a place, after the helpers that make it: `count_up` loops past the steps, `forever` past the
// depth and `big` past the memory. Its listing: E9903 at the call, the place's expression (R18).
static void _limit_at(char *text, size_t size, char *listing, size_t listing_size, uint32_t limit, uint32_t place)
{
    static const char *const HELPERS[] = {
        "count_up :: function(n int) int {\n    total := 0\n    for _ in 0 ..< n {\n        total += 1\n    }\n    return total\n}\n\n",
        "forever :: function(value int) int {\n    return forever(value + 1)\n}\n\n",
        "big :: function() int {\n    made := []int{}\n    made.reserve(20000000)\n    return made.length()\n}\n\n",
    };
    static const uint32_t HELPER_LINES[] = {8, 4, 6};
    static const char *const CALLS[] = {"count_up(10000000)", "forever(0)", "big()"};
    // Each place's text before the call and after it.
    static const char *const BEFORE[] = {"main :: function() int {\n    N :: ", "box :: struct {\n    side int = ", "kind :: enum {\n    water = ", "main :: function() int {\n    local := ["};
    static const char *const AFTER[] = {
        "\n    return N\n}\n",
        "\n}\n\nmain :: function() int {\n    return box{}.side\n}\n",
        "\n}\n\nmain :: function() int {\n    held := kind.water\n    _ = held\n    return 0\n}\n",
        "]int{}\n    return local.length()\n}\n",
    };
    snprintf(text, size, "%s%s%s%s", HELPERS[limit], BEFORE[place], CALLS[limit], AFTER[place]);
    snprintf(listing, listing_size, "E9903 main.pyco:%u `%s`\n", HELPER_LINES[limit] + 2, CALLS[limit]);
}

void each_place_ends_at_each_limit(test::context_t *context)
{
    // 18's limits at each place a constant expression runs (04-2): a body's constant, a field's default, a case's
    // value and a fixed array's length, each past the steps, the depth and the memory, E9903 at its expression, once.
    static char texts[12][1024];
    static char listings[12][128];
    static const char *const NAMES[] = {
        "a body's constant past the steps", "a field's default past the steps", "a case's value past the steps", "a length past the steps",
        "a body's constant past the depth", "a field's default past the depth", "a case's value past the depth", "a length past the depth",
        "a body's constant past the memory", "a field's default past the memory", "a case's value past the memory", "a length past the memory",
    };
    program_case_t programs[12] = {};
    for (uint32_t index = 0; index < 12; index++)
    {
        _limit_at(texts[index], sizeof texts[index], listings[index], sizeof listings[index], index / 4, index % 4);
        programs[index] = _one(NAMES[index], texts[index], listings[index]);
    }
    run_programs(context, programs, PYCO_SCRIPT_COUNT_OF(programs), "main", __FILE__, __LINE__);
}

void unwrapping_forms_run_to_their_values(test::context_t *context)
{
    // U4: `must`, `?.` and `??` are constant where their operands are, by the run (R9): an optional's and a result's
    // value unwrapped, a field read through `?.` from a value and from `none`, and a moved table read by a later run,
    // in place at the optimized level (GR4: string constants' cells, read after later growths moved the cells).
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"`must` on an optional", "find :: function() ?int {\n    return 7\n}\n\nX :: must(find())\n\nmain :: function() int {\n    return X\n}\n", 7},
        {"`must` on a result", "error_kind :: enum { bad }\n\nparse :: function(v int) int or error_kind {\n    if v > 0 {\n        return v\n    }\n    fail error_kind.bad\n}\n\nX :: must(parse(3))\n\nmain :: function() int {\n    return X\n}\n", 3},
        {"`?.` on a value", "box :: struct { side int }\n\nfind :: function() ?box {\n    return box{ .side = 5 }\n}\n\nX :: find()?.side ?? 0\n\nmain :: function() int {\n    return X\n}\n", 5},
        {"`?.` on `none`", "box :: struct { side int }\n\nfind :: function() ?box {\n    return none\n}\n\nX :: find()?.side ?? 9\n\nmain :: function() int {\n    return X\n}\n", 9},
        {"string constants' cells read after later growths moved them", "S0 :: \"xxx\"\n\nf0 :: function() int {\n    return S0.length() + S0.length()\n}\n\nC0 :: f0()\n\nS1 :: \"xxxx\"\n\nf1 :: function() int {\n    return S1.length() + S0.length()\n}\n\nC1 :: f1()\n\nS2 :: \"xxxxx\"\n\nf2 :: function() int {\n    return S2.length() + S0.length()\n}\n\nC2 :: f2()\n\nS3 :: \"xxxxxx\"\n\nf3 :: function() int {\n    return S3.length() + S0.length()\n}\n\nC3 :: f3()\n\nS4 :: \"xxxxxxx\"\n\nf4 :: function() int {\n    return S4.length() + S0.length()\n}\n\nC4 :: f4()\n\nS5 :: \"xxxxxxxx\"\n\nf5 :: function() int {\n    return S5.length() + S0.length()\n}\n\nC5 :: f5()\n\nS6 :: \"xxxxxxxxx\"\n\nf6 :: function() int {\n    return S6.length() + S0.length()\n}\n\nC6 :: f6()\n\nS7 :: \"xxxxxxxxxx\"\n\nf7 :: function() int {\n    return S7.length() + S0.length()\n}\n\nC7 :: f7()\n\nX :: C0 + C1 + C2 + C3 + C4 + C5 + C6 + C7\n\nmain :: function() int {\n    return X\n}\n", 76},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
}

void a_runs_literals_start_from_their_defaults(test::context_t *context)
{
    // AQ494: a struct literal a run builds starts from its struct's default value, made before the run for each
    // struct it reaches, since a compile's struct values are otherwise made after the constants' walk the run is in:
    // a field's default the literal leaves out, the struct defined before the constant and after it, a nested
    // struct's, a generic struct's instance's, and one holding an interface value, built field by field (02 R10).
    // A literal depends on the defaults it leaves out, resolved by need at its check, and on none it gives (06): one
    // whose default runs a literal of its own struct leaving that field out is a cycle, one giving every field is not;
    // and a fixed array's default reads its element's. A default that calls, on a struct defined after the constant,
    // in a run's literal and in a folded one; the walk finds a literal's defaults by its syntax, and where the syntax
    // names no struct (a type parameter's `T{}` and `[2]T{}` in an instance) the check's need alone resolves them. A
    // literal through an alias or a distinct type depends on what it leaves out alone, as one naming its struct does.
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"the struct before the constant", "point :: struct { x int = 1, y int }\n\nmake :: function(v int) point {\n    return point { .y = v }\n}\n\nX :: make(2).x * 10 + make(2).y\n\nmain :: function() int {\n    return X\n}\n", 12},
        {"the struct after the constant", "X :: make(2).x * 10 + make(2).y\n\nmake :: function(v int) point {\n    return point { .y = v }\n}\n\npoint :: struct { x int = 1, y int }\n\nmain :: function() int {\n    return X\n}\n", 12},
        {"a nested struct's default", "inner :: struct { a int = 4 }\n\nouter :: struct { i inner, b int = 5 }\n\nmake :: function() outer {\n    return outer { .b = 6 }\n}\n\nX :: make().i.a * 10 + make().b\n\nmain :: function() int {\n    return X\n}\n", 46},
        {"a generic struct's instance", "box[T: defaulted] :: struct { v T, n int = 7 }\n\nmake :: function() box[int] {\n    return box[int] { .v = 3 }\n}\n\nX :: make().n * 10 + make().v\n\nmain :: function() int {\n    return X\n}\n", 73},
        {"a default whose run builds its struct giving every field", "point :: struct { x int = make(5).y, y int }\n\nmake :: function(value int) point {\n    return point { .x = 1, .y = value }\n}\n\nX :: point{}.x * 10 + point{}.y\n\nmain :: function() int {\n    return X\n}\n", 50},
        {"a left-out default that calls, its struct defined after the constant", "X :: make(2).x * 10 + make(2).y\n\nmake :: function(v int) point {\n    return point { .y = v }\n}\n\npoint :: struct { x int = one(), y int }\n\none :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return X\n}\n", 12},
        {"a fixed array's default that calls, its struct defined after the constant", "X :: make()\n\nmake :: function() int {\n    cells := [2]point{}\n    return cells[1].x * 10 + cells[0].y\n}\n\npoint :: struct { x int = four(), y int = 2 }\n\nfour :: function() int {\n    return 4\n}\n\nmain :: function() int {\n    return X\n}\n", 42},
        {"a folded literal's left-out default that calls, its struct defined after the constant", "X :: point { .y = 2 }.x * 10 + point { .y = 2 }.y\n\npoint :: struct { x int = one(), y int }\n\none :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return X\n}\n", 12},
        {"a folded fixed array's default that calls, its struct defined after the constant", "C :: [2]point{}\n\nX :: C[1].x * 10 + C[0].y\n\npoint :: struct { x int = four(), y int = 2 }\n\nfour :: function() int {\n    return 4\n}\n\nmain :: function() int {\n    return X\n}\n", 42},
        {"a generic's literal of its parameter, whose syntax names no struct, its default calling", "make :: function[T: defaulted]() T {\n    return T{}\n}\n\nX :: make[point]().x * 10 + make[point]().y\n\npoint :: struct { x int = four(), y int = 2 }\n\nfour :: function() int {\n    return 4\n}\n\nmain :: function() int {\n    return X\n}\n", 42},
        {"a generic's fixed array of its parameter, whose syntax names no struct, its default calling", "cells :: function[T: defaulted]() [2]T {\n    return [2]T{}\n}\n\nX :: cells[point]()[1].x * 10 + cells[point]()[0].y\n\npoint :: struct { x int = four(), y int = 2 }\n\nfour :: function() int {\n    return 4\n}\n\nmain :: function() int {\n    return X\n}\n", 42},
        {"a literal through an alias, its left-out default calling", "X :: make(2).x * 100 + make(2).y\n\nmake :: function(value int) spot {\n    return spot { .y = value }\n}\n\nspot :: point\n\npoint :: struct { x int = base() + 1, y int }\n\nbase :: function() int {\n    return 40\n}\n\nmain :: function() int {\n    return X\n}\n", 4102},
        {"a default whose run builds its struct through an alias giving every field", "point :: struct { x int = make(5).y, y int }\n\nspot :: point\n\nmake :: function(value int) spot {\n    return spot { .x = 1, .y = value }\n}\n\nX :: point{}.x * 10 + point{}.y\n\nmain :: function() int {\n    return X\n}\n", 50},
        {"a default whose run builds its struct through a distinct type giving every field", "point :: struct { x int = make(5).y, y int }\n\nspot :: distinct point\n\nmake :: function(value int) spot {\n    return spot { .x = 1, .y = value }\n}\n\nX :: point{}.x * 10 + point{}.y\n\nmain :: function() int {\n    return X\n}\n", 50},
        {"a folded literal through an alias giving every field, a default reading it", "point :: struct { x int = P.y, y int }\n\nspot :: point\n\nP :: spot { .x = 1, .y = 2 }\n\nX :: point{}.x * 100 + P.x * 10 + P.y\n\nmain :: function() int {\n    return X\n}\n", 212},
        {"a folded literal through a distinct type giving every field, a default reading it", "point :: struct { x int = P.y, y int }\n\nspot :: distinct point\n\nP :: spot { .x = 1, .y = 2 }\n\nX :: point{}.x * 100 + P.x * 10 + P.y\n\nmain :: function() int {\n    return X\n}\n", 212},
        {"a fixed array of a struct defined after the constant", "X :: make()\n\nmake :: function() int {\n    cells := [2]point{}\n    return cells[1].x * 10 + cells[0].y\n}\n\npoint :: struct { x int = 4, y int = 2 }\n\nmain :: function() int {\n    return X\n}\n", 42},
        {"a struct holding an interface value", "shape :: interface {\n    area :: function() int\n}\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\nholder :: struct { s shape, n int = 3 }\n\nmeasure :: function() int {\n    held := holder { .s = square { .side = 2 } }\n    return held.n * 10 + held.s.area()\n}\n\nX :: measure()\n\nmain :: function() int {\n    return X\n}\n", 34},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
    const program_file_t cycle[] = {{"main.pyco", "point :: struct { x int = make(1).y, y int }\n\nmake :: function(v int) point {\n    return point { .y = v }\n}\n\nP :: make(2)\n\nmain :: function() int {\n    return P.x\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, cycle, 1, "main", &compiled);
    if (!lists_as(context, &compiled, "E0210 main.pyco:1 `x`\n  label main.pyco:3 `make` in the cycle\n", "a default whose run builds its own struct"))
    {
        test::fail_at(context, __FILE__, __LINE__, "a default whose run builds its own struct");
    }
    destroy_program(&compiled);
}

void constant_matches_bind_their_parts(test::context_t *context)
{
    // R23 (AQ496): a `match` is a constant expression when its value and its arms are, each binding a typed constant
    // of its arm naming a part of the value, never a local: folded where the value is constant, run where it is a
    // call's; an alternative's, a result's and a nested match's; only the arm taken evaluated; an inline function
    // in an arm capturing what the run alone knows; a field's default; and each arm checked as written (E0201,
    // W0201, E0209 for a local beside a binding), a trap in the arm taken at the call it made (R8).
    struct ran_t
    {
        const char *name;
        const char *text;
        uint64_t bits;
    };
    const ran_t RUNS[] = {
        {"a module constant over a call's value, run", "kind :: enum { a(v int), b }\n\nf :: function() kind {\n    return kind.a(3)\n}\n\nX :: match f() {\n    .a(v) => v\n    .b => 0\n}\n\nmain :: function() int {\n    return X\n}\n", 3},
        {"a match as a call's argument", "kind :: enum { a(v int), b }\n\ng :: function(x int) int {\n    return x\n}\n\nX :: g(match kind.a(3) {\n    .a(v) => v\n    .b => 0\n})\n\nmain :: function() int {\n    return X\n}\n", 3},
        {"two bindings, folded", "kind :: enum { a(v int), b(w int, u int) }\n\nX :: match kind.b(4, 5) {\n    .a(v) => v\n    .b(w, u) => w * 10 + u\n}\n\nmain :: function() int {\n    return X\n}\n", 45},
        {"an alternative after the first matched", "kind :: enum { a(v int), b(w int, v int), c }\n\nX :: match kind.b(2, 7) {\n    .a(v) | .b(_, v) => v\n    .c => 0\n}\n\nmain :: function() int {\n    return X\n}\n", 7},
        {"a result taken apart, its error matched again", "bad :: enum { low, high(n int) }\n\nparse :: function(v int) int or bad {\n    if v > 0 {\n        return v\n    }\n    fail bad.high(9)\n}\n\nX :: match parse(-1) {\n    .ok(value) => value\n    .failed(reason) => match reason {\n        .low => 1\n        .high(n) => n * 100\n    }\n}\n\nmain :: function() int {\n    return X\n}\n", 900},
        {"the arm not taken traps", "kind :: enum { a(v int), b(w int) }\n\ndivide :: function(x int, y int) int {\n    return x / y\n}\n\nX :: match kind.a(6) {\n    .a(v) => v\n    .b(w) => divide(w, 0)\n}\n\nmain :: function() int {\n    return X\n}\n", 6},
        {"an inline function capturing a binding the run alone knows", "kind :: enum { a(v int), b }\n\nf :: function() kind {\n    return kind.a(3)\n}\n\napply :: function(g function(int) int) int {\n    return g(1)\n}\n\nX :: match f() {\n    .a(v) => apply(function(x int) int { return x + v })\n    .b => 0\n}\n\nmain :: function() int {\n    return X\n}\n", 4},
        {"a match nested in an arm, each binding its own", "kind :: enum { a(v int), b(w int) }\n\nX :: match kind.a(2) {\n    .a(v) => v * 10 + match kind.b(5) {\n        .a(q) => q\n        .b(w) => w + v\n    }\n    .b(w) => w\n}\n\nmain :: function() int {\n    return X\n}\n", 27},
        {"a field's default", "kind :: enum { a(v int), b }\n\nbox :: struct { n int = match kind.a(5) {\n    .a(v) => v\n    .b => 0\n} }\n\nX :: box{}.n\n\nmain :: function() int {\n    return X\n}\n", 5},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RUNS); index++)
    {
        const program_file_t files[] = {{"main.pyco", RUNS[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        semantic::symbol_t constant = _constant_named(&compiled, "X");
        bool same = lists_as(context, &compiled, "", RUNS[index].name) && compiled.model.status == semantic::status_t::compiled && constant._value != 0 &&
                    semantic::constant(&compiled.model, semantic::symbol(&compiled.model, constant).value).bits == RUNS[index].bits;
        if (!same)
        {
            printf("`%s` ends %u\n", RUNS[index].name, static_cast<uint32_t>(compiled.model.status));
            test::fail_at(context, __FILE__, __LINE__, RUNS[index].name);
        }
        destroy_program(&compiled);
    }
    struct listed_t
    {
        const char *name;
        const char *text;
        const char *listing;
    };
    const listed_t LISTED[] = {
        {"the arm taken traps, at the call it made", "kind :: enum { a(v int), b(w int) }\n\ndivide :: function(x int, y int) int {\n    return x / y\n}\n\nX :: match kind.b(6) {\n    .a(v) => v\n    .b(w) => divide(w, 0)\n}\n\nmain :: function() int {\n    return X\n}\n", "E1802 main.pyco:9 `divide(w, 0)`\n  label main.pyco:4 `/` trapped here, in `divide`\n"},
        {"a binding against a module function's name", "kind :: enum { a(v int), b }\n\nv :: function() int {\n    return 4\n}\n\nX :: match kind.a(6) {\n    .a(v) => v\n    .b => 0\n}\n\nmain :: function() int {\n    return X + v()\n}\n", "E0201 main.pyco:8 `v`\n  label main.pyco:3 `v` declared here first\n"},
        {"an unused binding", "kind :: enum { a(v int), b }\n\nX :: match kind.a(6) {\n    .a(v) => 1\n    .b => 0\n}\n\nmain :: function() int {\n    return X\n}\n", "W0201 main.pyco:4 `v`\n"},
        {"a body's constant: a local in its arm", "kind :: enum { a(v int), b }\n\nmain :: function() int {\n    n := 3\n    K :: match kind.a(8) {\n        .a(v) => v + n\n        .b => 0\n    }\n    return K\n}\n", "E0209 main.pyco:6 `n`\n"},
        {"a body's constant's binding", "kind :: enum { a(v int), b }\n\nmain :: function() int {\n    K :: match kind.a(8) {\n        .a(v) => v\n        .b => 0\n    }\n    return K\n}\n", ""},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LISTED); index++)
    {
        const program_file_t files[] = {{"main.pyco", LISTED[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, LISTED[index].listing, LISTED[index].name));
        destroy_program(&compiled);
    }
}

void a_traps_label_stands_at_its_own_row(test::context_t *context)
{
    // The auditor's condition on R30's fallback (006/04 R30): in the compile-time program a row the IR gives no range
    // stands at its function's name, but only a row that cannot trap in a host's program, so a trap's innermost label
    // (E1802) is always its own operation's place, never the name's. Each body traps a different way in `trapping`,
    // whose name is line 3's alone: the label is on a line of the body.
    static const char *const BODIES[] = {
        "    values := []int{}\n    return values[n]\n",
        "    return 5 / n\n",
        "    return 5 % n\n",
        "    big := int.MAXIMUM - n\n    return big + 1\n",
        "    wide := 300 + n\n    return int(int8(wide))\n",
        "    values := []int{}\n    return values.pop() + n\n",
        "    text := \"abc\"\n    part := text[n ..< 7]\n    return part.length()\n",
        "    made := []int{}\n    made.reserve(n - 1)\n    return made.length()\n",
        "    made := strings.pad_left(\"x\", 3, n - 1)\n    return made.length()\n",
        "    return math.div_floor(5, n)\n",
        "    assert(n == 1, \"n is {n}\")\n    return n\n",
    };
    compiler_t *compiler = create_compiler();
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    for (const char *body : BODIES)
    {
        char text[1024];
        snprintf(text, sizeof text, "import math\nimport strings\ntrapping :: function(n int) int {\n%s}\n\nK :: trapping(0)\n\nmain :: function() int {\n    return K\n}\n", body);
        program_t *program = nullptr;
        compile_options_t options = {};
        options.required_entry = {.data = "main", .length = 4};
        compiled_t ended = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
        text_t listing = diagnostics_text(compiler);
        char copy[2048] = {};
        memcpy(copy, listing.data, listing.length < sizeof copy - 1 ? listing.length : sizeof copy - 1);
        // The label's line: "main.pyco:<line>:<column>: note: trapped here, in `trapping`", its line's start found
        // back from the note. Every line from 4 is the body's, so a label there is not the name's.
        const char *note = strstr(copy, ": note: trapped here, in `trapping`");
        const char *start = note;
        while (start != nullptr && start > copy && start[-1] != '\n')
        {
            start--;
        }
        uint32_t line = start != nullptr && strncmp(start, "main.pyco:", 10) == 0 ? static_cast<uint32_t>(strtoul(start + 10, nullptr, 10)) : 0;
        bool placed = ended != compiled_t::compiled && strstr(copy, "error E1802") != nullptr && line >= 4;
        if (!placed)
        {
            printf("a trap's label not at its own row:\n%s\n%s\n", text, copy);
        }
        PYCO_SCRIPT_CHECK(context, placed);
        if (program != nullptr)
        {
            destroy(program);
        }
    }
    destroy(compiler);
}
