// tests/semantic/programs.cpp - programs of files in memory (programs.h): a source over them for the standard
// resolver, the compilation with its required entry point, and what a case reads back of it.

#include "programs.h"

#include <stdio.h>

using namespace pyco;

static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    const memory_source_t *memory = static_cast<const memory_source_t *>(user_data);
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
    const memory_source_t *memory = static_cast<const memory_source_t *>(user_data);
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
    const memory_source_t *memory = static_cast<const memory_source_t *>(user_data);
    return core::equal(path, core::text("test")) || (memory->host && core::equal(path, core::text(memory->host)));
}

void compile_hosted(const allocator_t *allocator, const allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, const char *host, compiled_program_t *compiled)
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

void compile_program(const allocator_t *allocator, const allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled)
{
    compile_hosted(allocator, checker_allocator, files, count, entry, nullptr, compiled);
}

void destroy_program(compiled_program_t *compiled)
{
    semantic::destroy(&compiled->model);
    semantic::destroy(&compiled->program);
    diagnostics::destroy(&compiled->diagnostics);
    core::destroy(&compiled->interner);
    source::destroy(&compiled->registry);
}

bool same_text(core::string_view_t text, const char *expected)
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
bool program_listing(const compiled_program_t *compiled, core::string_builder_t *out)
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

bool lists_as(test::context_t *context, const compiled_program_t *compiled, const char *expected, const char *name)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = compiled->checked && program_listing(compiled, &out) && same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the diagnostics of `%s` are:\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// The program's modules as `main: main.pyco | gfx: gfx/mesh.pyco gfx/scale.pyco`.
bool modules_are(test::context_t *context, const compiled_program_t *compiled, const char *expected)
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
    bool same = written && same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the modules are: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

// Whether every file's module in the registry is its module's index in the program (semantic.h), which diagnostics'
// rules about a module go by.
bool registry_agrees(const compiled_program_t *compiled)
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
bool value_is(test::context_t *context, const compiled_program_t *compiled, const char *name, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = false;
    for (uint32_t index = compiled->model.first_declared; index < compiled->model.symbols.count && !written; index++)
    {
        const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, {index});
        if (row.kind == semantic::symbol_kind_t::constant && same_text(core::text_of(&compiled->interner, row.name), name))
        {
            written = row.value._value != 0 && semantic::append_constant(&out, &compiled->model, row.value);
        }
    }
    bool same = written && same_text(core::view(&out), expected);
    if (!same)
    {
        printf("`%s` is: %.*s\n", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

void run_programs(test::context_t *context, const program_case_t *programs, uint32_t count, const char *entry, const char *file, int32_t line)
{
    uint32_t rows = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        const program_case_t &program = programs[index];
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, program.files, program.count, entry, &compiled);
        if (!lists_as(context, &compiled, program.listing, program.name))
        {
            test::fail_at(context, file, line, program.name);
        }
        destroy_program(&compiled);
        rows++;
    }
    PYCO_CHECK_EQUAL(context, rows, count);
}

// A diagnostic's fixes, each as its kind and message, then its file's text with the fix's edits applied.
bool fixed_text(const compiled_program_t *compiled, uint32_t index, core::string_builder_t *out)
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
