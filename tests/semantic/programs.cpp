// tests/semantic/programs.cpp - programs of files in memory (programs.h): a source over them for the standard
// resolver, the compilation with its required entry point, and what a case reads back of it.

#include "programs.h"

#include "accounting.h"

#include <pyco-script/src/compile_time/compile_time.h>

#include <stdio.h>

using namespace pyco_script;

static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    const memory_source_t *memory = static_cast<const memory_source_t *>(user_data);
    const uint32_t *first = core::find(&memory->first_in, directory);
    for (uint32_t file = first ? *first : 0; file != 0; file = memory->next_in.data[file - 1])
    {
        if (!core::push(paths, core::text(memory->files[file - 1].path)))
        {
            return false;
        }
    }
    return true;
}

static bool _read(void *user_data, core::string_view_t path, core::string_view_t *text)
{
    memory_source_t *memory = static_cast<memory_source_t *>(user_data);
    const uint32_t *found = core::find(&memory->by_path, path);
    if (!found)
    {
        return false;
    }
    if (memory->reads)
    {
        memory->reads[*found]++;
    }
    *text = core::text(memory->files[*found].text);
    return true;
}

// The source's index: each file by its path, and each `.pyco` file in its directory's chain, in the order given. False
// when the allocator refuses.
static bool _index(memory_source_t *memory)
{
    if (!core::resize(&memory->next_in, memory->count))
    {
        return false;
    }
    for (uint32_t index = memory->count; index > 0; index--)
    {
        core::string_view_t path = core::text(memory->files[index - 1].path);
        if (!core::insert(&memory->by_path, path, index - 1))
        {
            return false;
        }
        if (!core::ends_with(path, core::text(".pyco")))
        {
            continue;
        }
        uint32_t slash = path.length;
        while (slash > 0 && path.data[slash - 1] != '/')
        {
            slash--;
        }
        core::string_view_t directory = core::slice(path, 0, slash > 0 ? slash - 1 : 0);
        const uint32_t *first = core::find(&memory->first_in, directory);
        memory->next_in.data[index - 1] = first ? *first : 0;
        if (!core::insert(&memory->first_in, directory, index))
        {
            return false;
        }
    }
    return true;
}

// The runner's test host declares one module, `test` (README "The runner's test host"), and a case may add one.
static bool _is_host_module(void *user_data, core::string_view_t path)
{
    const memory_source_t *memory = static_cast<const memory_source_t *>(user_data);
    return core::equal(path, core::text("test")) || (memory->host && core::equal(path, core::text(memory->host)));
}

static void _compile(const allocator_t *allocator, const allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, const char *host, compiled_program_t *compiled, uint32_t *reads, bool plant,
                     const codegen::grown_options_t &grown, grown_counts_t *counts, bool open = false)
{
    *compiled = {
        .memory = {.files = files, .count = count, .host = host, .reads = reads, .by_path = {.allocator = allocator}, .first_in = {.allocator = allocator}, .next_in = {.allocator = allocator}},
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator, .count_maximum = open ? UINT32_MAX : 0, .text_maximum = open ? UINT64_MAX : 0},
        .program = {.allocator = checker_allocator},
        .model = {.allocator = checker_allocator},
        .resolved = false,
        .checked = false,
        .resolve_ticks = 0,
        .check_ticks = 0,
    };
    semantic::resolver_source_t source = {.user_data = &compiled->memory, .list = _list, .read = _read, .is_host_module = _is_host_module};
    clock_t started = clock();
    compiled->resolved = _index(&compiled->memory) && semantic::resolve(source, core::text("main.pyco"), &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->program);
    compiled->resolve_ticks = clock() - started;
    // A constant's run, as every driver of the check gives one (plans/006-abstraction 04 R18), from the checker's
    // allocator, which a refusal case fails.
    compile_time::state_t running = compile_time::state(checker_allocator, &compiled->program, &compiled->registry, 0, grown, compile_time::TEST_STEPS);
    semantic::check_options_t options = {.required_entry = entry ? core::text(entry) : core::string_view_t{}, .plant_instance_report = plant, .runner = compile_time::runner(&running)};
    started = clock();
    compiled->checked = compiled->resolved && semantic::check(&compiled->program, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->model, options) &&
                        diagnostics::finish(&compiled->diagnostics, &compiled->registry);
    if (counts != nullptr)
    {
        *counts = {.functions = running.program_made ? running.ir.functions.count : 0, .laid_out = 0, .extended = 0};
        compile_time::growths(&running, &counts->laid_out, &counts->extended);
    }
    compile_time::destroy(&running);
    compiled->check_ticks = clock() - started;
}

void compile_hosted(const allocator_t *allocator, const allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, const char *host, compiled_program_t *compiled, uint32_t *reads, bool plant)
{
    // Every growth's verification held equal to one from nothing (plans/006-abstraction 04 R19).
    _compile(allocator, checker_allocator, files, count, entry, host, compiled, reads, plant, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, nullptr);
}

void compile_grown(const allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, const codegen::grown_options_t &options, compiled_program_t *compiled, grown_counts_t *counts)
{
    _compile(allocator, allocator, files, count, entry, nullptr, compiled, nullptr, false, options, counts);
}

void compile_open(const allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled)
{
    _compile(allocator, allocator, files, count, entry, nullptr, compiled, nullptr, false, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, nullptr, true);
}

void compile_program(const allocator_t *allocator, const allocator_t *checker_allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled, uint32_t *reads)
{
    compile_hosted(allocator, checker_allocator, files, count, entry, nullptr, compiled, reads);
}

void compile_planted(const allocator_t *allocator, const program_file_t *files, uint32_t count, const char *entry, compiled_program_t *compiled)
{
    compile_hosted(allocator, allocator, files, count, entry, nullptr, compiled, nullptr, true);
}

void destroy_program(compiled_program_t *compiled)
{
    core::destroy(&compiled->memory.by_path);
    core::destroy(&compiled->memory.first_in);
    core::destroy(&compiled->memory.next_in);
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
    // V3: a program that compiled with no error reported holds none (AQ166: a struct's array field, erroneous with
    // nothing reported, passed this suite's listing).
    bool accounted = !compiled->checked || errors_accounted_for(&compiled->model);
    if (!accounted)
    {
        // AQ278: the net's own verdict named as it is, so a `faulted` compile does not read as one built from.
        bool faulted = compiled->model.status == semantic::status_t::faulted;
        compiled->model.run_faulted ? printf("`%s`: a constant's run faulted\n", name) : printf("`%s` ends `%s` with no error reported, and its model holds the error type or an erroneous symbol: an error went unreported (V3)\n", name, faulted ? "faulted" : "compiled");
    }
    core::destroy(&out);
    return same && accounted;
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
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, count);
}

// `file`'s text with the edits of `fix` that fall in it applied, in the order of their places; false when it could not
// be written. The edits never overlap.
static bool _apply(const diagnostics::fix_t &fix, const source::file_t &file, core::string_builder_t *out)
{
    core::array_t<bool> taken = {.allocator = out->bytes.allocator};
    bool written = core::resize(&taken, fix.edits.count);
    uint32_t cursor = 0;
    while (written)
    {
        uint32_t next = UINT32_MAX;
        for (uint32_t edit = 0; edit < fix.edits.count; edit++)
        {
            uint32_t start = fix.edits.data[edit].range.start._value;
            bool inside = start >= file.base && start <= file.base + file.text.length;
            if (inside && !core::at(&taken, edit) && (next == UINT32_MAX || start < fix.edits.data[next].range.start._value))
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
        core::at(&taken, next) = true;
    }
    core::destroy(&taken);
    return written;
}

// A diagnostic's fixes, each as its kind and message, then its file's text with the fix's edits applied, and then each
// other file the fix edits, after a `# path` line.
bool fixed_text(const compiled_program_t *compiled, uint32_t index, core::string_builder_t *out)
{
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled->diagnostics, index);
    uint32_t own = source::position(&compiled->registry, shown.range.start).file;
    bool written = true;
    for (uint32_t fix_index = 0; fix_index < shown.fixes.count && written; fix_index++)
    {
        const diagnostics::fix_t &fix = shown.fixes.data[fix_index];
        written = core::append(out, fix.applicability == diagnostics::applicability_t::machine ? core::text("machine `") : core::text("manual `")) && core::append(out, fix.message) && core::append(out, core::text("`\n"));
        written = written && _apply(fix, source::file(&compiled->registry, own), out);
        for (uint32_t file = 0; file < source::file_count(&compiled->registry) && written; file++)
        {
            const source::file_t &other = source::file(&compiled->registry, file);
            bool edited = false;
            for (uint32_t edit = 0; edit < fix.edits.count && !edited; edit++)
            {
                uint32_t start = fix.edits.data[edit].range.start._value;
                edited = file != own && start >= other.base && start <= other.base + other.text.length;
            }
            written = !edited || (core::append(out, core::text("# ")) && core::append(out, other.path) && core::append_byte(out, '\n') && _apply(fix, other, out));
        }
    }
    return written;
}
