// tests/spec/library_tests.cpp - the library held to the specification's own text, listed in run_tests.cpp's table
// (plans/003 03 R6): the code table against the catalogue, the JSON renderer against the README's example, and the
// parser and the checker over the examples, mutated (03, 04 K7). They read docs/language through the reader, as every
// case of the suite does.

#include "cases.h"

#include "differential/differential.h"
#include "differential/drawn_layouts.h"
#include "differential/host_walk.h"
#include "differential/tested_host.h"
#include "fuzzer/fuzzer.h"
#include "generator/generator.h"
#include "test_host/test_host.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/bytecode/block.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/atomic.h>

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

// interpreter::run of the entry, its host's functions the test host's. A program that calls them is generated first,
// and one codegen refuses there, at a limit of its own, is no run: `capped`, passed over as the cap's end is.
static interpreter::ran_t _interpret(test::context_t *context, const source::registry_t *registry, const ir::program_t *built, const interpreter::limits_t &limits, differential::compared_host_t *hosted,
                                     interpreter::outcome_t *outcome, core::string_builder_t *out, core::view_t<const ir::function_t> plain)
{
    interpreter::ran_t ran = interpreter::ran_t::refused;
    differential::compared_t compared = differential::interpret(context->allocator, built, registry, static_cast<uint32_t>(built->entry), limits, hosted, outcome, &ran, out, plain);
    if (compared == differential::compared_t::limited)
    {
        core::clear(&out->bytes);
        return interpreter::ran_t::capped;
    }
    return compared == differential::compared_t::alike ? ran : interpreter::ran_t::refused;
}

static bool _bytecode_alike(test::context_t *context, const source::registry_t *registry, const ir::program_t *built, bool runs, const interpreter::outcome_t *expected, const interpreter::limits_t &limits, const char *stage,
                            differential::input_work_t *work, bytecode::verified_program_t *program, const char **what, differential::compared_host_t *hosted, core::view_t<const ir::function_t> plain = {})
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
        compared = differential::run_alike(context->allocator, built, registry, static_cast<uint32_t>(built->entry), limits, expected, program, &out, work, plain, hosted);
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
    differential::tested_host_t tested = {};
    differential::make_tested_host(&tested);
    if (runs)
    {
        interpreter::ran_t ran = _interpret(context, registry, built, limits, &tested.hosted, &unoptimized, &out, {});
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
    sound = sound && _bytecode_alike(context, registry, built, runs, &unoptimized, limits, "built", &work, &built_bytecode, what, &tested.hosted);
    tested.hosted.keep(tested.hosted.user);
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
    core::view_t<const ir::function_t> plain_forms = {.data = plain.data, .count = plain_count == built->functions.count ? plain_count : 0};
    interpreter::ran_t optimized_ran = sound && runs ? _interpret(context, registry, built, limits, &tested.hosted, &optimized, &out, plain_forms) : interpreter::ran_t::ran;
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
    sound = sound && _bytecode_alike(context, registry, built, runs, &optimized, limits, "optimized", &work, &optimized_bytecode, what, &tested.hosted, plain_forms);
    core::clear(&out.bytes);
    if (sound && runs && !tested.hosted.as_kept(tested.hosted.user, &out)) // AQ768
    {
        printf("the optimized run: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        sound = false;
        *what = "optimized IR that told its host otherwise";
    }
    core::clear(&out.bytes);
    // A program not generated at both levels (a function left unbuilt, a limit met, a refusal) has no two to compare.
    if (sound && bytecode::program(&built_bytecode)->block != nullptr && bytecode::program(&optimized_bytecode)->block != nullptr && !differential::named_alike(bytecode::program(&built_bytecode), bytecode::program(&optimized_bytecode), &out))
    {
        printf("the optimized bytecode: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
        sound = false;
        *what = "optimized bytecode that names its functions unlike the built bytecode";
    }
    differential::destroy(&tested);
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

// Each function's places as E9917 counts them, codegen's count held to the verifier's at both levels, when a case asks
// for it (plans/006-abstraction 05 AQ622): `most`, a level's largest; `functions`, how many have any; `differs`, what
// was wrong and in which function, or null.
struct _places_t
{
    uint32_t most[2];
    uint32_t functions;
    const char *differs;
    uint32_t function;
    uint32_t codegen;
    uint32_t verifier;
};

// The program `options` generated at `level` generated again with its functions' places counted, held to the verifier's
// count of the same bytecode, function by function; then under lower limits of codegen's: as built, its largest
// function's places generate and one less is E9917, and the optimized level, which decides E9917 by the forms as
// built, generates under the largest of those, a function past it in its form as built (AQ628). False when an
// allocator refused.
static bool _places_counted(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, const codegen::options_t &options, uint32_t level, _places_t *places)
{
    core::array_t<uint32_t> counts = {.allocator = allocator};
    uint32_t functions = ir->functions.count;
    bool kept = core::resize(&counts, 2 * functions); // codegen's, then the verifier's
    for (uint32_t run = 0; run < 3 && kept && places->differs == nullptr; run++)
    {
        // Run 0 has no limit; run 1 the largest of the forms as built; run 2, as built alone, one less.
        uint32_t limit = run == 0 ? 0 : places->most[0] - (run - 1);
        if ((run > 0 && limit == 0) || (run == 2 && level == 1))
        {
            break;
        }
        codegen::options_t counted = options;
        counted.slots_maximum = limit;
        counted.places = counts.data;
        diagnostics::list_t list = {.allocator = allocator};
        core::string_builder_t message = {.bytes = {.allocator = allocator}};
        bytecode::verified_program_t program = {};
        codegen::generated_t outcome = codegen::generate(allocator, ir, registry, &list, &program, &message, counted);
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = outcome != codegen::generated_t::generated ? bytecode::verified_t::accepted
                                                                                   : bytecode::verify(allocator, bytecode::program(&program), &rejection, bytecode::verify_options_t{.audit_pins = false, .places = counts.data + functions});
        kept = outcome != codegen::generated_t::refused && verified != bytecode::verified_t::refused;
        if (outcome != (run == 2 ? codegen::generated_t::limited : codegen::generated_t::generated) || verified != bytecode::verified_t::accepted)
        {
            *places = {.most = {places->most[0], places->most[1]}, .functions = places->functions, .differs = run == 2 ? "one place short of the largest function's was no E9917" : "it did not generate", .function = functions, .codegen = limit, .verifier = 0};
        }
        for (uint32_t function = 0; function < functions && kept && outcome == codegen::generated_t::generated && places->differs == nullptr; function++)
        {
            uint32_t count = counts.data[function];
            bool over = limit != 0 && count > limit;
            if (count != counts.data[functions + function] || over)
            {
                places->differs = over ? "a function of more places than the limit was generated" : "codegen's count of a function's places is not the verifier's";
                places->function = function;
                places->codegen = count;
                places->verifier = counts.data[functions + function];
            }
            places->most[level] = run == 0 && count > places->most[level] ? count : places->most[level];
            places->functions += run == 0 && count > 0 ? 1 : 0;
        }
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        diagnostics::destroy(&list);
    }
    core::destroy(&counts);
    return kept;
}

// `example` compiled through the internal pipeline as the API compiles, every map the compilation makes seeded with
// `seed` and everything allocated from `allocator`: resolved, checked with `main` required, built, each function
// verified as built (api/compiler.cpp), generated with debug info, then optimized and generated again. False when an
// allocator refused, or when the verifier refused a function, its message printed, so codegen never reads a program
// the API would not give it (AQ113). With `places`, its functions' places are held to the verifier's count; with
// `layouts`, its structs are given theirs.
static bool _compile_seeded(const spec::specification_t *specification, const spec::example_t *example, const allocator_t *allocator, uint64_t seed, _seeded_t *out, _places_t *places, semantic::layout_giver_t layouts = {}, bool unlisted = false)
{
    _mutated_example_t files = {.specification = specification, .example = example, .mutated_file = UINT32_MAX, .mutated_text = {}};
    semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .host = test_host::declarations()};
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
                semantic::check(&program, &registry, &interner, &list, &model, {.expected = {test_host::MAIN, 1}, .map_seed = seed, .runner = compile_time::runner(&running), .layouts = layouts, .unlisted = unlisted});
    compile_time::destroy(&running);
    bool compiled = kept && model.status == semantic::status_t::compiled && !diagnostics::has_errors(&list);
    kept = kept && !model.run_faulted && (!compiled || ir::build_program(&model, &program, &registry, &list, &built, {.map_seed = seed, .whole_limits = {}, .unlisted = unlisted}) == ir::built_t::built);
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
        kept = kept && (places == nullptr || outcome != codegen::generated_t::generated || _places_counted(allocator, &built, &registry, options, level, places));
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

template <typename T>
static bool _alike(const core::array_t<T> &first, const core::array_t<T> &second)
{
    return first.count == second.count && (first.count == 0 || memcmp(first.data, second.data, sizeof(T) * first.count) == 0);
}

// Whether a compile reported a limit counted in bytes, which a larger layout may pass where the plain one did not: a
// compile's memory (E9903), a program's bytes and forms (E9913), a struct's bytes (E9915) or a frame's (E9916).
static bool _past_bytes(const spec::compiled_t &compiled)
{
    bool past = false;
    for (uint32_t index = 0; index < compiled.reported.count; index++)
    {
        diagnostics::code_t code = compiled.reported.data[index].code;
        past = past || code == diagnostics::code_t::e9903 || code == diagnostics::code_t::e9913 || code == diagnostics::code_t::e9915 || code == diagnostics::code_t::e9916;
    }
    return past;
}

void every_program_ends_alike_over_drawn_layouts(test::context_t *context)
{
    // plans/007-boundary 01 H5, H6, H11: a struct's layout may be given to it, with bytes of no field and at an
    // alignment past its fields', and changes nothing a program observes. Every example of docs/language that runs and
    // 40 generated programs, compiled once more with a layout drawn for each struct: `spec::compile` holds the
    // interpreter's run, which knows no layout, the evaluator's and the VM's alike, as built and optimized, and the
    // VM's results, trap and message are those of the program with the layouts of its fields' types. A program whose
    // larger structs pass a limit counted in bytes is counted apart; any other difference fails.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    core::array_t<uint32_t> added = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _add_generated(context, &specification, &random, &generated, &added));
    uint32_t ran = 0;
    uint32_t over = 0;   // those with a struct given a layout
    uint32_t past = 0;   // those past a limit counted in bytes
    uint32_t differ = 0;
    uint32_t held = 0; // those whose bytecode holds a declared layout, so the draws reach what runs
    differential::layout_draw_t draws = {};
    for (uint32_t index = 0; index < specification.examples.count; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        if (example.file_count == 0)
        {
            continue;
        }
        spec::compiled_t plain = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, index, &plain));
        if (plain.ran && plain.internal.bytes.count == 0)
        {
            ran++;
            differential::layout_draw_t draw = {.seed = test::next(&random), .left = {.allocator = context->allocator}, .drawn = 0, .raised = 0, .plain = 0};
            spec::compiled_t drawn = {.allocator = context->allocator, .layouts = differential::drawn_layouts(&draw)};
            PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, index, &drawn));
            bool alike = drawn.ran && drawn.internal.bytes.count == 0 && drawn.vm_trap == plain.vm_trap && drawn.vm_has_message == plain.vm_has_message && _alike(drawn.vm_results, plain.vm_results) &&
                         _alike(drawn.vm_text, plain.vm_text) && _alike(drawn.vm_elements, plain.vm_elements) && _alike(drawn.vm_message, plain.vm_message);
            if (!drawn.ran && drawn.internal.bytes.count == 0 && _past_bytes(drawn))
            {
                past++;
            }
            else if (!alike)
            {
                differ++;
                core::string_view_t shown = example.text;
                printf("example %u (#%.*s) ends otherwise over the layouts of draw %llu (ran %u, trap %u and %u): %.*s\n%.*s\n", index, static_cast<int>(example.anchor.length), example.anchor.data, static_cast<unsigned long long>(draw.seed), drawn.ran ? 1u : 0u,
                       static_cast<uint32_t>(plain.vm_trap), static_cast<uint32_t>(drawn.vm_trap), static_cast<int>(drawn.internal.bytes.count), drawn.internal.bytes.data, static_cast<int>(shown.length), shown.data);
            }
            over += draw.drawn > 0 ? 1 : 0;
            held += bytecode::program(&drawn.bytecode)->block != nullptr && bytecode::declared_layout_words(bytecode::program(&drawn.bytecode)) > 0 ? 1 : 0;
            draws.drawn += draw.drawn;
            draws.raised += draw.raised;
            draws.plain += draw.plain;
            differential::destroy(&draw);
            spec::destroy(&drawn);
        }
        spec::destroy(&plain);
    }
    printf("pyco-script-spec-tests: %u programs run, %u of them over drawn layouts: %u structs given one of their own, %u of them aligned to 16 by it alone, and %u the one their fields give; %u programs hold a declared layout; %u past a limit in bytes, %u ended otherwise\n", ran, over, draws.drawn, draws.raised, draws.plain, held, past, differ);
    PYCO_SCRIPT_CHECK(context, differ == 0 && over > 40 && held > 40 && draws.raised > 20 && draws.plain > 20);
    core::destroy(&added);
    _destroy_generated(&generated);
    spec::destroy(&specification);
}

// Walks of the examples at most, and the calls refused for another program's text that end them: a walk draws about 13
// of those, and one seed's drew 5.
static constexpr uint32_t _WALKS_MOST = 8;
static constexpr uint32_t _ANOTHERS_ENOUGH = 6;

void a_host_calls_every_example_alike(test::context_t *context)
{
    // plans/007-boundary 07-5: every example that compiles, called by a host that knows only what it says of itself.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    differential::walk_report_t all = {};
    uint32_t walked = 0; // programs, of the first walk
    uint32_t differ = 0;
    const uint32_t count = specification.examples.count;
    for (uint32_t at = 0; at < count || (at < count * _WALKS_MOST && differ == 0 && all.anothers < _ANOTHERS_ENOUGH); at++)
    {
        const uint32_t index = at % count;
        const spec::example_t &example = specification.examples.data[index];
        core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
        for (uint32_t file = 0; file < example.file_count; file++)
        {
            const spec::example_file_t &held = specification.files.data[example.first_file + file];
            PYCO_SCRIPT_REQUIRE(context, core::push(&files, {.path = held.path, .text = held.text}));
        }
        if (files.count > 0)
        {
            differential::walk_report_t report = {};
            if (!differential::walk_files(context->allocator, {.data = files.data, .count = files.count}, 4, test::next(&random), &report))
            {
                differ++;
                printf("example %u (#%.*s): %.*s\n%.*s\n", index, static_cast<int>(example.anchor.length), example.anchor.data, static_cast<int>(report.difference.bytes.count), report.difference.bytes.data,
                       static_cast<int>(example.text.length), example.text.data);
            }
            walked += at < count && report.entries > 0 ? 1 : 0;
            differential::add(&all, report);
            differential::destroy(&report);
        }
        core::destroy(&files);
    }
    differential::print("pyco-script-spec-tests: a host's walk", walked, all);
    PYCO_SCRIPT_CHECK(context, differ == 0);
    // Each kind by itself, so a failure names the one that was drawn too seldom; the line above gives its count.
    PYCO_SCRIPT_CHECK(context, walked > 200);
    PYCO_SCRIPT_CHECK(context, all.echoed > 1000);
    PYCO_SCRIPT_CHECK(context, all.spoiled > 100);
    PYCO_SCRIPT_CHECK(context, all.anothers >= _ANOTHERS_ENOUGH);
    spec::destroy(&specification);
}

// An allocator that aligns a block as it is asked to and no more, over `user_data`'s: a place that holds a record at 16
// and asks for 8 is wrong at every run, where the heap's blocks would hide it.
static void *_exact_allocate(void *user_data, size_t size, size_t alignment)
{
    uint8_t *block = static_cast<uint8_t *>(core::allocate(static_cast<const allocator_t *>(user_data), size + alignment, 2 * alignment));
    return block == nullptr ? nullptr : block + alignment;
}

static void _exact_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    core::free(static_cast<const allocator_t *>(user_data), static_cast<uint8_t *>(pointer) - alignment, size + alignment, 2 * alignment);
}

static void _print_reported(test::context_t *context, const spec::compiled_t &compiled)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    if (diagnostics::render_text(&compiled.diagnostics, &compiled.registry, &out))
    {
        printf("%.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
}

// Every struct aligned to 16, its fields 4 bytes apart at least.
static bool _give_sixteen(void *, const semantic::model_t *, semantic::symbol_t, core::view_t<const bytecode::layout_t> fields, core::array_t<uint32_t> *words)
{
    uint32_t first = words->count;
    bool kept = core::push(words, 0u) && core::push(words, static_cast<uint32_t>(bytecode::PLACE_ALIGNMENT));
    uint64_t end = 0;
    for (uint32_t field = 0; field < fields.count && kept; field++)
    {
        uint64_t alignment = fields.data[field].alignment;
        uint64_t offset = (end + alignment - 1) / alignment * alignment;
        kept = core::push(words, static_cast<uint32_t>(offset));
        end = offset + fields.data[field].size + 4;
    }
    if (kept)
    {
        words->data[first] = static_cast<uint32_t>(bytecode::place_aligned(end));
    }
    return kept;
}

namespace
{
    struct _placed_t
    {
        const char *name;
        const char *text; // after `wide`, below
        int64_t results[4];
        uint32_t count;
    };

    const char _WIDE[] = "wide :: struct { x int, y int64 }\n\n";
    // Each place of the table of 007/01 H6, by a program that ends as worked out here by hand.
    const _placed_t _PLACES[] = {
        {"frames, their memory and their arguments", R"pyco(deeper :: function(held wide, left int) wide {
    mine := wide { .x = held.x + 1, .y = held.y * 2 }
    if left == 0 {
        return mine
    }
    return deeper(mine, left - 1)
}

main :: function() (int, int64) {
    ended := deeper(wide { .x = 1, .y = 1 }, 9)
    return ended.x, ended.y
}
)pyco", {11, 1024}, 2},
        {"a frame after one whose bytes are no multiple of 16", R"pyco(grow :: function(&mutable held wide) {
    held.x += 1
}

raise :: function(&mutable count int) int64 {
    mine := wide { .x = count * 2, .y = 5 }
    grow(&mutable mine)
    kept := mine
    grow(&mutable kept)
    count += kept.x
    return mine.y + int64(kept.x)
}

counted :: function(from int) (int, int64) {
    count := from
    held := [from, from]
    high := raise(&mutable count)
    held.push(count)
    return held[2] + held.length(), high
}

main :: function() (int, int64) {
    count, high := counted(4)
    return count, high
}
)pyco", {17, 15}, 2},
        {"a host's areas for an entry's structs", R"pyco(main :: function() (wide, int, wide) {
    return wide { .x = 5, .y = 6 }, 7, wide { .x = 8, .y = 9 }
}
)pyco", {5, 6, 7, 8}, 4}, // the last's y after them
        {"an array's block", R"pyco(main :: function() (int, int64) {
    held := []wide{}
    for index in 0 ..< 20 {
        held.push(wide { .x = index, .y = 3 })
    }
    shared := held
    shared[4] = wide { .x = 100, .y = 1 }
    held.insert(0, wide { .x = 1, .y = 1 })
    total := 0
    high := int64(0)
    for item in held {
        total += item.x
        high += item.y
    }
    for &item in shared {
        total += item.x
        high += item.y
    }
    return total, high
}
)pyco", {477, 119}, 2},
        {"an interface value's block", R"pyco(summed :: interface { sum :: function() int64 }

wide.sum :: function() int64 {
    return int64(this.x) + this.y
}

main :: function() int64 {
    first := summed(wide { .x = 1, .y = 2 })
    all := []summed{}
    all.push(first)
    all.push(wide { .x = 3, .y = 4 })
    total := first.sum()
    for item in all {
        total += item.sum()
    }
    return total
}
)pyco", {13}, 1},
        {"a map's block, its keys and its values", R"pyco(main :: function() (int, int64, int) {
    held := [int: wide]{}
    keyed := [wide: int]{}
    for index in 0 ..< 20 {
        held[index] = wide { .x = index, .y = 2 }
        keyed[wide { .x = index, .y = 1 }] = index * 2
    }
    total := 0
    if item := held.remove(3) {
        total += item.x * 1000
    }
    if &mutable value := held[5] {
        value.x = 50
    }
    high := int64(0)
    for value in held {
        total += value.x
        high += value.y
    }
    for key, value in keyed {
        total += key.x + value
    }
    return total, high, keyed[wide { .x = 7, .y = 1 }] ?? -1
}
)pyco", {3802, 38, 14}, 3},
        {"constants read in place, their copies and the loader's", R"pyco(named :: struct { x int, label string, spot wide }

# Each of these takes a multiple of 8 bytes and not of 16, whichever the loader makes first: the next needs its rounding.
FEW :: [7]
LAST :: [8]
FEW_BY :: [1: 3]
LAST_BY :: [1: 4]
START :: wide { .x = 5, .y = 6 }
ALL :: [wide { .x = 1, .y = 2 }, wide { .x = 3, .y = 4 }]
BY_NUMBER :: [1: wide { .x = 7, .y = 8 }, 2: wide { .x = 9, .y = 10 }]
NAMED :: [named { .x = 1, .label = "ab", .spot = START }, named { .x = 2, .label = "cde", .spot = wide { .x = 2, .y = 2 } }]

sum :: function(&held wide) int64 {
    return int64(held.x) + held.y
}

main :: function() (int64, int) {
    total := sum(START)
    for item in FEW {
        total += int64(item)
    }
    for item in FEW_BY {
        total += int64(item)
    }
    for &item in ALL {
        copied := item
        copied.x += 1
        total += sum(copied)
    }
    if &item := BY_NUMBER[2] {
        copied := item
        copied.x += 1
        total += sum(copied)
    }
    for &item in NAMED {
        total += sum(item.spot)
    }
    for item in LAST {
        total += int64(item)
    }
    for item in LAST_BY {
        total += int64(item)
    }
    held := NAMED
    held.push(named { .x = 3, .label = "c", .spot = START })
    return total, held.length() * 10 + held[1].label.length()
}
)pyco", {80, 33}, 2},
        {"sort_by's elements while they move", R"pyco(last_first :: function(&item wide) int {
    return -item.x
}

main :: function() (int64, int64) {
    held := [wide { .x = 3, .y = 1 }, wide { .x = 1, .y = 2 }, wide { .x = 2, .y = 3 }]
    held.sort_by(last_first)
    fixed := [3]wide{}
    fixed[0] = wide { .x = 1, .y = 4 }
    fixed[1] = wide { .x = 3, .y = 5 }
    fixed[2] = wide { .x = 2, .y = 6 }
    fixed.sort_by(last_first)
    return held[0].y * 100 + held[1].y * 10 + held[2].y, fixed[0].y * 100 + fixed[1].y * 10 + fixed[2].y
}
)pyco", {132, 564}, 2},
        {"a compile-time run's area", R"pyco(made :: function(count int) wide {
    held := []wide{}
    for index in 0 ..< count {
        held.push(wide { .x = index, .y = 1 })
    }
    by_number := [int: wide]{}
    for item in held {
        by_number[item.x] = item
    }
    total := wide{}
    for item in by_number {
        total.x += item.x
        total.y += item.y
    }
    return total
}

MADE :: made(10)

main :: function() (int, int64) {
    return MADE.x, MADE.y
}
)pyco", {45, 10}, 2},
        {"a value inside another", R"pyco(shape :: enum { empty, at(spot wide), between(first wide, last wide) }
held :: struct { flag bool, maybe ?wide, pair [2]wide, shown shape }

main :: function() (int, int, int64) {
    value := held { .flag = true, .maybe = wide { .x = 1, .y = 2 }, .shown = shape.between(wide { .x = 3, .y = 4 }, wide { .x = 5, .y = 6 }) }
    value.pair[1] = wide { .x = 7, .y = 8 }
    copied := value
    copied.pair[0] = copied.pair[1]
    total := copied.pair[0].x * 10 + value.pair[0].x
    inside := 0
    high := int64(0)
    if spot := copied.maybe {
        inside += spot.x
        high += spot.y
    }
    match copied.shown {
        .empty => inside = -1
        .at(spot) => inside = spot.x
        .between(first, last) => {
            inside += first.x * 10 + last.x * 100
            high += first.y * 10 + last.y * 100
        }
    }
    return total, inside, high
}
)pyco", {70, 531, 642}, 3},
    };
} // namespace

void every_place_holds_a_type_aligned_to_16(test::context_t *context)
{
    // plans/007-boundary 01 H6: every struct of these programs aligned to 16, as a host's may be, over blocks aligned
    // as they were asked to be and no more, and each program ends as worked out by hand. A build with asserts holds
    // each record the VM copies, zeroes or fills to its alignment, and the undefined behaviour sanitizer each header.
    const allocator_t exact = {.allocate = _exact_allocate, .reallocate = nullptr, .free = _exact_free, .user_data = const_cast<allocator_t *>(context->allocator)};
    char text[4096];
    for (const _placed_t &placed : _PLACES)
    {
        int length = snprintf(text, sizeof(text), "%s%s", _WIDE, placed.text);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof(text));
        spec::specification_t specification = {.allocator = context->allocator};
        const _own_file_t files[] = {{"main.pyco", text}};
        PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, files, 1));
        spec::compiled_t compiled = {.allocator = &exact, .layouts = {.user_data = nullptr, .give = _give_sixteen}};
        PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
        bool ended = compiled.ran && compiled.internal.bytes.count == 0 && compiled.vm_trap == bytecode::trap_t::none && compiled.vm_results.count >= placed.count && bytecode::declared_layout_words(bytecode::program(&compiled.bytecode)) > 0;
        for (uint32_t result = 0; result < placed.count && ended; result++)
        {
            ended = compiled.vm_results.data[result] == static_cast<uint64_t>(placed.results[result]);
        }
        if (!ended)
        {
            printf("%s: ran %u, trap %u, %u results: %.*s\n", placed.name, compiled.ran ? 1u : 0u, static_cast<uint32_t>(compiled.vm_trap), compiled.vm_results.count, static_cast<int>(compiled.internal.bytes.count), compiled.internal.bytes.data);
            for (uint32_t result = 0; result < compiled.vm_results.count; result++)
            {
                printf("  %lld\n", static_cast<long long>(compiled.vm_results.data[result]));
            }
            _print_reported(context, compiled);
        }
        PYCO_SCRIPT_CHECK(context, ended);
        spec::destroy(&compiled);
        spec::destroy(&specification);
    }
}

void a_refusal_over_given_layouts_ends_clean(test::context_t *context)
{
    // plans/007-boundary 01: a compile whose structs are given their layouts, its constants run at compile time among
    // them, refused at allocations spread over the whole of it, ends refused with nothing left.
    char text[4096];
    const _placed_t *placed = nullptr;
    for (const _placed_t &each : _PLACES)
    {
        placed = strcmp(each.name, "a compile-time run's area") == 0 ? &each : placed;
    }
    PYCO_SCRIPT_REQUIRE(context, placed != nullptr);
    PYCO_SCRIPT_REQUIRE(context, snprintf(text, sizeof(text), "%s%s", _WIDE, placed->text) > 0);
    spec::specification_t specification = {.allocator = context->allocator};
    const _own_file_t files[] = {{"main.pyco", text}};
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, files, 1));
    test::random_t random = {.state = test::seed(context)};
    uint64_t made = 0;
    uint64_t stride = 1;
    uint32_t refusals = 0;
    bool clean = true;
    uint64_t refused = 0; // none at first, which counts them
    while (clean && refused <= made)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        const allocator_t *allocator = core::allocator_of(&tracking);
        _seeded_t out = {.text = {.bytes = {.allocator = allocator}}, .json = {.bytes = {.allocator = allocator}}, .built = {.bytes = {.allocator = allocator}}, .optimized = {.bytes = {.allocator = allocator}}};
        bool kept = _compile_seeded(&specification, &specification.examples.data[0], allocator, 0, &out, nullptr, {.user_data = nullptr, .give = _give_sixteen});
        bool generated = out.optimized.bytes.count > 0;
        _destroy_seeded(&out);
        clean = (refused == 0 ? kept && generated : !kept) && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!clean)
        {
            printf("refusing allocation %llu: kept %u, %llu live\n", static_cast<unsigned long long>(refused), kept ? 1u : 0u, static_cast<unsigned long long>(core::live_count(&tracking)));
        }
        if (refused == 0)
        {
            made = core::allocation_count(&tracking);
            stride = 1 + made / 400;
        }
        refused = refused == 0 ? 1 + test::below(&random, static_cast<uint32_t>(stride)) : refused + stride;
        refusals++;
        core::destroy(&tracking);
    }
    printf("pyco-script-spec-tests: a compile over given layouts refused at %u of its %llu allocations\n", refusals - 1, static_cast<unsigned long long>(made));
    PYCO_SCRIPT_CHECK(context, clean && refusals > 200);
    spec::destroy(&specification);
}

// A heap two threads may share, which counts the blocks live.
static void *_counted_heap_allocate(void *user_data, size_t size, size_t alignment)
{
    void *block = core::allocate(heap_allocator(), size, alignment);
    core::add_relaxed(static_cast<uint32_t *>(user_data), block == nullptr ? 0u : 1u);
    return block;
}

static void _counted_heap_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    core::subtract_ordered(static_cast<uint32_t *>(user_data), 1);
    core::free(heap_allocator(), pointer, size, alignment);
}

namespace
{
    struct _sharer_t
    {
        const bytecode::verified_program_t *program;
        uint32_t function;
        uint8_t *held; // the shared value's area
        const allocator_t *run;
        uint64_t result;
        bool returned;
    };
} // namespace

static void _share(void *argument)
{
    _sharer_t *sharer = static_cast<_sharer_t *>(argument);
    vm::context_t machine = {};
    if (vm::create({.allocator = nullptr, .recursion_limit = 0, .step_budget = 1ull << 40, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
    {
        const uint64_t passed[] = {reinterpret_cast<uint64_t>(sharer->held)};
        sharer->returned = vm::run(&machine, sharer->program, sharer->function, {passed, 1}, &sharer->result, sharer->run) == vm::ran_t::returned;
        vm::destroy(&machine);
    }
}

void two_threads_count_one_value(test::context_t *context)
{
    // plans/007-boundary U8: one string, one array and what its elements hold, one map and one interface value, made by
    // one run and then copied, written and dropped by two threads at once, each in a context of its own, 40,000 times
    // over: each write goes to a copy of a block the other thread holds and counts. Every count is 1 again at the end,
    // each block is freed once, and none is left. A count kept without atomics loses some of its changes.
    static const char TEXT[] = R"pyco(numbered :: interface { number :: function() int, raise :: mutable function() }

one :: struct { value int, label string }

one.number :: function() int {
    return this.value
}

one.raise :: mutable function() {
    this.value += 1
}

bundle :: struct { label string, items []string, by_name [string: []int], shown numbered }

use :: function(held bundle) int {
    total := 0
    for turn in 0 ..< 40000 {
        copied := held
        others := [copied, held]
        copied.label = "other"
        copied.items.push("one more")
        copied.by_name["one more"] = []int{}
        copied.shown.raise()
        total += others[1].items.length() + others[0].label.length() + copied.shown.number() + copied.by_name.length()
    }
    return total
}

made :: function(count int) bundle {
    items := []string{}
    by_name := [string: []int]{}
    for index in 0 ..< count {
        items.push("item {index}")
        by_name["name {index}"] = [index, index + 1]
    }
    return bundle { .label = "label {count}", .items = items, .by_name = by_name, .shown = one { .value = count, .label = "one {count}" } }
}

main :: function() (bundle, int) {
    return made(5), use(made(2))
}
)pyco";
    spec::specification_t specification = {.allocator = context->allocator};
    const _own_file_t files[] = {{"main.pyco", TEXT}};
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, files, 1));
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    if (!compiled.ran || compiled.internal.bytes.count > 0)
    {
        printf("ran %u, trap %u: %.*s\n", compiled.ran ? 1u : 0u, static_cast<uint32_t>(compiled.vm_trap), static_cast<int>(compiled.internal.bytes.count), compiled.internal.bytes.data);
        _print_reported(context, compiled);
    }
    PYCO_SCRIPT_REQUIRE(context, compiled.ran && compiled.internal.bytes.count == 0);
    const bytecode::program_t *program = bytecode::program(&compiled.bytecode);
    uint32_t main_index = static_cast<uint32_t>(compiled.ir.entry);
    uint32_t use_index = 0;
    while (use_index < bytecode::function_count(program) && !core::equal(bytecode::function(program, use_index).name, core::text("use")))
    {
        use_index++;
    }
    PYCO_SCRIPT_REQUIRE(context, use_index < bytecode::function_count(program));

    uint32_t live = 0;
    const allocator_t shared = {.allocate = _counted_heap_allocate, .reallocate = nullptr, .free = _counted_heap_free, .user_data = &live};
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 1ull << 40, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t held[8] = {}; // the bundle's area: a string's word, an array's, a map's and an interface value's
    const uint64_t passed[] = {reinterpret_cast<uint64_t>(held)};
    uint64_t alone = 0;
    PYCO_SCRIPT_REQUIRE(context, vm::run(&machine, &compiled.bytecode, main_index, {passed, 1}, &alone, &shared) == vm::ran_t::returned);
    uint32_t made = core::load_relaxed(&live);
    PYCO_SCRIPT_CHECK(context, made > 10 && alone == 40000u * (2 + 7 + 3 + 3));

    _sharer_t sharers[2] = {};
    test::thread_t threads[2] = {};
    for (uint32_t index = 0; index < 2; index++)
    {
        sharers[index] = {.program = &compiled.bytecode, .function = use_index, .held = reinterpret_cast<uint8_t *>(held), .run = &shared, .result = 0, .returned = false};
        PYCO_SCRIPT_REQUIRE(context, test::start_thread(&threads[index], _share, &sharers[index]));
    }
    for (uint32_t index = 0; index < 2; index++)
    {
        test::join_thread(&threads[index]);
        PYCO_SCRIPT_CHECK(context, sharers[index].returned && sharers[index].result == 40000u * (5 + 7 + 6 + 6));
    }
    // Each word of the value's a block whose first word counts who holds it.
    for (uint32_t word = 0; word < 3; word++)
    {
        PYCO_SCRIPT_CHECK(context, *reinterpret_cast<const uint32_t *>(held[word]) == 1);
    }
    PYCO_SCRIPT_CHECK(context, core::load_relaxed(&live) == made);
    const bytecode::function_t shown = bytecode::function(program, main_index);
    uint32_t area = 0;
    while (area < shown.slots.count && shown.slots.data[area].kind != bytecode::slot_kind_t::result)
    {
        area++;
    }
    PYCO_SCRIPT_REQUIRE(context, area < shown.slots.count);
    machine.run_allocator = &shared;
    vm::release_area(&machine, shown.slots.data[area].record, reinterpret_cast<uint8_t *>(held));
    PYCO_SCRIPT_CHECK(context, core::load_relaxed(&live) == 0);
    vm::destroy(&machine);
    spec::destroy(&compiled);
    spec::destroy(&specification);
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
            kept = _compile_seeded(&specification, &example, differential::filling(&fills[run]), SEEDS[run], &runs[run], nullptr);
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

// A program whose functions take a reference of every kind the verifier tells apart (`_intern_target`): one record at
// many offsets, records that begin where their holder does, an interface within an optional called to write and to
// read, elements for reading and for writing, their own fields, elements of elements, one read in another for writing,
// a map's values, a fixed array's elements and a span's, of records and of scalars, inline functions' captures, and
// constants read in place.
static const _own_file_t _REFERENCES[] = {
    {"main.pyco", R"(POINTS :: [3, 1, 4]
NAME :: "a name of some length"

point :: struct { x int, y int }
inner :: struct { first point, second point }

outer :: struct {
    near inner,
    far inner,
    points []point,
    inners []inner,
    fixed [3]point,
    by_name [string: point],
    maybe ?inner,
}

add :: function(&mutable spot point, n int) {
    if n > 0 {
        spot.x += 1
        add(&mutable spot, n - 1)
    }
}

seen :: function(&spot point, n int) int {
    return if n <= 0 then spot.x else seen(spot, n - 1) + spot.y
}

both :: function(&held inner, n int) int {
    return if n <= 0 then seen(held.first, 1) + seen(held.second, 1) else both(held, n - 1)
}

counter :: interface { bump :: mutable function(step int) int, count :: function() int }
tally :: struct { total int }

tally.bump :: mutable function(step int) int {
    this.total += step
    return this.total
}

tally.count :: function() int {
    return this.total
}

pair :: struct { left ?counter, right ?counter }
holder :: struct { spare int, held ?counter, deep pair, list []pair }

fields :: function(&mutable whole outer, &other outer) int {
    add(&mutable whole.near.first, 1)
    add(&mutable whole.near.second, 1)
    add(&mutable whole.far.first, 1)
    add(&mutable whole.far.second, 1)
    return both(whole.near, 1) + both(whole.far, 1) + both(other.near, 1) + both(other.far, 1) + seen(other.near.first, 1)
}

elements :: function(&mutable whole outer, &other outer) int {
    add(&mutable whole.points[0], 1)
    add(&mutable whole.points[1], 1)
    add(&mutable whole.inners[0].first, 1)
    add(&mutable whole.inners[1].second, 1)
    add(&mutable whole.fixed[1], 1)
    total := seen(whole.points[0], 1) + both(whole.inners[0], 1) + seen(whole.inners[0].second, 1) + seen(other.fixed[2], 1)
    for &mutable held in whole.inners {
        add(&mutable held.first, 1)
        total += seen(held.second, 1)
    }
    for &held in other.points {
        total += seen(held, 1)
    }
    for _, &held in other.by_name {
        total += seen(held, 1)
    }
    if found := whole.by_name["a"] {
        total += seen(found, 1)
    }
    if held := other.maybe {
        total += both(held, 1)
    }
    return total
}

counted :: function(&mutable held holder, &other holder) int {
    total := 0
    if held.held != none && held.deep.right != none {
        total += held.held?.bump(1) ?? 0
        total += held.deep.right?.bump(2) ?? 0
    }
    total += (other.held?.count() ?? 0) + (other.deep.left?.count() ?? 0) + (held.held?.count() ?? 0)
    for &one in held.list {
        total += one.left?.count() ?? 0
    }
    for &mutable one in held.list {
        total += one.left?.bump(1) ?? 0
    }
    return total
}

nested :: function(&mutable rows [][]inner, &spare [][]inner) int {
    total := 0
    for &mutable row in rows {
        for &cell in row {
            total += both(cell, 1)
        }
        for &mutable cell in row {
            add(&mutable cell.second, 1)
        }
    }
    for &row in spare {
        for &cell in row {
            total += seen(cell.second, 1)
        }
    }
    return total
}

spans :: function(&values span[int], &mutable spots span[point]) int {
    total := 0
    for index in 0 ..< values.length() {
        total += values[index]
    }
    for &mutable spot in spots {
        add(&mutable spot, 1)
        total += seen(spot, 1)
    }
    return total
}

doubled :: function(&mutable values span[int]) {
    for index in 0 ..< values.length() {
        values[index] = values[index] * 2
    }
}

each :: function(count int, take function(int) int) int {
    return if count <= 0 then 0 else take(count) + each(count - 1, take)
}

captured :: function(given outer) int {
    return each(2, function(index int) int { return both(given.near, 1) + seen(given.far.second, index) })
}

constants :: function(index int) int {
    return POINTS[index] + POINTS.length() + NAME.length()
}

framed :: struct { label string, maybe ?inner, held inner, fixed [2]inner, inners []inner }

made_frame :: function(n int) framed {
    one := inner{ .first = point{ .x = n, .y = 2 }, .second = point{ .x = 3, .y = n } }
    return framed{ .label = "a label of some length", .maybe = one, .held = one, .fixed = [one, one], .inners = [one, one, one] }
}

FRAME :: made_frame(3)
SPARE_LABEL :: named("a label of its own")

named :: function(label string) ?string {
    return label
}

parts :: function(index int) int {
    total := if FRAME.held.second == FRAME.fixed[index].first then 1 else 2
    total += if FRAME.maybe == none then 3 else FRAME.inners[index].second.y + (FRAME.maybe?.first?.x ?? 0)
    total += if FRAME.inners[index].first == FRAME.held.first && FRAME.held == FRAME.fixed[index] then 1 else 0
    return total + FRAME.label.length() + (SPARE_LABEL?.length() ?? 0) + (SPARE_LABEL?.find("own") ?? 0)
}

pet :: struct { ages []int, year int }
room :: struct { spare int, guest ?pet }

pet.age :: function(index int) int {
    return this.ages[index] + this.year
}

guests :: function(&mutable rooms []room) int {
    total := 0
    for &held in rooms {
        total += held.guest?.age(0) ?? 0
    }
    for &mutable held in rooms {
        total += held.guest?.age(1) ?? 0
        held.spare = total
    }
    return total
}

# A struct whose fields a function compares before it has touched the struct any other way (AQ839): the second first, so
# that what stands at 8 can't be taken for what stands at the start, and the whole of a part before an element of it.
apart :: struct { first point, second point }

compared :: function(a apart, b apart) bool {
    return a.second == b.second && a.first == b.first
}

listed :: struct { x int, places [2]int }

compared_whole :: function(a listed, b listed) bool {
    return a.places == b.places && a.places[1] == 3
}

main :: function() int {
    one := inner{ .first = point{ .x = 1, .y = 2 }, .second = point{ .x = 3, .y = 4 } }
    whole := outer{ .near = one, .far = one, .points = [point{}, point{}], .inners = [one, one], .maybe = one }
    whole.by_name["a"] = point{ .x = 5 }
    other := whole
    total := fields(&mutable whole, other) + elements(&mutable whole, other)
    held := holder{ .held = tally{}, .deep = pair{ .right = tally{} }, .list = [pair{ .left = tally{ .total = 7 } }] }
    spare := held
    total += counted(&mutable held, spare)
    rows := [[one], [one, one]]
    kept := rows
    total += nested(&mutable rows, kept)
    values := [1, 2, 3]
    doubled(&mutable values)
    total += spans(values, &mutable whole.points)
    rooms := [room{ .guest = pet{ .ages = [1, 2] } }]
    total += guests(&mutable rooms)
    total += if compared(apart{}, apart{}) && !compared_whole(listed{ .x = total }, listed{}) then 1 else 0
    return total + captured(whole) + constants(1) + parts(1)
}
)"},
};

void a_functions_places_are_counted_as_the_verifier_counts_them(test::context_t *context)
{
    // E9917's limit is the verifier's, on a function's slots and the targets of its references together, so codegen has
    // to count what the verifier interns (006/05 AQ622: it counted a record once for a slot, so a function past the
    // limit by one record's many fields was a program its verifier refused). Every function of every example of
    // docs/language, of 40 generated programs and of the case's own, at both levels (_places_counted).
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    test::random_t random = {.state = test::seed(context)};
    core::array_t<generator::program_t> generated = {.allocator = context->allocator};
    core::array_t<uint32_t> added = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _add_generated(context, &specification, &random, &generated, &added));
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, _REFERENCES, PYCO_SCRIPT_COUNT_OF(_REFERENCES)));
    uint32_t counted = 0;
    uint32_t most = 0;
    _places_t own = {};
    for (uint32_t index = 0; index < specification.examples.count; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        if (example.file_count == 0)
        {
            continue;
        }
        _seeded_t run = {.text = {.bytes = {.allocator = context->allocator}}, .json = {.bytes = {.allocator = context->allocator}}, .built = {.bytes = {.allocator = context->allocator}}, .optimized = {.bytes = {.allocator = context->allocator}}};
        _places_t places = {};
        bool kept = _compile_seeded(&specification, &example, context->allocator, 1, &run, &places);
        if (!kept || places.differs != nullptr)
        {
            const core::string_view_t text = specification.files.data[example.first_file].text;
            printf("example %u (#%.*s): %s: function %u, %u places by codegen and %u by the verifier:\n%.*s\n", index, static_cast<int>(example.anchor.length), example.anchor.data, kept ? places.differs : "not compiled", places.function, places.codegen, places.verifier,
                   static_cast<int>(text.length), text.data);
        }
        PYCO_SCRIPT_CHECK(context, kept && places.differs == nullptr);
        counted += places.functions;
        most = places.most[0] > most ? places.most[0] : most;
        own = places; // the case's own is the last
        _destroy_seeded(&run);
    }
    printf("pyco-script-spec-tests: E9917's count: %u functions' places alike by codegen and the verifier at both levels, the most %u; %u functions' of the case's own\n", counted, most, own.functions);
    PYCO_SCRIPT_CHECK(context, counted > 1000 && own.functions > 20 && own.most[0] > 20 && own.most[1] > 20);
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
    *sound = semantic::resolve(source, root, &registry, &interner, &list, &program) && semantic::check(&program, &registry, &interner, &list, &model, {.expected = {test_host::MAIN, 1}, .runner = compile_time::runner(&running)});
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
        semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .host = test_host::declarations()};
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

// ---- a list its limit closed (AQ595) --------------------------------------------------------------------------------

// A program resolved and checked with a list of the limits given, `main` required: the list in the order its reports
// were made, and the check's end.
struct _listed_t
{
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t list;
    semantic::status_t status;
    bool checked;
};

static void _check_listed(test::context_t *context, const _mutated_example_t *files, core::string_view_t root, uint32_t count_maximum, uint64_t text_maximum, _listed_t *listed)
{
    const allocator_t *allocator = context->allocator;
    *listed = {.registry = {.allocator = allocator}, .interner = {.allocator = allocator}, .list = {.allocator = allocator, .count_maximum = count_maximum, .text_maximum = text_maximum}, .status = {}, .checked = false};
    semantic::resolver_source_t source = {.user_data = const_cast<_mutated_example_t *>(files), .list = _example_list, .read = _example_read, .host = test_host::declarations()};
    semantic::program_t program = {.allocator = allocator};
    semantic::model_t model = {.allocator = allocator};
    compile_time::state_t running = compile_time::state(allocator, &program, &listed->registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
    listed->checked = semantic::resolve(source, root, &listed->registry, &listed->interner, &listed->list, &program) &&
                      semantic::check(&program, &listed->registry, &listed->interner, &listed->list, &model, {.expected = {test_host::MAIN, 1}, .runner = compile_time::runner(&running)});
    listed->status = model.status;
    compile_time::destroy(&running);
    semantic::destroy(&model);
    semantic::destroy(&program);
}

static void _destroy_listed(_listed_t *listed)
{
    diagnostics::destroy(&listed->list);
    core::destroy(&listed->interner);
    source::destroy(&listed->registry);
}

// The bytes of an entry's text, its message and every part added to it.
static uint64_t _entry_text(const diagnostics::list_t *list, const diagnostics::_entry_t &entry, uint32_t *first_edit)
{
    uint64_t length = entry.message.length;
    for (uint32_t label = 0; label < entry.label_count; label++)
    {
        length += list->_labels.data[entry.first_label + label].message.length;
    }
    for (uint32_t note = 0; note < entry.note_count; note++)
    {
        length += list->_notes.data[entry.first_note + note].length;
    }
    for (uint32_t fix = 0; fix < entry.fix_count; fix++)
    {
        const diagnostics::fix_t &held = list->_fixes.data[entry.first_fix + fix];
        length += held.message.length;
        for (uint32_t edit = 0; edit < held.edits.count; edit++)
        {
            length += list->_edits.data[(*first_edit)++].replacement.length;
        }
    }
    return length;
}

// Whether the program's check with a list closed after its report `kept`, by its count or by its text, leaves what the
// whole check's list begins with: those reports as they were, then the first error after them as E9905, at its place,
// and nothing else; ended `failed` where the whole ended so. `*closed` counts the lists that closed.
static bool _closes_alike(test::context_t *context, const _mutated_example_t *files, core::string_view_t root, const _listed_t &whole, uint32_t kept, uint64_t text, bool by_text, uint32_t *closed)
{
    uint32_t past = kept;
    while (past < whole.list._entries.count && whole.list._entries.data[past].severity != diagnostics::severity_t::error)
    {
        past++;
    }
    bool closes = past < whole.list._entries.count;
    _listed_t listed = {};
    _check_listed(context, files, root, by_text ? 0 : kept, by_text ? text - 1 : 0, &listed);
    bool alike = listed.checked && listed.status == whole.status && diagnostics::closed(&listed.list) == closes && listed.list._entries.count == kept + (closes ? 1 : 0) && diagnostics::has_errors(&listed.list) == diagnostics::has_errors(&whole.list);
    for (uint32_t index = 0; index < listed.list._entries.count && alike; index++)
    {
        const diagnostics::_entry_t &one = listed.list._entries.data[index];
        const diagnostics::_entry_t &other = whole.list._entries.data[index < kept ? index : past];
        alike = one.range.start._value == other.range.start._value && one.range.end._value == other.range.end._value;
        if (index < kept)
        {
            alike = alike && one.code == other.code && core::equal(one.message, other.message) && one.label_count == other.label_count && one.note_count == other.note_count && one.fix_count == other.fix_count;
        }
        else
        {
            alike = alike && one.code == diagnostics::code_t::e9905 && one.label_count == 0 && one.note_count == 0 && one.fix_count == 0;
        }
    }
    if (!alike)
    {
        printf("a list closed after report %u by its %s: checked %u, ended %u, %u reports, closed %u; the whole ended %u with %u, its next error the %u\n", kept, by_text ? "text" : "count", listed.checked ? 1u : 0u, static_cast<uint32_t>(listed.status),
               listed.list._entries.count, diagnostics::closed(&listed.list) ? 1u : 0u, static_cast<uint32_t>(whole.status), whole.list._entries.count, past + 1);
    }
    *closed += closes ? 1 : 0;
    _destroy_listed(&listed);
    return alike;
}

// Each place the program's list can close, its first `most`, by its count and by its text. A program the checker ends
// `unsupported` is passed over: it met what a later milestone builds, which a check that ended early may not have
// reached.
static bool _closes_alike_anywhere(test::context_t *context, const _mutated_example_t *files, core::string_view_t root, uint32_t most, uint32_t *closed)
{
    _listed_t whole = {};
    _check_listed(context, files, root, UINT32_MAX, UINT64_MAX, &whole);
    bool alike = whole.checked;
    uint64_t text = 0;
    uint32_t first_edit = 0;
    for (uint32_t kept = 1; kept < whole.list._entries.count && kept <= most && alike && whole.status != semantic::status_t::unsupported; kept++)
    {
        text += _entry_text(&whole.list, whole.list._entries.data[kept - 1], &first_edit);
        alike = _closes_alike(context, files, root, whole, kept, text, false, closed) && _closes_alike(context, files, root, whole, kept, text, true, closed);
    }
    _destroy_listed(&whole);
    return alike;
}

// Whether every section of a block without its listing is the beginning of the same one's with it, and those a run's
// code stands in the same: what the listing asks for, its forms, records, constants and strings, stands after all that
// the code names (plans/007-boundary 05 B3). The defaults are by their forms, more of them with the listing. Of a
// program with annotations, what its code reads alone, since their structs' forms stand among its host's types'.
static bool _begins_alike(const core::array_t<char> &unlisted, const core::array_t<char> &listed, const char **what)
{
    using section_t = bytecode::_section_t;
    const bytecode::_header_t *without = reinterpret_cast<const bytecode::_header_t *>(unlisted.data);
    const bytecode::_header_t *with = reinterpret_cast<const bytecode::_header_t *>(listed.data);
    bool alike = unlisted.count >= sizeof(*without) && listed.count >= sizeof(*with) && without->function_count == with->function_count && without->flags == with->flags;
    *what = "the header";
    const bool noted = with->sections[static_cast<uint32_t>(section_t::annotations)].size > 0;
    static const section_t SAME[] = {section_t::functions, section_t::constants, section_t::code, section_t::table_directory, section_t::tables, section_t::names, section_t::name_index, section_t::debug, section_t::paths, section_t::slots,
                                     section_t::text_formats, section_t::host_types, section_t::host_constants, section_t::host_functions, section_t::host_names, section_t::entry_forms, section_t::root_path};
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT && alike; section++)
    {
        const bytecode::_extent_t &one = without->sections[section];
        const bytecode::_extent_t &other = with->sections[section];
        bool same = false;
        for (const section_t &each : SAME)
        {
            same = same || section == static_cast<uint32_t>(each);
        }
        // An annotation's struct is a type of its host's that the list alone uses, among the others by its name.
        const bool host = section == static_cast<uint32_t>(section_t::host_types) || section == static_cast<uint32_t>(section_t::host_functions) || section == static_cast<uint32_t>(section_t::host_constants);
        if (section == static_cast<uint32_t>(section_t::type_defaults) || (noted && (host || !same)))
        {
            continue;
        }
        *what = "a section's beginning";
        alike = one.size <= other.size && (!same || one.size == other.size) && memcmp(unlisted.data + one.offset, listed.data + other.offset, one.size) == 0;
    }
    return alike && with->sections[static_cast<uint32_t>(section_t::declarations)].size > 0 && without->sections[static_cast<uint32_t>(section_t::declarations)].size == 0;
}

void a_listing_moves_nothing_of_the_code(test::context_t *context)
{
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    uint32_t held = 0;
    uint64_t bytes[2] = {};
    for (uint32_t index = 0; index < specification.examples.count; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        if (example.file_count == 0)
        {
            continue;
        }
        const allocator_t *allocator = context->allocator;
        _seeded_t made[2] = {};
        for (_seeded_t &one : made)
        {
            one = {.text = {.bytes = {.allocator = allocator}}, .json = {.bytes = {.allocator = allocator}}, .built = {.bytes = {.allocator = allocator}}, .optimized = {.bytes = {.allocator = allocator}}};
        }
        const bool kept = _compile_seeded(&specification, &example, allocator, 0, &made[0], nullptr, {}, true) && _compile_seeded(&specification, &example, allocator, 0, &made[1], nullptr);
        PYCO_SCRIPT_CHECK(context, kept);
        const char *what = "";
        for (uint32_t level = 0; level < 2 && kept; level++)
        {
            const core::array_t<char> &without = level == 0 ? made[0].built.bytes : made[0].optimized.bytes;
            const core::array_t<char> &with = level == 0 ? made[1].built.bytes : made[1].optimized.bytes;
            if (without.count == 0 && with.count == 0)
            {
                continue; // no program's
            }
            const bool alike = _begins_alike(without, with, &what);
            if (!alike)
            {
                printf("example #%.*s at level %u differs by its listing: %s\n", static_cast<int>(example.anchor.length), example.anchor.data, level, what);
            }
            PYCO_SCRIPT_CHECK(context, alike);
            held++;
            bytes[0] += without.count;
            bytes[1] += with.count;
        }
        for (_seeded_t &one : made)
        {
            _destroy_seeded(&one);
        }
    }
    printf("pyco-script-spec-tests: a listing moves nothing: %u programs, %llu bytes without one and %llu with\n", held, static_cast<unsigned long long>(bytes[0]), static_cast<unsigned long long>(bytes[1]));
    PYCO_SCRIPT_CHECK(context, held > 400);
    spec::destroy(&specification);
}

void a_closed_list_is_the_whole_ones_start(test::context_t *context)
{
    // A check ends once its list has closed (AQ595), its later work never seen: over every example of docs/language and
    // over examples mutated in four places, since an example shows one error, each list closed after its first report,
    // its second and on, the check then ends as it would have with every report made, its list what those began with,
    // and E9905.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    bool alike = true;
    uint32_t closed = 0;
    for (uint32_t index = 0; index < specification.examples.count && alike; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        if (example.file_count == 0)
        {
            continue;
        }
        const _mutated_example_t files = {.specification = &specification, .example = &example, .mutated_file = UINT32_MAX, .mutated_text = {}};
        alike = _closes_alike_anywhere(context, &files, specification.files.data[example.first_file].path, 8, &closed);
        if (!alike)
        {
            printf("example #%.*s closes otherwise\n", static_cast<int>(example.anchor.length), example.anchor.data);
        }
    }
    // The error past the last one kept is a compile-time run's trap, with its calls' labels and its message (AQ738).
    static const char TRAPS[] = "inner :: function(at int) int {\n    assert(at > 3, \"at {at}\")\n    return at\n}\n\nouter :: function(at int) int {\n    return inner(at)\n}\n\n"
                                "FIRST :: outer(1)\nSECOND :: outer(2)\nTHIRD :: outer(3)\n\nmain :: function() int {\n    return FIRST + SECOND + THIRD\n}\n";
    uint32_t own = 0;
    while (own < specification.examples.count && specification.examples.data[own].file_count != 1)
    {
        own++;
    }
    PYCO_SCRIPT_REQUIRE(context, own < specification.examples.count);
    const spec::example_t &carrier = specification.examples.data[own];
    const _mutated_example_t traps = {.specification = &specification, .example = &carrier, .mutated_file = carrier.first_file, .mutated_text = core::text(TRAPS)};
    uint32_t trapped = 0;
    PYCO_SCRIPT_CHECK(context, _closes_alike_anywhere(context, &traps, specification.files.data[carrier.first_file].path, 8, &trapped) && trapped == 4);
    uint32_t whole_closed = closed;
    test::random_t random = {.state = test::seed(context)};
    core::array_t<char> mutated = {.allocator = context->allocator};
    core::array_t<char> again = {.allocator = context->allocator};
    uint32_t count = test::iterations(context, 400);
    for (uint32_t step = 0; step < count && alike; step++)
    {
        const spec::example_t &example = specification.examples.data[test::below(&random, specification.examples.count)];
        if (example.file_count == 0)
        {
            continue;
        }
        uint32_t file = example.first_file + test::below(&random, example.file_count);
        for (uint32_t place = 0; place < 4; place++)
        {
            core::array_t<char> *from = place % 2 == 0 ? &again : &mutated;
            core::array_t<char> *into = place % 2 == 0 ? &mutated : &again;
            core::string_view_t text = place == 0 ? specification.files.data[file].text : core::string_view_t{.data = from->data, .length = from->count};
            PYCO_SCRIPT_REQUIRE(context, _mutate(context->allocator, &random, text, into));
        }
        const _mutated_example_t files = {.specification = &specification, .example = &example, .mutated_file = file, .mutated_text = {.data = again.data, .length = again.count}};
        alike = _closes_alike_anywhere(context, &files, specification.files.data[example.first_file].path, 4, &closed);
        if (!alike)
        {
            printf("%.*s closes otherwise, mutated to:\n%.*s\n", static_cast<int>(specification.files.data[file].path.length), specification.files.data[file].path.data, static_cast<int>(again.count), again.data);
        }
    }
    printf("pyco-script-spec-tests: a list closed at each of its first reports: %u closed in the examples, %u in %u mutated\n", whole_closed, closed - whole_closed, count);
    PYCO_SCRIPT_CHECK(context, alike && whole_closed > 0 && closed - whole_closed >= count / 4);
    core::destroy(&again);
    core::destroy(&mutated);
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

// Every example of the chapter whose file's name begins with `chapter`, each allocation of its compile refused in turn:
// a refusal is carried to the compile's end on every path the specification's examples reach. `least` holds the chapter
// read whole. A case a chapter, so each has the time its own examples take, and a refusal lost is named by its chapter.
static void _chapter_ends_refused(test::context_t *context, const char *chapter, uint32_t least)
{
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
    uint32_t swept = 0;
    bool clean = true;
    for (uint32_t index = 0; index < specification.examples.count && clean; index++)
    {
        const spec::example_t &example = specification.examples.data[index];
        core::string_view_t document = specification.documents.data[specification.fences.data[example.fence].document].path;
        if (!core::starts_with(document, core::text(chapter)) || example.file_count == 0 || example.bytes)
        {
            continue;
        }
        files.count = 0;
        for (uint32_t file = 0; file < example.file_count; file++)
        {
            const spec::example_file_t &one = specification.files.data[example.first_file + file];
            PYCO_SCRIPT_REQUIRE(context, core::push(&files, {.path = one.path, .text = one.text}));
        }
        char name[256];
        snprintf(name, sizeof(name), "%.*s:%u", static_cast<int>(document.length), document.data, specification.fences.data[example.fence].line);
        clean = _refused_at_every_allocation(context, {.data = files.data, .count = files.count}, name);
        swept++;
    }
    printf("pyco-script-spec-tests: every allocation refused in turn in %u examples of %s\n", swept, chapter);
    PYCO_SCRIPT_CHECK(context, clean && swept >= least);
    core::destroy(&files);
    spec::destroy(&specification);
}

// plans/006-abstraction 04 R5: 18's and 06's examples (06's defaults, its calls 04-2's), the allocations of a
// constant's run inside the compile among them: the compile's allocator refusing is the compile `refused`, through the
// run's wrapper's record, on every path the examples reach.

void structs_end_refused_at_any_allocation(test::context_t *context)
{
    _chapter_ends_refused(context, "docs/language/06-", 20);
}

void compile_time_examples_end_refused_at_any_allocation(test::context_t *context)
{
    _chapter_ends_refused(context, "docs/language/18-", 12);
}

// M4b's chapters. Three refusals stage 02's code did not carry (AQ444, AQ446, and l0620's in E0615's walk) were each
// found by one fuzzed draw, while the checker's own sweep held programs that reached none of their paths.

void functions_as_parameters_end_refused_at_any_allocation(test::context_t *context)
{
    _chapter_ends_refused(context, "docs/language/12-", 12);
}

void interfaces_end_refused_at_any_allocation(test::context_t *context)
{
    _chapter_ends_refused(context, "docs/language/13-", 4);
}

void generics_end_refused_at_any_allocation(test::context_t *context)
{
    _chapter_ends_refused(context, "docs/language/14-", 10);
}

void compile_time_runs_end_refused_at_any_allocation(test::context_t *context)
{
    // One program for each end a constant's run's allocation can have (plans/006-abstraction 04 R5): its value made,
    // the language's memory limit (E9903, the context's count refusing), the copy of its trap's message (E1802, AQ588),
    // and the run's own `out_of_memory` (E1802, a length past R1's bound, refused before any count), each swept as the
    // chapters are.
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
}

void mutated_examples_end_refused_at_any_allocation(test::context_t *context)
{
    // The mutated examples whose refusals were lost, found by the checker's fuzz: 13's E0615 example (l0620), the
    // walk's reproduction, and three of 14's (l0631).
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
        semantic::resolver_source_t source = {.user_data = &files, .list = _example_list, .read = _example_read, .host = test_host::declarations()};
        source::registry_t registry = {.allocator = context->allocator};
        core::interner_t interner = {.allocator = context->allocator};
        diagnostics::list_t list = {.allocator = context->allocator};
        semantic::program_t program = {.allocator = context->allocator};
        semantic::model_t model = {.allocator = context->allocator};
        ir::program_t built_ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
        compile_time::state_t compiling = compile_time::state(context->allocator, &program, &registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
        sound = built && semantic::resolve(source, specification.files.data[example.first_file].path, &registry, &interner, &list, &program) &&
                semantic::check(&program, &registry, &interner, &list, &model, {.expected = {test_host::MAIN, 1}, .runner = compile_time::runner(&compiling)});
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

// How a host's compile of `text` ended at one level, at the tests' step limit (R30's test mode), as the checker's own
// step runs (_check_one): at the language's, a mutated constant that runs or grows to its end took an input past its
// hang bound (AQ675).
static pyco_script::compiled_t _compiled_by_the_api(core::string_view_t text, bool unoptimized)
{
    pyco_script::compiler_t *compiler = pyco_script::create_compiler();
    if (compiler == nullptr)
    {
        return pyco_script::compiled_t::refused;
    }
    pyco_script::program_t *program = nullptr;
    pyco_script::compiled_t compiled = pyco_script::compile_text(compiler, {.data = text.data, .length = text.length}, {.root = {}, .files = {}, .unoptimized = unoptimized, .without_debug_info = false, .warnings_as_errors = false, .compile_time_steps = compile_time::TEST_STEPS, .host = test_host::shared()}, &program);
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
    // pyco_script.h at O0 and optimized, neither refused nor faulted, the two ending alike, and neither compiling what
    // the checker did not, whose limits are theirs (AQ675). False with the failure printed.
    test::context_t *context = static_cast<test::context_t *>(user_data);
    _one_file_t file = {.text = {.data = reinterpret_cast<const char *>(data), .length = static_cast<uint32_t>(size)}};
    semantic::resolver_source_t source = {.user_data = &file, .list = _one_file_list, .read = _one_file_read, .host = test_host::declarations()};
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
        if (sound && !compiled && optimized == pyco_script::compiled_t::compiled)
        {
            sound = false;
            what = "did not compile it and pyco_script.h did";
        }
    }
    if (!sound || !accounted)
    {
        printf("fuzz failure: the source target: the checker %s\nmain.pyco:\n%.*s\n", what, static_cast<int>(file.text.length), file.text.data);
    }
    return sound && accounted;
}

void a_source_input_is_compiled_at_the_checkers_limit(test::context_t *context)
{
    // AQ675: a constant past the tests' step limit and far inside the language's, which the checker's step refuses
    // (E9903): a host's compile at another limit, this file's or the refusals' (tests/differential), would compile it,
    // and fuzz_source then fails, whatever the time.
    const core::string_view_t past = core::text("total :: function(count int) int {\n    sum := 0\n    for index in 0 ..< count {\n        sum = (sum + index) % 1000\n    }\n    return sum\n}\n\nTOTAL :: total(1000000)\n\n"
                                                "main :: function() int {\n    return TOTAL\n}\n");
    PYCO_SCRIPT_CHECK(context, _compiled_by_the_api(past, false) == pyco_script::compiled_t::failed);
    const differential::hosted_file_t file = {.path = core::text("main.pyco"), .text = past};
    differential::hosted_input_t hosted = {.files = {.data = &file, .count = 1}, .calls = false, .results = {}, .result_count = 0, .judged = false, .trap = {}, .result_bits = {}};
    differential::refusal_report_t refusal = {};
    PYCO_SCRIPT_CHECK(context, differential::refuses_cleanly(context->allocator, &hosted, 0, &refusal));
    PYCO_SCRIPT_CHECK(context, refusal.whole == static_cast<uint32_t>(pyco_script::compiled_t::failed));
    PYCO_SCRIPT_CHECK(context, fuzz_source(context, reinterpret_cast<const uint8_t *>(past.data), past.length));
    // The same constant within both limits compiles both ways.
    const core::string_view_t within = core::text("total :: function(count int) int {\n    sum := 0\n    for index in 0 ..< count {\n        sum = (sum + index) % 1000\n    }\n    return sum\n}\n\nTOTAL :: total(1000)\n\n"
                                                  "main :: function() int {\n    return TOTAL\n}\n");
    PYCO_SCRIPT_CHECK(context, _compiled_by_the_api(within, false) == pyco_script::compiled_t::compiled);
    PYCO_SCRIPT_CHECK(context, fuzz_source(context, reinterpret_cast<const uint8_t *>(within.data), within.length));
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
