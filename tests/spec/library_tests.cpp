// tests/spec/library_tests.cpp - the library held to the specification's own text, listed in run_tests.cpp's table
// (plans/003 03 R6): the code table against the catalogue, the JSON renderer against the README's example, and the
// parser and the checker over the examples, mutated (03, 04 K7). They read docs/language through the reader, as every
// case of the suite does.

#include "cases.h"

#include <stdio.h>

using namespace pyco;

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// ---- the code table -------------------------------------------------------------------------------------------------

void codes_match_the_catalogue(test::context_t *context)
{
    // diagnostics.md's rows: a retired code is one the table must not have; every other row's code must be in the
    // table, and every table code a row, once (plans/003 01 R3).
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification));
    core::string_view_t path = core::text("docs/language/diagnostics.md");
    core::array_t<diagnostics::code_t> listed = {.allocator = context->allocator};
    uint32_t retired_count = 0;
    bool all_known = true;
    bool none_retired = true;
    for (uint32_t row = 0; row < specification.catalogue.count; row++)
    {
        const spec::catalogue_row_t &shown = specification.catalogue.data[row];
        diagnostics::code_t code = diagnostics::code_t::none;
        bool known = diagnostics::code_from_text(shown.code, &code);
        if (shown.retired)
        {
            retired_count++;
            none_retired = none_retired && !known;
            if (known)
            {
                fail_at(context, path, shown.line, core::text("a retired code the compiler's table still has"));
            }
            continue;
        }
        all_known = all_known && known;
        if (!known)
        {
            fail_at(context, path, shown.line, core::text("a catalogue code the compiler's table does not have"));
        }
        else
        {
            PYCO_REQUIRE(context, core::push(&listed, code));
        }
    }
    PYCO_CHECK(context, all_known && none_retired && retired_count == 1);
    // The reverse: every table code is a catalogue row, once.
    bool all_listed = true;
    for (uint32_t index = 0; index < diagnostics::code_count(); index++)
    {
        diagnostics::code_t code = diagnostics::code_at(index);
        uint32_t seen = 0;
        for (uint32_t row = 0; row < listed.count; row++)
        {
            seen += listed.data[row] == code;
        }
        all_listed = all_listed && seen == 1;
    }
    PYCO_CHECK(context, all_listed && listed.count == diagnostics::code_count());
    core::destroy(&listed);
    spec::destroy(&specification);
}

// ---- the JSON -------------------------------------------------------------------------------------------------------

void json_is_the_readmes_example(test::context_t *context)
{
    // The README's one ```json block is the JSON of 02's first shadowing example, which it links, saved as
    // player.pyco: E0201 at the example's tag, a label at the first declaration, a note, and a manual fix with one
    // edit, the `:=` after the tag made `=`. The checker that reports E0201 comes in stage 04, so the diagnostic is
    // built here, at the places the example's own text gives.
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification));
    core::string_view_t expected = {};
    uint32_t json_blocks = 0;
    for (uint32_t index = 0; index < specification.fences.count; index++)
    {
        const spec::fence_t &fence = specification.fences.data[index];
        if (_is(specification.documents.data[fence.document].name, "README.md") && _is(fence.info, "json"))
        {
            expected = fence.body; // with the line ending that ends the output
            json_blocks++;
        }
    }
    PYCO_REQUIRE(context, json_blocks == 1);
    uint32_t example = 0;
    PYCO_REQUIRE(context, spec::find_example(&specification, core::text("02-declarations-and-scopes.md"), core::text("the-shadowing-ban"), 0, &example));
    const spec::example_t &shown = specification.examples.data[example];
    PYCO_REQUIRE(context, shown.file_count == 1 && shown.tag_count == 1);
    const spec::tag_t &tag = specification.tags.data[shown.first_tag];
    PYCO_REQUIRE(context, tag.code == diagnostics::code_t::e0201);
    core::string_view_t text = specification.files.data[shown.first_file].text;
    core::string_view_t name = core::slice(text, tag.start, tag.end);
    uint32_t declared = 0;
    uint32_t assign = 0;
    PYCO_REQUIRE(context, core::find(text, name, &declared) && declared < tag.start && core::find(core::slice(text, tag.end, text.length), core::text(":="), &assign));
    assign += tag.end;

    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    core::string_builder_t fix = {.bytes = {.allocator = context->allocator}};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), text, 0, &file) == source::add_result_t::added);
    source::range_t reported = {.start = source::location(&registry, file, tag.start), .end = source::location(&registry, file, tag.end)};
    source::range_t first = {.start = source::location(&registry, file, declared), .end = source::location(&registry, file, declared + name.length)};
    source::range_t replaced = {.start = source::location(&registry, file, assign), .end = source::location(&registry, file, assign + 2)};
    PYCO_REQUIRE(context, core::append(&fix, core::text("assign to the existing `")) && core::append(&fix, name) && core::append(&fix, core::text("` instead")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0201, reported, name) && diagnostics::label(&list, first, core::text("first declared here")) &&
                              diagnostics::note(&list, core::text("Pyco does not allow a name to be declared again while it is visible.")) &&
                              diagnostics::fix(&list, diagnostics::applicability_t::manual, core::view(&fix)) && diagnostics::edit(&list, replaced, core::text("=")));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t json = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, diagnostics::render_json(&list, &registry, &json));
    bool same = core::equal(core::view(&json), expected);
    PYCO_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\nexpected:\n%.*s\n", static_cast<int>(json.bytes.count), json.bytes.data, static_cast<int>(expected.length), expected.data);
    }
    core::destroy(&json);
    core::destroy(&fix);
    diagnostics::destroy(&list);
    source::destroy(&registry);
    spec::destroy(&specification);
}

// ---- the parser over mutated examples ------------------------------------------------------------------------------

// One file parsed, with everything it needs.
struct _parsed_t
{
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t diagnostics;
    syntax::tree_t tree;
    uint32_t file;
    bool parsed;
};

static void _parse(const allocator_t *allocator, core::string_view_t text, _parsed_t *parsed)
{
    *parsed = {
        .registry = {.allocator = allocator},
        .interner = {.allocator = allocator},
        .diagnostics = {.allocator = allocator},
        .tree = {.allocator = allocator},
        .file = 0,
        .parsed = false,
    };
    bool added = source::add_file(&parsed->registry, core::text("test.pyco"), text, 0, &parsed->file) == source::add_result_t::added;
    parsed->parsed = added && syntax::parse(&parsed->registry, parsed->file, &parsed->interner, &parsed->diagnostics, &parsed->tree) && diagnostics::finish(&parsed->diagnostics, &parsed->registry);
}

static void _destroy(_parsed_t *parsed)
{
    syntax::destroy(&parsed->tree);
    diagnostics::destroy(&parsed->diagnostics);
    core::destroy(&parsed->interner);
    source::destroy(&parsed->registry);
}

// A tree that keeps its invariants (syntax::well_formed) and dumps.
static bool _sound(test::context_t *context, const _parsed_t *parsed)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool sound = parsed->parsed && syntax::well_formed(&parsed->tree) && syntax::dump(&parsed->tree, &parsed->registry, &out);
    core::destroy(&out);
    return sound;
}

// `original` mutated as a parser's interesting input is, nearly valid (plans/003 02 K7): a byte flipped to one the
// grammar turns on, a token deleted or doubled, or the text cut short. False when `mutated` can't grow.
static bool _mutate(const allocator_t *allocator, test::random_t *random, core::string_view_t original, core::array_t<char> *mutated)
{
    static const char FLIPS[] = {'{', '}', '(', ')', '[', ']', '\n', ':', '=', ' ', '.', ',', ';', '@', '-', '+', '!', '"', '\'', '#', 'x', '1'};
    _parsed_t parsed = {};
    _parse(allocator, original, &parsed);
    uint32_t tokens = parsed.parsed ? parsed.tree.tokens.tokens.count - 1 : 0; // without the end
    uint32_t base = source::file(&parsed.registry, parsed.file).base;
    uint32_t from = 0;
    uint32_t to = 0;
    if (tokens)
    {
        const syntax::token_t &token = parsed.tree.tokens.tokens.data[test::below(random, tokens)];
        from = token.start._value - base;
        to = from + token.length;
    }
    _destroy(&parsed);
    core::clear(mutated);
    bool built = true;
    uint32_t mutation = test::below(random, 4);
    uint32_t at = original.length ? test::below(random, original.length) : 0;
    for (uint32_t index = 0; index < original.length && built; index++)
    {
        char byte = original.data[index];
        if (mutation == 0 && index == at)
        {
            byte = FLIPS[test::below(random, PYCO_COUNT_OF(FLIPS))];
        }
        if (mutation == 1 && index >= from && index < to)
        {
            continue;
        }
        if (mutation == 3 && index == at)
        {
            break;
        }
        built = core::push(mutated, byte);
        if (mutation == 2 && index + 1 == to)
        {
            for (uint32_t copy = from; copy < to && built; copy++)
            {
                built = core::push(mutated, original.data[copy]);
            }
        }
    }
    return built;
}

void parser_survives_mutated_examples(test::context_t *context)
{
    // The files of the examples of docs/language, mutated (_mutate). Every one must end in a tree that keeps its
    // invariants and dumps, with no crash, no hang and no assert, the progress asserts that each item takes a token
    // among them.
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification) && specification.files.count > 400);
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 3000);
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool sound = true;
    for (uint32_t step = 0; step < count && sound; step++)
    {
        core::string_view_t original = specification.files.data[test::below(&random, specification.files.count)].text;
        bool built = _mutate(context->allocator, &random, original, &mutated);
        _parsed_t parsed = {};
        _parse(context->allocator, {.data = mutated.data, .length = mutated.count}, &parsed);
        sound = built && _sound(context, &parsed);
        if (!sound)
        {
            printf("the parser failed on:\n%.*s\n", static_cast<int>(mutated.count), mutated.data);
        }
        _destroy(&parsed);
    }
    PYCO_CHECK(context, sound);
    core::destroy(&mutated);
    spec::destroy(&specification);
}

// ---- the checker over mutated examples (plans/003 04 K7) ------------------------------------------------------------

// An example's files, one of them mutated, as the resolver's source.
struct _mutated_example_t
{
    const spec::specification_t *specification;
    const spec::example_t *example;
    uint32_t mutated_file; // in the specification's files
    core::string_view_t mutated_text;
};

static bool _example_list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    const _mutated_example_t *source = static_cast<const _mutated_example_t *>(user_data);
    for (uint32_t index = 0; index < source->example->file_count; index++)
    {
        core::string_view_t path = source->specification->files.data[source->example->first_file + index].path;
        uint32_t start = directory.length > 0 ? directory.length + 1 : 0;
        bool inside = directory.length == 0 || (path.length > start && core::starts_with(path, directory) && path.data[directory.length] == '/');
        uint32_t slash = 0;
        if (inside && !core::find(core::slice(path, start, path.length), core::text("/"), &slash) && core::ends_with(path, core::text(".pyco")) && !core::push(paths, path))
        {
            return false;
        }
    }
    return true;
}

static bool _example_read(void *user_data, core::string_view_t path, core::string_view_t *text)
{
    const _mutated_example_t *source = static_cast<const _mutated_example_t *>(user_data);
    for (uint32_t index = 0; index < source->example->file_count; index++)
    {
        uint32_t file = source->example->first_file + index;
        if (core::equal(source->specification->files.data[file].path, path))
        {
            *text = file == source->mutated_file ? source->mutated_text : source->specification->files.data[file].text;
            return true;
        }
    }
    return false;
}

static bool _example_host(void *user_data, core::string_view_t path)
{
    PYCO_UNUSED(user_data);
    return core::equal(path, core::text("test"));
}

void checker_survives_mutated_examples(test::context_t *context)
{
    // K7: an example of docs/language with one of its files mutated (_mutate), resolved and checked whole, `main`
    // required, as the suite compiles every example. Each must end in a model that dumps, with no crash, no hang and
    // no assert, and whose errors are accounted for (spec::errors_accounted_for). Its long run goes on `sanitize`.
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 2000);
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool sound = true;
    bool accounted = true;
    for (uint32_t step = 0; step < count && sound && accounted; step++)
    {
        const spec::example_t &example = specification.examples.data[test::below(&random, specification.examples.count)];
        if (example.file_count == 0)
        {
            continue;
        }
        uint32_t file = example.first_file + test::below(&random, example.file_count);
        bool built = _mutate(context->allocator, &random, specification.files.data[file].text, &mutated);
        _mutated_example_t files = {.specification = &specification, .example = &example, .mutated_file = file, .mutated_text = {.data = mutated.data, .length = mutated.count}};
        semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .is_host_module = _example_host};
        source::registry_t registry = {.allocator = context->allocator};
        core::interner_t interner = {.allocator = context->allocator};
        diagnostics::list_t list = {.allocator = context->allocator};
        semantic::program_t program = {.allocator = context->allocator};
        semantic::model_t model = {.allocator = context->allocator};
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        sound = built && semantic::resolve(source, specification.files.data[example.first_file].path, &registry, &interner, &list, &program) &&
                semantic::check(&program, &registry, &interner, &list, &model, {.required_entry = core::text("main")}) && diagnostics::finish(&list, &registry) &&
                semantic::dump(&model, &program, &registry, &interner, &out);
        accounted = !sound || spec::errors_accounted_for(&model);
        if (!sound || !accounted)
        {
            const char *what = !sound ? "failed" : "left an error unreported";
            printf("the checker %s on %.*s, mutated to:\n%.*s\n", what, static_cast<int>(specification.files.data[file].path.length), specification.files.data[file].path.data, static_cast<int>(mutated.count), mutated.data);
        }
        core::destroy(&out);
        semantic::destroy(&model);
        semantic::destroy(&program);
        diagnostics::destroy(&list);
        core::destroy(&interner);
        source::destroy(&registry);
    }
    PYCO_CHECK(context, sound && accounted);
    core::destroy(&mutated);
    spec::destroy(&specification);
}
