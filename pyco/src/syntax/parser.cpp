// syntax/parser.cpp - the parser (syntax.h): one file's tokens into its syntax tree, by recursive descent over
// docs/language/grammar.md (plans/003 02). The tree is a flat array of nodes, and a chain is one node however long it
// is (R2). A syntax error is reported once, and its definition becomes an error node skipped to its end (R3); an idiom
// of another language is reported with its own code and read as what it meant, or as an error node when it means
// nothing in Pyco. The parts of a program nest at most NESTING_MAXIMUM_DEPTH levels, counted as grammar.md's
// "Nesting" counts them, at each part's first token (R11), so the parser's recursion is bounded (R4).
//
// This half of the stage (003-02-1) parses every type, every expression but the inline function and `match`, which
// hold blocks, and the definitions whose right side is a type or an expression. The statements, the other definitions,
// the line rules and the rest of recovery arrive with 003-02-2.

#include "syntax.h"

namespace pyco
{
    namespace syntax
    {
        using code_t = diagnostics::code_t;

        // ---- the parser's state -------------------------------------------------------------------------------------

        // An open chain of one tier's operators, while an operand's operators are climbed (_tiers).
        struct _open_chain_t
        {
            uint32_t tier;
            uint32_t mark; // where its operands wait in `pending`
            uint32_t first_token;
        };

        struct _parser_t
        {
            const source::registry_t *registry;
            diagnostics::list_t *diagnostics;
            tree_t *tree;
            const token_t *tokens;                    // the tree's, which don't change while it parses
            uint32_t last;                            // the `end` token, which nothing passes
            uint32_t at;                              // the current token
            uint32_t brackets;                        // brackets open in the current definition: line endings inside are whitespace (01 rule 1)
            uint32_t level;                           // the nesting level of the part being parsed (grammar.md "Nesting")
            bool skipping;                            // the definition holds an error: every parse returns at once, and it is skipped
            bool refused;                             // an allocator refused, and the tree is incomplete
            core::array_t<uint32_t> pending;          // the children of the lists being built, the innermost list's last
            core::array_t<_open_chain_t> open_chains; // the operand chains being climbed, the innermost's last
        };

        static void _refuse(_parser_t *parser)
        {
            parser->refused = true;
            parser->skipping = true;
        }

        // ---- tokens -------------------------------------------------------------------------------------------------

        static const token_t &_token(const _parser_t *parser)
        {
            return parser->tokens[parser->at];
        }

        static token_kind_t _kind(const _parser_t *parser)
        {
            return kind(parser->tokens[parser->at]);
        }

        // The kind `ahead` tokens past the current one, or `end`'s.
        static token_kind_t _kind_ahead(const _parser_t *parser, uint32_t ahead)
        {
            uint32_t index = parser->last - parser->at > ahead ? parser->at + ahead : parser->last;
            return kind(parser->tokens[index]);
        }

        static void _advance(_parser_t *parser)
        {
            if (parser->at < parser->last)
            {
                parser->at++;
            }
        }

        // The last token taken, which ends the node being built.
        static uint32_t _previous(const _parser_t *parser)
        {
            return parser->at > 0 ? parser->at - 1 : 0;
        }

        static source::range_t _span(const _parser_t *parser, uint32_t first_token, uint32_t last_token)
        {
            const token_t &last = parser->tokens[last_token];
            return {.start = parser->tokens[first_token].start, .end = {._value = last.start._value + last.length}};
        }

        static core::string_view_t _text(const _parser_t *parser, uint32_t token)
        {
            return source::text(parser->registry, range(parser->tokens[token]));
        }

        // Whether a line ending stands before the current token after a token that can end a line (01 rule 2), whatever
        // brackets are open: where a statement ends, and so where a skip stops.
        static bool _line_end_before(const _parser_t *parser)
        {
            if (parser->at == 0 || !(_token(parser).flags & TOKEN_LINE_BREAK_BEFORE))
            {
                return false;
            }
            return (token_flags(kind(parser->tokens[parser->at - 1])) & TOKEN_ENDS_LINE) != 0;
        }

        // Whether a line_end stands before the current token (01 rules 1 and 2): a line ending after a token that can
        // end a line, outside brackets. The end of the file ends every line.
        static bool _line_ends(const _parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::end)
            {
                return true;
            }
            return parser->brackets == 0 && _line_end_before(parser);
        }

        // Whether the current token is `kind` and continues what came before it on its statement's line.
        static bool _continues(const _parser_t *parser, token_kind_t kind)
        {
            return !parser->skipping && !_line_ends(parser) && _kind(parser) == kind;
        }

        // Whether the current token stands on the line of the token before it, where R8 reads `T {` and `[N]T`.
        static bool _same_line(const _parser_t *parser)
        {
            return _kind(parser) != token_kind_t::end && !(_token(parser).flags & TOKEN_LINE_BREAK_BEFORE);
        }

        // Whether a token can begin a type.
        static bool _begins_type(token_kind_t kind)
        {
            return kind == token_kind_t::identifier || kind == token_kind_t::left_bracket || kind == token_kind_t::question || kind == token_kind_t::question_question || kind == token_kind_t::keyword_function || kind == token_kind_t::keyword_async;
        }

        // ---- nodes --------------------------------------------------------------------------------------------------

        static uint32_t _node(_parser_t *parser, node_kind_t kind, uint32_t first_token, uint32_t last_token, uint32_t first, uint32_t second, uint8_t flags = 0)
        {
            node_t node = {._kind = static_cast<uint8_t>(kind), .flags = flags, ._reserved = 0, .first_token = first_token, .last_token = last_token, .first = first, .second = second};
            if (!core::push(&parser->tree->nodes, node))
            {
                _refuse(parser);
                return 0;
            }
            return parser->tree->nodes.count - 1;
        }

        // The current token, taken as a node of its own.
        static uint32_t _leaf(_parser_t *parser, node_kind_t kind)
        {
            uint32_t token = parser->at;
            _advance(parser);
            return _node(parser, kind, token, token, 0, 0);
        }

        static node_kind_t _kind_of(const _parser_t *parser, uint32_t node)
        {
            return kind(parser->tree->nodes.data[node]);
        }

        static uint32_t _first_token(const _parser_t *parser, uint32_t node)
        {
            return parser->tree->nodes.data[node].first_token;
        }

        static uint32_t _last_token(const _parser_t *parser, uint32_t node)
        {
            return parser->tree->nodes.data[node].last_token;
        }

        // A list's children wait in `pending` from `mark` until the list is made.
        static uint32_t _mark(const _parser_t *parser)
        {
            return parser->pending.count;
        }

        static void _pend(_parser_t *parser, uint32_t node)
        {
            if (!core::push(&parser->pending, node))
            {
                _refuse(parser);
            }
        }

        // Drops what waits from `mark` on: the list it was for failed.
        static uint32_t _drop(_parser_t *parser, uint32_t mark)
        {
            parser->pending.count = mark;
            return 0;
        }

        static uint32_t _list(_parser_t *parser, node_kind_t kind, uint32_t mark, uint32_t first_token, uint32_t last_token, uint8_t flags = 0)
        {
            core::array_t<uint32_t> *extra = &parser->tree->extra;
            uint32_t start = extra->count;
            uint32_t count = parser->pending.count - mark;
            for (uint32_t index = 0; index < count && !parser->refused; index++)
            {
                if (!core::push(extra, parser->pending.data[mark + index]))
                {
                    _refuse(parser);
                }
            }
            _drop(parser, mark);
            if (parser->refused)
            {
                return 0;
            }
            return _node(parser, kind, first_token, last_token, start, count, flags);
        }

        // The postfix chain waiting from `mark`: its operand alone when no suffix followed it.
        static uint32_t _chain(_parser_t *parser, uint32_t mark, uint32_t first_token)
        {
            if (parser->pending.count - mark == 1)
            {
                uint32_t operand = parser->pending.data[mark];
                _drop(parser, mark);
                return operand;
            }
            return _list(parser, node_kind_t::postfix, mark, first_token, _previous(parser));
        }

        // ---- errors -------------------------------------------------------------------------------------------------

        // Text that fits no rule (E0121) at `token`: what was expected, and what was found. Only a definition's first
        // is reported: the definition is then skipped to its end and becomes an error node (R3).
        PYCO_NOINLINE static uint32_t _expected_at(_parser_t *parser, uint32_t token, core::string_view_t expected)
        {
            if (!parser->skipping)
            {
                const token_t &found = parser->tokens[token];
                diagnostics::report(parser->diagnostics, code_t::e0121, range(found), expected, token_spelling(kind(found)));
                parser->skipping = true;
            }
            return 0;
        }

        static uint32_t _expected(_parser_t *parser, core::string_view_t expected)
        {
            return _expected_at(parser, parser->at, expected);
        }

        static bool _expect(_parser_t *parser, token_kind_t kind)
        {
            if (!parser->skipping && _kind(parser) == kind)
            {
                _advance(parser);
                return true;
            }
            _expected(parser, token_spelling(kind));
            return false;
        }

        // A reserved word where a name goes (E0119): its definition is skipped as an error, like E0121's.
        PYCO_NOINLINE static uint32_t _reserved(_parser_t *parser)
        {
            if (!parser->skipping)
            {
                diagnostics::report(parser->diagnostics, code_t::e0119, range(_token(parser)), _text(parser, parser->at));
                parser->skipping = true;
            }
            return 0;
        }

        // ---- nesting ------------------------------------------------------------------------------------------------

        // A part one level below the construct being parsed (grammar.md "Nesting", R11): what a bracket holds, what a
        // prefix opens, the parts of a keyword's construct and of a type. At a 257th level it is E9907, at the part's
        // first token, and the definition is skipped. Every recursion of the parser passes here, or descends through
        // 03's tiers of operators, which are finite, so this bounds the parser's stack (R4).
        static bool _enter(_parser_t *parser)
        {
            if (parser->skipping)
            {
                return false;
            }
            if (parser->level == NESTING_MAXIMUM_DEPTH)
            {
                diagnostics::report(parser->diagnostics, code_t::e9907, range(_token(parser)));
                parser->skipping = true;
                return false;
            }
            parser->level++;
            return true;
        }

        static void _leave(_parser_t *parser)
        {
            parser->level--;
        }

        static uint32_t _expression(_parser_t *parser);
        static uint32_t _type(_parser_t *parser);

        static uint32_t _part_expression(_parser_t *parser)
        {
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t node = _expression(parser);
            _leave(parser);
            return node;
        }

        static uint32_t _part_type(_parser_t *parser)
        {
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t node = _type(parser);
            _leave(parser);
            return node;
        }

        // ---- the shapes of nodes ------------------------------------------------------------------------------------

        // Whether a node holds an operator of 03's order, so that `!` before it needs parentheses (E0313's fix).
        static bool _holds_operator(node_kind_t kind)
        {
            switch (kind)
            {
            case node_kind_t::sum:
            case node_kind_t::product:
            case node_kind_t::shift:
            case node_kind_t::bit_and:
            case node_kind_t::bit_or:
            case node_kind_t::bit_xor:
            case node_kind_t::logic_and:
            case node_kind_t::logic_or:
            case node_kind_t::fallback:
            case node_kind_t::comparison:
            case node_kind_t::ternary:
            case node_kind_t::error:
                return true;
            default:
                return false;
            }
        }

        // Whether a node could be a type (grammar.md `type`): a name, maybe through a module's name, maybe with type
        // arguments that could be types, or a type form. What only a type may be is checked by it: the items of a
        // bracket that holds several, and what a literal's `{` follows. Its recursion follows brackets, which nest.
        static bool _type_shaped(const _parser_t *parser, uint32_t node)
        {
            const tree_t *tree = parser->tree;
            switch (_kind_of(parser, node))
            {
            case node_kind_t::name:
            case node_kind_t::array_type:
            case node_kind_t::fixed_array_type:
            case node_kind_t::map_type:
            case node_kind_t::optional_type:
            case node_kind_t::function_type:
            case node_kind_t::task_type:
                return true;
            case node_kind_t::postfix:
            {
                uint32_t count = child_count(tree, node);
                if (count > 3 || _kind_of(parser, child(tree, node, 0)) != node_kind_t::name)
                {
                    return false;
                }
                uint32_t index = 1;
                uint32_t suffix = child(tree, node, index);
                if (_kind_of(parser, suffix) == node_kind_t::selector)
                {
                    if (kind(parser->tokens[_first_token(parser, suffix)]) != token_kind_t::dot)
                    {
                        return false;
                    }
                    index++;
                    if (index == count)
                    {
                        return true;
                    }
                    suffix = child(tree, node, index);
                }
                if (index + 1 != count || _kind_of(parser, suffix) != node_kind_t::bracket)
                {
                    return false;
                }
                for (uint32_t item = 0; item < child_count(tree, suffix); item++)
                {
                    if (!_type_shaped(parser, child(tree, suffix, item)))
                    {
                        return false;
                    }
                }
                return true;
            }
            default:
                return false;
            }
        }

        // ---- fixes that write parentheses (E0312, E0313) ------------------------------------------------------------

        struct _insertion_t
        {
            uint32_t at;    // a location's value
            char character; // `(` or `)`
        };

        static bool _insertion_before(const _insertion_t &first, const _insertion_t &second, void *)
        {
            return first.at < second.at;
        }

        static void _parenthesize(_parser_t *parser, core::array_t<_insertion_t> *insertions, uint32_t node)
        {
            source::range_t spanned = range(parser->tree, node);
            if (!core::push(insertions, {.at = spanned.start._value, .character = '('}) || !core::push(insertions, {.at = spanned.end._value, .character = ')'}))
            {
                _refuse(parser);
            }
        }

        // The insertions as the last fix's edits: in location order, those at one location in one edit, since a fix's
        // edits never overlap.
        static void _insertion_edits(_parser_t *parser, core::array_t<_insertion_t> *insertions)
        {
            core::array_t<char> text = {.allocator = parser->tree->allocator};
            if (parser->refused || !core::stable_sort(core::view(insertions), _insertion_before, nullptr, parser->tree->allocator))
            {
                _refuse(parser);
                return;
            }
            for (uint32_t index = 0; index < insertions->count && !parser->refused;)
            {
                uint32_t at = insertions->data[index].at;
                core::clear(&text);
                while (index < insertions->count && insertions->data[index].at == at)
                {
                    if (!core::push(&text, insertions->data[index].character))
                    {
                        _refuse(parser);
                    }
                    index++;
                }
                source::range_t place = {.start = {._value = at}, .end = {._value = at}};
                diagnostics::edit(parser->diagnostics, place, {.data = text.data, .length = text.count});
            }
            core::destroy(&text);
        }

        static bool _is_operand_group(node_kind_t kind)
        {
            return kind == node_kind_t::sum || kind == node_kind_t::product || kind == node_kind_t::shift || kind == node_kind_t::bit_and || kind == node_kind_t::bit_xor || kind == node_kind_t::bit_or;
        }

        // Where an operand mixes what 03 does not relate (E0312): a shift or a bitwise operator over another operator
        // of the group, or shifts in a row. The earliest operator that may not follow is the later of each pair's
        // two; the parentheses are C's reading, which the tree already is. The recursion follows the group's tiers.
        static void _mixes(_parser_t *parser, uint32_t node, uint32_t *first_mix, core::array_t<_insertion_t> *parentheses)
        {
            const tree_t *tree = parser->tree;
            node_kind_t made = _kind_of(parser, node);
            if (!_is_operand_group(made))
            {
                return;
            }
            bool unary_operands = made != node_kind_t::sum && made != node_kind_t::product;
            uint32_t count = child_count(tree, node);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t operand = child(tree, node, index);
                if (unary_operands && _is_operand_group(_kind_of(parser, operand)))
                {
                    uint32_t at = index == 0 ? _last_token(parser, operand) + 1 : _first_token(parser, child(tree, operand, 1)) - 1;
                    *first_mix = at < *first_mix ? at : *first_mix;
                    _parenthesize(parser, parentheses, operand);
                }
                _mixes(parser, operand, first_mix, parentheses);
            }
            if (made == node_kind_t::shift && count > 2)
            {
                uint32_t at = _first_token(parser, child(tree, node, 2)) - 1;
                *first_mix = at < *first_mix ? at : *first_mix;
                source::location_t start = range(tree, child(tree, node, 0)).start;
                for (uint32_t index = 1; index + 1 < count && !parser->refused; index++)
                {
                    if (!core::push(parentheses, {.at = start._value, .character = '('}) || !core::push(parentheses, {.at = range(tree, child(tree, node, index)).end._value, .character = ')'}))
                    {
                        _refuse(parser);
                    }
                }
            }
        }

        // ---- the ternary --------------------------------------------------------------------------------------------

        // A ternary that ends without `else` (E0417), from `first_token` to here: an error node.
        PYCO_NOINLINE static uint32_t _without_else(_parser_t *parser, uint32_t first_token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0417, _span(parser, first_token, _previous(parser)));
            return _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
        }

        // Whether a ternary ends at the current token: a line_end, the end of an interpolation, or, inside brackets, a
        // closer or a `,`. There one without `else` is E0417; anything else after its arm is one E0121 expecting
        // `else`, so a missing `else` is never two errors.
        static bool _ternary_ends(const _parser_t *parser)
        {
            if (_line_ends(parser))
            {
                return true;
            }
            switch (_kind(parser))
            {
            case token_kind_t::format_specifier:
            case token_kind_t::string_middle:
            case token_kind_t::string_tail:
                return true;
            case token_kind_t::right_parenthesis:
            case token_kind_t::right_bracket:
            case token_kind_t::right_brace:
            case token_kind_t::comma:
                return parser->brackets > 0;
            default:
                return false;
            }
        }

        // `if c then a else b`, each `else if` one more condition and arm of the same node (R2), every part one level
        // below it (R11). Without `else` where it ends it is E0417, and an error node.
        static uint32_t _ternary(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            while (true)
            {
                _advance(parser); // `if`
                _pend(parser, _part_expression(parser));
                if (!_expect(parser, token_kind_t::keyword_then))
                {
                    return _drop(parser, mark);
                }
                _pend(parser, _part_expression(parser));
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                if (!_continues(parser, token_kind_t::keyword_else))
                {
                    _drop(parser, mark);
                    if (!_ternary_ends(parser))
                    {
                        return _expected(parser, token_spelling(token_kind_t::keyword_else));
                    }
                    return _without_else(parser, first_token);
                }
                _advance(parser); // `else`
                if (_kind(parser) != token_kind_t::keyword_if)
                {
                    break;
                }
            }
            _pend(parser, _part_expression(parser));
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::ternary, mark, first_token, _previous(parser));
        }

        // ---- logic --------------------------------------------------------------------------------------------------

        static uint32_t _comparison(_parser_t *parser);

        // `and`, `or` or `not` as an operator (E0313), with the plain replacement as its fix. This and the other reports
        // of a diagnostic are kept out of line, so their locals take no room in the descent's frames (R4).
        PYCO_NOINLINE static void _word(_parser_t *parser, uint32_t token, core::string_view_t replacement)
        {
            diagnostics::report(parser->diagnostics, code_t::e0313, range(parser->tokens[token]), _text(parser, token));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write the operator"));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[token]), replacement);
        }

        // `not` before `operand` (E0313): its fix writes `!`, around the operand when that holds an operator.
        PYCO_NOINLINE static void _not_word(_parser_t *parser, uint32_t token, uint32_t operand, bool parenthesized)
        {
            source::range_t spanned = range(parser->tree, operand);
            diagnostics::report(parser->diagnostics, code_t::e0313, range(parser->tokens[token]), _text(parser, token));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write the operator"));
            diagnostics::edit(parser->diagnostics, {.start = parser->tokens[token].start, .end = spanned.start}, core::text(parenthesized ? "!(" : "!"));
            if (parenthesized)
            {
                diagnostics::edit(parser->diagnostics, {.start = spanned.end, .end = spanned.end}, core::text(")"));
            }
        }

        // An operand of `&&` and `||`: a comparison, or `not` and one. E0313 reads `not` as `!` over everything up to the
        // next `and` or `or`, as the languages with the word do, and its fix writes the parentheses that needs (R14).
        static uint32_t _logic_operand(_parser_t *parser)
        {
            if (_kind(parser) != token_kind_t::keyword_not)
            {
                return _comparison(parser);
            }
            uint32_t first_token = parser->at;
            _advance(parser);
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t operand = _logic_operand(parser);
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            _not_word(parser, first_token, operand, _holds_operator(_kind_of(parser, operand)));
            return _node(parser, node_kind_t::unary, first_token, _last_token(parser, operand), operand, 0);
        }

        static bool _logic_follows(const _parser_t *parser)
        {
            if (parser->skipping || _line_ends(parser))
            {
                return false;
            }
            token_kind_t current = _kind(parser);
            return current == token_kind_t::and_and || current == token_kind_t::bar_bar || current == token_kind_t::keyword_and || current == token_kind_t::keyword_or;
        }

        // Two or more operands of one `&&` group, waiting from `mark`, become one `and` node in their place.
        static void _close_group(_parser_t *parser, uint32_t mark)
        {
            uint32_t count = parser->pending.count - mark;
            if (count < 2 || parser->skipping)
            {
                return;
            }
            uint32_t first_token = _first_token(parser, parser->pending.data[mark]);
            uint32_t last_token = _last_token(parser, parser->pending.data[mark + count - 1]);
            _pend(parser, _list(parser, node_kind_t::logic_and, mark, first_token, last_token));
        }

        static void _meeting(_parser_t *parser, uint32_t chain, uint32_t meeting);

        // A chain of `&&`, or of `||`, of comparisons. Mixing the two needs parentheses: the tree reads `&&` within
        // `||`, as C and the languages with `and` and `or` both do, and the operator where they first meet reports it
        // with the parentheses as its fix: E0313 when it is a word, E0312 when it is a symbol. Every other word is an
        // E0313 of its own, with the plain replacement.
        static uint32_t _logic(_parser_t *parser)
        {
            uint32_t first = _logic_operand(parser);
            if (!_logic_follows(parser))
            {
                return first;
            }
            uint32_t first_token = _first_token(parser, first);
            uint32_t mark = _mark(parser);
            uint32_t group_mark = mark;
            _pend(parser, first);
            uint32_t meeting = UINT32_MAX; // the operator where `&&` and `||` first meet
            bool seen_and = false;
            bool seen_or = false;
            while (_logic_follows(parser))
            {
                uint32_t operator_token = parser->at;
                token_kind_t current = _kind(parser);
                bool is_and = current == token_kind_t::and_and || current == token_kind_t::keyword_and;
                if (meeting == UINT32_MAX && ((is_and && seen_or) || (!is_and && seen_and)))
                {
                    meeting = operator_token;
                }
                if ((current == token_kind_t::keyword_and || current == token_kind_t::keyword_or) && meeting != operator_token)
                {
                    _word(parser, operator_token, core::text(is_and ? "&&" : "||"));
                }
                seen_and = seen_and || is_and;
                seen_or = seen_or || !is_and;
                if (!is_and)
                {
                    _close_group(parser, group_mark);
                    group_mark = _mark(parser);
                }
                _advance(parser);
                _pend(parser, _logic_operand(parser));
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
            }
            _close_group(parser, group_mark);
            uint32_t chain = 0;
            if (seen_or)
            {
                chain = _list(parser, node_kind_t::logic_or, mark, first_token, _previous(parser));
            }
            else
            {
                chain = parser->pending.data[mark];
                _drop(parser, mark);
            }
            if (meeting != UINT32_MAX && !parser->skipping)
            {
                _meeting(parser, chain, meeting);
            }
            return chain;
        }

        // Where `&&` and `||` first meet in `chain`: E0313 when the operator there is a word, E0312 when it is a symbol,
        // with the parentheses around each `&&` group as its fix.
        PYCO_NOINLINE static void _meeting(_parser_t *parser, uint32_t chain, uint32_t meeting)
        {
            core::array_t<_insertion_t> parentheses = {.allocator = parser->tree->allocator};
            for (uint32_t index = 0; index < child_count(parser->tree, chain); index++)
            {
                uint32_t operand = child(parser->tree, chain, index);
                if (_kind_of(parser, operand) == node_kind_t::logic_and)
                {
                    _parenthesize(parser, &parentheses, operand);
                }
            }
            token_kind_t met = kind(parser->tokens[meeting]);
            if (met == token_kind_t::keyword_and || met == token_kind_t::keyword_or)
            {
                // An insertion where the word begins goes into its replacement, since two edits never share a
                // place: `(a)or(b) and c`.
                char replacement[8] = {};
                uint32_t length = 0;
                uint32_t word_start = parser->tokens[meeting].start._value;
                for (uint32_t index = 0; index < parentheses.count;)
                {
                    if (parentheses.data[index].at == word_start && length + 2 < sizeof(replacement))
                    {
                        replacement[length++] = parentheses.data[index].character;
                        core::remove(&parentheses, index);
                        continue;
                    }
                    index++;
                }
                replacement[length++] = met == token_kind_t::keyword_and ? '&' : '|';
                replacement[length++] = met == token_kind_t::keyword_and ? '&' : '|';
                _word(parser, meeting, {.data = replacement, .length = length});
            }
            else
            {
                diagnostics::report(parser->diagnostics, code_t::e0312, range(parser->tokens[meeting]));
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("add the parentheses C would read"));
            }
            _insertion_edits(parser, &parentheses);
            core::destroy(&parentheses);
        }

        // ---- comparisons and the fallback ---------------------------------------------------------------------------

        static uint32_t _fallback(_parser_t *parser);

        static bool _comparison_follows(const _parser_t *parser)
        {
            if (parser->skipping || _line_ends(parser))
            {
                return false;
            }
            switch (_kind(parser))
            {
            case token_kind_t::equal_equal:
            case token_kind_t::bang_equal:
            case token_kind_t::less:
            case token_kind_t::less_equal:
            case token_kind_t::greater:
            case token_kind_t::greater_equal:
                return true;
            default:
                return false;
            }
        }

        // Whether a node holds a call, `await` or `async`, which E0311's fix would run twice (R14). The walk keeps its
        // own stack, so a deep operand costs no recursion.
        static bool _holds_call(_parser_t *parser, uint32_t node)
        {
            core::array_t<uint32_t> waiting = {.allocator = parser->tree->allocator};
            bool holds = !core::push(&waiting, node);
            while (!holds && waiting.count)
            {
                uint32_t next = waiting.data[--waiting.count];
                node_kind_t made = _kind_of(parser, next);
                holds = made == node_kind_t::arguments || made == node_kind_t::await || made == node_kind_t::start;
                for (uint32_t index = 0; index < child_count(parser->tree, next) && !holds; index++)
                {
                    holds = !core::push(&waiting, child(parser->tree, next, index));
                }
            }
            core::destroy(&waiting);
            return holds;
        }

        // Comparisons in a row (E0311), waiting from `mark`: reported at the second operator, with a fix that joins them
        // with `&&` (machine unless a middle operand would then run twice), and read as an error node, since the fix's
        // tree would hold its middle operands twice.
        PYCO_NOINLINE static uint32_t _chained_comparison(_parser_t *parser, uint32_t mark)
        {
            uint32_t count = parser->pending.count - mark;
            const uint32_t *operands = parser->pending.data + mark;
            uint32_t first_token = _first_token(parser, operands[0]);
            uint32_t last_token = _last_token(parser, operands[count - 1]);
            bool calls = false;
            core::string_builder_t joined = {.bytes = {.allocator = parser->tree->allocator}};
            bool built = true;
            for (uint32_t index = 0; index + 1 < count; index++)
            {
                if (index > 0)
                {
                    calls = calls || _holds_call(parser, operands[index]);
                    built = built && core::append(&joined, core::text(" && "));
                }
                uint32_t operator_token = _last_token(parser, operands[index]) + 1;
                built = built && core::append(&joined, source::text(parser->registry, range(parser->tree, operands[index])));
                built = built && core::append_byte(&joined, ' ') && core::append(&joined, _text(parser, operator_token)) && core::append_byte(&joined, ' ');
                built = built && core::append(&joined, source::text(parser->registry, range(parser->tree, operands[index + 1])));
            }
            uint32_t second_operator = _last_token(parser, operands[1]) + 1;
            _drop(parser, mark);
            diagnostics::report(parser->diagnostics, code_t::e0311, range(parser->tokens[second_operator]));
            if (built)
            {
                diagnostics::fix(parser->diagnostics, calls ? diagnostics::applicability_t::manual : diagnostics::applicability_t::machine, core::text("join the comparisons with `&&`"));
                diagnostics::edit(parser->diagnostics, _span(parser, first_token, last_token), core::view(&joined));
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&joined);
            return _node(parser, node_kind_t::error, first_token, last_token, 0, 0);
        }

        // One comparison of two operands: they don't chain (E0311).
        static uint32_t _comparison(_parser_t *parser)
        {
            uint32_t left = _fallback(parser);
            if (!_comparison_follows(parser))
            {
                return left;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, left);
            while (_comparison_follows(parser))
            {
                _advance(parser);
                _pend(parser, _fallback(parser));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            if (parser->pending.count - mark > 2)
            {
                return _chained_comparison(parser, mark);
            }
            uint32_t right = parser->pending.data[mark + 1];
            _drop(parser, mark);
            return _node(parser, node_kind_t::comparison, _first_token(parser, left), _last_token(parser, right), left, right);
        }

        static uint32_t _operand(_parser_t *parser);

        // `a ?? b ?? c`, one chain, which groups to the right.
        static uint32_t _fallback(_parser_t *parser)
        {
            uint32_t first = _operand(parser);
            if (!_continues(parser, token_kind_t::question_question))
            {
                return first;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, first);
            while (_continues(parser, token_kind_t::question_question))
            {
                _advance(parser);
                _pend(parser, _operand(parser));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::fallback, mark, _first_token(parser, first), _previous(parser));
        }

        // ---- an operand's operators ---------------------------------------------------------------------------------

        // The tier of an operand's operator, as tightly as C binds it (03's arithmetic, bitwise operators and shifts),
        // or 0 for any other token. Pyco relates arithmetic's two tiers and nothing else, so a mix is E0312, and the
        // tree reads it as C does, which is what its fix writes. `**` reads as multiplication's tier, for its E0314.
        static uint32_t _tier(token_kind_t kind)
        {
            switch (kind)
            {
            case token_kind_t::star:
            case token_kind_t::slash:
            case token_kind_t::percent:
            case token_kind_t::star_star:
                return 6;
            case token_kind_t::plus:
            case token_kind_t::minus:
                return 5;
            case token_kind_t::shift_left:
            case token_kind_t::shift_right:
                return 4;
            case token_kind_t::ampersand:
                return 3;
            case token_kind_t::caret:
                return 2;
            case token_kind_t::bar:
                return 1;
            default:
                return 0;
            }
        }

        static node_kind_t _tier_kind(uint32_t tier)
        {
            switch (tier)
            {
            case 6:
                return node_kind_t::product;
            case 5:
                return node_kind_t::sum;
            case 4:
                return node_kind_t::shift;
            case 3:
                return node_kind_t::bit_and;
            case 2:
                return node_kind_t::bit_xor;
            default:
                return node_kind_t::bit_or;
            }
        }

        static uint32_t _unary(_parser_t *parser);

        // Closes the open chains from `base` on that are tighter than `tier`: each takes the operand as its last, and
        // becomes the operand.
        static uint32_t _close_chains(_parser_t *parser, uint32_t base, uint32_t tier, uint32_t operand)
        {
            core::array_t<_open_chain_t> *open = &parser->open_chains;
            while (open->count > base && open->data[open->count - 1].tier > tier && !parser->skipping)
            {
                _open_chain_t chain = open->data[--open->count];
                _pend(parser, operand);
                operand = _list(parser, _tier_kind(chain.tier), chain.mark, chain.first_token, _previous(parser));
            }
            return operand;
        }

        // An operand's operators, by precedence climbing without recursion: each run of one tier's operators is one
        // chain, whose operands are the tighter tiers, and the chains still open, at most one a tier, wait in the
        // parser's `open_chains` from `base` on. So an operand takes one small frame however many tiers it mixes,
        // which keeps the parser's stack per level small (R4). `power` is the first `**`'s token, for its E0314.
        static uint32_t _tiers(_parser_t *parser, uint32_t *power)
        {
            uint32_t base = parser->open_chains.count;
            uint32_t operand = _unary(parser);
            while (!parser->skipping)
            {
                uint32_t tier = _line_ends(parser) ? 0 : _tier(_kind(parser));
                operand = _close_chains(parser, base, tier, operand);
                if (tier == 0 || parser->skipping)
                {
                    break;
                }
                core::array_t<_open_chain_t> *open = &parser->open_chains;
                if (open->count == base || open->data[open->count - 1].tier != tier)
                {
                    if (!core::push(open, {.tier = tier, .mark = _mark(parser), .first_token = _first_token(parser, operand)}))
                    {
                        _refuse(parser);
                        break;
                    }
                }
                _pend(parser, operand);
                if (_kind(parser) == token_kind_t::star_star && *power == UINT32_MAX)
                {
                    *power = parser->at;
                }
                _advance(parser);
                operand = _unary(parser);
            }
            if (parser->skipping)
            {
                uint32_t mark = parser->open_chains.count > base ? parser->open_chains.data[base].mark : _mark(parser);
                parser->open_chains.count = base;
                return _drop(parser, mark);
            }
            return operand;
        }

        // E0312 for an operand that mixes what 03 does not relate, at the earliest operator that may not follow,
        // with the parentheses C reads there. Cold, so its locals stay out of the descent's frames.
        PYCO_NOINLINE static void _check_mix(_parser_t *parser, uint32_t node)
        {
            uint32_t first_mix = UINT32_MAX;
            core::array_t<_insertion_t> parentheses = {.allocator = parser->tree->allocator};
            _mixes(parser, node, &first_mix, &parentheses);
            if (first_mix != UINT32_MAX && !parser->refused)
            {
                diagnostics::report(parser->diagnostics, code_t::e0312, range(parser->tokens[first_mix]));
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("add the parentheses C would read"));
                _insertion_edits(parser, &parentheses);
            }
            core::destroy(&parentheses);
        }

        PYCO_NOINLINE static uint32_t _power(_parser_t *parser, uint32_t node, uint32_t power)
        {
            diagnostics::report(parser->diagnostics, code_t::e0314, range(parser->tokens[power]));
            diagnostics::note(parser->diagnostics, core::text("Pyco has no power operator: `math.pow(x, y)` raises a float to a power."));
            return _node(parser, node_kind_t::error, _first_token(parser, node), _last_token(parser, node), 0, 0);
        }

        // An operand of the fallback and the comparisons: arithmetic, a bitwise chain or one shift. A mix 03 does not
        // relate is E0312, and `**` is E0314 and an error node.
        static uint32_t _operand(_parser_t *parser)
        {
            uint32_t power = UINT32_MAX;
            uint32_t node = _tiers(parser, &power);
            if (parser->skipping)
            {
                return 0;
            }
            if (power != UINT32_MAX)
            {
                return _power(parser, node, power);
            }
            if (_is_operand_group(_kind_of(parser, node)))
            {
                _check_mix(parser, node);
            }
            return node;
        }

        // ---- unary operators ----------------------------------------------------------------------------------------

        static uint32_t _postfix(_parser_t *parser);

        // `-`, `!`, `~` and `await` before an operand, which is one level below (R11). `not` here, where no `and` or
        // `or` can follow it inside its operand, is E0313 read as `!`.
        static uint32_t _unary(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            token_kind_t current = _kind(parser);
            node_kind_t made = node_kind_t::unary;
            if (current == token_kind_t::keyword_await)
            {
                made = node_kind_t::await;
            }
            else if (current != token_kind_t::minus && current != token_kind_t::bang && current != token_kind_t::tilde && current != token_kind_t::keyword_not)
            {
                return _postfix(parser);
            }
            _advance(parser);
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t operand = _unary(parser);
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            if (current == token_kind_t::keyword_not)
            {
                _not_word(parser, first_token, operand, false);
            }
            return _node(parser, made, first_token, _last_token(parser, operand), operand, 0);
        }

        // ---- postfix chains -----------------------------------------------------------------------------------------

        static uint32_t _primary(_parser_t *parser);

        // `.name` or `?.name`; the name may be `none`, the optional's empty case (grammar.md member_name).
        static uint32_t _selector(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            token_kind_t current = _kind(parser);
            if (current == token_kind_t::identifier || current == token_kind_t::keyword_none)
            {
                _advance(parser);
                return _node(parser, node_kind_t::selector, first_token, _previous(parser), 0, 0);
            }
            if (token_flags(current) & TOKEN_KEYWORD)
            {
                return _reserved(parser);
            }
            return _expected(parser, core::text("a member's name"));
        }

        static bool _is_range(token_kind_t kind)
        {
            return kind == token_kind_t::dot_dot_less || kind == token_kind_t::dot_dot_equal || kind == token_kind_t::dot_dot;
        }

        // `..`, which says neither which end is in (E0410): both fixes, manual, since only the author knows.
        PYCO_NOINLINE static void _dot_dot(_parser_t *parser, uint32_t token)
        {
            source::range_t place = range(parser->tokens[token]);
            diagnostics::report(parser->diagnostics, code_t::e0410, place);
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::manual, core::text("`..<` leaves out the last"));
            diagnostics::edit(parser->diagnostics, place, core::text("..<"));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::manual, core::text("`..=` takes the last in"));
            diagnostics::edit(parser->diagnostics, place, core::text("..="));
        }

        // `x[...]` after an operand: an index, a slice, or type arguments, one bracket the checker reads by what `x`
        // denotes (R8). Several items must each be type-shaped, since only type arguments hold several. What it holds
        // is one level below (R11). `..` is E0410, and an error node.
        static uint32_t _bracket(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            parser->brackets++;
            uint32_t mark = _mark(parser);
            uint32_t item = _part_expression(parser);
            if (parser->skipping)
            {
                return 0;
            }
            if (_is_range(_kind(parser)))
            {
                uint32_t operator_token = parser->at;
                token_kind_t written = _kind(parser);
                _advance(parser);
                uint32_t last = _part_expression(parser);
                if (!_expect(parser, token_kind_t::right_bracket))
                {
                    return 0;
                }
                parser->brackets--;
                if (written == token_kind_t::dot_dot)
                {
                    _dot_dot(parser, operator_token);
                    return _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
                }
                return _node(parser, node_kind_t::slice, first_token, _previous(parser), item, last, written == token_kind_t::dot_dot_equal ? NODE_INCLUSIVE : 0);
            }
            _pend(parser, item);
            while (!parser->skipping && _kind(parser) == token_kind_t::comma)
            {
                if (parser->pending.count - mark == 1 && !_type_shaped(parser, item))
                {
                    _expected(parser, token_spelling(token_kind_t::right_bracket)); // an index holds one value
                    break;
                }
                _advance(parser);
                if (_kind(parser) == token_kind_t::right_bracket)
                {
                    break;
                }
                uint32_t item_token = parser->at;
                uint32_t next = _part_expression(parser);
                if (!parser->skipping && !_type_shaped(parser, next))
                {
                    _expected_at(parser, item_token, core::text("a type"));
                }
                _pend(parser, next);
            }
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::bracket, mark, first_token, _previous(parser));
        }

        // `name = value` as an argument (E0517), from `first_token` to here.
        PYCO_NOINLINE static void _named_argument(_parser_t *parser, uint32_t first_token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0517, _span(parser, first_token, _previous(parser)));
        }

        // A call's argument. `&mutable` marks the argument of a `&mutable` parameter; a bare `&` is E0522, which needs
        // the parameter's mode and so is the checker's (R12), and keeps its node. `name = value`, a named argument, is
        // E0517, read as its value.
        static uint32_t _argument(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            if (_kind(parser) == token_kind_t::ampersand)
            {
                _advance(parser);
                bool marked = _kind(parser) == token_kind_t::keyword_mutable;
                if (marked)
                {
                    _advance(parser);
                }
                uint32_t value = _expression(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                return _node(parser, marked ? node_kind_t::mutable_argument : node_kind_t::reference_argument, first_token, _previous(parser), value, 0);
            }
            if (_kind(parser) == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::equal)
            {
                _advance(parser);
                _advance(parser);
                uint32_t value = _expression(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                _named_argument(parser, first_token);
                return value;
            }
            return _expression(parser);
        }

        // A call's arguments, each one level below (R11); the line endings inside are whitespace.
        static uint32_t _arguments(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            parser->brackets++;
            uint32_t mark = _mark(parser);
            while (!parser->skipping && _kind(parser) != token_kind_t::right_parenthesis)
            {
                if (!_enter(parser))
                {
                    break;
                }
                _pend(parser, _argument(parser));
                _leave(parser);
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            if (!_expect(parser, token_kind_t::right_parenthesis))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::arguments, mark, first_token, _previous(parser));
        }

        // A value in a literal's braces, one level below the literal: `.name = value`, or, both E0606 and the checker's
        // since its fix needs the struct's fields (R12), `name = value` and a value with no name.
        static uint32_t _field_value(_parser_t *parser)
        {
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t first_token = parser->at;
            node_kind_t made = node_kind_t::unnamed_field_value;
            if (_kind(parser) == token_kind_t::dot)
            {
                _advance(parser);
                if (_kind(parser) != token_kind_t::identifier)
                {
                    _leave(parser);
                    return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text("a field's name"));
                }
                _advance(parser);
                if (!_expect(parser, token_kind_t::equal))
                {
                    _leave(parser);
                    return 0;
                }
                made = node_kind_t::field_value;
            }
            else if (_kind(parser) == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::equal)
            {
                _advance(parser);
                _advance(parser);
                made = node_kind_t::undotted_field_value;
            }
            uint32_t value = _expression(parser);
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            return _node(parser, made, first_token, _previous(parser), value, 0);
        }

        // `type { ... }`: the type is at the literal's level, and its field values one below (R11). The line endings
        // inside the braces are whitespace.
        static uint32_t _struct_literal(_parser_t *parser, uint32_t type)
        {
            uint32_t first_token = _first_token(parser, type);
            uint32_t mark = _mark(parser);
            _pend(parser, type);
            _advance(parser); // `{`
            parser->brackets++;
            while (!parser->skipping && _kind(parser) != token_kind_t::right_brace)
            {
                _pend(parser, _field_value(parser));
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            if (!_expect(parser, token_kind_t::right_brace))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::struct_literal, mark, first_token, _previous(parser));
        }

        // An operand and its suffixes, one chain (R2), at the operand's level (R11). A `{` on the line of something
        // type-shaped begins its literal (R8), and the chain goes on after it: `point{}.x`.
        static uint32_t _postfix(_parser_t *parser)
        {
            uint32_t operand = _primary(parser);
            if (parser->skipping)
            {
                return 0;
            }
            uint32_t first_token = _first_token(parser, operand);
            uint32_t mark = _mark(parser);
            _pend(parser, operand);
            while (!parser->skipping && !_line_ends(parser))
            {
                token_kind_t current = _kind(parser);
                if (current == token_kind_t::dot || current == token_kind_t::question_dot)
                {
                    _pend(parser, _selector(parser));
                }
                else if (current == token_kind_t::left_bracket)
                {
                    _pend(parser, _bracket(parser));
                }
                else if (current == token_kind_t::left_parenthesis)
                {
                    _pend(parser, _arguments(parser));
                }
                else if (current == token_kind_t::left_brace && _same_line(parser))
                {
                    uint32_t type = _chain(parser, mark, first_token);
                    if (parser->skipping || !_type_shaped(parser, type))
                    {
                        return parser->skipping ? 0 : type;
                    }
                    _pend(parser, _struct_literal(parser, type));
                }
                else
                {
                    break;
                }
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _chain(parser, mark, first_token);
        }

        // ---- primaries ----------------------------------------------------------------------------------------------

        // A string with interpolations: its parts and its interpolations, alternating (R5). Each interpolation's
        // expression is one level below the string (R11), and a format specifier may end it.
        static uint32_t _interpolated(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _pend(parser, _leaf(parser, node_kind_t::string_part));
            while (!parser->skipping)
            {
                uint32_t expression_token = parser->at;
                uint32_t expression = _part_expression(parser);
                if (parser->skipping)
                {
                    break;
                }
                uint8_t flags = 0;
                if (_kind(parser) == token_kind_t::format_specifier)
                {
                    flags = NODE_FORMATTED;
                    _advance(parser);
                }
                _pend(parser, _node(parser, node_kind_t::interpolation, expression_token, _previous(parser), expression, 0, flags));
                token_kind_t current = _kind(parser);
                if (current != token_kind_t::string_middle && current != token_kind_t::string_tail)
                {
                    _expected(parser, core::text("the end of the interpolation"));
                    break;
                }
                _pend(parser, _leaf(parser, node_kind_t::string_part));
                if (current == token_kind_t::string_tail)
                {
                    break;
                }
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::interpolated_string, mark, first_token, _previous(parser));
        }

        // `( expression )`, whose expression is one level below (R11).
        static uint32_t _parenthesized(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            parser->brackets++;
            uint32_t inner = _part_expression(parser);
            if (!_expect(parser, token_kind_t::right_parenthesis))
            {
                return 0;
            }
            parser->brackets--;
            return _node(parser, node_kind_t::parenthesized, first_token, _previous(parser), inner, 0);
        }

        // `[` at an operand (R8): an array literal, a map literal when a `:` follows its first element, or a type when
        // a type or a `{` follows its `]` on the line, `[]int{}`, `[4]float{}`, `[string: int]{}`. What it holds is one
        // level below. An empty `[]` with neither after it is E0912, the checker's.
        static uint32_t _bracket_operand(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            parser->brackets++;
            uint32_t mark = _mark(parser);
            if (_kind(parser) == token_kind_t::right_bracket)
            {
                _advance(parser);
                parser->brackets--;
                if (_same_line(parser) && _begins_type(_kind(parser)))
                {
                    uint32_t element = _part_type(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::array_type, first_token, _previous(parser), element, 0);
                }
                return _list(parser, node_kind_t::array_literal, mark, first_token, _previous(parser));
            }
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t key = _expression(parser);
            if (!parser->skipping && _kind(parser) == token_kind_t::colon)
            {
                _advance(parser);
                uint32_t value = _expression(parser);
                _leave(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                if (_kind(parser) == token_kind_t::right_bracket && _kind_ahead(parser, 1) == token_kind_t::left_brace && !(parser->tokens[parser->at + 1].flags & TOKEN_LINE_BREAK_BEFORE) && _type_shaped(parser, key) && _type_shaped(parser, value))
                {
                    _advance(parser);
                    parser->brackets--;
                    return _node(parser, node_kind_t::map_type, first_token, _previous(parser), key, value);
                }
                _pend(parser, _node(parser, node_kind_t::map_entry, _first_token(parser, key), _last_token(parser, value), key, value));
                while (!parser->skipping && _kind(parser) == token_kind_t::comma)
                {
                    _advance(parser);
                    if (_kind(parser) == token_kind_t::right_bracket || !_enter(parser))
                    {
                        break;
                    }
                    uint32_t entry_key = _expression(parser);
                    if (!_expect(parser, token_kind_t::colon))
                    {
                        _leave(parser);
                        break;
                    }
                    uint32_t entry_value = _expression(parser);
                    _leave(parser);
                    if (parser->skipping)
                    {
                        break;
                    }
                    _pend(parser, _node(parser, node_kind_t::map_entry, _first_token(parser, entry_key), _last_token(parser, entry_value), entry_key, entry_value));
                }
                if (!_expect(parser, token_kind_t::right_bracket))
                {
                    return _drop(parser, mark);
                }
                parser->brackets--;
                return _list(parser, node_kind_t::map_literal, mark, first_token, _previous(parser));
            }
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            if (_kind(parser) == token_kind_t::right_bracket)
            {
                _advance(parser);
                parser->brackets--;
                if (_same_line(parser) && _begins_type(_kind(parser)))
                {
                    uint32_t element = _part_type(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::fixed_array_type, first_token, _previous(parser), key, element);
                }
                _pend(parser, key);
                return _list(parser, node_kind_t::array_literal, mark, first_token, _previous(parser));
            }
            _pend(parser, key);
            while (!parser->skipping && _kind(parser) == token_kind_t::comma)
            {
                _advance(parser);
                if (_kind(parser) == token_kind_t::right_bracket)
                {
                    break;
                }
                _pend(parser, _part_expression(parser));
            }
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::array_literal, mark, first_token, _previous(parser));
        }

        static uint32_t _function_type(_parser_t *parser, uint8_t flags);

        // Whether a block follows the signature just read: a `{` on its line, or on the next, which is E0124's place.
        static bool _body_follows(const _parser_t *parser)
        {
            if (_kind(parser) != token_kind_t::left_brace)
            {
                return false;
            }
            uint32_t line = source::position(parser->registry, _token(parser).start).line;
            return line <= source::position(parser->registry, range(parser->tokens[parser->at - 1]).end).line + 1;
        }

        // `function` after `::` or at an operand, and `async function` (R8): a function type, unless a block follows
        // its signature, when it is a function or an inline function. Those arrive with 003-02-2. Until then they are
        // E0121 at their first token, and the block, braces counted, is taken with them, so a `{` on the next line
        // starts no definition of its own.
        static uint32_t _function_or_type(_parser_t *parser, uint8_t flags)
        {
            uint32_t first_token = parser->at;
            uint32_t type = _function_type(parser, flags);
            if (parser->skipping || !_body_follows(parser))
            {
                return type;
            }
            _expected_at(parser, first_token, core::text("a type or an expression"));
            uint32_t depth = 0;
            do // from the `{`, so the count starts at one
            {
                if (_kind(parser) == token_kind_t::left_brace)
                {
                    depth++;
                }
                else if (_kind(parser) == token_kind_t::right_brace)
                {
                    depth--;
                }
                _advance(parser);
            } while (depth > 0 && _kind(parser) != token_kind_t::end);
            return 0;
        }

        // `async` before an operand that is no call (E0121), reported over that operand.
        PYCO_NOINLINE static uint32_t _not_a_call(_parser_t *parser, uint32_t operand)
        {
            uint32_t first_token = _first_token(parser, operand);
            diagnostics::report(parser->diagnostics, code_t::e0121, _span(parser, first_token, _last_token(parser, operand)), core::text("a call"), token_spelling(kind(parser->tokens[first_token])));
            parser->skipping = true;
            return 0;
        }

        // `async` and the call it starts, one level below (R11). `async[...]` is a task type, and `async function` a
        // function type, which E2311 refuses (the checker's).
        static uint32_t _start(_parser_t *parser)
        {
            token_kind_t next = _kind_ahead(parser, 1);
            if (next == token_kind_t::left_bracket)
            {
                return _type(parser);
            }
            if (next == token_kind_t::keyword_function)
            {
                return _function_or_type(parser, NODE_ASYNC);
            }
            uint32_t first_token = parser->at;
            _advance(parser);
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t call = _postfix(parser);
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            uint32_t count = _kind_of(parser, call) == node_kind_t::postfix ? child_count(parser->tree, call) : 0;
            if (count == 0 || _kind_of(parser, child(parser->tree, call, count - 1)) != node_kind_t::arguments)
            {
                return _not_a_call(parser, call);
            }
            return _node(parser, node_kind_t::start, first_token, _previous(parser), call, 0);
        }

        // An operand: a name, a literal, `this`, a bracket's or a parenthesis's contents, a type form, which only a
        // literal's `{` makes a value (E0607 otherwise, the checker's), `.name`, which E0702 refuses, or `async`.
        static uint32_t _primary(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            switch (_kind(parser))
            {
            case token_kind_t::identifier:
                return _leaf(parser, node_kind_t::name);
            case token_kind_t::blank:
                return _leaf(parser, node_kind_t::blank);
            case token_kind_t::integer:
                return _leaf(parser, node_kind_t::integer);
            case token_kind_t::floating:
                return _leaf(parser, node_kind_t::floating);
            case token_kind_t::string:
                return _leaf(parser, node_kind_t::string);
            case token_kind_t::character:
                return _leaf(parser, node_kind_t::character);
            case token_kind_t::keyword_true:
            case token_kind_t::keyword_false:
                return _leaf(parser, node_kind_t::boolean);
            case token_kind_t::keyword_none:
                return _leaf(parser, node_kind_t::none);
            case token_kind_t::keyword_this:
                return _leaf(parser, node_kind_t::receiver);
            case token_kind_t::string_head:
                return _interpolated(parser);
            case token_kind_t::left_parenthesis:
                return _parenthesized(parser);
            case token_kind_t::left_bracket:
                return _bracket_operand(parser);
            case token_kind_t::question:
            case token_kind_t::question_question:
                return _type(parser);
            case token_kind_t::keyword_function:
                return _function_or_type(parser, 0);
            case token_kind_t::keyword_async:
                return _start(parser);
            case token_kind_t::dot:
                _advance(parser);
                if (_kind(parser) != token_kind_t::identifier && _kind(parser) != token_kind_t::keyword_none)
                {
                    return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text("a case's name"));
                }
                _advance(parser);
                return _node(parser, node_kind_t::implicit_case, first_token, _previous(parser), 0, 0);
            default:
                return _expected(parser, core::text("an expression"));
            }
        }

        // ---- expressions --------------------------------------------------------------------------------------------

        // A whole expression: a ternary at its start, the loosest of all (03), or a logic chain.
        static uint32_t _expression(_parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::keyword_if)
            {
                return _ternary(parser);
            }
            return _logic(parser);
        }

        // ---- types --------------------------------------------------------------------------------------------------

        // A name, maybe reached through a module's name, maybe with type arguments, each one level below:
        // `int`, `test.object`, `stack[int]`. It is a name or a postfix chain, as the same text is in an expression.
        static uint32_t _named_type(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _pend(parser, _leaf(parser, node_kind_t::name));
            if (_continues(parser, token_kind_t::dot) && _kind_ahead(parser, 1) == token_kind_t::identifier)
            {
                uint32_t dot = parser->at;
                _advance(parser);
                _advance(parser);
                _pend(parser, _node(parser, node_kind_t::selector, dot, _previous(parser), 0, 0));
            }
            if (_continues(parser, token_kind_t::left_bracket))
            {
                uint32_t bracket_token = parser->at;
                _advance(parser);
                parser->brackets++;
                uint32_t arguments_mark = _mark(parser);
                while (!parser->skipping)
                {
                    _pend(parser, _part_type(parser));
                    if (_kind(parser) != token_kind_t::comma)
                    {
                        break;
                    }
                    _advance(parser);
                    if (_kind(parser) == token_kind_t::right_bracket)
                    {
                        break;
                    }
                }
                if (!_expect(parser, token_kind_t::right_bracket))
                {
                    _drop(parser, arguments_mark);
                    return _drop(parser, mark);
                }
                parser->brackets--;
                _pend(parser, _list(parser, node_kind_t::bracket, arguments_mark, bracket_token, _previous(parser)));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _chain(parser, mark, first_token);
        }

        // A single result in parentheses (E0523), with a fix that removes them.
        PYCO_NOINLINE static void _one_result_in_parentheses(_parser_t *parser, uint32_t opening, uint32_t closing)
        {
            diagnostics::report(parser->diagnostics, code_t::e0523, _span(parser, opening, closing));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove the parentheses"));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[opening]), core::text(""));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[closing]), core::text(""));
        }

        // A function type's results: one type, or two or more in parentheses, each one level below. One in parentheses
        // is E0523, read as the one type.
        static uint32_t _results(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            if (_kind(parser) != token_kind_t::left_parenthesis)
            {
                _pend(parser, _part_type(parser));
                return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
            }
            _advance(parser);
            parser->brackets++;
            while (!parser->skipping)
            {
                _pend(parser, _part_type(parser));
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
                if (_kind(parser) == token_kind_t::right_parenthesis)
                {
                    break;
                }
            }
            if (!_expect(parser, token_kind_t::right_parenthesis))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            if (parser->pending.count - mark == 1)
            {
                _one_result_in_parentheses(parser, first_token, _previous(parser));
            }
            return _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
        }

        static bool _results_follow(const _parser_t *parser)
        {
            return _same_line(parser) && (_begins_type(_kind(parser)) || _kind(parser) == token_kind_t::left_parenthesis);
        }

        // A parameter's type, with its mode: `&` and `&mutable` give it a node of its own.
        static uint32_t _parameter_type(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint8_t flags = 0;
            if (_kind(parser) == token_kind_t::ampersand)
            {
                _advance(parser);
                flags = NODE_REFERENCE;
                if (_kind(parser) == token_kind_t::keyword_mutable)
                {
                    _advance(parser);
                    flags |= NODE_MUTABLE;
                }
            }
            uint32_t type = _type(parser);
            if (parser->skipping || !flags)
            {
                return type;
            }
            return _node(parser, node_kind_t::parameter_type, first_token, _previous(parser), type, 0, flags);
        }

        // `function(int, &mutable float) bool`: its parameter types, then its results when written, each one level
        // below. With `async` before it, NODE_ASYNC, which E2311 refuses (the checker's).
        static uint32_t _function_type(_parser_t *parser, uint8_t flags)
        {
            uint32_t first_token = parser->at;
            if (flags & NODE_ASYNC)
            {
                _advance(parser); // `async`
            }
            _advance(parser); // `function`
            uint32_t mark = _mark(parser);
            if (!_expect(parser, token_kind_t::left_parenthesis))
            {
                return 0;
            }
            parser->brackets++;
            while (!parser->skipping && _kind(parser) != token_kind_t::right_parenthesis)
            {
                if (!_enter(parser))
                {
                    break;
                }
                _pend(parser, _parameter_type(parser));
                _leave(parser);
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            if (!_expect(parser, token_kind_t::right_parenthesis))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            if (_results_follow(parser))
            {
                _pend(parser, _results(parser));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::function_type, mark, first_token, _previous(parser), flags);
        }

        // `async[R]`, a started task's type, its results one level below.
        static uint32_t _task_type(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `async`
            _advance(parser); // `[`
            parser->brackets++;
            uint32_t mark = _mark(parser);
            if (_kind(parser) != token_kind_t::right_bracket)
            {
                _pend(parser, _results(parser));
            }
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::task_type, mark, first_token, _previous(parser));
        }

        // A type (grammar.md `type`), each of its parts one level below it. `??` is two `?` (R8).
        static uint32_t _type(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            switch (_kind(parser))
            {
            case token_kind_t::identifier:
                return _named_type(parser);
            case token_kind_t::left_bracket:
            {
                _advance(parser);
                parser->brackets++;
                if (_kind(parser) == token_kind_t::right_bracket)
                {
                    _advance(parser);
                    parser->brackets--;
                    uint32_t element = _part_type(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::array_type, first_token, _previous(parser), element, 0);
                }
                uint32_t inside_token = parser->at;
                uint32_t inside = _part_expression(parser); // a fixed array's length, or a map's key type
                if (!parser->skipping && _kind(parser) == token_kind_t::colon)
                {
                    if (!_type_shaped(parser, inside))
                    {
                        return _expected_at(parser, inside_token, core::text("a type"));
                    }
                    _advance(parser);
                    uint32_t value = _part_type(parser);
                    if (!_expect(parser, token_kind_t::right_bracket))
                    {
                        return 0;
                    }
                    parser->brackets--;
                    return _node(parser, node_kind_t::map_type, first_token, _previous(parser), inside, value);
                }
                if (!_expect(parser, token_kind_t::right_bracket))
                {
                    return 0;
                }
                parser->brackets--;
                uint32_t element = _part_type(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::fixed_array_type, first_token, _previous(parser), inside, element);
            }
            case token_kind_t::question:
            {
                _advance(parser);
                uint32_t inner = _part_type(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner, 0);
            }
            case token_kind_t::question_question:
            {
                _advance(parser);
                if (!_enter(parser))
                {
                    return 0;
                }
                uint32_t inner = _part_type(parser);
                _leave(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                uint32_t inner_optional = _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner, 0);
                return _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner_optional, 0);
            }
            case token_kind_t::keyword_function:
                return _function_type(parser, 0);
            case token_kind_t::keyword_async:
                if (_kind_ahead(parser, 1) == token_kind_t::left_bracket)
                {
                    return _task_type(parser);
                }
                if (_kind_ahead(parser, 1) == token_kind_t::keyword_function)
                {
                    return _function_type(parser, NODE_ASYNC);
                }
                return _expected(parser, core::text("a type"));
            default:
                return _expected(parser, core::text("a type"));
            }
        }

        // ---- definitions --------------------------------------------------------------------------------------------

        // `name :: right`, a constant or an alias by what `right` denotes (R8), `name :: distinct right`, or
        // `NAME :: T = value`, E0211's form, the checker's (R12). Its parts are at level 1. `function` begins a function
        // type here unless a block follows its signature (R8); functions, structs, enums and interfaces arrive with
        // 003-02-2.
        static uint32_t _definition(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            if (_kind(parser) != token_kind_t::identifier)
            {
                if ((token_flags(_kind(parser)) & TOKEN_KEYWORD) && _kind_ahead(parser, 1) == token_kind_t::colon_colon)
                {
                    return _reserved(parser);
                }
                return _expected(parser, core::text("a definition"));
            }
            _advance(parser);
            if (!_expect(parser, token_kind_t::colon_colon))
            {
                return 0;
            }
            node_kind_t made = node_kind_t::definition;
            switch (_kind(parser))
            {
            case token_kind_t::keyword_distinct:
                made = node_kind_t::distinct_definition;
                _advance(parser);
                break;
            case token_kind_t::keyword_struct:
            case token_kind_t::keyword_enum:
            case token_kind_t::keyword_interface:
                return _expected(parser, core::text("a type or an expression"));
            default:
                break;
            }
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t right = _expression(parser);
            uint32_t value = 0;
            if (made == node_kind_t::definition && _continues(parser, token_kind_t::equal))
            {
                _advance(parser);
                value = _expression(parser);
                made = node_kind_t::typed_definition;
            }
            _leave(parser);
            if (parser->skipping)
            {
                return 0;
            }
            return _node(parser, made, first_token, _previous(parser), right, value);
        }

        // ---- the module ---------------------------------------------------------------------------------------------

        // Whether the current token, with a line break before it, starts a definition (R3's third tier): `import`,
        // `export` or `@`, or a head followed by `::`, which is `name`, `name.name`, `name[...]` or `name[...].name`.
        // No head followed by `::` stands inside an expression, so a skip that stops here never cuts a line that goes
        // on, `b.c(1)` after `1 + *` among them.
        static bool _definition_starts(const _parser_t *parser)
        {
            if (!(_token(parser).flags & TOKEN_LINE_BREAK_BEFORE))
            {
                return false;
            }
            token_kind_t current = _kind(parser);
            if (current == token_kind_t::keyword_import || current == token_kind_t::keyword_export || current == token_kind_t::at)
            {
                return true;
            }
            if (current != token_kind_t::identifier)
            {
                return false;
            }
            uint32_t ahead = 1;
            if (_kind_ahead(parser, ahead) == token_kind_t::left_bracket)
            {
                // Type parameters hold names, `,`, and their constraints' `:`, `+` and `.`, and no bracket: a scan ends at
                // the next head's `[` at the latest, so the skip stays linear however many lines it asks about.
                ahead++;
                token_kind_t inside = _kind_ahead(parser, ahead);
                while (inside == token_kind_t::identifier || inside == token_kind_t::comma || inside == token_kind_t::colon || inside == token_kind_t::plus || inside == token_kind_t::dot)
                {
                    ahead++;
                    inside = _kind_ahead(parser, ahead);
                }
                if (inside != token_kind_t::right_bracket)
                {
                    return false;
                }
                ahead++;
            }
            if (_kind_ahead(parser, ahead) == token_kind_t::dot && _kind_ahead(parser, ahead + 1) == token_kind_t::identifier)
            {
                ahead += 2;
            }
            return _kind_ahead(parser, ahead) == token_kind_t::colon_colon;
        }

        // Skips the rest of a definition that holds an error (R3) to the first of:
        // - its statement's end, the next line_end (01 rule 2), so a line that ends in an operator or a `,` is skipped
        //   with the line it goes on to;
        // - a line that starts a definition, even where rule 2 reads it as going on from the broken line before;
        // - the end of the file.
        // Both stops are outside the brackets opened since. It takes one token at least, so the module always moves on.
        static void _skip(_parser_t *parser, uint32_t first_token)
        {
            uint32_t depth = 0;
            bool moved = parser->at > first_token;
            while (_kind(parser) != token_kind_t::end)
            {
                if (moved && depth == 0 && (_line_end_before(parser) || _definition_starts(parser)))
                {
                    break;
                }
                switch (_kind(parser))
                {
                case token_kind_t::left_parenthesis:
                case token_kind_t::left_bracket:
                case token_kind_t::left_brace:
                    depth++;
                    break;
                case token_kind_t::right_parenthesis:
                case token_kind_t::right_bracket:
                case token_kind_t::right_brace:
                    depth = depth ? depth - 1 : 0;
                    break;
                default:
                    break;
                }
                _advance(parser);
                moved = true;
            }
        }

        // One item of the module, ended by a line_end. A definition that holds an error becomes one error node over
        // its tokens, through the end of its statement; what it built is dropped (R3).
        static uint32_t _module_item(_parser_t *parser)
        {
            parser->skipping = false;
            parser->brackets = 0;
            parser->level = 0;
            uint32_t first_token = parser->at;
            uint32_t nodes = parser->tree->nodes.count;
            uint32_t extra = parser->tree->extra.count;
            uint32_t pending = parser->pending.count;
            uint32_t item = _definition(parser);
            if (!parser->skipping && !_line_ends(parser))
            {
                _expected(parser, core::text("the end of the line"));
            }
            if (!parser->skipping)
            {
                return item;
            }
            _skip(parser, first_token);
            parser->tree->nodes.count = nodes;
            parser->tree->extra.count = extra;
            parser->pending.count = pending;
            parser->open_chains.count = 0;
            if (parser->refused)
            {
                return 0;
            }
            return _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
        }

        static void _module(_parser_t *parser)
        {
            uint32_t mark = _mark(parser);
            while (_kind(parser) != token_kind_t::end && !parser->refused)
            {
                [[maybe_unused]] uint32_t before = parser->at;
                uint32_t item = _module_item(parser);
                PYCO_ASSERT(parser->refused || parser->at > before, "each item of the module takes a token");
                if (item)
                {
                    _pend(parser, item);
                }
            }
            if (parser->refused)
            {
                return;
            }
            // The module is node 0, made last, over every token of the file.
            uint32_t start = parser->tree->extra.count;
            uint32_t count = parser->pending.count - mark;
            for (uint32_t index = 0; index < count && !parser->refused; index++)
            {
                if (!core::push(&parser->tree->extra, parser->pending.data[mark + index]))
                {
                    _refuse(parser);
                }
            }
            _drop(parser, mark);
            node_t &module = parser->tree->nodes.data[0];
            module.first_token = 0;
            module.last_token = parser->last;
            module.first = start;
            module.second = count;
        }

        bool parse(const source::registry_t *registry, uint32_t file, core::interner_t *interner, diagnostics::list_t *diagnostics, tree_t *tree)
        {
            *tree = {
                .allocator = tree->allocator,
                .file = file,
                .module = source::file(registry, file).module,
                .tokens = {.allocator = tree->allocator},
                .nodes = {.allocator = tree->allocator},
                .extra = {.allocator = tree->allocator},
            };
            if (!lex(registry, file, interner, diagnostics, &tree->tokens))
            {
                return false;
            }
            _parser_t parser = {
                .registry = registry,
                .diagnostics = diagnostics,
                .tree = tree,
                .tokens = tree->tokens.tokens.data,
                .last = tree->tokens.tokens.count - 1,
                .at = 0,
                .brackets = 0,
                .level = 0,
                .skipping = false,
                .refused = false,
                .pending = {.allocator = tree->allocator},
                .open_chains = {.allocator = tree->allocator},
            };
            _node(&parser, node_kind_t::module, 0, 0, 0, 0); // node 0, filled in last
            if (!parser.refused)
            {
                _module(&parser);
            }
            core::destroy(&parser.pending);
            core::destroy(&parser.open_chains);
            return !parser.refused;
        }
    } // namespace syntax
} // namespace pyco
