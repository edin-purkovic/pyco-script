// tests/ir/programs.cpp - programs in memory for the IR suite's cases (programs.h).

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco;

static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    const built_program_t *built = static_cast<const built_program_t *>(user_data);
    for (uint32_t index = 0; index < built->count; index++)
    {
        core::string_view_t path = core::text(built->files[index].path);
        uint32_t start = directory.length > 0 ? directory.length + 1 : 0;
        bool inside = directory.length == 0 || (path.length > start && core::starts_with(path, directory) && path.data[directory.length] == '/');
        uint32_t slash = 0;
        if (inside && !core::find(core::slice(path, start, path.length), core::text("/"), &slash) && !core::push(paths, path))
        {
            return false;
        }
    }
    return true;
}

static bool _read(void *user_data, core::string_view_t path, core::string_view_t *text)
{
    const built_program_t *built = static_cast<const built_program_t *>(user_data);
    for (uint32_t index = 0; index < built->count; index++)
    {
        if (core::equal(core::text(built->files[index].path), path))
        {
            *text = core::text(built->files[index].text);
            return true;
        }
    }
    return false;
}

static bool _is_host_module(void *user_data, core::string_view_t path)
{
    PYCO_UNUSED(user_data);
    return core::equal(path, core::text("test"));
}

void build_program(const allocator_t *allocator, const ir_file_t *files, uint32_t count, bool entry, built_program_t *built)
{
    *built = {
        .files = files,
        .count = count,
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator},
        .program = {.allocator = allocator},
        .model = {.allocator = allocator},
        .ir = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1},
        .compiled = false,
        .built = false,
        .violation = {.bytes = {.allocator = allocator}},
    };
    semantic::resolver_source_t source = {.user_data = built, .list = _list, .read = _read, .is_host_module = _is_host_module};
    semantic::check_options_t options = {.required_entry = entry ? core::text("main") : core::string_view_t{}};
    bool kept = semantic::resolve(source, core::text("main.pyco"), &built->registry, &built->interner, &built->diagnostics, &built->program) &&
                semantic::check(&built->program, &built->registry, &built->interner, &built->diagnostics, &built->model, options);
    built->compiled = kept && built->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&built->diagnostics);
    bool constructed = built->compiled && ir::build_program(&built->model, &built->program, &built->registry, &built->diagnostics, &built->ir);
    kept = kept && diagnostics::finish(&built->diagnostics, &built->registry);
    built->built = constructed && kept;
    for (uint32_t function = 0; function < built->ir.functions.count && built->built; function++)
    {
        built->built = !built->ir.functions.data[function].built || ir::verify(&built->ir, function, &built->violation);
    }
    // The resolver read the rows; the registry keeps their texts, which are the caller's.
    built->files = nullptr;
    built->count = 0;
}

void build_text(const allocator_t *allocator, const char *text, built_program_t *built)
{
    const ir_file_t file = {"main.pyco", text};
    build_program(allocator, &file, 1, true, built);
}

void destroy(built_program_t *built)
{
    core::destroy(&built->violation.bytes);
    ir::destroy(&built->ir);
    semantic::destroy(&built->model);
    semantic::destroy(&built->program);
    diagnostics::destroy(&built->diagnostics);
    core::destroy(&built->interner);
    source::destroy(&built->registry);
}

bool ir_dump(const built_program_t *built, core::string_builder_t *out)
{
    return ir::dump(&built->ir, &built->model, &built->interner, &built->registry, out);
}

static bool _same(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

bool dumps_as(test::context_t *context, const built_program_t *built, const char *expected, const char *name)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = built->built && ir_dump(built, &out) && _same(core::view(&out), expected);
    if (!same)
    {
        printf("%s: %s%.*s\n", name, built->built ? "the dump is:\n" : "not built: ", static_cast<int>(built->built ? out.bytes.count : built->violation.bytes.count), built->built ? out.bytes.data : built->violation.bytes.data);
    }
    core::destroy(&out.bytes);
    return same;
}

bool run_text(test::context_t *context, const built_program_t *built, const interpreter::limits_t &limits, core::string_builder_t *out)
{
    if (!built->built || built->ir.entry < 0)
    {
        return core::append(out, core::text("not built: ")) && core::append(out, core::view(&built->violation));
    }
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    interpreter::ran_t ran = interpreter::run(&built->ir, static_cast<uint32_t>(built->ir.entry), {.data = nullptr, .count = 0}, limits, &outcome);
    bool written = ran == interpreter::ran_t::ran;
    if (written && outcome.trap == ir::trap_t::none)
    {
        written = core::append(out, core::text("returned"));
        for (uint32_t index = 0; index < outcome.results.count && written; index++)
        {
            uint64_t bits = outcome.results.data[index];
            ir::type_t type = outcome.types.data[index];
            written = core::append(out, core::text(index == 0 ? " " : ", "));
            if (ir::same(type, ir::TYPE_BOOL))
            {
                written = written && core::append(out, core::text(bits ? "true" : "false"));
            }
            else if (ir::is_float(type))
            {
                written = written && (ir::same(type, ir::TYPE_FLOAT32) ? core::append_float(out, core::float32_of(static_cast<uint32_t>(bits))) : core::append_float(out, core::float64_of(bits)));
            }
            else
            {
                written = written && (ir::is_signed(type) ? core::append_integer(out, static_cast<int64_t>(bits)) : core::append_unsigned(out, bits));
            }
        }
    }
    else if (written)
    {
        source::position_t position = source::position(&built->registry, outcome.range.start);
        written = core::append(out, core::text("trapped with ")) && core::append(out, ir::trap_name(outcome.trap)) && core::append(out, core::text(" at ")) && core::append_unsigned(out, position.line) &&
                  core::append_byte(out, ':') && core::append_unsigned(out, position.column);
    }
    else
    {
        written = core::append(out, core::text(ran == interpreter::ran_t::refused ? "refused" : "reached an unbuilt function"));
    }
    interpreter::destroy(&outcome);
    return written;
}

bool runs_as(test::context_t *context, const char *text, const interpreter::limits_t &limits, const char *expected, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = run_text(context, &built, limits, &out) && _same(core::view(&out), expected);
    if (!same)
    {
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        PYCO_UNUSED(listing(&built, &shown));
        printf("%s: %.*s\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data, static_cast<int>(shown.bytes.count), shown.bytes.data);
        core::destroy(&shown.bytes);
    }
    core::destroy(&out.bytes);
    destroy(&built);
    return same;
}

bool runs_as(test::context_t *context, const char *text, const char *expected, const char *name)
{
    return runs_as(context, text, {.recursion_limit = 1000, .step_budget = 1000000}, expected, name);
}

bool listing(const built_program_t *built, core::string_builder_t *out)
{
    bool written = true;
    for (uint32_t index = 0; index < diagnostics::count(&built->diagnostics) && written; index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&built->diagnostics, index);
        source::position_t position = source::position(&built->registry, shown.range.start);
        written = core::append(out, diagnostics::code_text(shown.code)) && core::append_byte(out, ' ') && core::append(out, source::file(&built->registry, position.file).path) && core::append_byte(out, ' ') &&
                  core::append_unsigned(out, position.line) && core::append_byte(out, ':') && core::append_unsigned(out, position.column) && core::append_byte(out, '\n');
    }
    return written;
}
