// semantic/patterns.cpp - `match` and `is` (07, plans/005-data/03 R4-R7): a subject's patterns, what each covers of
// its values, and from that whether a `match` covers every value (E0704) and which arms can never be reached (W0701).
//
// **A subject's values are an ordered space of 64-bit points:** an enum's cases by position, a `bool`'s `false` and
// `true`, an integer type's whole range in order (a signed value with its sign bit flipped), and one point for any
// other type, which only `_` covers. A pattern covers one closed interval of it, so `int64`'s and `uint64`'s whole
// ranges are exact at both ends, and nothing computes a bound past them.
//
// **The cover is offline, O(k log k) for k arms:** the intervals' ends cut the space into at most 2k + 1 segments,
// and the arms, in order, take the segments no earlier arm took, each skipping those taken by a union-find's next
// pointer, so each segment is taken once. An arm that takes none is never reached (W0701), and a segment no arm takes
// is a value no arm matches (E0704).

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- the subject's space ------------------------------------------------------------------------------------

        static constexpr uint64_t _SIGN = 1ull << 63;
        // A type parameter's space past the constants every type `integer` admits holds (03 R4, R19).
        static constexpr uint64_t _PARAMETER_REST = 128;

        // A subject's kind and its space, from its type: an enum's base and its cases, a distinct type's
        // representation.
        static void _space(_checker_t *checker, _match_t *match, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t base = representation(types, type);
            match->type = type;
            match->lowest = 0;
            match->highest = 0;
            if (same(type, TYPE_ERROR))
            {
                match->kind = _subject_kind_t::error;
            }
            else if (is_parameter(types, type))
            {
                match->kind = _subject_kind_t::parameter;
                match->highest = _PARAMETER_REST;
            }
            else if (is_result(types, type))
            {
                match->kind = _subject_kind_t::result; // `ok` at 0, `failed` at 1 (005/04 R3)
                match->highest = RESULT_FAILED;
            }
            else if (is_enumeration(types, base))
            {
                match->kind = _subject_kind_t::enumeration;
                match->enumeration = {enumeration_symbol(types, base)};
                uint32_t cases = _row(checker, match->enumeration).field_count;
                match->highest = cases > 0 ? cases - 1 : 0;
                match->empty = cases == 0;
                // Its arms are told apart by its cases' values, which `.low` names with no name of the enum (AQ521). In
                // a cycle with one, its E0210 is reported at the cycle's end.
                match->failed = !_cases_needed(checker, match->enumeration) || match->failed;
            }
            else if (same(base, TYPE_BOOL))
            {
                match->kind = _subject_kind_t::boolean;
                match->highest = 1;
            }
            else if (is_string(types, base))
            {
                match->kind = _subject_kind_t::string; // a point for each constant an arm names, then the rest
                match->highest = UINT64_MAX;
            }
            else if (is_integer(types, operand_representation(types, type)))
            {
                match->kind = _subject_kind_t::integer;
                match->scalar = base;
                uint32_t width = bit_width(types, base);
                if (is_signed(types, base))
                {
                    match->signed_integer = true;
                    match->lowest = _SIGN - (1ull << (width - 1));
                    match->highest = _SIGN + ((1ull << (width - 1)) - 1);
                }
                else
                {
                    match->highest = width == 64 ? UINT64_MAX : (1ull << width) - 1;
                }
            }
            else
            {
                match->kind = _subject_kind_t::other;
            }
        }

        // A constant's point in an integer subject's space: its bits, the sign bit flipped for a signed type, so the
        // points' order is the values'.
        static uint64_t _point(const _match_t *match, uint64_t bits)
        {
            return match->signed_integer ? bits ^ _SIGN : bits;
        }

        void _match_open(_checker_t *checker, const _context_t &context, uint32_t node, _match_t *match, _operand_t subject)
        {
            // An untyped constant takes its default type, as where nothing gives it one (03).
            if (is_untyped(&checker->model->types, subject.type))
            {
                uint32_t subject_node = syntax::child(context.tree, node, 0);
                type_t taken = same(subject.type, TYPE_UNTYPED_FLOAT) ? TYPE_FLOAT32 : TYPE_INT32;
                if (_adapt(checker, context, subject_node, _range(context, subject_node), &subject, taken) != _adapted_t::adapted)
                {
                    subject = ERROR_OPERAND;
                }
            }
            if (is_optional(&checker->model->types, subject.type))
            {
                // An optional is taken apart by 08's forms, not by its cases (E0806), at the `match` or the `is`; its
                // patterns are then quiet.
                uint32_t token = _kind(context, node) == syntax::node_kind_t::match ? _node(context, node).first_token : _node(context, syntax::child(context.tree, node, 0)).last_token + 1;
                diagnostics::report(checker->diagnostics, code_t::e0806, _token_range(context, token));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("bind its value with `if value := maybe`"));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("test its empty case with `maybe == none`"));
                subject = ERROR_OPERAND;
            }
            match->node = node;
            match->subject = subject;
            match->failed = same(subject.type, TYPE_ERROR);
            match->signed_integer = false;
            match->empty = false;
            match->enumeration = {0};
            match->scalar = TYPE_NONE;
            match->covers.allocator = checker->allocator;
            match->strings.allocator = checker->allocator;
            _space(checker, match, subject.type);
        }

        // E0706 at a pattern that can't match the subject (07).
        static void _not_of_subject(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t pattern)
        {
            diagnostics::report(checker->diagnostics, code_t::e0706, _range(context, pattern));
            match->failed = true;
        }

        // A string constant's point in a string subject's space: the place of the first constant of its bytes the match
        // has named, a new one's after them (005/05 R23).
        static bool _string_point(_checker_t *checker, _match_t *match, value_t value, uint64_t *point)
        {
            core::string_view_t text = string_constant(checker->model, value);
            for (uint32_t index = 0; index < match->strings.count; index++)
            {
                if (core::equal(string_constant(checker->model, match->strings.data[index]), text))
                {
                    *point = index;
                    return true;
                }
            }
            *point = match->strings.count;
            if (!core::push(&match->strings, value))
            {
                _refused(checker);
                return false;
            }
            return true;
        }

        // A constant of a pattern in an integer subject's type, a string's in a string subject's (005/05 R23), or of a
        // `bool` subject, as its point; false once it is reported: E0706 for one of another kind, E0304 for an integer
        // that does not fit (005/03 R4).
        static bool _constant_point(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t node, uint32_t pattern, uint64_t *point)
        {
            _operand_t operand = _expression(checker, context, node, TYPE_NONE);
            if (same(operand.type, TYPE_ERROR))
            {
                match->failed = true;
                return false;
            }
            if (is_string(&checker->model->types, operand.type) || match->kind == _subject_kind_t::string)
            {
                if (match->kind != _subject_kind_t::string || !is_string(&checker->model->types, operand.type) || _kind(context, pattern) == syntax::node_kind_t::range_pattern)
                {
                    _not_of_subject(checker, context, match, pattern);
                    return false;
                }
                _record(context, node, match->type, operand.value);
                if (!_string_point(checker, match, operand.value, point))
                {
                    match->failed = true;
                    return false;
                }
                return true;
            }
            bool truth = same(operand.type, TYPE_BOOL);
            if (match->kind == _subject_kind_t::boolean && truth)
            {
                _record(context, node, match->type, operand.value);
                *point = _constant(checker, operand.value).bits;
                return true;
            }
            // A constant against a type parameter's value is a constant given to it (14, plans/006-abstraction 03 R4,
            // R19): under `integer`, since a float `numeric` admits takes no constant pattern (07), E1404 else; then
            // R4's range, 0 to 127, its point its value.
            if (match->kind == _subject_kind_t::parameter && !truth)
            {
                if (!_parameter_allows(checker, match->type, CONSTRAINT_INTEGER, _range(context, pattern)))
                {
                    match->failed = true;
                    return false;
                }
                bool untyped = same(operand.type, TYPE_UNTYPED_INTEGER) && operand.value._value != 0;
                uint64_t value = untyped ? _constant(checker, operand.value).integer.magnitude.low : 0;
                _adapted_t adapted = _adapt(checker, context, node, _range(context, node), &operand, match->type);
                if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !untyped))
                {
                    _not_of_subject(checker, context, match, pattern);
                    return false;
                }
                if (adapted != _adapted_t::adapted)
                {
                    match->failed = true;
                    return false;
                }
                *point = value;
                return true;
            }
            if (match->kind != _subject_kind_t::integer || truth)
            {
                _not_of_subject(checker, context, match, pattern);
                return false;
            }
            // An untyped integer constant, which takes the subject's type as beside any typed operand (02's R4).
            if (_adapt(checker, context, node, _range(context, node), &operand, match->type) != _adapted_t::adapted)
            {
                match->failed = true;
                return false;
            }
            *point = _point(match, _constant(checker, operand.value).bits);
            return true;
        }

        // W0701 at an arm: its pattern up to its `=>`, the arm's head as the source writes it (07's example); at an
        // alternative of several, the alternative alone (005/04 R15).
        static void _never_reached(_checker_t *checker, const _context_t &context, uint32_t pattern, core::string_view_t note)
        {
            // An alternative stands beside a `|`, before it or after it.
            const syntax::tokens_t &tokens = context.tree->tokens;
            uint32_t before = _node(context, pattern).first_token;
            uint32_t after = _node(context, pattern).last_token + 1;
            bool alternative = (before > 0 && syntax::kind(core::at(&tokens.tokens, before - 1)) == syntax::token_kind_t::bar) ||
                               (after < tokens.tokens.count && syntax::kind(core::at(&tokens.tokens, after)) == syntax::token_kind_t::bar);
            source::range_t head = alternative ? _range(context, pattern) : _span(_range(context, pattern), _token_range(context, after));
            diagnostics::report(checker->diagnostics, code_t::w0701, head);
            if (note.length > 0)
            {
                diagnostics::note(checker->diagnostics, note);
            }
        }

        // The names an alternative binds, each a payload field of its case: its binding nodes, which name and type
        // each.
        static uint32_t _names_bound(const _context_t &context, uint32_t pattern)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; _kind(context, pattern) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, pattern); index++)
            {
                count += _kind(context, syntax::child(context.tree, pattern, index)) == syntax::node_kind_t::name ? 1 : 0;
            }
            return count;
        }

        // A binding's type: its case's payload field at its place, or the error when its case is in error.
        static type_t _bound_type(_checker_t *checker, const _context_t &context, uint32_t pattern, uint32_t index)
        {
            type_t of_result = _result_field(checker, context, pattern, index);
            if (!same(of_result, TYPE_NONE))
            {
                return of_result;
            }
            symbol_t found = core::at(&context.side->symbols, _place(context, pattern));
            if (found._value == 0 || _row(checker, found).kind != symbol_kind_t::enum_case || index >= _row(checker, found).field_count)
            {
                return TYPE_ERROR;
            }
            return _field_type_walked(checker, {_row(checker, found).first_field + index});
        }

        // E0712 (005/04 R15): every alternative binds the names the first binds, each of one type, by a map of the
        // first's names, so it is linear in the bindings; at the first alternative that differs, labelled at the first.
        static void _check_alternatives(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t alternatives)
        {
            uint32_t first = syntax::child(context.tree, alternatives, 0);
            core::hash_map_t<uint32_t, type_t> names = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            bool kept = true;
            for (uint32_t index = 0; _kind(context, first) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, first) && kept; index++)
            {
                uint32_t binding = syntax::child(context.tree, first, index);
                if (_kind(context, binding) == syntax::node_kind_t::name)
                {
                    kept = core::insert(&names, _name(context, binding)._value, _bound_type(checker, context, first, index));
                }
            }
            uint32_t named = _names_bound(context, first);
            for (uint32_t alternative = 1; alternative < syntax::child_count(context.tree, alternatives) && kept; alternative++)
            {
                uint32_t pattern = syntax::child(context.tree, alternatives, alternative);
                bool alike = _names_bound(context, pattern) == named;
                for (uint32_t index = 0; alike && _kind(context, pattern) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, pattern); index++)
                {
                    uint32_t binding = syntax::child(context.tree, pattern, index);
                    if (_kind(context, binding) != syntax::node_kind_t::name)
                    {
                        continue;
                    }
                    const type_t *type = core::find(&names, _name(context, binding)._value);
                    type_t own = _bound_type(checker, context, pattern, index);
                    alike = type != nullptr && (same(*type, own) || same(*type, TYPE_ERROR) || same(own, TYPE_ERROR));
                }
                if (!alike)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0712, _range(context, pattern));
                    diagnostics::label(checker->diagnostics, _range(context, first), core::text("the first alternative, whose names and types each other alternative binds"));
                    match->failed = true;
                    break;
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&names);
        }

        // `.circle` for a case with a payload: E0709, whose machine fix writes `_` for each of its `fields`.
        static void _no_bindings(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t pattern, uint32_t fields)
        {
            source::range_t range = _range(context, pattern);
            diagnostics::report(checker->diagnostics, code_t::e0709, range);
            core::string_builder_t *written_fields = _scratch(checker);
            bool written = true;
            for (uint32_t field = 0; field < fields && written; field++)
            {
                written = core::append(written_fields, core::text(field == 0 ? "(_" : ", _"));
            }
            if (!written || !core::append(written_fields, core::text(")")))
            {
                _refused(checker);
                return;
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `_` for each field"));
            diagnostics::edit(checker->diagnostics, {.start = range.end, .end = range.end}, core::view(written_fields));
            match->failed = true;
        }

        // The number of values a result's case carries: its success's, one or several, or `failed`'s one error.
        static uint32_t _result_fields(const type_table_t *types, type_t result, uint32_t which)
        {
            type_t success = result_success(types, result);
            return which == RESULT_OK && kind_of(types, success) == type_kind_t::results ? result_count(types, success) : 1;
        }

        // A case pattern on a result (08, 005/04 R3): `.ok` with a binding for each success value, `.failed` with one
        // for its error, its cases from the result's kind, as a result has no symbol; E0706 for any other name, E0709
        // and E0705 as for an enum's case. Its case is recorded at the pattern, a `uint32` constant, for its bindings
        // and the builder; false once it is reported.
        static bool _result_case(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t pattern, uint64_t *point)
        {
            core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, pattern).first_token + 1).payload};
            core::string_view_t text = core::text_of(checker->interner, name);
            uint32_t which = RESULT_OK;
            if (core::equal(text, core::text("failed")))
            {
                which = RESULT_FAILED;
            }
            else if (!core::equal(text, core::text("ok")))
            {
                _not_of_subject(checker, context, match, pattern);
                return false;
            }
            uint32_t fields = _result_fields(&checker->model->types, match->type, which);
            uint32_t written = syntax::child_count(context.tree, pattern);
            if (written == 0)
            {
                _no_bindings(checker, context, match, pattern, fields);
                return false;
            }
            if (written != fields)
            {
                diagnostics::report(checker->diagnostics, code_t::e0705, _range(context, pattern));
                match->failed = true;
                return false;
            }
            _record(context, pattern, match->type, _typed_value(checker, TYPE_UINT32, which));
            *point = which;
            return true;
        }

        type_t _result_field(_checker_t *checker, const _context_t &context, uint32_t pattern, uint32_t index)
        {
            const type_table_t *types = &checker->model->types;
            value_t which = core::at(&context.side->values, _place(context, pattern));
            type_t result = core::at(&context.side->types, _place(context, pattern));
            if (which._value == 0 || _kind(context, pattern) != syntax::node_kind_t::case_pattern || !is_result(types, result))
            {
                return TYPE_NONE;
            }
            uint32_t case_index = static_cast<uint32_t>(_constant(checker, which).bits);
            if (index >= _result_fields(types, result, case_index))
            {
                return TYPE_ERROR;
            }
            if (case_index == RESULT_FAILED)
            {
                return result_error(types, result);
            }
            type_t success = result_success(types, result);
            return kind_of(types, success) == type_kind_t::results ? result_at(types, success, index) : success;
        }

        void _match_pattern(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t arm, uint32_t pattern)
        {
            if (match->kind == _subject_kind_t::error)
            {
                return; // the subject's error is reported, and a pattern's constants are literals, naming nothing
            }
            if (_kind(context, pattern) == syntax::node_kind_t::alternatives)
            {
                // Each alternative a pattern of the arm's, its own cover, so W0701 and E0706 are each one's alone, and
                // the arm covers their union (005/04 R15).
                for (uint32_t index = 0; index < syntax::child_count(context.tree, pattern) && !checker->refused; index++)
                {
                    _match_pattern(checker, context, match, arm, syntax::child(context.tree, pattern, index));
                }
                _check_alternatives(checker, context, match, pattern);
                return;
            }
            _cover_t cover = {.low = match->lowest, .high = match->highest, .arm = arm, .pattern = pattern};
            switch (_kind(context, pattern))
            {
            case syntax::node_kind_t::blank:
                break;
            case syntax::node_kind_t::case_pattern:
            {
                if (match->kind == _subject_kind_t::result)
                {
                    uint64_t point = 0;
                    if (!_result_case(checker, context, match, pattern, &point))
                    {
                        return;
                    }
                    cover.low = point;
                    cover.high = point;
                    break;
                }
                if (match->kind != _subject_kind_t::enumeration)
                {
                    _not_of_subject(checker, context, match, pattern);
                    return;
                }
                // The case's name is the token after its `.`.
                core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, pattern).first_token + 1).payload};
                symbol_t found = _member(checker, match->enumeration, name);
                if (found._value == 0 || _row(checker, found).kind != symbol_kind_t::enum_case)
                {
                    _not_of_subject(checker, context, match, pattern);
                    return;
                }
                _record_symbol(context, pattern, found);
                // A binding for each of its payload's fields, `_` for one it does not read, and none for a case
                // without a payload (005/03 R5).
                const symbol_row_t &row = _row(checker, found);
                if (syntax::child_count(context.tree, pattern) == 0 && row.field_count > 0)
                {
                    _no_bindings(checker, context, match, pattern, row.field_count);
                    return;
                }
                if (syntax::child_count(context.tree, pattern) != row.field_count)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0705, _range(context, pattern));
                    _label_declared(checker, row, core::text("the case is declared here"));
                    match->failed = true;
                    return;
                }
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    match->failed = true;
                    return;
                }
                // A pattern names its case and not the enum, so a payload enum's case may be unasked for (AQ528).
                bool payloads = has_payloads(&checker->model->types, _row(checker, match->enumeration).type);
                _record(context, pattern, match->type, payloads ? _payload_case_value(checker, found) : row.value);
                cover.low = found._value - match->enumeration._value - 1;
                cover.high = cover.low;
                break;
            }
            case syntax::node_kind_t::range_pattern:
            {
                uint32_t low_node = syntax::child(context.tree, pattern, 0);
                uint32_t high_node = syntax::child(context.tree, pattern, 1);
                if (match->kind != _subject_kind_t::integer && match->kind != _subject_kind_t::parameter)
                {
                    _expression(checker, context, low_node, TYPE_NONE);
                    _expression(checker, context, high_node, TYPE_NONE);
                    _not_of_subject(checker, context, match, pattern);
                    return;
                }
                uint64_t low = 0;
                uint64_t high = 0;
                bool kept = _constant_point(checker, context, match, low_node, pattern, &low);
                kept = _constant_point(checker, context, match, high_node, pattern, &high) && kept;
                if (!kept)
                {
                    return;
                }
                bool inclusive = (_node(context, pattern).flags & syntax::NODE_INCLUSIVE) != 0;
                // `a ..< b` is `a ..= b - 1`, and empty when `b` is the space's lowest.
                bool empty = high < low || (!inclusive && (high == match->lowest || high - 1 < low));
                if (empty)
                {
                    _never_reached(checker, context, pattern, core::text("the range is empty"));
                    return;
                }
                cover.low = low;
                cover.high = inclusive ? high : high - 1;
                break;
            }
            default:
            {
                uint64_t point = 0;
                if (match->kind == _subject_kind_t::enumeration || match->kind == _subject_kind_t::result || match->kind == _subject_kind_t::other)
                {
                    _expression(checker, context, pattern, TYPE_NONE);
                    _not_of_subject(checker, context, match, pattern);
                    return;
                }
                if (!_constant_point(checker, context, match, pattern, pattern, &point))
                {
                    return;
                }
                cover.low = point;
                cover.high = point;
                break;
            }
            }
            if (!core::push(&match->covers, cover))
            {
                _refused(checker);
            }
        }

        // ---- the cover ----------------------------------------------------------------------------------------------

        static bool _before(const uint64_t &first, const uint64_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first < second;
        }

        // The segment `point` begins: its place among the sorted, distinct cuts.
        static uint32_t _segment(core::view_t<const uint64_t> cuts, uint64_t point)
        {
            uint32_t low = 0;
            uint32_t high = cuts.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (cuts.data[middle] < point)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return low;
        }

        // The first segment from `at` on that no arm has taken: the union-find's root, its path halved as it goes.
        static uint32_t _free_from(core::array_t<uint32_t> *next, uint32_t at)
        {
            while (core::at(next, at) != at)
            {
                core::at(next, at) = core::at(next, core::at(next, at));
                at = core::at(next, at);
            }
            return at;
        }

        // A point of an integer subject as the source writes it.
        static bool _append_point(core::string_builder_t *out, const _match_t *match, uint64_t point)
        {
            if (!match->signed_integer)
            {
                return core::append_unsigned(out, point);
            }
            return core::append_integer(out, static_cast<int64_t>(point ^ _SIGN));
        }

        // The values a run of the space holds, as E0704's note lists them: a case, a `bool`, a value or a range.
        static bool _append_run(_checker_t *checker, core::string_builder_t *out, const _match_t *match, uint64_t low, uint64_t high)
        {
            switch (match->kind)
            {
            case _subject_kind_t::enumeration:
            {
                bool written = true;
                for (uint64_t point = low; point <= high && written; point++)
                {
                    written = (point == low || core::append(out, core::text(", "))) && core::append(out, core::text("`.")) &&
                              core::append(out, core::text_of(checker->interner, _row(checker, {match->enumeration._value + 1 + static_cast<uint32_t>(point)}).name)) && core::append(out, core::text("`"));
                }
                return written;
            }
            case _subject_kind_t::result:
            {
                bool written = true;
                for (uint64_t point = low; point <= high && written; point++)
                {
                    written = (point == low || core::append(out, core::text(", "))) && core::append(out, point == RESULT_OK ? core::text("`.ok`") : core::text("`.failed`"));
                }
                return written;
            }
            case _subject_kind_t::boolean:
            {
                bool written = true;
                for (uint64_t point = low; point <= high && written; point++)
                {
                    written = (point == low || core::append(out, core::text(", "))) && core::append(out, point ? core::text("`true`") : core::text("`false`"));
                }
                return written;
            }
            case _subject_kind_t::integer:
                if (low == high)
                {
                    return core::append(out, core::text("`")) && _append_point(out, match, low) && core::append(out, core::text("`"));
                }
                return core::append(out, core::text("`")) && _append_point(out, match, low) && core::append(out, core::text(" ..= ")) && _append_point(out, match, high) && core::append(out, core::text("`"));
            case _subject_kind_t::parameter:
            {
                // The constants' runs as an integer's, then every other value, which no constant names (R19).
                uint64_t last = high < _PARAMETER_REST ? high : _PARAMETER_REST - 1;
                bool written = true;
                if (low < _PARAMETER_REST)
                {
                    written = core::append(out, core::text("`")) && core::append_unsigned(out, low) && (low == last || (core::append(out, core::text(" ..= ")) && core::append_unsigned(out, last))) && core::append(out, core::text("`"));
                }
                if (written && high == _PARAMETER_REST)
                {
                    written = (low == _PARAMETER_REST || core::append(out, core::text(", "))) && core::append(out, core::text("every other value of the type parameter"));
                }
                return written;
            }
            case _subject_kind_t::string:
                return core::append(out, core::text("every other string"));
            case _subject_kind_t::other:
            case _subject_kind_t::error:
                return core::append(out, core::text("every value but `_`'s"));
            }
            return true;
        }

        // The type's name as the match's file writes it, for E0704's `T{}`; `*written` false where the file can't.
        static bool _append_type(_checker_t *checker, const _context_t &context, type_t type, core::string_builder_t *out, bool *written)
        {
            const type_table_t *types = &checker->model->types;
            *written = _type_name_fits(checker, type);
            if (!*written)
            {
                return true; // cut, it would be no type (AQ562)
            }
            if (is_structure(types, type))
            {
                return _append_written(checker, context, {structure_symbol(types, type)}, out, written);
            }
            if (is_distinct(types, type))
            {
                return _append_written(checker, context, {distinct_symbol(types, type)}, out, written);
            }
            if (is_enumeration(types, type))
            {
                return _append_written(checker, context, {enumeration_symbol(types, type)}, out, written);
            }
            if (same(type, TYPE_UNTYPED_INTEGER) || same(type, TYPE_UNTYPED_FLOAT))
            {
                return core::append(out, same(type, TYPE_UNTYPED_INTEGER) ? core::text("int") : core::text("float"));
            }
            *written = !same(type, TYPE_ERROR) && !same(type, TYPE_NONE) && kind_of(types, type) != type_kind_t::signature && kind_of(types, type) != type_kind_t::results &&
                       !is_result(types, type); // a result's `T or E{}` is no expression (grammar.md)
            return !*written || append_type_name(out, types, type);
        }

        // The text before a node on its line, when it is all spaces and tabs: the indentation its arms share.
        static core::string_view_t _indentation(_checker_t *checker, const _context_t &context, uint32_t node, bool *alone)
        {
            source::range_t range = _range(context, node);
            uint32_t file = context.tree->file;
            core::view_t<const uint32_t> starts = source::line_starts(checker->registry, file);
            uint32_t line = source::line_of(checker->registry, range.start);
            core::string_view_t before = _text(checker, {.start = source::location(checker->registry, file, starts.data[line - 1]), .end = range.start});
            *alone = true;
            for (uint32_t index = 0; index < before.length; index++)
            {
                *alone = *alone && (before.data[index] == ' ' || before.data[index] == '\t');
            }
            return before;
        }

        // E0704 and its fix (07, 005/03 R4): the values no arm matches in a note, an enum's cases in order, a `bool`'s
        // value, or an integer's first three gaps then how many more; the fix adds an arm for each case or value
        // missing, one `_` arm for an integer or any other subject, each after the last arm on a line of its own, its
        // body the match's type's default as an expression (`T{}`), `{}` as a statement.
        static void _not_covered(_checker_t *checker, const _context_t &context, const _match_t *match, core::view_t<const uint64_t> gaps, type_t type, bool statement)
        {
            uint32_t first_token = _node(context, match->node).first_token;
            diagnostics::report(checker->diagnostics, code_t::e0704, _token_range(context, first_token));
            uint32_t runs = gaps.count / 2;
            bool listed_all = match->kind != _subject_kind_t::integer && match->kind != _subject_kind_t::parameter;
            uint32_t listed = listed_all ? runs : (runs < 3 ? runs : 3);
            core::string_builder_t *note = _scratch(checker);
            bool built = core::append(note, core::text("missing: "));
            for (uint32_t index = 0; index < listed && built; index++)
            {
                built = (index == 0 || core::append(note, core::text(", "))) && _append_run(checker, note, match, gaps.data[2 * index], gaps.data[2 * index + 1]);
            }
            if (built && listed < runs)
            {
                built = core::append(note, core::text(" and ")) && core::append_unsigned(note, runs - listed) && core::append(note, core::text(" more"));
            }
            if (!built)
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            // The fix, after the last arm.
            uint32_t count = syntax::child_count(context.tree, match->node);
            if (count < 2)
            {
                return;
            }
            uint32_t last = syntax::child(context.tree, match->node, count - 1);
            bool alone = false;
            core::string_view_t indentation = _indentation(checker, context, last, &alone);
            core::string_builder_t *body_text = _scratch(checker);
            bool written = true;
            if (statement)
            {
                built = core::append(body_text, core::text("{}"));
            }
            else
            {
                built = _append_type(checker, context, type, body_text, &written) && core::append(body_text, core::text("{}"));
            }
            if (!built)
            {
                _refused(checker);
                return;
            }
            if (!alone || !written)
            {
                return; // arms on one line, or a type the file can't name: no fix
            }
            core::array_t<char> body = {.allocator = checker->allocator};
            core::string_view_t made = core::view(body_text);
            if (!core::resize(&body, made.length))
            {
                _refused(checker);
                return;
            }
            for (uint32_t index = 0; index < made.length; index++)
            {
                body.data[index] = made.data[index];
            }
            core::string_view_t written_body = {.data = body.data, .length = body.count};
            core::string_builder_t *arms = _scratch(checker);
            built = true;
            for (uint32_t index = 0; index < runs && built; index++)
            {
                uint64_t low = gaps.data[2 * index];
                uint64_t high = gaps.data[2 * index + 1];
                if (match->kind == _subject_kind_t::integer || match->kind == _subject_kind_t::string || match->kind == _subject_kind_t::other || match->kind == _subject_kind_t::parameter)
                {
                    built = core::append(arms, core::text("\n")) && core::append(arms, indentation) && core::append(arms, core::text("_ => ")) && core::append(arms, written_body);
                    break;
                }
                for (uint64_t point = low; point <= high && built; point++)
                {
                    built = core::append(arms, core::text("\n")) && core::append(arms, indentation);
                    if (match->kind == _subject_kind_t::boolean)
                    {
                        built = built && core::append(arms, point ? core::text("true") : core::text("false"));
                    }
                    else if (match->kind == _subject_kind_t::result)
                    {
                        // A result's case names each of its values `_`.
                        built = built && core::append(arms, point == RESULT_OK ? core::text(".ok") : core::text(".failed"));
                        uint32_t fields = _result_fields(&checker->model->types, match->type, static_cast<uint32_t>(point));
                        for (uint32_t field = 0; field < fields && built; field++)
                        {
                            built = core::append(arms, core::text(field == 0 ? "(_" : ", _"));
                        }
                        built = built && core::append(arms, core::text(")"));
                    }
                    else
                    {
                        // A case with a payload names each field `_` (005/03 R4).
                        const symbol_row_t &missing = _row(checker, {match->enumeration._value + 1 + static_cast<uint32_t>(point)});
                        built = built && core::append(arms, core::text(".")) && core::append(arms, core::text_of(checker->interner, missing.name));
                        for (uint32_t field = 0; field < missing.field_count && built; field++)
                        {
                            built = core::append(arms, core::text(field == 0 ? "(_" : ", _"));
                        }
                        built = built && (missing.field_count == 0 || core::append(arms, core::text(")")));
                    }
                    built = built && core::append(arms, core::text(" => ")) && core::append(arms, written_body);
                }
            }
            core::destroy(&body);
            if (!built)
            {
                _refused(checker);
                return;
            }
            source::location_t end = _range(context, last).end;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("add an arm for each"));
            diagnostics::edit(checker->diagnostics, {.start = end, .end = end}, core::view(arms));
        }

        bool _match_close(_checker_t *checker, const _context_t &context, _match_t *match, type_t type, bool statement, bool exhaustive)
        {
            bool whole = !match->failed && !checker->refused;
            if (whole && !match->empty)
            {
                // The cuts: the space's lowest, each interval's low, and the point after each high below the highest.
                core::array_t<uint64_t> cuts = {.allocator = checker->allocator};
                bool kept = core::push(&cuts, match->lowest);
                for (uint32_t index = 0; index < match->covers.count && kept; index++)
                {
                    const _cover_t &cover = core::at(&match->covers, index);
                    kept = core::push(&cuts, cover.low) && (cover.high == match->highest || core::push(&cuts, cover.high + 1));
                }
                kept = kept && core::stable_sort(core::view_t<uint64_t>{.data = cuts.data, .count = cuts.count}, _before, nullptr, checker->allocator);
                uint32_t distinct = 0;
                for (uint32_t index = 0; index < cuts.count && kept; index++)
                {
                    if (index == 0 || cuts.data[index] != cuts.data[distinct - 1])
                    {
                        cuts.data[distinct++] = cuts.data[index];
                    }
                }
                cuts.count = kept ? distinct : cuts.count;
                core::array_t<uint32_t> next = {.allocator = checker->allocator};
                kept = kept && core::resize(&next, cuts.count + 1);
                for (uint32_t index = 0; index <= cuts.count && kept; index++)
                {
                    next.data[index] = index;
                }
                core::view_t<const uint64_t> sorted = {.data = cuts.data, .count = cuts.count};
                for (uint32_t index = 0; index < match->covers.count && kept; index++)
                {
                    const _cover_t &cover = core::at(&match->covers, index);
                    uint32_t first = _segment(sorted, cover.low);
                    uint32_t end = cover.high == match->highest ? cuts.count : _segment(sorted, cover.high + 1);
                    bool took = false;
                    for (uint32_t at = _free_from(&next, first); at < end; at = _free_from(&next, at))
                    {
                        core::at(&next, at) = at + 1;
                        took = true;
                    }
                    if (!took)
                    {
                        _never_reached(checker, context, cover.pattern, {});
                    }
                }
                // The segments no arm took, each a run of the space: two never touch, since every cut is an end of some
                // arm's cover, covered on one side of it.
                core::array_t<uint64_t> gaps = {.allocator = checker->allocator};
                for (uint32_t at = kept ? _free_from(&next, 0) : cuts.count; at < cuts.count && kept; at = _free_from(&next, at + 1))
                {
                    kept = core::push(&gaps, cuts.data[at]) && core::push(&gaps, at + 1 < cuts.count ? cuts.data[at + 1] - 1 : match->highest);
                }
                if (!kept)
                {
                    _refused(checker);
                }
                else if (gaps.count > 0 && exhaustive)
                {
                    _not_covered(checker, context, match, {.data = gaps.data, .count = gaps.count}, type, statement);
                    whole = false;
                }
                core::destroy(&cuts);
                core::destroy(&next);
                core::destroy(&gaps);
            }
            core::destroy(&match->covers);
            core::destroy(&match->strings);
            return whole;
        }

        // A constant subject's point, which an arm's cover holds when the arm takes it.
        static uint64_t _subject_point(_checker_t *checker, const _match_t *match)
        {
            uint64_t bits = _constant(checker, match->subject.value).bits;
            uint64_t point = 0;
            switch (match->kind)
            {
            case _subject_kind_t::enumeration:
            {
                // An enum with payloads' value is a record, its first member its tag, its case's position (005/03 R9).
                type_t enumeration = _row(checker, match->enumeration).type;
                if (has_payloads(&checker->model->types, enumeration))
                {
                    point = _constant(checker, core::at(&checker->model->members, static_cast<uint32_t>(bits))).bits;
                    break;
                }
                // The case whose value it is.
                uint32_t cases = _row(checker, match->enumeration).field_count;
                point = UINT64_MAX;
                for (uint32_t index = 0; index < cases; index++)
                {
                    const symbol_row_t &row = _row(checker, {match->enumeration._value + 1 + index});
                    if (row.value._value != 0 && _constant(checker, row.value).bits == bits)
                    {
                        point = index;
                        break;
                    }
                }
                break;
            }
            case _subject_kind_t::result:
                // A result's constant is a record, its first member its tag (R5).
                point = _constant(checker, core::at(&checker->model->members, static_cast<uint32_t>(bits))).bits;
                break;
            case _subject_kind_t::boolean:
                point = bits;
                break;
            case _subject_kind_t::integer:
                point = _point(match, bits);
                break;
            case _subject_kind_t::string:
            {
                // The constant of its bytes an arm names, or none of them: the rest of the space.
                point = match->strings.count;
                for (uint32_t index = 0; index < match->strings.count; index++)
                {
                    if (core::equal(string_constant(checker->model, match->strings.data[index]), string_constant(checker->model, match->subject.value)))
                    {
                        point = index;
                        break;
                    }
                }
                break;
            }
            case _subject_kind_t::other:
            case _subject_kind_t::parameter: // never constant in the generic (R3)
            case _subject_kind_t::error:
                break;
            }
            return point;
        }

        // The arm a constant subject takes, by its point: the first whose cover holds it; UINT32_MAX for none.
        static uint32_t _taken(_checker_t *checker, const _match_t *match)
        {
            if (match->subject.value._value == 0 || match->failed)
            {
                return UINT32_MAX;
            }
            uint64_t point = _subject_point(checker, match);
            for (uint32_t index = 0; index < match->covers.count; index++)
            {
                const _cover_t &cover = core::at(&match->covers, index);
                if (cover.low <= point && point <= cover.high)
                {
                    return cover.arm;
                }
            }
            return UINT32_MAX;
        }

        // ---- `match` as an expression -------------------------------------------------------------------------------

        // The expression arm `index` of a match gives.
        static uint32_t _arm_value(const _context_t &context, uint32_t node, uint32_t index)
        {
            return syntax::child(context.tree, syntax::child(context.tree, syntax::child(context.tree, node, index), 1), 0);
        }

        // Whether a match that takes arm `taken` of its `values` (UINT32_MAX for none) is that arm's constant: where
        // every arm is constant (18, AQ789), as a ternary by all its parts, so a divisor of 0 beside an arm that reads
        // a variable is met as it runs. A place that requires a constant has refused such an arm itself, and there an
        // arm that isn't taken has no value where it calls, or names its bindings.
        static bool _is_constant_match(const _context_t &context, const core::array_t<_operand_t> &values, uint32_t taken)
        {
            bool constant = taken != UINT32_MAX && values.data[taken].value._value != 0;
            for (uint32_t index = 1; index < values.count && constant && !context.requires_constant; index++)
            {
                constant = values.data[index].value._value != 0;
            }
            return constant;
        }

        // Every arm's value given the match's type, `type` (TYPE_NONE and TYPE_ERROR give none): false when one is in
        // error, E0708 at one of another type.
        static bool _arms_typed(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<_operand_t> *values, type_t type, _giving_t taken)
        {
            bool held = true;
            for (uint32_t index = 1; index < values->count && !same(type, TYPE_NONE) && !same(type, TYPE_ERROR); index++)
            {
                _operand_t *value = &core::at(values, index);
                if (same(value->type, TYPE_ERROR))
                {
                    continue;
                }
                uint32_t expression = _arm_value(context, node, index);
                if (taken == _giving_t::converted)
                {
                    *value = _typed_part(checker, context, expression, type, taken);
                    held = held && !same(value->type, TYPE_ERROR);
                    continue;
                }
                _adapted_t adapted = _adapt(checker, context, expression, _range(context, expression), value, type);
                if (adapted == _adapted_t::failed)
                {
                    held = false;
                }
                else if (adapted == _adapted_t::mismatch || !same(value->type, type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0708, _range(context, expression));
                    held = false;
                }
            }
            return held;
        }

        // A match as an expression (07, 005/03 R5): every arm an expression, all of one type as the ternary's arms are,
        // untyped constants adapting; E0708 for an arm of another type, with no value, or a statement or a block.
        // Constant when its subject is and the arm it takes is.
        _operand_t _match_expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            _match_t match = {};
            _match_open(checker, context, node, &match, _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE));
            core::array_t<_operand_t> values = {.allocator = checker->allocator};
            if (!core::resize(&values, count))
            {
                _refused(checker);
                core::destroy(&match.covers);
                core::destroy(&match.strings);
                return ERROR_OPERAND;
            }
            // Every arm's value is the error until it is checked, so one a refusal stopped before is never read.
            for (uint32_t index = 0; index < count; index++)
            {
                core::at(&values, index) = ERROR_OPERAND;
            }
            bool failed = false;
            type_t waiting = TYPE_NONE; // the arms' that wait for a type, together (AQ685)
            type_t type = TYPE_NONE;
            type_t optional = TYPE_NONE; // the first arm's type that is an optional, which the others take (005/04 R2)
            bool deferred = false;
            bool unknown = false; // an arm is in error, whose type might have been a `none`'s (AQ570)
            // In a constant expression (R23), the pattern a constant case's subject matches, met as each arm's covers
            // are made, so the bindings of the arm it takes name its parts; the point is fixed for a case's subject.
            bool watching = context.requires_constant && match.subject.value._value != 0 && (match.kind == _subject_kind_t::enumeration || match.kind == _subject_kind_t::result);
            uint64_t point = watching ? _subject_point(checker, &match) : 0;
            for (uint32_t index = 1; index < count && !checker->refused; index++)
            {
                uint32_t arm = syntax::child(context.tree, node, index);
                core::at(&values, index) = ERROR_OPERAND;
                if (_kind(context, arm) != syntax::node_kind_t::match_arm)
                {
                    // An arm the parser could not read, which it reported: what it covers is not known, so no E0704.
                    failed = true;
                    match.failed = true;
                    unknown = true;
                    continue;
                }
                uint32_t covers = match.covers.count;
                _match_pattern(checker, context, &match, index, syntax::child(context.tree, arm, 0));
                uint32_t taken = 0;
                for (uint32_t cover = covers; watching && cover < match.covers.count; cover++)
                {
                    const _cover_t &held = core::at(&match.covers, cover);
                    taken = taken == 0 && held.low <= point && point <= held.high ? held.pattern : taken;
                }
                watching = watching && taken == 0;
                uint32_t result = syntax::child(context.tree, arm, 1);
                if (_kind(context, result) != syntax::node_kind_t::expression_statement)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0708, _range(context, result));
                    failed = true;
                    unknown = true;
                    continue;
                }
                uint32_t expression = syntax::child(context.tree, result, 0);
                if (_defers_none(checker, context, expression, expected))
                {
                    deferred = true; // checked once the arms give it a type, with nothing of the arm's in it
                    core::at(&values, index) = {.type = TYPE_NONE, .value = {0}};
                    continue;
                }
                uint32_t mark = _open_arm(checker, context, arm, taken != 0 && !match.failed ? match.subject.value : value_t{0}, taken);
                _operand_t operand = _results_or_value(checker, context, expression, expected, true);
                _close_arm(checker, context, mark);
                if (_is_results(checker, operand.type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0708, _range(context, expression));
                    operand = ERROR_OPERAND;
                }
                // A function value is never chosen by an expression (U2, R20).
                PYCO_SCRIPT_UNUSED(_escapes(checker, context, expression, &operand, "chosen by an expression"));
                core::at(&values, index) = operand;
                if (same(operand.type, TYPE_ERROR))
                {
                    failed = true;
                    unknown = true;
                }
                else if (mentions_untyped(&checker->model->types, operand.type))
                {
                    _arm_waits(checker, operand.type, &waiting, &type);
                }
                else if (same(type, TYPE_NONE))
                {
                    type = operand.type;
                }
                optional = same(optional, TYPE_NONE) && is_optional(&checker->model->types, operand.type) ? operand.type : optional;
            }
            type = same(optional, TYPE_NONE) ? type : optional;
            // An interface expected reaches the arms (plans/006-abstraction 02 R19), as an `if` expression's do: each
            // converts to it, so arms of two satisfying types are one interface's, never E0708 (AQ426).
            if (is_interface(&checker->model->types, expected) && !failed)
            {
                type = expected;
            }
            type = deferred && same(type, TYPE_NONE) && _literal_waits(&checker->model->types, waiting) ? _default_type(checker, waiting) : type; // what a `none` beside it takes
            for (uint32_t index = 1; index < count && deferred; index++)
            {
                uint32_t arm = syntax::child(context.tree, node, index);
                if (_kind(context, arm) != syntax::node_kind_t::match_arm || _kind(context, syntax::child(context.tree, arm, 1)) != syntax::node_kind_t::expression_statement)
                {
                    continue;
                }
                uint32_t expression = syntax::child(context.tree, syntax::child(context.tree, arm, 1), 0);
                if (_defers_none(checker, context, expression, expected))
                {
                    core::at(&values, index) = _expression(checker, context, expression, same(type, TYPE_NONE) && unknown ? TYPE_ERROR : type);
                    failed = failed || same(core::at(&values, index).type, TYPE_ERROR);
                }
            }
            uint32_t taken = failed ? UINT32_MAX : _taken(checker, &match);
            bool constant = _is_constant_match(context, values, taken);
            if (same(type, TYPE_NONE) && !constant && !failed)
            {
                // Arms of untyped constants alone wait for a type (AQ685), and what a constant subject takes is kept
                // for then: a literal's arm is constant once it has its own.
                if (!core::insert(&checker->arms_taken, uint64_t{context.file} << 32 | node, taken))
                {
                    _refused(checker);
                }
            }
            else
            {
                failed = !_arms_typed(checker, context, node, &values, type, _giving_t::given) || failed;
            }
            type_t result_type = same(type, TYPE_NONE) ? waiting : type;
            bool whole = _match_close(checker, context, &match, failed ? TYPE_ERROR : _literal_waits(&checker->model->types, result_type) ? _default_type(checker, result_type) : result_type, false, true);
            constant = _is_constant_match(context, values, taken);
            _operand_t result = failed || !whole ? ERROR_OPERAND : _operand_t{.type = result_type, .value = constant ? core::at(&values, taken).value : value_t{0}};
            core::destroy(&values);
            return result;
        }

        _operand_t _typed_match(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken)
        {
            core::array_t<_operand_t> values = {.allocator = checker->allocator};
            uint32_t count = syntax::child_count(context.tree, node);
            bool kept = core::push(&values, ERROR_OPERAND); // the subject's, which is no arm
            for (uint32_t index = 1; index < count && kept; index++)
            {
                kept = core::push(&values, _recorded(context, _arm_value(context, node, index)));
            }
            if (!kept)
            {
                _refused(checker);
            }
            _operand_t result = ERROR_OPERAND;
            if (kept && _arms_typed(checker, context, node, &values, target, taken))
            {
                const uint32_t *arm = core::find(&checker->arms_taken, uint64_t{context.file} << 32 | node);
                result = {.type = target, .value = arm != nullptr && _is_constant_match(context, values, *arm) ? core::at(&values, *arm).value : value_t{0}};
            }
            core::destroy(&values);
            return result;
        }

        // ---- `is` ---------------------------------------------------------------------------------------------------

        // E0711 (07, 005/03 R7): an `is` whose pattern binds a name, anywhere but as the whole condition of an `if` or
        // a `while`, at its first name; its machine fix writes `_` for each name.
        static void _binds_nowhere(_checker_t *checker, const _context_t &context, uint32_t pattern)
        {
            if (_kind(context, pattern) == syntax::node_kind_t::alternatives)
            {
                // At the first alternative that binds a name, its fix each such alternative's (005/04 R15).
                for (uint32_t index = 0; index < syntax::child_count(context.tree, pattern); index++)
                {
                    if (_names_bound(context, syntax::child(context.tree, pattern, index)) > 0)
                    {
                        _binds_nowhere(checker, context, syntax::child(context.tree, pattern, index));
                        return;
                    }
                }
                return;
            }
            uint32_t count = _kind(context, pattern) == syntax::node_kind_t::case_pattern ? syntax::child_count(context.tree, pattern) : 0;
            bool named = false;
            for (uint32_t index = 0; index < count; index++)
            {
                named = named || _kind(context, syntax::child(context.tree, pattern, index)) == syntax::node_kind_t::name;
            }
            uint32_t first = 0;
            for (uint32_t index = 0; index < count && first == 0; index++)
            {
                uint32_t binding = syntax::child(context.tree, pattern, index);
                first = _kind(context, binding) == syntax::node_kind_t::name ? binding : 0;
            }
            if (!named)
            {
                return;
            }
            diagnostics::report(checker->diagnostics, code_t::e0711, _range(context, first));
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `_` for each name"));
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t binding = syntax::child(context.tree, pattern, index);
                if (_kind(context, binding) == syntax::node_kind_t::name)
                {
                    diagnostics::edit(checker->diagnostics, _range(context, binding), core::text("_"));
                }
            }
        }

        // `value is pattern` (07, 005/03 R7): a `bool` by one pattern, W0701 for one that always matches; constant when
        // the value is. Its names bind only when it is the whole condition of an `if` or a `while` (_pattern_block),
        // and are E0711 anywhere else.
        _operand_t _is_test(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _match_t match = {};
            _match_open(checker, context, node, &match, _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE));
            uint32_t pattern = syntax::child(context.tree, node, 1);
            if (checker->binding_test != node)
            {
                _binds_nowhere(checker, context, pattern);
            }
            _match_pattern(checker, context, &match, 0, pattern);
            bool failed = match.failed || checker->refused;
            bool always = false;
            for (uint32_t index = 0; index < match.covers.count && !failed; index++)
            {
                always = always || (core::at(&match.covers, index).low == match.lowest && core::at(&match.covers, index).high == match.highest);
            }
            if (always)
            {
                diagnostics::report(checker->diagnostics, code_t::w0701, _range(context, pattern));
                diagnostics::note(checker->diagnostics, core::text("the pattern matches every value, so `is` is always true"));
            }
            uint32_t taken = failed ? UINT32_MAX : _taken(checker, &match);
            bool constant = !failed && match.subject.value._value != 0;
            if (!failed && !always && _kind(context, pattern) == syntax::node_kind_t::alternatives)
            {
                // W0701 at an alternative an earlier one covers (005/04 R15); nothing need cover every value.
                PYCO_SCRIPT_UNUSED(_match_close(checker, context, &match, TYPE_BOOL, false, false));
            }
            core::destroy(&match.covers);
            core::destroy(&match.strings);
            if (failed)
            {
                return ERROR_OPERAND;
            }
            return {.type = TYPE_BOOL, .value = constant ? _typed_value(checker, TYPE_BOOL, taken != UINT32_MAX ? 1 : 0) : value_t{0}};
        }
    } // namespace semantic
} // namespace pyco_script
