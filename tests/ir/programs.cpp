// tests/ir/programs.cpp - programs in memory for the IR suite's cases (programs.h).

#include "programs.h"

#include "test_host/test_host.h"

#include <pyco-script/src/compile_time/compile_time.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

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

void compile_program(const allocator_t *allocator, const allocator_t *ir_allocator, const ir_file_t *files, uint32_t count, bool entry, built_program_t *built, const host::declarations_t *host)
{
    *built = {
        .files = files,
        .count = count,
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator},
        .program = {.allocator = allocator},
        .model = {.allocator = allocator},
        .ir = {.allocator = ir_allocator, .functions = {.allocator = ir_allocator}, .types = {.allocator = ir_allocator}, .modes = {.allocator = ir_allocator}, .module_paths = {.allocator = ir_allocator}, ._by_symbol = {.allocator = ir_allocator}, .entry = -1},
        .constant_steps = 0,
        .compiled = false,
        .built = false,
        .violation = {.bytes = {.allocator = allocator}},
        .plain = {.allocator = ir_allocator},
        .plain_count = 0,
    };
    semantic::resolver_source_t source = {.user_data = built, .list = _list, .read = _read, .host = host != nullptr ? host : test_host::declarations()};
    // A constant's run, as every driver of the check gives one (plans/006-abstraction 04 R18).
    compile_time::state_t running = compile_time::state(allocator, &built->program, &built->registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
    semantic::check_options_t options = {.expected = {test_host::MAIN, entry ? 1u : 0u}, .runner = compile_time::runner(&running)};
    bool kept = semantic::resolve(source, core::text("main.pyco"), &built->registry, &built->interner, &built->diagnostics, &built->program) &&
                semantic::check(&built->program, &built->registry, &built->interner, &built->diagnostics, &built->model, options);
    built->constant_steps = running.steps_run;
    compile_time::destroy(&running);
    built->compiled = kept && built->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&built->diagnostics);
    // The resolver read the rows; the registry keeps their texts, which are the caller's.
    built->files = nullptr;
    built->count = 0;
}

bool build_ir(built_program_t *built)
{
    bool constructed = built->compiled && ir::build_program(&built->model, &built->program, &built->registry, &built->diagnostics, &built->ir, {.map_seed = 0, .whole_limits = built->whole_limits, .unlisted = !built->listed}) == ir::built_t::built;
    // E9908 is the builder's, reported before the list is finished.
    bool kept = diagnostics::finish(&built->diagnostics, &built->registry);
    return kept && !built->model.run_faulted && (!built->compiled || constructed);
}

static void _build(const allocator_t *allocator, const ir_file_t *files, uint32_t count, bool entry, const ir::whole_limits_t &limits, built_program_t *built, const host::declarations_t *host = nullptr)
{
    compile_program(allocator, allocator, files, count, entry, built, host);
    built->whole_limits = limits;
    built->built = build_ir(built) && built->compiled;
    built->built = built->built && ir::verify_program(&built->ir, &built->violation) == ir::verified_t::held;
    for (uint32_t function = 0; function < built->ir.functions.count && built->built; function++)
    {
        built->built = !built->ir.functions.data[function].built || ir::verify(&built->ir, function, &built->violation) == ir::verified_t::held;
    }
}

void build_program(const allocator_t *allocator, const ir_file_t *files, uint32_t count, bool entry, built_program_t *built, const ir::whole_limits_t &limits, const host::declarations_t *host)
{
    _build(allocator, files, count, entry, limits, built, host);
}

void build_text(const allocator_t *allocator, const char *text, built_program_t *built, const ir::whole_limits_t &limits)
{
    const ir_file_t file = {"main.pyco", text};
    _build(allocator, &file, 1, true, limits, built);
}

void build_hosted(const allocator_t *allocator, const ir_file_t *files, uint32_t count, const host::declarations_t *host, built_program_t *built)
{
    _build(allocator, files, count, true, {}, built, host);
}

void destroy(built_program_t *built)
{
    for (uint32_t function = 0; function < built->plain_count; function++)
    {
        ir::_destroy_body(&built->plain.data[function]);
    }
    core::destroy(&built->plain);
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

// A scalar's bits as 03 writes them.
static bool _scalar(core::string_builder_t *out, uint64_t bits, ir::type_t type)
{
    if (ir::same(type, ir::TYPE_BOOL))
    {
        return core::append(out, core::text(bits ? "true" : "false"));
    }
    if (ir::is_float(type))
    {
        return ir::same(type, ir::TYPE_FLOAT32) ? core::append_float(out, core::float32_of(static_cast<uint32_t>(bits))) : core::append_float(out, core::float64_of(bits));
    }
    return ir::is_signed(type) ? core::append_integer(out, static_cast<int64_t>(bits)) : core::append_unsigned(out, bits);
}

// A struct's scalars from `*leaf` on, as `point { 1, 2 }`, a field of a struct in braces of its own (the suite's own
// form, by position; the runner writes 10's), a string its bytes in quotes and an array its elements in brackets, on a
// stack of the struct and its next field. An array, `[1, 2]` or `[]int{}` (005/06), is a frame of the same stack: its
// leaf its elements' first in the outcome's elements above their count, each element's leaves there, its element's
// leaf count apart, read through a cursor of its own, so no array or record nested in one calls back in (AQ231).
static bool _structure(const built_program_t *built, core::string_builder_t *out, ir::type_t type, const interpreter::outcome_t *outcome, core::view_t<const uint64_t> leaves, uint32_t *leaf)
{
    struct open_t
    {
        ir::type_t type;
        uint32_t next;
        uint32_t cursor; // the cursor it reads its leaves through: the results', or an array element's
        uint32_t first;  // an array's: its first element's leaf in the elements, its length, and the cursors below
        uint32_t length; // its elements'
        uint32_t below;
    };
    // Where a frame's leaves are read: `leaves` at `*leaf`, or an array's element at its leaves in the elements.
    struct cursor_t
    {
        core::view_t<const uint64_t> leaves;
        uint32_t at;
    };
    core::view_t<const uint64_t> elements = core::view(&outcome->elements);
    core::array_t<open_t> open = {.allocator = outcome->allocator};
    core::array_t<cursor_t> cursors = {.allocator = outcome->allocator};
    bool written = core::push(&cursors, {.leaves = leaves, .at = *leaf}) && core::push(&open, {.type = type, .next = 0, .cursor = 0});
    while (written && open.count > 0)
    {
        open_t &top = open.data[open.count - 1];
        const ir::structure_t &row = ir::structure(&built->ir, top.type);
        uint32_t here = top.cursor;
        cursor_t *cursor = &cursors.data[here];
        if (row.kind == ir::structure_kind_t::array)
        {
            ir::type_t element = built->ir.fields.data[row.first_field];
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(&built->ir, element) : 1;
            if (top.next == 0 && top.below == 0)
            {
                uint64_t bits = cursor->at < cursor->leaves.count ? cursor->leaves.data[cursor->at++] : UINT64_MAX;
                top.first = static_cast<uint32_t>(bits >> 32);
                top.length = static_cast<uint32_t>(bits);
                top.below = cursors.count;
                if (top.length == 0)
                {
                    // The empty array with its type, as 10 writes it, `[]int{}` (AQ169).
                    written = semantic::append_written_type(out, &built->model, &built->program, row.checker_type) && core::append(out, core::text("{}"));
                    open.count--;
                    continue;
                }
                written = uint64_t{top.first} + uint64_t{top.length} * stride <= elements.count && core::append_byte(out, '[');
            }
            // The element before, if any, has ended: its cursor goes.
            cursors.count = top.below;
            if (top.next == top.length)
            {
                written = written && core::append_byte(out, ']');
                open.count--;
                continue;
            }
            uint32_t at = top.first + top.next * stride;
            written = written && (top.next == 0 || core::append(out, core::text(", ")));
            top.next++;
            if (written && ir::is_structure(element))
            {
                uint32_t made = cursors.count;
                written = core::push(&cursors, {.leaves = elements, .at = at}) && core::push(&open, {.type = element, .next = 0, .cursor = made});
            }
            else if (written)
            {
                written = _scalar(out, elements.data[at], element);
            }
            continue;
        }
        if (row.kind == ir::structure_kind_t::map)
        {
            // A map as 10 writes it, `["a": 1]` or `[string: int]{}` (005/07): its leaf its entries' first in the
            // elements above their count, each entry its key's leaves then its value's, read as an array's elements.
            ir::type_t key = ir::map_key(&built->ir, top.type);
            ir::type_t value = ir::map_value(&built->ir, top.type);
            uint32_t key_stride = ir::is_structure(key) ? ir::leaf_count(&built->ir, key) : 1;
            uint32_t stride = key_stride + (ir::is_structure(value) ? ir::leaf_count(&built->ir, value) : 1);
            if (top.next == 0 && top.below == 0)
            {
                uint64_t bits = cursor->at < cursor->leaves.count ? cursor->leaves.data[cursor->at++] : UINT64_MAX;
                top.first = static_cast<uint32_t>(bits >> 32);
                top.length = static_cast<uint32_t>(bits);
                top.below = cursors.count;
                if (top.length == 0)
                {
                    written = semantic::append_written_type(out, &built->model, &built->program, row.checker_type) && core::append(out, core::text("{}"));
                    open.count--;
                    continue;
                }
                written = uint64_t{top.first} + uint64_t{top.length} * stride <= elements.count && core::append_byte(out, '[');
            }
            cursors.count = top.below;
            if (top.next == 2 * top.length)
            {
                written = written && core::append_byte(out, ']');
                open.count--;
                continue;
            }
            bool is_value = top.next % 2 == 1;
            uint32_t at = top.first + (top.next / 2) * stride + (is_value ? key_stride : 0);
            written = written && (is_value ? core::append(out, core::text(": ")) : (top.next == 0 || core::append(out, core::text(", "))));
            top.next++;
            ir::type_t part = is_value ? value : key;
            if (written && ir::is_structure(part))
            {
                uint32_t made = cursors.count;
                written = core::push(&cursors, {.leaves = elements, .at = at}) && core::push(&open, {.type = part, .next = 0, .cursor = made});
            }
            else if (written)
            {
                written = _scalar(out, elements.data[at], part);
            }
            continue;
        }
        if (row.kind == ir::structure_kind_t::string)
        {
            // A string as its bytes in quotes, its leaf their place in the outcome's text (005/05).
            uint64_t bits = cursor->at < cursor->leaves.count ? cursor->leaves.data[cursor->at++] : 0;
            uint32_t first = static_cast<uint32_t>(bits >> 32);
            uint32_t length = static_cast<uint32_t>(bits);
            written = core::append_byte(out, '"') && first + uint64_t{length} <= outcome->text.count &&
                      core::append(out, {.data = reinterpret_cast<const char *>(outcome->text.data) + first, .length = length}) && core::append_byte(out, '"');
            open.count--;
            continue;
        }
        // An optional as its type is written, its `some` payload its value alone: `?int { 5, true }` (005/04 U5); a
        // result as an enum is, by its type's name, its payloads `ok { ... }` and `failed { ... }` (R5).
        bool result = row.checker_type._value != 0 && semantic::is_result(&built->model.types, row.checker_type);
        bool some = row.kind == ir::structure_kind_t::payload && row.checker_type._value != 0 && !result;
        if (top.next == 0 && result && row.kind == ir::structure_kind_t::payload)
        {
            written = core::append(out, core::text(row.which == semantic::RESULT_FAILED ? "failed {" : "ok {"));
        }
        else if (top.next == 0 && row.checker_type._value != 0 && !some)
        {
            written = semantic::append_type_name(out, &built->model.types, row.checker_type) && core::append(out, core::text(" {"));
        }
        else if (top.next == 0 && !some)
        {
            written = core::append(out, core::text_of(&built->interner, semantic::symbol(&built->model, row.symbol).name)) && core::append(out, core::text(" {"));
        }
        // A fixed array as its type is written, every element in braces: `[3]int { 1, 2, 3 }` (005/06 R2), its one
        // field each element's type, repeated its length times.
        bool fixed = row.kind == ir::structure_kind_t::fixed;
        uint32_t field_count = fixed ? row.length : row.field_count;
        if (written && top.next == field_count)
        {
            written = some || core::append(out, field_count == 0 ? core::text("}") : core::text(" }"));
            open.count--;
            continue;
        }
        ir::type_t field = built->ir.fields.data[row.first_field + (fixed ? 0 : top.next)];
        written = written && (some || core::append(out, top.next == 0 ? core::text(" ") : core::text(", ")));
        top.next++;
        written = written && (ir::is_structure(field) ? core::push(&open, {.type = field, .next = 0, .cursor = here}) : (cursor->at < cursor->leaves.count && _scalar(out, cursor->leaves.data[cursor->at++], field)));
    }
    *leaf = cursors.count > 0 ? cursors.data[0].at : *leaf;
    core::destroy(&open);
    core::destroy(&cursors);
    return written;
}

// What a run of `main` did, as `returned 1, 2` or `trapped with integer_overflow at 4:12`.
static bool _describe(const built_program_t *built, interpreter::ran_t ran, const interpreter::outcome_t *outcome, core::string_builder_t *out)
{
    bool written = ran == interpreter::ran_t::ran;
    if (written && outcome->trap == ir::trap_t::none)
    {
        written = core::append(out, core::text("returned"));
        uint32_t leaf = 0;
        for (uint32_t index = 0; index < outcome->types.count && written; index++)
        {
            ir::type_t type = outcome->types.data[index];
            written = core::append(out, core::text(index == 0 ? " " : ", "));
            written = written && (ir::is_structure(type) ? _structure(built, out, type, outcome, core::view(&outcome->results), &leaf) : (leaf < outcome->results.count && _scalar(out, outcome->results.data[leaf++], type)));
        }
    }
    else if (written)
    {
        source::position_t position = source::position(&built->registry, outcome->range.start);
        written = core::append(out, core::text("trapped with ")) && core::append(out, ir::trap_name(outcome->trap)) && core::append(out, core::text(" at ")) && core::append_unsigned(out, position.line) &&
                  core::append_byte(out, ':') && core::append_unsigned(out, position.column);
    }
    else
    {
        written = core::append(out, core::text(ran == interpreter::ran_t::refused ? "refused" : "reached an unbuilt function"));
    }
    return written;
}

static interpreter::ran_t _run_main(const built_program_t *built, const interpreter::limits_t &limits, interpreter::outcome_t *outcome)
{
    return interpreter::run(&built->ir, static_cast<uint32_t>(built->ir.entry), {.data = nullptr, .count = 0}, limits, outcome);
}

bool run_text(test::context_t *context, const built_program_t *built, const interpreter::limits_t &limits, core::string_builder_t *out)
{
    if (!built->built || built->ir.entry < 0)
    {
        return core::append(out, core::text("not built: ")) && core::append(out, core::view(&built->violation));
    }
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    interpreter::ran_t ran = _run_main(built, limits, &outcome);
    bool written = _describe(built, ran, &outcome, out);
    interpreter::destroy(&outcome);
    return written;
}

bool optimize_program(built_program_t *built, uint32_t without)
{
    built->built = built->built && built->plain_count == 0 && core::resize(&built->plain, built->ir.functions.count);
    for (uint32_t function = 0; function < built->ir.functions.count && built->built; function++)
    {
        built->built = ir::copy_function(&built->plain.data[function], &built->ir.functions.data[function], built->plain.allocator);
        built->plain_count += built->built ? 1 : 0;
        built->built = built->built && (!built->ir.functions.data[function].built || ir::optimize(&built->ir, function, &built->violation, without) == ir::verified_t::held);
    }
    return built->built;
}

core::view_t<const ir::function_t> plain_forms(const built_program_t *built)
{
    bool whole = built->plain_count > 0 && built->plain_count == built->ir.functions.count;
    return {.data = whole ? built->plain.data : nullptr, .count = whole ? built->plain_count : 0};
}

uint32_t count_operations(const built_program_t *built, const char *name, ir::opcode_t opcode)
{
    uint32_t found = 0;
    for (uint32_t index = 0; index < built->ir.functions.count; index++)
    {
        const ir::function_t &function = built->ir.functions.data[index];
        for (uint32_t instruction = 0; instruction < function.instructions.count && core::equal(source::text(&built->registry, function.name), core::text(name)); instruction++)
        {
            found += function.instructions.data[instruction].opcode == opcode ? 1 : 0;
        }
    }
    return found;
}

void check_shapes(test::context_t *context, const shaped_program_t &program, core::view_t<const pass_shape_t> shapes, ir::pass_t pass)
{
    for (uint32_t index = 0; index < shapes.count; index++)
    {
        const pass_shape_t &shape = shapes.data[index];
        const bool own = shape.function[0] == 'o';
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const char *const parts[] = {program.head, own ? program.lent : shape.body, program.middle, own ? shape.body : program.own, program.end};
        bool written = true;
        for (const char *part : parts)
        {
            written = written && core::append(&text, core::text(part));
        }
        PYCO_SCRIPT_REQUIRE(context, written && core::append_byte(&text, '\0'));
        for (uint32_t without = 0; without < 2; without++)
        {
            built_program_t built = {};
            build_text(context->allocator, text.bytes.data, &built);
            const uint32_t found = built.built && optimize_program(&built, without << static_cast<uint32_t>(pass)) ? count_operations(&built, shape.function, shape.counted) : UINT32_MAX;
            const uint32_t expected = without == 0 ? shape.with : shape.without;
            if (found != expected)
            {
                const core::string_view_t name = ir::pass_name(pass);
                printf("%s, %s the %.*s pass: %u, not %u: %.*s\n", shape.what, without == 0 ? "with" : "without", static_cast<int>(name.length), name.data, found, expected, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
            }
            PYCO_SCRIPT_CHECK_EQUAL(context, found, expected);
            destroy(&built);
        }
        built_program_t built = {};
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        build_text(context->allocator, text.bytes.data, &built);
        const bool alike = built.built && optimizes_alike(context, &built, {.recursion_limit = 64, .step_budget = 10000}, &difference);
        if (!alike)
        {
            printf("%s: %.*s\n", shape.what, static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike);
        core::destroy(&difference);
        destroy(&built);
        core::destroy(&text);
    }
}

bool run_pass_on(built_program_t *built, ir::pass_t pass)
{
    for (uint32_t function = 0; function < built->ir.functions.count && built->built; function++)
    {
        if (!built->ir.functions.data[function].built)
        {
            continue;
        }
        built->built = ir::run_pass(&built->ir, function, pass);
        if (!built->built)
        {
            PYCO_SCRIPT_UNUSED(core::append(&built->violation, core::text("the pass could not grow its scratch")));
        }
        built->built = built->built && ir::verify(&built->ir, function, &built->violation) == ir::verified_t::held;
    }
    return built->built;
}

bool optimizes_alike(test::context_t *context, built_program_t *built, const interpreter::limits_t &limits, core::string_builder_t *difference)
{
    if (!built->built || built->ir.entry < 0)
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("not built: ")) && core::append(difference, core::view(&built->violation)));
        return false;
    }
    // Capabilities are checked on the IR as built, and the passes only remove what a program uses (R8); bytecode lacks
    // none.
    ir::capabilities_t built_uses = {};
    ir::capabilities_t optimized_uses = {};
    if (!ir::check_capabilities(&built->ir, ir::CAPABILITIES_BYTECODE, &built_uses) || built_uses.lacking != 0)
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("bytecode lacks a capability the program uses, or the check refused")));
        return false;
    }
    interpreter::outcome_t unoptimized = {.allocator = context->allocator};
    interpreter::outcome_t optimized = {.allocator = context->allocator};
    bool alike = _run_main(built, limits, &unoptimized) == interpreter::ran_t::ran;
    if (alike && !optimize_program(built))
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("not optimized: ")) && core::append(difference, core::view(&built->violation)));
        alike = false;
    }
    else if (alike && (!ir::check_capabilities(&built->ir, ir::CAPABILITIES_BYTECODE, &optimized_uses) || (optimized_uses.used & ~built_uses.used) != 0))
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the optimized program uses a capability the built one does not")));
        alike = false;
    }
    else if (alike)
    {
        alike = _run_main(built, limits, &optimized) == interpreter::ran_t::ran && interpreter::same(&unoptimized, &optimized, difference);
    }
    interpreter::destroy(&optimized);
    interpreter::destroy(&unoptimized);
    return alike;
}

bool runs_as(test::context_t *context, const char *text, const interpreter::limits_t &limits, const char *expected, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    bool same = run_text(context, &built, limits, &out) && _same(core::view(&out), expected);
    // V5: the same program optimized runs alike, after as many steps and at the same depth (R10).
    bool alike = same && optimizes_alike(context, &built, limits, &difference);
    if (!same || !alike)
    {
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_UNUSED(listing(&built, &shown));
        // IR the verifier refused, dumped as built, where it shows what the builder made.
        PYCO_SCRIPT_UNUSED(!built.compiled || built.built || (core::append(&shown, core::text("the IR as built:\n")) && ir_dump(&built, &shown)));
        printf("%s: %.*s%s%.*s\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data, same ? "; optimized: " : "", static_cast<int>(difference.bytes.count), difference.bytes.data,
               static_cast<int>(shown.bytes.count), shown.bytes.data);
        core::destroy(&shown.bytes);
    }
    core::destroy(&difference.bytes);
    core::destroy(&out.bytes);
    destroy(&built);
    return same && alike;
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

// Every builder path of R36's constants held by their structure (005/06 R36): a struct past the inline bytes as two
// fields' node, an enum whose large case is zero, an optional of one, a `::` array of elements past the inline bytes
// and one in a struct's default, in an optional's and in an outer array, each built by code, and `==` of a holder.
const char NODE_PATHS_TEXT[] = "wide :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8 }\n\n"
                            "row :: struct { a wide, b wide, c wide, d wide }\n\nblock :: struct { a row, b row, c row, d row, e row }\n\npair :: struct { left block, right block }\n\n"
                            "shape :: enum { dot, big(inside block) }\n\nholder :: struct { s shape = shape.dot, full ?block = block{}, n int = 9 }\n\n"
                            "part :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8, i int64 = 9, j int64 = 10, "
                            "k int64 = 11, l int64 = 12, m int64 = 13, n int64 = 14, o int64 = 15, p int64 = 16, q int64 = 17, r int64 = 18, s int64 = 19, t int64 = 20, "
                            "u int64 = 21, v int64 = 22, w int64 = 23, x int64 = 24, y int64 = 25, z int64 = 26, aa int64 = 27, ab int64 = 28, ac int64 = 29, ad int64 = 30, "
                            "ae int64 = 31, af int64 = 32, ag int64 = 33 }\n\nbig :: struct { a int64 = 1, b int64 = 2, c int64 = 3, w part, x part, y part, z part }\n\nPAIR :: [big{}, big{}]\n\nkeeper :: struct { items []big = [big{}, big{}], maybe ?[]big = [big{}] }\n\n"
                            "main :: function() int {\n    p := pair{}\n    h := holder{}\n    h = holder { .s = shape.big(block{}), .n = 1 }\n    h = holder{}\n"
                            "    n := match h.s {\n        .dot => h.n\n        .big(inside) => int(inside.a.a.a)\n    }\n    k := keeper{}\n    items := PAIR\n"
                            "    nested := [[big{}], [big{}, big{}]]\n    same := h == holder{}\n"
                            "    total := p.left.e.d.h + p.right.a.a.a + (h.full ?? block{}).c.c.c + items[1].c + k.items[0].b + nested[1][1].c\n"
                            "    return int(total) + n + (k.maybe ?? []big{}).length() + nested.length() + (if same then 1 else 0)\n}\n";

// programs.h's; the literal's `length` elements written out, as a program might.
bool listed_fixed_program(core::string_builder_t *out, uint32_t length, int32_t value, int32_t last)
{
    bool written = core::append(out, core::text("listed :: function() [")) && core::append_unsigned(out, length) && core::append(out, core::text("]int {\n    return ["));
    for (uint32_t index = 0; index < length && written; index++)
    {
        written = (index == 0 || core::append(out, core::text(", "))) && core::append_integer(out, index + 1 == length ? last : value);
    }
    return written && core::append(out, core::text("]\n}\n\nmain :: function() (int, int, int) {\n    made := listed()\n    made[1] = 1\n    return made[0], made[1], made[")) &&
           core::append_unsigned(out, length - 1) && core::append(out, core::text("]\n}\n")) && core::append_byte(out, '\0');
}
