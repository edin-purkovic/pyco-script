// tests/spec/library_tests.cpp - the library held to the specification's own text, listed in run_tests.cpp's table
// (plans/003 03 R6): the code table against the catalogue, the JSON renderer against the README's example, and the
// parser and the checker over the examples, mutated (03, 04 K7). They read docs/language through the reader, as every
// case of the suite does.

#include "cases.h"

#include "differential/differential.h"
#include "fuzzer/fuzzer.h"
#include "generator/generator.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/compile_time/compile_time.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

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
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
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
            PYCO_SCRIPT_REQUIRE(context, core::push(&listed, code));
        }
    }
    PYCO_SCRIPT_CHECK(context, all_known && none_retired && retired_count == 2); // E0602 and E9920 (005/06-2c, R38)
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
    PYCO_SCRIPT_CHECK(context, all_listed && listed.count == diagnostics::code_count());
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
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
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
    PYCO_SCRIPT_REQUIRE(context, json_blocks == 1);
    uint32_t example = 0;
    PYCO_SCRIPT_REQUIRE(context, spec::find_example(&specification, core::text("02-declarations-and-scopes.md"), core::text("the-shadowing-ban"), 0, &example));
    const spec::example_t &shown = specification.examples.data[example];
    PYCO_SCRIPT_REQUIRE(context, shown.file_count == 1 && shown.tag_count == 1);
    const spec::tag_t &tag = specification.tags.data[shown.first_tag];
    PYCO_SCRIPT_REQUIRE(context, tag.code == diagnostics::code_t::e0201);
    core::string_view_t text = specification.files.data[shown.first_file].text;
    core::string_view_t name = core::slice(text, tag.start, tag.end);
    uint32_t declared = 0;
    uint32_t assign = 0;
    PYCO_SCRIPT_REQUIRE(context, core::find(text, name, &declared) && declared < tag.start && core::find(core::slice(text, tag.end, text.length), core::text(":="), &assign));
    assign += tag.end;

    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    core::string_builder_t fix = {.bytes = {.allocator = context->allocator}};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), text, 0, &file) == source::add_result_t::added);
    source::range_t reported = {.start = source::location(&registry, file, tag.start), .end = source::location(&registry, file, tag.end)};
    source::range_t first = {.start = source::location(&registry, file, declared), .end = source::location(&registry, file, declared + name.length)};
    source::range_t replaced = {.start = source::location(&registry, file, assign), .end = source::location(&registry, file, assign + 2)};
    PYCO_SCRIPT_REQUIRE(context, core::append(&fix, core::text("assign to the existing `")) && core::append(&fix, name) && core::append(&fix, core::text("` instead")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0201, reported, name) && diagnostics::label(&list, first, core::text("first declared here")) &&
                                     diagnostics::note(&list, core::text("Pyco Script does not allow a name to be declared again while it is visible.")) &&
                                     diagnostics::fix(&list, diagnostics::applicability_t::manual, core::view(&fix)) && diagnostics::edit(&list, replaced, core::text("=")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t json = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::render_json(&list, &registry, &json));
    bool same = core::equal(core::view(&json), expected);
    PYCO_SCRIPT_CHECK(context, same);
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
// grammar turns on, a token deleted or doubled, or the text cut short. False when `mutated` can't grow. The flips
// include `?`, `|` and `&` since optionals, alternatives and references (005/04): without `?` no flip made AQ163's
// `distinct? float`, which the source target's byte mutations found.
static bool _mutate(const allocator_t *allocator, test::random_t *random, core::string_view_t original, core::array_t<char> *mutated)
{
    static const char FLIPS[] = {'{', '}', '(', ')', '[', ']', '\n', ':', '=', ' ', '.', ',', ';', '@', '-', '+', '!', '"', '\'', '#', 'x', '1', '?', '|', '&'};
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
            byte = FLIPS[test::below(random, PYCO_SCRIPT_COUNT_OF(FLIPS))];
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
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.files.count > 400);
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
    PYCO_SCRIPT_CHECK(context, sound);
    core::destroy(&mutated);
    spec::destroy(&specification);
}

// ---- the checker over mutated examples (plans/003 04 K7) ------------------------------------------------------------

// An example's files, one of them mutated, as the resolver's source.
// Generated programs as examples (plans/003 10 R1), so the mutators mutate shapes the docs never had: each one's files
// an example's, `main.pyco` first, their texts `programs`', which the caller keeps until the run ends and destroys.
// The indices of the examples added go to `added`.
constexpr uint32_t GENERATED_EXAMPLES = 40;

static bool _add_generated(test::context_t *context, spec::specification_t *specification, test::random_t *random, core::array_t<generator::program_t> *programs, core::array_t<uint32_t> *added)
{
    bool kept = true;
    for (uint32_t index = 0; index < GENERATED_EXAMPLES && kept; index++)
    {
        generator::program_t program = {.allocator = context->allocator};
        kept = generator::generate(random, generator::DEFAULT_OPTIONS, &program) && core::push(programs, program);
        if (!kept)
        {
            generator::destroy(&program);
            break;
        }
        uint32_t example = specification->examples.count;
        uint32_t first_file = specification->files.count;
        for (uint32_t file = 0; file < program.files.count && kept; file++)
        {
            kept = core::push(&specification->files, spec::example_file_t{.example = example, .path = generator::path(&program, file), .text = generator::text(&program, file), .offset = 0});
        }
        kept = kept && core::push(&specification->examples, spec::example_t{.fence = 0, .bytes = false, .anchor = core::text("a generated program"), .text = generator::text(&program, 0), .hash = 0, .first_file = first_file, .file_count = program.files.count, .first_tag = 0, .tag_count = 0, .first_line_start = 0, .line_start_count = 0}) &&
               core::push(added, example);
    }
    return kept;
}

static void _destroy_generated(core::array_t<generator::program_t> *programs)
{
    for (uint32_t index = 0; index < programs->count; index++)
    {
        generator::destroy(&programs->data[index]);
    }
    core::destroy(programs);
}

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
    PYCO_SCRIPT_UNUSED(user_data);
    return core::equal(path, core::text("test"));
}

// R7 (plans/003 10): the example, its mutated file as mutated, compiled once more through pyco_script.h as a host
// compiles it, one allocation of the compile refused, `draw` choosing which: it must end refused, with nothing leaked.
// How each refusal ended goes to `endings` (the compile refused, or no compiler), as the census counts it.
static bool _refused_once(const allocator_t *allocator, const _mutated_example_t *source, uint64_t draw, uint32_t *endings)
{
    core::array_t<differential::hosted_file_t> files = {.allocator = allocator};
    bool kept = true;
    for (uint32_t index = 0; index < source->example->file_count && kept; index++)
    {
        uint32_t file = source->example->first_file + index;
        core::string_view_t text = file == source->mutated_file ? source->mutated_text : source->specification->files.data[file].text;
        kept = core::push(&files, {.path = source->specification->files.data[file].path, .text = text});
    }
    differential::hosted_input_t hosted = {.files = {.data = files.data, .count = files.count}, .calls = false, .results = {}, .result_count = 0};
    differential::refusal_report_t refusal = {};
    bool clean = kept && differential::refuses_cleanly(allocator, &hosted, draw, &refusal);
    if (kept && !clean)
    {
        printf("allocation %llu of %llu of the compile refused: %s (compiled %u)\n", static_cast<unsigned long long>(refusal.refused_at), static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled);
    }
    endings[0] += clean && strcmp(refusal.ended, "the compile refused") == 0 ? 1 : 0;
    endings[1] += clean && strcmp(refusal.ended, "no compiler") == 0 ? 1 : 0;
    core::destroy(&files);
    return clean || !kept;
}

// 07's R11: the IR generated into bytecode, to the same bytes twice and to the same code without debug info, and, when
// the interpreter ran its entry, that entry run by the evaluator to the interpreter's outcome. A program with a
// function left unbuilt is not generated: E9908 is an error, and codegen runs only on a compilation with none. A limit
// codegen meets is a diagnostic, and a refusal the fuzz's to skip; a difference, or codegen's structural check failing,
// is unsound. The bytecode is `program`, which the caller destroys.
static uint32_t _runs_work_capped = 0; // the runs the input's work passed over (AQ200), at any of its three sides
static uint32_t _runs_unpaid = 0;      // the runs the input's unpaid work passed over (AQ201), the interpreter's or the evaluator's
static uint32_t _runs_unpaid_interpreter = 0; // of them the interpreter's, whose side runs first (AQ204's calibration)

static bool _bytecode_alike(test::context_t *context, const source::registry_t *registry, const ir::program_t *built, bool runs, const interpreter::outcome_t *expected, const interpreter::limits_t &limits, const char *stage,
                            differential::input_work_t *work, bytecode::verified_program_t *program, const char **what, core::view_t<const ir::function_t> plain = {})
{
    for (uint32_t function = 0; function < built->functions.count; function++)
    {
        if (!built->functions.data[function].built)
        {
            return true;
        }
    }
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    differential::compared_t compared = differential::compared_t::alike;
    if (runs)
    {
        compared = differential::run_alike(context->allocator, built, registry, static_cast<uint32_t>(built->entry), limits, expected, program, &out, work, plain);
        _runs_work_capped += compared == differential::compared_t::work_capped ? 1 : 0;
        _runs_unpaid += compared == differential::compared_t::unpaid ? 1 : 0;
    }
    else
    {
        compared = differential::generates_alike(context->allocator, built, registry, program, &out, plain);
    }
    bool sound = compared != differential::compared_t::different;
    if (!sound)
    {
        printf("the %s bytecode: %.*s\n", stage, static_cast<int>(out.bytes.count), out.bytes.data);
        *what = "bytecode codegen faulted on, or that ran unlike the IR";
    }
    core::destroy(&out.bytes);
    return sound;
}

// Entries run by _built_and_run, which the source target's cost calibration counts (AQ178), and the source target's
// WORK, SOURCE_WORK unless the calibration sets another (AQ177).
static uint32_t _runs_made = 0;
static uint32_t _runs_capped = 0; // of those, the runs the interpreter's cap passed over (AQ198)
static bool _last_ran = false;  // the last input's interpreter ran its entry to an outcome (source_last_trap)
static uint32_t _last_trap = 0; // and that outcome's trap
static uint64_t _source_work = SOURCE_WORK;

uint64_t source_work()
{
    return _source_work;
}

uint32_t source_runs_made()
{
    return _runs_made;
}

uint32_t source_runs_work_capped()
{
    return _runs_work_capped;
}

uint32_t source_runs_unpaid()
{
    return _runs_unpaid;
}

uint32_t source_runs_unpaid_interpreter()
{
    return _runs_unpaid_interpreter;
}

bool source_last_trap(uint32_t *trap)
{
    *trap = _last_trap;
    return _last_ran;
}

uint32_t source_runs_capped()
{
    return _runs_capped;
}

void set_source_work(uint64_t work)
{
    _source_work = work;
}

uint64_t source_step_budget(size_t bytes, uint64_t work)
{
    uint64_t budget = bytes == 0 ? SOURCE_MOST_STEPS : work / bytes;
    return budget < SOURCE_FLOOR_STEPS ? SOURCE_FLOOR_STEPS : (budget > SOURCE_MOST_STEPS ? SOURCE_MOST_STEPS : budget);
}

// A compiled program's IR (plans/003 06 R11): built, every function verified, dumped, checked against bytecode's
// capabilities, and its entry run under a small budget, which must end as the IR says, not refused or at a function
// left unbuilt; then optimized in place, the verifier after each pass, and run again under that budget, which must end
// alike after as many steps and at the same depth (V5), using no capability the built IR does not (R8). As built and
// as optimized, it is generated into bytecode and run there alike (07 R11, _bytecode_alike), the two naming their
// functions alike (AQ10). False with `what` saying why.
static bool _built_and_run(test::context_t *context, const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, const core::interner_t *interner, ir::program_t *built, uint64_t step_budget, const char **what)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool sound = ir::verify_program(built, &out) == ir::verified_t::held;
    for (uint32_t function = 0; function < built->functions.count && sound; function++)
    {
        sound = !built->functions.data[function].built || ir::verify(built, function, &out) == ir::verified_t::held;
    }
    if (!sound)
    {
        printf("the verifier: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        *what = "built IR the verifier refused";
    }
    core::clear(&out.bytes);
    if (sound && !ir::dump(built, model, interner, registry, &out))
    {
        sound = false;
        *what = "built IR that did not dump";
    }
    // R8: bytecode lacks nothing a program uses, checked on the IR as built.
    ir::capabilities_t built_uses = {};
    ir::capabilities_t optimized_uses = {};
    if (sound && (!ir::check_capabilities(built, ir::CAPABILITIES_BYTECODE, &built_uses) || built_uses.lacking != 0))
    {
        sound = false;
        *what = "built IR whose capabilities bytecode lacks";
    }
    // AQ200: the input's work, every run of it on one count a side, the interpreter's its run's parent.
    differential::input_work_t work = differential::input_work();
    differential::work_allocator_t interpreter_work = {.parent = context->allocator, .work = &work.interpreter, .view = {}};
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = step_budget, .run_parent = differential::working(&interpreter_work), .unpaid = &work.interpreter_unpaid.made,
                                          .unpaid_limit = work.interpreter_unpaid.limit};
    bool runs = sound && built->entry >= 0 && built->functions.data[built->entry].built;
    _runs_made += runs ? 1 : 0;
    // AQ198: a run the interpreter's own cap ends (interpreter::RUN_BYTES_MOST) is passed over as a capped comparison
    // is, its bytecode still generated alike at both levels, and counted in the census.
    interpreter::outcome_t unoptimized = {.allocator = context->allocator};
    interpreter::outcome_t optimized = {.allocator = context->allocator};
    _last_ran = false;
    if (runs)
    {
        interpreter::ran_t ran = interpreter::run(built, static_cast<uint32_t>(built->entry), {.data = nullptr, .count = 0}, limits, &unoptimized);
        _last_ran = ran == interpreter::ran_t::ran;
        _last_trap = static_cast<uint32_t>(unoptimized.trap);
        if (ran == interpreter::ran_t::capped)
        {
            runs = false;
            _runs_capped++;
        }
        else if (ran == interpreter::ran_t::refused && work.interpreter.refused)
        {
            runs = false; // the input's work spent on the interpreter's side (AQ200): passed over, as the cap's end is
            _runs_work_capped++;
        }
        else if (ran == interpreter::ran_t::unpaid)
        {
            runs = false; // and its unpaid work (AQ201)
            _runs_unpaid++;
            _runs_unpaid_interpreter++;
        }
        else if (ran != interpreter::ran_t::ran)
        {
            sound = false;
            *what = "built IR the interpreter could not run";
        }
    }
    bytecode::verified_program_t built_bytecode = {};
    bytecode::verified_program_t optimized_bytecode = {};
    sound = sound && _bytecode_alike(context, registry, built, runs, &unoptimized, limits, "built", &work, &built_bytecode, what);
    // R11: each pass, the verifier after it, then the optimized program run under the same budget, alike (V5). Each
    // function is copied first, as built, and the optimized bytecode generated with the copies, as the compiler gives
    // them, so it is the bytecode a host gets (AQ286).
    core::clear(&out.bytes);
    bool optimizing = sound;
    core::array_t<ir::function_t> plain = {.allocator = context->allocator};
    uint32_t plain_count = 0;
    bool copied = !sound || core::resize(&plain, built->functions.count);
    for (uint32_t function = 0; function < built->functions.count && sound && copied; function++)
    {
        copied = ir::copy_function(&plain.data[function], &built->functions.data[function], context->allocator);
        plain_count += copied ? 1 : 0;
        sound = !copied || !built->functions.data[function].built || ir::optimize(built, function, &out) == ir::verified_t::held;
    }
    if (!copied)
    {
        sound = false;
        *what = "built IR whose plain forms could not be copied";
    }
    if (optimizing && !sound)
    {
        printf("the passes: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        *what = "built IR a pass broke";
    }
    if (sound && (!ir::check_capabilities(built, ir::CAPABILITIES_BYTECODE, &optimized_uses) || (optimized_uses.used & ~built_uses.used) != 0))
    {
        sound = false;
        *what = "optimized IR using a capability the built IR does not";
    }
    core::clear(&out.bytes);
    interpreter::ran_t optimized_ran = sound && runs ? interpreter::run(built, static_cast<uint32_t>(built->entry), {.data = nullptr, .count = 0}, limits, &optimized) : interpreter::ran_t::ran;
    if (optimized_ran == interpreter::ran_t::capped)
    {
        runs = false; // the optimized program's run past the cap too (AQ198): passed over, its bytecode still generated
        _runs_capped++;
    }
    else if (optimized_ran == interpreter::ran_t::refused && work.interpreter.refused)
    {
        runs = false; // and past the input's work (AQ200)
        _runs_work_capped++;
    }
    else if (optimized_ran == interpreter::ran_t::unpaid)
    {
        runs = false; // and past its unpaid work (AQ201)
        _runs_unpaid++;
        _runs_unpaid_interpreter++;
    }
    else if (sound && runs && (optimized_ran != interpreter::ran_t::ran || !interpreter::same(&unoptimized, &optimized, &out)))
    {
        printf("the optimized run: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        sound = false;
        *what = "optimized IR that ran unlike the built IR";
    }
    core::view_t<const ir::function_t> plain_forms = {.data = plain.data, .count = plain_count == built->functions.count ? plain_count : 0};
    sound = sound && _bytecode_alike(context, registry, built, runs, &optimized, limits, "optimized", &work, &optimized_bytecode, what, plain_forms);
    core::clear(&out.bytes);
    // A program not generated at both levels (a function left unbuilt, a limit met, a refusal) has no two to compare.
    if (sound && bytecode::program(&built_bytecode)->block != nullptr && bytecode::program(&optimized_bytecode)->block != nullptr && !differential::named_alike(bytecode::program(&built_bytecode), bytecode::program(&optimized_bytecode), &out))
    {
        printf("the optimized bytecode: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        sound = false;
        *what = "optimized bytecode that names its functions unlike the built bytecode";
    }
    bytecode::destroy(&optimized_bytecode);
    bytecode::destroy(&built_bytecode);
    for (uint32_t function = 0; function < plain_count; function++)
    {
        ir::_destroy_body(&plain.data[function]);
    }
    core::destroy(&plain);
    interpreter::destroy(&optimized);
    interpreter::destroy(&unoptimized);
    PYCO_SCRIPT_UNUSED(program);
    core::destroy(&out.bytes);
    return sound;
}

// ---- the map seed (V13, plans/003 10 R8) ----------------------------------------------------------------------------

// What one compilation of an example gave: its diagnostics as text and as JSON, and, when it compiled, its bytecode's
// bytes at O0 and optimized.
struct _seeded_t
{
    core::string_builder_t text;
    core::string_builder_t json;
    core::string_builder_t built; // the block's bytes, as built
    core::string_builder_t optimized;
};

static void _destroy_seeded(_seeded_t *seeded)
{
    core::destroy(&seeded->text.bytes);
    core::destroy(&seeded->json.bytes);
    core::destroy(&seeded->built.bytes);
    core::destroy(&seeded->optimized.bytes);
}

// The bytes of `program`'s block, appended to `out`.
static bool _bytes_of(const bytecode::verified_program_t *program, core::string_builder_t *out)
{
    const bytecode::program_t *block = bytecode::program(program);
    return block->block == nullptr || core::append(out, {.data = reinterpret_cast<const char *>(block->block), .length = block->size});
}

// `example` compiled through the internal pipeline as the API compiles, every map the compilation makes seeded with
// `seed` and everything allocated from `allocator`: resolved, checked with `main` required, built, each function
// verified as built (api/compiler.cpp), generated with debug info, then optimized and generated again. False when an
// allocator refused, or when the verifier refused a function, its message printed, so codegen never reads a program
// the API would not give it (AQ113).
static bool _compile_seeded(const spec::specification_t *specification, const spec::example_t *example, const allocator_t *allocator, uint64_t seed, _seeded_t *out)
{
    _mutated_example_t files = {.specification = specification, .example = example, .mutated_file = UINT32_MAX, .mutated_text = {}};
    semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .is_host_module = _example_host};
    source::registry_t registry = {.allocator = allocator};
    core::interner_t interner = {.allocator = allocator, .map_seed = seed};
    diagnostics::list_t list = {.allocator = allocator, .map_seed = seed};
    diagnostics::list_t again = {.allocator = allocator, .map_seed = seed}; // the optimized generation's, the same limits
    semantic::program_t program = {.allocator = allocator};
    semantic::model_t model = {.allocator = allocator};
    ir::program_t built = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1, .map_seed = 0};
    core::string_builder_t message = {.bytes = {.allocator = allocator}};
    // A constant's run, as every driver of the check gives one (plans/006-abstraction 04 R18).
    compile_time::state_t running = compile_time::state(allocator, &program, &registry, seed, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
    bool kept = semantic::resolve(source, specification->files.data[example->first_file].path, &registry, &interner, &list, &program, {.map_seed = seed}) &&
                semantic::check(&program, &registry, &interner, &list, &model, {.required_entry = core::text("main"), .map_seed = seed, .runner = compile_time::runner(&running)});
    compile_time::destroy(&running);
    bool compiled = kept && model.status == semantic::status_t::compiled && !diagnostics::has_errors(&list);
    kept = kept && !model.run_faulted && (!compiled || ir::build_program(&model, &program, &registry, &list, &built, {.map_seed = seed}) == ir::built_t::built);
    bool generating = compiled && kept && !diagnostics::has_errors(&list);
    kept = kept && (!generating || ir::verify_program(&built, &message) == ir::verified_t::held);
    for (uint32_t function = 0; generating && kept && function < built.functions.count; function++)
    {
        kept = !built.functions.data[function].built || ir::verify(&built, function, &message) == ir::verified_t::held;
        if (!kept)
        {
            printf("example #%.*s: the IR verifier refused function %u as built: %.*s\n", static_cast<int>(example->anchor.length), example->anchor.data, function, static_cast<int>(message.bytes.count), message.bytes.data);
        }
    }
    // The optimized level as the compiler generates it, each function's plain form copied before its passes (AQ286).
    core::array_t<ir::function_t> plain = {.allocator = allocator};
    uint32_t plain_count = 0;
    for (uint32_t level = 0; level < 2 && generating && kept; level++)
    {
        kept = level == 0 || core::resize(&plain, built.functions.count);
        for (uint32_t function = 0; level == 1 && function < built.functions.count && kept; function++)
        {
            kept = ir::copy_function(&plain.data[function], &built.functions.data[function], allocator);
            plain_count += kept ? 1 : 0;
            kept = kept && (!built.functions.data[function].built || ir::optimize(&built, function, &message) == ir::verified_t::held);
        }
        const codegen::options_t options = {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = seed, .unoptimized = {.data = plain.data, .count = level == 1 && plain_count == built.functions.count ? plain_count : 0}};
        bytecode::verified_program_t generated = {};
        codegen::generated_t outcome = codegen::generate(allocator, &built, &registry, level == 0 ? &list : &again, &generated, &message, options);
        kept = kept && outcome != codegen::generated_t::refused && _bytes_of(&generated, level == 0 ? &out->built : &out->optimized);
        bytecode::destroy(&generated);
    }
    kept = kept && diagnostics::finish(&list, &registry) && diagnostics::render_text(&list, &registry, &out->text) && diagnostics::render_json(&list, &registry, &out->json);
    core::destroy(&message.bytes);
    for (uint32_t function = 0; function < plain_count; function++)
    {
        ir::_destroy_body(&plain.data[function]);
    }
    core::destroy(&plain);
    ir::destroy(&built);
    semantic::destroy(&model);
    semantic::destroy(&program);
    diagnostics::destroy(&again);
    diagnostics::destroy(&list);
    core::destroy(&interner);
    source::destroy(&registry);
    return kept;
}

// Programs of the case's own, which hold what no example does, so a map's order has somewhere to show: errors in
// several modules, each with warnings, which `finish` drops by the module (a module that has an error reports none).
struct _own_file_t
{
    const char *path;
    const char *text;
};

static const _own_file_t _MODULES_WITH_ERRORS[] = {
    {"main.pyco", "import a\nimport b\nimport c\nimport d\n\nmain :: function() int {\n    return a.f() + b.f() + c.f() + d.f() + missing\n}\n"},
    {"a.pyco", "SPARE_A :: 1\n\nexport f :: function() int {\n    return missing_a\n}\n"},
    {"b.pyco", "SPARE_B :: 2\n\nexport f :: function() int {\n    return missing_b\n}\n"},
    {"c.pyco", "SPARE_C :: 3\n\nexport f :: function() int {\n    return missing_c\n}\n"},
    {"d.pyco", "SPARE_D :: 4\n\nexport f :: function() int {\n    return missing_d\n}\n"},
};

// `files` as one more example of `specification`, its texts the caller's, which outlive the run.
static bool _add_own(spec::specification_t *specification, const _own_file_t *files, uint32_t count)
{
    uint32_t example = specification->examples.count;
    uint32_t first_file = specification->files.count;
    bool kept = true;
    for (uint32_t file = 0; file < count && kept; file++)
    {
        kept = core::push(&specification->files, spec::example_file_t{.example = example, .path = core::text(files[file].path), .text = core::text(files[file].text), .offset = 0});
    }
    return kept && core::push(&specification->examples, spec::example_t{.fence = 0, .bytes = false, .anchor = core::text("the case's own"), .text = core::text(files[0].text), .hash = 0, .first_file = first_file, .file_count = count, .first_tag = 0, .tag_count = 0, .first_line_start = 0, .line_start_count = 0});
}

void compilations_are_the_same_under_any_map_seed(test::context_t *context)
{
    // V13, plans/003 10 R8: no output depends on a map's order. Every example of docs/language, 40 generated programs
    // and the case's own compiled twice through the internal pipeline, under two map seeds and on two allocators
    // filling each fresh byte with complementary patterns: the same diagnostics, as text and as JSON, and, where it
    // compiled, the same bytecode at O0 and optimized, to the byte.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    core::array_t<uint32_t> added = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _add_generated(context, &specification, &random, &generated, &added));
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, _MODULES_WITH_ERRORS, PYCO_SCRIPT_COUNT_OF(_MODULES_WITH_ERRORS)));
    const uint64_t SEEDS[2] = {1, 0x9E3779B97F4A7C15ull};
    uint32_t compared = 0;
    uint32_t with_bytes = 0;
    uint32_t with_diagnostics = 0;
    bool same = true;
    for (uint32_t index = 0; index < specification.examples.count && same; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        if (example.file_count == 0)
        {
            continue;
        }
        differential::filling_t fills[2] = {{.parent = context->allocator, .seed = 0x5A, .complement = false, .count = 0, .view = {}}, {.parent = context->allocator, .seed = 0x5A, .complement = true, .count = 0, .view = {}}};
        _seeded_t runs[2] = {};
        bool kept = true;
        for (uint32_t run = 0; run < 2 && kept; run++)
        {
            runs[run] = {.text = {.bytes = {.allocator = context->allocator}}, .json = {.bytes = {.allocator = context->allocator}}, .built = {.bytes = {.allocator = context->allocator}}, .optimized = {.bytes = {.allocator = context->allocator}}};
            kept = _compile_seeded(&specification, &example, differential::filling(&fills[run]), SEEDS[run], &runs[run]);
        }
        PYCO_SCRIPT_CHECK(context, kept);
        const char *differs = !core::equal(core::view(&runs[0].text), core::view(&runs[1].text))             ? "the diagnostics' text"
                              : !core::equal(core::view(&runs[0].json), core::view(&runs[1].json))           ? "the diagnostics' JSON"
                              : !core::equal(core::view(&runs[0].built), core::view(&runs[1].built))         ? "the bytecode as built"
                              : !core::equal(core::view(&runs[0].optimized), core::view(&runs[1].optimized)) ? "the bytecode optimized"
                                                                                                             : nullptr;
        if (kept && differs != nullptr)
        {
            printf("example %u (#%.*s): %s differ under map seeds %llu and %llu:\n%.*s---\n%.*s", index, static_cast<int>(example.anchor.length), example.anchor.data, differs, static_cast<unsigned long long>(SEEDS[0]), static_cast<unsigned long long>(SEEDS[1]),
                   static_cast<int>(runs[0].text.bytes.count), runs[0].text.bytes.data, static_cast<int>(runs[1].text.bytes.count), runs[1].text.bytes.data);
            same = false;
        }
        compared += kept ? 1 : 0;
        with_bytes += runs[0].built.bytes.count > 0 ? 1 : 0;
        with_diagnostics += runs[0].text.bytes.count > 0 ? 1 : 0;
        _destroy_seeded(&runs[0]);
        _destroy_seeded(&runs[1]);
    }
    printf("pyco-script-spec-tests: the map seed: %u examples compiled under two seeds alike, %u with bytecode, %u with diagnostics\n", compared, with_bytes, with_diagnostics);
    PYCO_SCRIPT_CHECK(context, same && compared > 400 && with_bytes > 100 && with_diagnostics > 100);
    _destroy_generated(&generated);
    core::destroy(&added);
    spec::destroy(&specification);
}

// The checker's fuzz's step (K7, plans/003 10 R18), which the source target shares (fuzz_source): the program `source`
// gives from `root` resolved and checked whole, `main` required, as the suite compiles every example. It must end in a
// model that dumps (`*sound`), with no crash, no hang and no assert, and whose errors are accounted for
// (errors_accounted_for, `*accounted`). One that compiles (`*compiled`) is carried through the IR and bytecode
// (_built_and_run). `*what` says why it failed.
static void _check_one(test::context_t *context, semantic::resolver_source_t source, core::string_view_t root, uint64_t step_budget, bool *sound, bool *accounted, bool *compiled, const char **what)
{
    source::registry_t registry = {.allocator = context->allocator};
    core::interner_t interner = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    semantic::program_t program = {.allocator = context->allocator};
    semantic::model_t model = {.allocator = context->allocator};
    ir::program_t built_ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    compile_time::state_t running = compile_time::state(context->allocator, &program, &registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
    *sound = semantic::resolve(source, root, &registry, &interner, &list, &program) && semantic::check(&program, &registry, &interner, &list, &model, {.required_entry = core::text("main"), .runner = compile_time::runner(&running)});
    compile_time::destroy(&running);
    *compiled = *sound && model.status == semantic::status_t::compiled && !diagnostics::has_errors(&list);
    *sound = *sound && (!*compiled || ir::build_program(&model, &program, &registry, &list, &built_ir) == ir::built_t::built) && diagnostics::finish(&list, &registry) && semantic::dump(&model, &program, &registry, &interner, &out);
    *what = !*sound ? "failed" : "left an error unreported";
    *accounted = !*sound || errors_accounted_for(&model);
    *sound = *sound && (!*compiled || _built_and_run(context, &model, &program, &registry, &interner, &built_ir, step_budget, what));
    ir::destroy(&built_ir);
    core::destroy(&out);
    semantic::destroy(&model);
    semantic::destroy(&program);
    diagnostics::destroy(&list);
    core::destroy(&interner);
    source::destroy(&registry);
}

void checker_survives_mutated_examples(test::context_t *context)
{
    // K7: an example of docs/language, or a generated program (plans/003 10 R1), with one of its files mutated
    // (_mutate), resolved and checked whole, `main` required, as the suite compiles every example. Each must end in a
    // model that dumps, with no crash, no hang and no assert, and whose errors are accounted for
    // (errors_accounted_for). One that compiles is carried through the IR (R11): built, verified, dumped, run,
    // optimized with the verifier after each pass, and run again alike, and, as built and as optimized, generated into
    // bytecode and run there alike (07 R11, _built_and_run). Its long run goes on `sanitize`.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    core::array_t<uint32_t> added = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _add_generated(context, &specification, &random, &generated, &added));
    uint32_t count = test::iterations(context, 2000);
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool sound = true;
    bool accounted = true;
    uint32_t carried = 0;     // compiled, and carried through the IR and bytecode
    uint32_t endings[2] = {}; // R7's refusals: the compile refused, no compiler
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
        const char *what = "failed";
        bool compiled = false;
        sound = built;
        if (built)
        {
            _check_one(context, source, specification.files.data[example.first_file].path, SOURCE_MOST_STEPS, &sound, &accounted, &compiled, &what);
        }
        carried += compiled ? 1 : 0;
        if (sound && !_refused_once(context->allocator, &files, test::next(&random), endings))
        {
            sound = false;
            what = "ended otherwise than refused, with one allocation refused,";
        }
        if (!sound || !accounted)
        {
            printf("the checker %s on %.*s, mutated to:\n%.*s\n", what, static_cast<int>(specification.files.data[file].path.length), specification.files.data[file].path.data, static_cast<int>(mutated.count), mutated.data);
        }
    }
    printf("pyco-script-spec-tests: the checker's fuzz: %u mutated examples, %u of them compiled and carried through the IR and bytecode\n", count, carried);
    printf("pyco-script-spec-tests: the checker's fuzz's refusals, one each (plans/003 10 R7): the compile refused %u, no compiler %u\n", endings[0], endings[1]);
    PYCO_SCRIPT_CHECK(context, sound && accounted);
    core::destroy(&mutated);
    core::destroy(&added);
    _destroy_generated(&generated);
    spec::destroy(&specification);
}

// ---- the IR over mutated programs (plans/003 06 R11) ---------------------------------------------------------------

// The other spellings of a token's family, which a mutation may put in its place: so a program that compiled likely
// still does, and runs another way.
static const char *const INTEGERS[] = {"0", "1", "2", "3", "7", "8", "31", "32", "63", "100", "127", "128", "255", "256", "32767", "65535", "2147483647", "4294967295"};
static const char *const ARITHMETIC[] = {"+", "-", "*", "/", "%"};
static const char *const BITWISE[] = {"&", "|", "^"};
static const char *const SHIFTS[] = {"<<", ">>"};
static const char *const COMPARISONS[] = {"==", "!=", "<", "<=", ">", ">="};
static const char *const LOGIC[] = {"&&", "||"};
static const char *const TRUTHS[] = {"true", "false"};

struct _family_t
{
    const char *const *spellings;
    uint32_t count;
};

static bool _family_of(syntax::token_kind_t kind, _family_t *family)
{
    switch (kind)
    {
    case syntax::token_kind_t::integer:
        *family = {INTEGERS, PYCO_SCRIPT_COUNT_OF(INTEGERS)};
        return true;
    case syntax::token_kind_t::plus:
    case syntax::token_kind_t::minus:
    case syntax::token_kind_t::star:
    case syntax::token_kind_t::slash:
    case syntax::token_kind_t::percent:
        *family = {ARITHMETIC, PYCO_SCRIPT_COUNT_OF(ARITHMETIC)};
        return true;
    case syntax::token_kind_t::ampersand:
    case syntax::token_kind_t::bar:
    case syntax::token_kind_t::caret:
        *family = {BITWISE, PYCO_SCRIPT_COUNT_OF(BITWISE)};
        return true;
    case syntax::token_kind_t::shift_left:
    case syntax::token_kind_t::shift_right:
        *family = {SHIFTS, PYCO_SCRIPT_COUNT_OF(SHIFTS)};
        return true;
    case syntax::token_kind_t::equal_equal:
    case syntax::token_kind_t::bang_equal:
    case syntax::token_kind_t::less:
    case syntax::token_kind_t::less_equal:
    case syntax::token_kind_t::greater:
    case syntax::token_kind_t::greater_equal:
        *family = {COMPARISONS, PYCO_SCRIPT_COUNT_OF(COMPARISONS)};
        return true;
    case syntax::token_kind_t::and_and:
    case syntax::token_kind_t::bar_bar:
        *family = {LOGIC, PYCO_SCRIPT_COUNT_OF(LOGIC)};
        return true;
    case syntax::token_kind_t::keyword_true:
    case syntax::token_kind_t::keyword_false:
        *family = {TRUTHS, PYCO_SCRIPT_COUNT_OF(TRUTHS)};
        return true;
    default:
        return false;
    }
}

// `original` with one to three of its literals or operators each spelled as another of its family. False when
// `mutated` can't grow.
static bool _mutate_values(const allocator_t *allocator, test::random_t *random, core::string_view_t original, core::array_t<char> *mutated)
{
    _parsed_t parsed = {};
    _parse(allocator, original, &parsed);
    uint32_t base = parsed.parsed ? source::file(&parsed.registry, parsed.file).base : 0;
    uint32_t candidates = 0;
    for (uint32_t token = 0; parsed.parsed && token < parsed.tree.tokens.tokens.count; token++)
    {
        _family_t family = {};
        candidates += _family_of(syntax::kind(parsed.tree.tokens.tokens.data[token]), &family) ? 1 : 0;
    }
    // Each candidate is replaced with a chance that makes one to three replacements likely.
    uint32_t chance = candidates > 0 ? (candidates + 1) / 2 : 1;
    core::clear(mutated);
    bool built = true;
    uint32_t copied = 0;
    for (uint32_t token = 0; parsed.parsed && token < parsed.tree.tokens.tokens.count && built; token++)
    {
        const syntax::token_t &row = parsed.tree.tokens.tokens.data[token];
        _family_t family = {};
        if (!_family_of(syntax::kind(row), &family) || test::below(random, chance) != 0)
        {
            continue;
        }
        uint32_t start = row.start._value - base;
        for (; copied < start && built; copied++)
        {
            built = core::push(mutated, original.data[copied]);
        }
        core::string_view_t spelling = core::text(family.spellings[test::below(random, family.count)]);
        for (uint32_t index = 0; index < spelling.length && built; index++)
        {
            built = core::push(mutated, spelling.data[index]);
        }
        copied = start + row.length;
    }
    for (; copied < original.length && built; copied++)
    {
        built = core::push(mutated, original.data[copied]);
    }
    _destroy(&parsed);
    return built;
}

// AQ361: a compile that meets a call's diagnostic, its arguments too few or too many or of the wrong type, ends
// `refused` with any one of its allocations refused, never `failed` as if the source alone had failed: l100's checker
// fuzz (seed 249061456) refused allocation 132 of 141 of 22's parse example with `parse_float[float64]()`, and the
// `strings` call's note dropped the refusal. Each program is compiled once with every allocation of its compile refused
// in turn, through pyco_script.h as a host compiles (differential::refuses_cleanly): the strings calls' paths (a
// type-argued call missing or past its argument, an untyped one, an argument of the wrong type, the type argument of
// the wrong kind), and the neighbours, a `math` call's and a script function's arguments too few or too many.
void a_calls_diagnostic_ends_refused_at_any_allocation(test::context_t *context)
{
    static const char *const PROGRAMS[] = {
        ("import strings\n\nmain :: function() (?int, ?int, ?uint8, ?int, ?float, ?float64, ?float) {\n    return strings.parse_int[int](\"-42\"), strings.parse_int[int](\"007\"), strings.parse_int[uint8](\"300\"),\n"
         "        strings.parse_int[int](\" 1\"), strings.parse_float[float](\".5\"), strings.parse_float[float64](),\n        strings.parse_float[float](\"1_000.0\")\n}\n"),
        "import strings\n\nmain :: function() ?int {\n    return strings.parse_int[int](\"1\", \"2\")\n}\n",
        "import strings\n\nmain :: function() string {\n    return strings.repeat(\"ab\")\n}\n",
        "import strings\n\nmain :: function() string {\n    return strings.pad_left(\"x\", \"3\", ' ')\n}\n",
        "import strings\n\nmain :: function() ?int {\n    return strings.parse_int[int](5)\n}\n",
        "import strings\n\nmain :: function() ?float {\n    return strings.parse_float[int](\"1\")\n}\n",
        "import math\n\nmain :: function() float {\n    return math.sqrt(1.0, 2.0)\n}\n",
        "twice :: function(a int, b int) int {\n    return a + b\n}\n\nmain :: function() int {\n    return twice(1) + twice(1, 2, 3)\n}\n",
    };
    for (uint32_t index = 0; index < sizeof(PROGRAMS) / sizeof(PROGRAMS[0]); index++)
    {
        const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = core::text(PROGRAMS[index])};
        differential::hosted_input_t hosted = {.files = {.data = &file, .count = 1}, .calls = false, .results = {}, .result_count = 0, .judged = false, .trap = {}, .result_bits = {}};
        differential::refusal_report_t refusal = {};
        // The first draw counts the compile's allocations; then each is refused in turn (draw 3(k - 1): the
        // compile's part, its k-th allocation).
        bool clean = differential::refuses_cleanly(context->allocator, &hosted, 0, &refusal);
        uint64_t allocations = refusal.allocations;
        for (uint64_t k = 2; k <= allocations && clean; k++)
        {
            clean = differential::refuses_cleanly(context->allocator, &hosted, 3 * (k - 1), &refusal);
        }
        if (!clean)
        {
            printf("program %u, allocation %llu of %llu refused: %s (compiled %u)\n%s", index, static_cast<unsigned long long>(refusal.refused_at), static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled, PROGRAMS[index]);
        }
        PYCO_SCRIPT_CHECK(context, clean && allocations > 10);
    }
}

// Every allocation of `files`' compile refused in turn, as a host compiles it (R7): each must end refused, with nothing
// leaked. False, the program and the allocation printed, at the first that does not.
static bool _refused_at_every_allocation(test::context_t *context, core::view_t<const differential::hosted_file_t> files, const char *name)
{
    differential::hosted_input_t hosted = {.files = files, .calls = false, .results = {}, .result_count = 0, .judged = false, .trap = {}, .result_bits = {}};
    differential::refusal_report_t refusal = {};
    // The first draw counts the compile's allocations; then each is refused in turn (draw 3(k - 1): the compile's
    // part, its k-th allocation).
    bool clean = differential::refuses_cleanly(context->allocator, &hosted, 0, &refusal);
    uint64_t allocations = refusal.allocations;
    for (uint64_t k = 2; k <= allocations && clean; k++)
    {
        clean = differential::refuses_cleanly(context->allocator, &hosted, 3 * (k - 1), &refusal);
    }
    if (!clean)
    {
        printf("%s: allocation %llu of %llu refused: %s (compiled %u)\n", name, static_cast<unsigned long long>(refusal.refused_at), static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled);
    }
    return clean && allocations > 10;
}

void compile_time_runs_end_refused_at_any_allocation(test::context_t *context)
{
    // plans/006-abstraction 04 R5: every example of 18 and 06 (06's defaults, its calls 04-2's), each allocation of
    // its compile refused in turn, the allocations of a constant's run inside the compile among them: the compile's
    // allocator refusing is the compile `refused`, through the run's wrapper's record, on every path the examples
    // reach. Then one program for each end a run's allocation can have (R5): its value made, the language's memory
    // limit (E9903, the context's count refusing), the copy of its trap's message (E1802, AQ588), and the run's own
    // `out_of_memory` (E1802, a length past R1's bound, refused before any count), each swept so too.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    uint32_t swept = 0;
    bool clean = true;
    for (uint32_t index = 0; index < specification.examples.count && clean; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        core::string_view_t path = specification.documents.data[specification.fences.data[example.fence].document].path;
        bool chapter = core::starts_with(path, core::text("docs/language/18-")) || core::starts_with(path, core::text("docs/language/06-"));
        if (!chapter || example.file_count == 0 || example.bytes)
        {
            continue;
        }
        core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
        bool kept = true;
        for (uint32_t file = 0; file < example.file_count && kept; file++)
        {
            const spec::example_file_t &one = specification.files.data[example.first_file + file];
            kept = core::push(&files, {.path = one.path, .text = one.text});
        }
        PYCO_SCRIPT_REQUIRE(context, kept);
        char name[256];
        snprintf(name, sizeof(name), "%.*s:%u", static_cast<int>(path.length), path.data, specification.fences.data[example.fence].line);
        clean = _refused_at_every_allocation(context, {.data = files.data, .count = files.count}, name);
        swept++;
        core::destroy(&files);
    }
    printf("pyco-script-spec-tests: every allocation refused in turn in %u examples of 18 and 06\n", swept);
    PYCO_SCRIPT_CHECK(context, clean && swept > 25);
    static const char *const ENDS[][2] = {
        {"a run's value made", "squares :: function(count int) []int {\n    made := []int{}\n    for at in 0 ..< count {\n        made.push(at * at)\n    }\n    return made\n}\n\nSQUARES :: squares(8)\n\nmain :: function() int {\n    return SQUARES[7]\n}\n"},
        {"a run past the memory limit (E9903)", "big :: function() int {\n    made := []int{}\n    made.reserve(20000000)\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n"},
        {"a run's trap with a message (E1802), its copy refused (AQ588)", "checked :: function(health int) int {\n    assert(health > 0, \"health must stay positive, is {health}\")\n    return health\n}\n\nSTART :: checked(-5)\n\nmain :: function() int {\n    return START\n}\n"},
        {"a run's own out_of_memory (E1802)", "big :: function() int {\n    made := []int{}\n    made.reserve(int64(3000000000))\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N\n}\n"},
    };
    for (const auto &end : ENDS)
    {
        const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = core::text(end[1])};
        PYCO_SCRIPT_CHECK(context, _refused_at_every_allocation(context, {.data = &file, .count = 1}, end[0]));
    }
    spec::destroy(&specification);
}

void the_abstraction_chapters_end_refused_at_any_allocation(test::context_t *context)
{
    // Every example of 12, 13 and 14 (M4b's chapters), each allocation of its compile refused in turn: a refusal is
    // carried to the compile's end on every path the specification's examples reach. Three refusals stage 02's code did
    // not carry (AQ444, AQ446, and l0620's in E0615's walk) were each found by one fuzzed draw, while the checker's own
    // sweep held programs that reached none of their paths; here every path an example reaches is swept. Then
    // l0620's program, 13's E0615 example mutated, the walk's reproduction.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    uint32_t swept = 0;
    bool clean = true;
    for (uint32_t index = 0; index < specification.examples.count && clean; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        core::string_view_t path = specification.documents.data[specification.fences.data[example.fence].document].path;
        bool chapter = core::starts_with(path, core::text("docs/language/12-")) || core::starts_with(path, core::text("docs/language/13-")) || core::starts_with(path, core::text("docs/language/14-"));
        if (!chapter || example.file_count == 0 || example.bytes)
        {
            continue;
        }
        core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
        bool kept = true;
        for (uint32_t file = 0; file < example.file_count && kept; file++)
        {
            const spec::example_file_t &one = specification.files.data[example.first_file + file];
            kept = core::push(&files, {.path = one.path, .text = one.text});
        }
        PYCO_SCRIPT_REQUIRE(context, kept);
        char name[256];
        snprintf(name, sizeof(name), "%.*s:%u", static_cast<int>(path.length), path.data, specification.fences.data[example.fence].line);
        clean = _refused_at_every_allocation(context, {.data = files.data, .count = files.count}, name);
        swept++;
        core::destroy(&files);
    }
    printf("pyco-script-spec-tests: every allocation refused in turn in %u examples of 12, 13 and 14\n", swept);
    PYCO_SCRIPT_CHECK(context, clean && swept > 25);
    static const char MUTATED[] = "sized :: interface {\n    size :: function() int,\n}\n\nline :: struct { lengthlength int }\n\nline.size :: function() int {\n    return this.length\n}\n\n"
                                  "holder :: struct { item sized, tag int }\n\nmain :: function() int {\n    given := holder { .item = line { .length = 3 }, .tag = 1 }\n"
                                  "    blank := holder { .tag = 2 }\n    return given.item.size() + blank.tag\n}\n";
    const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = core::text(MUTATED)};
    PYCO_SCRIPT_CHECK(context, _refused_at_every_allocation(context, {.data = &file, .count = 1}, "13's E0615 example mutated (l0620)"));
    // 14's E1404 example mutated, its body's error reported again in its instance's hidden list (AQ464: l0631, the
    // checker fuzz on fedb2af, seed 2510711114).
    static const char INSTANCE[] = "bigger :: function[T](first T, second T) bool {\n    ret}rn first > second\n}\n\nmain :: function() bool {\n    return bigger(1, 2)\n}\n";
    const differential::hosted_file_t instance = {.path = core::text("main.pyco"), .text = core::text(INSTANCE)};
    PYCO_SCRIPT_CHECK(context, _refused_at_every_allocation(context, {.data = &instance, .count = 1}, "14's E1404 example mutated (AQ464)"));
    // 14's first example mutated, `largest`'s result type removed, so its `return` is in error and its instances'
    // checks report into their hidden lists (l0631, the checker fuzz on fedb2af, seed 4002314268, allocation 175 of
    // 199).
    static const char RESULTLESS[] = "largest :: function[T: ordered](first T, second T)  {\n    return if first > second then first else second\n}\n\n"
                                     "default_of :: function[T: defaulted]() T {\n    return T{}\n}\n\nstack[T] :: struct { items []T }\n\n"
                                     "stack[T].push :: mutable function(item T) {\n    this.items.push(item)\n}\n\nstack[T].top :: function() ?T {\n    return this.items.last()\n}\n\n"
                                     "main :: function() (int, float, ?string, int) {\n    names := stack[string]{}\n    names.push(\"ana\")\n    names.push(\"bo\")\n"
                                     "    return largest(3, 7), largest(2.5, 1.5), names.top(), default_of[int]()\n}\n";
    const differential::hosted_file_t resultless = {.path = core::text("main.pyco"), .text = core::text(RESULTLESS)};
    PYCO_SCRIPT_CHECK(context, _refused_at_every_allocation(context, {.data = &resultless, .count = 1}, "14's first example mutated (l0631, seed 4002314268)"));
    // 14's third example mutated, `smallest`'s result type removed (l0631, the release checker fuzz's process 3 on
    // fedb2af, allocation 202 of 211): the same shape.
    static const char SMALLEST[] = "distinct_count :: function[T: hashable](&values []T) int {\n    seen := [T: bool]{}\n    for value in values {\n        seen[value] = true\n    }\n    return seen.length()\n}\n\n"
                                   "smallest :: function[T: numeric](&values []T)  {\n    result := T.MAXIMUM\n    for value in values {\n        result = min(result, value)\n    }\n    return result\n}\n\n"
                                   "main :: function() (int, int8) {\n    numbers := [3, 1, 3, 2]\n    small := [int8(5), int8(-2)]\n    return distinct_count(numbers), smallest(small)\n}\n";
    const differential::hosted_file_t smallest = {.path = core::text("main.pyco"), .text = core::text(SMALLEST)};
    PYCO_SCRIPT_CHECK(context, _refused_at_every_allocation(context, {.data = &smallest, .count = 1}, "14's third example mutated (l0631, process 3)"));
    spec::destroy(&specification);
}

void ir_survives_mutated_programs(test::context_t *context)
{
    // R11: an example that runs (one with a value or a trap tag, so it compiles), or a generated program (plans/003 10
    // R1), its main.pyco's literals and operators respelled (_mutate_values), so most still compile and run some other
    // way: into a trap, a loop that spends its budget, a branch the original never took. Each that compiles is built,
    // verified, dumped, run, optimized and run again, and generated into bytecode and run there as built and as
    // optimized (_built_and_run), as the checker's fuzz carries its own. Its long run goes on `sanitize`.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    core::array_t<uint32_t> running = {.allocator = context->allocator};
    for (uint32_t example = 0; example < specification.examples.count; example++)
    {
        const spec::example_t &shown = specification.examples.data[example];
        bool runs = false;
        for (uint32_t tag = 0; tag < shown.tag_count; tag++)
        {
            spec::tag_kind_t kind = specification.tags.data[shown.first_tag + tag].kind;
            runs = runs || kind == spec::tag_kind_t::value || kind == spec::tag_kind_t::trap;
        }
        PYCO_SCRIPT_REQUIRE(context, !runs || core::push(&running, example));
    }
    PYCO_SCRIPT_REQUIRE(context, running.count > 50);
    test::random_t random = {.state = test::seed(context)};
    // Generated programs run too, so each joins the examples that do (plans/003 10 R1).
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _add_generated(context, &specification, &random, &generated, &running));
    uint32_t count = test::iterations(context, 2000);
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool sound = true;
    uint32_t carried = 0;
    uint32_t endings[2] = {}; // R7's refusals: the compile refused, no compiler
    for (uint32_t step = 0; step < count && sound; step++)
    {
        const spec::example_t &example = specification.examples.data[running.data[test::below(&random, running.count)]];
        uint32_t file = example.first_file;
        bool built = _mutate_values(context->allocator, &random, specification.files.data[file].text, &mutated);
        _mutated_example_t files = {.specification = &specification, .example = &example, .mutated_file = file, .mutated_text = {.data = mutated.data, .length = mutated.count}};
        semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .is_host_module = _example_host};
        source::registry_t registry = {.allocator = context->allocator};
        core::interner_t interner = {.allocator = context->allocator};
        diagnostics::list_t list = {.allocator = context->allocator};
        semantic::program_t program = {.allocator = context->allocator};
        semantic::model_t model = {.allocator = context->allocator};
        ir::program_t built_ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
        compile_time::state_t compiling = compile_time::state(context->allocator, &program, &registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
        sound = built && semantic::resolve(source, specification.files.data[example.first_file].path, &registry, &interner, &list, &program) &&
                semantic::check(&program, &registry, &interner, &list, &model, {.required_entry = core::text("main"), .runner = compile_time::runner(&compiling)});
        compile_time::destroy(&compiling);
        bool compiled = sound && model.status == semantic::status_t::compiled && !diagnostics::has_errors(&list);
        sound = sound && (!compiled || ir::build_program(&model, &program, &registry, &list, &built_ir) == ir::built_t::built) && diagnostics::finish(&list, &registry);
        const char *what = sound && model.run_faulted ? "faulted in a constant's run" : "failed";
        sound = sound && !model.run_faulted && (!compiled || _built_and_run(context, &model, &program, &registry, &interner, &built_ir, SOURCE_MOST_STEPS, &what));
        carried += compiled ? 1 : 0;
        if (sound && !_refused_once(context->allocator, &files, test::next(&random), endings))
        {
            sound = false;
            what = "ended otherwise than refused, with one allocation refused,";
        }
        if (!sound)
        {
            printf("the IR %s on %.*s, mutated to:\n%.*s\n", what, static_cast<int>(specification.files.data[file].path.length), specification.files.data[file].path.data, static_cast<int>(mutated.count), mutated.data);
        }
        ir::destroy(&built_ir);
        semantic::destroy(&model);
        semantic::destroy(&program);
        diagnostics::destroy(&list);
        core::destroy(&interner);
        source::destroy(&registry);
    }
    printf("pyco-script-spec-tests: the IR's fuzz: %u mutated programs, %u of them compiled and carried through the IR and bytecode\n", count, carried);
    printf("pyco-script-spec-tests: the IR's fuzz's refusals, one each (plans/003 10 R7): the compile refused %u, no compiler %u\n", endings[0], endings[1]);
    PYCO_SCRIPT_CHECK(context, sound && carried > 0);
    core::destroy(&mutated);
    core::destroy(&running);
    _destroy_generated(&generated);
    spec::destroy(&specification);
}

// ---- the source target (plans/003 10 R18, R20) ----------------------------------------------------------------------

// One file's text as the resolver's source: `main.pyco`, alone.
struct _one_file_t
{
    core::string_view_t text;
};

static bool _one_file_list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
{
    PYCO_SCRIPT_UNUSED(user_data);
    return directory.length > 0 || core::push(paths, core::text("main.pyco"));
}

static bool _one_file_read(void *user_data, core::string_view_t path, core::string_view_t *text)
{
    *text = static_cast<const _one_file_t *>(user_data)->text;
    return core::equal(path, core::text("main.pyco"));
}

// How a host's compile of `text` ended at one level.
static pyco_script::compiled_t _compiled_by_the_api(core::string_view_t text, bool unoptimized)
{
    pyco_script::compiler_t *compiler = pyco_script::create_compiler();
    if (compiler == nullptr)
    {
        return pyco_script::compiled_t::refused;
    }
    pyco_script::program_t *program = nullptr;
    pyco_script::compiled_t compiled = pyco_script::compile_text(compiler, {.data = text.data, .length = text.length}, {.root = {}, .files = {}, .required_entry = {.data = "main", .length = 4}, .unoptimized = unoptimized, .without_debug_info = false, .warnings_as_errors = false}, &program);
    if (program != nullptr)
    {
        pyco_script::destroy(program);
    }
    pyco_script::destroy(compiler);
    return compiled;
}

bool fuzz_source(void *user_data, const uint8_t *data, size_t size)
{
    // The bytes are main.pyco, alone: the checker's fuzz's step (_check_one), and then a host's compile through
    // pyco_script.h at O0 and optimized, neither refused nor faulted and the two ending alike. False with the failure
    // printed.
    test::context_t *context = static_cast<test::context_t *>(user_data);
    _one_file_t file = {.text = {.data = reinterpret_cast<const char *>(data), .length = static_cast<uint32_t>(size)}};
    semantic::resolver_source_t source = {.user_data = &file, .list = _one_file_list, .read = _one_file_read, .is_host_module = _example_host};
    bool sound = false;
    bool accounted = false;
    bool compiled = false;
    const char *what = "failed";
    _check_one(context, source, core::text("main.pyco"), source_step_budget(size, _source_work), &sound, &accounted, &compiled, &what);
    if (sound && accounted)
    {
        pyco_script::compiled_t unoptimized = _compiled_by_the_api(file.text, true);
        pyco_script::compiled_t optimized = _compiled_by_the_api(file.text, false);
        sound = unoptimized == optimized && unoptimized != pyco_script::compiled_t::refused && unoptimized != pyco_script::compiled_t::faulted;
        what = unoptimized != optimized ? "compiled through pyco_script.h unlike at the two levels" : "was refused or faulted through pyco_script.h";
    }
    if (!sound || !accounted)
    {
        printf("fuzz failure: the source target: the checker %s\nmain.pyco:\n%.*s\n", what, static_cast<int>(file.text.length), file.text.data);
    }
    return sound && accounted;
}

size_t mutate_source(void *user_data, test::random_t *random, uint8_t *data, size_t size, size_t capacity)
{
    // One of the checker's fuzz's mutations (_mutate) or the IR fuzz's (_mutate_values), drawn by the engine's
    // generator, in place; 0 when it made nothing that fits.
    test::context_t *context = static_cast<test::context_t *>(user_data);
    core::string_view_t original = {.data = reinterpret_cast<const char *>(data), .length = static_cast<uint32_t>(size)};
    core::array_t<char> mutated = {.allocator = context->allocator};
    bool built = test::below(random, 2) == 0 ? _mutate(context->allocator, random, original, &mutated) : _mutate_values(context->allocator, random, original, &mutated);
    size_t made = built && mutated.count <= capacity ? mutated.count : 0;
    if (made > 0)
    {
        memmove(data, mutated.data, made);
    }
    core::destroy(&mutated);
    return made;
}

// The source target's seeds: every example of one file, GENERATED_SEEDS programs of one file generated at the case's
// seed, tests/corpus/generator's files (plans/003 10 Q17), and tests/corpus/source's (005-data 11 R17).
constexpr uint32_t GENERATED_SEEDS = 500;
// An input's bytes at most: past the largest seed, which is cut to it otherwise.
constexpr uint32_t SOURCE_MAXIMUM_SIZE = 32768;
// The case's inputs on the fuzz preset, sized to under 30 s as R3's ctest runs are (plans/003 10 Q18): at 10-3-1,
// 20,000 took 52.3 s on the standing seed under lldb, so 8,000.
constexpr uint32_t SOURCE_INPUTS = 8000;

static bool _read_corpus_file(const char *path, core::array_t<char> *text)
{
    FILE *opened = test::open_input(path, "rb");
    if (opened == nullptr)
    {
        return false;
    }
    char buffer[4096];
    size_t read = 0;
    bool kept = true;
    while ((read = fread(buffer, 1, sizeof(buffer), opened)) > 0 && kept)
    {
        for (size_t index = 0; index < read && kept; index++)
        {
            kept = core::push(text, buffer[index]);
        }
    }
    fclose(opened);
    return kept;
}

void sources_fuzzed_by_coverage(test::context_t *context)
{
    // R20: the source target run by the coverage-guided engine (tests/fuzzer), its corpus grown from the seeds, with
    // feedback, the compares, Pyco Script's dictionary and the structured mutator, for a fixed number of inputs on the
    // case's seed: no input may fail. Without the instrumentation the engine runs as a plain mutator (R23).
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    core::array_t<fuzzer::seed_t> seeds = {.allocator = context->allocator};
    for (uint32_t example = 0; example < specification.examples.count; example++)
    {
        const spec::example_t &shown = specification.examples.data[example];
        core::string_view_t text = shown.file_count == 1 ? specification.files.data[shown.first_file].text : core::string_view_t{};
        PYCO_SCRIPT_REQUIRE(context, text.length == 0 || core::push(&seeds, {.data = reinterpret_cast<const uint8_t *>(text.data), .size = text.length}));
    }
    uint32_t from_examples = seeds.count;
    test::random_t random = {.state = test::seed(context)};
    generator::options_t one_file = generator::DEFAULT_OPTIONS;
    one_file.module_most = 1;
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    for (uint32_t index = 0; index < GENERATED_SEEDS; index++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, one_file, &program) && core::push(&generated, program));
    }
    for (uint32_t index = 0; index < generated.count; index++)
    {
        core::string_view_t text = generator::text(&generated.data[index], 0);
        PYCO_SCRIPT_REQUIRE(context, core::push(&seeds, {.data = reinterpret_cast<const uint8_t *>(text.data), .size = text.length}));
    }
    core::array_t<core::array_t<char>> corpus = {.allocator = context->allocator};
    // The generator's corpus and the source target's own, its findings and the programs held for their cost (11 R17),
    // each listed at run time (test::list_files), so a file added to either changes no binary.
    const char *const directories[] = {PYCO_SCRIPT_GENERATOR_CORPUS_DIRECTORY, PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY};
    uint32_t from_directory[2] = {};
    bool read = true;
    for (uint32_t directory = 0; directory < PYCO_SCRIPT_COUNT_OF(directories) && read; directory++)
    {
        test::file_names_t names = {};
        PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, directories[directory], ".pyco", &names));
        const char *at = names.bytes;
        for (uint32_t index = 0; index < names.count && read; index++, at += strlen(at) + 1)
        {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", directories[directory], at);
            read = core::push(&corpus, core::array_t<char>{.allocator = context->allocator}) && _read_corpus_file(path, &corpus.data[corpus.count - 1]);
            from_directory[directory] += read ? 1 : 0;
        }
        test::destroy(&names);
    }
    PYCO_SCRIPT_REQUIRE(context, read);
    for (uint32_t index = 0; index < corpus.count; index++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&seeds, {.data = reinterpret_cast<const uint8_t *>(corpus.data[index].data), .size = corpus.data[index].count}));
    }
    printf("pyco-script-spec-tests: the source target's seeds: %u examples of one file, %u generated programs, %u from the generator's corpus, %u from the source target's\n", from_examples, generated.count, from_directory[0],
           from_directory[1]);
    uint32_t dictionary_count = 0;
    const core::string_view_t *dictionary = fuzzer::pyco_dictionary(&dictionary_count);
    fuzzer::options_t options = {.seed = test::seed(context),
                                 .inputs = test::iterations(context, fuzzer::instrumented() ? SOURCE_INPUTS : 2000),
                                 .maximum_size = SOURCE_MAXIMUM_SIZE,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = dictionary,
                                 .dictionary_count = dictionary_count,
                                 .structured = mutate_source,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = SOURCE_INPUT_MILLISECONDS,
                                 .progress_every = 0,
                                 .name = "the source target",
                                 .corpus_path = nullptr};
    run_coverage_target(context, "sources_fuzzed_by_coverage", fuzz_source, options, {seeds.data, seeds.count});
    printf("pyco-script-spec-tests: the source target: %u entries run, %u of the runs passed over at the interpreter's cap (AQ198), %u at the work cap (AQ200), %u at the unpaid work cap (AQ201)\n", _runs_made, _runs_capped,
           _runs_work_capped, _runs_unpaid);
    for (uint32_t index = 0; index < corpus.count; index++)
    {
        core::destroy(&corpus.data[index]);
    }
    core::destroy(&corpus);
    _destroy_generated(&generated);
    core::destroy(&seeds);
    spec::destroy(&specification);
}
