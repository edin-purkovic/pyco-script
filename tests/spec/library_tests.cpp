// tests/spec/library_tests.cpp - the library held to the specification's own text, listed in run_tests.cpp's table
// (plans/003 03 R6): the code table against the catalogue, the JSON renderer against the README's example, and the
// parser over the examples, mutated. They read docs/language through the reader, as every case of the suite does.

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

void parser_survives_mutated_examples(test::context_t *context)
{
    // The files of the examples of docs/language, mutated as a parser's interesting input is, nearly valid (plans/003
    // 02 K7): a byte flipped to one the grammar turns on, a token deleted or doubled, or the file cut short. Every one
    // must end in a tree that keeps its invariants and dumps, with no crash, no hang and no assert, the progress asserts
    // that each item takes a token among them.
    static const char FLIPS[] = {'{', '}', '(', ')', '[', ']', '\n', ':', '=', ' ', '.', ',', ';', '@', '-', '+', '!', '"', '\'', '#', 'x', '1'};
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification) && specification.files.count > 400);
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 3000);
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool sound = true;
    for (uint32_t step = 0; step < count && sound; step++)
    {
        core::string_view_t original = specification.files.data[test::below(&random, specification.files.count)].text;
        _parsed_t parsed = {};
        _parse(context->allocator, original, &parsed);
        uint32_t tokens = parsed.parsed ? parsed.tree.tokens.tokens.count - 1 : 0; // without the end
        uint32_t base = source::file(&parsed.registry, parsed.file).base;
        uint32_t from = 0;
        uint32_t to = 0;
        if (tokens)
        {
            const syntax::token_t &token = parsed.tree.tokens.tokens.data[test::below(&random, tokens)];
            from = token.start._value - base;
            to = from + token.length;
        }
        _destroy(&parsed);
        core::clear(&mutated);
        bool built = true;
        uint32_t mutation = test::below(&random, 4);
        uint32_t at = original.length ? test::below(&random, original.length) : 0;
        for (uint32_t index = 0; index < original.length && built; index++)
        {
            char byte = original.data[index];
            if (mutation == 0 && index == at)
            {
                byte = FLIPS[test::below(&random, PYCO_COUNT_OF(FLIPS))];
            }
            if (mutation == 1 && index >= from && index < to)
            {
                continue;
            }
            if (mutation == 3 && index == at)
            {
                break;
            }
            built = core::push(&mutated, byte);
            if (mutation == 2 && index + 1 == to)
            {
                for (uint32_t copy = from; copy < to && built; copy++)
                {
                    built = core::push(&mutated, original.data[copy]);
                }
            }
        }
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
