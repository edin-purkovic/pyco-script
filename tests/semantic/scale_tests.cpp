// tests/semantic/scale_tests.cpp - long inputs (plans/003 05, 003-05-2's AL1-AL2 and their sweep): each cost the
// checker, the resolver, the parser or the diagnostics pay once per item of a program, held to growing linearly. Each
// case compiles its program up test::grows_linearly's ladder, a 512th of its size, a 64th, an eighth and the whole,
// timing the phase that holds its cost by processor time in the same build: linear work takes about 8 times as long for
// 8 times the items, and a scan of the program's items once per item up to 64 times, so 24 or more fails, on any
// machine and in any build, at the first size already past it. The whole size is well under a second on `release`.
// Each case says which scan it keeps out.

#include "cases.h"
#include "programs.h"

#include <pyco-script/src/bytecode/bytecode.h> // RECORD_DEPTH_MAXIMUM, the checker's and the loader's (R21)

#include <stdio.h>
#include <time.h>

using namespace pyco_script;
using code_t = diagnostics::code_t;

// A program's files written into one buffer, each path and text ended by a NUL, then the files pointing into it.
struct _written_t
{
    core::string_builder_t bytes;
    core::array_t<uint32_t> parts; // where each path and each text starts, in turn
    core::array_t<program_file_t> files;
    bool kept;
};

static void _put(_written_t *written, const char *text)
{
    written->kept = written->kept && core::append(&written->bytes, core::text(text));
}

static void _put_number(_written_t *written, uint32_t number)
{
    char digits[16];
    int length = snprintf(digits, sizeof(digits), "%u", number);
    written->kept = written->kept && core::append(&written->bytes, {.data = digits, .length = static_cast<uint32_t>(length)});
}

// Ends the part being written, a path or a text, and starts the next.
static void _end_part(_written_t *written)
{
    written->kept = written->kept && core::append_byte(&written->bytes, '\0') && core::push(&written->parts, written->bytes.bytes.count);
}

static _written_t _written(const allocator_t *allocator)
{
    _written_t written = {.bytes = {.bytes = {.allocator = allocator}}, .parts = {.allocator = allocator}, .files = {.allocator = allocator}, .kept = true};
    written.kept = core::push(&written.parts, 0u);
    return written;
}

// The files, once every part is written, since the buffer no longer moves.
static bool _files(_written_t *written)
{
    for (uint32_t part = 0; written->kept && part + 1 < written->parts.count; part += 2)
    {
        const char *data = written->bytes.bytes.data;
        written->kept = core::push(&written->files, {data + written->parts.data[part], data + written->parts.data[part + 1]});
    }
    return written->kept;
}

static void _destroy(_written_t *written)
{
    core::destroy(&written->bytes);
    core::destroy(&written->parts);
    core::destroy(&written->files);
}

// Writes the program of `count` items.
using write_t = void (*)(_written_t *written, uint32_t count);
// Whether the compilation of `count` items ended as it must.
using ends_right_t = bool (*)(const compiled_program_t *compiled, uint32_t count);

// The phase that holds a case's cost, timed alone, so the rest of a compilation's linear work does not dilute it
// (003-05-2b's audit): the resolver's, its parsing included, or the checker's, `finish` included.
enum class _phase_t : uint32_t
{
    resolve,
    check,
};

// The compile-time program's counts of the last compilation `_run` made (plans/006-abstraction 04 R3 (b)), which a
// case of constants' runs reads.
static grown_counts_t _grown_counts = {};

// The processor time `phase` takes compiling `count` items, and whether the compilation ended as it must; false when
// writing was refused. A constants' case (`grown`) runs its compile-time program with no equality, which verifies the
// program from nothing after every growth; one whose every item is an error in a body (`open`) has a list that never
// closes, since a check ends once its list has (AQ595), and with it the work the case times.
static bool _run(test::context_t *context, _phase_t phase, write_t write, ends_right_t ends_right, uint32_t count, clock_t *ticks, bool *right, bool grown = false, bool open = false)
{
    _written_t written = _written(context->allocator);
    write(&written, count);
    bool kept = _files(&written);
    compiled_program_t compiled = {};
    if (kept && grown)
    {
        compile_grown(context->allocator, written.files.data, written.files.count, "main", {}, &compiled, &_grown_counts);
    }
    else if (kept && open)
    {
        compile_open(context->allocator, written.files.data, written.files.count, "main", &compiled);
    }
    else if (kept)
    {
        compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
    }
    *ticks = phase == _phase_t::resolve ? compiled.resolve_ticks : compiled.check_ticks;
    *right = kept && compiled.checked && ends_right(&compiled, count);
    if (kept)
    {
        destroy_program(&compiled);
    }
    _destroy(&written);
    return kept;
}

// A case's program and the phase it times, and whether its whole size ended as it must.
struct _measured_t
{
    _phase_t phase;
    write_t write;
    ends_right_t ends_right;
    uint32_t count; // the whole size, whose compilation must end right
    bool right;
    bool grown; // a constants' case's (`_run`)
    bool open;  // a case's of errors in a body (`_run`)
};

static bool _measure(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    _measured_t *measured = static_cast<_measured_t *>(user_data);
    clock_t ticks = 0;
    bool right = false;
    bool kept = _run(context, measured->phase, measured->write, measured->ends_right, count, &ticks, &right, measured->grown, measured->open);
    seconds[0] = static_cast<double>(ticks) / CLOCKS_PER_SEC;
    measured->right = count == measured->count ? right : measured->right;
    return kept;
}

// The program of `count` items up the ladder, `phase` timed, the whole size ending as it must.
static void _scales_linearly(test::context_t *context, const char *name, _phase_t phase, write_t write, ends_right_t ends_right, uint32_t count, bool open = false)
{
    _measured_t measured = {.phase = phase, .write = write, .ends_right = ends_right, .count = count, .right = false, .grown = false, .open = open};
    if (test::grows_linearly(context, &name, 1, _measure, &measured, count))
    {
        PYCO_SCRIPT_CHECK(context, measured.right);
    }
}

static bool _first_is(const compiled_program_t *compiled, code_t code, diagnostics::applicability_t applicability, uint32_t edits)
{
    if (diagnostics::count(&compiled->diagnostics) == 0)
    {
        return false;
    }
    diagnostics::diagnostic_t first = diagnostics::diagnostic(&compiled->diagnostics, 0);
    return first.code == code && first.fixes.count == 1 && first.fixes.data[0].applicability == applicability && first.fixes.data[0].edits.count == edits;
}

static const uint32_t FULL = diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1; // a list the limit filled, E9905 last

static bool _ends(const compiled_program_t *compiled, semantic::status_t status, uint32_t diagnostics)
{
    return compiled->model.status == status && diagnostics::count(&compiled->diagnostics) == diagnostics;
}

// ---- the renames and E1706's fix (AL2) ------------------------------------------------------------------------------

static void _write_renames(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    total := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    countOf");
        _put_number(written, index);
        _put(written, " := 1\n    total += countOf");
        _put_number(written, index);
        _put(written, "\n");
    }
    _put(written, "    return total\n}\n");
    _end_part(written);
}

static bool _renames_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _ends(compiled, semantic::status_t::failed, FULL) && _first_is(compiled, code_t::e0207, diagnostics::applicability_t::machine, 2);
}

void renames_scale_linearly(test::context_t *context)
{
    // 200,000 misspelled locals of one body, each used once: each rename finds its places in one index of the recorded
    // nodes and its collisions by lookup, never by a scan of every node and every symbol.
    _scales_linearly(context, "renames", _phase_t::check, _write_renames, _renames_end_right, 200000);
}

static void _write_repeated_imports(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "import shapes\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "import shapes as form");
        _put_number(written, index);
        _put(written, "\n");
    }
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "X");
        _put_number(written, index);
        _put(written, " :: form");
        _put_number(written, index);
        _put(written, ".SIDE\n");
    }
    _put(written, "\nmain :: function() int {\n    return shapes.SIDE\n}\n");
    _end_part(written);
    _put(written, "shapes.pyco");
    _end_part(written);
    _put(written, "export SIDE :: 1\n");
    _end_part(written);
}

static bool _repeated_imports_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _ends(compiled, semantic::status_t::failed, FULL) && _first_is(compiled, code_t::e1706, diagnostics::applicability_t::machine, 2);
}

void repeated_imports_scale_linearly(test::context_t *context)
{
    // 100,000 second imports of one module, each under a name of its own and used once: each E1706's fix finds its
    // uses in the renames' index, never by a scan of its file's nodes.
    _scales_linearly(context, "repeated imports", _phase_t::check, _write_repeated_imports, _repeated_imports_end_right, 100000);
}

// ---- lists of names (AL2, AL3) --------------------------------------------------------------------------------------

// `export A0 :: 0` and on, `count` of them, as shapes.pyco.
static void _put_exports(_written_t *written, uint32_t count)
{
    _put(written, "shapes.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "export A");
        _put_number(written, index);
        _put(written, " :: ");
        _put_number(written, index);
        _put(written, "\n");
    }
    _end_part(written);
}

// `import shapes { A0, ..., }` of `count` names.
static void _put_list(_written_t *written, uint32_t count)
{
    _put(written, "import shapes { ");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "A");
        _put_number(written, index);
        _put(written, ", ");
    }
    _put(written, "}\n");
}

static void _write_unused_names(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put_list(written, count);
    _put(written, "\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
    _put_exports(written, count);
}

static bool _unused_names_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _ends(compiled, semantic::status_t::compiled, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT) && _first_is(compiled, code_t::w1702, diagnostics::applicability_t::machine, 1);
}

void unused_names_scale_linearly(test::context_t *context)
{
    // One import listing 200,000 names on one line, every one unused: whether all are unused is decided once for the
    // import, each name's place in the list is a lookup, and each removal finds its lines without counting columns.
    // Past the limit the warnings are dropped, and the program still compiles (AL3).
    _scales_linearly(context, "unused names", _phase_t::check, _write_unused_names, _unused_names_end_right, 200000);
}

static void _write_repeated_lists(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put_list(written, count);
    _put_list(written, count);
    _put(written, "\nmain :: function() int {\n    return A0\n}\n");
    _end_part(written);
    _put_exports(written, count);
}

static bool _repeated_lists_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // one E1706 at any size
    return _ends(compiled, semantic::status_t::failed, 1) && _first_is(compiled, code_t::e1706, diagnostics::applicability_t::machine, 1);
}

void repeated_lists_scale_linearly(test::context_t *context)
{
    // The same list of 100,000 names twice: each name of the second asks whether an earlier import binds it, and
    // whether its own list has it already, by lookup, never by a scan of either list.
    _scales_linearly(context, "repeated lists", _phase_t::check, _write_repeated_lists, _repeated_lists_end_right, 100000);
}

// ---- imports and modules (the AL2 sweep) ----------------------------------------------------------------------------

static void _write_many_imports(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "import missing");
        _put_number(written, index);
        _put(written, "\n");
    }
    _put(written, "\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static bool _full_of(const compiled_program_t *compiled, code_t code)
{
    return _ends(compiled, semantic::status_t::failed, FULL) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code;
}

static bool _many_imports_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _full_of(compiled, code_t::e1702);
}

void imports_of_many_modules_scale_linearly(test::context_t *context)
{
    // 200,000 imports of as many modules, none of them found: each import finds an earlier one of its path in its
    // form, and each name it binds an earlier binding, by lookup, never by a scan of the file's imports.
    _scales_linearly(context, "imports of many modules", _phase_t::check, _write_many_imports, _many_imports_end_right, 200000);
}

static void _write_directory(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "import parts.missing");
        _put_number(written, index);
        _put(written, "\n");
    }
    _put(written, "\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "parts/part");
        _put_number(written, index);
        _put(written, ".pyco");
        _end_part(written);
        _put(written, "X :: 1\n");
        _end_part(written);
    }
}

void a_directory_of_many_files_scales_linearly(test::context_t *context)
{
    // A directory of 100,000 files, and 100,000 imports of modules beside them that are not there: each path finds its
    // file in the directory's listing by a binary search, never by a scan of the listing.
    _scales_linearly(context, "a directory of many files", _phase_t::resolve, _write_directory, _many_imports_end_right, 100000);
}

static void _write_cycles(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "import loop");
        _put_number(written, index);
        _put(written, "\n");
    }
    for (uint32_t index = 0; index < 20 * count; index++)
    {
        _put(written, "import missing");
        _put_number(written, index);
        _put(written, "\n");
    }
    _put(written, "\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "loop");
        _put_number(written, index);
        _put(written, ".pyco");
        _end_part(written);
        _put(written, "import loop");
        _put_number(written, index);
        _put(written, "\n");
        _end_part(written);
    }
}

static bool _cycles_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _ends(compiled, semantic::status_t::failed, FULL);
}

void import_cycles_scale_linearly(test::context_t *context)
{
    // 20,000 modules that each import themselves, beside 400,000 imports that find nothing: each cycle's report labels
    // its own members' imports, never every import of the program once per cycle.
    _scales_linearly(context, "import cycles", _phase_t::resolve, _write_cycles, _cycles_end_right, 20000);
}

// ---- signatures and calls (the AL2 sweep) ---------------------------------------------------------------------------

// `name :: function(p0 int, ...)` of `count` parameters, `marker` before each, returning its first.
static void _put_function(_written_t *written, const char *name, const char *marker, uint32_t count)
{
    _put(written, name);
    _put(written, " :: function(");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, index > 0 ? ", " : "");
        _put(written, marker);
        _put(written, "p");
        _put_number(written, index);
        _put(written, " int");
    }
    _put(written, ") int {\n    return p0\n}\n\n");
}

static void _write_parameters(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put_function(written, "many", "", count);
    _put(written, "main :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static bool _compiled_full(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return _ends(compiled, semantic::status_t::compiled, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
}

void parameters_scale_linearly(test::context_t *context)
{
    // A function of 300,000 parameters: each one's name meets the earlier ones' in a map, never in a scan of the
    // parameters before it.
    _scales_linearly(context, "parameters", _phase_t::check, _write_parameters, _compiled_full, 300000);
}

static void _write_references(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put_function(written, "many", "&", count);
    _put(written, "main :: function() int {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    v");
        _put_number(written, index);
        _put(written, " := 1\n");
    }
    _put(written, "    return many(");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, index > 0 ? ", v" : "v");
        _put_number(written, index);
    }
    _put(written, ")\n}\n");
    _end_part(written);
}

void references_scale_linearly(test::context_t *context)
{
    // A call passing 200,000 locals to as many `&` parameters: each reference asks a map kept by the call's serial
    // whether the call passes its variable already (E0511), never the call's other arguments.
    _scales_linearly(context, "references", _phase_t::check, _write_references, _compiled_full, 200000);
}

// ---- bodies (the AL2 sweep) -----------------------------------------------------------------------------------------

static void _write_undefined_names(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    _ = unknown");
        _put_number(written, index);
        _put(written, "\n");
    }
    _put(written, "    return 0\n}\n");
    _end_part(written);
}

static bool _undefined_names_end_right(const compiled_program_t *compiled, uint32_t count)
{
    return _ends(compiled, semantic::status_t::failed, count) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e0202;
}

void undefined_names_scale_linearly(test::context_t *context)
{
    // A body of 100,000 statements, each using a name nothing declares: E0203's search reads each open block's
    // declarations once, into a map, never the rest of every open block once per undefined name.
    _scales_linearly(context, "undefined names", _phase_t::check, _write_undefined_names, _undefined_names_end_right, 100000, true);
}

static void _write_large_body(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    _v");
        _put_number(written, index);
        _put(written, " := 1\n");
    }
    _put(written, "    return 0\n}\n");
    for (uint32_t index = 0; index < count / 2; index++)
    {
        _put(written, "\n_empty");
        _put_number(written, index);
        _put(written, " :: function() {\n}\n");
    }
    _end_part(written);
}

static bool _compiled_clean(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // clean at any size
    return _ends(compiled, semantic::status_t::compiled, 0);
}

void bodies_after_a_large_one_scale_linearly(test::context_t *context)
{
    // A body of 460,000 locals, then 230,000 empty functions: each body's maps are emptied at the cost of what the one
    // before held (core::reset), never of the capacity the large one left them. 460,000 names fill a map past 2^19
    // slots' load, so the capacity left is 2^20, and an eighth as many leaves 2^17: clearing at each later body would
    // cost the checker several times its linear work.
    _scales_linearly(context, "bodies after a large one", _phase_t::check, _write_large_body, _compiled_clean, 460000);
}

// ---- long lines (the AL2 sweep) -------------------------------------------------------------------------------------

static void _write_signatures_on_one_line(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    return 0\n}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "_f");
        _put_number(written, index);
        _put(written, " :: function() { } ");
    }
    _put(written, "\n");
    _end_part(written);
}

static bool _at_most_full(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // the limit bounds every size
    return diagnostics::count(&compiled->diagnostics) <= FULL;
}

void signatures_on_one_line_scale_linearly(test::context_t *context)
{
    // 100,000 functions on one line, each a second statement there (E0123): whether each body's `{` follows its
    // signature, and each fix's indentation, are found by the lines alone (source::line_of), never by counting the
    // columns before them.
    _scales_linearly(context, "signatures on one line", _phase_t::resolve, _write_signatures_on_one_line, _at_most_full, 100000);
}

static void _write_imports_on_one_line(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "import early");
        _put_number(written, index);
        _put(written, " ");
    }
    _put(written, "\n\nmain :: function() int {\n    return 0\n}\n\nX :: 1");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, " import late");
        _put_number(written, index);
    }
    _put(written, "\n");
    _end_part(written);
}

static bool _full(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // past the limit, every size ends alike
    return diagnostics::count(&compiled->diagnostics) == FULL;
}

void imports_on_one_line_scale_linearly(test::context_t *context)
{
    // 100,000 imports on the first line, and 100,000 more on one line after a definition: where the imports end, and
    // each late one's move to them (E1701), are found by lines and offsets alone, never by counting columns.
    _scales_linearly(context, "imports on one line", _phase_t::resolve, _write_imports_on_one_line, _full, 100000);
}

// ---- one fix of many edits (the AL2 sweep) --------------------------------------------------------------------------

static void _write_many_uses(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    countOfThings := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    countOfThings += 1\n");
    }
    _put(written, "    return countOfThings\n}\n");
    _end_part(written);
}

static bool _many_uses_end_right(const compiled_program_t *compiled, uint32_t count)
{
    return _ends(compiled, semantic::status_t::failed, 1) && _first_is(compiled, code_t::e0207, diagnostics::applicability_t::machine, count + 2);
}

void a_rename_of_many_uses_scales_linearly(test::context_t *context)
{
    // One misspelled local written 200,000 times: its rename's edits are checked against each other once, by a sort at
    // `finish`, never each against the fix's others, which in a build with asserts is E² of them.
    _scales_linearly(context, "a rename of many uses", _phase_t::check, _write_many_uses, _many_uses_end_right, 200000);
}

// ---- rendering (AL5) ------------------------------------------------------------------------------------------------

static void _write_undefined_on_one_line(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    return u0");
    for (uint32_t index = 1; index < count; index++)
    {
        _put(written, " + u");
        _put_number(written, index);
    }
    _put(written, "\n}\n");
    _end_part(written);
}

// The processor time rendering the diagnostics of `count` undefined names on one line takes, as text and as JSON; false
// when a step was refused or the compilation did not report one E0202 a name.
static bool _render(test::context_t *context, uint32_t count, clock_t *text_ticks, clock_t *json_ticks)
{
    _written_t written = _written(context->allocator);
    _write_undefined_on_one_line(&written, count);
    bool kept = _files(&written);
    compiled_program_t compiled = {};
    if (kept)
    {
        compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
    }
    kept = kept && compiled.checked && diagnostics::count(&compiled.diagnostics) == count;
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    clock_t started = clock();
    kept = kept && diagnostics::render_text(&compiled.diagnostics, &compiled.registry, &out);
    *text_ticks = clock() - started;
    core::clear(&out);
    started = clock();
    kept = kept && diagnostics::render_json(&compiled.diagnostics, &compiled.registry, &out);
    *json_ticks = clock() - started;
    core::destroy(&out);
    if (written.kept)
    {
        destroy_program(&compiled);
    }
    _destroy(&written);
    return kept;
}

// The text form's rendering time, then the JSON form's.
static bool _measure_rendering(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    clock_t text_ticks = 0;
    clock_t json_ticks = 0;
    bool kept = _render(context, count, &text_ticks, &json_ticks);
    seconds[0] = static_cast<double>(text_ticks) / CLOCKS_PER_SEC;
    seconds[1] = static_cast<double>(json_ticks) / CLOCKS_PER_SEC;
    return kept;
}

void rendering_scales_linearly(test::context_t *context)
{
    // 10,000 E0202s on one line of about 90 KB, rendered as text and as JSON: each position counts its column from a
    // mark of the line (source::position), and each excerpt shows a window of the line, so each diagnostic costs a
    // bounded size, never its line's length.
    const char *const forms[2] = {"the text form", "the JSON form"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, forms, 2, _measure_rendering, nullptr, 10000));
}

// ---- structs (005/01 R14) -------------------------------------------------------------------------------------------

static void _write_struct_fields(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "wide :: struct {");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, " f");
        _put_number(written, index);
        _put(written, " int,");
    }
    _put(written, " }\n\nmain :: function() int {\n    spot := wide {");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, " .f");
        _put_number(written, index);
        _put(written, " = 1,");
    }
    _put(written, " }\n    return spot.f0");
    for (uint32_t index = 1; index < count; index++)
    {
        _put(written, " + spot.f");
        _put_number(written, index);
    }
    _put(written, "\n}\n");
    _end_part(written);
}

static bool _struct_fields_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // every size compiles
    return _ends(compiled, semantic::status_t::compiled, 0);
}

void struct_fields_scale_linearly(test::context_t *context)
{
    // A struct of 65,535 fields, the limit (R12), a literal naming each and a read of each: each field found by one
    // lookup, never a scan of the struct's fields, and the literal's given fields kept by index.
    _scales_linearly(context, "struct fields", _phase_t::check, _write_struct_fields, _struct_fields_end_right, semantic::STRUCT_FIELDS_MAXIMUM);
}

// `count` structs of an enum, each a type of its own, held by one struct that a constant's function writes as text.
static void _write_text_types(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "wide :: struct {");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, index == 0 ? " f" : ", f");
        _put_number(written, index);
        _put(written, " t");
        _put_number(written, index);
    }
    _put(written, " }\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "t");
        _put_number(written, index);
        _put(written, " :: struct { v level }\n\n");
    }
    _put(written, "level :: enum { low = BASE, high }\n\nBASE :: 3\n\nX :: made(false)\n\nmade :: function(whole bool) string {\n    given := wide{}\n    return if whole then \"{given}\" else \"\"\n}\n\n"
                  "main :: function() int {\n    return X.length()\n}\n");
    _end_part(written);
}

void text_forms_of_many_types_scale_linearly(test::context_t *context)
{
    // A text form's check walks every type its value holds, for an interface value and for the enums whose cases it
    // reads (AQ521): each type is met by its mark, never by a scan of those met, up to a struct of 65,535 types.
    _scales_linearly(context, "a text form of many types", _phase_t::check, _write_text_types, _struct_fields_end_right, semantic::STRUCT_FIELDS_MAXIMUM);
}

// A chain of `count` structs, each holding an array of the next, whose first a constant's function compares and writes
// as text.
static void _write_type_chain(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "X :: made()\n\nmade :: function() string {\n    given := t0{}\n    other := t0{}\n    if given == other {\n        return \"{given}\"\n    }\n    return \"\"\n}\n\n"
                  "main :: function() int {\n    return X.length()\n}\n");
    for (uint32_t index = 0; index + 1 < count; index++)
    {
        _put(written, "\nt");
        _put_number(written, index);
        _put(written, " :: struct { next []t");
        _put_number(written, index + 1);
        _put(written, " }\n");
    }
    _put(written, "\nt");
    _put_number(written, count - 1);
    _put(written, " :: struct { v int }\n");
    _end_part(written);
}

void type_chains_scale_linearly(test::context_t *context)
{
    // AQ523: a walk's depth is never a type's (06 R46), so 20,000 structs, each a level under the one before it by an
    // array, are compared, written as text and lowered, and the constant's run does both, on the native stack any
    // program has.
    _scales_linearly(context, "a chain of types", _phase_t::check, _write_type_chain, _struct_fields_end_right, 20000);
}

// A struct of one field and `count` methods, each calling the one before it, and main calling the last: methods
// collected into the member table and its chain, each call's member found by one lookup (02 R1).
static void _write_methods(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "point :: struct { x int }\n\npoint.m0 :: function() int {\n    return this.x\n}\n");
    for (uint32_t index = 1; index < count; index++)
    {
        _put(written, "\npoint.m");
        _put_number(written, index);
        _put(written, " :: function() int {\n    return this.m");
        _put_number(written, index - 1);
        _put(written, "() + 1\n}\n");
    }
    _put(written, "\nmain :: function() int {\n    return point{}.m");
    _put_number(written, count - 1);
    _put(written, "()\n}\n");
    _end_part(written);
}

void methods_scale_linearly(test::context_t *context)
{
    _scales_linearly(context, "methods", _phase_t::check, _write_methods, _struct_fields_end_right, 4096);
}

static void _write_struct_chain(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "s0 :: struct { x int = 1 }\n");
    for (uint32_t index = 1; index < count; index++)
    {
        _put(written, "s");
        _put_number(written, index);
        _put(written, " :: struct { held s");
        _put_number(written, index - 1);
        _put(written, ", y int = 2 }\n");
    }
    _put(written, "\nmain :: function() int {\n    spot := s");
    _put_number(written, count - 1);
    _put(written, "{}\n    return spot.y\n}\n");
    _end_part(written);
}

// A chain past 64 deep is E9918 once, at s64 (R21); a shorter one compiles.
static bool _struct_chain_ends_right(const compiled_program_t *compiled, uint32_t count)
{
    if (count <= bytecode::RECORD_DEPTH_MAXIMUM)
    {
        return _ends(compiled, semantic::status_t::compiled, 0);
    }
    return _ends(compiled, semantic::status_t::failed, 1) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e9918;
}

void struct_chains_scale_linearly(test::context_t *context)
{
    // 10,000 structs each holding the one before (R14): containment's walk, the sizes, the depths and each struct's
    // default value made once each, on explicit stacks, so the chain costs no native stack and no walk per struct, and
    // past 64 deep it is one E9918 (R21).
    _scales_linearly(context, "struct chains", _phase_t::check, _write_struct_chain, _struct_chain_ends_right, 10000);
}

// ---- optionals (plans/005-data 04 R13) -----------------------------------------------------------------------------

static void _write_fallback_chain(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    maybe := ?int{}\n    return maybe");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, " ?? maybe");
    }
    _put(written, " ?? 0\n}\n");
    _end_part(written);
}

void fallback_chains_scale_linearly(test::context_t *context)
{
    // A `??` chain of 100,000 links (U6): one list, checked from its right end in a loop, so the chain costs no native
    // stack and no walk per link.
    _scales_linearly(context, "fallback chains", _phase_t::check, _write_fallback_chain, _compiled_clean, 100000);
}

// ---- constants that wait for a type (AQ685) ------------------------------------------------------------------------

// `before`, `count` pieces with `between` after each but the last, then `after`, in a function of a bool `c`.
static void _write_waiting(_written_t *written, uint32_t count, const char *before, const char *piece, const char *between, const char *after)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "export at :: function(c bool, x int8) bool {\n    _ = c\n    return ");
    _put(written, before);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, piece);
        _put(written, index + 1 < count ? between : "");
    }
    _put(written, after);
    _put(written, "\n}\n\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static void _write_waiting_chain(_written_t *written, uint32_t count)
{
    _write_waiting(written, count, "", "(if c then 0 else 1)", " + ", " + x > 5");
}

static void _write_waiting_arms(_written_t *written, uint32_t count)
{
    _write_waiting(written, count, "(", "if c then 1 + (if c then 2 else 3) else ", "", "4) == x");
}

static void _write_waiting_literal(_written_t *written, uint32_t count)
{
    _write_waiting(written, count, "[", "if c then 0 else 1", ", ", "] == [x]");
}

static void _write_waiting_length(_written_t *written, uint32_t count)
{
    _write_waiting(written, count, "[", "0", ", ", ", x] == [x]");
}

// Each piece a literal 32 deep, its one value typed.
static void _write_waiting_depth(_written_t *written, uint32_t count)
{
    _write_waiting(written, count, "[", "[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[x]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]", ", ", "].length() > 5");
}

void what_waits_scales_linearly(test::context_t *context)
{
    // Each part of what waits is typed once, when the place gives the type: an operand of a chain and never the prefix
    // before it again, an arm of an `else if` chain, an element of a literal beside a typed one, or before one, and
    // each of a literal's literals.
    _scales_linearly(context, "a chain that waits", _phase_t::check, _write_waiting_chain, _compiled_clean, 40000);
    _scales_linearly(context, "arms that wait", _phase_t::check, _write_waiting_arms, _compiled_clean, 40000);
    _scales_linearly(context, "a literal that waits", _phase_t::check, _write_waiting_literal, _compiled_clean, 40000);
    _scales_linearly(context, "a literal whose last element is typed", _phase_t::check, _write_waiting_length, _compiled_clean, 100000);
    _scales_linearly(context, "deep literals", _phase_t::check, _write_waiting_depth, _compiled_clean, 4000);
}

// `s0` holds `s{count - 1}`, and each other `s{i}` holds `s{i - 1}`, each by `held` (`?` before its type for an
// optional's): a cycle through every struct.
static void _write_cycle(_written_t *written, uint32_t count, const char *held)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "s0 :: struct { held ");
    _put(written, held);
    _put(written, "s");
    _put_number(written, count - 1);
    _put(written, ", x int }\n");
    for (uint32_t index = 1; index < count; index++)
    {
        _put(written, "s");
        _put_number(written, index);
        _put(written, " :: struct { held ");
        _put(written, held);
        _put(written, "s");
        _put_number(written, index - 1);
        _put(written, ", y int }\n");
    }
    _put(written, "\nmain :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static void _write_struct_cycle(_written_t *written, uint32_t count)
{
    _write_cycle(written, count, "");
}

static void _write_optional_cycle(_written_t *written, uint32_t count)
{
    _write_cycle(written, count, "?");
}

// The cycle is E0603 once.
static bool _cycle_ends_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count);
    return _ends(compiled, semantic::status_t::failed, 1) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e0603;
}

void optional_cycles_scale_linearly(test::context_t *context)
{
    // E0603's walk through a cycle of 10,000 structs, each holding the next through an optional (R13): containment's
    // walk goes through an optional as through a field, on its explicit stack, once per struct.
    _scales_linearly(context, "optional cycles", _phase_t::check, _write_optional_cycle, _cycle_ends_right, 10000);
}

void struct_cycles_scale_linearly(test::context_t *context)
{
    // The same cycle by value (005/01 R1): each member's fields tested against the component in constant time, by
    // Tarjan's marks, where a scan of the component per field took 38.6 times for 8 times the structs at 10,000. At
    // 06-3 the checks' other work a struct had grown so a scan gave 22.5 there, under the bound (CY1, 3c's table), so
    // the ladder goes to 40,000, where the scan's share is four times as large.
    _scales_linearly(context, "struct cycles", _phase_t::check, _write_struct_cycle, _cycle_ends_right, 40000);
}

// ---- enums and matches (plans/005-data 03 R13) ----------------------------------------------------------------------

// An enum of `count` cases, positions and every tenth an explicit value past them, and main's match of a value of it
// with an arm for every case: each case collected into the member table, its value folded once and its repeat found
// by one lookup, each pattern's case by one, and the cover sorted once.
static void _write_enum_cases(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "wide :: enum {");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, index == 0 ? " c" : ", c");
        _put_number(written, index);
        if (index % 10 == 9)
        {
            _put(written, " = ");
            _put_number(written, count + index);
        }
    }
    _put(written, " }\n\nmain :: function() int {\n    w := wide.c0\n    return match w {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "        .c");
        _put_number(written, index);
        _put(written, " => ");
        _put_number(written, index % 100);
        _put(written, "\n");
    }
    _put(written, "    }\n}\n");
    _end_part(written);
}

// At the limit it compiles; one past it is E9919 at the enum's name, once.
static bool _enum_cases_end_right(const compiled_program_t *compiled, uint32_t count)
{
    if (count <= semantic::ENUM_CASES_MAXIMUM)
    {
        return _ends(compiled, semantic::status_t::compiled, 0);
    }
    return compiled->model.status == semantic::status_t::failed && diagnostics::count(&compiled->diagnostics) > 0 && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e9919;
}

void enum_cases_scale_linearly(test::context_t *context)
{
    _scales_linearly(context, "enum cases", _phase_t::check, _write_enum_cases, _enum_cases_end_right, semantic::ENUM_CASES_MAXIMUM);
}

void an_enum_past_its_limit_is_e9919(test::context_t *context)
{
    _written_t written = _written(context->allocator);
    _write_enum_cases(&written, semantic::ENUM_CASES_MAXIMUM + 1);
    PYCO_SCRIPT_REQUIRE(context, _files(&written));
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, compiled.checked && _enum_cases_end_right(&compiled, semantic::ENUM_CASES_MAXIMUM + 1));
    destroy_program(&compiled);
    _destroy(&written);
}

// `interfaces` interfaces of `members` members each, member `m` of interface `i` taking a `[i * members + m + 1]int`,
// so every member's signature is distinct (plans/006-abstraction 02 R15), and a `main`.
static void _write_interfaces(_written_t *written, uint32_t interfaces, uint32_t members)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t interface = 0; interface < interfaces; interface++)
    {
        _put(written, "shape");
        _put_number(written, interface);
        _put(written, " :: interface {\n");
        for (uint32_t member = 0; member < members; member++)
        {
            _put(written, "    m");
            _put_number(written, member);
            _put(written, " :: function(a [");
            _put_number(written, interface * members + member + 1);
            _put(written, "]int),\n");
        }
        _put(written, "}\n\n");
    }
    _put(written, "main :: function() int {\n    return 1\n}\n");
    _end_part(written);
}

// The program `_write_interfaces` writes checked: compiled at the limits, and E9922 alone past them at the interface's
// name, `shape<named>`.
static bool _interfaces_end_right(test::context_t *context, uint32_t interfaces, uint32_t members, bool past, uint32_t named)
{
    _written_t written = _written(context->allocator);
    _write_interfaces(&written, interfaces, members);
    bool right = _files(&written);
    compiled_program_t compiled = {};
    if (right)
    {
        compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
        right = compiled.checked;
    }
    if (right && !past)
    {
        right = compiled.model.status == semantic::status_t::compiled;
    }
    else if (right)
    {
        char name[32];
        snprintf(name, sizeof(name), "shape%u", named);
        right = compiled.model.status == semantic::status_t::failed && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == code_t::e9922 &&
                same_text(source::text(&compiled.registry, diagnostics::diagnostic(&compiled.diagnostics, 0).range), name);
    }
    if (!right)
    {
        printf("    %u interfaces of %u members: %u diagnostics, the status %u\n", interfaces, members, diagnostics::count(&compiled.diagnostics), static_cast<uint32_t>(compiled.model.status));
    }
    destroy_program(&compiled);
    _destroy(&written);
    return right;
}

void an_interface_past_its_limits_is_e9922(test::context_t *context)
{
    // R15: a member call names its member in a byte and its signature in 16 bits (bytecode.h), so an interface holds
    // at most 256 members, and the program's interfaces 65,536 distinct member signatures between them: at each limit
    // it compiles, one past it is E9922 at the interface's name, once, the signatures' at the first interface past it.
    PYCO_SCRIPT_CHECK(context, _interfaces_end_right(context, 1, bytecode::MEMBERS_MAXIMUM, false, 0));
    PYCO_SCRIPT_CHECK(context, _interfaces_end_right(context, 1, bytecode::MEMBERS_MAXIMUM + 1, true, 0));
    PYCO_SCRIPT_CHECK(context, _interfaces_end_right(context, bytecode::MEMBER_SIGNATURES_MAXIMUM / bytecode::MEMBERS_MAXIMUM, bytecode::MEMBERS_MAXIMUM, false, 0));
    PYCO_SCRIPT_CHECK(context, _interfaces_end_right(context, bytecode::MEMBER_SIGNATURES_MAXIMUM / bytecode::MEMBERS_MAXIMUM + 1, bytecode::MEMBERS_MAXIMUM, true, bytecode::MEMBER_SIGNATURES_MAXIMUM / bytecode::MEMBERS_MAXIMUM));
    // A member's signature is its table's function's with the receiver counted (E9910): 254 parameters compile, 255
    // are E9910 at the member's name.
    for (uint32_t parameters = 254; parameters <= 255; parameters++)
    {
        _written_t written = _written(context->allocator);
        _put(&written, "main.pyco");
        _end_part(&written);
        _put(&written, "shape :: interface {\n    wide :: function(");
        for (uint32_t index = 0; index < parameters; index++)
        {
            _put(&written, index == 0 ? "a" : ", a");
            _put_number(&written, index);
            _put(&written, " int");
        }
        _put(&written, "),\n}\n\nmain :: function() int {\n    return 1\n}\n");
        _end_part(&written);
        PYCO_SCRIPT_REQUIRE(context, _files(&written));
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
        bool past = parameters == 255;
        bool right = past ? compiled.model.status == semantic::status_t::failed && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == code_t::e9910 &&
                                same_text(source::text(&compiled.registry, diagnostics::diagnostic(&compiled.diagnostics, 0).range), "wide")
                          : compiled.model.status == semantic::status_t::compiled;
        if (!right)
        {
            printf("    a member of %u parameters: %u diagnostics, the status %u\n", parameters, diagnostics::count(&compiled.diagnostics), static_cast<uint32_t>(compiled.model.status));
        }
        PYCO_SCRIPT_CHECK(context, right);
        destroy_program(&compiled);
        _destroy(&written);
    }
}

// A match of an `int` with `count` arms, each a range of ten values one time in two and a value otherwise, then `_`:
// the cover's intervals sorted once and each segment taken once, never a scan of the earlier arms per arm.
static void _write_match_arms(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    n := 7\n    return match n {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "        ");
        _put_number(written, index * 20);
        if (index % 2 == 0)
        {
            _put(written, " ..= ");
            _put_number(written, index * 20 + 9);
        }
        _put(written, " => ");
        _put_number(written, index % 100);
        _put(written, "\n");
    }
    _put(written, "        _ => 0\n    }\n}\n");
    _end_part(written);
}

static bool _compiles(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count);
    return _ends(compiled, semantic::status_t::compiled, 0);
}

void match_arms_scale_linearly(test::context_t *context)
{
    _scales_linearly(context, "match arms", _phase_t::check, _write_match_arms, _compiles, 32768);
}

// A chain through lengths, written last first (005/06 R34): `s0` a struct, then for each k a constant `N_k` reading
// `s_(k-1)`'s default and a struct `s_k` holding `[N_k]int`, so resolving the last struct's field needs every constant
// and struct before it, and `main` reads the last. The walk resolves them on its explicit stacks, never the native
// stack, and once each.
static void _write_lengths(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "main :: function() int {\n    return s");
    _put_number(written, count - 1);
    _put(written, "{}.size\n}\n");
    for (uint32_t index = count - 1; index > 0; index--)
    {
        _put(written, "\ns");
        _put_number(written, index);
        _put(written, " :: struct { cells [N");
        _put_number(written, index);
        _put(written, "]int, size int = 1 }\n\nN");
        _put_number(written, index);
        _put(written, " :: s");
        _put_number(written, index - 1);
        _put(written, "{}.size\n");
    }
    _put(written, "\ns0 :: struct { size int = 1 }\n");
    _end_part(written);
}

static bool _lengths_end_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // every size compiles
    return _ends(compiled, semantic::status_t::compiled, 0);
}

void lengths_through_structs_scale_linearly(test::context_t *context)
{
    // 06 R34's stack and growth case: 65,536 structs and constants chained through lengths, last first, resolved by the
    // walk with no native stack by the chain's length, each once (a rescan per link would be quadratic).
    _scales_linearly(context, "lengths through structs", _phase_t::check, _write_lengths, _lengths_end_right, 65536);
}

// ---- a map literal's constant keys (AQ250) --------------------------------------------------------------------------

// The 64-bit inverse of `x` (odd) by Newton's iteration, each step doubling its correct bits.
static uint64_t _inverse(uint64_t x)
{
    uint64_t inverse = x;
    for (uint32_t step = 0; step < 6; step++)
    {
        inverse *= 2 - x * inverse;
    }
    return inverse;
}

// core::mix64's inverse: each `x ^= x >> 33` its own inverse, each product undone by its constant's inverse.
static uint64_t _unmix64(uint64_t value)
{
    value ^= value >> 33;
    value *= _inverse(0xC4CEB9FE1A85EC53ull);
    value ^= value >> 33;
    value *= _inverse(0xFF51AFD7ED558CCDull);
    value ^= value >> 33;
    return value;
}

static void _put_wide(_written_t *written, uint64_t number)
{
    char digits[24];
    int length = snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(number));
    written->kept = written->kept && core::append(&written->bytes, {.data = digits, .length = static_cast<uint32_t>(length)});
}

// `count` struct keys of two uint64s, each `b` chosen so the checker's key hash, mix64(mix64(a) ^ b), is one value for
// every key, and the first key written again last: E0906 once.
static void _write_one_hash(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "key :: struct { a uint64, b uint64 }\n\nSCORES :: [");
    uint64_t target = _unmix64(0x0123456789ABCDEFull);
    for (uint32_t index = 0; index <= count; index++)
    {
        uint64_t a = index < count ? index : 0;
        _put(written, index == 0 ? "key { .a = " : ", key { .a = ");
        _put_wide(written, a);
        _put(written, ", .b = ");
        _put_wide(written, target ^ core::mix64(a));
        _put(written, " }: 0");
    }
    _put(written, "]\n\nmain :: function() int {\n    return SCORES.length()\n}\n");
    _end_part(written);
}

static bool _one_hash_ends_right(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count);
    return _ends(compiled, semantic::status_t::failed, 1) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e0906;
}

// `count` struct keys naming one string constant of 32 * `count` bytes beside their numbers.
static void _write_one_long_name(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "key :: struct { name string, number int }\n\nLONG :: \"");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "abcdefghijklmnopqrstuvwxyzabcdef");
    }
    _put(written, "\"\n\nSCORES :: [");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, index == 0 ? "key { .name = LONG, .number = " : ", key { .name = LONG, .number = ");
        _put_number(written, index);
        _put(written, " }: 0");
    }
    _put(written, "]\n\nmain :: function() int {\n    return SCORES.length()\n}\n");
    _end_part(written);
}

static bool _compiles_clean(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count);
    return _ends(compiled, semantic::status_t::compiled, 0);
}

void map_keys_of_one_hash_meet_as_neighbours(test::context_t *context)
{
    // AQ250: three struct keys of one checker hash, the first written again last, between them a key of the same hash.
    // E0906's order is the hash and then the constants' own order, so the two equal keys meet as neighbours: E0906
    // once. Ordered by the hash alone they keep the written order, and the second is never told. Untimed, beside the
    // ladder below, so a table's first pass sees it.
    clock_t ticks = 0;
    bool right = false;
    PYCO_SCRIPT_REQUIRE(context, _run(context, _phase_t::check, _write_one_hash, _one_hash_ends_right, 2, &ticks, &right));
    PYCO_SCRIPT_CHECK(context, right);
}

void map_literal_keys_scale_linearly(test::context_t *context)
{
    // AQ250: a map literal's constant keys cost the checker n log n in the source's bytes, whatever they are. Keys of
    // one hash meet as neighbours in E0906's order, the hash and then the constants' own order, never as pairs of a
    // run; and a string constant named by every key is hashed once and compared by its run in the pool, its bytes not
    // read again.
    _scales_linearly(context, "map keys of one hash", _phase_t::check, _write_one_hash, _one_hash_ends_right, 8000);
    _scales_linearly(context, "map keys naming one long string", _phase_t::check, _write_one_long_name, _compiles_clean, 8000);
}

// ---- interface conversions (plans/006-abstraction 02 R8)
// -------------------------------------------------------------

// K types each converted to K interfaces of three members, K the root of `count` (at least 1), so `count` pairs: each
// type has its interfaces' members, `area`, `grow` and its own `tag_j` for each interface j, and `main` converts each
// type to each interface and calls the interface's own member.
static void _write_conversions(_written_t *written, uint32_t count)
{
    uint32_t k = 1;
    while ((k + 1) * (k + 1) <= count)
    {
        k++;
    }
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t j = 0; j < k; j++)
    {
        _put(written, "s");
        _put_number(written, j);
        _put(written, " :: interface {\n    area :: function() int,\n    grow :: mutable function(step int),\n    tag");
        _put_number(written, j);
        _put(written, " :: function() int,\n}\n");
    }
    for (uint32_t i = 0; i < k; i++)
    {
        _put(written, "t");
        _put_number(written, i);
        _put(written, " :: struct { side int }\n");
        _put(written, "t");
        _put_number(written, i);
        _put(written, ".area :: function() int {\n    return this.side\n}\n");
        _put(written, "t");
        _put_number(written, i);
        _put(written, ".grow :: mutable function(step int) {\n    this.side += step\n}\n");
        for (uint32_t j = 0; j < k; j++)
        {
            _put(written, "t");
            _put_number(written, i);
            _put(written, ".tag");
            _put_number(written, j);
            _put(written, " :: function() int {\n    return ");
            _put_number(written, j);
            _put(written, "\n}\n");
        }
    }
    _put(written, "\nmain :: function() int {\n    total := 0\n");
    for (uint32_t i = 0; i < k; i++)
    {
        for (uint32_t j = 0; j < k; j++)
        {
            _put(written, "    total += s");
            _put_number(written, j);
            _put(written, "(t");
            _put_number(written, i);
            _put(written, " { .side = 1 }).tag");
            _put_number(written, j);
            _put(written, "()\n");
        }
    }
    _put(written, "    return total\n}\n");
    _end_part(written);
}

void interface_conversions_scale_linearly(test::context_t *context)
{
    // R8: satisfaction is decided once a pair of a held type and an interface, and its cost is the pair's members, so
    // K types converted to K interfaces, K^2 pairs, check in time linear in the pairs: up to 128 types and 128
    // interfaces, 16,384 pairs, each type with 130 methods.
    _scales_linearly(context, "interface conversions", _phase_t::check, _write_conversions, _compiled_clean, 16384);
}

// ---- instances (plans/006-abstraction 03 R12) -----------------------------------------------------------------------

// Compiled with no diagnostic, its status and first code printed when not, so a size that ends otherwise says how.
static bool _instances_compiled(const compiled_program_t *compiled, uint32_t count)
{
    bool clean = _ends(compiled, semantic::status_t::compiled, 0);
    if (!clean)
    {
        uint32_t listed = diagnostics::count(&compiled->diagnostics);
        core::string_view_t code = listed > 0 ? diagnostics::code_text(diagnostics::diagnostic(&compiled->diagnostics, 0).code) : core::text("none");
        printf("%u items: status %u, %u diagnostics, the first %.*s\n", count, static_cast<uint32_t>(compiled->model.status), listed, static_cast<int>(code.length), code.data);
    }
    return clean;
}

// `count` generic functions, each asked for at `int` and at `float` by main: 2 * `count` instances, each checked once
// on its own table, and charged once against E9924's budget.
static void _write_generic_instances(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "g");
        _put_number(written, index);
        _put(written, " :: function[T: numeric](value T) T {\n    return value + value\n}\n\n");
    }
    _put(written, "main :: function() int {\n    total := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    total += g");
        _put_number(written, index);
        _put(written, "(1) + int(g");
        _put_number(written, index);
        _put(written, "(1.5))\n");
    }
    _put(written, "    return total\n}\n");
    _end_part(written);
}

void generic_instances_scale_linearly(test::context_t *context)
{
    // R12: 32,768 instances of 16,384 generics, each found by its hash, checked once and charged once, so neither the
    // instances' table nor the budget's count walks the instances made before.
    _scales_linearly(context, "generic instances", _phase_t::check, _write_generic_instances, _instances_compiled, 16384);
}

// `count` structs, one generic at each: half the instances' defaults a constant's need, half the sweep's at the walk's
// end, each default its type's and a written one, its generic's. Exported, so none is unused.
static void _write_instance_defaults(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "export pair[T] :: struct { first T, n int = 4 }\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "export s");
        _put_number(written, index);
        _put(written, " :: struct { x int = 1 }\n\n");
        _put(written, index % 2 == 0 ? "export C" : "export f");
        _put_number(written, index);
        _put(written, index % 2 == 0 ? " :: pair[s" : " :: function(given pair[s");
        _put_number(written, index);
        _put(written, index % 2 == 0 ? "]{}.first.x\n\n" : "]) int {\n    return given.n\n}\n\n");
    }
    _put(written, "main :: function() int {\n    return C0\n}\n");
    _end_part(written);
}

// `count` structs, 60 generics each holding the next at its own argument: 60 * `count` instances, each `g0[s<k>]{}`
// made of the 59 under it, by a constant's need for every other struct.
static void _write_nested_instance_defaults(_written_t *written, uint32_t count)
{
    constexpr uint32_t DEEP = 60;
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t level = 0; level < DEEP; level++)
    {
        _put(written, "export g");
        _put_number(written, level);
        _put(written, "[T] :: struct { n int = 1, held ");
        _put(written, level + 1 < DEEP ? "g" : "T");
        if (level + 1 < DEEP)
        {
            _put_number(written, level + 1);
            _put(written, "[T]");
        }
        _put(written, " }\n\n");
    }
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "export s");
        _put_number(written, index);
        _put(written, " :: struct { x int = 1 }\n\n");
        _put(written, index % 2 == 0 ? "export C" : "export f");
        _put_number(written, index);
        _put(written, index % 2 == 0 ? " :: g0[s" : " :: function(given g0[s");
        _put_number(written, index);
        _put(written, index % 2 == 0 ? "]{}.held.held.n\n\n" : "]) int {\n    return given.n\n}\n\n");
    }
    _put(written, "main :: function() int {\n    return C0\n}\n");
    _end_part(written);
}

// A link of a chain of structs, each one's default made of the next's through an instance of a generic, a `@` the
// next struct's number and a `#` its own.
struct _link_t
{
    const char *name;
    const char *head; // before the chain: the generic's definition
    const char *text; // one struct's fields, and what else its link takes
};

static const _link_t LINKS[] = {
    {"a literal of the field's own type, held apart", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { a []g[s@] = [g[s@]{}], n int = 3 }\n\n"},
    {"a literal the default reads through", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { n int = g[s@]{}.held.n }\n\n"},
    {"a literal of an alias", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { n int = r#{}.held.n }\n\nexport r# :: g[s@]\n\n"},
    {"a literal of an array's instance", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { n int = g[[]g[s@]]{ .held = [g[s@]{}] }.held[0].held.n }\n\n"},
    {"a literal of an optional's instance", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { n int = if g[?s@]{ .held = s@{} }.held == none then 4 else s@{}.n }\n\n"},
    {"an enum's default, its first case's payload", "export e[T] :: enum { some(held T), none_of }\n\n", "export s# :: struct { a []e[s@] = [e[s@]{}], n int = 3 }\n\n"},
    {"an enum's case", "export e[T] :: enum { none_of = 3, some = 4 }\n\n", "export s# :: struct { n int = int(e[s@].none_of) + s@{}.n - 3 }\n\n"},
    {"an enum's case, its value the next's", "", "export e#[T] :: enum { high = s@{}.n }\n\nexport s# :: struct { n int = int(e#[int].high) }\n\n"},
    {"the same through an alias", "", "export e#[T] :: enum { high = s@{}.n }\n\nexport r# :: e#[int]\n\nexport s# :: struct { n int = int(r#.high) }\n\n"},
    {"a conversion to an enum's instance (AQ604)", "", "export e#[T] :: enum { high = s@{}.n }\n\nexport s# :: struct { n int = int(e#[int](3)) }\n\n"},
    {"the same through an alias (AQ604)", "", "export e#[T] :: enum { high = s@{}.n }\n\nexport r# :: e#[int]\n\nexport s# :: struct { n int = int(r#(3)) }\n\n"},
    {"a deliberate conversion's (AQ604)", "", "export e#[T] :: enum { high = s@{}.n }\n\nexport s# :: struct { n int = if checked_convert[e#[int]](3) == none then 4 else 3 }\n\n"},
    {"a call whose body makes it", "export g[T] :: struct { held T, m int = 1 }\n\n", "export s# :: struct { n int = read#() }\n\nread# :: function() int {\n    return g[s@]{}.held.n\n}\n\n"},
};

static void _put_link(_written_t *written, const _link_t &link, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, link.head);
    _put(written, "export row :: struct { cells [s0{}.n]int }\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        for (const char *at = link.text; *at != '\0'; at++)
        {
            const char one[2] = {*at, '\0'};
            if (*at == '#' || *at == '@')
            {
                _put_number(written, index + (*at == '@' ? 1u : 0u));
            }
            else
            {
                _put(written, one);
            }
        }
    }
    _put(written, "export s");
    _put_number(written, count);
    _put(written, " :: struct { n int = 3 }\n\nmain :: function() int {\n    return row{}.cells.length()\n}\n");
    _end_part(written);
}

static void _write_held_chain(_written_t *written, uint32_t count)
{
    _put_link(written, LINKS[0], count);
}

static void _write_read_chain(_written_t *written, uint32_t count)
{
    _put_link(written, LINKS[1], count);
}

// The least depth past which a chain of needs, each a check nested in the one before, meets E9925 whatever its link:
// the chains here are longer, and compile as the same types written out do.
// A check run on a stack of its own, for what it takes of it.
struct _stack_run_t
{
    test::context_t *context;
    const _written_t *written;
    compiled_program_t compiled;
};

static void _check_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    compile_program(run->context->allocator, run->context->allocator, run->written->files.data, run->written->files.count, "main", &run->compiled);
}

// `depth` generics, each a struct of an array of the next's instance at its own argument, and a body that makes the
// first's: asked for once the records are laid out, each instance's fields ask for the next.
static void _write_body_chain(_written_t *written, uint32_t depth)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t level = 0; level < depth; level++)
    {
        _put(written, "g");
        _put_number(written, level);
        _put(written, "[T] :: struct { held []g");
        _put_number(written, level + 1);
        _put(written, "[T] }\n\n");
    }
    _put(written, "g");
    _put_number(written, depth);
    _put(written, "[T] :: struct { held T }\n\nmain :: function() int {\n    made := g0[int]{}\n    return made.held.length()\n}\n");
    _end_part(written);
}

// What checking a chain of `depth` takes of the stack; 0 when it did not compile, or no stack could be had.
static size_t _chain_stack(test::context_t *context, uint32_t depth)
{
    _written_t written = _written(context->allocator);
    _write_body_chain(&written, depth);
    size_t used = 0;
    if (_files(&written))
    {
        _stack_run_t run = {.context = context, .written = &written, .compiled = {}};
        used = test::stack_used(_check_on_its_own_stack, &run, 16u << 20);
        used = run.compiled.checked && _instances_compiled(&run.compiled, depth) ? used : 0;
        destroy_program(&run.compiled);
    }
    _destroy(&written);
    return used;
}

void a_chain_of_instances_takes_no_more_stack(test::context_t *context)
{
    // AQ472: an instance its asker's fields need is made on the drain's list and never inside its asker's making, so a
    // chain of 60 takes the stack of one of 4. Nested, each link took 5,664 bytes on debug.
    size_t few = _chain_stack(context, 4);
    size_t many = _chain_stack(context, 60);
    printf("a chain of 4 instances takes %zu bytes of stack, one of 60 %zu\n", few, many);
    PYCO_SCRIPT_CHECK(context, few > 0 && many > 0 && many <= few + 1024);
}

void chains_through_instances_compile(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LINKS); index++)
    {
        _written_t written = _written(context->allocator);
        _put_link(&written, LINKS[index], 60);
        compiled_program_t compiled = {};
        bool kept = _files(&written);
        PYCO_SCRIPT_CHECK(context, kept);
        if (!kept)
        {
            _destroy(&written);
            continue;
        }
        compile_program(context->allocator, context->allocator, written.files.data, written.files.count, "main", &compiled);
        bool right = compiled.checked && _instances_compiled(&compiled, 60);
        if (!right)
        {
            printf("a chain of 60: %s\n", LINKS[index].name);
        }
        PYCO_SCRIPT_CHECK(context, right);
        destroy_program(&compiled);
        _destroy(&written);
    }
}

void instance_defaults_scale_linearly(test::context_t *context)
{
    // AQ540: each member of an instance is a node of the module's walk, visited once whoever needs it, and the sweep at
    // the walk's end passes over each instance once.
    _scales_linearly(context, "instances' defaults", _phase_t::check, _write_instance_defaults, _instances_compiled, 8192);
    _scales_linearly(context, "nested instances' defaults", _phase_t::check, _write_nested_instance_defaults, _instances_compiled, 256);
    // A node that names an instance is gathered twice, never once a link of the chain it stands in.
    _scales_linearly(context, "a chain of instances' defaults, held apart", _phase_t::check, _write_held_chain, _instances_compiled, 4096);
    _scales_linearly(context, "a chain of instances' defaults, read through", _phase_t::check, _write_read_chain, _instances_compiled, 4096);
}

// `count` chains of instances 63 deep, E9923's edge but one: `step0` to `step61` each asking the next at `[]T`,
// `step62` the last, each chain begun by main at a struct of its own.
static void _write_instance_chains(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t step = 0; step < 62; step++)
    {
        _put(written, "step");
        _put_number(written, step);
        _put(written, " :: function[T](value T) int {\n    return step");
        _put_number(written, step + 1);
        _put(written, "([value])\n}\n\n");
    }
    _put(written, "step62 :: function[T](value T) int {\n    return [value].length()\n}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "s");
        _put_number(written, index);
        _put(written, " :: struct { x int }\n\n");
    }
    _put(written, "main :: function() int {\n    total := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    total += step0(s");
        _put_number(written, index);
        _put(written, " {})\n");
    }
    _put(written, "    return total\n}\n");
    _end_part(written);
}

void instance_chains_scale_linearly(test::context_t *context)
{
    // R12: 2,048 chains each 63 instances deep, 129,024 instances whose types nest 62 arrays deep: an instance's depth
    // is its asker's and one, never found by walking the chain, and E9924's charge is once an instance.
    _scales_linearly(context, "instance chains", _phase_t::check, _write_instance_chains, _instances_compiled, 2048);
}

// ---- the compile-time program that grows (plans/006-abstraction 04 R3 (b), R19) ------------------------------------

// `count` constants, each a call of its own function over its own struct: each run adds its function, its struct and
// its made function, and nothing of the runs before it is declared, built, generated or verified again.
static void _write_own_runs(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "s");
        _put_number(written, index);
        _put(written, " :: struct { x int, y int }\n\nf");
        _put_number(written, index);
        _put(written, " :: function(v s");
        _put_number(written, index);
        _put(written, ") int {\n    return v.x * 3 + v.y\n}\n\nC");
        _put_number(written, index);
        _put(written, " :: f");
        _put_number(written, index);
        _put(written, "(s");
        _put_number(written, index);
        _put(written, " { .x = ");
        _put_number(written, index);
        _put(written, ", .y = 1 })\n\n");
    }
    _put(written, "main :: function() int {\n    return C0\n}\n");
    _end_part(written);
}

// `count` constants, each a call of one function: the function built, generated and verified once, each run adding its
// made function alone.
static void _write_shared_runs(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "twice :: function(v int) int {\n    return v * 2\n}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "C");
        _put_number(written, index);
        _put(written, " :: twice(");
        _put_number(written, index);
        _put(written, ")\n\n");
    }
    _put(written, "main :: function() int {\n    return C0\n}\n");
    _end_part(written);
}

// `count` constants, each a call of one generic function at its own struct: each run adds its struct, the instance of
// the generic at it, with its table of checked nodes, and its made function. A run reads the instances' tables in
// place, so it costs nothing for the instances before it (a copy of every table at every run was quadratic).
static void _write_instance_runs(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "measure :: function[T](value T) int {\n    return [value].length()\n}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "s");
        _put_number(written, index);
        _put(written, " :: struct { x int }\n\nC");
        _put_number(written, index);
        _put(written, " :: measure(s");
        _put_number(written, index);
        _put(written, " { .x = ");
        _put_number(written, index);
        _put(written, " })\n\n");
    }
    _put(written, "main :: function() int {\n    return C0\n}\n");
    _end_part(written);
}

// `count` structs, each with a length its own function gives, and `count` records after them, all reached by each of
// those functions' runs through `all`'s fields and each from the one before it (AQ548): the first run types and builds
// every record, and no later one goes through them again.
static void _write_reaching_lengths(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "g");
        _put_number(written, index);
        _put(written, " :: struct { cells [size");
        _put_number(written, index);
        _put(written, "()]int }\n\nsize");
        _put_number(written, index);
        _put(written, " :: function() int {\n    return []all{}.length() + 3\n}\n\n");
    }
    _put(written, "all :: struct {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    f");
        _put_number(written, index);
        _put(written, " []r");
        _put_number(written, index);
        _put(written, ",\n");
    }
    _put(written, "}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "r");
        _put_number(written, index);
        _put(written, " :: struct { n int, next []r");
        _put_number(written, index + 1);
        _put(written, " }\n\n");
    }
    _put(written, "r");
    _put_number(written, count);
    _put(written, " :: struct { n int }\n\nmain :: function() int {\n    return g0{}.cells.length()\n}\n");
    _end_part(written);
}

// Compiled, its compile-time program holding each function once, `per` functions a constant (its own and its made
// function, or its made function alone and the one shared), its block grown in place but for its layouts anew, which
// are geometric: at most a few for each doubling.
static bool _runs_grown(const compiled_program_t *compiled, uint32_t count, uint32_t per, uint32_t shared)
{
    uint32_t doublings = 0;
    for (uint32_t size = count; size > 0; size /= 2)
    {
        doublings++;
    }
    bool right = compiled->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiled->diagnostics) && _grown_counts.functions == per * count + shared &&
                 _grown_counts.laid_out + _grown_counts.extended == count && _grown_counts.laid_out <= 4 * doublings + 4;
    if (!right)
    {
        printf("%u constants' runs end %u with %u diagnostics: %u functions, %u layouts anew and %u growths in place\n", count, static_cast<uint32_t>(compiled->model.status), diagnostics::count(&compiled->diagnostics), _grown_counts.functions,
               _grown_counts.laid_out, _grown_counts.extended);
    }
    return right;
}

static bool _own_runs_grown(const compiled_program_t *compiled, uint32_t count)
{
    return _runs_grown(compiled, count, 2, 0);
}

static bool _shared_runs_grown(const compiled_program_t *compiled, uint32_t count)
{
    return _runs_grown(compiled, count, 1, 1);
}

static bool _instance_runs_grown(const compiled_program_t *compiled, uint32_t count)
{
    return _runs_grown(compiled, count, 2, 0);
}

// A chain of `count` bodies phase 13 opens at the walk's root, each calling the next, the last one's own constant
// running the first (R20's condition): the constant's need follows every edge of the checked bodies it reaches, once
// a body, to the last one on the stack, so the chain is one cycle, E0210 at its first member with a label on each
// other definition.
static void _write_root_chain(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index + 1 < count; index++)
    {
        _put(written, "b");
        _put_number(written, index);
        _put(written, " :: function() int {\n    return b");
        _put_number(written, index + 1);
        _put(written, "()\n}\n\n");
    }
    _put(written, "b");
    _put_number(written, count - 1);
    _put(written, " :: function() int {\n    K :: b0()\n    return K\n}\n\nmain :: function() int {\n    return b0()\n}\n");
    _end_part(written);
}

static bool _root_chain_cycle(const compiled_program_t *compiled, uint32_t count)
{
    bool right = _ends(compiled, semantic::status_t::failed, 1) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e0210 && diagnostics::diagnostic(&compiled->diagnostics, 0).labels.count == count;
    if (!right)
    {
        printf("a chain of %u root bodies ends %u with %u diagnostics\n", count, static_cast<uint32_t>(compiled->model.status), diagnostics::count(&compiled->diagnostics));
    }
    return right;
}

void constant_runs_scale_linearly(test::context_t *context)
{
    // R3 (b), R19: 4,096 constants, each run over its own function and struct, then over one function shared, then
    // over an instance of one generic at its own struct, its table read in place (the lend's copy was quadratic): the
    // checker's part of a run (its closure from what is new, its reach of the new nodes and types), the IR's growth,
    // codegen's and the block's (written into its room, `verify_more`) each cost what a run adds, so the whole is
    // linear; the shared function is built once, every block's layout anew geometric.
    _measured_t own = {.phase = _phase_t::check, .write = _write_own_runs, .ends_right = _own_runs_grown, .count = 4096, .right = false, .grown = true, .open = false};
    const char *own_name = "constants' runs, each over its own function";
    if (test::grows_linearly(context, &own_name, 1, _measure, &own, own.count))
    {
        PYCO_SCRIPT_CHECK(context, own.right);
    }
    _measured_t shared = {.phase = _phase_t::check, .write = _write_shared_runs, .ends_right = _shared_runs_grown, .count = 4096, .right = false, .grown = true, .open = false};
    const char *shared_name = "constants' runs of one function";
    if (test::grows_linearly(context, &shared_name, 1, _measure, &shared, shared.count))
    {
        PYCO_SCRIPT_CHECK(context, shared.right);
    }
    _measured_t instances = {.phase = _phase_t::check, .write = _write_instance_runs, .ends_right = _instance_runs_grown, .count = 4096, .right = false, .grown = true, .open = false};
    const char *instances_name = "constants' runs, each over an instance of its own";
    if (test::grows_linearly(context, &instances_name, 1, _measure, &instances, instances.count))
    {
        PYCO_SCRIPT_CHECK(context, instances.right);
    }
    // AQ548: 4,096 lengths, each one's run reaching the same 4,097 records that stand after them all.
    _measured_t reaching = {.phase = _phase_t::check, .write = _write_reaching_lengths, .ends_right = _own_runs_grown, .count = 4096, .right = false, .grown = true, .open = false};
    const char *reaching_name = "lengths' runs, each reaching every record";
    if (test::grows_linearly(context, &reaching_name, 1, _measure, &reaching, reaching.count))
    {
        PYCO_SCRIPT_CHECK(context, reaching.right);
    }
    // R20: 4,096 root bodies in a chain, the last one's constant running the first, one cycle walked once a body.
    _measured_t chain = {.phase = _phase_t::check, .write = _write_root_chain, .ends_right = _root_chain_cycle, .count = 4096, .right = false, .grown = false, .open = false};
    const char *chain_name = "a chain of root bodies, the last one's constant running the first";
    if (test::grows_linearly(context, &chain_name, 1, _measure, &chain, chain.count))
    {
        PYCO_SCRIPT_CHECK(context, chain.right);
    }
}

// ---- the layouts asked for before the records are laid out (006/05-1) ----------------------------------------------

// `count` structs, each with an optional of one more and a length that asks for `all`'s layout, a struct of `count`
// fields: each written `?item` is owed to the end of containment, and each length depends on `all`'s layout by one
// edge, never on each field of it again.
static void _write_layouts_asked(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "g");
        _put_number(written, index);
        _put(written, " :: struct { held ?item, cells [(if ?all{} == none then 2 else 3)]int }\n\n");
    }
    _put(written, "all :: struct {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    f");
        _put_number(written, index);
        _put(written, " r");
        _put_number(written, index);
        _put(written, ",\n");
    }
    _put(written, "}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "r");
        _put_number(written, index);
        _put(written, " :: struct { n int }\n\n");
    }
    _put(written, "item :: struct { n int }\n\nmain :: function() int {\n    return g0{}.cells.length()\n}\n");
    _end_part(written);
}

// Compiled, its structs' unused names its only reports (W0203).
static bool _compiles_but_for_warnings(const compiled_program_t *compiled, uint32_t count)
{
    bool right = compiled->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiled->diagnostics);
    if (!right)
    {
        printf("at %u the program ends %u with %u diagnostics\n", count, static_cast<uint32_t>(compiled->model.status), diagnostics::count(&compiled->diagnostics));
    }
    return right;
}

// `count` structs, each with an instance of its own past 2^31 bytes, whose argument is past it too: the instance is
// what is reported, and the argument, written inside it, is looked for among all of them.
static void _write_limits_passed(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "box[T] :: struct { n int, held T }\n\nwide :: struct { cells [1048576]int }\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "g");
        _put_number(written, index);
        _put(written, " :: struct { held box[[");
        _put_number(written, 1024 + index);
        _put(written, "]wide] }\n\n");
    }
    _put(written, "main :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static bool _limits_passed_end_right(const compiled_program_t *compiled, uint32_t count)
{
    bool right = compiled->model.status == semantic::status_t::failed && diagnostics::count(&compiled->diagnostics) == (count < FULL ? count : FULL) && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e9915;
    if (!right)
    {
        printf("%u instances past a limit end %u with %u diagnostics\n", count, static_cast<uint32_t>(compiled->model.status), diagnostics::count(&compiled->diagnostics));
    }
    return right;
}

void layouts_asked_for_scale_linearly(test::context_t *context)
{
    // 8,192 lengths that ask for the layout of one struct of 8,192 records, beside as many written optionals; then
    // 8,192 instances past a limit, each with a type inside it that is past it too.
    _scales_linearly(context, "layouts asked for by lengths", _phase_t::check, _write_layouts_asked, _compiles_but_for_warnings, 8192);
    _scales_linearly(context, "instances past a limit", _phase_t::check, _write_limits_passed, _limits_passed_end_right, 8192);
}

// ---- a type's parts, each opened once however many places share it (006/05-1) --------------------------------------

// The steps of a chain of types whose each step holds the one before it twice: a walk that opens a part at each place
// that holds it opens 4 * `count` of them a chain, so `count` / 16 chains take the square of the text's work.
static uint32_t _chain_steps(uint32_t count)
{
    uint32_t steps = 2;
    for (uint32_t left = count; left > 1; left /= 2)
    {
        steps++;
    }
    return steps;
}

static void _put_step(_written_t *written, const char *letter, uint32_t chain, uint32_t step)
{
    _put(written, letter);
    _put_number(written, chain);
    _put(written, "_");
    _put_number(written, step);
}

// What a step holds twice: the one before it, or for the first an `int`.
static void _put_step_before(_written_t *written, const char *letter, uint32_t chain, uint32_t step)
{
    if (step == 0)
    {
        _put(written, "int");
        return;
    }
    _put_step(written, letter, chain, step - 1);
}

// A struct with a field of the chain's last step, and a constant of it: what the field holds is found, laid out and
// given its default.
static void _write_shared_results(_written_t *written, uint32_t count)
{
    uint32_t steps = _chain_steps(count);
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "wrong :: struct { n int }\n\n");
    for (uint32_t chain = 0; chain < count / 16; chain++)
    {
        _put(written, "s");
        _put_number(written, chain);
        _put(written, " :: struct { n int }\n\n");
        _put_step(written, "r", chain, 0);
        _put(written, " :: s");
        _put_number(written, chain);
        _put(written, " or wrong\n");
        for (uint32_t step = 1; step <= steps; step++)
        {
            _put_step(written, "r", chain, step);
            _put(written, " :: ");
            _put_step(written, "r", chain, step - 1);
            _put(written, " or ");
            _put_step(written, "r", chain, step - 1);
            _put(written, "\n");
        }
        _put(written, "\nh");
        _put_number(written, chain);
        _put(written, " :: struct { held ");
        _put_step(written, "r", chain, steps);
        _put(written, " }\n\nHELD");
        _put_number(written, chain);
        _put(written, " :: h");
        _put_number(written, chain);
        _put(written, "{}\n\n");
    }
    _put(written, "main :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

// An exported constant whose type the results are, an array of the chain's last: its public face is searched for a name
// its module keeps, and there is none.
static void _write_shared_faces(_written_t *written, uint32_t count)
{
    uint32_t steps = _chain_steps(count);
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t chain = 0; chain < count / 16; chain++)
    {
        _put(written, "export s");
        _put_number(written, chain);
        _put(written, " :: struct { n int }\n\n");
        _put_step(written, "r", chain, 0);
        _put(written, " :: s");
        _put_number(written, chain);
        _put(written, " or s");
        _put_number(written, chain);
        _put(written, "\n");
        for (uint32_t step = 1; step <= steps; step++)
        {
            _put_step(written, "r", chain, step);
            _put(written, " :: ");
            _put_step(written, "r", chain, step - 1);
            _put(written, " or ");
            _put_step(written, "r", chain, step - 1);
            _put(written, "\n");
        }
        _put(written, "\nexport HELD");
        _put_number(written, chain);
        _put(written, " :: []");
        _put_step(written, "r", chain, steps);
        _put(written, "{}\n\n");
    }
    _put(written, "export main :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

// Structs and enums that hold the one before twice, the last of each given its default: each one's is asked for, and
// made, once, and so is whether it has one, which a generic's `defaulted` asks of the last (SHP5).
static void _write_shared_defaults(_written_t *written, uint32_t count)
{
    uint32_t steps = _chain_steps(count);
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t chain = 0; chain < count / 16; chain++)
    {
        for (uint32_t step = 0; step <= steps; step++)
        {
            _put_step(written, "s", chain, step);
            _put(written, " :: struct { a ");
            _put_step_before(written, "s", chain, step);
            _put(written, ", b ");
            _put_step_before(written, "s", chain, step);
            _put(written, " }\n");
            _put_step(written, "e", chain, step);
            _put(written, " :: enum { one(a ");
            _put_step_before(written, "e", chain, step);
            _put(written, ", b ");
            _put_step_before(written, "e", chain, step);
            _put(written, "), two }\n");
        }
        _put(written, "\nSTRUCT");
        _put_number(written, chain);
        _put(written, " :: ");
        _put_step(written, "s", chain, steps);
        _put(written, "{}\n\nENUM");
        _put_number(written, chain);
        _put(written, " :: ");
        _put_step(written, "e", chain, steps);
        _put(written, "{}\n\n");
    }
    _put(written, "given :: function[T: defaulted]() int {\n    return 1\n}\n\nmain :: function() int {\n    y := 0\n");
    for (uint32_t chain = 0; chain < count / 16; chain++)
    {
        for (uint32_t kind = 0; kind < 2; kind++)
        {
            _put(written, "    y += given[");
            _put_step(written, kind == 0 ? "s" : "e", chain, steps);
            _put(written, "]()\n");
        }
    }
    _put(written, "    return y\n}\n");
    _end_part(written);
}

// A struct of `count` structs, its default asked for: whether one of them has none is asked of each.
static void _write_fields_with_defaults(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "all :: struct {\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    f");
        _put_number(written, index);
        _put(written, " g");
        _put_number(written, index);
        _put(written, ",\n");
    }
    _put(written, "}\n\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "g");
        _put_number(written, index);
        _put(written, " :: struct { n int }\n\n");
    }
    _put(written, "HELD :: all{}\n\nmain :: function() int {\n    return HELD.f0.n\n}\n");
    _end_part(written);
}

// `count` aliases, each an optional of the one before, asked for by a body a length reaches: the first past 64 levels
// is E9918, and none after it is any deeper.
static void _write_nested_aliases(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    held := a");
    _put_number(written, count);
    _put(written, "{}\n    return if held == none then 2 else 3\n}\n\na0 :: ?int\n\n");
    for (uint32_t index = 1; index <= count; index++)
    {
        _put(written, "a");
        _put_number(written, index);
        _put(written, " :: ?a");
        _put_number(written, index - 1);
        _put(written, "\n\n");
    }
    _put(written, "main :: function() int {\n    return 0\n}\n");
    _end_part(written);
}

static bool _one_too_deep(const compiled_program_t *compiled, uint32_t count)
{
    bool right = compiled->model.status == semantic::status_t::failed && diagnostics::count(&compiled->diagnostics) == 1 && diagnostics::diagnostic(&compiled->diagnostics, 0).code == code_t::e9918;
    if (!right)
    {
        printf("%u nested aliases end %u with %u diagnostics\n", count, static_cast<uint32_t>(compiled->model.status), diagnostics::count(&compiled->diagnostics));
    }
    return right;
}

// `count / 16` texts of a result held twice a step: each is as long as a type's may be, however many the steps (AQ562).
static void _write_shared_names(_written_t *written, uint32_t count)
{
    uint32_t steps = _chain_steps(count);
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "wrong :: struct { n int }\n\n");
    for (uint32_t chain = 0; chain < count / 16; chain++)
    {
        _put_step(written, "r", chain, 0);
        _put(written, " :: int or wrong\n");
        for (uint32_t step = 1; step <= steps; step++)
        {
            _put_step(written, "r", chain, step);
            _put(written, " :: []");
            _put_step(written, "r", chain, step - 1);
            _put(written, " or []");
            _put_step(written, "r", chain, step - 1);
            _put(written, "\n");
        }
        _put(written, "\nHELD");
        _put_number(written, chain);
        _put(written, " :: \"{[]");
        _put_step(written, "r", chain, steps);
        _put(written, "{}}\"\n\n");
    }
    _put(written, "main :: function() int {\n    return HELD0.length()\n}\n");
    _end_part(written);
}

// ---- reports as long as the source (AQ595) --------------------------------------------------------------------------

// A distinct type whose name is `count` bytes long, and a line of `y = x + z` for each eighth byte, whose report holds
// the name twice.
static void _write_long_name(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    for (uint32_t use = 0; use < 2; use++)
    {
        _put(written, use == 0 ? "" : " :: distinct int\n\nmain :: function() int {\n    x := ");
        for (uint32_t index = 0; index < count; index++)
        {
            _put(written, "t");
        }
    }
    _put(written, "(2)\n    z := 2.5\n    y := x\n");
    for (uint32_t index = 0; index < count / 8; index++)
    {
        _put(written, "    y = x + z\n");
    }
    _put(written, "    return 0\n}\n");
    _end_part(written);
}

// An enum of `count` cases and as many matches on it with one arm, each of whose E0704 names every other case.
static void _write_uncovered_matches(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "mode :: enum { first");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, ", c");
        _put_number(written, index);
    }
    _put(written, " }\n\nmain :: function() int {\n    m := mode.first\n    y := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    match m { .first => y = 1 }\n");
    }
    _put(written, "    return y\n}\n");
    _end_part(written);
}

// An interface of 250 members and `count` arguments of a struct that has none, each of whose E1301 names them all.
static void _write_unmet_members(_written_t *written, uint32_t count)
{
    _put(written, "main.pyco");
    _end_part(written);
    _put(written, "shape :: interface {\n");
    for (uint32_t index = 0; index < 250; index++)
    {
        _put(written, "    member");
        _put_number(written, index);
        _put(written, " :: function(first int, second float, third string) int,\n");
    }
    _put(written, "}\n\nrow :: struct { n int }\n\ntake :: function(&held shape) int {\n    return held.member0(1, 2.0, \"\")\n}\n\nmain :: function() int {\n    r := row{}\n    y := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _put(written, "    y += take(r)\n");
    }
    _put(written, "    return y\n}\n");
    _end_part(written);
}

// The list is closed by its text, long before its count, its last report by position E9905.
static bool _closed_by_its_text(const compiled_program_t *compiled, uint32_t count)
{
    PYCO_SCRIPT_UNUSED(count); // the whole size and each past the limit end alike
    uint32_t reports = diagnostics::count(&compiled->diagnostics);
    return compiled->model.status == semantic::status_t::failed && reports > 1 && reports < FULL && diagnostics::diagnostic(&compiled->diagnostics, reports - 1).code == code_t::e9905;
}

void long_reports_scale_linearly(test::context_t *context)
{
    // A report may hold a text as long as the source, and a source as many reports as lines, so the reports of a
    // program grow with its square unless their text is bounded and the check ends once it is passed.
    _scales_linearly(context, "a long name's reports", _phase_t::check, _write_long_name, _closed_by_its_text, 256000);
    _scales_linearly(context, "matches that miss every case", _phase_t::check, _write_uncovered_matches, _closed_by_its_text, 16000);
    _scales_linearly(context, "arguments that miss every member", _phase_t::check, _write_unmet_members, _closed_by_its_text, 80000);
}

void shared_parts_scale_linearly(test::context_t *context)
{
    _scales_linearly(context, "results held twice a step", _phase_t::check, _write_shared_results, _compiles_but_for_warnings, 8192);
    _scales_linearly(context, "a public face's parts held twice a step", _phase_t::check, _write_shared_faces, _compiles_but_for_warnings, 32768);
    _scales_linearly(context, "defaults held twice a step", _phase_t::check, _write_shared_defaults, _compiles_but_for_warnings, 8192);
    _scales_linearly(context, "aliases of optionals past the depth", _phase_t::check, _write_nested_aliases, _one_too_deep, 100000);
    _scales_linearly(context, "fields that each have a default", _phase_t::check, _write_fields_with_defaults, _compiles_but_for_warnings, 32768);
    _scales_linearly(context, "names held twice a step", _phase_t::check, _write_shared_names, _compiles_but_for_warnings, 8192);
}
