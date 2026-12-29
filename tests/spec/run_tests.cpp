// tests/spec/run_tests.cpp - pyco-script-spec-tests: the specification's own test suite (plans/003 03, V16), and the
// one reader of docs/language (R6). Every example is compiled as far as the compiler goes and held to its tags: within
// the reach, exactly; beyond it, pending, with every diagnostic still matching a tag (R3, amended on 003-04-2's Q1).
// The manifest, tests/spec/unsupported.txt, lists the examples the compiler does not support yet. This file holds the
// table, the cases over the real docs and manifest, and what they share; cases.h declares the rest.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

#if !defined(PYCO_SCRIPT_DOCS_DIRECTORY) || !defined(PYCO_SCRIPT_DOCS_FILES) || !defined(PYCO_SCRIPT_SPEC_MANIFEST)
#error "PYCO_SCRIPT_DOCS_DIRECTORY, PYCO_SCRIPT_DOCS_FILES and PYCO_SCRIPT_SPEC_MANIFEST must name docs/language, its files and the manifest (tests/CMakeLists.txt)"
#endif

bool read_docs(test::context_t *context, spec::specification_t *specification)
{
    *specification = {.allocator = context->allocator};
    return spec::read_directory(specification, PYCO_SCRIPT_DOCS_DIRECTORY, core::text(PYCO_SCRIPT_DOCS_FILES));
}

void fail_at(test::context_t *context, core::string_view_t path, uint32_t line, core::string_view_t message)
{
    core::string_builder_t where = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool built = core::append(&where, path) && core::append(&text, message);
    const char *where_text = built ? core::c_string(&where) : nullptr;
    const char *message_text = built ? core::c_string(&text) : nullptr;
    test::fail_at(context, where_text ? where_text : "docs/language", static_cast<int32_t>(line), message_text ? message_text : "a failure whose text could not be built");
    core::destroy(&text);
    core::destroy(&where);
}

static void _fail_problems(test::context_t *context, core::view_t<const spec::problem_t> problems)
{
    for (uint32_t index = 0; index < problems.count; index++)
    {
        fail_at(context, problems.data[index].path, problems.data[index].line, problems.data[index].message);
    }
}

// The manifest, read against `specification`, under the path its problems name.
static bool _read_manifest(test::context_t *context, const spec::specification_t *specification, spec::manifest_t *manifest)
{
    core::array_t<char> bytes = {.allocator = context->allocator};
    *manifest = {.allocator = context->allocator};
    bool read = spec::read_file(PYCO_SCRIPT_SPEC_MANIFEST, &bytes) && spec::read_manifest(manifest, specification, core::text("tests/spec/unsupported.txt"), {.data = bytes.data, .length = bytes.count});
    core::destroy(&bytes);
    return read;
}

// ---- the real docs --------------------------------------------------------------------------------------------------

static void docs_read_without_problems(test::context_t *context)
{
    // Everything the reader could not read, at its line: tags, places, file markers, `pyco-bytes` escapes, fences, and
    // the README's chapter table against the directory (R1).
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    _fail_problems(context, {.data = specification.problems.data, .count = specification.problems.count});
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 0);
    // The README, chapters 01 to 23, the grammar and the catalogue; and the examples, so a reader that found none
    // fails.
    PYCO_SCRIPT_CHECK(context, specification.documents.count >= 26 && specification.examples.count > 400);
    spec::destroy(&specification);
}

// A byte offset of an example's file as the compiler counts positions: the line from 1, after a line feed, and the
// column from 1, in code points, an invalid byte counting one. From the file's own text, since a file the resolver
// never read has no place in the registry.
static void _position_in(core::string_view_t text, uint32_t offset, uint32_t *line, uint32_t *column)
{
    *line = 1;
    uint32_t line_start = 0;
    for (uint32_t at = 0; at < offset && at < text.length; at++)
    {
        if (text.data[at] == '\n')
        {
            (*line)++;
            line_start = at + 1;
        }
    }
    *column = 1;
    for (uint32_t at = line_start; at < offset && at < text.length; (*column)++)
    {
        uint32_t code_point = 0;
        uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
        at += size == 0 ? 1 : size;
    }
}

// `path line:column-line:column` for a range of an example's file.
static bool _append_range(core::string_builder_t *out, const spec::specification_t *specification, uint32_t file, uint32_t start, uint32_t end)
{
    const spec::example_file_t &shown = specification->files.data[file];
    uint32_t from_line = 0;
    uint32_t from_column = 0;
    uint32_t to_line = 0;
    uint32_t to_column = 0;
    _position_in(shown.text, start, &from_line, &from_column);
    _position_in(shown.text, end, &to_line, &to_column);
    return core::append(out, shown.path) && core::append_byte(out, ' ') && core::append_unsigned(out, from_line) && core::append_byte(out, ':') && core::append_unsigned(out, from_column) &&
           core::append_byte(out, '-') && core::append_unsigned(out, to_line) && core::append_byte(out, ':') && core::append_unsigned(out, to_column) && core::append(out, core::text(": "));
}

static core::string_view_t _severity(diagnostics::severity_t severity)
{
    return core::text(severity == diagnostics::severity_t::error ? "error " : "warning ");
}

// What the run did: `returned 1, 2`, or `trapped with integer_overflow at main.pyco 4:12`.
static bool _append_outcome(core::string_builder_t *out, const spec::compiled_t *compiled)
{
    const interpreter::outcome_t &outcome = compiled->outcome;
    if (outcome.trap == ir::trap_t::none)
    {
        return core::append(out, core::text("returned ")) && spec::append_results(out, compiled, &outcome);
    }
    source::position_t position = source::position(&compiled->registry, outcome.range.start);
    return core::append(out, core::text("trapped with ")) && core::append(out, ir::trap_name(outcome.trap)) && core::append(out, core::text(" at ")) &&
           core::append(out, source::file(&compiled->registry, position.file).path) && core::append_byte(out, ' ') && core::append_unsigned(out, position.line) && core::append_byte(out, ':') &&
           core::append_unsigned(out, position.column);
}

// One mismatch, at the Markdown line of the tag or of the diagnostic's start.
// The log the run left, when it left one: `, and logged` with each line; and what it emitted, when it did.
static bool _append_log(core::string_builder_t *out, const spec::compiled_t *compiled)
{
    bool kept = compiled->held.lines.count == 0 || core::append(out, core::text("; it logged"));
    for (uint32_t line = 0; line < compiled->held.lines.count && kept; line++)
    {
        kept = core::append(out, core::text(line == 0 ? " \"" : ", \"")) && core::append(out, test_host::line(&compiled->held, line)) && core::append_byte(out, '"');
    }
    bool emitted = compiled->held.emitted.bytes.count > 0;
    return kept && (!emitted || (core::append(out, core::text("; it emitted ")) && core::append(out, core::view(&compiled->held.emitted))));
}

static void _fail_mismatch(test::context_t *context, const spec::specification_t *specification, uint32_t example, const spec::compiled_t *compiled, const spec::mismatch_t &mismatch)
{
    const spec::example_t &shown = specification->examples.data[example];
    core::string_view_t path = specification->documents.data[specification->fences.data[shown.fence].document].path;
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    uint32_t line = 0;
    bool built = true;
    if (mismatch.kind == spec::mismatch_kind_t::internal)
    {
        line = specification->fences.data[shown.fence].line;
        built = core::append(&message, core::text("the IR the compiler built or optimized breaks one of its rules, or runs unlike itself optimized: ")) && core::append(&message, core::view(&compiled->internal));
    }
    else if (mismatch.kind == spec::mismatch_kind_t::unmet)
    {
        const spec::tag_t &tag = specification->tags.data[mismatch.index];
        line = spec::markdown_line(specification, example, specification->files.data[tag.file].offset + tag.at);
        built = core::append(&message, core::text(tag.kind == spec::tag_kind_t::value ? "tagged `# expect: " : tag.kind == spec::tag_kind_t::log ? "tagged `# expect log: " : tag.kind == spec::tag_kind_t::emitted ? "tagged `# expect emitted: " : "tagged `# expect trap ")) &&
                core::append(&message, tag.text) && core::append(&message, core::text("`, and main ")) && _append_outcome(&message, compiled) && _append_log(&message, compiled);
    }
    else if (mismatch.kind == spec::mismatch_kind_t::unlogged)
    {
        line = specification->fences.data[shown.fence].line;
        built = core::append(&message, core::text("the log's line ")) && core::append_unsigned(&message, mismatch.index + 1) && core::append(&message, core::text(" is one no tag expects")) && _append_log(&message, compiled);
    }
    else if (mismatch.kind == spec::mismatch_kind_t::unemitted)
    {
        line = specification->fences.data[shown.fence].line;
        built = core::append(&message, core::text("main emits events, and no tag lists them")) && _append_log(&message, compiled);
    }
    else if (mismatch.kind == spec::mismatch_kind_t::unreported)
    {
        const spec::tag_t &tag = specification->tags.data[mismatch.index];
        line = spec::markdown_line(specification, example, specification->files.data[tag.file].offset + tag.at);
        built = _append_range(&message, specification, tag.file, tag.start, tag.end) && core::append(&message, core::text("tagged ")) &&
                core::append(&message, core::text(tag.kind == spec::tag_kind_t::error ? "error " : "warning ")) && core::append(&message, diagnostics::code_text(tag.code)) &&
                core::append(&message, core::text(", which is not reported"));
    }
    else
    {
        const spec::reported_t &reported = compiled->reported.data[mismatch.index];
        line = spec::markdown_line(specification, example, specification->files.data[reported.file].offset + reported.start);
        built = _append_range(&message, specification, reported.file, reported.start, reported.end) && core::append(&message, core::text("reported ")) &&
                core::append(&message, _severity(reported.severity)) && core::append(&message, diagnostics::code_text(reported.code)) &&
                core::append(&message, core::text(mismatch.kind == spec::mismatch_kind_t::untagged ? ", which no tag expects" : ", beyond the reach, which no tag expects exactly (plans/003 04, on 003-04-2's Q1)"));
    }
    fail_at(context, path, line, built ? core::view(&message) : core::text("a mismatch whose text could not be built"));
    core::destroy(&message);
}

// A failing verdict that is about the manifest, the line to add, remove or correct; or about the model, which holds an
// error nothing reported.
static void _fail_listing(test::context_t *context, const spec::specification_t *specification, uint32_t example, spec::verdict_t verdict, core::string_view_t unsupported, const spec::manifest_entry_t *entry,
                          const semantic::model_t &model)
{
    const spec::fence_t &fence = specification->fences.data[specification->examples.data[example].fence];
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bool built = true;
    switch (verdict)
    {
    case spec::verdict_t::unlisted:
        built = core::append(&message, core::text("the compilation ends `unsupported` (")) && core::append(&message, unsupported) &&
                core::append(&message, core::text("), and the example is not listed; add to tests/spec/unsupported.txt: ")) && spec::append_manifest_line(&message, specification, example, unsupported);
        break;
    case spec::verdict_t::listed_supported:
        built = core::append(&message, core::text("the example is listed, and its compilation does not end `unsupported`; remove from tests/spec/unsupported.txt: ")) &&
                spec::append_manifest_line(&message, specification, example, entry->feature);
        break;
    case spec::verdict_t::other_feature:
        built = core::append(&message, core::text("the compilation ends `unsupported` (")) && core::append(&message, unsupported) && core::append(&message, core::text("), not as listed (")) &&
                core::append(&message, entry->feature) && core::append(&message, core::text("); correct the line to: ")) && spec::append_manifest_line(&message, specification, example, unsupported);
        break;
    case spec::verdict_t::unaccounted:
        if (model.run_faulted)
        {
            built = core::append(&message, core::text("a constant's run broke on a fault of ours, whatever else the compilation reported (AQ577)"));
            break;
        }
        // AQ278: the net's own verdict named as it is, so a `faulted` compile does not read as one built from.
        built = core::append(&message, model.status == semantic::status_t::faulted ? core::text("the compilation ends `faulted`") : core::text("the compilation ends `compiled`")) &&
                core::append(&message, core::text(" with no error reported, and its model holds the error type or an erroneous symbol: an error went unreported (V3)"));
        break;
    case spec::verdict_t::none:
    case spec::verdict_t::passed:
    case spec::verdict_t::pending:
    case spec::verdict_t::listed:
    case spec::verdict_t::failed:
        built = core::append(&message, core::text("an example the reader could not read: docs_read_without_problems names why"));
        break;
    }
    fail_at(context, specification->documents.data[fence.document].path, fence.line, built ? core::view(&message) : core::text("a failure whose text could not be built"));
    core::destroy(&message);
}

// Whether two arrays hold the same items, and a copy of one.
template <typename T>
static bool _same_items(const core::array_t<T> &first, const core::array_t<T> &second)
{
    return first.count == second.count && (first.count == 0 || memcmp(first.data, second.data, sizeof(T) * first.count) == 0);
}

template <typename T>
static bool _copy_items(core::array_t<T> *into, const core::array_t<T> &from)
{
    if (!core::resize(into, from.count))
    {
        return false;
    }
    if (from.count > 0)
    {
        memcpy(into->data, from.data, sizeof(T) * from.count);
    }
    return true;
}

static void every_example_runs_alike_under_any_seed(test::context_t *context)
{
    // plans/005-data 07 R3, R21: the seed a run's maps hash their keys under changes nothing a program observes: every
    // example that runs gives the VM's results, trap and message alike under seed 0 (the judge's), 1 and the case's
    // random one, its maps' text forms, orders and equality among them.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    test::random_t random = {.state = test::seed(context)};
    const uint64_t seeds[2] = {1, test::next(&random)};
    uint32_t ran = 0;
    uint32_t differ = 0;
    for (uint32_t example = 0; example < specification.examples.count; example++)
    {
        spec::compiled_t compiled = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, example, &compiled));
        if (!compiled.ran || compiled.internal.bytes.count > 0)
        {
            spec::destroy(&compiled);
            continue;
        }
        ran++;
        core::array_t<uint64_t> results = {.allocator = context->allocator};
        core::array_t<uint8_t> text = {.allocator = context->allocator};
        core::array_t<uint64_t> elements = {.allocator = context->allocator};
        bool copied = _copy_items(&results, compiled.vm_results) && _copy_items(&text, compiled.vm_text) && _copy_items(&elements, compiled.vm_elements);
        PYCO_SCRIPT_REQUIRE(context, copied);
        bytecode::trap_t trap = compiled.vm_trap;
        for (uint64_t seed : seeds)
        {
            PYCO_SCRIPT_REQUIRE(context, spec::rerun_vm(&compiled, seed));
            bool alike = compiled.internal.bytes.count == 0 && compiled.vm_trap == trap && _same_items(compiled.vm_results, results) && _same_items(compiled.vm_text, text) && _same_items(compiled.vm_elements, elements);
            if (!alike)
            {
                const spec::fence_t &fence = specification.fences.data[specification.examples.data[example].fence];
                fail_at(context, specification.documents.data[fence.document].path, fence.line, core::text("the example's run differs under another seed"));
                differ++;
            }
        }
        core::destroy(&results);
        core::destroy(&text);
        core::destroy(&elements);
        spec::destroy(&compiled);
    }
    printf("pyco-script-spec-tests: %u examples run alike under seeds 0, 1 and %llu\n", ran, static_cast<unsigned long long>(seeds[1]));
    PYCO_SCRIPT_CHECK(context, differ == 0 && ran > 100); // 145 at 07-1, the rest compiled only or failing as tagged
    spec::destroy(&specification);
}

static void every_example_agrees_with_its_tags(test::context_t *context)
{
    // V16's accounting, amended by R3: each example passes, is pending, fails or is listed, and the counts are printed;
    // none is pending for the checker (AQ63).
    spec::specification_t specification = {};
    spec::manifest_t manifest = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && _read_manifest(context, &specification, &manifest));
    uint32_t passed = 0;
    uint32_t pending_checker = 0;
    uint32_t pending_run = 0;
    uint32_t failed = 0;
    uint32_t listed = 0;
    bool kept = true;
    for (uint32_t example = 0; example < specification.examples.count && kept; example++)
    {
        spec::judgement_t judgement = {};
        kept = spec::judge(context->allocator, &specification, &manifest, example, &judgement);
        if (!kept)
        {
            // The judge refused, so the count stops short: the example it stopped at, named.
            const spec::fence_t &fence = specification.fences.data[specification.examples.data[example].fence];
            fail_at(context, specification.documents.data[fence.document].path, fence.line, core::text("the judge refused the example (the allocator or a library refusal), so the examples after it went unjudged"));
        }
        spec::verdict_t verdict = judgement.verdict;
        passed += verdict == spec::verdict_t::passed;
        pending_checker += verdict == spec::verdict_t::pending && judgement.comparison.waits_for == spec::phase_t::checker;
        pending_run += verdict == spec::verdict_t::pending && judgement.comparison.waits_for == spec::phase_t::run;
        listed += verdict == spec::verdict_t::listed;
        failed += spec::fails(verdict);
        for (uint32_t index = 0; index < judgement.comparison.mismatches.count; index++)
        {
            _fail_mismatch(context, &specification, example, &judgement.compiled, judgement.comparison.mismatches.data[index]);
        }
        if (spec::fails(verdict) && (judgement.comparison.mismatches.count == 0 || verdict == spec::verdict_t::unaccounted))
        {
            _fail_listing(context, &specification, example, verdict, judgement.compiled.unsupported, judgement.entry, judgement.compiled.model);
        }
        // Nothing waits for the checker: a code it reports is within the reach from the stage that reports it (AQ63),
        // so an example tagged with one is compared, never left pending.
        if (verdict == spec::verdict_t::pending && judgement.comparison.waits_for == spec::phase_t::checker)
        {
            const spec::fence_t &fence = specification.fences.data[specification.examples.data[example].fence];
            fail_at(context, specification.documents.data[fence.document].path, fence.line, core::text("the example waits for the checker: a code it expects is beyond the reach (expectations.cpp's tables)"));
        }
        spec::destroy(&judgement);
    }
    printf("pyco-script-spec-tests: %u examples: %u passed, %u pending (%u for the checker, %u for a run), %u failed, %u listed\n", specification.examples.count, passed, pending_checker + pending_run, pending_checker,
           pending_run, failed, listed);
    PYCO_SCRIPT_CHECK(context, kept && failed == 0 && specification.examples.count > 400);
    PYCO_SCRIPT_CHECK_EQUAL(context, passed + pending_checker + pending_run + failed + listed, specification.examples.count);
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

static void the_specification_is_well_formed(test::context_t *context)
{
    // The structural checks (R5), each problem at its line, and the counts check_spec.py printed (R5's agreement row).
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    spec::findings_t findings = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::check_structure(&specification, &findings));
    _fail_problems(context, {.data = findings.problems.data, .count = findings.problems.count});
    PYCO_SCRIPT_CHECK(context, findings.problems.count == 0);
    spec::structure_counts_t counts = {};
    PYCO_SCRIPT_REQUIRE(context, spec::count_structure(&specification, &counts));
    printf("pyco-script-spec-tests: blocks: %u pyco, %u pyco-bytes, %u grammar, %u other; %u example files, %u file markers\n", counts.pyco_blocks, counts.bytes_blocks, counts.grammar_blocks,
           counts.other_blocks, counts.example_files, counts.file_markers);
    printf("pyco-script-spec-tests: grammar: %u productions in grammar.md, %u in the other files\n", counts.grammar_productions, counts.other_productions);
    printf("pyco-script-spec-tests: catalogue: %u codes (%u retired, %u shown by the library's tests), %u traps; tagged: %u codes, %u traps\n", counts.codes, counts.retired_codes, counts.library_codes,
           counts.traps, counts.tagged_codes, counts.tagged_traps);
    spec::destroy(&findings);
    spec::destroy(&specification);
}

static void the_manifest_is_exact(test::context_t *context)
{
    // Each line well formed and naming an example of its file and section, in the specification's order, none twice
    // (R2). Whether each listed example ends `unsupported` with its feature is every_example_agrees_with_its_tags's.
    spec::specification_t specification = {};
    spec::manifest_t manifest = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification) && _read_manifest(context, &specification, &manifest));
    _fail_problems(context, {.data = manifest.problems.data, .count = manifest.problems.count});
    PYCO_SCRIPT_CHECK(context, manifest.problems.count == 0);
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

static const test::case_t CASES[] = {
    {"docs_read_without_problems", docs_read_without_problems},
    {"every_example_agrees_with_its_tags", every_example_agrees_with_its_tags},
    {"every_example_runs_alike_under_any_seed", every_example_runs_alike_under_any_seed},
    {"the_manifest_is_exact", the_manifest_is_exact},
    {"the_specification_is_well_formed", the_specification_is_well_formed},
    {"reader_orders_files_by_the_chapter_table", reader_orders_files_by_the_chapter_table},
    {"reader_splits_examples_into_files", reader_splits_examples_into_files},
    {"reader_reads_every_kind_of_tag", reader_reads_every_kind_of_tag},
    {"reader_decodes_pyco_bytes", reader_decodes_pyco_bytes},
    {"reader_reports_what_it_cannot_read", reader_reports_what_it_cannot_read},
    {"reach_tables_are_disjoint", reach_tables_are_disjoint},
    {"examples_are_resolved_from_main", examples_are_resolved_from_main},
    {"comparison_is_exact_within_the_reach", comparison_is_exact_within_the_reach},
    {"verdicts_follow_v16", verdicts_follow_v16},
    {"examples_are_judged_whole", examples_are_judged_whole},
    {"an_example_past_the_interpreters_cap_fails", an_example_past_the_interpreters_cap_fails},
    {"a_deep_tree_is_written_whole", a_deep_tree_is_written_whole},
    {"a_refused_judgement_is_no_mismatch", a_refused_judgement_is_no_mismatch},
    {"errors_are_accounted_for", errors_are_accounted_for},
    {"manifest_hash_is_fnv1a_of_the_block_as_written", manifest_hash_is_fnv1a_of_the_block_as_written},
    {"manifest_lines_are_read_against_the_specification", manifest_lines_are_read_against_the_specification},
    {"fences_have_known_info_strings", fences_have_known_info_strings},
    {"outcome_tags_stand_where_they_must", outcome_tags_stand_where_they_must},
    {"catalogue_and_tags_agree", catalogue_and_tags_agree},
    {"traps_are_tagged_and_known", traps_are_tagged_and_known},
    {"grammar_agrees_with_its_chapters", grammar_agrees_with_its_chapters},
    {"links_and_anchors_resolve", links_and_anchors_resolve},
    {"anchors_are_unique_in_a_file", anchors_are_unique_in_a_file},
    {"prose_fits_120_columns", prose_fits_120_columns},
    {"files_end_lines_with_line_feeds", files_end_lines_with_line_feeds},
    {"structure_counts_count_each_kind", structure_counts_count_each_kind},
    {"codes_match_the_catalogue", codes_match_the_catalogue},
    {"json_is_the_readmes_example", json_is_the_readmes_example},
    {"parser_survives_mutated_examples", parser_survives_mutated_examples},
    {"checker_survives_mutated_examples", checker_survives_mutated_examples},
    {"a_listing_moves_nothing_of_the_code", a_listing_moves_nothing_of_the_code},
    {"a_closed_list_is_the_whole_ones_start", a_closed_list_is_the_whole_ones_start},
    {"a_calls_diagnostic_ends_refused_at_any_allocation", a_calls_diagnostic_ends_refused_at_any_allocation},
    {"structs_end_refused_at_any_allocation", structs_end_refused_at_any_allocation},
    {"compile_time_examples_end_refused_at_any_allocation", compile_time_examples_end_refused_at_any_allocation},
    {"functions_as_parameters_end_refused_at_any_allocation", functions_as_parameters_end_refused_at_any_allocation},
    {"interfaces_end_refused_at_any_allocation", interfaces_end_refused_at_any_allocation},
    {"generics_end_refused_at_any_allocation", generics_end_refused_at_any_allocation},
    {"compile_time_runs_end_refused_at_any_allocation", compile_time_runs_end_refused_at_any_allocation},
    {"mutated_examples_end_refused_at_any_allocation", mutated_examples_end_refused_at_any_allocation},
    {"compilations_are_the_same_under_any_map_seed", compilations_are_the_same_under_any_map_seed},
    {"every_program_ends_alike_over_drawn_layouts", every_program_ends_alike_over_drawn_layouts},
    {"a_host_calls_every_example_alike", a_host_calls_every_example_alike},
    {"every_place_holds_a_type_aligned_to_16", every_place_holds_a_type_aligned_to_16},
    {"a_refusal_over_given_layouts_ends_clean", a_refusal_over_given_layouts_ends_clean},
    {"two_threads_count_one_value", two_threads_count_one_value},
    {"a_functions_places_are_counted_as_the_verifier_counts_them", a_functions_places_are_counted_as_the_verifier_counts_them},
    {"ir_survives_mutated_programs", ir_survives_mutated_programs},
    {"bytecode_survives_mutated_programs", bytecode_survives_mutated_programs},
    {"a_constant_byte_is_placed_by_its_stored_form", a_constant_byte_is_placed_by_its_stored_form},
    {"an_aimed_mutation_is_asked_by_the_codes_paths", an_aimed_mutation_is_asked_by_the_codes_paths},
    {"a_rename_keeps_a_call_through_a_value_valid", a_rename_keeps_a_call_through_a_value_valid},
    // Before the fuzz: with a host's compile back at the language's limit, its watchdog ends the run at the corpus's
    // own input (a_constant_grown_to_its_limit), and no case after it is reached (AQ675).
    {"a_source_input_is_compiled_at_the_checkers_limit", a_source_input_is_compiled_at_the_checkers_limit},
    {"sources_fuzzed_by_coverage", sources_fuzzed_by_coverage},
    {"a_cost_shape_reaching_no_run_is_caught", a_cost_shape_reaching_no_run_is_caught},
    {"the_source_budget_falls_with_size", the_source_budget_falls_with_size},
    {"a_block_shape_not_run_to_its_budget_is_caught", a_block_shape_not_run_to_its_budget_is_caught},
    {"the_block_budget_falls_with_size", the_block_budget_falls_with_size},
    {"blocks_fuzzed_by_coverage", blocks_fuzzed_by_coverage},
    {"the_block_corpus_still_holds", the_block_corpus_still_holds},
    {"the_source_corpus_still_holds", the_source_corpus_still_holds},
    {"a_block_that_lost_its_verdict_fails", a_block_that_lost_its_verdict_fails},
    {"a_held_program_off_its_trap_fails", a_held_program_off_its_trap_fails},
};

// The coverage-guided targets' long-run options (cases.h, coverage_runs.cpp) are taken first, the rest left to the
// framework.
int main(int argument_count, char **arguments)
{
    const char *passed[64] = {};
    int32_t count = 0;
    for (int32_t index = 0; index < argument_count && count < 63; index++)
    {
        if (index > 0 && strncmp(arguments[index], "--corpus=", 9) == 0)
        {
            set_corpus_directory(arguments[index] + 9);
        }
        else if (index == 0 || !coverage_option(arguments[0], arguments[index]))
        {
            passed[count++] = arguments[index];
        }
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), count, passed);
}
