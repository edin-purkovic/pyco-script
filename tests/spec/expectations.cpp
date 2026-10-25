// spec/expectations.cpp - each example compiled as far as the compiler goes and compared with its tags (plans/003 03
// R3, R7, R8, and 04): the reach, which is the codes the built phases' tables hold; the exact comparison within it, by
// code, severity and whole range; what lies beyond it, held to the tags it meets; and V16's verdict, with the
// manifest's entry.

#include "spec.h"

namespace pyco
{
    namespace spec
    {
        using code_t = diagnostics::code_t;

        // ---- the reach --------------------------------------------------------------------------------------------

        // The codes the lexer reports (plans/003 01).
        static bool _lexer_reports(code_t code)
        {
            uint32_t value = static_cast<uint32_t>(code);
            bool first_ones = value >= static_cast<uint32_t>(code_t::e0101) && value <= static_cast<uint32_t>(code_t::e0118) && code != code_t::e0106;
            return first_ones || code == code_t::e0120 || code == code_t::e9901 || code == code_t::e9906;
        }

        // The codes the parser reports (plans/003 02 R9, amended by R12, R16 and R17).
        static bool _parser_reports(code_t code)
        {
            switch (code)
            {
            case code_t::e0106:
            case code_t::e0119:
            case code_t::e0121:
            case code_t::e0122:
            case code_t::e0123:
            case code_t::e0124:
            case code_t::e0125:
            case code_t::e0311:
            case code_t::e0312:
            case code_t::e0313:
            case code_t::e0314:
            case code_t::e0410:
            case code_t::e0411:
            case code_t::e0412:
            case code_t::e0414:
            case code_t::e0415:
            case code_t::e0417:
            case code_t::e0513:
            case code_t::e0516:
            case code_t::e0517:
            case code_t::e0518:
            case code_t::e0519:
            case code_t::e0520:
            case code_t::e0523:
            case code_t::e0612:
            case code_t::e0707:
            case code_t::e1701:
            case code_t::e1707:
            case code_t::e1710:
            case code_t::e1714:
            case code_t::e1903:
            case code_t::e1904:
            case code_t::e1910:
            case code_t::e9907:
                return true;
            default:
                return false;
            }
        }

        static bool _within(code_t code, code_t first, code_t last)
        {
            uint32_t value = static_cast<uint32_t>(code);
            return value >= static_cast<uint32_t>(first) && value <= static_cast<uint32_t>(last);
        }

        // The codes the checker reports where every place they arise is checked (plans/003 04 K1): at 05's end, every
        // code of chapters 02-05 and 17 that M3 reports, its warnings included, 20's two and E9902 (05 R7).
        static bool _checker_reports(code_t code)
        {
            if (_within(code, code_t::e0201, code_t::e0213) || _within(code, code_t::e0301, code_t::e0310) || _within(code, code_t::e0315, code_t::e0318) || _within(code, code_t::e0401, code_t::e0409) ||
                _within(code, code_t::e0501, code_t::e0512) || _within(code, code_t::e1702, code_t::e1706) || _within(code, code_t::e1711, code_t::e1713))
            {
                return true;
            }
            switch (code)
            {
            case code_t::w0201:
            case code_t::w0202:
            case code_t::w0203:
            case code_t::w0401:
            case code_t::w0402:
            case code_t::w0501:
            case code_t::w1701:
            case code_t::w1702:
            case code_t::e0413:
            case code_t::e0416:
            case code_t::e0418:
            case code_t::e0419:
            case code_t::e0420:
            case code_t::e0514:
            case code_t::e0515:
            case code_t::e0521:
            case code_t::e0522:
            case code_t::e1715:
            case code_t::e2006:
            case code_t::e2007:
            case code_t::e9902:
                return true;
            default:
                return false;
            }
        }

        bool reports(phase_t phase, code_t code)
        {
            switch (phase)
            {
            case phase_t::lexer:
                return _lexer_reports(code);
            case phase_t::parser:
                return _parser_reports(code);
            case phase_t::checker:
                return _checker_reports(code);
            case phase_t::none:
            case phase_t::run:
                return false;
            }
            return false;
        }

        phase_t phase_of(code_t code)
        {
            return reports(phase_t::lexer, code) ? phase_t::lexer : reports(phase_t::parser, code) ? phase_t::parser
                                                                                                   : phase_t::checker;
        }

        bool built(phase_t phase)
        {
            return phase == phase_t::lexer || phase == phase_t::parser || phase == phase_t::checker;
        }

        bool reached(code_t code)
        {
            return reports(phase_t::lexer, code) || reports(phase_t::parser, code) || reports(phase_t::checker, code);
        }

        // ---- compiling ----------------------------------------------------------------------------------------------

        // The example's files as the resolver's source (17): a directory lists the files directly in it, and the
        // runner's test host declares `test` (README "The runner's test host"), which M5 builds, so its import ends the
        // compilation `unsupported` (03 R4).
        struct _example_source_t
        {
            const specification_t *specification;
            const example_t *example;
        };

        static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
        {
            const _example_source_t *source = static_cast<const _example_source_t *>(user_data);
            for (uint32_t index = 0; index < source->example->file_count; index++)
            {
                core::string_view_t path = source->specification->files.data[source->example->first_file + index].path;
                uint32_t start = 0;
                if (directory.length > 0)
                {
                    if (path.length <= directory.length || !core::starts_with(path, directory) || path.data[directory.length] != '/')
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
            const _example_source_t *source = static_cast<const _example_source_t *>(user_data);
            for (uint32_t index = 0; index < source->example->file_count; index++)
            {
                const example_file_t &file = source->specification->files.data[source->example->first_file + index];
                if (core::equal(file.path, path))
                {
                    *text = file.text;
                    return true;
                }
            }
            return false;
        }

        static bool _is_host_module(void *user_data, core::string_view_t path)
        {
            PYCO_UNUSED(user_data); // the runner's test host has one module
            return core::equal(path, core::text("test"));
        }

        bool compile(const specification_t *specification, uint32_t example, compiled_t *compiled)
        {
            const allocator_t *allocator = compiled->allocator;
            compiled->registry = {.allocator = allocator};
            compiled->interner = {.allocator = allocator};
            compiled->diagnostics = {.allocator = allocator};
            compiled->program = {.allocator = allocator};
            compiled->model = {.allocator = allocator};
            compiled->example_files = {.allocator = allocator};
            compiled->reported = {.allocator = allocator};
            compiled->unsupported = {};
            const example_t &shown = specification->examples.data[example];
            _example_source_t files = {.specification = specification, .example = &shown};
            semantic::resolver_source_t source = {.user_data = &files, .list = _list, .read = _read, .is_host_module = _is_host_module};
            // The root's file is main.pyco, the text before the first file marker (README "Programs of several files").
            bool kept = semantic::resolve(source, specification->files.data[shown.first_file].path, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->program);
            kept = kept && semantic::check(&compiled->program, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->model, {.required_entry = core::text("main")});
            kept = kept && diagnostics::finish(&compiled->diagnostics, &compiled->registry);
            if (kept && compiled->model.status == semantic::status_t::unsupported)
            {
                compiled->unsupported = semantic::feature_name(compiled->model.feature);
            }
            for (uint32_t file = 0; kept && file < source::file_count(&compiled->registry); file++)
            {
                uint32_t found = UINT32_MAX;
                for (uint32_t index = 0; index < shown.file_count && found == UINT32_MAX; index++)
                {
                    found = core::equal(source::file(&compiled->registry, file).path, specification->files.data[shown.first_file + index].path) ? shown.first_file + index : UINT32_MAX;
                }
                kept = found != UINT32_MAX && core::push(&compiled->example_files, found);
            }
            for (uint32_t index = 0; kept && index < diagnostics::count(&compiled->diagnostics); index++)
            {
                diagnostics::diagnostic_t shown_diagnostic = diagnostics::diagnostic(&compiled->diagnostics, index);
                source::position_t start = source::position(&compiled->registry, shown_diagnostic.range.start);
                source::position_t end = source::position(&compiled->registry, shown_diagnostic.range.end);
                reported_t reported = {
                    .file = core::at(&compiled->example_files, start.file),
                    .start = start.offset,
                    .end = end.offset,
                    .code = shown_diagnostic.code,
                    .severity = shown_diagnostic.severity,
                };
                kept = core::push(&compiled->reported, reported);
            }
            return kept;
        }

        bool errors_accounted_for(const semantic::model_t *model)
        {
            if (model->status != semantic::status_t::compiled)
            {
                return true;
            }
            bool clean = true;
            for (uint32_t file = 0; file < model->files.count && clean; file++)
            {
                const core::array_t<semantic::type_t> &types = model->files.data[file].types;
                for (uint32_t node = 0; node < types.count && clean; node++)
                {
                    clean = !semantic::same(types.data[node], semantic::TYPE_ERROR);
                }
            }
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && clean; symbol++)
            {
                const semantic::symbol_row_t &row = model->symbols.data[symbol];
                clean = !(row.flags & semantic::SYMBOL_ERRONEOUS) && !semantic::same(row.type, semantic::TYPE_ERROR);
            }
            // A signature's parameters and result, and a `results` type's types, are each a part; a part that is a
            // `results` type is a row of its own, so one pass over the rows reaches every part.
            const semantic::type_table_t *table = &model->types;
            for (uint32_t row = semantic::BUILT_IN_TYPE_COUNT; row < table->rows.count && clean; row++)
            {
                semantic::type_t type = {row};
                semantic::type_kind_t kind = semantic::kind_of(table, type);
                if (kind == semantic::type_kind_t::signature)
                {
                    clean = !semantic::same(semantic::result_type(table, type), semantic::TYPE_ERROR);
                    for (uint32_t index = 0; index < semantic::parameter_count(table, type) && clean; index++)
                    {
                        clean = !semantic::same(semantic::parameter_type(table, type, index), semantic::TYPE_ERROR);
                    }
                }
                else if (kind == semantic::type_kind_t::results)
                {
                    for (uint32_t index = 0; index < semantic::result_count(table, type) && clean; index++)
                    {
                        clean = !semantic::same(semantic::result_at(table, type, index), semantic::TYPE_ERROR);
                    }
                }
            }
            return clean;
        }

        void destroy(compiled_t *compiled)
        {
            core::destroy(&compiled->reported);
            core::destroy(&compiled->example_files);
            semantic::destroy(&compiled->model);
            semantic::destroy(&compiled->program);
            diagnostics::destroy(&compiled->diagnostics);
            core::destroy(&compiled->interner);
            source::destroy(&compiled->registry);
        }

        // ---- comparing ----------------------------------------------------------------------------------------------

        static bool _is_diagnostic(tag_kind_t kind)
        {
            return kind == tag_kind_t::error || kind == tag_kind_t::warning;
        }

        static void _waits_for(comparison_t *comparison, phase_t phase)
        {
            if (comparison->waits_for == phase_t::none || static_cast<uint32_t>(phase) < static_cast<uint32_t>(comparison->waits_for))
            {
                comparison->waits_for = phase;
            }
        }

        bool compare(const specification_t *specification, uint32_t example, core::view_t<const reported_t> reported, bool unsupported, comparison_t *comparison)
        {
            core::clear(&comparison->mismatches);
            comparison->waits_for = phase_t::none;
            const example_t &shown = specification->examples.data[example];
            core::array_t<bool> matched = {.allocator = comparison->mismatches.allocator};
            bool kept = core::resize(&matched, shown.tag_count);
            for (uint32_t index = 0; index < reported.count && kept; index++)
            {
                const reported_t &diagnostic = reported.data[index];
                tag_kind_t kind = diagnostic.severity == diagnostics::severity_t::error ? tag_kind_t::error : tag_kind_t::warning;
                bool found = false;
                for (uint32_t tag = 0; tag < shown.tag_count && !found; tag++)
                {
                    const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                    found = !matched.data[tag] && expected.kind == kind && expected.code == diagnostic.code && expected.file == diagnostic.file && expected.start == diagnostic.start && expected.end == diagnostic.end;
                    matched.data[tag] = matched.data[tag] || found;
                }
                if (!found)
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = reached(diagnostic.code) ? mismatch_kind_t::untagged : mismatch_kind_t::unreached, .index = index});
                }
            }
            for (uint32_t tag = 0; tag < shown.tag_count && kept; tag++)
            {
                const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                if (!_is_diagnostic(expected.kind))
                {
                    _waits_for(comparison, phase_t::run);
                }
                else if (!reached(expected.code))
                {
                    // Met or not, beyond the reach it is not yet exact.
                    _waits_for(comparison, phase_of(expected.code));
                }
                else if (matched.data[tag])
                {
                    continue;
                }
                else if (unsupported && phase_of(expected.code) == phase_t::checker)
                {
                    _waits_for(comparison, phase_t::checker);
                }
                else
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unreported, .index = shown.first_tag + tag});
                }
            }
            core::destroy(&matched);
            return kept;
        }

        void destroy(comparison_t *comparison)
        {
            core::destroy(&comparison->mismatches);
        }

        // ---- the verdict --------------------------------------------------------------------------------------------

        verdict_t verdict(bool read, bool accounted, const comparison_t *comparison, core::string_view_t unsupported, const manifest_entry_t *entry)
        {
            // A failure is a failure whether or not the example is listed, so the manifest hides nothing; and nothing
            // pending turns one into a pass (R3). An error left unreported is named whatever the comparison found.
            if (!read)
            {
                return verdict_t::failed;
            }
            if (!accounted)
            {
                return verdict_t::unaccounted;
            }
            if (comparison->mismatches.count)
            {
                return verdict_t::failed;
            }
            if (unsupported.length)
            {
                return !entry ? verdict_t::unlisted : core::equal(entry->feature, unsupported) ? verdict_t::listed
                                                                                               : verdict_t::other_feature;
            }
            if (entry)
            {
                return verdict_t::listed_supported;
            }
            return comparison->waits_for == phase_t::none ? verdict_t::passed : verdict_t::pending;
        }

        bool judge(const allocator_t *allocator, const specification_t *specification, const manifest_t *manifest, uint32_t example, judgement_t *judgement)
        {
            *judgement = {.compiled = {.allocator = allocator}, .comparison = {.mismatches = {.allocator = allocator}}};
            judgement->read = true;
            for (uint32_t index = 0; index < specification->problems.count; index++)
            {
                judgement->read = judgement->read && specification->problems.data[index].example != example + 1;
            }
            bool compiled = compile(specification, example, &judgement->compiled);
            const reported_t *reported = judgement->compiled.reported.data;
            bool compared = compare(specification, example, {.data = reported, .count = judgement->compiled.reported.count}, judgement->compiled.unsupported.length != 0, &judgement->comparison);
            judgement->entry = entry_for(manifest, example);
            bool accounted = !compiled || errors_accounted_for(&judgement->compiled.model);
            judgement->verdict = verdict(judgement->read && compiled, accounted, &judgement->comparison, judgement->compiled.unsupported, judgement->entry);
            return compared;
        }

        void destroy(judgement_t *judgement)
        {
            destroy(&judgement->comparison);
            destroy(&judgement->compiled);
        }

        bool fails(verdict_t verdict)
        {
            switch (verdict)
            {
            case verdict_t::passed:
            case verdict_t::pending:
            case verdict_t::listed:
                return false;
            case verdict_t::none:
            case verdict_t::failed:
            case verdict_t::unlisted:
            case verdict_t::listed_supported:
            case verdict_t::other_feature:
            case verdict_t::unaccounted:
                return true;
            }
            return true;
        }
    } // namespace spec
} // namespace pyco
