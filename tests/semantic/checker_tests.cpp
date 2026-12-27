// tests/semantic/checker_tests.cpp - the checker's cases (pyco-script/src/semantic/, plans/003 04), listed in
// run_tests.cpp's table: programs of its own, each checked whole, with what it reports and what it folds held to
// docs/language 02 and 03 and to the rulings of 04. The examples of docs/language themselves are the spec suite's
// (tests/spec/).

#include "cases.h"

#include <pyco-script/src/compile_time/compile_time.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

constexpr uint32_t _MAXIMUM_FILES = 4;

struct _source_t
{
    const char *path;
    const char *text;
};

// A program of one module, parsed and checked, with everything it needs.
struct _checked_t
{
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t diagnostics;
    syntax::tree_t trees[_MAXIMUM_FILES];
    uint32_t tree_count;
    semantic::program_t program;
    semantic::model_t model;
    bool checked;
};

// The files are given in path order, as the resolver will give them. `model_allocator` is the checker's, which the
// refusal case fails; `count_maximum` closes the list sooner than its own limit, or 0.
static void _check_files(const allocator_t *allocator, const allocator_t *model_allocator, const _source_t *sources, uint32_t count, _checked_t *checked, const semantic::check_options_t &options = {}, uint32_t count_maximum = 0)
{
    *checked = {
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator, .count_maximum = count_maximum},
        .program = {.allocator = allocator},
        .model = {.allocator = model_allocator},
    };
    uint32_t module = 0;
    bool built = count <= _MAXIMUM_FILES && semantic::add_module(&checked->program, core::text("main"), &module);
    for (uint32_t index = 0; index < count && built; index++)
    {
        uint32_t file = 0;
        checked->trees[index] = {.allocator = allocator};
        checked->tree_count = index + 1;
        built = source::add_file(&checked->registry, core::text(sources[index].path), core::text(sources[index].text), module, &file) == source::add_result_t::added &&
                syntax::parse(&checked->registry, file, &checked->interner, &checked->diagnostics, &checked->trees[index]) && semantic::add_file(&checked->program, &checked->trees[index]);
    }
    // A constant's run, as every driver of the check gives one (plans/006-abstraction 04 R18), unless the case gives
    // its own.
    compile_time::state_t running = compile_time::state(model_allocator, &checked->program, &checked->registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
    semantic::check_options_t given = options;
    given.runner = given.runner.run != nullptr ? given.runner : compile_time::runner(&running);
    checked->checked = built && semantic::check(&checked->program, &checked->registry, &checked->interner, &checked->diagnostics, &checked->model, given) &&
                       diagnostics::finish(&checked->diagnostics, &checked->registry);
    compile_time::destroy(&running);
}

static void _check(test::context_t *context, const char *text, _checked_t *checked)
{
    _source_t source = {.path = "main.pyco", .text = text};
    _check_files(context->allocator, context->allocator, &source, 1, checked);
}

static void _destroy(_checked_t *checked)
{
    semantic::destroy(&checked->model);
    semantic::destroy(&checked->program);
    for (uint32_t index = 0; index < checked->tree_count; index++)
    {
        syntax::destroy(&checked->trees[index]);
    }
    diagnostics::destroy(&checked->diagnostics);
    core::destroy(&checked->interner);
    source::destroy(&checked->registry);
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// The errors among the diagnostics, in the final order. These cases check module-level fragments, which register no
// entry point and export nothing, so every definition in them is unused (W0203); the warnings are body_tests.cpp's
// and module_tests.cpp's to show.
static uint32_t _errors(const _checked_t *checked)
{
    uint32_t errors = 0;
    for (uint32_t index = 0; index < diagnostics::count(&checked->diagnostics); index++)
    {
        errors += diagnostics::diagnostic(&checked->diagnostics, index).severity == diagnostics::severity_t::error;
    }
    return errors;
}

static diagnostics::diagnostic_t _error(const _checked_t *checked, uint32_t wanted)
{
    for (uint32_t index = 0; index < diagnostics::count(&checked->diagnostics); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&checked->diagnostics, index);
        if (shown.severity == diagnostics::severity_t::error && wanted-- == 0)
        {
            return shown;
        }
    }
    PYCO_SCRIPT_ASSERT(false, "an error the program has");
    return {};
}

// Each error, or with `warnings` each diagnostic, as `E0201 2 \`name\``: its code, its line, and the text it covers,
// in the final order.
static bool _listing(const _checked_t *checked, core::string_builder_t *out, bool warnings = false)
{
    bool written = true;
    for (uint32_t index = 0; index < diagnostics::count(&checked->diagnostics) && written; index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&checked->diagnostics, index);
        if (!warnings && shown.severity != diagnostics::severity_t::error)
        {
            continue;
        }
        source::position_t position = source::position(&checked->registry, shown.range.start);
        written = core::append(out, diagnostics::code_text(shown.code)) && core::append_byte(out, ' ') && core::append_unsigned(out, position.line) && core::append(out, core::text(" `")) &&
                  core::append(out, source::text(&checked->registry, shown.range)) && core::append(out, core::text("`\n"));
    }
    return written;
}

static bool _lists(test::context_t *context, const _checked_t *checked, const char *expected, const char *source)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = _listing(checked, &out) && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the diagnostics of `%s` are:\n%.*s", source, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// The symbol a program declares under `name`, or 0.
static semantic::symbol_t _declared(const _checked_t *checked, const char *name)
{
    for (uint32_t index = checked->model.first_declared; index < checked->model.symbols.count; index++)
    {
        if (_is(core::text_of(&checked->interner, core::at(&checked->model.symbols, index).name), name))
        {
            return {index};
        }
    }
    return {0};
}

// A constant as `type value`: `int8 100`, `untyped float 0.5 | 0.5`.
static bool _constant_is(test::context_t *context, const _checked_t *checked, const char *name, const char *expected, const char *source)
{
    semantic::symbol_t symbol = _declared(checked, name);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = symbol._value != 0;
    if (written)
    {
        const semantic::symbol_row_t &row = semantic::symbol(&checked->model, symbol);
        written = semantic::append_type_name(&out, &checked->model.types, row.type) && (row.value._value == 0 || (core::append_byte(&out, ' ') && semantic::append_constant(&out, &checked->model, row.value)));
    }
    bool same = written && _is(core::view(&out), expected);
    if (!same)
    {
        printf("`%s` in `%s` is: %.*s\n", name, source, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// ---- constants ------------------------------------------------------------------------------------------------------

struct _folding_t
{
    const char *source; // defines X
    const char *value;  // X's type and value
};

// 02's and 03's constant expressions, each folded by their rules, with no diagnostic.
static const _folding_t FOLDINGS[] = {
    {"X :: 1 + 2", "untyped integer 3"},
    {"X :: 7 / 2", "untyped integer 3"},
    {"X :: -7 / 2", "untyped integer -3"},
    {"X :: -7 % 2", "untyped integer -1"},
    {"X :: 7 % -2", "untyped integer 1"},
    {"X :: 1 << 100", "untyped integer 1267650600228229401496703205376"},
    {"X :: (1 << 100) >> 70", "untyped integer 1073741824"},
    {"X :: (1 << 127) - 1 + (1 << 127)", "untyped integer 340282366920938463463374607431768211455"},
    {"X :: -2147483648", "untyped integer -2147483648"},
    {"X :: ~5", "untyped integer -6"},
    {"X :: 0xFF ^ 0x0F", "untyped integer 240"},
    {"X :: -16 >> 2", "untyped integer -4"},
    {"X :: 'a'", "untyped integer 97"},
    {"X :: int8(100)", "int8 100"},
    {"X :: int64(5) * 3", "int64 15"},
    {"X :: int(1) << 31", "int -2147483648"},
    {"X :: uint32(0xF000_0000) >> 28", "uint32 15"},
    {"X :: int(-16) >> 2", "int -4"},
    {"X :: uint8(250) + 5", "uint8 255"},
    {"X :: 1.0 / 3.0", "untyped float 0.33333334 | 0.3333333333333333"},
    {"X :: float64(1.0 / 3.0)", "float64 0.3333333333333333"},
    {"X :: float(16_777_217)", "float 16777216.0"},
    {"X :: float64(0.1)", "float64 0.1"},
    {"X :: float(1.00000005960464478)", "float 1.0000001"}, // rounded once: through float64 it would be 1.0 (AI2)
    {"X :: int(2.75)", "int 2"},
    {"X :: int(-2.75)", "int -2"},
    {"X :: int(2147483647.0)", "int 2147483647"},
    {"X :: int(16777217.0)", "int 16777217"},
    {"X :: int(16777217.0 * 1.0)", "int 16777216"},
    {"X :: int(if true then 16777217.0 else 1.0)", "int 16777216"}, // not a literal, so a `float` first (C1)
    {"X :: uint8(200)", "uint8 200"},
    {"X :: int(true)", "int 1"},
    {"X :: float(false)", "float 0.0"},
    {"X :: max(-5, 0)", "int 0"},
    {"X :: min(2.5, 1.5)", "float 1.5"},
    {"X :: min(1, 2.5)", "float 1.0"},
    {"X :: clamp(150, 0, 100)", "int 100"},
    {"X :: abs(-7)", "int 7"},
    {"X :: max(int8(3), 5)", "int8 5"},
    {"X :: wrapping_add(uint8(250), 10)", "uint8 4"},
    {"X :: rotate_left(uint32(0x8000_0001), 1)", "uint32 3"},
    {"X :: rotate_right(uint8(1), int8(-1))", "uint8 2"},
    {"X :: wrapping_neg(uint8(1))", "uint8 255"},
    {"X :: wrapping_sub(int8(-128), 1)", "int8 127"},
    {"X :: wrapping_mul(uint32(2_654_435_769), 3)", "uint32 3668340011"},
    {"X :: saturating_add(int8(100), 100)", "int8 127"},
    {"X :: saturating_sub(uint8(3), 10)", "uint8 0"},
    {"X :: saturating_neg(int8(-128))", "int8 127"},
    {"X :: saturating_convert[uint8](-5)", "uint8 0"},
    {"X :: saturating_convert[int](1e20)", "int 2147483647"},
    {"X :: saturating_convert[int](-1e20)", "int -2147483648"},
    {"X :: saturating_convert[uint8](1 << 100)", "uint8 255"},
    {"X :: saturating_convert[float](float64(1e300))", "float 3.4028235e+38"},
    {"X :: saturating_convert[float](1e300)", "float 3.4028235e+38"},
    {"X :: saturating_convert[int8](int64(-1000))", "int8 -128"},
    {"X :: wrapping_convert[int8](200)", "int8 -56"},
    {"X :: wrapping_convert[uint8](1 << 100)", "uint8 0"},
    {"X :: wrapping_convert[uint16](int(-1))", "uint16 65535"},
    {"X :: bit_cast[uint32](1.0)", "uint32 1065353216"},
    {"X :: bit_cast[int32](float.NAN)", "int 2143289344"},
    {"X :: bit_cast[float64](uint64(0x3FF0000000000000))", "float64 1.0"},
    {"X :: int8.MINIMUM", "int8 -128"},
    {"X :: int8.MAXIMUM", "int8 127"},
    {"X :: uint16.MAXIMUM", "uint16 65535"},
    {"X :: uint64.MAXIMUM", "uint64 18446744073709551615"},
    {"X :: int64.MINIMUM", "int64 -9223372036854775808"},
    {"X :: float.MAXIMUM", "float 3.4028235e+38"},
    {"X :: float.MINIMUM", "float -3.4028235e+38"},
    {"X :: float.EPSILON", "float 1.1920929e-07"},
    {"X :: float64.SMALLEST_NORMAL", "float64 2.2250738585072014e-308"},
    {"X :: float.INFINITY", "float inf"},
    {"X :: -float.INFINITY", "float -inf"},
    {"X :: float.INFINITY + 1.0", "float inf"},
    {"X :: float.NAN != float.NAN", "bool true"},
    {"X :: if 3 > 2 then 3.5 else 2", "untyped float 3.5 | 3.5"},
    {"X :: if false then 1 else if true then 2 else 3", "untyped integer 2"},
    {"X :: if true then int8(1) else 2", "int8 1"},
    {"X :: 1 < 2 && 2 < 3", "bool true"},
    {"X :: !(1 == 2) || false", "bool true"},
    {"X :: 0.1 + 0.2 == 0.3", "bool true"},
    {"X :: float64(0.1) + float64(0.2) == float64(0.3)", "bool false"},
    {"X :: -7.5 % 2.0", "untyped float -1.5 | -1.5"},
    {"BIG :: 1 << 100\nX :: BIG > 0", "bool true"},
    // AQ536: a type's text keeps the parentheses of a result inside it, folded as a run writes it.
    {"fault :: enum { worse, bad(code int) }\n\nROWS :: [](int or fault){}\n\nDEEP :: []((int or fault) or fault){}\n\nNAMED :: [int: int or fault]{}\n\nMAYBE :: [int: ?(int or fault)]{}\n\nPLAIN :: [](?int or fault){}\n\nFIXED :: [0](int or fault){}\n\nX :: \"{ROWS} {DEEP} {NAMED} {MAYBE} {PLAIN} {FIXED}\" == \"[](int or fault){{}} []((int or fault) or fault){{}} [int: int or fault]{{}} [int: ?(int or fault)]{{}} [](?int or fault){{}} [0](int or fault){{}}\"\n", "bool true"},
    // AQ532: a default that is a result's `ok`, in a generic's instance, made of what stands below it.
    {"pair[T] :: struct { first T, second T or fault }\n\nONE :: pair[size]{}\n\nTWO :: pair[level]{}\n\nX :: (ONE.second ?? size{ .width = 0, .height = 0 }) == size{ .width = 3, .height = 0 } && ONE.first == size{} && (TWO.second ?? level.high) == level.low\n\nsize :: struct { width int = 3, height int }\n\nlevel :: enum { low = 3, high }\n\nfault :: enum { worse, bad(code int) }\n", "bool true"},
    // AQ540: an instance's case valued by its other one's, and an instance's default a length needs.
    {"level[T] :: enum { low = int(level[int].high) + 1, high = 4 }\n\nX :: int(level[int].low)\n", "int 5"},
    {"holder[T] :: struct { first T, n int = 4 }\n\nrow :: struct { cells [holder[size]{}.n]int }\n\nsize :: struct { width int = 2, height int }\n\nX :: row{}.cells.length()\n", "int 4"},
    {"X :: 16777217 > 16777216", "bool true"}, // exact: as floats they would be one value, and the first E0304
    {"BIG :: 1 << 100\nX :: int64(BIG >> 70)", "int64 1073741824"},
    {"SPEED :: 4\nHALF :: 0.5\nX :: SPEED * HALF", "untyped float 2.0 | 2.0"},
    {"LIMIT :: int64(5)\nX :: LIMIT * 3", "int64 15"},
    {"X :: Y + 1\nY :: Z * 2\nZ :: 20", "untyped integer 41"},
    {"EXACT :: 16777217.0\nX :: int(-EXACT)", "int -16777217"},
    {"X :: (1 + 2) * 3", "untyped integer 9"},
};

void constants_fold_to_03s_values(test::context_t *context)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FOLDINGS); index++)
    {
        const _folding_t &folding = FOLDINGS[index];
        _checked_t checked = {};
        _check(context, folding.source, &checked);
        bool clean = checked.checked && _errors(&checked) == 0 && checked.model.status == semantic::status_t::compiled;
        if (!clean)
        {
            _lists(context, &checked, "", folding.source);
        }
        if (!clean || !_constant_is(context, &checked, "X", folding.value, folding.source))
        {
            test::fail_at(context, __FILE__, __LINE__, folding.source);
        }
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(FOLDINGS));
}

// ---- diagnostics ----------------------------------------------------------------------------------------------------

struct _diagnosis_t
{
    const char *source;
    const char *listing;
};

// Each code the module level reports, at its place (02, 03, 04, 05), and only that: one mistake, one diagnostic (V3).
static const _diagnosis_t DIAGNOSES[] = {
    // 02 Declarations and scopes
    {"counter := 0\nX :: counter + 1", "E0213 1 `counter`\n"},
    {"a, b := 1, 2", "E0213 1 `a, b`\n"},
    {"count: int = 5", "E0213 1 `count`\n"},
    {"total = 5", "E0213 1 `total = 5`\n"},
    {"FIRST :: SECOND + 1\nSECOND :: FIRST + 1\nUSE :: FIRST * 2", "E0210 1 `FIRST`\n"},
    {"X :: X + 1", "E0210 1 `X`\n"},
    {"A :: B\nB :: A", "E0210 1 `A`\n"},
    // The cycle's own first member decides, not what leads into it, which takes the cycle's class.
    {"start :: FIRST\nFIRST :: SECOND\nSECOND :: FIRST", "E0206 1 `start`\nE0210 2 `FIRST`\n"},
    {"LIMIT :: int64 = 5\nUSE :: LIMIT + int64(1)", "E0211 1 `int64 = 5`\n"},
    {"LIMIT :: int8 = 300", "E0211 1 `int8 = 300`\nE0304 1 `300`\n"},
    {"X :: (1 << 127) * 2", "E9902 1 `(1 << 127) * 2`\n"},
    {"X :: ~((1 << 127) * 2 - 1)", "E9902 1 `(1 << 127) * 2`\n"},
    {"max_health :: 100\nUSE :: max_health", "E0206 1 `max_health`\n"},
    {"Helper :: function() {\n}", "E0207 1 `Helper`\n"},
    {"playerHealth :: function() {\n}", "E0207 1 `playerHealth`\n"},
    {"MAX_health :: 1", "E0206 1 `MAX_health`\n"},
    {"player__health :: function() {\n}", "E0208 1 `player__health`\n"},
    {"MAX__HEALTH :: 1", "E0208 1 `MAX__HEALTH`\n"},
    {"_SPARE :: 3\n_helper :: function() {\n}", ""},
    {"max :: function() {\n}", "E0201 1 `max`\n"},
    {"vec3 :: 3", "E0201 1 `vec3`\nE0206 1 `vec3`\n"},
    {"helper :: function() {\n}\nhelper :: function() {\n}", "E0201 3 `helper`\n"},
    {"LIMIT :: 1\nLIMIT :: 2", "E0201 2 `LIMIT`\n"},
    {"area :: function(max int) {\n}", "E0201 1 `max`\n"},
    {"area :: function(side int, side int) {\n}", "E0201 1 `side`\n"},
    {"LIMIT :: 1\narea :: function(LIMIT int) {\n}", "E0201 2 `LIMIT`\nE0207 2 `LIMIT`\n"}, // E0207 waits for every use
    {"area :: function(Side int) {\n}", "E0207 1 `Side`\n"},
    {"X :: UNDEFINED + UNDEFINED * 2", "E0202 1 `UNDEFINED`\n"},
    {"X :: assert(true)", "E0209 1 `assert(true)`\n"},
    // 03 Scalars and operators
    {"half :: function(count uint) {\n}", "E0315 1 `uint`\n"},
    {"half :: function(count byte) {\n}", "E0315 1 `byte`\n"},
    {"LIMIT :: 1\nhalf :: function(count LIMIT) {\n}", "E0315 2 `LIMIT`\n"},
    {"half :: function() checked_add {\n}", "E0315 1 `checked_add`\n"},
    {"X :: 2147483647 + 1 + int(0)", "E0304 1 `2147483647 + 1`\n"},
    {"X :: 3_000_000_000 + int(0)", "E0304 1 `3_000_000_000`\n"},
    {"X :: uint8(5) < 300", "E0304 1 `300`\n"},
    {"X :: 2.5 + int(1)", "E0305 1 `2.5`\n"},
    {"X :: int(1) + 2.0", "E0305 1 `2.0`\n"},
    {"X :: int8(100) + int8(100)", "E0308 1 `int8(100) + int8(100)`\n"},
    {"SMALL :: int8(100)\nX :: SMALL + SMALL", "E0308 2 `SMALL + SMALL`\n"},
    {"X :: -int8.MINIMUM", "E0308 1 `-int8.MINIMUM`\n"},
    {"X :: abs(int.MINIMUM)", "E0308 1 `abs(int.MINIMUM)`\n"},
    {"X :: uint32(0) - 1", "E0308 1 `uint32(0) - 1`\n"},
    {"X :: 1.0 / 0.0", "E0309 1 `1.0 / 0.0`\n"},
    {"X :: float(1.0) / float(0.0)", "E0309 1 `float(1.0) / float(0.0)`\n"},
    {"HUGE :: float64(1e300)\nX :: float(HUGE)", "E0309 2 `float(HUGE)`\n"},
    {"X :: 7 / 0", "E0306 1 `0`\n"},
    {"X :: int(7) % 0", "E0306 1 `0`\n"},
    // 18, AQ244: a method's call is constant only where a constant is required, a `?.` step's through an empty
    // optional too; in a body no check on a constant operand sees one, so each divisor below traps at run time.
    {"X :: 7 / (\"abc\".length() - 3)", "E0306 1 `(\"abc\".length() - 3)`\n"},
    {"main :: function() int {\n    return 7 / (\"abc\".length() - 3)\n}", ""},
    {"main :: function() int {\n    return 7 / ([1, 2].length() - 2)\n}", ""},
    {"main :: function() int {\n    cells := [4]int{}\n    return 7 / (cells.length() - 4)\n}", ""},
    {"EMPTY :: ?string{}\nmain :: function() int {\n    return 7 / (EMPTY?.find(\"a\") ?? 0)\n}", ""},
    {"main :: function() int {\n    return 7 / ((?int{}) ?? \"abc\".length() - 3)\n}", ""},
    {"X :: int(1) << 32", "E0307 1 `32`\n"},
    {"X :: 1 << -1", "E0307 1 `-1`\n"},
    {"X :: uint8(1) >> int8(-1)", "E0307 1 `int8(-1)`\n"},
    {"X :: uint8(300)", "E0304 1 `uint8(300)`\n"},
    {"X :: int(float(2147483647))", "E0304 1 `int(float(2147483647))`\n"},
    {"X :: int(1e10)", "E0304 1 `int(1e10)`\n"},
    {"X :: float(1e39)", "E0304 1 `float(1e39)`\n"},
    {"X :: bool(3)", "E0310 1 `bool(3)`\n"},
    {"X :: -uint32(5)", "E0303 1 `-uint32(5)`\n"},
    {"X :: !3", "E0302 1 `!3`\n"},
    {"X :: 2.5 & 1", "E0302 1 `2.5 & 1`\n"},
    {"X :: float(2.0) ^ float(1.0)", "E0302 1 `float(2.0) ^ float(1.0)`\n"},
    {"X :: true + 1", "E0302 1 `true + 1`\n"},
    {"X :: true < false", "E0302 1 `true < false`\n"},
    {"X :: 1 && true", "E0302 1 `1 && true`\n"},
    {"X :: int64(1) + int32(2)", "E0301 1 `int64(1) + int32(2)`\n"},
    {"X :: true == 1", "E0301 1 `true == 1`\n"},
    {"X :: int.MAX", "E0317 1 `MAX`\n"},
    {"X :: int.EPSILON", "E0317 1 `EPSILON`\n"},
    {"X :: bool.MAXIMUM", "E0317 1 `MAXIMUM`\n"},
    {"X :: bit_cast[uint64](1.0)", "E0318 1 `bit_cast[uint64](1.0)`\n"},
    {"X :: bit_cast[uint8](true)", "E0310 1 `bit_cast[uint8](true)`\n"},
    {"X :: wrapping_convert[int8](1.5)", "E0310 1 `wrapping_convert[int8](1.5)`\n"},
    {"X :: saturating_convert[float64](1.5)", "E0310 1 `saturating_convert[float64](1.5)`\n"},
    {"X :: 2.0 >> 1", "E0305 1 `2.0`\n"},
    {"X :: 1 << 1.5", "E0305 1 `1.5`\n"},
    // 04 Statements
    {"X :: if 1 then 2 else 3", "E0401 1 `1`\n"},
    {"X :: if true then int8(1) else int16(2)", "E0418 1 `int16(2)`\n"},
    {"X :: if true then int8(1) else 2.5", "E0305 1 `2.5`\n"},
    {"X :: _", "E0404 1 `_`\n"},
    // 05 Functions
    {"X :: min(1)", "E0505 1 `min(1)`\n"},
    {"X :: int(1, 2)", "E0505 1 `int(1, 2)`\n"},
    {"X :: min(int8(1), int16(2))", "E0506 1 `int16(2)`\n"},
    {"X :: min(true, false)", "E0506 1 `true`\n"},
    {"X :: wrapping_add(1.5, 2)", "E0302 1 `wrapping_add(1.5, 2)`\n"},
    {"X :: wrapping_add(int8(1), int16(2))", "E0301 1 `wrapping_add(int8(1), int16(2))`\n"},
    {"X :: int(1)(2)", "E0521 1 `int(1)`\n"},
    {"LIMIT :: 3\nX :: LIMIT(2)", "E0521 2 `LIMIT`\n"},
    {"X :: abs(&mutable 5)", "E0509 1 `&mutable`\n"},
    {"X :: abs(&5)", "E0522 1 `&`\n"},
    // 12 Functions as parameters (plans/006-abstraction 01 R10, R18, R19): a function's value stored in a constant,
    // a built-in where no function type is expected, and a function type outside a parameter's own type.
    {"X :: helper\nhelper :: function() int {\n    return 1\n}", "E1103 1 `helper`\n"},
    {"X :: min", "E1103 1 `min`\n"},
    {"pair :: struct { pick function(int) int }", "E1103 1 `function(int) int`\n"},
};

void module_level_diagnostics_stand_where_they_must(test::context_t *context)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(DIAGNOSES); index++)
    {
        const _diagnosis_t &diagnosis = DIAGNOSES[index];
        _checked_t checked = {};
        _check(context, diagnosis.source, &checked);
        bool expected_status = checked.model.status == (diagnosis.listing[0] ? semantic::status_t::failed : semantic::status_t::compiled);
        if (!checked.checked || !expected_status || !_lists(context, &checked, diagnosis.listing, diagnosis.source))
        {
            test::fail_at(context, __FILE__, __LINE__, diagnosis.source);
        }
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(DIAGNOSES));
}

// The first error's fixes, each as `machine: <the source with its edits applied>`, one a line.
static bool _fixed(const _checked_t *checked, core::string_builder_t *out)
{
    if (_errors(checked) == 0)
    {
        return false;
    }
    diagnostics::diagnostic_t shown = _error(checked, 0);
    const source::file_t &file = source::file(&checked->registry, 0);
    bool written = true;
    for (uint32_t fix_index = 0; fix_index < shown.fixes.count && written; fix_index++)
    {
        const diagnostics::fix_t &fix = shown.fixes.data[fix_index];
        written = core::append(out, fix.applicability == diagnostics::applicability_t::machine ? core::text("machine: ") : core::text("manual: "));
        // The edits never overlap; apply them in the order of their places.
        uint32_t cursor = 0;
        bool taken[8] = {};
        while (written)
        {
            uint32_t next = UINT32_MAX;
            for (uint32_t edit_index = 0; edit_index < fix.edits.count && edit_index < 8; edit_index++)
            {
                if (!taken[edit_index] && (next == UINT32_MAX || fix.edits.data[edit_index].range.start._value < fix.edits.data[next].range.start._value))
                {
                    next = edit_index;
                }
            }
            uint32_t until = next == UINT32_MAX ? file.text.length : fix.edits.data[next].range.start._value - file.base;
            written = core::append(out, core::slice(file.text, cursor, until));
            if (next == UINT32_MAX)
            {
                break;
            }
            written = written && core::append(out, fix.edits.data[next].replacement);
            cursor = fix.edits.data[next].range.end._value - file.base;
            taken[next] = true;
        }
        written = written && core::append_byte(out, '\n');
    }
    for (uint32_t note = 0; note < shown.notes.count && written; note++)
    {
        written = core::append(out, core::text("note: ")) && core::append(out, shown.notes.data[note]) && core::append_byte(out, '\n');
    }
    for (uint32_t label = 0; label < shown.labels.count && written; label++)
    {
        written = core::append(out, core::text("label: `")) && core::append(out, source::text(&checked->registry, shown.labels.data[label].range)) && core::append(out, core::text("` ")) &&
                  core::append(out, shown.labels.data[label].message) && core::append_byte(out, '\n');
    }
    return written;
}

// Each fix applied to its source, then the first diagnostic's notes and labels.
static const _diagnosis_t FIXES[] = {
    {"LIMIT :: int64 = 5", "machine: LIMIT :: int64(5)\n"},
    {"LIMIT :: int64 = int64(5)", "machine: LIMIT :: int64(5)\n"},
    {"LIMIT :: int8 = int64(5)", "manual: LIMIT :: int8(int64(5))\n"},
    {"counter := 0", "manual: COUNTER :: 0\n"},
    {"X :: bool(3)", "machine: X :: 3 != 0\n"},
    {"X :: int.MAX", "machine: X :: int.MAXIMUM\n"},
    {"X :: float.min_value", "machine: X :: float.MINIMUM\n"},
    {"half :: function(count uint) {\n}", "machine: half :: function(count uint32) {\n}\n"},
    {"half :: function(count f64) {\n}", "machine: half :: function(count float64) {\n}\n"},
    {"half :: function(count Vector3) {\n}", "machine: half :: function(count vec3) {\n}\n"},
    {"half :: function(count byte) {\n}", "note: `byte` is not built in: a module that wants one defines it, `byte :: uint8`\n"},
    {"X :: -uint32(5)", "manual: X :: 0 - uint32(5)\nmanual: X :: wrapping_neg(uint32(5))\n"},
    {"X :: abs(&mutable -5)", "machine: X :: abs(-5)\n"},
    {"X :: abs(&-5)", "machine: X :: abs(-5)\n"},
    {"X :: !3", "note: `!` takes a `bool`: `3 == 0` tests an integer for zero\n"},
    {"X :: if 1 then 2 else 3", "manual: X :: if 1 != 0 then 2 else 3\n"},
    {"flag :: distinct bool\nX :: if flag(true) then 2 else 3", "machine: flag :: distinct bool\nX :: if bool(flag(true)) then 2 else 3\n"},
    // 005/03 R1: E0702's fix names the case's enum from the type expected there; R4: E0704's adds an arm for each
    // case missing, `{}` as a statement and `T{}` of the match's type as an expression, one `_` for an integer.
    {"priority :: enum { low, high }\nmain :: function() priority {\n    return .low\n}", "machine: priority :: enum { low, high }\nmain :: function() priority {\n    return priority.low\n}\n"},
    {"priority :: enum { low, high }\nmain :: function() int {\n    p := priority.low\n    match p {\n        .low => return 1\n    }\n    return 0\n}",
     "machine: priority :: enum { low, high }\nmain :: function() int {\n    p := priority.low\n    match p {\n        .low => return 1\n        .high => {}\n    }\n    return 0\n}\nnote: missing: `.high`\n"},
    {"main :: function() int {\n    n := 3\n    return match n {\n        0 => 1\n    }\n}",
     "machine: main :: function() int {\n    n := 3\n    return match n {\n        0 => 1\n        _ => int{}\n    }\n}\nnote: missing: `-2147483648 ..= -1`, `1 ..= 2147483647`\n"},
    // 03-2: E0704's arm for a case with a payload names each field `_`, and E0711's writes `_` for each name of an `is`
    // that is not the whole condition (W0201's for an unused binding is enum_tests.cpp's: this table's are errors').
    {"shape :: enum { circle(radius float), empty }\nmain :: function() int {\n    s := shape.empty\n    match s {\n        .empty => return 1\n    }\n    return 0\n}",
     "machine: shape :: enum { circle(radius float), empty }\nmain :: function() int {\n    s := shape.empty\n    match s {\n        .empty => return 1\n        .circle(_) => {}\n    }\n    return 0\n}\nnote: missing: `.circle`\n"},
    {"shape :: enum { circle(radius float), empty }\nmain :: function() int {\n    s := shape.empty\n    return match s {\n        .circle => 1\n        .empty => 0\n    }\n}",
     "machine: shape :: enum { circle(radius float), empty }\nmain :: function() int {\n    s := shape.empty\n    return match s {\n        .circle(_) => 1\n        .empty => 0\n    }\n}\n"},
    {"event :: enum { key(code int), closed }\nmain :: function() bool {\n    e := event.closed\n    return e is .key(code)\n}", "machine: event :: enum { key(code int), closed }\nmain :: function() bool {\n    e := event.closed\n    return e is .key(_)\n}\n"},
    {"X :: float(2.0) ^ float(1.0)", "note: `^` is exclusive or, of integers: `math.pow` raises to a power\n"},
    {"X :: int64(1) + int32(2)", "label: `int64(1)` this is `int64`\nlabel: `int32(2)` this is `int`\n"},
    {"max :: 1", "note: it is a built-in name of the universe scope, which no declaration may reuse\n"},
    {"area :: function() {\n}\narea :: function() {\n}", "label: `area` declared here first\n"},
    // A result inside E0912's type keeps its parentheses; `int or fault{}` and `int or fault(5)` are no expressions
    // (grammar.md), so no fix writes one: E0205's and E0211's give a note in its place, but where the value is a result
    // already, and E0704's arm, E0802's fallback and E0905's assignment none (AQ537).
    {"fault :: enum { worse, bad(code int) }\nmain :: function() [](int or fault) {\n    return []\n}",
     "machine: fault :: enum { worse, bad(code int) }\nmain :: function() [](int or fault) {\n    return [](int or fault){}\n}\n"},
    {"fault :: enum { worse, bad(code int) }\nmain :: function() int {\n    held: int or fault\n    return held ?? 0\n}",
     "note: `int or fault` is written only where a type goes: an alias gives it a name an expression can use\n"},
    {"fault :: enum { worse, bad(code int) }\nmain :: function() int {\n    held: int or fault = 5\n    return held ?? 0\n}",
     "note: `int or fault` is written only where a type goes: an alias gives it a name an expression can use\n"},
    {"fault :: enum { worse, bad(code int) }\nmade :: function(n int) int or fault {\n    if n > 2 {\n        fail fault.bad(n)\n    }\n    return n\n}\nmain :: function() int {\n    held: int or fault = made(1)\n    return held ?? 0\n}",
     "machine: fault :: enum { worse, bad(code int) }\nmade :: function(n int) int or fault {\n    if n > 2 {\n        fail fault.bad(n)\n    }\n    return n\n}\nmain :: function() int {\n    held := made(1)\n    return held ?? 0\n}\n"},
    {"fault :: enum { worse, bad(code int) }\nHELD :: int or fault = 5",
     "note: `int or fault` is written only where a type goes: an alias gives it a name an expression can use\n"},
    {"fault :: enum { worse, bad(code int) }\nmade :: function(n int) int or fault {\n    if n > 2 {\n        fail fault.bad(n)\n    }\n    return n\n}\nmain :: function() int {\n    n := 3\n    held := match n {\n        0 => made(1)\n    }\n    return held ?? 0\n}",
     "note: missing: `-2147483648 ..= -1`, `1 ..= 2147483647`\n"},
    {"fault :: enum { worse, bad(code int) }\nmain :: function() int {\n    held := ?(int or fault){}\n    return held + 1\n}",
     ""},
    {"fault :: enum { worse, bad(code int) }\nmain :: function() int {\n    held := [int: int or fault]{}\n    held[1] += 2\n    return held.length()\n}",
     ""},
    // 005/06-1: E0912's fix writes the empty array of the type the context expects; E0911's writes `length()` over
    // another language's spelling, called or not.
    {"main :: function() []int {\n    return []\n}", "machine: main :: function() []int {\n    return []int{}\n}\n"},
    {"main :: function() int {\n    items := [1]\n    return items.len()\n}", "machine: main :: function() int {\n    items := [1]\n    return items.length()\n}\n"},
    {"main :: function() int {\n    items := [1]\n    return items.length\n}", "machine: main :: function() int {\n    items := [1]\n    return items.length()\n}\n"},

    // AQ541: before a header's brace a type's default stands in parentheses, an array's and a struct's as a map's.
    {"main :: function() int {\n    total := 0\n    for key in []int {\n        total += key\n    }\n    return total\n}",
     "machine: main :: function() int {\n    total := 0\n    for key in ([]int{}) {\n        total += key\n    }\n    return total\n}\n"},
    {"spot :: struct { x int }\nmain :: function() int {\n    made := spot{}\n    if made == spot {\n        return 1\n    }\n    return 0\n}",
     "machine: spot :: struct { x int }\nmain :: function() int {\n    made := spot{}\n    if made == (spot{}) {\n        return 1\n    }\n    return 0\n}\n"},
    // AQ539: E0313's fix where the checker reports it, as the parser's.
    {"READY :: true\nDONE :: false\nLIMIT :: READY or DONE", "machine: READY :: true\nDONE :: false\nLIMIT :: READY || DONE\n"},
    // AQ538: a map's type in a header takes its default in parentheses; a result's type where a value goes has no fix.
    {"main :: function() int {\n    total := 0\n    for key, _ in [int: int] {\n        total += key\n    }\n    return total\n}",
     "machine: main :: function() int {\n    total := 0\n    for key, _ in ([int: int]{}) {\n        total += key\n    }\n    return total\n}\n"},
    {"fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    items := [1, 2]\n    return items[int or fault]\n}",
     ""},
    // 005/07 R4: E0905's fix assigns the value read with a default, the value type's zero as a literal writes it, an
    // increment's or a decrement's 1 added or taken.
    {"main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"] += 2\n    return counts\n}", "machine: main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"] = (counts[\"a\"] ?? 0) + 2\n    return counts\n}\n"},
    {"main :: function() [string: float] {\n    counts := [\"a\": 1.0]\n    counts[\"a\"] -= 0.5\n    return counts\n}", "machine: main :: function() [string: float] {\n    counts := [\"a\": 1.0]\n    counts[\"a\"] = (counts[\"a\"] ?? 0.0) - 0.5\n    return counts\n}\n"},
    {"main :: function() [string: string] {\n    counts := [\"a\": \"x\"]\n    counts[\"a\"] += \"y\"\n    return counts\n}", "machine: main :: function() [string: string] {\n    counts := [\"a\": \"x\"]\n    counts[\"a\"] = (counts[\"a\"] ?? \"\") + \"y\"\n    return counts\n}\n"},
    {"main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"]++\n    return counts\n}", "machine: main :: function() [string: int] {\n    counts := [\"a\": 1]\n    counts[\"a\"] = (counts[\"a\"] ?? 0) + 1\n    return counts\n}\n"},
    // A type parameter's, by its constraint, which gives it no `T{}` (AQ683).
    {"tally :: function[T: numeric](&mutable counts [string: T], more T) {\n    counts[\"a\"] += more\n}\n\nmain :: function() int {\n    return 0\n}", "machine: tally :: function[T: numeric](&mutable counts [string: T], more T) {\n    counts[\"a\"] = (counts[\"a\"] ?? 0) + more\n}\n\nmain :: function() int {\n    return 0\n}\n"},
    {"main :: function() [string: uint8] {\n    counts := [\"a\": 1]\n    counts[\"a\"]--\n    return counts\n}", "machine: main :: function() [string: uint8] {\n    counts := [\"a\": 1]\n    counts[\"a\"] = (counts[\"a\"] ?? 0) - 1\n    return counts\n}\n"},
};

void diagnostics_carry_their_fixes(test::context_t *context)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FIXES); index++)
    {
        const _diagnosis_t &fix = FIXES[index];
        _checked_t checked = {};
        _check(context, fix.source, &checked);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool same = checked.checked && _fixed(&checked, &out) && _is(core::view(&out), fix.listing);
        if (!same)
        {
            printf("the fixes of `%s` are:\n%.*s", fix.source, static_cast<int>(out.bytes.count), out.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, fix.source);
        }
        core::destroy(&out);
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(FIXES));
}

void cycles_are_one_report_per_component(test::context_t *context)
{
    // One E0210 per strongly connected component, at its first member in source order, labelled at each other; the
    // members' uses are quiet, and a constant that depends on the cycle without being in it is quiet too (V3).
    struct cycle_t
    {
        const char *source;
        const char *listing;
        const char *details;
    };
    const cycle_t CYCLES[] = {
        {"FIRST :: SECOND + 1\nSECOND :: FIRST + 1", "E0210 1 `FIRST`\n", "label: `SECOND` in the cycle\n"},
        {"USE :: SECOND\nFIRST :: SECOND + 1\nSECOND :: FIRST + 1", "E0210 2 `FIRST`\n", "label: `SECOND` in the cycle\n"},
        {"A :: B\nB :: C\nC :: A", "E0210 1 `A`\n", "label: `B` in the cycle\nlabel: `C` in the cycle\n"},
        {"C :: A\nB :: C\nA :: B", "E0210 1 `C`\n", "label: `B` in the cycle\nlabel: `A` in the cycle\n"},
        // Two cycles that share B are one component.
        {"A :: B + 1\nB :: A + C\nC :: B * 2", "E0210 1 `A`\n", "label: `B` in the cycle\nlabel: `C` in the cycle\n"},
        // Two components are two reports.
        {"A :: B\nB :: A\nC :: D\nD :: C", "E0210 1 `A`\nE0210 3 `C`\n", "label: `B` in the cycle\n"},
        {"X :: X", "E0210 1 `X`\n", ""},
        // The rest of a member's expression is still checked.
        {"A :: B + int8(100) * int8(2)\nB :: A", "E0210 1 `A`\nE0308 1 `int8(100) * int8(2)`\n", "label: `B` in the cycle\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CYCLES); index++)
    {
        const cycle_t &cycle = CYCLES[index];
        _checked_t checked = {};
        _check(context, cycle.source, &checked);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool same = checked.checked && _lists(context, &checked, cycle.listing, cycle.source) && _fixed(&checked, &out) && _is(core::view(&out), cycle.details);
        if (!same)
        {
            printf("the first diagnostic of `%s` has:\n%.*s", cycle.source, static_cast<int>(out.bytes.count), out.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, cycle.source);
        }
        core::destroy(&out);
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(CYCLES));
}

void untyped_floats_are_computed_in_each_type(test::context_t *context)
{
    // 04 C4: an untyped float constant is computed in each type a use gives it, and one nothing uses in its default
    // type. A computation's error stands at its operation once however many types give it, and so does an operand
    // that does not fit the type, at the operand, labelled at the use that gave the type (AI1); a fit error of the
    // constant's own value stands at the use.
    struct untyped_float_t
    {
        const char *source;
        const char *listing;
        const char *details; // the first diagnostic's labels
    };
    const untyped_float_t CASES[] = {
        {"LARGE :: 1e300\nX :: float64(LARGE)", "", ""},
        {"LARGE :: 1e300\nX :: float(LARGE)", "E0304 2 `float(LARGE)`\n", ""},
        {"LARGE :: 1e300\nX :: float(LARGE)\nY :: float(LARGE)", "E0304 2 `float(LARGE)`\nE0304 3 `float(LARGE)`\n", ""},
        {"UNUSED :: 1e40", "E0304 1 `1e40`\n", ""},
        {"NEGATIVE :: -1e40", "E0304 1 `-1e40`\n", ""}, // a sign flip keeps the value its own, as in C1
        {"INFINITE :: 1.0 / 0.0", "E0309 1 `1.0 / 0.0`\n", ""},
        {"INFINITE :: 1.0 / 0.0\nX :: float64(INFINITE)\nY :: float(INFINITE)", "E0309 1 `1.0 / 0.0`\n", ""},
        // Overflowing float32 alone: an error only where a use takes float32.
        {"WIDE :: 1e30 * 1e30\nX :: float64(WIDE)", "", ""},
        {"WIDE :: 1e30 * 1e30\nX :: float(WIDE)", "E0309 1 `1e30 * 1e30`\n", ""},
        // An operand not exact in the float type its computation takes is an error at the operand, whatever gave the
        // type: a use, labelled, or the default type, not.
        {"ODD :: 16777217 * 1.0\nX :: float64(ODD)", "", ""},
        {"ODD :: 16777217 * 1.0\nX :: float(ODD)", "E0304 1 `16777217`\n", "label: `float(ODD)` taken as `float` here\n"},
        {"X :: float(16777217 * 1.0)", "E0304 1 `16777217`\n", "label: `float(16777217 * 1.0)` taken as `float` here\n"},
        {"ODD :: 16777217 * 1.0\nQ :: ODD > 0.0", "E0304 1 `16777217`\n", "label: `ODD` taken as `float` here\n"},
        {"ODD :: 16777217 * 1.0\nX :: int(ODD)", "E0304 1 `16777217`\n", "label: `int(ODD)` taken as `float` here\n"},
        {"ODD :: 16777217 * 1.0", "E0304 1 `16777217`\n", ""},
        {"Q :: 16777217 > 16777216.0", "E0304 1 `16777217`\n", ""},
        {"ODD :: 16777217 * 1.0\nX :: float(ODD)\nY :: float(ODD)", "E0304 1 `16777217`\n", "label: `float(ODD)` taken as `float` here\n"},
        {"ODD :: 9007199254740993 * 1.0\nX :: float(ODD)\nY :: float64(ODD)", "E0304 1 `9007199254740993`\n", "label: `float(ODD)` taken as `float` here\n"},
        {"T :: if true then 16777217 else 1.0\nX :: float(T)", "E0304 1 `16777217`\n", "label: `float(T)` taken as `float` here\n"},
        {"TWICE :: 1e300 * 2.0\nX :: float(TWICE)", "E0304 1 `1e300`\n", "label: `float(TWICE)` taken as `float` here\n"},
        // A constant used by another is not unused: its default type stands in only where nothing uses it.
        {"LARGE :: 1e300\nTWICE :: LARGE * 2.0\nX :: float64(TWICE)", "", ""},
        {"LARGE :: 1e300\nTWICE :: LARGE * 2.0", "E0304 2 `LARGE`\n", ""},
        // Every use must be known first: every body is checked, so a body's use counts (05 R6).
        {"UNUSED :: 1e40\nmain :: function() {\n}", "E0304 1 `1e40`\n", ""},
        {"USED :: 1e40\nmain :: function() float64 {\n    return USED\n}", "", ""},
        // An array literal, and a map literal's values, give an untyped constant its default type, `float`, where
        // nothing else does (005/06, 005/07).
        {"UNUSED :: 1e40\nTEXT :: [\"a\": UNUSED]", "E0304 2 `UNUSED`\n", ""},
        {"WIDE :: 1e40\nTEXT :: [WIDE]", "E0304 2 `WIDE`\n", ""},
        // An interpolation gives an untyped constant its default type, `float`, which no use gives (005/05 R7).
        {"WIDE :: 1e40\nTEXT :: \"{WIDE}\"", "E0304 2 `WIDE`\n", ""},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CASES); index++)
    {
        const untyped_float_t &row = CASES[index];
        _checked_t checked = {};
        _check(context, row.source, &checked);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool reported = checked.checked && _errors(&checked) != 0;
        bool same = checked.checked && _lists(context, &checked, row.listing, row.source) && (reported ? _fixed(&checked, &out) && _is(core::view(&out), row.details) : row.details[0] == '\0');
        if (!same)
        {
            printf("the first diagnostic of `%s` has:\n%.*s", row.source, static_cast<int>(out.bytes.count), out.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, row.source);
        }
        core::destroy(&out);
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(CASES));
}

// ---- unsupported ----------------------------------------------------------------------------------------------------

struct _unsupported_t
{
    const char *source;
    const char *feature;
    const char *at; // the construct's text
};

// Each construct beyond M3's subset at the module level, ended with its feature at its place (R5).
static const _unsupported_t UNSUPPORTED[] = {
    {"pending :: async[int]", "coroutines", "async[int]"},
    {"point :: struct { x int }\n\npoint.wait :: async function() {\n}", "coroutines", "point.wait :: async function() {\n}"},
    {"wait :: async function() {\n}", "coroutines", "wait :: async function() {\n}"},
    {"@inline\narea :: function() {\n}", "annotations", "@inline"},
    // Two of them, in either order: the earlier in the program, whichever pass meets it (05 R9).
    {"pending :: async[int]\n\nwait :: async function() {\n}", "coroutines", "async[int]"},
    {"wait :: async function() {\n}\n\npending :: async[int]", "coroutines", "wait :: async function() {\n}"},
    {"@inline\narea :: function() {\n}\n\npending :: async[int]", "annotations", "@inline"},
    {"pending :: async[int]\n\n@inline\narea :: function() {\n}", "coroutines", "async[int]"},
};

void unsupported_names_the_first_feature_met(test::context_t *context)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(UNSUPPORTED); index++)
    {
        const _unsupported_t &item = UNSUPPORTED[index];
        _checked_t checked = {};
        _check(context, item.source, &checked);
        const semantic::model_t &model = checked.model;
        bool same = checked.checked && model.status == semantic::status_t::unsupported && _is(semantic::feature_name(model.feature), item.feature) &&
                    _is(source::text(&checked.registry, model.feature_range), item.at) && diagnostics::count(&checked.diagnostics) == 0;
        if (!same)
        {
            // A compilation that ended otherwise has no feature, and no range to show.
            core::string_view_t text = model.feature != semantic::feature_t::none ? source::text(&checked.registry, model.feature_range) : core::string_view_t{};
            printf("`%s` ends %u with `%s` at `%.*s`\n", item.source, static_cast<uint32_t>(model.status), semantic::feature_name(model.feature).data, static_cast<int>(text.length), text.data);
            _lists(context, &checked, "", item.source);
            test::fail_at(context, __FILE__, __LINE__, item.source);
        }
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(UNSUPPORTED));
}

void unsupported_compilations_report_what_they_check(test::context_t *context)
{
    // Checking goes on past an unsupported construct, which takes the error type quietly: every other diagnostic is
    // still found (R5), and the status names the earliest construct in program order, whichever pass meets it (05 R9).
    struct order_t
    {
        const char *source;
        const char *feature;
        const char *listing;
    };
    const order_t ORDERS[] = {
        // A task type stands in for every construct still beyond the subset since 006/03 made generics whole (R14).
        {"pending :: async[int]\nmax_health :: 100", "coroutines", "E0206 2 `max_health`\n"},
        {"X :: [\"a\": 1]\nY :: X + 1\nZ :: int8(100) * int8(2)\npending :: async[int]", "coroutines", "E0302 2 `X + 1`\nE0308 3 `int8(100) * int8(2)`\n"},
        // A use of an alias of an unsupported type is quiet.
        {"pending :: async[int]\narea :: function(at pending) {\n}\nORIGIN :: pending", "coroutines", "E0207 4 `ORIGIN`\n"},
        // A definition's name is checked by what it defines, supported or not.
        {"Pending :: async[int]", "coroutines", "E0207 1 `Pending`\n"},
        // `NAME :: type` is an alias (02), named as a type is. Aliases of aliases and their cycles, which stage 02-2
        // builds, are type_definition_tests.cpp's.
        {"pending :: async[int]\nORIGIN :: pending", "coroutines", "E0207 2 `ORIGIN`\n"},
        {"X :: [\"a\": 1] + [\"b\": 2]\npending :: async[int]", "coroutines", "E0302 1 `[\"a\": 1] + [\"b\": 2]`\n"},
        // An unused untyped float takes no default type where a construct was skipped, since a use may stand unseen
        // there: a missed diagnostic is allowed, a false one is not (05 R6, C4; S18).
        {"UNUSED :: 1e40\npending :: async[int]", "coroutines", ""},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ORDERS); index++)
    {
        const order_t &order = ORDERS[index];
        _checked_t checked = {};
        _check(context, order.source, &checked);
        bool same = checked.checked && checked.model.status == semantic::status_t::unsupported && _is(semantic::feature_name(checked.model.feature), order.feature) &&
                    _lists(context, &checked, order.listing, order.source);
        if (!same)
        {
            test::fail_at(context, __FILE__, __LINE__, order.source);
        }
        _destroy(&checked);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(ORDERS));
}

// ---- modules, signatures and the dump -------------------------------------------------------------------------------

void definitions_are_order_independent_across_files(test::context_t *context)
{
    // One module scope over the module's files (02, 17): a constant of one file named in another, before or after it,
    // and two definitions of one name reported at the later in path order, labelled at the other file's.
    _source_t sources[] = {
        {"a.pyco", "TOTAL :: PART * 2\nSHARED :: 1\n"},
        {"b.pyco", "PART :: 21\nSHARED :: 2\n"},
    };
    _checked_t checked = {};
    _check_files(context->allocator, context->allocator, sources, PYCO_SCRIPT_COUNT_OF(sources), &checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, checked.checked && _lists(context, &checked, "E0201 2 `SHARED`\n", "a.pyco, b.pyco"));
    PYCO_SCRIPT_CHECK(context, _constant_is(context, &checked, "TOTAL", "untyped integer 42", "a.pyco"));
    PYCO_SCRIPT_CHECK(context, _fixed(&checked, &out) && _is(core::view(&out), "label: `SHARED` declared here first\n"));
    core::destroy(&out);
    if (_errors(&checked) == 0)
    {
        _destroy(&checked);
        return;
    }
    diagnostics::diagnostic_t shown = _error(&checked, 0);
    uint32_t file = 0;
    PYCO_SCRIPT_CHECK(context, source::file_of(&checked.registry, shown.range.start, &file) && file == 1);
    PYCO_SCRIPT_CHECK(context, shown.labels.count == 1 && source::file_of(&checked.registry, shown.labels.data[0].range.start, &file) && file == 0);
    _destroy(&checked);
    // A cycle across files is reported at its first member in path order.
    _source_t cycle[] = {
        {"a.pyco", "LATER :: EARLIER + 1\n"},
        {"b.pyco", "EARLIER :: LATER + 1\n"},
    };
    _check_files(context->allocator, context->allocator, cycle, PYCO_SCRIPT_COUNT_OF(cycle), &checked);
    PYCO_SCRIPT_CHECK(context, checked.checked && _lists(context, &checked, "E0210 1 `LATER`\n", "a.pyco, b.pyco"));
    if (_errors(&checked) != 0)
    {
        shown = _error(&checked, 0);
        PYCO_SCRIPT_CHECK(context, source::file_of(&checked.registry, shown.range.start, &file) && file == 0);
    }
    _destroy(&checked);
}

void signatures_resolve_with_their_modes(test::context_t *context)
{
    // A function's type is its signature, interned: each parameter's type and mode, then its result, none, one or
    // several (05). Two functions with one signature have one type.
    _checked_t checked = {};
    _check(context, "swap :: function(&mutable first int, &mutable second int) {\n}\nsum :: function(&left int, right float64) (int, float64) {\n    return left, right\n}\ntrade :: function(&mutable a int, &mutable b int) {\n}\none :: function() int8 {\n    return 1\n}\nhalf :: function(value) int {\n    return 0\n}\n", &checked);
    PYCO_SCRIPT_REQUIRE(context, checked.checked);
    PYCO_SCRIPT_CHECK(context, _lists(context, &checked, "E0513 11 `value`\n", "signatures"));
    const char *const EXPECTED[][2] = {
        {"swap", "function(&mutable int, &mutable int)"},
        {"sum", "function(&int, float64) (int, float64)"},
        {"one", "function() int8"},
        {"half", "function(error) int"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(EXPECTED); index++)
    {
        PYCO_SCRIPT_CHECK(context, _constant_is(context, &checked, EXPECTED[index][0], EXPECTED[index][1], "signatures"));
    }
    const semantic::symbol_row_t &swap = semantic::symbol(&checked.model, _declared(&checked, "swap"));
    const semantic::symbol_row_t &trade = semantic::symbol(&checked.model, _declared(&checked, "trade"));
    PYCO_SCRIPT_CHECK(context, semantic::same(swap.type, trade.type));
    PYCO_SCRIPT_CHECK(context, semantic::parameter_count(&checked.model.types, swap.type) == 2 && semantic::parameter_mode(&checked.model.types, swap.type, 1) == semantic::parameter_mode_t::mutable_reference);
    semantic::type_t results = semantic::result_type(&checked.model.types, semantic::symbol(&checked.model, _declared(&checked, "sum")).type);
    PYCO_SCRIPT_CHECK(context, semantic::kind_of(&checked.model.types, results) == semantic::type_kind_t::results && semantic::result_count(&checked.model.types, results) == 2);
    _destroy(&checked);
}

static bool _dumps_as(test::context_t *context, const _checked_t *checked, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool dumped = semantic::dump(&checked->model, &checked->program, &checked->registry, &checked->interner, &out);
    bool same = dumped && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

void the_dump_shows_the_model(test::context_t *context)
{
    // Every symbol a program declares, then each node with what the checker learned of it: its symbol, its type where
    // it is used, its value and its resolution (K6).
    _checked_t checked = {};
    _check(context, "HALF :: LIMIT / 2.0\nLIMIT :: 21\nSMALL :: uint8(LIMIT) + 1\ntwice :: function(value int) int {\n    return value\n}\n", &checked);
    PYCO_SCRIPT_REQUIRE(context, checked.checked);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &checked, R"dump(symbols
  #57 constant HALF main.pyco 1:1-1:5 : untyped float = 10.5 | 10.5
  #58 constant LIMIT main.pyco 2:1-2:6 : untyped integer = 21 used 2
  #59 constant SMALL main.pyco 3:1-3:6 : uint8 = 22
  #60 function twice main.pyco 4:1-4:6 : function(int) int
  #61 parameter value main.pyco 4:19-4:24 : int used 1
module main
file main.pyco
(module 1:1-7:1
  (definition 1:1-1:20
    (name HALF 1:1-1:5 -> #57 HALF)
    (product 1:9-1:20 : untyped float = 10.5 | 10.5
      (name LIMIT 1:9-1:14 -> #58 LIMIT : untyped integer = 21)
      / (float 2.0 1:17-1:20 : untyped float = 2.0 | 2.0)))
  (definition 2:1-2:12
    (name LIMIT 2:1-2:6 -> #58 LIMIT)
    (integer 21 2:10-2:12 : untyped integer = 21))
  (definition 3:1-3:26
    (name SMALL 3:1-3:6 -> #59 SMALL)
    (sum 3:10-3:26 : uint8 = 22
      (postfix 3:10-3:22 : uint8 = 21
        (name uint8 3:10-3:15 -> #7 uint8 : uint8)
        (arguments 3:15-3:22 ~ conversion
          (name LIMIT 3:16-3:21 -> #58 LIMIT : untyped integer = 21)))
      + (integer 1 3:25-3:26 : uint8 = 1)))
  (function 4:1-6:2
    (name twice 4:1-4:6 -> #60 twice)
    (parameters 4:18-4:29
      (parameter 4:19-4:28 -> #61 value
        (name value 4:19-4:24 -> #61 value)
        (name int 4:25-4:28 -> #2 int : int)))
    (results 4:30-4:33
      (name int 4:30-4:33 -> #2 int : int))
    (block 4:34-6:2
      (return 5:5-5:17
        (name value 5:12-5:17 -> #61 value : int)))))
status compiled
)dump"));
    _destroy(&checked);
    _check(context, "X :: \"{1}\"\n", &checked);
    PYCO_SCRIPT_REQUIRE(context, checked.checked);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &checked, R"dump(symbols
  #57 constant X main.pyco 1:1-1:2 : string = "1"
module main
file main.pyco
(module 1:1-2:1
  (definition 1:1-1:11
    (name X 1:1-1:2 -> #57 X)
    (interpolated_string 1:6-1:11 : string = "1"
      (part "{ 1:6-1:8)
      (interpolation 1:8-1:9
        (integer 1 1:8-1:9 : int = 1))
      (part }" 1:9-1:11))))
status compiled
)dump"));
    _destroy(&checked);
    _check(context, "export LIMIT :: 1\n", &checked);
    PYCO_SCRIPT_REQUIRE(context, checked.checked);
    PYCO_SCRIPT_CHECK(context, _dumps_as(context, &checked, R"dump(symbols
  #57 constant LIMIT main.pyco 1:8-1:13 : untyped integer = 1 exported
module main
file main.pyco
(module 1:1-2:1
  (definition export 1:1-1:18
    (name LIMIT 1:8-1:13 -> #57 LIMIT)
    (integer 1 1:17-1:18 : untyped integer = 1)))
status compiled
)dump"));
    _destroy(&checked);
}

// ---- the resolution's own stack -------------------------------------------------------------------------------------

// `count` constants, each naming the next or, reversed, the one before: `C0 :: C1 + 1` ... `C9999 :: 1`.
static bool _chain(core::string_builder_t *out, uint32_t count, bool reversed, bool cycle)
{
    bool written = true;
    for (uint32_t index = 0; index < count && written; index++)
    {
        uint32_t named = reversed ? count - 1 - index : index;
        written = core::append(out, core::text("C")) && core::append_unsigned(out, named) && core::append(out, core::text(" :: "));
        if (named + 1 < count)
        {
            written = written && core::append(out, core::text("C")) && core::append_unsigned(out, named + 1) && core::append(out, core::text(" + 1\n"));
        }
        else
        {
            written = written && core::append(out, cycle ? core::text("C0 + 1\n") : core::text("1\n"));
        }
    }
    return written;
}

void long_chains_resolve_on_their_own_stack(test::context_t *context)
{
    // A chain of 10,000 constants resolves on the resolution's stack, never the compiler's (K3), in either order; a
    // cycle through all of them is one E0210, labelled at each other member.
    constexpr uint32_t COUNT = 10000;
    for (uint32_t form = 0; form < 3; form++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _chain(&text, COUNT, form == 1, form == 2) && core::c_string(&text));
        _checked_t checked = {};
        _source_t source = {.path = "main.pyco", .text = core::c_string(&text)};
        _check_files(context->allocator, context->allocator, &source, 1, &checked);
        PYCO_SCRIPT_CHECK(context, checked.checked);
        if (form < 2)
        {
            PYCO_SCRIPT_CHECK(context, _errors(&checked) == 0);
            PYCO_SCRIPT_CHECK(context, _constant_is(context, &checked, "C0", "untyped integer 10000", "the chain"));
        }
        else
        {
            PYCO_SCRIPT_CHECK(context, _errors(&checked) == 1);
            if (_errors(&checked) == 1)
            {
                diagnostics::diagnostic_t shown = _error(&checked, 0);
                PYCO_SCRIPT_CHECK(context, shown.code == diagnostics::code_t::e0210 && shown.labels.count == COUNT - 1 && _is(source::text(&checked.registry, shown.range), "C0"));
            }
        }
        _destroy(&checked);
        core::destroy(&text);
    }
}

void checking_is_deterministic(test::context_t *context)
{
    // The same program checks to the same model and diagnostics every time (V13): ids from collection order, types
    // interned in the walk's order, and no output from a hash map's iteration.
    const char *source = "A :: B + C\nB :: int8(3)\nC :: 4\nf :: function(x int, y int8) (int, int8) {\n}\ng :: function(x int, y int8) (int, int8) {\n}\nD :: E\nE :: D\nmax :: 1\n";
    core::string_builder_t first = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t second = {.bytes = {.allocator = context->allocator}};
    for (uint32_t run = 0; run < 2; run++)
    {
        _checked_t checked = {};
        _check(context, source, &checked);
        core::string_builder_t *out = run == 0 ? &first : &second;
        PYCO_SCRIPT_CHECK(context, checked.checked && semantic::dump(&checked.model, &checked.program, &checked.registry, &checked.interner, out) && _listing(&checked, out, true));
        _destroy(&checked);
    }
    PYCO_SCRIPT_CHECK(context, first.bytes.count > 0 && core::equal(core::view(&first), core::view(&second)));
    core::destroy(&first);
    core::destroy(&second);
}

// ---- refusal --------------------------------------------------------------------------------------------------------

// One check of `source` with the allocation `fail_at` refused: clean when it ends whole with `expected`'s dump, or, the
// refusal reached, not checked; and leaks nothing. `reached` says whether it was. `moves` numbers the sanitize preset's
// moves too (PYCO_SCRIPT_MOVED_BELOW), so any push may be the one refused and not only one that grows its array.
static bool _refused_at(test::context_t *context, _source_t *source, const semantic::check_options_t &options, core::string_view_t expected, uint64_t fail_at, bool moves, uint32_t count_maximum, bool *reached)
{
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
#if PYCO_SCRIPT_MOVED_BELOW
    tracking.counts_moves = moves;
#else
    PYCO_SCRIPT_UNUSED(moves);
#endif
    _checked_t checked = {};
    _check_files(context->allocator, core::allocator_of(&tracking), source, 1, &checked, options, count_maximum);
    // The check's allocations end here: the dump draws on the model's allocator (a struct constant's stack), so
    // refusing nothing past them keeps a refusal the dump meets from reading as the checker's.
    *reached = fail_at <= core::allocation_count(&tracking);
    tracking.fail_at = 0;
    bool dumped = true;
    if (checked.checked)
    {
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        dumped = semantic::dump(&checked.model, &checked.program, &checked.registry, &checked.interner, &out) && core::equal(core::view(&out), expected);
        core::destroy(&out);
    }
    bool clean = dumped && checked.checked != *reached && !checked.model.run_faulted; // a refusal is no fault of ours
    _destroy(&checked);
    clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
    if (!clean)
    {
        printf("the refusal sweep at allocation %llu%s: %s, %s, %s; %llu live, %llu errors\n", static_cast<unsigned long long>(fail_at), moves ? ", moves counted" : "", checked.checked ? "checked" : "refused",
               *reached ? "reached" : "not reached", dumped ? "its dump the same" : "its dump different", static_cast<unsigned long long>(core::live_count(&tracking)),
               static_cast<unsigned long long>(core::error_count(&tracking)));
    }
    core::destroy(&tracking);
    return clean;
}

// Under a refusal sweep of the checker's allocator, `text` checks either whole with the same dump or says it was
// refused, and leaks nothing. A refusal reached never ends checked, so one swallowed shows (AQ34's class); the sweep
// ends past the last allocation. On the sanitize preset, where a container moves at a push, pushes drawn over the whole
// check are refused too: one between two tables kept alike left them unequal, and the check, which goes on to its
// phase's end, indexed one by the other's row (AQ576). `errors` is what the program is reported for with nothing
// refused, none unless the program is written to have them: one refused at its syntax tries nothing it was written for
// (AQ603).
static bool _refusal_sweep(test::context_t *context, test::random_t *random, const char *text, const semantic::check_options_t &options, const char *errors = "", uint32_t count_maximum = 0)
{
    _source_t source = {.path = "main.pyco", .text = text};
    _checked_t reference = {};
    _check_files(context->allocator, context->allocator, &source, 1, &reference, options, count_maximum);
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    bool clean = reference.checked && _lists(context, &reference, errors, text) && semantic::dump(&reference.model, &reference.program, &reference.registry, &reference.interner, &expected);
    PYCO_SCRIPT_CHECK(context, clean);
    uint64_t fail_at = 1;
    bool reached = true;
    for (; fail_at < 4000 && clean; fail_at++)
    {
        clean = _refused_at(context, &source, options, core::view(&expected), fail_at, false, count_maximum, &reached);
        if (!reached)
        {
            break;
        }
    }
    if (clean)
    {
        printf("the checker's refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(fail_at - 1));
    }
#if PYCO_SCRIPT_MOVED_BELOW
    // One drawn in each of an even count of parts, or every one with as many --iterations.
    core::tracking_allocator_t counted = {.parent = context->allocator, .counts_moves = true};
    _checked_t whole = {};
    _check_files(context->allocator, core::allocator_of(&counted), &source, 1, &whole, options, count_maximum);
    uint64_t pushes = core::allocation_count(&counted);
    _destroy(&whole);
    core::destroy(&counted);
    uint64_t parts = test::iterations(context, 64);
    parts = parts < pushes ? parts : pushes;
    for (uint64_t part = 0; part < parts && clean; part++)
    {
        uint64_t first = pushes * part / parts;
        uint64_t last = pushes * (part + 1) / parts;
        clean = _refused_at(context, &source, options, core::view(&expected), first + 1 + test::next(random) % (last - first), true, count_maximum, &reached) && reached;
    }
    printf("the checker's refusal sweep: %llu of %llu pushes and allocations refused\n", static_cast<unsigned long long>(parts), static_cast<unsigned long long>(pushes));
#else
    PYCO_SCRIPT_UNUSED(random);
#endif
    if (!clean || fail_at <= 10 || fail_at >= 4000)
    {
        printf("the refusal sweep: the reference %s, stopped at allocation %llu of the sweep, %s\n", reference.checked ? "checked" : "not checked", static_cast<unsigned long long>(fail_at), clean ? "clean" : "not clean");
    }
    core::destroy(&expected);
    _destroy(&reference);
    return clean && fail_at > 10 && fail_at < 4000;
}

void checker_refusal_is_reported(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random, "A :: B * 2\nB :: int8(3) + 4\nC :: 1.0 / 3.0\nD :: E\nE :: D\nf :: function(&mutable x int, y float) (int, bool) {\n}\nmax :: 2\nX :: \"text\"\n", {},
                                              "E0210 4 `D`\nE0501 7 `}`\nE0201 8 `max`\nE0206 8 `max`\n"));
    // With an entry to find (AQ32): a refusal inside a signature leaves that function's type unmade, and the entry's
    // check, the next phase, must not read it. `main` comes first and takes a parameter, so the signatures' first
    // push, which allocates, is inside its own list; the entry is E2007's.
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "main :: function(seed int) int {\n    total := seed\n    s, t := scale(1.0, 2.0, 3.0)\n    return add(LIMIT, STEP, &mutable total) + int(s + t)\n}\n"
                                              "LIMIT :: 10\nSTEP :: LIMIT / 5\nadd :: function(a int, b int, &mutable total int) int {\n    total += a\n    return a + b + STEP\n}\n"
                                              "scale :: function(x float64, y float64, z float64) (float64, float64) {\n    return x * y, z\n}\n",
                                              {.required_entry = core::text("main")}, "E2007 1 `main`\n"));
    // Constants read before they are declared, so resolving the first resolves the rest first, and a body's use of
    // each: a refusal inside a dependency's resolution is never read as resolved (K2).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "A :: B + C * D\nB :: C + int8(1)\nC :: int8(2) * D\nD :: int8(3)\nE :: 1.5 * F\nF :: G / 2.0\nG :: float64(9.0)\n"
                                              "main :: function() int {\n    return int(A + B) + int(E + F + G)\n}\n",
                                              {.required_entry = core::text("main")}));
    // Lengths resolved through a struct's default and aliases of a fixed array, each read before it is declared, on
    // R34's walk of type and value nodes: a refusal inside it stops every walk above it, an alias's included, so
    // nothing goes on to read a definition the walk did not finish (06-2b).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "holder :: struct { cells [N]int, size int = 4 }\nN :: other{}.size\nother :: struct { size int = M }\nM :: 3\n"
                                              "first :: second\nsecond :: grid\ngrid :: [N]int\n"
                                              "main :: function() int {\n    h := holder{}\n    g := first{}\n    return h.cells.length() + g.length()\n}\n",
                                              {.required_entry = core::text("main")}));
    // Interfaces (plans/006-abstraction 02): a member's parameters, whose types and modes a refused push can leave of
    // two lengths (R15's E9910 judged none of them then; the spec suite's mutated examples crashed there), a
    // conversion's satisfaction and record, a built-in type's (R16), and member calls.
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "shape :: interface {\n    area :: function(scale int, &mutable seen int) int,\n    grow :: mutable function(step int, rate float),\n}\n"
                                              "sized :: interface {\n    length :: function() int,\n}\n"
                                              "square :: struct { side int }\nsquare.area :: function(scale int, &mutable seen int) int {\n    seen += 1\n    return this.side * scale\n}\n"
                                              "square.grow :: mutable function(step int, rate float) {\n    this.side += step\n}\n"
                                              "main :: function() int {\n    item := shape(square { .side = 2 })\n    seen := 0\n    item.grow(1, 2.0)\n    text := sized(\"abc\")\n"
                                              "    return item.area(3, &mutable seen) + text.length() + seen\n}\n",
                                              {.required_entry = core::text("main")}));
    // One pair converted twice: a refusal while the first's record is made leaves the pair whole or not known, so the
    // second never reads a record or a method that is not there (AQ576).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "sized :: interface {\n    size :: function() int,\n    twice :: function() int,\n}\n"
                                              "line :: struct { wide int }\nline.size :: function() int {\n    return this.wide\n}\nline.twice :: function() int {\n    return this.wide * 2\n}\n"
                                              "both :: function(first sized, second sized) int {\n    return first.size() + second.twice()\n}\nmain :: function() int {\n    given := line{}\n    return both(given, given)\n}\n",
                                              {.required_entry = core::text("main")}));
    // A list that closes in the first body's middle, where the check then ends (AQ595): a refusal before it, or while
    // the check comes out of what it was in, is a refusal still.
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "wide :: struct { a int, b float }\n"
                                              "main :: function() int {\n    given := wide{}\n    values := [given.a, missing, given.b, other(given.a, absent)]\n"
                                              "    for value in values {\n        if value == none {\n            wrong := value + nothing\n        }\n    }\n    return unknown\n}\n"
                                              "after :: function() int {\n    text := \"{unmade}\"\n    return text\n}\n",
                                              {.required_entry = core::text("main")}, "E0202 4 `missing`\nE9905 4 `given.b`\nE0202 4 `other`\n", 2));
    // The checker's five tables of its symbols, read by one index, each grow at the same symbol, and here at an
    // instance's among `main`'s: a refusal at any of the five leaves them of one length, so the calls after it, which
    // the check goes on to (a `return`'s values each, a call with no argument to stop at), index none past its end
    // (AQ576).
    const char *const INSTANCES = "made :: function[T: defaulted]() T {\n    return T{}\n}\n"
                                  "main :: function() (int, float, string, int8, int16, uint8, int32, bool, int) {\n"
                                  "    return made[int](), made[float](), made[string](), made[int8](), made[int16](), made[uint8](), made[int32](), made[bool](), made[int]()\n}\n";
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random, INSTANCES, {.required_entry = core::text("main")}));
    _source_t source = {.path = "main.pyco", .text = INSTANCES};
    _checked_t checked = {};
    _check_files(context->allocator, context->allocator, &source, 1, &checked, {.required_entry = core::text("main")});
    PYCO_SCRIPT_REQUIRE(context, checked.checked);
    // The instances' first symbol, and the last, on the two sides of a growth of the tables.
    uint32_t first = 0;
    uint32_t last = 0;
    for (uint32_t index = checked.model.first_declared; index < checked.model.symbols.count; index++)
    {
        bool instance = (core::at(&checked.model.symbols, index).flags & semantic::SYMBOL_INSTANCE) != 0;
        first = instance && first == 0 ? index : first;
        last = instance ? index : last;
    }
    bool grows = false;
    for (uint32_t capacity = core::ARRAY_FIRST_CAPACITY; capacity < last; capacity *= 2)
    {
        grows = grows || capacity > first;
    }
    PYCO_SCRIPT_CHECK(context, first != 0 && grows);
    _destroy(&checked);
    // Struct literals that leave a field out, folded by `!=` and `==` (AQ446): a refusal on the way through a
    // literal's fields failed nothing, so a constant was made with the fields it had not reached of no value, and the
    // fold read one (the spec suite's IR fuzz on sanitize, its refusal compile).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "s :: struct { a bool, b int64 = int64(14) }\n"
                                              "main :: function() int {\n    return (if s { .b = int64(11) } != s { .a = false, .b = int64(14) } then 1 else 0) + (if s{} == s{} then 2 else 0)\n}\n",
                                              {.required_entry = core::text("main")}));
    // A list whose push is refused where the code read "not this": a constant case's ninth value, past the list's first
    // room, made the case no constant, and a built-in's parameter types left the generic it was given to unbound, a
    // false E1401 (AQ588).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "wide :: enum { many(a int, b int, c int, d int, e int, f int, g int, h int), empty }\n"
                                              "HELD :: wide.many(1, 2, 3, 4, 5, 6, 7, 8)\n"
                                              "main :: function() bool {\n    return HELD == wide.empty\n}\n",
                                              {.required_entry = core::text("main")}));
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "mapped :: function[T, U](value T, change function(T) U) U {\n    return change(value)\n}\n"
                                              "main :: function() int {\n    return mapped(-3, abs)\n}\n",
                                              {.required_entry = core::text("main")}));
    // The held paths' ninth step, past their first room: a path counted the step whose push was refused, and the next
    // comparison of two paths read past the steps there are, an argument's here and a method's receiver's after it
    // (AQ588).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "cell :: struct { n int }\n"
                                              "row :: struct { a int, b int, c int, d int, e int, f int, g int, h int, i cell }\n"
                                              "nine :: function(&mutable a int, &mutable b int, &mutable c int, &mutable d int, &mutable e int, &mutable f int, &mutable g int, &mutable h int, &mutable i cell) {\n    a = i.n\n}\n"
                                              "main :: function() int {\n    s := row{}\n    nine(&mutable s.a, &mutable s.b, &mutable s.c, &mutable s.d, &mutable s.e, &mutable s.f, &mutable s.g, &mutable s.h, &mutable s.i)\n    return s.a\n}\n",
                                              {.required_entry = core::text("main")}));
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "cell :: struct { n int }\ncell.next :: mutable function() int {\n    this.n += 1\n    return this.n\n}\n"
                                              "row :: struct { a int, b int, c int, d int, e int, f int, g int, h int, i cell }\n"
                                              "eight :: function(&mutable a int, &mutable b int, &mutable c int, &mutable d int, &mutable e int, &mutable f int, &mutable g int, &mutable h int, i int) {\n    a = i\n}\n"
                                              "main :: function() int {\n    s := row{}\n    eight(&mutable s.a, &mutable s.b, &mutable s.c, &mutable s.d, &mutable s.e, &mutable s.f, &mutable s.g, &mutable s.h, s.i.next())\n"
                                              "    return s.a\n}\n",
                                              {.required_entry = core::text("main")}));
    // A generic's several results, and its signature named inside another's body, each worked out in a list of its own:
    // refused, the call was quiet in error with nothing reported, so the compile ended `faulted` (AQ588).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "both :: function[T](value T) (T, T) {\n    return value, value\n}\n"
                                              "inner :: function[T](value T) T {\n    return value\n}\n"
                                              "applied :: function[T](value T, change function(T) T) T {\n    return change(value)\n}\n"
                                              "outer :: function[T](value T) T {\n    return applied(value, inner[T])\n}\n"
                                              "main :: function() int {\n    a, b := both(3)\n    return outer(a) + b\n}\n",
                                              {.required_entry = core::text("main")}));
    // The types an instance and a constraint reach, each noted once met: a refused note was lost to the next push's
    // answer, where one push follows it whatever the note's was, a fixed array's element's here and a distinct type's:
    // the notes' map grows at one of the instance's sixteen. And a generic named with its type arguments, whose list
    // was refused, was quiet in error (AQ588).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "a :: distinct int\nb :: distinct int\nc :: distinct int\nd :: distinct int\ne :: distinct int\nf :: distinct int\ng :: distinct int\nh :: distinct int\n"
                                              "i :: distinct int\nj :: distinct int\nk :: distinct int\nl :: distinct int\nm :: distinct int\nn :: distinct int\no :: distinct int\np :: distinct int\n"
                                              "units[T] :: struct { first T, a a, b b, c c, d d, e e, f f, g g, h h, i i, j j, k k, l l, m m, n n, o o, p p }\n"
                                              "box[T] :: struct { items []T, held ?T }\n"
                                              "alike :: function[T: comparable](first T, second T) bool {\n    return first == second\n}\n"
                                              "inner :: function[T](value T) T {\n    return value\n}\n"
                                              "applied :: function(value int, change function(int) int) int {\n    return change(value)\n}\n"
                                              "main :: function() bool {\n    return alike([1], [2]) || alike([2]int{}, [2]int{}) || alike(units[int]{}, units[int]{}) || alike(box[int]{}, box[int]{}) || applied(3, inner[int]) == 3\n}\n",
                                              {.required_entry = core::text("main")}));
    // A constraint's member, whose signature is made by need: refused in the making, it was read as made (AQ588).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "weighted :: interface {\n    weight :: function() int,\n}\npair[T] :: struct { first T, second T }\n"
                                              "pair[T].weight :: function() int {\n    return 3\n}\nscale[T: weighted] :: struct { item T }\n"
                                              "holder[T] :: struct { inner scale[pair[T]] }\n"
                                              "main :: function() int {\n    held := holder[int]{}\n    return held.inner.item.weight()\n}\n",
                                              {.required_entry = core::text("main")}));
    // An enum's instance named inside another's, its row the one at which the names' table is full: refused there, the
    // type was given back with no name, and the outer instance's own wrote it (AQ588). The fillers that bring it there
    // are found, since the rows before it are the checker's to choose.
    char named[2048] = {};
    bool full = false;
    for (uint32_t fillers = 0; fillers < 40 && !full; fillers++)
    {
        uint32_t length = 0;
        for (uint32_t filler = 0; filler < fillers; filler++)
        {
            length += static_cast<uint32_t>(snprintf(named + length, sizeof(named) - length, "f%u :: struct { x int }\n", filler));
        }
        snprintf(named + length, sizeof(named) - length, "%s",
                 "maybe[T] :: enum { some(value T), nothing }\nBOTH :: maybe[maybe[int]].some(maybe[int].nothing)\n"
                 "main :: function() bool {\n    return BOTH == maybe[maybe[int]].nothing\n}\n");
        _source_t filled = {.path = "main.pyco", .text = named};
        _checked_t made = {};
        _check_files(context->allocator, context->allocator, &filled, 1, &made, {.required_entry = core::text("main")});
        PYCO_SCRIPT_REQUIRE(context, made.checked);
        for (uint32_t row = core::ARRAY_FIRST_CAPACITY; row < made.model.types.names.count; row *= 2)
        {
            full = full || core::equal(core::at(&made.model.types.names, row), core::text("maybe[int]"));
        }
        _destroy(&made);
    }
    PYCO_SCRIPT_CHECK(context, full);
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random, named, {.required_entry = core::text("main")}));
    // 13's E0615 example mutated, its method reading a field its struct no longer has (l0620, bc7bba2's checker
    // fuzz, seed 3830122764).
    PYCO_SCRIPT_CHECK(context, _refusal_sweep(context, &random,
                                              "sized :: interface {\n    size :: function() int,\n}\n\nline :: struct { lengthlength int }\n\nline.size :: function() int {\n    return this.length\n}\n\n"
                                              "holder :: struct { item sized, tag int }\n\nmain :: function() int {\n    given := holder { .item = line { .length = 3 }, .tag = 1 }\n    blank := holder { .tag = 2 }\n"
                                              "    return given.item.size() + blank.tag\n}\n",
                                              {.required_entry = core::text("main")},
                                              "E0604 8 `length`\nE0615 14 `holder { .item = line { .length = 3 }, .tag = 1 }`\nE0604 14 `length`\nE0615 15 `holder { .tag = 2 }`\n"));
}
