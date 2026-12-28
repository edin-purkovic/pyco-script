// tests/semantic/module_tests.cpp - programs of several modules (pyco-script/src/semantic/resolver.cpp and the
// checker's imports, plans/003 04 R6, K1, K5), listed in run_tests.cpp's table: the standard resolver over a source in
// memory (programs.cpp), 17's rules for paths and the import graph, file scopes, exports and qualified names, the
// modules M3 does not have, and the required entry point, each diagnostic at its place, held to docs/language 17 and 20
// and to the rulings of 04.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using code_t = diagnostics::code_t;

void resolver_finds_modules_by_17s_rules(test::context_t *context)
{
    // `a.b` is `a/b.pyco`, or every `.pyco` file directly in `a/b/`. The modules are the root first and the rest in
    // path order, whatever order the source lists files in and the imports name them; a module's files in path order.
    const program_file_t files[] = {
        {"physics/queries.pyco", "export COUNT :: 7\n"},
        {"main.pyco", "import physics.queries\nimport gfx\n\nX :: queries.COUNT + gfx.SCALE\n"},
        {"gfx/texture.pyco", "TEXTURE :: 10\n"},
        {"gfx/scale.pyco", "export SCALE :: TEXTURE * 2\n"},
        {"gfx/deeper/unread.pyco", "UNREAD :: 1\n"},
    };
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:4 `X`\n", "the modules"));
    PYCO_SCRIPT_CHECK(context, modules_are(context, &compiled, "main: main.pyco | gfx: gfx/scale.pyco gfx/texture.pyco | physics.queries: physics/queries.pyco"));
    // The files are read in the walk's order, imports in source order and a directory's files sorted, so the registry's
    // order does not depend on the source's (V13).
    const char *const read[] = {"main.pyco", "physics/queries.pyco", "gfx/scale.pyco", "gfx/texture.pyco"};
    PYCO_SCRIPT_REQUIRE(context, source::file_count(&compiled.registry) == PYCO_SCRIPT_COUNT_OF(read));
    for (uint32_t file = 0; file < PYCO_SCRIPT_COUNT_OF(read); file++)
    {
        PYCO_SCRIPT_CHECK(context, same_text(source::file(&compiled.registry, file).path, read[file]));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, compiled.program.imports.count, 2u);
    PYCO_SCRIPT_CHECK(context, core::at(&compiled.program.imports, 0).kind == semantic::import_kind_t::module && core::at(&compiled.program.imports, 0).module == 2);
    PYCO_SCRIPT_CHECK(context, core::at(&compiled.program.imports, 1).kind == semantic::import_kind_t::module && core::at(&compiled.program.imports, 1).module == 1);
    // A constant reaches across modules, private names of a module resolving in its own scope: 7 + 10 * 2.
    PYCO_SCRIPT_CHECK(context, compiled.model.status == semantic::status_t::compiled);
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "X", "27"));
    PYCO_SCRIPT_CHECK(context, registry_agrees(&compiled));
    destroy_program(&compiled);
}

void files_are_registered_in_their_program_modules(test::context_t *context)
{
    // A directory module takes a file a file module queued, whether the file was read before (gfx/texture.pyco, read
    // for main.pyco's `import gfx.texture` before other.pyco's `import gfx`) or not yet (17's own order). Either way
    // the registry gives each file the module the program puts it in, so "a module that has an error reports no
    // warnings" goes by the program's modules.
    const char *const orders[] = {"import gfx.texture\nimport other\n", "import other\nimport gfx.texture\n"};
    for (uint32_t order = 0; order < PYCO_SCRIPT_COUNT_OF(orders); order++)
    {
        const program_file_t files[] = {{"main.pyco", orders[order]}, {"other.pyco", "import gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}, {"gfx/mesh.pyco", "Y :: 2\n"}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
        PYCO_SCRIPT_REQUIRE(context, compiled.checked);
        PYCO_SCRIPT_CHECK(context, modules_are(context, &compiled, "main: main.pyco | gfx: gfx/mesh.pyco gfx/texture.pyco | other: other.pyco"));
        PYCO_SCRIPT_CHECK(context, registry_agrees(&compiled));
        // The registry is in read order: gfx/texture.pyco is read before the directory takes it, or after.
        const char *const read[2][4] = {{"main.pyco", "gfx/texture.pyco", "other.pyco", "gfx/mesh.pyco"}, {"main.pyco", "other.pyco", "gfx/texture.pyco", "gfx/mesh.pyco"}};
        PYCO_SCRIPT_REQUIRE(context, source::file_count(&compiled.registry) == 4);
        for (uint32_t file = 0; file < 4; file++)
        {
            PYCO_SCRIPT_CHECK(context, same_text(source::file(&compiled.registry, file).path, read[order][file]));
        }
        destroy_program(&compiled);
    }
}

void paths_that_name_nothing_are_reported(test::context_t *context)
{
    // E1702 for nothing, E1703 for both a file and a directory, E1704 for a file a directory module the program imports
    // holds, whichever import came first, and E1712 for a script module of a reserved or host path, or a host's module
    // of a reserved one: each at the import's path, once per import. A file nothing imports is never read, and a
    // path's names keep 02's case.
    const program_case_t PROGRAMS[] = {
        {"nothing", {{"main.pyco", "import physics\n"}}, 1, "E1702 main.pyco:1 `physics`\n"},
        {"both", {{"main.pyco", "import shapes\n"}, {"shapes.pyco", "X :: 1\n"}, {"shapes/circle.pyco", "Y :: 2\n"}}, 3, "E1703 main.pyco:1 `shapes`\n"},
        {"directory first", {{"main.pyco", "import gfx\nimport gfx.texture\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 2, "W0203 gfx/texture.pyco:1 `X`\n"
                                                                                                                      "E1704 main.pyco:2 `gfx.texture`\n"},
        {"file first", {{"main.pyco", "import gfx.texture\nimport gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 2, "W0203 gfx/texture.pyco:1 `X`\n"
                                                                                                                 "E1704 main.pyco:1 `gfx.texture`\n"},
        {"directory later", {{"main.pyco", "import gfx.texture\nimport other\n"}, {"other.pyco", "import gfx\n"}, {"gfx/texture.pyco", "X :: 1\n"}}, 3, "W0203 gfx/texture.pyco:1 `X`\n"
                                                                                                                                                        "E1704 main.pyco:1 `gfx.texture`\n"
                                                                                                                                                        "W1701 other.pyco:1 `gfx`\n"},
        {"math", {{"main.pyco", "import math\n"}, {"math.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `math`\n"},
        {"strings", {{"main.pyco", "import strings\n"}, {"strings/text.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `strings`\n"},
        {"host", {{"main.pyco", "import test\n"}, {"test.pyco", "X :: 1\n"}}, 2, "E1712 main.pyco:1 `test`\n"},
        {"twice", {{"main.pyco", "import physics\nimport other\n"}, {"other.pyco", "import physics\n"}}, 2, "E1702 main.pyco:1 `physics`\nE1702 other.pyco:1 `physics`\n"},
        {"unread", {{"main.pyco", "X :: 1\n"}, {"junk.pyco", "X :: (\n"}}, 2, "W0203 main.pyco:1 `X`\n"},
        // A module path's names and an `as` name are snake_case (17, E0207).
        {"a path's case", {{"main.pyco", "import Shapes\n"}, {"Shapes.pyco", "X :: 1\n"}}, 2, "W0203 Shapes.pyco:1 `X`\n"
                                                                                              "E0207 main.pyco:1 `Shapes`\n"},
        {"an alias's case", {{"main.pyco", "import shapes as Forms\n"}, {"shapes.pyco", "X :: 1\n"}}, 2, "E0207 main.pyco:1 `Forms`\n"
                                                                                                         "W0203 shapes.pyco:1 `X`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void import_cycles_are_one_report_per_component(test::context_t *context)
{
    // E1711 once per strongly connected component of the import graph: at the first import into it made by its first
    // module in path order, the root ordered by its own path, with a label on each other import within it.
    const program_case_t PROGRAMS[] = {
        {"two", {{"main.pyco", "import first\n"}, {"first.pyco", "import second\n"}, {"second.pyco", "import first\n"}}, 3, "E1711 first.pyco:1 `second`\n"
                                                                                                                            "  label second.pyco:1 `first` in the cycle\n"
                                                                                                                            "W1701 main.pyco:1 `first`\n"
                                                                                                                            "W1701 second.pyco:1 `first`\n"},
        {"itself", {{"main.pyco", "import shapes\n"}, {"shapes.pyco", "import shapes\n"}}, 2, "W1701 main.pyco:1 `shapes`\n"
                                                                                              "E1711 shapes.pyco:1 `shapes`\n"},
        {"the root", {{"main.pyco", "import alpha\n"}, {"alpha.pyco", "import main\n"}}, 2, "E1711 alpha.pyco:1 `main`\n"
                                                                                            "  label main.pyco:1 `alpha` in the cycle\n"
                                                                                            "W1701 main.pyco:1 `alpha`\n"},
        {"two components",
         {{"main.pyco", "import a\nimport c\n"}, {"a.pyco", "import b\n"}, {"b.pyco", "import a\n"}, {"c.pyco", "import d\n"}, {"d.pyco", "import c\n"}},
         5,
         "E1711 a.pyco:1 `b`\n"
         "  label b.pyco:1 `a` in the cycle\n"
         "W1701 b.pyco:1 `a`\n"
         "E1711 c.pyco:1 `d`\n"
         "  label d.pyco:1 `c` in the cycle\n"
         "W1701 d.pyco:1 `c`\n"
         "W1701 main.pyco:1 `a`\n"
         "W1701 main.pyco:2 `c`\n"},
        {"two cycles in one component",
         {{"main.pyco", "import a\n"}, {"a.pyco", "import b\nimport c\n"}, {"b.pyco", "import a\n"}, {"c.pyco", "import a\n"}},
         4,
         "E1711 a.pyco:1 `b`\n"
         "  label a.pyco:2 `c` in the cycle\n"
         "  label b.pyco:1 `a` in the cycle\n"
         "  label c.pyco:1 `a` in the cycle\n"
         "W1701 b.pyco:1 `a`\n"
         "W1701 c.pyco:1 `a`\n"
         "W1701 main.pyco:1 `a`\n"},
        {"layered", {{"main.pyco", "import a\nimport b\n"}, {"a.pyco", "import b\n"}, {"b.pyco", "X :: 1\n"}}, 3, "W1701 a.pyco:1 `b`\n"
                                                                                                                  "W0203 b.pyco:1 `X`\n"
                                                                                                                  "W1701 main.pyco:1 `a`\n"
                                                                                                                  "W1701 main.pyco:2 `b`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void imports_follow_the_shadowing_ban(test::context_t *context)
{
    // A name an import binds is under D12 (17 "Imports"): against a module-level definition anywhere in the module, the
    // later of the two in path and source order reported and the other labelled; against another import of the file;
    // against the universe; and a parameter against the file's imports. A name reached through a module occupies
    // nothing.
    const program_case_t PROGRAMS[] = {
        {"a later definition",
         {{"main.pyco", "import shapes { area }\n\narea :: function() int {\n    return 0\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}},
         2,
         "E0201 main.pyco:3 `area`\n  label main.pyco:1 `area` declared here first\n"},
        {"a definition in an earlier file",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "LIMIT :: 1\n"}, {"gfx/b.pyco", "import shapes { LIMIT }\n"}, {"shapes.pyco", "export LIMIT :: 2\n"}},
         4,
         "E0201 gfx/b.pyco:1 `LIMIT`\n"
         "  label gfx/a.pyco:1 `LIMIT` declared here first\n"
         "W1701 main.pyco:1 `gfx`\n"},
        {"a definition in a later file",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "import shapes { LIMIT }\n"}, {"gfx/b.pyco", "LIMIT :: 1\n"}, {"shapes.pyco", "export LIMIT :: 2\n"}},
         4,
         "E0201 gfx/b.pyco:1 `LIMIT`\n"
         "  label gfx/a.pyco:1 `LIMIT` declared here first\n"
         "W1701 main.pyco:1 `gfx`\n"},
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
        {"reached through", {{"main.pyco", "import shapes\n\nSIDE :: shapes.SIDE\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, 2, "W0203 main.pyco:3 `SIDE`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void exports_are_checked_where_they_are_reached(test::context_t *context)
{
    // A selective name the module does not have or does not export is E1705 at the name, and a qualified one E1713 at
    // the use, the note saying when it exists but is private; a module's name where a value or a type goes is E1715;
    // a second import of one form is E1706, two modules being one only when their paths are, name for name. An import
    // in error makes the names it binds quiet.
    const char *shapes = "export area :: function() int {\n    return 1\n}\n\nscale :: function() int {\n    return 2\n}\n\nHIDDEN :: 3\n";
    const program_case_t PROGRAMS[] = {
        {"a missing name", {{"main.pyco", "import shapes { area, missing }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `missing`\n"
                                                                                                             "W0203 shapes.pyco:5 `scale`\n"
                                                                                                             "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a private name", {{"main.pyco", "import shapes { area, scale }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `scale`\n"
                                                                                                           "  note `scale` exists but is not exported\n"
                                                                                                           "W0203 shapes.pyco:5 `scale`\n"
                                                                                                           "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a private qualified name", {{"main.pyco", "import shapes\n\nX :: shapes.HIDDEN\n"}, {"shapes.pyco", shapes}}, 2, "E1713 main.pyco:3 `shapes.HIDDEN`\n"
                                                                                                                           "  note `HIDDEN` exists but is not exported\n"
                                                                                                                           "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                           "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a missing qualified name", {{"main.pyco", "import shapes\n\nX :: shapes.NOTHING + 1\n"}, {"shapes.pyco", shapes}}, 2, "E1713 main.pyco:3 `shapes.NOTHING`\n"
                                                                                                                                "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                                "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a module as a value", {{"main.pyco", "import shapes\n\nX :: shapes\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n"
                                                                                                               "  note a module is reached through its exports, as `shapes.name`\n"
                                                                                                               "W0203 shapes.pyco:5 `scale`\n"
                                                                                                               "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a module called", {{"main.pyco", "import shapes\n\nX :: shapes(1)\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n"
                                                                                                              "  note a module is reached through its exports, as `shapes.name`\n"
                                                                                                              "W0203 shapes.pyco:5 `scale`\n"
                                                                                                              "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"a module as a type", {{"main.pyco", "import shapes\n\nf :: function(s shapes) {\n}\n"}, {"shapes.pyco", shapes}}, 2, "E1715 main.pyco:3 `shapes`\n"
                                                                                                                               "  note a module is reached through its exports, as `shapes.name`\n"
                                                                                                                               "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                               "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"twice", {{"main.pyco", "import shapes\nimport shapes\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes`\n"
                                                                                                 "W0203 shapes.pyco:5 `scale`\n"
                                                                                                 "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"twice with another name", {{"main.pyco", "import shapes\nimport shapes as forms\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"
                                                                                                                            "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                            "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"twice selectively", {{"main.pyco", "import shapes { area }\nimport shapes { area }\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { area }`\n"
                                                                                                                               "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                               "W0203 shapes.pyco:9 `HIDDEN`\n"},
        {"each form once", {{"main.pyco", "import shapes\nimport shapes { area }\n"}, {"shapes.pyco", shapes}}, 2, "W1701 main.pyco:1 `shapes`\n"
                                                                                                                   "W1702 main.pyco:2 `area`\n"
                                                                                                                   "W0203 shapes.pyco:5 `scale`\n"
                                                                                                                   "W0203 shapes.pyco:9 `HIDDEN`\n"},
        // Two modules of one directory, whose paths share their first name and their length.
        {"two modules of one directory",
         {{"main.pyco", "import gfx.mesh\nimport gfx.texture\nimport gfx.mesh { A }\nimport gfx.texture { B }\n\nX :: mesh.A + texture.B + A + B\n"}, {"gfx/mesh.pyco", "export A :: 1\n"}, {"gfx/texture.pyco", "export B :: 2\n"}},
         3,
         "W0203 main.pyco:6 `X`\n"},
        {"through a missing module", {{"main.pyco", "import physics\nimport physics { G }\n\nX :: physics.G\nY :: G\n"}}, 1, "E1702 main.pyco:1 `physics`\nE1702 main.pyco:2 `physics`\n"},
        // A definition in error is reported where it stands, and its import is quiet.
        {"a definition in error", {{"main.pyco", "import shapes { x }\n\nY :: x\n"}, {"shapes.pyco", "x := 1\n"}}, 2, "E0213 shapes.pyco:1 `x`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void repeated_imports_bind_their_names(test::context_t *context)
{
    // One mistake, one diagnostic (V3): a second import of one form (E1706) binds its names too, so their uses are
    // quiet, and a name an earlier import of the module binds is bound once, with nothing more at it. An import with
    // both `as` and a list (E1714) is compared with no other, earlier or later.
    const char *shapes = "export SIDE :: 1\nexport OTHER :: 2\n";
    const program_case_t PROGRAMS[] = {
        {"a list with more", {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { SIDE, OTHER }`\n"},
        {"another name", {{"main.pyco", "import shapes\nimport shapes as forms\n\nX :: forms.SIDE + shapes.OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"},
        {"the same name", {{"main.pyco", "import shapes as forms\nimport shapes as forms\n\nX :: forms.SIDE\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes as forms`\n"},
        {"a new name in error", {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, NOPE }\n"}, {"shapes.pyco", shapes}}, 2, "E1706 main.pyco:2 `import shapes { SIDE, NOPE }`\nE1705 main.pyco:2 `NOPE`\n"},
        {"a missing name once", {{"main.pyco", "import shapes { NOPE }\nimport shapes { NOPE }\n"}, {"shapes.pyco", shapes}}, 2, "E1705 main.pyco:1 `NOPE`\nE1706 main.pyco:2 `import shapes { NOPE }`\n"},
        {"a clash once",
         {{"main.pyco", "import gfx\n"}, {"gfx/a.pyco", "SIDE :: 1\n"}, {"gfx/b.pyco", "import shapes { SIDE }\nimport shapes { SIDE }\n"}, {"shapes.pyco", shapes}},
         4,
         "E0201 gfx/b.pyco:1 `SIDE`\n"
         "  label gfx/a.pyco:1 `SIDE` declared here first\n"
         "E1706 gfx/b.pyco:2 `import shapes { SIDE }`\n"
         "W1701 main.pyco:1 `gfx`\n"},
        {"twice in one list", {{"main.pyco", "import shapes { SIDE, SIDE }\n"}, {"shapes.pyco", shapes}}, 2, "E0201 main.pyco:1 `SIDE`\n  label main.pyco:1 `SIDE` declared here first\n"},
        {"a list after E1714", {{"main.pyco", "import shapes as forms { SIDE }\nimport shapes { OTHER }\n\nX :: OTHER + forms.SIDE\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:1 `as forms`\n"},
        {"its name after E1714", {{"main.pyco", "import shapes as forms { SIDE }\nimport shapes { SIDE }\nimport shapes as forms\n\nX :: SIDE + forms.OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:1 `as forms`\n"},
        {"E1714 after a list", {{"main.pyco", "import shapes { SIDE }\nimport shapes as forms { OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}}, 2, "E1714 main.pyco:2 `as forms`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
    // The repeated import's names mean what they name: 1 + 2.
    const program_file_t files[] = {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE, OTHER }\n\nX :: SIDE + OTHER\n"}, {"shapes.pyco", shapes}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_CHECK(context, compiled.checked && value_is(context, &compiled, "X", "3"));
    destroy_program(&compiled);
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
        // Under a name of its own: the first's name at each use, once every use is known (05 R11).
        {"import shapes\nimport shapes as forms\n\nX :: forms.SIDE + forms.OTHER\n", 0, "machine `remove it, and write `shapes` for `forms` at each use`\nimport shapes\n\nX :: shapes.SIDE + shapes.OTHER\n"},
        // In an `unsupported` compilation a use may stand unseen inside a construct, so it is manual.
        {"import shapes\nimport shapes as forms\n\nX :: forms.SIDE\npending :: async[int]\n", 0,
         "manual `remove it, and write `shapes` for `forms` at each use`\nimport shapes\n\nX :: forms.SIDE\npending :: async[int]\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FIXES); index++)
    {
        const program_file_t files[] = {{"main.pyco", FIXES[index].text}, {"shapes.pyco", "export SIDE :: 1\nexport OTHER :: 2\nexport THIRD :: 3\n"}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && FIXES[index].diagnostic < diagnostics::count(&compiled.diagnostics) &&
                     diagnostics::diagnostic(&compiled.diagnostics, FIXES[index].diagnostic).code == code_t::e1706 && fixed_text(&compiled, FIXES[index].diagnostic, &out) && same_text(core::view(&out), FIXES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", FIXES[index].text, static_cast<int>(out.bytes.count), out.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, FIXES[index].text);
        }
        core::destroy(&out);
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(FIXES));
}

void imports_reach_constants_across_modules(test::context_t *context)
{
    // A constant names another module's through a qualified or a selective import, in either order of definition, and
    // constants in two modules that need each other are one E0210, beside the import cycle that lets them.
    const program_file_t files[] = {
        {"main.pyco", "import shapes\nimport shapes { SIDE }\n\nAREA :: shapes.SIDE * SIDE\nDOUBLED :: shapes.DOUBLE\n"},
        {"shapes.pyco", "export DOUBLE :: SIDE * 2\nexport SIDE :: 4\n"},
    };
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:4 `AREA`\nW0203 main.pyco:5 `DOUBLED`\n", "across modules"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "AREA", "16") && value_is(context, &compiled, "DOUBLED", "8"));
    destroy_program(&compiled);
    const program_file_t aliased[] = {{"main.pyco", "import shapes as forms\n\nX :: forms.DOUBLE + 1\n"}, {"shapes.pyco", "export DOUBLE :: SIDE * 2\nSIDE :: 4\n"}};
    compile_program(context->allocator, context->allocator, aliased, PYCO_SCRIPT_COUNT_OF(aliased), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:3 `X`\n", "an alias") && value_is(context, &compiled, "X", "9"));
    destroy_program(&compiled);
    const program_file_t cycle[] = {{"main.pyco", "import other\n\nexport A :: other.B + 1\n"}, {"other.pyco", "import main\n\nexport B :: main.A + 1\n"}};
    compile_program(context->allocator, context->allocator, cycle, PYCO_SCRIPT_COUNT_OF(cycle), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "E1711 main.pyco:1 `other`\n  label other.pyco:1 `main` in the cycle\nE0210 main.pyco:3 `A`\n  label other.pyco:3 `B` in the cycle\n", "a cycle"));
    destroy_program(&compiled);
}

void a_private_method_is_its_modules(test::context_t *context)
{
    // AQ711, 17's "Exports": a method that isn't exported is called in its module alone, whoever asked for the generic
    // that calls it; a struct's, a distinct type's and an enum's, through `?.` and with no call; E0604 at its name.
    static const char *const LIB = "export point :: struct { x int }\n\npoint.sum :: function() int {\n    return this.x\n}\n\nexport point.twice :: function() int {\n    return this.sum() * 2\n}\n\nexport meters :: distinct int\n\n"
                                   "meters.half :: function() int {\n    return int(this) / 2\n}\n\nexport meters.whole :: function() int {\n    return this.half() * 2\n}\n\nexport tone :: enum { low, high }\n\ntone.next :: function() tone {\n    return tone.high\n}\n\nexport tone.after :: function() tone {\n    return this.next()\n}\n\nsummed :: interface { sum :: function() int }\n\n"
                                   "export box[T] :: struct { held T }\n\nbox[T].first :: function() T {\n    return this.held\n}\n\nexport box[T].taken :: function() T {\n    return this.first()\n}\n\nexport total :: function(spot point) int {\n    return summed(spot).sum() + spot.sum()\n}\n";
    const program_case_t PROGRAMS[] = {
        {"its module's own calls", {{"main.pyco", "import lib\n\nmain :: function() int {\n    spot := lib.point { .x = 3 }\n    return spot.twice() + lib.total(spot) + lib.box[int] { .held = 2 }.taken()\n}\n"}, {"lib.pyco", LIB}}, 2, ""},
        {"a constraint's, bound where its type is given", {{"main.pyco", "import lib\n\nown :: struct { x int }\n\nown.sum :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    return lib.adds(own { .x = 3 })\n}\n"}, {"lib.pyco", "export summing :: interface { sum :: function() int }\n\nexport adds :: function[T: summing](value T) int {\n    return value.sum()\n}\n"}}, 2, ""},
        {"a struct's", {{"main.pyco", "import lib\n\nmain :: function() int {\n    spot := lib.point { .x = 3 }\n    return spot.sum()\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:5 `sum`\n  note `point.sum` exists but is not exported\n"},
        {"a distinct type's", {{"main.pyco", "import lib\n\nmain :: function() int {\n    return lib.meters(4).half()\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:4 `half`\n  note `meters.half` exists but is not exported\n"},
        {"an enum's", {{"main.pyco", "import lib { tone }\n\nmain :: function() tone {\n    return tone.low.next()\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:4 `next`\n  note `tone.next` exists but is not exported\n"},
        {"an instance's", {{"main.pyco", "import lib\n\nmain :: function() int {\n    held := lib.box[int] { .held = 2 }\n    return held.first()\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:5 `first`\n  note `box[int].first` exists but is not exported\n"},
        {"through `?.`", {{"main.pyco", "import lib\n\nmaybe :: function() ?lib.point {\n    return lib.point { .x = 3 }\n}\n\nmain :: function() int {\n    return maybe()?.sum() ?? 0\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:8 `sum`\n  note `point.sum` exists but is not exported\n"},
        {"not called", {{"main.pyco", "import lib\n\nmain :: function() int {\n    spot := lib.point { .x = 3 }\n    held := spot.sum\n    return 1\n}\n"}, {"lib.pyco", LIB}}, 2, "E0604 main.pyco:5 `sum`\n  note `point.sum` exists but is not exported\n"},
        // AQ710: what a type's name through its module still doesn't do.
        {"a struct from another value", {{"main.pyco", "import lib\n\nmain :: function() int {\n    return lib.point(3).x\n}\n"}, {"lib.pyco", LIB}}, 2, "E0607 main.pyco:4 `.point`\n"},
        {"a type's function", {{"main.pyco", "import lib\n\nmain :: function() int {\n    return lib.point.twice()\n}\n"}, {"lib.pyco", LIB}}, 2, "E0607 main.pyco:4 `lib.point`\n  note a type has no functions of its own in this version: a plain function does that\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void unsupported_modules_end_the_compilation(test::context_t *context)
{
    // A host's batch, its event and what a coroutine waits for end the compilation
    // `unsupported` where a script reaches one (plans/007-boundary 01 Q7), and so does a task's type; the status names
    // the first in path and source order. An import of the host's module ends nothing.
    struct case_t
    {
        program_file_t files[3];
        uint32_t count;
        const char *feature;
    };
    const case_t CASES[] = {
        {{{"main.pyco", "import test\n\nadd :: function(&mutable value int, step int) {\n    value += step\n}\n\nexport main :: function(&mutable values []int) {\n    test.run_batch(add, &mutable values, 1)\n}\n"}}, 1, "host_functions"},
        {{{"main.pyco", "import test\n\nmain :: function() {\n    test.happened(1)\n}\n"}}, 1, "events"},
        {{{"main.pyco", "import test\n\nmain :: function() {\n    wait := test.turns(1)\n}\n"}}, 1, "coroutines"},
        {{{"main.pyco", "import shapes\n\npending :: async[int]\n"}, {"shapes.pyco", "import math\n"}}, 2, "coroutines"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CASES); index++)
    {
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, CASES[index].files, CASES[index].count, nullptr, &compiled);
        bool right = lists_as(context, &compiled, "", CASES[index].files[0].text) && compiled.model.status == semantic::status_t::unsupported && same_text(semantic::feature_name(compiled.model.feature), CASES[index].feature);
        if (!right)
        {
            printf("`%s` ends %s\n", CASES[index].files[0].text, compiled.model.status == semantic::status_t::unsupported ? semantic::feature_name(compiled.model.feature).data : "supported");
            test::fail_at(context, __FILE__, __LINE__, CASES[index].files[0].text);
        }
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(CASES));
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
    snprintf(constant, sizeof(constant), "E2007 main.pyco:1 `main`\n%sE0206 main.pyco:1 `main`\n", note); // E0206 waits for every use
    const program_case_t PROGRAMS[] = {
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
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void the_model_names_its_entry(test::context_t *context)
{
    // The model's entry (06's Found 1) is the required entry's function when it can be called, and 0 when it is
    // missing, of another signature, async (M7's, its type the error type) or in error.
    struct entry_t
    {
        const char *text;
        bool named;
    };
    const entry_t ENTRIES[] = {
        {"main :: function() int {\n    return 1\n}\n", true},
        {"main :: function() (int, int) {\n    return 1, 2\n}\n", true},
        {"start :: function() int {\n    return 1\n}\n", false},
        {"main :: function(count int) int {\n    return count\n}\n", false},
        {"main :: async function() {\n}\n", false},
        {"main := 1\n", false},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ENTRIES); index++)
    {
        const program_file_t files[] = {{"main.pyco", ENTRIES[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        PYCO_SCRIPT_REQUIRE(context, compiled.checked);
        semantic::symbol_t entry = compiled.model.entry;
        bool named = entry._value != 0 && semantic::symbol(&compiled.model, entry).kind == semantic::symbol_kind_t::function &&
                     core::equal(core::text_of(&compiled.interner, semantic::symbol(&compiled.model, entry).name), core::text("main"));
        if (named != ENTRIES[index].named || (!ENTRIES[index].named && entry._value != 0))
        {
            test::fail_at(context, __FILE__, __LINE__, ENTRIES[index].text);
        }
        destroy_program(&compiled);
    }
}

void the_dump_shows_imports(test::context_t *context)
{
    // K6 for modules: an import's names are symbols of their file, a module name with the module it reaches and an
    // imported name with the definition it names; a use records the definition, and a qualified name's selector the
    // export, resolved as one.
    const program_file_t files[] = {{"main.pyco", "import shapes\nimport shapes { SIDE }\n\nAREA :: shapes.SIDE * SIDE\n"}, {"shapes.pyco", "export SIDE :: 4\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #57 constant AREA main.pyco 4:1-4:5 : untyped integer = 16
  #58 constant SIDE shapes.pyco 1:8-1:12 : untyped integer = 4 exported used 2
  #59 module_name shapes main.pyco 1:8-1:14 -> module shapes used 1
  #60 imported_name SIDE main.pyco 2:17-2:21 -> #58 used 1
module main
file main.pyco
(module 1:1-5:1
  (import 1:1-1:14
    (module_path 1:8-1:14
      (name shapes 1:8-1:14 -> #59 shapes)))
  (import 2:1-2:23
    (module_path 2:8-2:14
      (name shapes 2:8-2:14))
    (import_names 2:15-2:23
      (name SIDE 2:17-2:21 -> #60 SIDE)))
  (definition 4:1-4:27
    (name AREA 4:1-4:5 -> #57 AREA)
    (product 4:9-4:27 : untyped integer = 16
      (postfix 4:9-4:20 : untyped integer = 4
        (name shapes 4:9-4:15 -> #59 shapes)
        (selector .SIDE 4:15-4:20 -> #58 SIDE ~ export_name))
      * (name SIDE 4:23-4:27 -> #58 SIDE : untyped integer = 4))))
module shapes
file shapes.pyco
(module 1:1-2:1
  (definition export 1:1-1:17
    (name SIDE 1:8-1:12 -> #58 SIDE)
    (integer 4 1:16-1:17 : untyped integer = 4)))
status compiled
)dump";
    bool same = same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&out);
    destroy_program(&compiled);
}

void a_name_bound_once_records_the_first_import(test::context_t *context)
{
    // A name an earlier import of the module binds is bound once (04's AJ2): the later list's entry records the earlier
    // import's symbol, so its uses and its entry mean one thing, and the repetition is E1706 alone.
    const program_file_t files[] = {{"main.pyco", "import shapes { SIDE }\nimport shapes { SIDE }\n\nAREA :: SIDE\n"}, {"shapes.pyco", "export SIDE :: 4\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #57 constant AREA main.pyco 4:1-4:5 : untyped integer = 4
  #58 constant SIDE shapes.pyco 1:8-1:12 : untyped integer = 4 exported used 1
  #59 imported_name SIDE main.pyco 1:17-1:21 -> #58 used 1
module main
file main.pyco
(module 1:1-5:1
  (import 1:1-1:23
    (module_path 1:8-1:14
      (name shapes 1:8-1:14))
    (import_names 1:15-1:23
      (name SIDE 1:17-1:21 -> #59 SIDE)))
  (import 2:1-2:23
    (module_path 2:8-2:14
      (name shapes 2:8-2:14))
    (import_names 2:15-2:23
      (name SIDE 2:17-2:21 -> #59 SIDE)))
  (definition 4:1-4:13
    (name AREA 4:1-4:5 -> #57 AREA)
    (name SIDE 4:9-4:13 -> #58 SIDE : untyped integer = 4)))
module shapes
file shapes.pyco
(module 1:1-2:1
  (definition export 1:1-1:17
    (name SIDE 1:8-1:12 -> #58 SIDE)
    (integer 4 1:16-1:17 : untyped integer = 4)))
status failed
)dump";
    bool same = same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same && lists_as(context, &compiled, "E1706 main.pyco:2 `import shapes { SIDE }`\n", "bound once"));
    core::destroy(&out);
    destroy_program(&compiled);
}

void unused_imports_are_removed(test::context_t *context)
{
    // W1701 and W1702 (17), each with its machine fix: a qualified import's lines; a listed name with its comma, or
    // the import's lines when every name it lists is unused, so each fix is right alone. An import has no `_`
    // exemption.
    struct fix_t
    {
        const char *text;
        uint32_t diagnostic;
        code_t code;
        const char *fixed;
    };
    const fix_t FIXES[] = {
        {"import shapes\n\nmain :: function() int {\n    return 1\n}\n", 0, code_t::w1701, "machine `remove it`\n\nmain :: function() int {\n    return 1\n}\n"},
        {"import shapes as _forms\n\nmain :: function() int {\n    return 1\n}\n", 0, code_t::w1701, "machine `remove it`\n\nmain :: function() int {\n    return 1\n}\n"},
        {"import shapes { SIDE, OTHER }\n\nmain :: function() int {\n    return SIDE\n}\n", 0, code_t::w1702, "machine `remove it`\nimport shapes { SIDE }\n\nmain :: function() int {\n    return SIDE\n}\n"},
        {"import shapes { SIDE, OTHER }\n\nmain :: function() int {\n    return OTHER\n}\n", 0, code_t::w1702, "machine `remove it`\nimport shapes { OTHER }\n\nmain :: function() int {\n    return OTHER\n}\n"},
        {"import shapes { SIDE, OTHER, THIRD }\n\nmain :: function() int {\n    return SIDE + THIRD\n}\n", 0, code_t::w1702, "machine `remove it`\nimport shapes { SIDE, THIRD }\n\nmain :: function() int {\n    return SIDE + THIRD\n}\n"},
        {"import shapes { SIDE, OTHER }\n\nmain :: function() int {\n    return 1\n}\n", 0, code_t::w1702, "machine `remove it`\n\nmain :: function() int {\n    return 1\n}\n"},
        {"import shapes { SIDE, OTHER }\n\nmain :: function() int {\n    return 1\n}\n", 1, code_t::w1702, "machine `remove it`\n\nmain :: function() int {\n    return 1\n}\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FIXES); index++)
    {
        const program_file_t files[] = {{"main.pyco", FIXES[index].text}, {"shapes.pyco", "export SIDE :: 1\nexport OTHER :: 2\nexport THIRD :: 3\n"}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && FIXES[index].diagnostic < diagnostics::count(&compiled.diagnostics) &&
                     diagnostics::diagnostic(&compiled.diagnostics, FIXES[index].diagnostic).code == FIXES[index].code && fixed_text(&compiled, FIXES[index].diagnostic, &out) && same_text(core::view(&out), FIXES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", FIXES[index].text, static_cast<int>(out.bytes.count), out.bytes.data);
            lists_as(context, &compiled, "", FIXES[index].text);
            test::fail_at(context, __FILE__, __LINE__, FIXES[index].text);
        }
        core::destroy(&out);
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(FIXES));
}

void undefined_names_note_a_directorys_other_files(test::context_t *context)
{
    // E0202's note (17, 05 R11) for a name another file of a module's directory defines, when the module is that one
    // file: gfx.mesh, beside gfx/scale.pyco. The first file in path order names it. A file of the root's directory,
    // which is no module, and a file the program reads as a module of its own get none.
    const char *note = "  note `scaled` is defined in gfx/scale.pyco, another file of the directory gfx/; import `gfx` to use the directory as one module\n";
    static char in_a_body[512];
    static char at_the_module_level[512];
    snprintf(in_a_body, sizeof(in_a_body), "E0202 gfx/mesh.pyco:2 `scaled`\n%s", note);
    snprintf(at_the_module_level, sizeof(at_the_module_level), "E0202 gfx/mesh.pyco:1 `scaled`\n%s", note);
    const char *scale = "scaled :: function(id int, factor int) int {\n    return id * factor\n}\n";
    const program_case_t PROGRAMS[] = {
        {"17's", {{"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2)\n}\n"}, {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return scaled(id, 20)\n}\n"}, {"gfx/scale.pyco", scale}}, 3, in_a_body},
        {"at the module level", {{"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.X\n}\n"}, {"gfx/mesh.pyco", "export X :: scaled\n"}, {"gfx/scale.pyco", scale}}, 3, at_the_module_level},
        {"the first in path order",
         {{"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2)\n}\n"}, {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return scaled(id, 20)\n}\n"}, {"gfx/scale.pyco", scale}, {"gfx/zoom.pyco", scale}},
         4,
         in_a_body},
        {"a file of the root's directory", {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.load(2)\n}\n"}, {"shapes.pyco", "export load :: function(id int) int {\n    return scaled(id, 20)\n}\n"}, {"scale.pyco", scale}}, 3, "E0202 shapes.pyco:2 `scaled`\n"},
        {"a file the program reads",
         {{"main.pyco", "import gfx.mesh\nimport gfx.scale\n\nmain :: function() int {\n    return mesh.load_mesh(2) + scale.ONE\n}\n"}, {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return scaled(id, 20)\n}\n"}, {"gfx/scale.pyco", "export ONE :: 1\n\nscaled :: function(id int, factor int) int {\n    return id * factor\n}\n"}},
         3,
         "E0202 gfx/mesh.pyco:2 `scaled`\nW0203 gfx/scale.pyco:3 `scaled`\n"},
        {"another module's name", {{"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2) + scaled(1, 2)\n}\n"}, {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return id\n}\n"}, {"gfx/scale.pyco", scale}}, 3, "E0202 main.pyco:4 `scaled`\n"},
        {"a name no file defines", {{"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2)\n}\n"}, {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return zoomed(id, 20)\n}\n"}, {"gfx/scale.pyco", scale}}, 3, "E0202 gfx/mesh.pyco:2 `zoomed`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void siblings_are_read_only_for_a_note(test::context_t *context)
{
    // E0202's note reads a directory's other files only when it needs them, once per compilation (003-05-2's AL1): a
    // program with no E0202 reads no file it does not import, and two file modules of one directory, each with an
    // E0202 the note names, read each of the directory's other files once.
    const char *scale = "scaled :: function(id int, factor int) int {\n    return id * factor\n}\n";
    const program_file_t quiet[] = {
        {"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2)\n}\n"},
        {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return id\n}\n"},
        {"gfx/scale.pyco", scale},
        {"gfx/zoom.pyco", scale},
    };
    uint32_t quiet_reads[PYCO_SCRIPT_COUNT_OF(quiet)] = {};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, quiet, PYCO_SCRIPT_COUNT_OF(quiet), "main", &compiled, quiet_reads);
    PYCO_SCRIPT_CHECK(context, compiled.checked && compiled.model.status == semantic::status_t::compiled);
    PYCO_SCRIPT_CHECK_EQUAL(context, quiet_reads[0], 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, quiet_reads[1], 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, quiet_reads[2], 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, quiet_reads[3], 0u);
    destroy_program(&compiled);

    const program_file_t noted[] = {
        {"main.pyco", "import gfx.mesh\nimport gfx.light\n\nmain :: function() int {\n    return mesh.load_mesh(2) + light.load_light(3)\n}\n"},
        {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return scaled(id, 20)\n}\n"},
        {"gfx/light.pyco", "export load_light :: function(id int) int {\n    return scaled(id, 30)\n}\n"},
        {"gfx/scale.pyco", scale},
        {"gfx/zoom.pyco", scale},
    };
    uint32_t noted_reads[PYCO_SCRIPT_COUNT_OF(noted)] = {};
    compile_program(context->allocator, context->allocator, noted, PYCO_SCRIPT_COUNT_OF(noted), "main", &compiled, noted_reads);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    const char *note = "  note `scaled` is defined in gfx/scale.pyco, another file of the directory gfx/; import `gfx` to use the directory as one module\n";
    static char expected[640];
    snprintf(expected, sizeof(expected), "E0202 gfx/light.pyco:2 `scaled`\n%sE0202 gfx/mesh.pyco:2 `scaled`\n%s", note, note);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, expected, "two modules of one directory"));
    PYCO_SCRIPT_CHECK_EQUAL(context, noted_reads[3], 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, noted_reads[4], 1u);
    destroy_program(&compiled);
}

void renames_reach_other_modules(test::context_t *context)
{
    // An exported name's rename (02, 05 R11) edits every module that uses it: a selector, a selective import's entry
    // and that name's uses in its file. An `as` name's renames its uses in its file. A module path's E0207 has no fix,
    // since renaming a path renames a file. An exported name's new name is looked for in every module, so one another
    // module has makes the rename manual (003-05-2's AL4).
    struct rename_t
    {
        program_file_t files[2];
        code_t code;
        const char *fixed;
    };
    const rename_t RENAMES[] = {
        {{{"main.pyco", "import shapes\nimport shapes { getArea }\n\nmain :: function() int {\n    return shapes.getArea(2) + getArea(3)\n}\n"}, {"shapes.pyco", "export getArea :: function(side int) int {\n    return side * side\n}\n"}},
         code_t::e0207,
         "machine `rename it `get_area` at every use`\nexport get_area :: function(side int) int {\n    return side * side\n}\n# main.pyco\nimport shapes\nimport shapes { get_area }\n\nmain :: function() int {\n    return shapes.get_area(2) + get_area(3)\n}\n"},
        {{{"main.pyco", "import shapes as Forms\n\nmain :: function() int {\n    return Forms.SIDE + Forms.SIDE\n}\n"}, {"shapes.pyco", "export SIDE :: 1\n"}},
         code_t::e0207,
         "machine `rename it `forms` at every use`\nimport shapes as forms\n\nmain :: function() int {\n    return forms.SIDE + forms.SIDE\n}\n"},
        {{{"main.pyco", "import Shapes\n\nmain :: function() int {\n    return Shapes.SIDE\n}\n"}, {"Shapes.pyco", "export SIDE :: 1\n"}}, code_t::e0207, ""},
        {{{"main.pyco", "import shapes { Limit }\n\nLIMIT :: 1\n\nmain :: function() int {\n    return LIMIT + Limit\n}\n"}, {"shapes.pyco", "export Limit :: 3\n"}},
         code_t::e0206,
         "manual `rename it `LIMIT` at every use`\nexport LIMIT :: 3\n# main.pyco\nimport shapes { LIMIT }\n\nLIMIT :: 1\n\nmain :: function() int {\n    return LIMIT + LIMIT\n}\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RENAMES); index++)
    {
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, RENAMES[index].files, 2, "main", &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == RENAMES[index].code && fixed_text(&compiled, 0, &out) &&
                     same_text(core::view(&out), RENAMES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", RENAMES[index].files[0].text, static_cast<int>(out.bytes.count), out.bytes.data);
            lists_as(context, &compiled, "", RENAMES[index].files[0].text);
            test::fail_at(context, __FILE__, __LINE__, RENAMES[index].files[0].text);
        }
        core::destroy(&out);
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(RENAMES));
}

// A chain of `count` modules after main.pyco, each importing the next; the last imports the first when `closed`.
struct _chain_t
{
    core::string_builder_t bytes;
    core::array_t<program_file_t> files;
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
        kept = core::push(&chain->files, program_file_t{.path = chain->bytes.bytes.data + core::at(&offsets, 2 * index), .text = chain->bytes.bytes.data + core::at(&offsets, 2 * index + 1)});
    }
    core::destroy(&offsets);
    return kept;
}

void long_import_chains_resolve_on_their_own_stack(test::context_t *context)
{
    // The resolver keeps a queue of files and the import graph's walk its own stack (K3), so a chain of 3,000 modules
    // costs no native stack; closed into a cycle, it is one E1711 with a label on each of the other 2,999 imports.
    // Each import is unused, W1701 in every module without an error, which the case leaves to the warnings' cases.
    const uint32_t count = 3000;
    for (uint32_t closed = 0; closed < 2; closed++)
    {
        _chain_t chain = {};
        PYCO_SCRIPT_REQUIRE(context, _chain(context->allocator, count, closed != 0, &chain));
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, chain.files.data, chain.files.count, nullptr, &compiled);
        PYCO_SCRIPT_CHECK(context, compiled.checked && compiled.program.modules.count == count + 1);
        uint32_t reports = 0;
        uint32_t first_error = 0;
        for (uint32_t index = 0; index < diagnostics::count(&compiled.diagnostics); index++)
        {
            bool error = diagnostics::diagnostic(&compiled.diagnostics, index).severity == diagnostics::severity_t::error;
            first_error = error && reports == 0 ? index : first_error;
            reports += error;
        }
        if (closed == 0)
        {
            PYCO_SCRIPT_CHECK_EQUAL(context, reports, 0u);
        }
        else
        {
            PYCO_SCRIPT_REQUIRE(context, reports == 1);
            diagnostics::diagnostic_t cycle = diagnostics::diagnostic(&compiled.diagnostics, first_error);
            PYCO_SCRIPT_CHECK(context, cycle.code == code_t::e1711 && cycle.labels.count == count - 1);
            PYCO_SCRIPT_CHECK(context, same_text(source::file(&compiled.registry, source::position(&compiled.registry, cycle.range.start).file).path, "m0.pyco"));
        }
        destroy_program(&compiled);
        core::destroy(&chain.bytes);
        core::destroy(&chain.files);
    }
}

// Under a refusal sweep of the program's and the checker's allocator, `files` resolve and check either whole, with the
// same dump, or say they were refused, and leak nothing. A refusal reached never ends checked, so one swallowed shows
// (plans/003 10, AQ34's class).
static bool _resolver_sweep(test::context_t *context, const program_file_t *files, uint32_t count)
{
    compiled_program_t reference = {};
    compile_program(context->allocator, context->allocator, files, count, "main", &reference);
    bool clean = reference.checked;
    PYCO_SCRIPT_CHECK(context, clean);
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    clean = clean && semantic::dump(&reference.model, &reference.program, &reference.registry, &reference.interner, &expected);
    uint64_t fail_at = 1;
    for (; fail_at < 6000; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        compiled_program_t compiled = {};
        compile_program(context->allocator, core::allocator_of(&tracking), files, count, "main", &compiled);
        if (compiled.checked)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            clean = clean && semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out) && core::equal(core::view(&out), core::view(&expected));
            core::destroy(&out);
        }
        bool reached = fail_at <= core::allocation_count(&tracking);
        clean = clean && compiled.checked != reached;
        destroy_program(&compiled);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached || !clean)
        {
            break;
        }
    }
    core::destroy(&expected);
    destroy_program(&reference);
    return clean && fail_at > 10 && fail_at < 6000;
}

void resolver_refusal_is_reported(test::context_t *context)
{
    const program_file_t files[] = {
        {"main.pyco", "import gfx\nimport shapes { SIDE }\nimport physics\n\nAREA :: gfx.SCALE * SIDE\n"},
        {"gfx/scale.pyco", "export SCALE :: TEXTURE * 2\n"},
        {"gfx/texture.pyco", "TEXTURE :: 10\n"},
        {"shapes.pyco", "import main\n\nexport SIDE :: 4\n"},
    };
    PYCO_SCRIPT_CHECK(context, _resolver_sweep(context, files, PYCO_SCRIPT_COUNT_OF(files)));
    // E0202's note reads gfx/scale.pyco beside gfx.mesh, which holds a syntax error: its parse reports into a scratch
    // list, discarded, whose refusal must still end the check refused (AQ37).
    const program_file_t siblings[] = {
        {"main.pyco", "import gfx.mesh\n\nmain :: function() int {\n    return mesh.load_mesh(2)\n}\n"},
        {"gfx/mesh.pyco", "export load_mesh :: function(id int) int {\n    return scaled(id, 20)\n}\n"},
        {"gfx/scale.pyco", "scaled :: function(id int, f"},
    };
    PYCO_SCRIPT_CHECK(context, _resolver_sweep(context, siblings, PYCO_SCRIPT_COUNT_OF(siblings)));
}

// ---- the stack (K3) -------------------------------------------------------------------------------------------------

struct _stack_run_t
{
    const char *text;
    const allocator_t *allocator;
    bool checked;
};

static void _compile_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    const program_file_t files[] = {{"main.pyco", run->text}};
    compiled_program_t compiled = {};
    compile_program(run->allocator, run->allocator, files, 1, nullptr, &compiled);
    run->checked = compiled.checked;
    destroy_program(&compiled);
}

// How many bytes of stack resolving and checking `text` takes, its parse included, measured on a painted stack
// (test::stack_used).
static size_t _stack_used(test::context_t *context, const char *text)
{
    _stack_run_t run = {.text = text, .allocator = context->allocator, .checked = false};
    size_t used = test::stack_used(_compile_on_its_own_stack, &run, 16u << 20);
    return run.checked ? used : 0;
}

// The nesting limit's stack bound, a secondary thread's default on macOS (512 KiB), and the most a case allows of it
// (AQ427): past 90% it fails, so a pass that grows towards the bound is seen before it is at the edge.
constexpr size_t _STACK_BOUND = 512u * 1024u;
constexpr size_t _STACK_MOST = _STACK_BOUND / 10 * 9;

// A nesting shape of the checker's case: `count` levels of `prefix` around `middle`, closed by as many `suffix`es.
struct _nesting_shape_t
{
    const char *opening;
    const char *prefix;
    const char *middle;
    const char *suffix;
    const char *closing;
    uint32_t count;
};

static void _write_nesting(char *text, size_t size, const _nesting_shape_t &shape, uint32_t count)
{
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "%s", shape.opening));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.prefix));
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.middle));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.suffix));
    }
    snprintf(text + at, size - at, "%s", shape.closing);
}

void checker_stack_at_the_nesting_limit(test::context_t *context)
{
    // The checker's deepest constants and bodies, each at the parser's limit and past it: brackets, prefixes,
    // conversions, built-in calls, deliberate conversions and ternaries, every form whose checking recurses; and each
    // statement that holds a block, nested (05 R10), with blocks and an expression sharing the limit. The most a
    // compilation used, its parse included, is printed for the stage to record (K3), with what a level of its deepest
    // shape costs, measured between a quarter and a half of its count; and bounded by 90% of 512 KiB, a
    // secondary thread's default stack on macOS, in every build, sanitizers included (AQ427).
    static char text[16384];
    static char mixed[1024];
    uint32_t written = static_cast<uint32_t>(snprintf(mixed, sizeof(mixed), "x := "));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(mixed + written, sizeof(mixed) - written, "("));
    }
    written += static_cast<uint32_t>(snprintf(mixed + written, sizeof(mixed) - written, "1"));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(mixed + written, sizeof(mixed) - written, ")"));
    }
    snprintf(mixed + written, sizeof(mixed) - written, "\n");
    const char *constant = "X :: ";
    const char *body = "f :: function() {\n";
    const _nesting_shape_t shapes[] = {
        {constant, "(", "1", ")", "\n", 255},
        {constant, "- ", "1", "", "\n", 255},
        {constant, "~ ", "1", "", "\n", 255},
        {constant, "int(", "1", ")", "\n", 255},
        {constant, "abs(", "1", ")", "\n", 255},
        {constant, "min(1, ", "1", ")", "\n", 255},
        {constant, "saturating_convert[int](", "1", ")", "\n", 255},
        {constant, "if true then (", "1", ") else 2", "\n", 255},
        {constant, "1 + 2 * (", "1", ")", "\n", 255},
        {constant, "(", "1.0", ") * 2.0", "\n", 255},
        {constant, "(", "1", ")", "\n", 300},
        {body, "if true {\n", "x := 1\n", "}\n", "}\n", 254},
        {body, "while true {\n", "break\n", "}\n", "}\n", 254},
        {body, "for _ in 0 ..< 1 {\n", "x := 1\n", "}\n", "}\n", 254},
        {body, "defer {\n", "x := 1\n", "}\n", "}\n", 254},
        {body, "{\n", "x := 1\n", "}\n", "}\n", 254},
        {body, "if true {\n", mixed, "}\n", "}\n", 130},
        {body, "{\n", "x := 1\n", "}\n", "}\n", 300},
    };
    size_t most = 0;
    const _nesting_shape_t *deepest = &shapes[0];
    for (const _nesting_shape_t &shape : shapes)
    {
        _write_nesting(text, sizeof(text), shape, shape.count);
        size_t used = _stack_used(context, text);
        PYCO_SCRIPT_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = &shape;
        }
    }
    // A level's cost between a half and a quarter of the shape's count, both within the limit whatever the count.
    uint32_t half = deepest->count / 2;
    uint32_t quarter = deepest->count / 4;
    _write_nesting(text, sizeof(text), *deepest, half);
    size_t at_half = _stack_used(context, text);
    _write_nesting(text, sizeof(text), *deepest, quarter);
    size_t at_quarter = _stack_used(context, text);
    size_t level = at_quarter > 0 && at_half > at_quarter ? (at_half - at_quarter) / (half - quarter) : 0;
    printf("pyco-script-semantic-tests: a compilation's stack at the nesting limit is at most %zu bytes, %.1f%% of %zu, for `%s`, %zu bytes a level (between %u and %u levels)\n", most,
           100.0 * static_cast<double>(most) / _STACK_BOUND, _STACK_BOUND, deepest->prefix, level, quarter, half);
    PYCO_SCRIPT_CHECK(context, most > 0 && most <= _STACK_MOST);
}

// A chain of `links` checks each opened by a need inside the one before (plans/006-abstraction 04 R15): a field's
// length the walk reaches calls `f0`, whose body, `depth` levels down, calls `t1{}.m()`, a method its receiver's type
// decides, so its signature is made by need, nested, before the methods' phase; its result `[M1]int` needs `M1`, which
// calls `f1`, whose body is checked inside that need, and so on. What syntax names is not nested (R15 (1)): only the
// signatures are.
static void _write_need_chain(char *text, size_t size, uint32_t links, uint32_t depth, bool instances = false)
{
    // With `instances`, the last body asks for E9923's chain of 64 instances, each instance's field's type resolved
    // through a nested walk that no level counts, since E9923 bounds it (R15's second reading).
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "holder :: struct { cells [N]int }\nN :: f0()\n%s", instances ? "wide[T] :: struct { value T, next []wide[[]T] }\n" : ""));
    for (uint32_t link = 0; link <= links && at + 4096 < size; link++)
    {
        if (link > 0)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "t%u :: struct { y int }\nt%u.m :: function() [M%u]int {\nreturn [M%u]int{}\n}\nM%u :: f%u()\n", link, link, link, link, link, link));
        }
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "f%u :: function() int {\n", link));
        for (uint32_t level = 0; level < depth && (link < links || instances); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "if true {\n"));
        }
        if (link < links)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "_held := t%u{}.m()\n", link + 1));
        }
        else if (instances)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "_wide := wide[int]{ .value = 1 }\n"));
        }
        for (uint32_t level = 0; level < depth && (link < links || instances); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "}\n"));
        }
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "return 0\n}\n"));
    }
    snprintf(text + at, size - at, "main :: function() int {\n    return holder{}.cells.length()\n}\n");
}

// Whether `text` compiles with `code` among its reports.
static bool _reports_code(test::context_t *context, const char *text, const char *code)
{
    const program_file_t files[] = {{"main.pyco", text}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
    bool listed = program_listing(&compiled, &listing);
    size_t length = strlen(code);
    bool found = false;
    for (uint32_t at = 0; listed && at + length <= listing.bytes.count && !found; at++)
    {
        found = memcmp(listing.bytes.data + at, code, length) == 0;
    }
    core::destroy(&listing.bytes);
    destroy_program(&compiled);
    return found;
}

void nested_checks_share_the_nesting_limit(test::context_t *context)
{
    // R15 (K3's case, nested): checks opened by needs inside one another share E9907's 256 levels, each starting at its
    // need's level and the walk's frames between, so a chain of them at the limit, shallow links or deep ones, stays
    // within 90% of 512 KiB on every build; one past it is E9925, reported before its stack is spent. What a link's
    // walk frames cost in levels is printed, against the one figure the checker counts (_NEED_FRAMES, 16).
    static char text[262144];
    size_t most = 0;
    const uint32_t SHAPES[][2] = {{12, 0}, {6, 20}, {2, 100}, {40, 0}, {8, 40}};
    for (const auto &shape : SHAPES)
    {
        _write_need_chain(text, sizeof(text), shape[0], shape[1]);
        size_t used = _stack_used(context, text);
        PYCO_SCRIPT_CHECK(context, used > 0);
        most = used > most ? used : most;
    }
    // E9923's chain beneath the deepest chain of checks that fits: its 64 nested walks within the bound too.
    _write_need_chain(text, sizeof(text), 0, 0, true);
    size_t alone = _stack_used(context, text);
    _write_need_chain(text, sizeof(text), 0, 240, true);
    size_t deep = _stack_used(context, text);
    most = deep > most ? deep : most;
    most = alone > most ? alone : most;
    printf("pyco-script-semantic-tests: E9923's chain in a body 240 levels deep: %zu bytes, %.1f%% of %zu\n", deep, 100.0 * static_cast<double>(deep) / _STACK_BOUND, _STACK_BOUND);
    // E9923's chain asked for by a field's type 240 levels deep, its struct before the generic, so the field-types
    // phase meets the concrete chain before the generic's own instance (AQ472's question).
    uint32_t written = static_cast<uint32_t>(snprintf(text, sizeof(text), "holder :: struct { f "));
    for (uint32_t level = 0; level < 240; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "[]"));
    }
    snprintf(text + written, sizeof(text) - written, "wide[int] }\nwide[T] :: struct { value T, next []wide[[]T] }\nmain :: function() int {\n    return 0\n}\n");
    size_t typed = _stack_used(context, text);
    most = typed > most ? typed : most;
    printf("pyco-script-semantic-tests: E9923's chain under a field's type 240 levels deep: %zu bytes, %.1f%% of %zu\n", typed, 100.0 * static_cast<double>(typed) / _STACK_BOUND, _STACK_BOUND);
    // A finite chain no report stops (AQ472's text): `links` generics, each holding the next at its own argument, the
    // last holding it, their own instances typed with T at the field-types phase; the first instance at `int` asked for
    // 240 levels down in a body phase 13 checks, so each link is made beneath it.
    for (uint32_t links = 63; links <= 64; links++)
    {
        written = 0;
        for (uint32_t link = 1; link < links; link++)
        {
            written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "g%u[T] :: struct { next g%u[T] }\n", link, link + 1));
        }
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "g%u[T] :: struct { value T }\nmain :: function() int {\n", links));
        for (uint32_t level = 0; level < 240; level++)
        {
            written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
        }
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "_held := g1[int]{}\n"));
        for (uint32_t level = 0; level < 240; level++)
        {
            written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
        }
        snprintf(text + written, sizeof(text) - written, "return 0\n}\n");
        size_t finite = _stack_used(context, text);
        most = finite > most ? finite : most;
        printf("pyco-script-semantic-tests: a finite chain of %u generics asked 240 levels down at phase 13: %zu bytes, %.1f%% of %zu; E9923 %s\n", links, finite,
               100.0 * static_cast<double>(finite) / _STACK_BOUND, _STACK_BOUND, _reports_code(context, text, "E9923") ? "reported" : "not reported");
    }
    // A completion by need beneath deep nesting (AQ472's condition d): a body the walk checks early, 240 levels down,
    // asks for `outer[int]`, whose field's length `M` reads the default of `p1[int]`, which holds `p2[int]` by value,
    // and so on 64 deep: each completed on the drain's stack, never a link of native recursion.
    written = static_cast<uint32_t>(snprintf(text, sizeof(text), "holder :: struct { cells [N]int }\nN :: f0()\nf0 :: function() int {\n"));
    for (uint32_t level = 0; level < 240; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "_x := outer[int]{}\n"));
    for (uint32_t level = 0; level < 240; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "return 0\n}\nouter[T] :: struct { cells [M]T }\nM :: p1[int]{}.size\n"));
    for (uint32_t link = 1; link < 64; link++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "p%u[T] :: struct { next p%u[T], size int = 1 }\n", link, link + 1));
    }
    snprintf(text + written, sizeof(text) - written, "p64[T] :: struct { value T, size int = 1 }\nmain :: function() int {\n    return holder{}.cells.length()\n}\n");
    size_t needed = _stack_used(context, text);
    most = needed > most ? needed : most;
    printf("pyco-script-semantic-tests: 64 instances by value completed by need beneath a body 240 levels deep: %zu bytes, %.1f%% of %zu\n", needed,
           100.0 * static_cast<double>(needed) / _STACK_BOUND, _STACK_BOUND);
    _write_need_chain(text, sizeof(text), 12, 0, true);
    size_t chained = _stack_used(context, text);
    PYCO_SCRIPT_CHECK(context, chained > 0);
    most = chained > most ? chained : most;
    // A link's cost: twice the links, shallow, against the once.
    _write_need_chain(text, sizeof(text), 6, 0);
    size_t six = _stack_used(context, text);
    _write_need_chain(text, sizeof(text), 12, 0);
    size_t twelve = _stack_used(context, text);
    size_t link = twelve > six ? (twelve - six) / 6 : 0;
    printf("pyco-script-semantic-tests: nested checks at the nesting limit take at most %zu bytes, %.1f%% of %zu; a shallow link %zu bytes; E9923's chain beneath them %zu bytes, alone %zu\n", most,
           100.0 * static_cast<double>(most) / _STACK_BOUND, _STACK_BOUND, link, chained, alone);
    PYCO_SCRIPT_CHECK(context, most > 0 && most <= _STACK_MOST);
    // K3 with a run (plans/006-abstraction 04 R18): a constant's run at a need opened 100 levels down, its closure's
    // one function's body 120 levels deep within it, so the two share the limit (R15), checked, declared, built,
    // verified, generated and run there; and a run's value nested at the bound, 255 levels, read back and through every
    // later walk (the checker's folds, the builder's constant, codegen's, the bytecode verifier's), each within the
    // same bound.
    written = static_cast<uint32_t>(snprintf(text, sizeof(text), "holder :: struct { cells [N]int }\nN :: f0()\nf0 :: function() int {\n"));
    for (uint32_t level = 0; level < 100; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "_held := t1{}.m()\n"));
    for (uint32_t level = 0; level < 100; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "return 0\n}\nt1 :: struct { y int }\nt1.m :: function() [M1]int {\nreturn [M1]int{}\n}\nM1 :: deep()\ndeep :: function() int {\n"));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "return 2\n"));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
    }
    snprintf(text + written, sizeof(text) - written, "return 0\n}\nmain :: function() int {\n    return holder{}.cells.length()\n}\n");
    size_t ran = _stack_used(context, text);
    PYCO_SCRIPT_CHECK(context, ran > 0 && ran <= _STACK_MOST && !_reports_code(context, text, "E99"));
    snprintf(text, sizeof(text),
             "node :: struct { kids []node }\n\ngrow :: function(times int) node {\n    made := node{}\n    for _ in 0 ..< times {\n        made = node{ .kids = [made] }\n    }\n    return made\n}\n\nTREE :: grow(127)\n\n"
             "main :: function() int {\n    return TREE.kids.length()\n}\n");
    size_t valued = _stack_used(context, text);
    PYCO_SCRIPT_CHECK(context, valued > 0 && valued <= _STACK_MOST && !_reports_code(context, text, "E99"));
    printf("pyco-script-semantic-tests: a run at a need 100 levels down, its function's body 120 levels deep: %zu bytes, %.1f%% of %zu; a run's value 255 levels deep read through every walk: %zu bytes, "
           "%.1f%%\n",
           ran, 100.0 * static_cast<double>(ran) / _STACK_BOUND, _STACK_BOUND, valued, 100.0 * static_cast<double>(valued) / _STACK_BOUND);
    // K3 with a body's own constant (R20): its run starts at its place's level, 100 levels down a body phase 13
    // opened, and its function's body is 120 deep, so the two share the limit.
    written = static_cast<uint32_t>(snprintf(text, sizeof(text), "f0 :: function() int {\n"));
    for (uint32_t level = 0; level < 100; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "K :: deep()\n_k := K\n"));
    for (uint32_t level = 0; level < 100; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "return 0\n}\ndeep :: function() int {\n"));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "if true {\n"));
    }
    written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "return 2\n"));
    for (uint32_t level = 0; level < 120; level++)
    {
        written += static_cast<uint32_t>(snprintf(text + written, sizeof(text) - written, "}\n"));
    }
    snprintf(text + written, sizeof(text) - written, "return 0\n}\nmain :: function() int {\n    return f0()\n}\n");
    size_t owned = _stack_used(context, text);
    PYCO_SCRIPT_CHECK(context, owned > 0 && owned <= _STACK_MOST && !_reports_code(context, text, "E99"));
    printf("pyco-script-semantic-tests: a body's own constant 100 levels down, its function's body 120 levels deep: %zu bytes, %.1f%% of %zu\n", owned, 100.0 * static_cast<double>(owned) / _STACK_BOUND,
           _STACK_BOUND);
    // Twelve shallow links fit 256 levels at 16 a link's frames; forty do not.
    _write_need_chain(text, sizeof(text), 12, 0);
    PYCO_SCRIPT_CHECK(context, !_reports_code(context, text, "E9925"));
    _write_need_chain(text, sizeof(text), 40, 0);
    const program_file_t files[] = {{"main.pyco", text}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "E9925 main.pyco:130 `t15{}.m()`\n  note while computing `y`\nE9925 main.pyco:274 `t31{}.m()`\n  note while computing `y`\n", "forty links"));
    destroy_program(&compiled);
}
