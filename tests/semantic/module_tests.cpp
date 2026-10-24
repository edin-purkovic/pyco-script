// tests/semantic/module_tests.cpp - programs of several modules (pyco/src/semantic/resolver.cpp and the checker's
// imports, plans/003 04 R6, K1, K5), listed in run_tests.cpp's table: the standard resolver over a source in memory,
// 17's rules for paths and the import graph, file scopes, exports and qualified names, the modules M3 does not have,
// and the required entry point, each diagnostic at its place, held to docs/language 17 and 20 and to the rulings of 04.

#include "cases.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco;
using code_t = diagnostics::code_t;

struct _file_t
{
    const char *path;
    const char *text;
};

// A source over files in memory, listed in the order given, which need not be path order: the resolver sorts.
struct _memory_t
{
    const _file_t *files;
    uint32_t count;
    const char *host; // a module the host declares besides `test`, or none
};

static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    const _memory_t *memory = static_cast<const _memory_t *>(user_data);
    for (uint32_t index = 0; index < memory->count; index++)
    {
        core::string_view_t path = core::text(memory->files[index].path);
        uint32_t start = 0;
        if (directory.length > 0)
        {
            if (!core::starts_with(path, directory) || path.length <= directory.length || path.data[directory.length] != '/')
            {
                continue;
            }
            start = directory.length + 1;
        }
        uint32_t slash = 0;
        bool direct = !core::find(core::slice(path, start, path.length), core::text("/"), &slash);
        if (direct && core::ends_with(path, core::text(".pyco")) && !core::push(paths, path))
        {
            return false;
        }
    }
    return true;
}

static bool _read(void *user_data, core::string_view_t path, core::string_view_t *text)
{
    const _memory_t *memory = static_cast<const _memory_t *>(user_data);
    for (uint32_t index = 0; index < memory->count; index++)
    {
        if (core::equal(path, core::text(memory->files[index].path)))
        {
            *text = core::text(memory->files[index].text);
            return true;
        }
    }
    return false;
}

// The runner's test host declares one module, `test` (README "The runner's test host"), and a case may add one.
static bool _is_host_module(void *user_data, core::string_view_t path)
{
    const _memory_t *memory = static_cast<const _memory_t *>(user_data);
    return core::equal(path, core::text("test")) || (memory->host && core::equal(path, core::text(memory->host)));
}

// A program resolved from `main.pyco` and checked, with everything it needs.
struct _compiled_t
{
    _memory_t memory;
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t diagnostics;
    semantic::program_t program;
    semantic::model_t model;
    bool resolved;
    bool checked;
};

static void _compile_hosted(const allocator_t *allocator, const allocator_t *checker_allocator, const _file_t *files, uint32_t count, const char *entry, const char *host, _compiled_t *compiled)
{
    *compiled = {
        .memory = {.files = files, .count = count, .host = host},
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator},
        .program = {.allocator = checker_allocator},
        .model = {.allocator = checker_allocator},
        .resolved = false,
        .checked = false,
    };
    semantic::resolver_source_t source = {.user_data = &compiled->memory, .list = _list, .read = _read, .is_host_module = _is_host_module};
    compiled->resolved = semantic::resolve(source, core::text("main.pyco"), &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->program);
    semantic::check_options_t options = {.required_entry = entry ? core::text(entry) : core::string_view_t{}};
    compiled->checked = compiled->resolved && semantic::check(&compiled->program, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->model, options) &&
                        diagnostics::finish(&compiled->diagnostics, &compiled->registry);
}

static void _compile(const allocator_t *allocator, const allocator_t *checker_allocator, const _file_t *files, uint32_t count, const char *entry, _compiled_t *compiled)
{
    _compile_hosted(allocator, checker_allocator, files, count, entry, nullptr, compiled);
}

static void _destroy(_compiled_t *compiled)
{
    semantic::destroy(&compiled->model);
    semantic::destroy(&compiled->program);
    diagnostics::destroy(&compiled->diagnostics);
    core::destroy(&compiled->interner);
    source::destroy(&compiled->registry);
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

static bool _place(core::string_builder_t *out, const source::registry_t *registry, source::range_t range)
{
    source::position_t position = source::position(registry, range.start);
    return core::append(out, source::file(registry, position.file).path) && core::append_byte(out, ':') && core::append_unsigned(out, position.line) && core::append(out, core::text(" `")) &&
           core::append(out, source::text(registry, range)) && core::append_byte(out, '`');
}

// Each diagnostic as `E1711 first.pyco:1 \`second\``, in the final order, with its labels and notes below it.
static bool _listing(const _compiled_t *compiled, core::string_builder_t *out)
{
    bool written = true;
    for (uint32_t index = 0; index < diagnostics::count(&compiled->diagnostics) && written; index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled->diagnostics, index);
        written = core::append(out, diagnostics::code_text(shown.code)) && core::append_byte(out, ' ') && _place(out, &compiled->registry, shown.range) && core::append_byte(out, '\n');
        for (uint32_t label = 0; label < shown.labels.count && written; label++)
        {
            written = core::append(out, core::text("  label ")) && _place(out, &compiled->registry, shown.labels.data[label].range) && core::append_byte(out, ' ') && core::append(out, shown.labels.data[label].message) &&
                      core::append_byte(out, '\n');
        }
        for (uint32_t note = 0; note < shown.notes.count && written; note++)
        {
            written = core::append(out, core::text("  note ")) && core::append(out, shown.notes.data[note]) && core::append_byte(out, '\n');
        }
    }
    return written;
}

static bool _lists(test::context_t *context, const _compiled_t *compiled, const char *expected, const char *name)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = compiled->checked && _listing(compiled, &out) && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the diagnostics of `%s` are:\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// The program's modules as `main: main.pyco | gfx: gfx/mesh.pyco gfx/scale.pyco`.
static bool _modules_are(test::context_t *context, const _compiled_t *compiled, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = true;
    for (uint32_t module = 0; module < compiled->program.modules.count && written; module++)
    {
        const semantic::module_t &described = core::at(&compiled->program.modules, module);
        written = (module == 0 || core::append(&out, core::text(" | "))) && core::append(&out, described.path) && core::append_byte(&out, ':');
        for (uint32_t file = described.first_file; file < described.first_file + described.file_count && written; file++)
        {
            const syntax::tree_t *tree = core::at(&compiled->program.files, file);
            written = core::append_byte(&out, ' ') && core::append(&out, source::file(&compiled->registry, tree->file).path);
        }
    }
    bool same = written && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the modules are: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// Whether every file's module in the registry is its module's index in the program (semantic.h), which diagnostics'
// rules about a module go by.
static bool _registry_agrees(const _compiled_t *compiled)
{
    bool agrees = true;
    for (uint32_t module = 0; module < compiled->program.modules.count; module++)
    {
        const semantic::module_t &described = core::at(&compiled->program.modules, module);
        for (uint32_t file = described.first_file; file < described.first_file + described.file_count; file++)
        {
            agrees = agrees && source::file(&compiled->registry, core::at(&compiled->program.files, file)->file).module == module;
        }
    }
    return agrees;
}

// The value of the first constant declared as `name`, as the dump writes it.
static bool _value_is(test::context_t *context, const _compiled_t *compiled, const char *name, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = false;
    for (uint32_t index = compiled->model.first_declared; index < compiled->model.symbols.count && !written; index++)
    {
        const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, {index});
        if (row.kind == semantic::symbol_kind_t::constant && _is(core::text_of(&compiled->interner, row.name), name))
        {
            written = row.value._value != 0 && semantic::append_constant(&out, &compiled->model, row.value);
        }
    }
    bool same = written && _is(core::view(&out), expected);
    if (!same)
    {
        printf("`%s` is: %.*s\n", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// A program and what it reports, for the tables below.
struct _program_t
{
    const char *name;
    _file_t files[5];
    uint32_t count;
    const char *listing;
};

static void _run(test::context_t *context, const _program_t *programs, uint32_t count, const char *entry, const char *file, int32_t line)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        const _program_t &program = programs[index];
        _compiled_t compiled = {};
        _compile(context->allocator, context->allocator, program.files, program.count, entry, &compiled);
        if (!_lists(context, &compiled, program.listing, program.name))
        {
            test::fail_at(context, file, line, program.name);
        }
        _destroy(&compiled);
        rows++;
    }
    PYCO_CHECK_EQUAL(context, rows, count);
}

void resolver_finds_modules_by_17s_rules(test::context_t *context)
{
    // `a.b` is `a/b.pyco`, or every `.pyco` file directly in `a/b/`. The modules are the root first and the rest in
    // path order, whatever order the source lists files in and the imports name them; a module's files in path order.
    const _file_t files[] = {
        {"physics/queries.pyco", "export COUNT :: 7\n"},
        {"main.pyco", "import physics.queries\nimport gfx\n\nX :: queries.COUNT + gfx.SCALE\n"},
        {"gfx/texture.pyco", "TEXTURE :: 10\n"},
        {"gfx/scale.pyco", "export SCALE :: TEXTURE * 2\n"},
        {"gfx/deeper/unread.pyco", "UNREAD :: 1\n"},
    };
    _compiled_t compiled = {};
    _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    PYCO_CHECK(context, _lists(context, &compiled, "", "the modules"));
    PYCO_CHECK(context, _modules_are(context, &compiled, "main: main.pyco | gfx: gfx/scale.pyco gfx/texture.pyco | physics.queries: physics/queries.pyco"));
    // The files are read in the walk's order, imports in source order and a directory's files sorted, so the registry's
    // order does not depend on the source's (V13).
    const char *const read[] = {"main.pyco", "physics/queries.pyco", "gfx/scale.pyco", "gfx/texture.pyco"};
    PYCO_REQUIRE(context, source::file_count(&compiled.registry) == PYCO_COUNT_OF(read));
    for (uint32_t file = 0; file < PYCO_COUNT_OF(read); file++)
    {
        PYCO_CHECK(context, _is(source::file(&compiled.registry, file).path, read[file]));
    }
    PYCO_CHECK_EQUAL(context, compiled.program.imports.count, 2u);
    PYCO_CHECK(context, core::at(&compiled.program.imports, 0).kind == semantic::import_kind_t::module && core::at(&compiled.program.imports, 0).module == 2);
    PYCO_CHECK(context, core::at(&compiled.program.imports, 1).kind == semantic::import_kind_t::module && core::at(&compiled.program.imports, 1).module == 1);
    // A constant reaches across modules, private names of a module resolving in its own scope: 7 + 10 * 2.
    PYCO_CHECK(context, compiled.model.status == semantic::status_t::compiled);
    PYCO_CHECK(context, _value_is(context, &compiled, "X", "27"));
    PYCO_CHECK(context, _registry_agrees(&compiled));
    _destroy(&compiled);
}

void files_are_registered_in_their_program_modules(test::context_t *context)
{
    // A directory module takes a file a file module queued, whether the file was read before (gfx/texture.pyco, read
    // for main.pyco's `import gfx.texture` before other.pyco's `import gfx`) or not yet (17's own order). Either way
    // the registry gives each file the module the program puts it in, so "a module that has an error reports no
    // warnings" goes by the program's modules.
    const char *const orders[] = {"import gfx.texture\nimport other\n", "import other\nimport gfx.texture\n"};
    for (uint32_t order = 0; order < PYCO_COUNT_OF(orders); order++)
    {
        const _file_t files[] = {{"main.pyco", orders[order]}, {"other.pyco", "import gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}, {"gfx/mesh.pyco", "Y :: 2\n"}};
        _compiled_t compiled = {};
        _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
        PYCO_REQUIRE(context, compiled.checked);
        PYCO_CHECK(context, _modules_are(context, &compiled, "main: main.pyco | gfx: gfx/mesh.pyco gfx/texture.pyco | other: other.pyco"));
        PYCO_CHECK(context, _registry_agrees(&compiled));
        // The registry is in read order: gfx/texture.pyco is read before the directory takes it, or after.
        const char *const read[2][4] = {{"main.pyco", "gfx/texture.pyco", "other.pyco", "gfx/mesh.pyco"}, {"main.pyco", "other.pyco", "gfx/texture.pyco", "gfx/mesh.pyco"}};
        PYCO_REQUIRE(context, source::file_count(&compiled.registry) == 4);
        for (uint32_t file = 0; file < 4; file++)
        {
            PYCO_CHECK(context, _is(source::file(&compiled.registry, file).path, read[order][file]));
        }
        _destroy(&compiled);
    }
}

void paths_that_name_nothing_are_reported(test::context_t *context)
{
    // E1702 for nothing, E1703 for both a file and a directory, E1704 for a file a directory module the program imports
    // holds, whichever import came first, and E1712 for a script module of a reserved or host path, or a host's module
    // of a reserved one: each at the import's path, once per import. A file nothing imports is never read, and a
    // path's names keep 02's case.
    const _program_t PROGRAMS[] = {
        {"nothing", {{"main.pyco", "import physics\n"}}, 1, "E1702 main.pyco:1 `physics`\n"},
        {"both", {{"main.pyco", "import shapes\n"}, {"shapes.pyco", "X :: 1\n"}, {"shapes/circle.pyco", "Y :: 2\n"}}, 3, "E1703 main.pyco:1 `shapes`\n"},
        {"directory first", {{"main.pyco", "import gfx\nimport gfx.texture\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 2, "E1704 main.pyco:2 `gfx.texture`\n"},
        {"file first", {{"main.pyco", "import gfx.texture\nimport gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 2, "E1704 main.pyco:1 `gfx.texture`\n"},
        {"directory later", {{"main.pyco", "import gfx.texture\nimport other\n"}, {"other.pyco", "import gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 3, "E1704 main.pyco:1 `gfx.texture`\n"},
        {"math", {{"main.pyco", "import math\n"}, {"math.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `math`\n"},
        {"strings", {{"main.pyco", "import strings\n"}, {"strings/text.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `strings`\n"},
        {"host", {{"main.pyco", "import test\n"}, {"test.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `test`\n"},
        {"twice", {{"main.pyco", "import physics\nimport other\n"}, {"other.pyco", "import physics\n"}}, 2, "E1702 main.pyco:1 `physics`\nE1702 other.pyco:1 `physics`\n"},
        {"unread", {{"main.pyco", "X :: 1\n"}, {"junk.pyco", "X :: (\n"}}, 2, ""},
        // A module path's names and an `as` name are snake_case (17, E0207).
        {"a path's case", {{"main.pyco", "import Shapes\n"}, {"Shapes.pyco", "X :: 1\n"}}, 2, "E0207 main.pyco:1 `Shapes`\n"},
        {"an alias's case", {{"main.pyco", "import shapes as Forms\n"}, {"shapes.pyco", "X :: 1\n"}}, 2, "E0207 main.pyco:1 `Forms`\n"},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
    // A host that declares `math` or `strings` has taken a path the language reserves (17 "The import graph").
    const _file_t math[] = {{"main.pyco", "import math\n\nX :: math.PI\n"}};
    const _file_t strings[] = {{"main.pyco", "import strings { length }\n"}};
    _compiled_t compiled = {};
    _compile_hosted(context->allocator, context->allocator, math, PYCO_COUNT_OF(math), nullptr, "math", &compiled);
    PYCO_CHECK(context, _lists(context, &compiled, "E1712 main.pyco:1 `math`\n", "a host's math") && compiled.model.status == semantic::status_t::failed);
    _destroy(&compiled);
    _compile_hosted(context->allocator, context->allocator, strings, PYCO_COUNT_OF(strings), nullptr, "strings", &compiled);
    PYCO_CHECK(context, _lists(context, &compiled, "E1712 main.pyco:1 `strings`\n", "a host's strings") && compiled.model.status == semantic::status_t::failed);
    _destroy(&compiled);
}

void import_cycles_are_one_report_per_component(test::context_t *context)
{
    // E1711 once per strongly connected component of the import graph: at the first import into it made by its first
    // module in path order, the root ordered by its own path, with a label on each other import within it.
    const _program_t PROGRAMS[] = {
        {"two", {{"main.pyco", "import first\n"}, {"first.pyco", "import second\n"}, {"second.pyco", "import first\n"}}, 3, "E1711 first.pyco:1 `second`\n  label second.pyco:1 `first` in the cycle\n"},
        {"itself", {{"main.pyco", "import shapes\n"}, {"shapes.pyco", "import shapes\n"}}, 2, "E1711 shapes.pyco:1 `shapes`\n"},
        {"the root", {{"main.pyco", "import alpha\n"}, {"alpha.pyco", "import main\n"}}, 2, "E1711 alpha.pyco:1 `main`\n  label main.pyco:1 `alpha` in the cycle\n"},
        {"two components",
         {{"main.pyco", "import a\nimport c\n"}, {"a.pyco", "import b\n"}, {"b.pyco", "import a\n"}, {"c.pyco", "import d\n"}, {"d.pyco", "import c\n"}},
         5,
         "E1711 a.pyco:1 `b`\n  label b.pyco:1 `a` in the cycle\nE1711 c.pyco:1 `d`\n  label d.pyco:1 `c` in the cycle\n"},
        {"two cycles in one component",
         {{"main.pyco", "import a\n"}, {"a.pyco", "import b\nimport c\n"}, {"b.pyco", "import a\n"}, {"c.pyco", "import a\n"}},
         4,
         "E1711 a.pyco:1 `b`\n  label a.pyco:2 `c` in the cycle\n  label b.pyco:1 `a` in the cycle\n  label c.pyco:1 `a` in the cycle\n"},
        {"layered", {{"main.pyco", "import a\nimport b\n"}, {"a.pyco", "import b\n"}, {"b.pyco", "X :: 1\n"}}, 3, ""},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void imports_follow_the_shadowing_ban(test::context_t *context)
{
    // A name an import binds is under D12 (17 "Imports"): against a module-level definition anywhere in the module, the
    // later of the two in path and source order reported and the other labelled; against another import of the file;
    // against the universe; and a parameter against the file's imports. A name reached through a module occupies
    // nothing.
    const _program_t PROGRAMS[] = {
        {"a later definition",
         {{"main.pyco", "import shapes { area }\n\narea :: function() int {\n    return 0\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}},
         2,
         "E0201 main.pyco:3 `area`\n  label main.pyco:1 `area` declared here first\n"},
        {"a definition in an earlier file",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "LIMIT :: 1\n"}, {"gfx/b.pyco", "import shapes { LIMIT }\n"}, {"shapes.pyco", "export LIMIT :: 2\n"}},
         4,
         "E0201 gfx/b.pyco:1 `LIMIT`\n  label gfx/a.pyco:1 `LIMIT` declared here first\n"},
        {"a definition in a later file",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "import shapes { LIMIT }\n"}, {"gfx/b.pyco", "LIMIT :: 1\n"}, {"shapes.pyco", "export LIMIT :: 2\n"}},
         4,
         "E0201 gfx/b.pyco:1 `LIMIT`\n  label gfx/a.pyco:1 `LIMIT` declared here first\n"},
        {"two imports",
         {{"main.pyco", "import shapes { SIDE }\nimport sizes { SIDE }\n"}, {"shapes.pyco", "export SIDE :: 1\n"}, {"sizes.pyco", "export SIDE :: 2\n"}},
         3,
         "E0201 main.pyco:2 `SIDE`\n  label main.pyco:1 `SIDE` declared here first\n"},
        {"a module's name", {{"main.pyco", "import shapes\n\nshapes :: function() {\n}\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, 2, "E0201 main.pyco:3 `shapes`\n  label main.pyco:1 `shapes` declared here first\n"},
        {"an alias",
         {{"main.pyco", "import shapes\nimport sizes as shapes\n"}, {"shapes.pyco", "export SIDE :: 1\n"}, {"sizes.pyco", "export SIDE :: 2\n"}},
         3,
         "E0201 main.pyco:2 `shapes`\n  label main.pyco:1 `shapes` declared here first\n"},
        {"the universe",
         {{"main.pyco", "import shapes { max }\n"}, {"shapes.pyco", "export max :: function() {\n}\n"}},
         2,
         "E0201 main.pyco:1 `max`\n  note it is a built-in name of the universe scope, which no declaration may reuse\nE0201 shapes.pyco:1 `max`\n  note it is a built-in name of the universe scope, which no declaration may reuse\n"},
        {"a parameter",
         {{"main.pyco", "import shapes { side }\n\nf :: function(side int) {\n}\n"}, {"shapes.pyco", "export side :: function() {\n}\n"}},
         2,
         "E0201 main.pyco:3 `side`\n  label main.pyco:1 `side` declared here first\n"},
        {"reached through", {{"main.pyco", "import shapes\n\nSIDE :: shapes.SIDE\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, 2, ""},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void exports_are_checked_where_they_are_reached(test::context_t *context)
{
    // A selective name the module does not have or does not export is E1705 at the name, and a qualified one E1713 at
    // the use, the note saying when it exists but is private; a module's name where a value or a type goes is E1715;
    // a second import of one form is E1706, two modules being one only when their paths are, name for name. An import
    // in error makes the names it binds quiet.
    const char *shapes = "export area :: function() int {\n    return 1\n}\n\nscale :: function() int {\n    return 2\n}\n\nHIDDEN :: 3\n";
    const _program_t PROGRAMS[] = {
        {"a missing name", {{"main.pyco", "import shapes { area, missing }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `missing`\n"},
        {"a private name", {{"main.pyco", "import shapes { area, scale }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `scale`\n  note `scale` exists but is not exported\n"},
        {"a private qualified name", {{"main.pyco", "import shapes\n\nX :: shapes.HIDDEN\n"}, {"shapes.pyco", shapes}}, 2, "E1713 main.pyco:3 `shapes.HIDDEN`\n  note `HIDDEN` exists but is not exported\n"},
        {"a missing qualified name", {{"main.pyco", "import shapes\n\nX :: shapes.NOTHING + 1\n"}, {"shapes.pyco", shapes}}, 2, "E1713 main.pyco:3 `shapes.NOTHING`\n"},
        {"a module as a value", {{"main.pyco", "import shapes\n\nX :: shapes\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n  note a module is reached through its exports, as `shapes.name`\n"},
        {"a module called", {{"main.pyco", "import shapes\n\nX :: shapes(1)\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n  note a module is reached through its exports, as `shapes.name`\n"},
        {"a module as a type", {{"main.pyco", "import shapes\n\nf :: function(s shapes) {\n}\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n  note a module is reached through its exports, as `shapes.name`\n"},
        {"twice", {{"main.pyco", "import shapes\nimport shapes\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes`\n"},
        {"twice with another name", {{"main.pyco", "import shapes\nimport shapes as forms\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"},
        {"twice selectively", {{"main.pyco", "import shapes { area }\nimport shapes { area }\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { area }`\n"},
        {"each form once", {{"main.pyco", "import shapes\nimport shapes { area }\n"}, {"shapes.pyco", shapes}}, 2, ""},
        // Two modules of one directory, whose paths share their first name and their length.
        {"two modules of one directory",
         {{"main.pyco", "import gfx.mesh\nimport gfx.texture\nimport gfx.mesh { A }\nimport gfx.texture { B }\n\nX :: mesh.A + texture.B + A + B\n"}, {"gfx/mesh.pyco", "export A :: 1\n"}, {"gfx/texture.pyco", "export B :: 2\n"}},
         3,
         ""},
        {"through a missing module", {{"main.pyco", "import physics\nimport physics { G }\n\nX :: physics.G\nY :: G\n"}}, 1, "E1702 main.pyco:1 `physics`\nE1702 main.pyco:2 `physics`\n"},
        // A definition in error is reported where it stands, and its import is quiet.
        {"a definition in error", {{"main.pyco", "import shapes { x }\n\nY :: x\n"}, {"shapes.pyco", "x := 1\n"}}, 2, "E0213 shapes.pyco:1 `x`\n"},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void repeated_imports_bind_their_names(test::context_t *context)
{
    // One mistake, one diagnostic (V3): a second import of one form (E1706) binds its names too, so their uses are
    // quiet, and a name an earlier import of the module binds is bound once, with nothing more at it. An import with
    // both `as` and a list (E1714) is compared with no other, earlier or later.
    const char *shapes = "export SIDE :: 1\nexport OTHER :: 2\n";
    const _program_t PROGRAMS[] = {
        {"a list with more", {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { SIDE, OTHER }`\n"},
        {"another name", {{"main.pyco", "import shapes\nimport shapes as forms\n\nX :: forms.SIDE + shapes.OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"},
        {"the same name", {{"main.pyco", "import shapes as forms\nimport shapes as forms\n\nX :: forms.SIDE\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"},
        {"a new name in error", {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, NOPE }\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { SIDE, NOPE }`\nE1705 main.pyco:2 `NOPE`\n"},
        {"a missing name once", {{"main.pyco", "import shapes { NOPE }\nimport shapes { NOPE }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `NOPE`\nE1706 main.pyco:2 `import shapes { NOPE }`\n"},
        {"a clash once",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "SIDE :: 1\n"}, {"gfx/b.pyco", "import shapes { SIDE }\nimport shapes { SIDE }\n"}, {"shapes.pyco", shapes}},
         4,
         "E0201 gfx/b.pyco:1 `SIDE`\n  label gfx/a.pyco:1 `SIDE` declared here first\nE1706 gfx/b.pyco:2 `import shapes { SIDE }`\n"},
        {"twice in one list", {{"main.pyco", "import shapes { SIDE, SIDE }\n"}, {"shapes.pyco", shapes}}, 2, "E0201 main.pyco:1 `SIDE`\n  label main.pyco:1 `SIDE` declared here first\n"},
        {"a list after E1714", {{"main.pyco", "import shapes as forms { SIDE }\nimport shapes { OTHER }\n\nX :: OTHER + forms.SIDE\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:1 `as forms`\n"},
        {"its name after E1714", {{"main.pyco", "import shapes as forms { SIDE }\nimport shapes { SIDE }\nimport shapes as forms\n\nX :: SIDE + forms.OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:1 `as forms`\n"},
        {"E1714 after a list", {{"main.pyco", "import shapes { SIDE }\nimport shapes as forms { OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:2 `as forms`\n"},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
    // The repeated import's names mean what they name: 1 + 2.
    const _file_t files[] = {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}};
    _compiled_t compiled = {};
    _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
    PYCO_CHECK(context, compiled.checked && _value_is(context, &compiled, "X", "3"));
    _destroy(&compiled);
}

// A diagnostic's fixes, each as its kind and message, then its file's text with the fix's edits applied.
static bool _fixed(const _compiled_t *compiled, uint32_t index, core::string_builder_t *out)
{
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled->diagnostics, index);
    const source::file_t &file = source::file(&compiled->registry, source::position(&compiled->registry, shown.range.start).file);
    bool written = true;
    for (uint32_t fix_index = 0; fix_index < shown.fixes.count && written; fix_index++)
    {
        const diagnostics::fix_t &fix = shown.fixes.data[fix_index];
        written = core::append(out, fix.applicability == diagnostics::applicability_t::machine ? core::text("machine `") : core::text("manual `")) && core::append(out, fix.message) && core::append(out, core::text("`\n"));
        // The edits never overlap; apply them in the order of their places.
        uint32_t cursor = 0;
        bool taken[4] = {};
        while (written)
        {
            uint32_t next = UINT32_MAX;
            for (uint32_t edit = 0; edit < fix.edits.count && edit < 4; edit++)
            {
                if (!taken[edit] && (next == UINT32_MAX || fix.edits.data[edit].range.start._value < fix.edits.data[next].range.start._value))
                {
                    next = edit;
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
    }
    return written;
}

void repeated_imports_are_fixed_as_17_says(test::context_t *context)
{
    // E1706's fix (17 "Imports", 04 AJ3): a second import that binds nothing an earlier one does not is removed, its
    // line, line ending and comment with it; one that lists names no earlier list has gives them to the first list
    // and is removed; both are machine fixes. One under a name of its own is removed and the first's name written at
    // each use of its own, which needs every use, in bodies (05): until then the fix is manual.
    struct fix_t
    {
        const char *text;
        uint32_t diagnostic; // E1706's place in the listing
        const char *fixed;
    };
    const fix_t FIXES[] = {
        {"import shapes\nimport shapes   # again\nX :: shapes.SIDE\n", 0, "machine `remove it`\nimport shapes\nX :: shapes.SIDE\n"},
        {"import shapes as forms\nimport shapes as forms\n", 0, "machine `remove it`\nimport shapes as forms\n"},
        {"import shapes { SIDE, OTHER }\nimport shapes { OTHER }\n", 0, "machine `remove it`\nimport shapes { SIDE, OTHER }\n"},
        {"import shapes { SIDE }\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n", 0, "machine `list its names in the first import`\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n"},
        {"import shapes { SIDE, }\nimport shapes { OTHER }\n", 0, "machine `list its names in the first import`\nimport shapes { SIDE, OTHER, }\n"},
        {"import shapes { SIDE }\nimport shapes { OTHER, OTHER }\n", 0, "machine `list its names in the first import`\nimport shapes { SIDE, OTHER }\n"},
        // A third gives the first only what no earlier list has, so each fix is correct alone and with the others.
        {"import shapes { SIDE }\nimport shapes { OTHER }\nimport shapes { OTHER, THIRD }\n", 1, "machine `list its names in the first import`\nimport shapes { SIDE, THIRD }\nimport shapes { OTHER }\n"},
        {"import shapes\nimport shapes as forms\n\nX :: forms.SIDE\n", 0, "manual `remove it, and write `shapes` for `forms` at each use`\nimport shapes\n\nX :: forms.SIDE\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_COUNT_OF(FIXES); index++)
    {
        const _file_t files[] = {{"main.pyco", FIXES[index].text}, {"shapes.pyco", "export SIDE :: 1\nexport OTHER :: 2\nexport THIRD :: 3\n"}};
        _compiled_t compiled = {};
        _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && FIXES[index].diagnostic < diagnostics::count(&compiled.diagnostics) &&
                     diagnostics::diagnostic(&compiled.diagnostics, FIXES[index].diagnostic).code == code_t::e1706 && _fixed(&compiled, FIXES[index].diagnostic, &out) && _is(core::view(&out), FIXES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", FIXES[index].text, static_cast<int>(out.bytes.count), out.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, FIXES[index].text);
        }
        core::destroy(&out);
        _destroy(&compiled);
        rows++;
    }
    PYCO_CHECK_EQUAL(context, rows, PYCO_COUNT_OF(FIXES));
}

void imports_reach_constants_across_modules(test::context_t *context)
{
    // A constant names another module's through a qualified or a selective import, in either order of definition, and
    // constants in two modules that need each other are one E0210, beside the import cycle that lets them.
    const _file_t files[] = {
        {"main.pyco", "import shapes\nimport shapes { SIDE }\n\nAREA :: shapes.SIDE * SIDE\nDOUBLED :: shapes.DOUBLE\n"},
        {"shapes.pyco", "export DOUBLE :: SIDE * 2\nexport SIDE :: 4\n"},
    };
    _compiled_t compiled = {};
    _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    PYCO_CHECK(context, _lists(context, &compiled, "", "across modules"));
    PYCO_CHECK(context, _value_is(context, &compiled, "AREA", "16") && _value_is(context, &compiled, "DOUBLED", "8"));
    _destroy(&compiled);
    const _file_t aliased[] = {{"main.pyco", "import shapes as forms\n\nX :: forms.DOUBLE + 1\n"}, {"shapes.pyco", "export DOUBLE :: SIDE * 2\nSIDE :: 4\n"}};
    _compile(context->allocator, context->allocator, aliased, PYCO_COUNT_OF(aliased), nullptr, &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    PYCO_CHECK(context, _lists(context, &compiled, "", "an alias") && _value_is(context, &compiled, "X", "9"));
    _destroy(&compiled);
    const _file_t cycle[] = {{"main.pyco", "import other\n\nexport A :: other.B + 1\n"}, {"other.pyco", "import main\n\nexport B :: main.A + 1\n"}};
    _compile(context->allocator, context->allocator, cycle, PYCO_COUNT_OF(cycle), nullptr, &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    PYCO_CHECK(context, _lists(context, &compiled, "E1711 main.pyco:1 `other`\n  label other.pyco:1 `main` in the cycle\nE0210 main.pyco:3 `A`\n  label other.pyco:3 `B` in the cycle\n", "a cycle"));
    _destroy(&compiled);
}

void unsupported_modules_end_the_compilation(test::context_t *context)
{
    // An import of a host module (M5), `math` or `strings` (M4) ends the compilation `unsupported` after resolution,
    // the names it binds quiet; the status names the first in path and source order, an import before the
    // definitions below it.
    struct case_t
    {
        _file_t files[3];
        uint32_t count;
        const char *feature;
    };
    const case_t CASES[] = {
        {{{"main.pyco", "import test\n\nX :: test.value\n"}}, 1, "host_modules"},
        {{{"main.pyco", "import math { sqrt }\n\nX :: sqrt\n"}}, 1, "math_module"},
        {{{"main.pyco", "import strings\n"}}, 1, "strings_module"},
        {{{"main.pyco", "import test\n\npoint :: struct { x int }\n"}}, 1, "host_modules"},
        {{{"main.pyco", "import shapes\n\npoint :: struct { x int }\n"}, {"shapes.pyco", "import math\n"}}, 2, "structs"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_COUNT_OF(CASES); index++)
    {
        _compiled_t compiled = {};
        _compile(context->allocator, context->allocator, CASES[index].files, CASES[index].count, nullptr, &compiled);
        bool right = _lists(context, &compiled, "", CASES[index].files[0].text) && compiled.model.status == semantic::status_t::unsupported && _is(semantic::feature_name(compiled.model.feature), CASES[index].feature);
        if (!right)
        {
            printf("`%s` ends %s\n", CASES[index].files[0].text, compiled.model.status == semantic::status_t::unsupported ? semantic::feature_name(compiled.model.feature).data : "supported");
            test::fail_at(context, __FILE__, __LINE__, CASES[index].files[0].text);
        }
        _destroy(&compiled);
        rows++;
    }
    PYCO_CHECK_EQUAL(context, rows, PYCO_COUNT_OF(CASES));
}

void the_required_entry_point_is_checked(test::context_t *context)
{
    // K5: a function of the root module named as required, with no parameters and any results, async or not. Missing,
    // it is E2006 at the end of the root module's last file; of another signature, a generic one or no function, E2007
    // at its name, whose note shows the registration. Another module's does not count.
    const char *note = "  note the host registered `main :: function()`, with any results, async or not\n";
    static char parameters[256];
    static char constant[256];
    snprintf(parameters, sizeof(parameters), "E2007 main.pyco:1 `main`\n%s", note);
    snprintf(constant, sizeof(constant), "E0206 main.pyco:1 `main`\nE2007 main.pyco:1 `main`\n%s", note);
    const _program_t PROGRAMS[] = {
        {"missing", {{"main.pyco", "start :: function() int {\n    return 1\n}\n"}}, 1, "E2006 main.pyco:4 ``\n"},
        {"parameters", {{"main.pyco", "main :: function(count int) int {\n    return count\n}\n"}}, 1, parameters},
        {"generic", {{"main.pyco", "main :: function[T]() int {\n    return 1\n}\n"}}, 1, parameters},
        {"a constant", {{"main.pyco", "main :: 5\n"}}, 1, constant},
        {"async", {{"main.pyco", "main :: async function() {\n}\n"}}, 1, ""},
        {"results", {{"main.pyco", "main :: function() (int, int) {\n    return 1, 2\n}\n"}}, 1, ""},
        {"in another module", {{"main.pyco", "import other\n"}, {"other.pyco", "export main :: function() {\n}\n"}}, 2, "E2006 main.pyco:2 ``\n"},
        {"in error", {{"main.pyco", "main := 1\n"}}, 1, "E0213 main.pyco:1 `main`\n"},
        // A definition the parser could not read still declares its name, in error, so it is no E2006 and its uses no
        // E0202 (V3, K4).
        {"unreadable", {{"main.pyco", "main :: function() int {\n    return 1\n"}}, 1, "E0121 main.pyco:3 ``\n"},
        {"an unreadable constant", {{"main.pyco", "X :: )\nY :: X\n\nmain :: function() {\n}\n"}}, 1, "E0121 main.pyco:1 `)`\n"},
    };
    _run(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void the_dump_shows_imports(test::context_t *context)
{
    // K6 for modules: an import's names are symbols of their file, a module name with the module it reaches and an
    // imported name with the definition it names; a use records the definition, and a qualified name's selector the
    // export, resolved as one.
    const _file_t files[] = {{"main.pyco", "import shapes\nimport shapes { SIDE }\n\nAREA :: shapes.SIDE * SIDE\n"}, {"shapes.pyco", "export SIDE :: 4\n"}};
    _compiled_t compiled = {};
    _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), nullptr, &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #54 constant AREA main.pyco 4:1-4:5 : untyped integer = 16
  #55 constant SIDE shapes.pyco 1:8-1:12 : untyped integer = 4 exported used 2
  #56 module_name shapes main.pyco 1:8-1:14 -> module shapes used 1
  #57 imported_name SIDE main.pyco 2:17-2:21 -> #55 used 1
module main
file main.pyco
(module 1:1-5:1
  (import 1:1-1:14
    (module_path 1:8-1:14
      (name shapes 1:8-1:14 -> #56 shapes)))
  (import 2:1-2:23
    (module_path 2:8-2:14
      (name shapes 2:8-2:14))
    (import_names 2:15-2:23
      (name SIDE 2:17-2:21 -> #57 SIDE)))
  (definition 4:1-4:27
    (name AREA 4:1-4:5 -> #54 AREA)
    (product 4:9-4:27 : untyped integer = 16
      (postfix 4:9-4:20 : untyped integer = 4
        (name shapes 4:9-4:15 -> #56 shapes)
        (selector .SIDE 4:15-4:20 -> #55 SIDE ~ export_name))
      * (name SIDE 4:23-4:27 -> #55 SIDE : untyped integer = 4))))
module shapes
file shapes.pyco
(module 1:1-2:1
  (definition export 1:1-1:17
    (name SIDE 1:8-1:12 -> #55 SIDE)
    (integer 4 1:16-1:17 : untyped integer = 4)))
status compiled
)dump";
    bool same = _is(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_CHECK(context, same);
    core::destroy(&out);
    _destroy(&compiled);
}

// A chain of `count` modules after main.pyco, each importing the next; the last imports the first when `closed`.
struct _chain_t
{
    core::string_builder_t bytes;
    core::array_t<_file_t> files;
};

static bool _chain(const allocator_t *allocator, uint32_t count, bool closed, _chain_t *chain)
{
    *chain = {.bytes = {.bytes = {.allocator = allocator}}, .files = {.allocator = allocator}};
    core::array_t<uint32_t> offsets = {.allocator = allocator}; // each path's, then each text's
    bool kept = core::resize(&offsets, 2 * (count + 1));
    for (uint32_t index = 0; index <= count && kept; index++)
    {
        // main.pyco, then m0.pyco ... imports m0, and each m imports the next.
        core::at(&offsets, 2 * index) = chain->bytes.bytes.count;
        kept = index == 0 ? core::append(&chain->bytes, core::text("main.pyco")) : (core::append_byte(&chain->bytes, 'm') && core::append_unsigned(&chain->bytes, index - 1) && core::append(&chain->bytes, core::text(".pyco")));
        kept = kept && core::append_byte(&chain->bytes, '\0');
        core::at(&offsets, 2 * index + 1) = chain->bytes.bytes.count;
        uint32_t next = index == count ? 0 : index;
        bool last = index == count;
        kept = kept && (last && !closed ? core::append(&chain->bytes, core::text("X :: 1\n")) : (core::append(&chain->bytes, core::text("import m")) && core::append_unsigned(&chain->bytes, next) && core::append_byte(&chain->bytes, '\n')));
        kept = kept && core::append_byte(&chain->bytes, '\0');
    }
    for (uint32_t index = 0; index <= count && kept; index++)
    {
        kept = core::push(&chain->files, _file_t{.path = chain->bytes.bytes.data + core::at(&offsets, 2 * index), .text = chain->bytes.bytes.data + core::at(&offsets, 2 * index + 1)});
    }
    core::destroy(&offsets);
    return kept;
}

void long_import_chains_resolve_on_their_own_stack(test::context_t *context)
{
    // The resolver keeps a queue of files and the import graph's walk its own stack (K3), so a chain of 3,000 modules
    // costs no native stack; closed into a cycle, it is one E1711 with a label on each of the other 2,999 imports.
    const uint32_t count = 3000;
    for (uint32_t closed = 0; closed < 2; closed++)
    {
        _chain_t chain = {};
        PYCO_REQUIRE(context, _chain(context->allocator, count, closed != 0, &chain));
        _compiled_t compiled = {};
        _compile(context->allocator, context->allocator, chain.files.data, chain.files.count, nullptr, &compiled);
        PYCO_CHECK(context, compiled.checked && compiled.program.modules.count == count + 1);
        uint32_t reports = diagnostics::count(&compiled.diagnostics);
        if (closed == 0)
        {
            PYCO_CHECK_EQUAL(context, reports, 0u);
        }
        else
        {
            PYCO_REQUIRE(context, reports == 1);
            diagnostics::diagnostic_t cycle = diagnostics::diagnostic(&compiled.diagnostics, 0);
            PYCO_CHECK(context, cycle.code == code_t::e1711 && cycle.labels.count == count - 1);
            PYCO_CHECK(context, _is(source::file(&compiled.registry, source::position(&compiled.registry, cycle.range.start).file).path, "m0.pyco"));
        }
        _destroy(&compiled);
        core::destroy(&chain.bytes);
        core::destroy(&chain.files);
    }
}

void resolver_refusal_is_reported(test::context_t *context)
{
    // Under a refusal sweep of the program's and the checker's allocator, resolve and check either succeed with the
    // same dump or say they were refused, and leak nothing.
    const _file_t files[] = {
        {"main.pyco", "import gfx\nimport shapes { SIDE }\nimport physics\n\nAREA :: gfx.SCALE * SIDE\n"},
        {"gfx/scale.pyco", "export SCALE :: TEXTURE * 2\n"},
        {"gfx/texture.pyco", "TEXTURE :: 10\n"},
        {"shapes.pyco", "import main\n\nexport SIDE :: 4\n"},
    };
    _compiled_t reference = {};
    _compile(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), "main", &reference);
    PYCO_REQUIRE(context, reference.checked);
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, semantic::dump(&reference.model, &reference.program, &reference.registry, &reference.interner, &expected));
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 6000; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        _compiled_t compiled = {};
        _compile(context->allocator, core::allocator_of(&tracking), files, PYCO_COUNT_OF(files), "main", &compiled);
        if (compiled.checked)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            clean = clean && semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out) && core::equal(core::view(&out), core::view(&expected));
            core::destroy(&out);
        }
        bool whole = compiled.checked;
        _destroy(&compiled);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (whole)
        {
            break;
        }
    }
    PYCO_CHECK(context, clean && fail_at > 10 && fail_at < 6000);
    core::destroy(&expected);
    _destroy(&reference);
}

// ---- the stack (K3) -------------------------------------------------------------------------------------------------

struct _stack_run_t
{
    const char *text;
    const allocator_t *allocator;
    bool checked;
};

static void *_compile_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    const _file_t files[] = {{"main.pyco", run->text}};
    _compiled_t compiled = {};
    _compile(run->allocator, run->allocator, files, 1, nullptr, &compiled);
    run->checked = compiled.checked;
    _destroy(&compiled);
    return nullptr;
}

// How many bytes of stack resolving and checking `text` takes, its parse included: it runs on a thread whose stack is
// painted first, and what it wrote over is what it used. Grows downward, as every platform Pyco runs on does.
static size_t _stack_used(test::context_t *context, const char *text)
{
    const size_t size = 16u << 20;
    const size_t page = 16384;
    unsigned char *stack = static_cast<unsigned char *>(aligned_alloc(page, size));
    if (!stack)
    {
        return 0;
    }
    memset(stack, 0xA5, size);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, stack, size);
    _stack_run_t run = {.text = text, .allocator = context->allocator, .checked = false};
    pthread_t thread;
    size_t used = 0;
    if (pthread_create(&thread, &attributes, _compile_on_its_own_stack, &run) == 0)
    {
        pthread_join(thread, nullptr);
        size_t untouched = 0;
        while (untouched < size && stack[untouched] == 0xA5)
        {
            untouched++;
        }
        used = run.checked ? size - untouched : 0;
    }
    pthread_attr_destroy(&attributes);
    free(stack);
    return used;
}

void checker_stack_at_the_nesting_limit(test::context_t *context)
{
    // The checker's deepest constants, each at the parser's limit and past it: brackets, prefixes, conversions,
    // built-in calls, deliberate conversions and ternaries, every form whose checking recurses. The most a compilation
    // used, its parse included, is printed for the stage to record (K3), and bounded by 512 KiB, a secondary thread's
    // default stack on macOS, in every build, sanitizers included.
    static char text[16384];
    struct shape_t
    {
        const char *prefix;
        const char *middle;
        const char *suffix;
        uint32_t count;
    };
    const shape_t shapes[] = {
        {"(", "1", ")", 255},
        {"- ", "1", "", 255},
        {"~ ", "1", "", 255},
        {"int(", "1", ")", 255},
        {"abs(", "1", ")", 255},
        {"min(1, ", "1", ")", 255},
        {"saturating_convert[int](", "1", ")", 255},
        {"if true then (", "1", ") else 2", 255},
        {"1 + 2 * (", "1", ")", 255},
        {"(", "1.0", ") * 2.0", 255},
        {"(", "1", ")", 300},
    };
    size_t most = 0;
    const char *deepest = "";
    for (const shape_t &shape : shapes)
    {
        uint32_t at = static_cast<uint32_t>(snprintf(text, sizeof(text), "X :: "));
        for (uint32_t level = 0; level < shape.count && at + 64 < sizeof(text); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.prefix));
        }
        at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.middle));
        for (uint32_t level = 0; level < shape.count && at + 64 < sizeof(text); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.suffix));
        }
        snprintf(text + at, sizeof(text) - at, "\n");
        size_t used = _stack_used(context, text);
        PYCO_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = shape.prefix;
        }
    }
    printf("pyco-semantic-tests: a compilation's stack at the nesting limit is at most %zu bytes, for `%s`\n", most, deepest);
    PYCO_CHECK(context, most > 0 && most <= 512u * 1024u);
}
