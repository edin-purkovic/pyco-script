// tests/semantic/struct_tests.cpp - structs in the checker (plans/005-data 01, R1, R2, R11, R12, S1, S4): definitions
// and their containment, nominal types, literals and fields, defaults and constants resolved together, field paths in
// exclusivity, writes through fields, the public face of exported structs, and a struct's limits. The examples of 06,
// 11 and 17 are the spec suite's; these hold what no example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <pyco-script/src/bytecode/bytecode.h> // RECORD_DEPTH_MAXIMUM, the checker's and the loader's (R21)

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void struct_definitions_are_checked(test::context_t *context)
{
    // E0601 at the later field, labelled at the first; E0603 once per cycle of containment by value (R1), at the first
    // field in program order on it, its type, labelled at each other struct's, every struct of it then in error so its
    // uses are quiet, and a struct that only holds one of the cycle's no part of it; a struct's type is its definition
    // (nominal), so two of the same fields are two types (E0301); an unknown field type E0315.
    const program_case_t PROGRAMS[] = {
        _one("a field twice", "point :: struct { x int, y int, x float }\n\nmain :: function() int {\n    return 0\n}\n", "E0601 main.pyco:1 `x`\n  label main.pyco:1 `x` declared here first\n"),
        _one("itself", "node :: struct { value int, next node }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `node`\n"),
        _one("two in a cycle", "first :: struct { a int, b second }\nsecond :: struct { c first }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `second`\n  label main.pyco:2 `first` in the cycle\n"),
        _one("three in a cycle, entered from its last",
             "outside :: struct { held third }\nfirst :: struct { b second }\nsecond :: struct { c third }\nthird :: struct { d first }\n\nmain :: function() int {\n    spot := outside{}\n    return 0\n}\n",
             "E0603 main.pyco:2 `second`\n  label main.pyco:3 `third` in the cycle\n  label main.pyco:4 `first` in the cycle\n"),
        // Two cycles finished in one walk, `third` and `fourth`'s first: `first`'s field of `third` then holds a
        // finished record, no member of `first`'s cycle, so E0603 is at its field of `second` (005/04-1, AQ114: a mark
        // left set on the finished cycle would put it at `third`).
        _one("two cycles finished in one walk",
             "first :: struct { c third, b second }\nsecond :: struct { a first }\nthird :: struct { d fourth }\nfourth :: struct { c third }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `second`\n  label main.pyco:2 `first` in the cycle\nE0603 main.pyco:3 `fourth`\n  label main.pyco:4 `third` in the cycle\n"),
        _one("two of the same fields", "first :: struct { x int }\nsecond :: struct { x int }\n\nmain :: function() bool {\n    a := first{}\n    b := second{}\n    return a == b\n}\n",
             "E0301 main.pyco:7 `a == b`\n  label main.pyco:7 `a` this is `first`\n  label main.pyco:7 `b` this is `second`\n"),
        _one("an unknown field type", "point :: struct { x vector }\n\nmain :: function() int {\n    return 0\n}\n", "E0315 main.pyco:1 `vector`\n"),
        _one("a field misnamed", "point :: struct { firstX int }\n\nmain :: function() int {\n    return point{}.firstX\n}\n", "E0207 main.pyco:1 `firstX`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // A struct defined in a body is E0212 alone, its fields no one's: M4a has structs, so nothing is `unsupported`.
    const program_file_t files[] = {{"main.pyco", "main :: function() int {\n    spot :: struct { x int }\n    return 0\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "E0212 main.pyco:2 `spot`\n", "a struct in a body") && compiled.model.status == semantic::status_t::failed);
    destroy_program(&compiled);
}

void struct_literals_and_fields_are_checked(test::context_t *context)
{
    // A literal's values (06): E0604 with the nearest field, the first of equally near ones, E0605, E0606 with the
    // name it needs, E0316 for a value of another type; E0607 for a type where a value goes, a struct's or a scalar's;
    // a field read E0604 on a struct that has none, and on a scalar; a struct has `==` and `!=` and no other operator
    // (E0302).
    const program_case_t PROGRAMS[] = {
        _one("a field it does not have", "point :: struct { width int, height int }\n\nmain :: function() int {\n    return point { .wdth = 1 }.width\n}\n",
             "E0604 main.pyco:4 `wdth`\n  note the nearest field is `width`\n"),
        _one("a field read it does not have", "point :: struct { width int, height int }\n\nmain :: function() int {\n    return point{}.heigth\n}\n",
             "E0604 main.pyco:4 `heigth`\n  note the nearest field is `height`\n"),
        _one("the first of the nearest", "point :: struct { ab int, ac int }\n\nmain :: function() int {\n    return point { .ad = 1 }.ab\n}\n", "E0604 main.pyco:4 `ad`\n  note the nearest field is `ab`\n"),
        _one("a scalar's field", "main :: function() int {\n    count := 1\n    return count.size\n}\n", "E0604 main.pyco:3 `size`\n"),
        _one("a field twice", "point :: struct { x int, y int }\n\nmain :: function() int {\n    return point { .x = 1, .y = 2, .x = 3 }.y\n}\n", "E0605 main.pyco:4 `.x`\n"),
        _one("values with no names", "point :: struct { x int, y int }\n\nmain :: function() int {\n    return point { 1, 2, 3 }.y\n}\n",
             "E0606 main.pyco:4 `1`\nE0606 main.pyco:4 `2`\nE0606 main.pyco:4 `3`\n"),
        _one("a value of another type", "point :: struct { x int, y int }\n\nmain :: function() int {\n    return point { .x = 1.5 }.y\n}\n", "E0305 main.pyco:4 `1.5`\n"),
        _one("a struct of another type", "inner :: struct { x int }\nouter :: struct { held inner }\nother :: struct { x int }\n\nmain :: function() int {\n    return outer { .held = other{} }.held.x\n}\n",
             "E0316 main.pyco:6 `other{}`\n"),
        _one("a struct's name as a value", "point :: struct { x int }\n\nmain :: function() int {\n    spot := point\n    return 0\n}\n", "E0607 main.pyco:4 `point`\n"),
        _one("a scalar type's name as a value", "LIMIT :: int + 1\n\nmain :: function() int {\n    return 0\n}\n", "E0607 main.pyco:1 `int`\n"),
        _one("arithmetic", "point :: struct { x int }\n\nmain :: function() int {\n    total := point{} + point{}\n    return 0\n}\n", "E0302 main.pyco:4 `point{} + point{}`\n"),
        _one("ordering", "point :: struct { x int }\n\nmain :: function() bool {\n    return point{} < point{}\n}\n", "E0302 main.pyco:4 `point{} < point{}`\n"),
        // AQ104: an untyped constant beside a struct, either side, a compound assignment's too, and beside a distinct
        // struct, is E0302 and nothing else, never an error unreported.
        _one("a constant beside a struct", "point :: struct { x int }\n\nmain :: function() int {\n    spot := point{}\n    total := spot + 1\n    other := 1 + spot\n    third := spot * 1.5\n    return 0\n}\n",
             "E0302 main.pyco:5 `spot + 1`\nE0302 main.pyco:6 `1 + spot`\nE0302 main.pyco:7 `spot * 1.5`\n"),
        _one("a constant added to a struct", "point :: struct { x int }\n\nmain :: function() int {\n    spot := point{}\n    spot += 1\n    return spot.x\n}\n", "E0302 main.pyco:5 `spot += 1`\n"),
        _one("a constant beside a distinct struct", "point :: struct { x int }\npose :: distinct point\n\nmain :: function() int {\n    p := pose{}\n    total := p + 1\n    return 0\n}\n", "E0302 main.pyco:6 `p + 1`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // E0606's fixes, each the field's name before its value.
    const program_file_t files[] = {{"main.pyco", "point :: struct { x int, y int }\n\nmain :: function() int {\n    return point { 1, y = 2 }.y\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, fixed_text(&compiled, 0, &out) && same_text(core::view(&out), "machine `name the field`\npoint :: struct { x int, y int }\n\nmain :: function() int {\n    return point { .x = 1, y = 2 }.y\n}\n"));
    core::clear(&out.bytes);
    PYCO_SCRIPT_CHECK(context, fixed_text(&compiled, 1, &out) && same_text(core::view(&out), "machine `name the field`\npoint :: struct { x int, y int }\n\nmain :: function() int {\n    return point { 1, .y = 2 }.y\n}\n"));
    core::destroy(&out.bytes);
    destroy_program(&compiled);
}

void fields_are_written_to_any_depth(test::context_t *context)
{
    // A field of a variable, or of a field of one, to any depth (06 "Fields"); its variable's own error otherwise:
    // E0204 for a constant's, E0507 and E0512 for a parameter's, E0413 for a call's result.
    const program_case_t PROGRAMS[] = {
        _one("to any depth", "inner :: struct { x int }\nouter :: struct { held inner }\n\nmain :: function() int {\n    spot := outer{}\n    spot.held.x = 3\n    spot.held.x += 1\n    spot.held.x++\n    return spot.held.x\n}\n", ""),
        _one("a constant's", "point :: struct { x int }\n\nORIGIN :: point{}\n\nmain :: function() int {\n    ORIGIN.x = 1\n    return 0\n}\n", "E0204 main.pyco:6 `ORIGIN`\n"),
        _one("a by-value parameter's", "point :: struct { x int }\n\nmove :: function(spot point) {\n    spot.x = 1\n}\n\nmain :: function() int {\n    move(point{})\n    return 0\n}\n",
             "E0507 main.pyco:4 `spot`\n  note a by-value parameter is the caller's value, copied: make it `&mutable` for the caller's variable to change, or copy it into a local\n"),
        _one("a `&` parameter's", "point :: struct { x int }\n\nmove :: function(&spot point) {\n    spot.x = 1\n}\n\nmain :: function() int {\n    move(point{})\n    return 0\n}\n",
             "E0512 main.pyco:4 `spot`\n  note a `&` parameter only reads the caller's value: make it `&mutable` for the caller's variable to change\n"),
        _one("a `&mutable` parameter's", "point :: struct { x int }\n\nmove :: function(&mutable spot point) {\n    spot.x = 1\n}\n\nmain :: function() int {\n    spot := point{}\n    move(&mutable spot)\n    return spot.x\n}\n", ""),
        _one("a call's", "point :: struct { x int }\n\nmake :: function() point {\n    return point{}\n}\n\nmain :: function() int {\n    make().x = 1\n    return 0\n}\n", "E0413 main.pyco:8 `make().x`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void defaults_and_constants_resolve_together(test::context_t *context)
{
    // R2 as Q-R2 rules it: a field's default is a node of the constants' walk, so a cycle through defaults and
    // constants, or defaults alone, is E0210 at its first member in program order, a field written with its struct,
    // labelled at the others; a default of a struct in error by E0603 is quiet. A literal of constant values is a
    // constant, and a field of a constant folds.
    const program_case_t PROGRAMS[] = {
        _one("through a constant", "point :: struct { x int = LIMIT }\n\nLIMIT :: point{}.x + 1\n\nmain :: function() int {\n    return 0\n}\n",
             "E0210 main.pyco:1 `x`\n  label main.pyco:3 `LIMIT` in the cycle\n"),
        _one("defaults alone", "a :: struct { b b_type = b_type{} }\nb_type :: struct { x int = a{}.b.x }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0210 main.pyco:1 `b`\n  label main.pyco:2 `x` in the cycle\n"),
        _one("its own default", "point :: struct { x int = point{}.x }\n\nmain :: function() int {\n    return 0\n}\n", "E0210 main.pyco:1 `x`\n"),
        _one("a struct that holds itself", "a :: struct { b b_type = b_type{} }\nb_type :: struct { a a = a{} }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `b_type`\n  label main.pyco:2 `a` in the cycle\n"),
        _one("a default not constant", "point :: struct { x int = count }\n\nmain :: function() int {\n    count := 1\n    return point{}.x + count\n}\n", "E0202 main.pyco:1 `count`\n"),
        // A literal depends only on the defaults it leaves out: one that names every field reads no default, so a
        // default may hold a literal of its own struct (AQ64's C).
        _one("its own struct's literal, every field named", "pair :: struct { a int = pair { .a = 5, .b = 0 }.a + 1, b int }\n\nmain :: function() int {\n    return pair{}.a\n}\n", ""),
        _one("a default of another type", "point :: struct { x int = 1.5 }\n\nmain :: function() int {\n    return 0\n}\n", "E0305 main.pyco:1 `1.5`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    const program_file_t files[] = {{"main.pyco", "inner :: struct { x int = 2, y float }\nouter :: struct { held inner, z int = 7 }\n\nORIGIN :: outer { .z = 1 }\nHELD :: ORIGIN.held.x\nSAME :: ORIGIN == outer { .z = 1 }\nOTHER :: ORIGIN != outer{}\n\nmain :: function() int {\n    return HELD\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:6 `SAME`\nW0203 main.pyco:7 `OTHER`\n", "constants") && compiled.model.status == semantic::status_t::compiled);
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "ORIGIN", "outer { inner { 2, 0.0 }, 1 }") && value_is(context, &compiled, "HELD", "2"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "SAME", "true") && value_is(context, &compiled, "OTHER", "true"));
    destroy_program(&compiled);
    // E0210's message writes a field with its struct: `b_type.x` (Q-R2).
    const program_file_t cycle[] = {{"main.pyco", "a :: struct { b b_type = b_type{} }\nb_type :: struct { x int = a{}.b.x }\n\nmain :: function() int {\n    return 0\n}\n"}};
    compile_program(context->allocator, context->allocator, cycle, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, diagnostics::count(&compiled.diagnostics) == 1 && same_text(diagnostics::diagnostic(&compiled.diagnostics, 0).message, "`a.b` depends on itself"));
    destroy_program(&compiled);
}

void a_default_is_made_of_a_results_success(test::context_t *context)
{
    // AQ532 (06 "Default values"): `T or E`'s default is `ok` of `T{}`, so a field of one depends on what its success
    // is made of, wherever that is defined, as a field of `T` does: a struct's fields, an enum's cases, through fixed
    // arrays, aliases, distinct types, results and a first payload. It is found by the type's syntax where the field
    // is a definition's, and by the type where it is an instance's. A cycle through it is E0210. An optional's, an
    // array's and a map's defaults are made of nothing, and a result's error is no part of its default, so a program
    // that loops through one of them compiles.
    static const program_case_t PROGRAMS[] = {
        _one("a struct, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r size or fault, n int = 4 }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a struct, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nholder :: struct { r size or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("a fixed array of a struct, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r [2]size or fault, n int = 4 }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a fixed array of a struct, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nholder :: struct { r [2]size or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("in a fixed array, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r [2](size or fault), n int = 4 }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("in a fixed array, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nholder :: struct { r [2](size or fault), n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("in a result, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r (size or fault) or fault, n int = 4 }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("in a result, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nholder :: struct { r (size or fault) or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("an enum, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r level or fault, n int = 4 }\n\nlevel :: enum { low = 3, high }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("an enum, above it",
             "fault :: enum { worse, bad(code int) }\n\nlevel :: enum { low = 3, high }\n\nholder :: struct { r level or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("an enum with payloads, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r shape or fault, n int = 4 }\n\nshape :: enum { boxed(of size), empty }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("an enum with payloads, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nshape :: enum { boxed(of size), empty }\n\nholder :: struct { r shape or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("through an alias, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r outcome, n int = 4 }\n\noutcome :: size or fault\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("through an alias, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\noutcome :: size or fault\n\nholder :: struct { r outcome, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("through a distinct type, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r outcome, n int = 4 }\n\noutcome :: distinct size or fault\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("through a distinct type, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\noutcome :: distinct size or fault\n\nholder :: struct { r outcome, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("in an enum's first payload, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r shape, n int = 4 }\n\nshape :: enum { boxed(of size or fault), empty }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("in an enum's first payload, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nshape :: enum { boxed(of size or fault), empty }\n\nholder :: struct { r shape, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("a generic's instance, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r pair[size] or fault, n int = 4 }\n\npair[T] :: struct { first T, second T }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a generic's instance, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\npair[T] :: struct { first T, second T }\n\nholder :: struct { r pair[size] or fault, n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("a type argument, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r pair[size or fault], n int = 4 }\n\npair[T] :: struct { first T, second T }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a type argument, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\npair[T] :: struct { first T, second T }\n\nholder :: struct { r pair[size or fault], n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("a type parameter, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r pair[size], n int = 4 }\n\npair[T] :: struct { first T or fault, second T }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a type parameter, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\npair[T] :: struct { first T or fault, second T }\n\nholder :: struct { r pair[size], n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("in a generic enum's first payload, below it",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r state[size], n int = 4 }\n\nstate[T] :: enum { ready(last T or fault), done }\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("in a generic enum's first payload, above it",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\nstate[T] :: enum { ready(last T or fault), done }\n\nholder :: struct { r state[size], n int = 4 }\n\nmain :: function() int {\n    made := holder{}\n    return made.n\n}\n", ""),
        _one("a parameter's type alone",
             "fault :: enum { worse, bad(code int) }\n\nsize :: struct { width int = 3, height int }\n\npair[T] :: struct { first T }\n\ntaken :: function(a pair[size or fault]) bool {\n    return a.first is .failed(_)\n}\n\nmain :: function() bool {\n    return taken(pair[size or fault]{})\n}\n", ""),
        _one("several values, a generic's by inference",
             "main :: function() bool {\n    made := wrap(both(1))\n    return made.first is .failed(_)\n}\n\npair[T] :: struct { first T, second int }\n\nwrap :: function[T](value T) pair[T] {\n    return pair[T]{ .first = value }\n}\n\nboth :: function(n int) (int, size) or fault {\n    if n > 3 {\n        fail fault.bad(n)\n    }\n    return n, size{}\n}\n\nsize :: struct { width int = 3, height int }\n\nfault :: enum { worse, bad(code int) }\n", ""),
        _one("a cycle: no result",
             "holder :: struct { r size, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("a cycle: a struct",
             "holder :: struct { r size or fault, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("a cycle: in a fixed array",
             "holder :: struct { r [2](size or fault), n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("a cycle: in a result",
             "holder :: struct { r (size or fault) or fault, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("a cycle: through an alias",
             "holder :: struct { r outcome, n int = 4 }\n\noutcome :: size or fault\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("a cycle: through a distinct type",
             "holder :: struct { r outcome, n int = 4 }\n\noutcome :: distinct size or fault\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("a cycle: in an enum's first payload",
             "holder :: struct { r shape, n int = 4 }\n\nshape :: enum { boxed(of size or fault), empty }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `of` in the cycle\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("a cycle: a type argument",
             "holder :: struct { r pair[size or fault], n int = 4 }\n\npair[T] :: struct { first T }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `first` in the cycle\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("a cycle: an instance in a result",
             "holder :: struct { r pair[size] or fault, n int = 4 }\n\npair[T] :: struct { first T }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `first` in the cycle\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("a cycle: in a generic enum's first payload",
             "holder :: struct { r state[size], n int = 4 }\n\nstate[T] :: enum { ready(last T or fault), done }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0210 main.pyco:1 `r`\n  label main.pyco:3 `last` in the cycle\n  label main.pyco:5 `width` in the cycle\n  label main.pyco:7 `count` in the cycle\n"),
        _one("no cycle: an optional's",
             "holder :: struct { r ?size, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: an optional's result",
             "holder :: struct { r ?(size or fault), n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a result's optional",
             "holder :: struct { r ?size or fault, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: an array's",
             "holder :: struct { r []size, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a result's array",
             "holder :: struct { r []size or fault, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a map's",
             "holder :: struct { r [int: size], n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a result's map",
             "holder :: struct { r [int: size] or fault, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a result's error",
             "holder :: struct { r int or trouble, n int = 4 }\n\ntrouble :: enum { hurt(of size), none_left }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: a type argument's error",
             "holder :: struct { r pair[int or trouble], n int = 4 }\n\npair[T] :: struct { first T }\n\ntrouble :: enum { hurt(of size), none_left }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("no cycle: an enum's later payload",
             "holder :: struct { r shape or fault, n int = 4 }\n\nshape :: enum { empty, boxed(of size) }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := holder{}\n    return made.n\n}\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", ""),
        _one("contained by value, no result",
             "size :: struct { width int, again size }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0603 main.pyco:1 `size`\n"),
        _one("contained by value, through a result",
             "size :: struct { width int, again size or fault }\n\nfault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    return size{}.width\n}\n", "E0603 main.pyco:1 `size or fault`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void exclusivity_holds_for_field_paths(test::context_t *context)
{
    // S1 (11 "Exclusivity"): two fields of one variable do not overlap, a variable overlaps each of its fields, and a
    // later argument may not change a field an earlier one passes by reference (AQ60's (B)).
#define PATHS                                                                                                                      \
    "inner :: struct { x int, y int }\nouter :: struct { held inner, z int }\n\n"                                                  \
    "swap :: function(&mutable first int, &mutable second int) {\n    held := first\n    first = second\n    second = held\n}\n\n" \
    "move :: function(&mutable target outer, &amount int) {\n    target.z += amount\n}\n\n"                                        \
    "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\n"
    const program_case_t PROGRAMS[] = {
        _one("two fields", PATHS "main :: function() int {\n    spot := outer{}\n    swap(&mutable spot.held.x, &mutable spot.held.y)\n    swap(&mutable spot.held.x, &mutable spot.z)\n    return spot.z\n}\n",
             "W0203 main.pyco:10 `move`\nW0203 main.pyco:14 `bump`\n"),
        _one("a field and its struct", PATHS "main :: function() int {\n    spot := outer{}\n    swap(&mutable spot.held.x, &mutable spot.held.x)\n    return spot.z\n}\n",
             "E0511 main.pyco:21 `spot.held.x`\n  label main.pyco:21 `spot.held.x` passed here too\n"),
        _one("a variable and its field", PATHS "main :: function() int {\n    spot := outer{}\n    move(&mutable spot, spot.held.x)\n    return spot.z\n}\n",
             "E0511 main.pyco:21 `spot.held.x`\n  label main.pyco:21 `spot` passed here too\n"),
        _one("read by a later argument by value", PATHS "add :: function(&mutable target int, amount int) {\n    target += amount\n}\n\nmain :: function() int {\n    spot := outer{}\n    add(&mutable spot.z, spot.z + 1)\n    return spot.z\n}\n",
             "W0203 main.pyco:4 `swap`\nW0203 main.pyco:10 `move`\nW0203 main.pyco:14 `bump`\n"),
        _one("changed by a later argument", PATHS "add :: function(&mutable target int, amount int) {\n    target += amount\n}\n\nmain :: function() int {\n    spot := outer{}\n    add(&mutable spot.z, bump(&mutable spot.z))\n    return spot.z\n}\n",
             "E0511 main.pyco:25 `spot.z`\n  label main.pyco:25 `spot.z` passed by reference here, earlier in the call\n"),
        _one("its struct changed by a later argument", PATHS "add :: function(&mutable target int, amount int) {\n    target += amount\n}\n\nmain :: function() int {\n    spot := outer{}\n    move(&mutable spot, bump(&mutable spot.z))\n    return spot.z\n}\n",
             "E0511 main.pyco:25 `spot.z`\n  label main.pyco:25 `spot` passed by reference here, earlier in the call\n"),
        // (B) allows a later argument to read a path by `&`: only a write of it is refused (AQ64's A), of a variable
        // and of a field.
        _one("read by `&` in a later argument",
             "add :: function(&mutable target int, amount int) {\n    target += amount\n}\n\nlook :: function(&value int) int {\n    return value\n}\n\nmain :: function() int {\n    count := 1\n    add(&mutable count, look(count))\n    return count\n}\n", ""),
        _one("a field read by `&` in a later argument",
             "point :: struct { x int }\n\nadd :: function(&mutable target int, amount int) {\n    target += amount\n}\n\nlook :: function(&value int) int {\n    return value\n}\n\n"
             "main :: function() int {\n    spot := point{}\n    add(&mutable spot.x, look(spot.x))\n    return spot.x\n}\n",
             ""),
    };
#undef PATHS
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void fields_are_written_not_read(test::context_t *context)
{
    // S4: a field's write is its variable's write and no read, so a local only written through its fields is W0202;
    // one read through them is used. A private struct nothing uses is W0203 (R11).
    const program_case_t PROGRAMS[] = {
        _one("written only", "point :: struct { x int }\n\nmain :: function() int {\n    spot := point{}\n    spot.x = 1\n    return 0\n}\n", "W0202 main.pyco:4 `spot`\n"),
        _one("written and read", "point :: struct { x int }\n\nmain :: function() int {\n    spot := point{}\n    spot.x = 1\n    return spot.x\n}\n", ""),
        _one("a private struct unused", "point :: struct { x int }\nused :: struct { y int }\n\nmain :: function() int {\n    return used{}.y\n}\n", "W0203 main.pyco:1 `point`\n"),
        _one("an exported struct unused", "export point :: struct { x int }\n\nmain :: function() int {\n    return 0\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void public_faces_hold_exported_structs(test::context_t *context)
{
    // E1709 (17 "Export", R11) at each private struct of an exported definition's public face, with the machine fix
    // that exports it: a function's parameters and results, whose calls are then quiet; a constant's type, at its
    // name; a struct's fields.
    const program_case_t PROGRAMS[] = {
        {.name = "a function's",
         .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.measure(1)\n}\n"}, {"shapes.pyco", "size :: struct { width int }\n\nexport measure :: function(of size) size {\n    return of\n}\n"}},
         .count = 2,
         .listing = "E1709 shapes.pyco:3 `size`\nE1709 shapes.pyco:3 `size`\n"},
        {.name = "a constant's",
         .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.ORIGIN.width\n}\n"}, {"shapes.pyco", "size :: struct { width int }\n\nexport ORIGIN :: size{}\n"}},
         .count = 2,
         .listing = "E1709 shapes.pyco:3 `ORIGIN`\n"},
        {.name = "a struct's field",
         .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.box{}.extent.width\n}\n"}, {"shapes.pyco", "size :: struct { width int }\n\nexport box :: struct { extent size }\n"}},
         .count = 2,
         .listing = "E1709 shapes.pyco:3 `size`\n"},
        {.name = "an exported one",
         .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.measure(shapes.size { .width = 2 })\n}\n"}, {"shapes.pyco", "export size :: struct { width int }\n\nexport measure :: function(of size) int {\n    return of.width\n}\n"}},
         .count = 2,
         .listing = ""},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    const program_file_t files[] = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.box{}.extent.width\n}\n"}, {"shapes.pyco", "size :: struct { width int }\n\nexport box :: struct { extent size }\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 2, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool fixed = fixed_text(&compiled, 0, &out) && same_text(core::view(&out), "machine `export the type`\nexport size :: struct { width int }\n\nexport box :: struct { extent size }\n");
    if (!fixed)
    {
        printf("E1709's fix:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, fixed);
    core::destroy(&out.bytes);
    destroy_program(&compiled);
}

void a_public_face_names_no_private_type(test::context_t *context)
{
    // AQ534 (17 "Export"): the public face reaches anywhere inside a type, in every form a type is written in, and a
    // private alias counts wherever it stands, since no importer can name it. Once a type, at the whole of it. A
    // constant's type is written nowhere, so it goes by the type alone, at the constant's name.
    static const program_case_t PROGRAMS[] = {
        _one("a parameter's `?size`", "size :: struct { width int }\n\nexport taken :: function(_a ?size) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `?size`\n"),
        _one("a parameter's `[]size`", "size :: struct { width int }\n\nexport taken :: function(_a []size) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `[]size`\n"),
        _one("a parameter's `[2]size`", "size :: struct { width int }\n\nexport taken :: function(_a [2]size) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `[2]size`\n"),
        _one("a parameter's `[string: size]`", "size :: struct { width int }\n\nexport taken :: function(_a [string: size]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `[string: size]`\n"),
        _one("a parameter's `size or fault`", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport taken :: function(_a size or fault) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `size or fault`\n"),
        _one("a parameter's `int or secret`", "secret :: enum { one, two }\n\nexport taken :: function(_a int or secret) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `int or secret`\n"),
        _one("a parameter's `(size or fault) or fault`", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport taken :: function(_a (size or fault) or fault) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `(size or fault) or fault`\n"),
        _one("a parameter's `box[size]`", "size :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport taken :: function(_a box[size]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `box[size]`\n"),
        _one("a parameter's `box[[]size]`", "size :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport taken :: function(_a box[[]size]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `box[[]size]`\n"),
        _one("a parameter's `[int: box[size]]`", "size :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport taken :: function(_a [int: box[size]]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `[int: box[size]]`\n"),
        _one("a parameter's `optional[size]`", "size :: struct { width int }\n\nexport taken :: function(_a optional[size]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `optional[size]`\n"),
        _one("a parameter's `hidden[int]`", "hidden[T] :: struct { held T }\n\nexport taken :: function(_a hidden[int]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `hidden[int]`\n"),
        _one("a parameter's `name`", "name :: shown\n\nexport shown :: struct { width int }\n\nexport taken :: function(_a name) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `name`\n"),
        _one("a parameter's `?name`", "name :: shown\n\nexport shown :: struct { width int }\n\nexport taken :: function(_a ?name) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `?name`\n"),
        _one("a parameter's `[]name`", "name :: shown\n\nexport shown :: struct { width int }\n\nexport taken :: function(_a []name) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `[]name`\n"),
        _one("a parameter's `box[name]`", "name :: shown\n\nexport shown :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport taken :: function(_a box[name]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:7 `box[name]`\n"),
        _one("a parameter's `name or fault`", "name :: shown\n\nexport shown :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport taken :: function(_a name or fault) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:7 `name or fault`\n"),
        _one("a parameter's `function(size) int`", "size :: struct { width int }\n\nexport taken :: function(_a function(size) int) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `function(size) int`\n"),
        _one("a parameter's `function(&size) int`", "size :: struct { width int }\n\nexport taken :: function(_a function(&size) int) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `function(&size) int`\n"),
        _one("a parameter's `function(int) size`", "size :: struct { width int }\n\nexport taken :: function(_a function(int) size) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `function(int) size`\n"),
        _one("a parameter's `function(int) (int, size)`", "size :: struct { width int }\n\nexport taken :: function(_a function(int) (int, size)) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `function(int) (int, size)`\n"),
        _one("a parameter's `function(int) size or fault`", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport taken :: function(_a function(int) size or fault) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `function(int) size or fault`\n"),
        _one("a parameter's `function(function(size) int) int`", "size :: struct { width int }\n\nexport taken :: function(_a function(function(size) int) int) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `function(function(size) int) int`\n"),
        _one("a span's element", "size :: struct { width int }\n\nexport taken :: function(&_a span[size]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `span[size]`\n"),
        _one("a parameter's `?shown`, exported", "export shown :: struct { width int }\n\nexport taken :: function(_a ?shown) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a parameter's `shown or fault`, exported", "export shown :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport taken :: function(_a shown or fault) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a parameter's `box[shown]`, exported", "export shown :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport taken :: function(_a box[shown]) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a parameter's `known`, exported", "export known :: shown\n\nexport shown :: struct { width int }\n\nexport taken :: function(_a known) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a parameter's `[]known`, exported", "export known :: shown\n\nexport shown :: struct { width int }\n\nexport taken :: function(_a []known) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a parameter's `function(shown) (int, shown)`, exported", "export shown :: struct { width int }\n\nexport taken :: function(_a function(shown) (int, shown)) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
        _one("a result's", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport made :: function() size or fault {\n    return size{}\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `size or fault`\n"),
        _one("a result of several's", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport made :: function() (int, size) or fault {\n    return 1, size{}\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `(int, size) or fault`\n"),
        _one("a struct's field's", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport held :: struct { row size or fault }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `size or fault`\n"),
        _one("an enum's payload's", "name :: shown\n\nexport shown :: struct { width int }\n\nexport held :: enum { empty, one(row []name) }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `[]name`\n"),
        _one("a generic struct's field's", "size :: struct { width int }\n\nexport held[T] :: struct { row T, other ?size }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `?size`\n"),
        _one("an interface member's", "size :: struct { width int }\n\nsecret :: enum { one, two }\n\nexport asked :: interface { look :: function(at size) int or secret }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `size`\nE1709 main.pyco:5 `int or secret`\n"),
        _one("an alias's right side", "size :: struct { width int }\n\nexport fault :: enum { worse, bad(code int) }\n\nexport held :: size or fault\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `size or fault`\n"),
        _one("a distinct type's base", "name :: shown\n\nexport shown :: struct { width int }\n\nexport held :: distinct []name\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `[]name`\n"),
        _one("a method's", "size :: struct { width int }\n\nexport shown :: struct { width int }\n\nexport shown.look :: function() ?size {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `?size`\n"),
        _one("a constant's, at its name", "size :: struct { width int }\n\nexport box[T] :: struct { held T }\n\nexport HELD :: [box[size]{}]\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:5 `HELD`\n"),
        _one("a constant's result", "secret :: enum { one, two }\n\nexport HELD :: held{}.rows\n\nheld :: struct { rows [](int or secret) }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `HELD`\n"),
        _one("a constant's, by a private alias of an exported type", "name :: shown\n\nexport shown :: struct { width int }\n\nexport HELD :: [name{}]\n\nmain :: function() int {\n    return 1\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void struct_limits_are_reported(test::context_t *context)
{
    // R12: a struct of more than 65,535 fields is E9914 at its name, and one of 65,535 is none; a struct whose size
    // reaches 2^31 bytes is E9915 at the first struct past it in containment order, its holders quiet. The size is
    // counted in 64 bits, saturating, so structs that double it 40 times are one report, not a wrap.
    for (uint32_t fields = 65535; fields <= 65536; fields++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("wide :: struct {"));
        for (uint32_t index = 0; index < fields && written; index++)
        {
            written = core::append(&text, core::text(" f")) && core::append_unsigned(&text, index) && core::append(&text, core::text(" int,"));
        }
        written = written && core::append(&text, core::text(" }\n\nmain :: function() int {\n    return wide{}.f0\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        const program_file_t files[] = {{"main.pyco", text.bytes.data}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        const char *listing = fields > semantic::STRUCT_FIELDS_MAXIMUM ? "E9914 main.pyco:1 `wide`\n" : "";
        PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, listing, fields > semantic::STRUCT_FIELDS_MAXIMUM ? "65536 fields" : "65535 fields"));
        destroy_program(&compiled);
        core::destroy(&text.bytes);
    }
    // s0 is 8 bytes and each s<n> twice the one before: s28 is 2^31 bytes, the first to reach the limit, and s27 the
    // largest under it.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("s0 :: struct { x int64 }\n"));
    for (uint32_t level = 1; level <= 40 && written; level++)
    {
        written = core::append_byte(&text, 's') && core::append_unsigned(&text, level) && core::append(&text, core::text(" :: struct { a s")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text(", b s")) &&
                  core::append_unsigned(&text, level - 1) && core::append(&text, core::text(" }\n"));
    }
    written = written && core::append(&text, core::text("\nmain :: function() int {\n    small := s27{}\n    return 0\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    const program_file_t files[] = {{"main.pyco", text.bytes.data}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "E9915 main.pyco:29 `s28`\n", "doubling structs"));
    destroy_program(&compiled);
    core::destroy(&text.bytes);
    // R21: s0 holds an int and each s<n> the one before, so s<n> is n + 1 deep. A chain to s63 compiles, 64 deep; to
    // s64 it is E9918 once, at s64, its holders quiet.
    for (uint32_t last = bytecode::RECORD_DEPTH_MAXIMUM - 1; last <= bytecode::RECORD_DEPTH_MAXIMUM + 1; last++)
    {
        core::string_builder_t chain = {.bytes = {.allocator = context->allocator}};
        bool chained = core::append(&chain, core::text("s0 :: struct { x int }\n"));
        for (uint32_t level = 1; level <= last && chained; level++)
        {
            chained = core::append_byte(&chain, 's') && core::append_unsigned(&chain, level) && core::append(&chain, core::text(" :: struct { held s")) && core::append_unsigned(&chain, level - 1) && core::append(&chain, core::text(" }\n"));
        }
        chained = chained && core::append(&chain, core::text("\nmain :: function() int {\n    deep := s")) && core::append_unsigned(&chain, last) && core::append(&chain, core::text("{}\n    return if deep == deep then 0 else 1\n}\n")) && core::append_byte(&chain, '\0');
        PYCO_SCRIPT_REQUIRE(context, chained);
        const program_file_t chain_files[] = {{"main.pyco", chain.bytes.data}};
        compiled_program_t nested = {};
        compile_program(context->allocator, context->allocator, chain_files, 1, "main", &nested);
        const char *listing = last < bytecode::RECORD_DEPTH_MAXIMUM ? "" : "E9918 main.pyco:65 `s64`\n";
        PYCO_SCRIPT_CHECK(context, lists_as(context, &nested, listing, last < bytecode::RECORD_DEPTH_MAXIMUM ? "structs 64 deep" : "structs past 64 deep"));
        destroy_program(&nested);
        core::destroy(&chain.bytes);
    }
}

void zero_and_default_values_are_shared(test::context_t *context)
{
    // AQ179's class at the checker's layer (AQ181): a type's default and its zero value are each one model value, its
    // members its fields' values, shared, so the model and the compile's tracked peak grow by a few values a level of
    // nesting, never doubling. `s1 :: struct { a int = 1, b int = 2 }`, `s_k` two of `s_(k-1)`, and three shapes:
    // `s_k{}` (a default whose leaves are not zero), `holder{}` of `holder :: struct { maybe ?s_k, n int = 1 }` (an
    // empty optional's zero payload inside a constant), and `?s_k{}` alone. At 06-2a-b the last two made 2^k values:
    // 8,388,640 of the model's constants and 1.5 GB at k 22.
    const uint32_t LEVELS[] = {8, 12, 16, 18};
    const char *const SHAPES[3] = {"s_k{}", "holder{}", "?s_k{}"};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (uint32_t shape = 0; shape < 3; shape++)
    {
        uint32_t constants[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
        size_t peaks[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
        {
            uint32_t k = LEVELS[index];
            core::clear(&text.bytes);
            char line[160];
            bool made = core::append(&text, core::text("s1 :: struct { a int = 1, b int = 2 }\n\n"));
            for (uint32_t level = 2; level <= k && made; level++)
            {
                snprintf(line, sizeof(line), "s%u :: struct { a s%u, b s%u }\n\n", level, level - 1, level - 1);
                made = core::append(&text, core::text(line));
            }
            if (shape == 0)
            {
                // A leaf's path: `.b` down to `s1`, then its `a`.
                made = made && core::append(&text, core::text("main :: function() int {\n    x := s"));
                snprintf(line, sizeof(line), "%u{}\n    return x", k);
                made = made && core::append(&text, core::text(line));
                for (uint32_t level = 1; level < k && made; level++)
                {
                    made = core::append(&text, core::text(".b"));
                }
                snprintf(line, sizeof(line), ".a\n}\n");
            }
            else if (shape == 1)
            {
                snprintf(line, sizeof(line), "holder :: struct { maybe ?s%u, n int = 1 }\n\nmain :: function() int {\n    h := holder{}\n    return h.n\n}\n", k);
            }
            else
            {
                snprintf(line, sizeof(line), "main :: function() bool {\n    o := ?s%u{}\n    return o == none\n}\n", k);
            }
            made = made && core::append(&text, core::text(line)) && core::append_byte(&text, '\0');
            PYCO_SCRIPT_REQUIRE(context, made);
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            const allocator_t *allocator = core::allocator_of(&tracking);
            const program_file_t files[] = {{"main.pyco", text.bytes.data}};
            compiled_program_t compiled = {};
            compile_program(allocator, allocator, files, 1, "main", &compiled);
            PYCO_SCRIPT_CHECK(context, compiled.checked && !diagnostics::has_errors(&compiled.diagnostics));
            constants[index] = compiled.model.constants.count;
            peaks[index] = core::peak_bytes(&tracking);
            destroy_program(&compiled);
            core::destroy(&tracking);
            printf("%s at %u levels: %u model constants, a tracked peak of %zu bytes\n", SHAPES[shape], k, constants[index], peaks[index]);
        }
        for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
        {
            uint32_t levels = LEVELS[index] - LEVELS[0];
            PYCO_SCRIPT_CHECK(context, constants[index] <= constants[0] + 8 * levels);
            PYCO_SCRIPT_CHECK(context, peaks[index] <= peaks[0] + 4096 * levels);
        }
    }
    core::destroy(&text.bytes);
}
