// spec/expectations.cpp - each example compiled as far as the compiler goes and compared with its tags (plans/003 03
// R3, R7, R8): the reach, which is the codes the built phases report; the exact comparison within it, by code,
// severity and whole range; what waits beyond it; and V16's verdict, with the manifest's entry.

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

        bool reports(phase_t phase, code_t code)
        {
            switch (phase)
            {
            case phase_t::lexer:
                return _lexer_reports(code);
            case phase_t::parser:
                return _parser_reports(code);
            case phase_t::none:
            case phase_t::checker:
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
            return phase == phase_t::lexer || phase == phase_t::parser;
        }

        // ---- compiling ----------------------------------------------------------------------------------------------

        bool compile(const specification_t *specification, uint32_t example, compiled_t *compiled)
        {
            const allocator_t *allocator = compiled->allocator;
            compiled->registry = {.allocator = allocator};
            compiled->interner = {.allocator = allocator};
            compiled->diagnostics = {.allocator = allocator};
            compiled->reported = {.allocator = allocator};
            compiled->unsupported = {};
            const example_t &shown = specification->examples.data[example];
            bool kept = true;
            for (uint32_t index = 0; index < shown.file_count && kept; index++)
            {
                const example_file_t &file = specification->files.data[shown.first_file + index];
                uint32_t registered = 0;
                kept = source::add_file(&compiled->registry, file.path, file.text, index, &registered) == source::add_result_t::added;
            }
            for (uint32_t index = 0; index < shown.file_count && kept; index++)
            {
                syntax::tree_t tree = {.allocator = allocator};
                kept = syntax::parse(&compiled->registry, index, &compiled->interner, &compiled->diagnostics, &tree);
                syntax::destroy(&tree);
            }
            kept = kept && diagnostics::finish(&compiled->diagnostics, &compiled->registry);
            for (uint32_t index = 0; kept && index < diagnostics::count(&compiled->diagnostics); index++)
            {
                diagnostics::diagnostic_t shown_diagnostic = diagnostics::diagnostic(&compiled->diagnostics, index);
                source::position_t start = source::position(&compiled->registry, shown_diagnostic.range.start);
                source::position_t end = source::position(&compiled->registry, shown_diagnostic.range.end);
                reported_t reported = {
                    .file = shown.first_file + start.file,
                    .start = start.offset,
                    .end = end.offset,
                    .code = shown_diagnostic.code,
                    .severity = shown_diagnostic.severity,
                };
                kept = core::push(&compiled->reported, reported);
            }
            return kept;
        }

        void destroy(compiled_t *compiled)
        {
            core::destroy(&compiled->reported);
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

        bool compare(const specification_t *specification, uint32_t example, core::view_t<const reported_t> reported, comparison_t *comparison)
        {
            core::clear(&comparison->mismatches);
            comparison->waits_for = phase_t::none;
            const example_t &shown = specification->examples.data[example];
            core::array_t<bool> matched = {.allocator = comparison->mismatches.allocator};
            bool kept = core::resize(&matched, shown.tag_count);
            for (uint32_t index = 0; index < reported.count && kept; index++)
            {
                const reported_t &diagnostic = reported.data[index];
                if (!built(phase_of(diagnostic.code)))
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unreached, .index = index});
                    continue;
                }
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
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::untagged, .index = index});
                }
            }
            for (uint32_t tag = 0; tag < shown.tag_count && kept; tag++)
            {
                const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                if (matched.data[tag])
                {
                    continue;
                }
                if (!_is_diagnostic(expected.kind))
                {
                    _waits_for(comparison, phase_t::run);
                }
                else if (!built(phase_of(expected.code)))
                {
                    _waits_for(comparison, phase_of(expected.code));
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

        verdict_t verdict(bool read, const comparison_t *comparison, core::string_view_t unsupported, const manifest_entry_t *entry)
        {
            // A failure is a failure whether or not the example is listed, so the manifest hides nothing; and nothing
            // pending turns one into a pass (R3).
            if (!read || comparison->mismatches.count)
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
            bool compared = compare(specification, example, {.data = reported, .count = judgement->compiled.reported.count}, &judgement->comparison);
            judgement->entry = entry_for(manifest, example);
            judgement->verdict = verdict(judgement->read && compiled, &judgement->comparison, judgement->compiled.unsupported, judgement->entry);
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
                return true;
            }
            return true;
        }
    } // namespace spec
} // namespace pyco
