// syntax/parser.cpp - the parser (syntax.h): one file's tokens into its syntax tree, by recursive descent over
// docs/language/grammar.md (plans/003 02), the whole grammar of chapters 01 to 23 (R1). The tree is a flat array of
// nodes, and a chain is one node however long it is (R2). A syntax error is reported once, and its statement becomes an
// error node skipped to its end, or to a line where a definition or a statement no expression goes on with begins
// (R3); an idiom of another language is reported with its own code and read as what it meant, or as an error node when
// it means nothing in Pyco Script. 01's line rules report and then read the line as 01 says. The parts of a program
// nest at most NESTING_MAXIMUM_DEPTH levels, counted as grammar.md's "Nesting" counts them, at each part's first token
// (R11), so the parser's recursion is bounded (R4).
//
// The parser reports the codes of R9, as R12, R16 and R17 amend it. The forms whose codes are the checker's keep nodes
// for it: E0205's and E0211's written types, E0213's statements at the module level, E0212's definitions in a body,
// E0522's bare `&`, E0606's field values, E0607's type forms, E1303's interface fields, E2005's `emit` as a value.

#include "syntax.h"

namespace pyco_script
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

        // What may follow an expression where it stands, so a ternary without `else` knows where it ends
        // (_ternary_ends): a token of one of these kinds, besides a line_end and an interpolation's end.
        constexpr uint32_t ENDS_COMMA = 1u << 0;
        constexpr uint32_t ENDS_PARENTHESIS = 1u << 1; // `)`
        constexpr uint32_t ENDS_BRACKET = 1u << 2;     // `]`
        constexpr uint32_t ENDS_BRACE = 1u << 3;       // `}`, a literal's or, in a block, the block's
        constexpr uint32_t ENDS_COLON = 1u << 4;       // a map literal's key, a type parameter's name
        constexpr uint32_t ENDS_RANGE = 1u << 5;       // `..<`, `..=` and `..`, in an index and an iterable
        constexpr uint32_t ENDS_BODY = 1u << 6;        // a header's `{`
        constexpr uint32_t ENDS_THEN = 1u << 7;        // a ternary's condition
        constexpr uint32_t ENDS_ASSIGN = 1u << 8;      // `=`, `:=`, a compound operator, `++` and `--`, after a statement's first expression
        constexpr uint32_t ENDS_BY = 1u << 9;          // an iterable's step

        // Where a type sits inside an expression, so `T or E` there is a result type when what follows it is what only
        // a type could be followed by (grammar.md "Ambiguities", 001/02 R21): the end of a bracket's item after an
        // operand, a map key's `:`, the `]` after a map's one value whose key a type could be, `[string: T or E]`, and
        // the end of a definition's right side.
        enum class _type_place_t : uint8_t
        {
            none,
            item,
            key,
            value,
            definition,
        };

        // A place where a type may sit, and the level of the expression there, an item's own.
        struct _type_site_t
        {
            _type_place_t place;
            uint32_t level;
        };

        struct _parser_t
        {
            const source::registry_t *registry;
            diagnostics::list_t *diagnostics;
            tree_t *tree;
            const token_t *tokens;                    // the tree's, which don't change while it parses
            uint32_t last;                            // the `end` token, which nothing passes
            uint32_t at;                              // the current token
            uint32_t brackets;                        // brackets open in the current statement: line endings inside are whitespace (01 rule 1)
            uint32_t level;                           // the nesting level of the part being parsed (grammar.md "Nesting")
            uint32_t statement;                       // the first token of the statement being parsed, where an increment may stand
            uint32_t header;                          // one more than `brackets` in the header of an `if`, `while`, `for` or `match`, else 0
            uint32_t ends;                            // ENDS_*: what may follow the expression being parsed
            uint32_t line_operator;                   // the operator E0122 was last reported at, so it is reported once
            _type_site_t type_site;                   // where a type may sit in the expression being parsed, if anywhere
            uint32_t bodies;                          // the function bodies open: 0 at the module level
            bool definitions_seen;                    // a definition came before, so an import here is E1701
            uint32_t imports_end;                     // the offset an import that came late moves to (E1701's fix)
            bool skipping;                            // the statement holds an error: every parse returns at once, and it is skipped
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

        // Whether a token can begin a type, `(` for one in parentheses (08's `[](level or load_error)`).
        static bool _begins_type(token_kind_t kind)
        {
            return kind == token_kind_t::identifier || kind == token_kind_t::left_bracket || kind == token_kind_t::left_parenthesis || kind == token_kind_t::question || kind == token_kind_t::question_question || kind == token_kind_t::keyword_function || kind == token_kind_t::keyword_async;
        }

        // Whether a token is a range's operator, `..` (E0410) among them.
        static bool _is_range(token_kind_t kind)
        {
            return kind == token_kind_t::dot_dot_less || kind == token_kind_t::dot_dot_equal || kind == token_kind_t::dot_dot;
        }

        // ---- nodes --------------------------------------------------------------------------------------------------

        static uint32_t _node(_parser_t *parser, node_kind_t kind, uint32_t first_token, uint32_t last_token, uint32_t first, uint32_t second, uint8_t flags = 0)
        {
            // Past a refusal no node is made: a parse function may hand on a child a refused push left 0, and the tree
            // is discarded, since parse returns false (AQ36). Otherwise children come before their parent and none is
            // node 0, the module, so a tree has no cycle and a recovery's truncation leaves no parent behind that
            // refers past it.
            if (parser->refused)
            {
                return 0;
            }
            node_layout_t layout = node_layout(kind);
            PYCO_SCRIPT_ASSERT((layout != node_layout_t::one && layout != node_layout_t::two) || (first && first < parser->tree->nodes.count), "a child made before its parent");
            PYCO_SCRIPT_ASSERT(layout != node_layout_t::two || (second && second < parser->tree->nodes.count), "a child made before its parent");
            node_t node = {._kind = static_cast<uint8_t>(kind), .flags = flags, .level = static_cast<uint16_t>(parser->level), .first_token = first_token, .last_token = last_token, .first = first, .second = second};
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
                PYCO_SCRIPT_ASSERT(parser->pending.data[mark + index] && parser->pending.data[mark + index] < parser->tree->nodes.count, "a child made before its parent");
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

        // An operator chain waiting from `mark` as its operands with each operator's token between them, the first an
        // operand: a node of the `operators` layout, its children and then those tokens (AQ27). Its last operand's push
        // may be refused, and the chain is then no node. The room is there, since the operand waited in its own parse
        // where it waits here, but a build that moves small arrays at every push asks for it again (AQ643).
        static uint32_t _operator_list(_parser_t *parser, node_kind_t kind, uint32_t mark, uint32_t first_token, uint32_t last_token)
        {
            if (parser->refused)
            {
                return _drop(parser, mark); // an operand or an operator the allocator refused does not wait (AQ572)
            }
            core::array_t<uint32_t> *extra = &parser->tree->extra;
            uint32_t start = extra->count;
            uint32_t waiting = parser->pending.count - mark;
            PYCO_SCRIPT_ASSERT(waiting % 2 == 1, "operands with an operator between each two");
            uint32_t count = (waiting + 1) / 2;
            for (uint32_t pass = 0; pass < 2 && !parser->refused; pass++)
            {
                // The operands at the even places, then the operators at the odd ones.
                for (uint32_t index = pass; index < waiting && !parser->refused; index += 2)
                {
                    uint32_t held = parser->pending.data[mark + index];
                    PYCO_SCRIPT_ASSERT(pass == 1 || (held && held < parser->tree->nodes.count), "a child made before its parent");
                    if (!core::push(extra, held))
                    {
                        _refuse(parser);
                    }
                }
            }
            _drop(parser, mark);
            if (parser->refused)
            {
                return 0;
            }
            return _node(parser, kind, first_token, last_token, start, count);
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
        PYCO_SCRIPT_NOINLINE static uint32_t _expected_at(_parser_t *parser, uint32_t token, core::string_view_t expected)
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

        // Whether a list the grammar wants one item of at least has another to read: its first, at `first`, always, so
        // an empty list is E0121 where its item would stand (AQ599), and after a comma, whatever `end` does not end.
        static bool _listed(const _parser_t *parser, uint32_t first, token_kind_t end)
        {
            return !parser->skipping && (parser->at == first || _kind(parser) != end);
        }

        // A reserved word where a name goes (E0119): its definition is skipped as an error, like E0121's.
        PYCO_SCRIPT_NOINLINE static uint32_t _reserved(_parser_t *parser)
        {
            if (!parser->skipping)
            {
                diagnostics::report(parser->diagnostics, code_t::e0119, range(_token(parser)), _text(parser, parser->at));
                parser->skipping = true;
            }
            return 0;
        }

        // ---- the line rules (01 "How statements end") ---------------------------------------------------------------

        static source::location_t _end_of(const _parser_t *parser, uint32_t token)
        {
            const token_t &shown = parser->tokens[token];
            return {._value = shown.start._value + shown.length};
        }

        // The text between the token `before` ends and the token `after` begins.
        static source::range_t _gap(const _parser_t *parser, uint32_t before, uint32_t after)
        {
            return {.start = _end_of(parser, before), .end = parser->tokens[after].start};
        }

        // Whether only whitespace stands between two tokens, so a fix can close the gap without losing a comment.
        static bool _blank_gap(const _parser_t *parser, uint32_t before, uint32_t after)
        {
            core::string_view_t between = source::text(parser->registry, _gap(parser, before, after));
            for (uint32_t index = 0; index < between.length; index++)
            {
                char character = between.data[index];
                if (character != ' ' && character != '\t' && character != '\r' && character != '\n')
                {
                    return false;
                }
            }
            return true;
        }

        // The whitespace that begins the line `token` stands on, found by the line alone, so a long line costs it
        // nothing (003-05-2's AL2 sweep).
        static core::string_view_t _indentation(const _parser_t *parser, uint32_t token)
        {
            uint32_t at = source::line_of(parser->registry, parser->tokens[token].start);
            core::string_view_t line = source::line_text(parser->registry, parser->tree->file, at);
            uint32_t length = 0;
            while (length < line.length && (line.data[length] == ' ' || line.data[length] == '\t'))
            {
                length++;
            }
            return core::slice(line, 0, length);
        }

        // A fix's edit that replaces `replaced` with a line break and the indentation of `statement`'s line, so what
        // follows begins a line of its own at the statement's depth.
        static void _line_break_edit(_parser_t *parser, source::range_t replaced, uint32_t statement)
        {
            core::string_builder_t text = {.bytes = {.allocator = parser->tree->allocator}};
            if (core::append_byte(&text, '\n') && core::append(&text, _indentation(parser, statement)))
            {
                diagnostics::edit(parser->diagnostics, replaced, core::view(&text));
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&text);
        }

        // A binary operator that begins a line after one that ended (E0122). The fix moves it to the end of the line
        // before, and the compiler reads it as standing there, so the expression goes on (01 rule 3).
        PYCO_SCRIPT_NOINLINE static void _operator_begins_line(_parser_t *parser)
        {
            uint32_t token = parser->at;
            diagnostics::report(parser->diagnostics, code_t::e0122, range(parser->tokens[token]), _text(parser, token));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("end the line before with the operator"));
            core::string_builder_t moved = {.bytes = {.allocator = parser->tree->allocator}};
            if (core::append_byte(&moved, ' ') && core::append(&moved, _text(parser, token)))
            {
                source::location_t line_end = _end_of(parser, token - 1);
                diagnostics::edit(parser->diagnostics, {.start = line_end, .end = line_end}, core::view(&moved));
                diagnostics::edit(parser->diagnostics, {.start = parser->tokens[token].start, .end = parser->tokens[token + 1].start}, {});
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&moved);
        }

        // Whether the binary operator at the current token goes on with the expression before it: on its line, or,
        // after a line_end, as E0122 reads it.
        static bool _operator_continues(_parser_t *parser)
        {
            if (!_line_ends(parser))
            {
                return true;
            }
            if (_kind(parser) == token_kind_t::end || !(token_flags(_kind(parser)) & TOKEN_BINARY))
            {
                return false;
            }
            // A match arm whose pattern is a negative constant, `-1 => ...`, begins its line with that `-` (07), one of
            // alternatives too, `-1 | 1 => ...` (005/04 R15).
            token_kind_t after = _kind_ahead(parser, 2);
            bool arm = after == token_kind_t::fat_arrow || _is_range(after) || after == token_kind_t::arrow || after == token_kind_t::colon || after == token_kind_t::bar;
            if (_kind(parser) == token_kind_t::minus && _kind_ahead(parser, 1) == token_kind_t::integer && arm)
            {
                return false;
            }
            if (parser->line_operator != parser->at)
            {
                parser->line_operator = parser->at;
                _operator_begins_line(parser);
            }
            return true;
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
        static uint32_t _type_operand(_parser_t *parser);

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

        static uint32_t _part_type_operand(_parser_t *parser)
        {
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t node = _type_operand(parser);
            _leave(parser);
            return node;
        }

        // ---- the shapes of nodes ------------------------------------------------------------------------------------

        // `node`, read from `first_token` to the current one, marked NODE_IN_ERROR when an error was reported in its
        // text (AQ566): by the parser since there were `errors`, or by the lexer in one of its tokens. Asked of an item
        // (`_item`), and of what gives a compile-time run its code inside one: a field, a case, a fixed array's length.
        static uint32_t _marked(_parser_t *parser, uint32_t node, uint32_t first_token, uint32_t errors)
        {
            const core::array_t<uint32_t> *lexical = &parser->tree->tokens.errors;
            uint32_t low = 0;
            uint32_t high = lexical->count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                bool before = lexical->data[middle] < first_token;
                low = before ? middle + 1 : low;
                high = before ? high : middle;
            }
            bool reported = diagnostics::errors_reported(parser->diagnostics) != errors || (low < lexical->count && lexical->data[low] < parser->at);
            if (node != 0 && reported)
            {
                parser->tree->nodes.data[node].flags |= NODE_IN_ERROR;
            }
            return node;
        }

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

        // Whether a node could be a type (`type_shaped`). What only a type may be is checked by it: the items of a
        // bracket that holds several, and what a literal's `{` follows.
        static bool _type_shaped(const _parser_t *parser, uint32_t node)
        {
            return type_shaped(parser->tree, node);
        }

        // A type-shaped node where a type is required: a one-entry map literal of types becomes the map type it
        // reads as, `[[string: int]: int]`'s key, in place, its node taking its entry's key and value, which came
        // before it; and so do those in a postfix's brackets, `stack[[string: int]]`. The recursion follows brackets,
        // which nest. Where a bracket alone follows a name, an index or one type argument, only the checker knows
        // which, and it reads the literal by the same shape (`type_kind`).
        static void _as_type(_parser_t *parser, uint32_t node)
        {
            tree_t *tree = parser->tree;
            node_kind_t made = _kind_of(parser, node);
            if (made == node_kind_t::map_literal && type_kind(tree, node) == node_kind_t::map_type)
            {
                uint32_t entry = child(tree, node, 0);
                uint32_t key = child(tree, entry, 0);
                uint32_t value = child(tree, entry, 1);
                node_t &shown = tree->nodes.data[node];
                shown._kind = static_cast<uint8_t>(node_kind_t::map_type);
                shown.first = key;
                shown.second = value;
                _as_type(parser, key);
                _as_type(parser, value);
                return;
            }
            if (made == node_kind_t::map_type || made == node_kind_t::result_type)
            {
                _as_type(parser, child(tree, node, 0));
                _as_type(parser, child(tree, node, 1));
                return;
            }
            if (made != node_kind_t::postfix)
            {
                return;
            }
            for (uint32_t index = 1; index < child_count(tree, node); index++)
            {
                uint32_t suffix = child(tree, node, index);
                for (uint32_t item = 0; _kind_of(parser, suffix) == node_kind_t::bracket && item < child_count(tree, suffix); item++)
                {
                    _as_type(parser, child(tree, suffix, item));
                }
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
                    uint32_t at = index == 0 ? operator_token(tree, node, 1) : operator_token(tree, operand, 1);
                    *first_mix = at < *first_mix ? at : *first_mix;
                    _parenthesize(parser, parentheses, operand);
                }
                _mixes(parser, operand, first_mix, parentheses);
            }
            if (made == node_kind_t::shift && count > 2)
            {
                uint32_t at = operator_token(tree, node, 2);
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
        PYCO_SCRIPT_NOINLINE static uint32_t _without_else(_parser_t *parser, uint32_t first_token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0417, _span(parser, first_token, _previous(parser)));
            return _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
        }

        // Whether a ternary ends at the current token: a token that may follow a complete expression where the ternary
        // stands, which is a line_end, an interpolation's end, or a token the construct around it lets follow (`ends`).
        // There one without `else` is E0417; anything else after its arm is one E0121 expecting `else`, so a missing
        // `else` is never two errors.
        static bool _ternary_ends(const _parser_t *parser)
        {
            if (_line_ends(parser))
            {
                return true;
            }
            uint32_t ends = parser->ends;
            switch (_kind(parser))
            {
            case token_kind_t::format_specifier:
            case token_kind_t::string_middle:
            case token_kind_t::string_tail:
            case token_kind_t::semicolon: // the line ending it stands for (E0106)
                return true;
            case token_kind_t::comma:
                return ends & ENDS_COMMA;
            case token_kind_t::right_parenthesis:
                return ends & ENDS_PARENTHESIS;
            case token_kind_t::right_bracket:
                return ends & ENDS_BRACKET;
            case token_kind_t::right_brace:
                return ends & ENDS_BRACE;
            case token_kind_t::colon:
                return ends & ENDS_COLON;
            case token_kind_t::dot_dot_less:
            case token_kind_t::dot_dot_equal:
            case token_kind_t::dot_dot:
                return ends & ENDS_RANGE;
            case token_kind_t::left_brace:
                return ends & ENDS_BODY;
            case token_kind_t::keyword_then:
                return ends & ENDS_THEN;
            case token_kind_t::keyword_by:
                return ends & ENDS_BY;
            case token_kind_t::equal:
            case token_kind_t::colon_equal:
            case token_kind_t::plus_equal:
            case token_kind_t::minus_equal:
            case token_kind_t::star_equal:
            case token_kind_t::slash_equal:
            case token_kind_t::percent_equal:
            case token_kind_t::ampersand_equal:
            case token_kind_t::bar_equal:
            case token_kind_t::caret_equal:
            case token_kind_t::shift_left_equal:
            case token_kind_t::shift_right_equal:
            case token_kind_t::plus_plus:
            case token_kind_t::minus_minus:
                return ends & ENDS_ASSIGN;
            default:
                return false;
            }
        }

        // What may follow the expression about to be parsed, as `_ternary_ends` reads it; the old set, to restore.
        static uint32_t _follow(_parser_t *parser, uint32_t ends)
        {
            uint32_t outer = parser->ends;
            parser->ends = ends;
            return outer;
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
                uint32_t outer = _follow(parser, ENDS_THEN);
                _pend(parser, _part_expression(parser));
                parser->ends = outer;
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

        // `and`, `or` or `not` as an operator (E0313), with the plain replacement as its fix. This and the other
        // reports of a diagnostic are kept out of line, so their locals take no room in the descent's frames (R4).
        PYCO_SCRIPT_NOINLINE static void _word(_parser_t *parser, uint32_t token, core::string_view_t replacement)
        {
            diagnostics::report(parser->diagnostics, code_t::e0313, range(parser->tokens[token]), _text(parser, token));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write the operator"));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[token]), replacement);
        }

        // `not` before `operand` (E0313): its fix writes `!`, around the operand when that holds an operator.
        PYCO_SCRIPT_NOINLINE static void _not_word(_parser_t *parser, uint32_t token, uint32_t operand, bool parenthesized)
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

        // An operand of `&&` and `||`: a comparison, or `not` and one. E0313 reads `not` as `!` over all up to the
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

        static bool _logic_follows(_parser_t *parser)
        {
            if (parser->skipping || !_operator_continues(parser))
            {
                return false;
            }
            token_kind_t current = _kind(parser);
            return current == token_kind_t::and_and || current == token_kind_t::bar_bar || current == token_kind_t::keyword_and || current == token_kind_t::keyword_or;
        }

        // Two or more operands of one `&&` group, waiting from `mark` with each `&&`'s token between them, become one
        // `and` node in their place.
        static void _close_group(_parser_t *parser, uint32_t mark)
        {
            uint32_t waiting = parser->pending.count - mark;
            if (waiting < 3 || parser->skipping)
            {
                return;
            }
            uint32_t first_token = _first_token(parser, parser->pending.data[mark]);
            uint32_t last_token = _last_token(parser, parser->pending.data[mark + waiting - 1]);
            _pend(parser, _operator_list(parser, node_kind_t::logic_and, mark, first_token, last_token));
        }

        static void _meeting(_parser_t *parser, uint32_t chain, uint32_t meeting);
        static void _second_error_type(_parser_t *parser, uint32_t token);

        // Whether the `or`s just read, and the operands from `mark` they join, are a result type where a type sits in
        // the expression (_type_site_t): every operand is a type's shape, and what follows is what only a type could be
        // followed by there.
        static bool _joins_types(_parser_t *parser, uint32_t mark)
        {
            for (uint32_t index = mark; index < parser->pending.count; index += 2)
            {
                if (!_type_shaped(parser, parser->pending.data[index]))
                {
                    return false;
                }
            }
            switch (parser->type_site.place)
            {
            case _type_place_t::item:
                return _kind(parser) == token_kind_t::right_bracket || _kind(parser) == token_kind_t::comma;
            case _type_place_t::key:
                return _kind(parser) == token_kind_t::colon;
            case _type_place_t::value:
                return _kind(parser) == token_kind_t::right_bracket;
            case _type_place_t::definition:
                return _line_ends(parser) || _kind(parser) == token_kind_t::equal || _kind(parser) == token_kind_t::right_brace || _kind(parser) == token_kind_t::semicolon;
            case _type_place_t::none:
                return false;
            }
            return false;
        }

        // A chain of `&&`, or of `||`, of comparisons. Mixing the two needs parentheses: the tree reads `&&` within
        // `||`, as C and the languages with `and` and `or` both do, and the operator where they first meet reports it
        // with the parentheses as its fix: E0313 when it is a word, E0312 when it is a symbol. Every other word is an
        // E0313 of its own, with the plain replacement. Where a type sits in the expression, `T or E` is first read
        // as far as its `or`s go, and is a result type when _joins_types says so, its second error type E0810.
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
            if (parser->skipping)
            {
                return _drop(parser, mark); // refused, so nothing waits to be read (AQ643)
            }
            uint32_t meeting = UINT32_MAX; // the operator where `&&` and `||` first meet
            bool seen_and = false;
            bool seen_or = false;
            if (parser->type_site.place != _type_place_t::none && parser->type_site.level == parser->level && _kind(parser) == token_kind_t::keyword_or && _type_shaped(parser, first))
            {
                while (_logic_follows(parser) && _kind(parser) == token_kind_t::keyword_or && _type_shaped(parser, parser->pending.data[parser->pending.count - 1]))
                {
                    _pend(parser, parser->at);
                    _advance(parser);
                    _pend(parser, _logic_operand(parser));
                    if (parser->skipping)
                    {
                        return _drop(parser, mark);
                    }
                }
                if (_joins_types(parser, mark))
                {
                    // The types at the even places, each `or`'s token between them.
                    uint32_t success = parser->pending.data[mark];
                    uint32_t error = parser->pending.data[mark + 2];
                    _as_type(parser, success);
                    _as_type(parser, error);
                    uint32_t last = _previous(parser);
                    if (parser->pending.count - mark > 3)
                    {
                        last = parser->pending.data[mark + 3] - 1;
                        _second_error_type(parser, last + 1);
                    }
                    _drop(parser, mark);
                    // Its sides may be values, which the checker tells (E0313).
                    return _node(parser, node_kind_t::result_type, first_token, last, success, error, NODE_JOINED);
                }
                // An expression after all: each `or` is the word E0313 replaces, closing a group of one.
                for (uint32_t index = mark + 1; index < parser->pending.count; index += 2)
                {
                    _word(parser, parser->pending.data[index], core::text("||"));
                }
                seen_or = true;
                group_mark = parser->pending.count - 1;
            }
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
                }
                _pend(parser, operator_token);
                if (!is_and)
                {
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
            if (parser->skipping)
            {
                return _drop(parser, mark); // its group refused as it was put back
            }
            uint32_t chain = 0;
            if (seen_or)
            {
                chain = _operator_list(parser, node_kind_t::logic_or, mark, first_token, _previous(parser));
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

        // Where `&&` and `||` first meet in `chain`: E0313 when the operator there is a word, E0312 when it is a
        // symbol, with the parentheses around each `&&` group as its fix.
        PYCO_SCRIPT_NOINLINE static void _meeting(_parser_t *parser, uint32_t chain, uint32_t meeting)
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

        static bool _comparison_follows(_parser_t *parser)
        {
            if (parser->skipping || !_operator_continues(parser))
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

        // Whether a node holds a call, `await` or `async`, which E0311's fix would run twice (R14), in `holds`. The
        // walk keeps its own stack, so a deep operand costs no recursion. False when the stack's allocator refused: the
        // caller refuses the parse, never taking the refusal for a call (AQ34).
        [[nodiscard]] static bool _holds_call(_parser_t *parser, uint32_t node, bool *holds)
        {
            core::array_t<uint32_t> waiting = {.allocator = parser->tree->allocator};
            bool kept = core::push(&waiting, node);
            *holds = false;
            while (kept && !*holds && waiting.count)
            {
                uint32_t next = waiting.data[--waiting.count];
                node_kind_t made = _kind_of(parser, next);
                *holds = made == node_kind_t::arguments || made == node_kind_t::await || made == node_kind_t::start;
                for (uint32_t index = 0; index < child_count(parser->tree, next) && !*holds && kept; index++)
                {
                    kept = core::push(&waiting, child(parser->tree, next, index));
                }
            }
            core::destroy(&waiting);
            return kept;
        }

        // Comparisons in a row (E0311), waiting from `mark` as operands with each operator's token between them:
        // reported at the second operator, with a fix that joins them with `&&` (machine unless a middle operand would
        // then run twice), and read as an error node, since the fix's tree would hold its middle operands twice.
        PYCO_SCRIPT_NOINLINE static uint32_t _chained_comparison(_parser_t *parser, uint32_t mark)
        {
            uint32_t count = (parser->pending.count - mark + 1) / 2;
            const uint32_t *waiting = parser->pending.data + mark;
            uint32_t first_token = _first_token(parser, waiting[0]);
            uint32_t last_token = _last_token(parser, waiting[2 * (count - 1)]);
            bool calls = false;
            core::string_builder_t joined = {.bytes = {.allocator = parser->tree->allocator}};
            bool built = true;
            for (uint32_t index = 0; index + 1 < count; index++)
            {
                uint32_t operand = waiting[2 * index];
                uint32_t next = waiting[2 * index + 2];
                bool holds = false;
                if (index > 0)
                {
                    built = built && _holds_call(parser, operand, &holds) && core::append(&joined, core::text(" && "));
                    calls = calls || holds;
                }
                uint32_t operator_token = waiting[2 * index + 1];
                built = built && core::append(&joined, source::text(parser->registry, range(parser->tree, operand)));
                built = built && core::append_byte(&joined, ' ') && core::append(&joined, _text(parser, operator_token)) && core::append_byte(&joined, ' ');
                built = built && core::append(&joined, source::text(parser->registry, range(parser->tree, next)));
            }
            uint32_t second_operator = waiting[3];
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

        static uint32_t _patterns(_parser_t *parser);

        // One comparison of two operands, which don't chain (E0311), or a value's test against a pattern, `value is
        // pattern` (07), at the comparisons' level, the pattern at the operator's.
        static uint32_t _comparison(_parser_t *parser)
        {
            uint32_t left = _fallback(parser);
            if (!parser->skipping && _kind(parser) == token_kind_t::keyword_is && _operator_continues(parser))
            {
                _advance(parser);
                uint32_t pattern = _patterns(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::is_test, _first_token(parser, left), _previous(parser), left, pattern);
            }
            if (!_comparison_follows(parser))
            {
                return left;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, left);
            while (_comparison_follows(parser))
            {
                _pend(parser, parser->at);
                _advance(parser);
                _pend(parser, _fallback(parser));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            // Two operands and their operator, or more in a row.
            if (parser->pending.count - mark > 3)
            {
                return _chained_comparison(parser, mark);
            }
            uint32_t right = parser->pending.data[mark + 2];
            return _operator_list(parser, node_kind_t::comparison, mark, _first_token(parser, left), _last_token(parser, right));
        }

        static uint32_t _operand(_parser_t *parser);

        static bool _fallback_follows(_parser_t *parser)
        {
            return !parser->skipping && _kind(parser) == token_kind_t::question_question && _operator_continues(parser);
        }

        // `a ?? b ?? c`, one chain, which groups to the right.
        static uint32_t _fallback(_parser_t *parser)
        {
            uint32_t first = _operand(parser);
            if (!_fallback_follows(parser))
            {
                return first;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, first);
            while (_fallback_follows(parser))
            {
                _pend(parser, parser->at);
                _advance(parser);
                _pend(parser, _operand(parser));
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _operator_list(parser, node_kind_t::fallback, mark, _first_token(parser, first), _previous(parser));
        }

        // ---- an operand's operators ---------------------------------------------------------------------------------

        // The tier of an operand's operator, as tightly as C binds it (03's arithmetic, bitwise operators and shifts),
        // or 0 for any other token. Pyco Script relates arithmetic's two tiers and nothing else, so a mix is E0312, and
        // the tree reads it as C does, which is what its fix writes. `**` reads as multiplication's tier, for its
        // E0314.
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
                operand = _operator_list(parser, _tier_kind(chain.tier), chain.mark, chain.first_token, _previous(parser));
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
                uint32_t tier = _tier(_kind(parser));
                tier = tier && _operator_continues(parser) ? tier : 0;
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
                _pend(parser, parser->at);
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
        PYCO_SCRIPT_NOINLINE static void _check_mix(_parser_t *parser, uint32_t node)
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

        PYCO_SCRIPT_NOINLINE static uint32_t _power(_parser_t *parser, uint32_t node, uint32_t power)
        {
            diagnostics::report(parser->diagnostics, code_t::e0314, range(parser->tokens[power]));
            diagnostics::note(parser->diagnostics, core::text("Pyco Script has no power operator: `math.pow(x, y)` raises a float to a power."));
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

        // `++` or `--` before its operand (E0414), whose fix puts it after. Where a value is used it reads as the
        // operand alone; a statement that begins with one reads it as its increment (_statement).
        PYCO_SCRIPT_NOINLINE static void _prefix_written(_parser_t *parser, uint32_t token, uint32_t operand)
        {
            source::range_t spanned = range(parser->tree, operand);
            diagnostics::report(parser->diagnostics, code_t::e0414, range(parser->tokens[token]), _text(parser, token));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("put the operator after its operand"));
            diagnostics::edit(parser->diagnostics, {.start = parser->tokens[token].start, .end = spanned.start}, {});
            diagnostics::edit(parser->diagnostics, {.start = spanned.end, .end = spanned.end}, _text(parser, token));
        }

        // `-`, `!`, `~`, `await` and `try` before an operand, which is one level below (R11). `not` here, where no
        // `and` or `or` can follow it inside its operand, is E0313 read as `!`, and `++` and `--` are E0414.
        static uint32_t _unary(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            token_kind_t current = _kind(parser);
            node_kind_t made = node_kind_t::unary;
            if (current == token_kind_t::plus_plus || current == token_kind_t::minus_minus)
            {
                _advance(parser);
                if (!_enter(parser))
                {
                    return 0;
                }
                uint32_t operand = _unary(parser);
                _leave(parser);
                if (!parser->skipping)
                {
                    _prefix_written(parser, first_token, operand);
                }
                return parser->skipping ? 0 : operand;
            }
            if (current == token_kind_t::keyword_await)
            {
                made = node_kind_t::await;
            }
            else if (current == token_kind_t::keyword_try)
            {
                made = node_kind_t::try_expression;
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

        // `..`, which says neither which end is in (E0410): both fixes, manual, since only the author knows.
        PYCO_SCRIPT_NOINLINE static void _dot_dot(_parser_t *parser, uint32_t token)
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
            uint32_t outer = _follow(parser, ENDS_BRACKET | ENDS_COMMA | ENDS_RANGE);
            _type_site_t site = parser->type_site;
            parser->type_site = {.place = _type_place_t::item, .level = parser->level + 1};
            uint32_t item = _part_expression(parser);
            parser->type_site = site;
            if (parser->skipping)
            {
                return 0;
            }
            if (_is_range(_kind(parser)))
            {
                uint32_t operator_token = parser->at;
                token_kind_t written = _kind(parser);
                _advance(parser);
                parser->ends = ENDS_BRACKET;
                uint32_t last = _part_expression(parser);
                parser->ends = outer;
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
                parser->type_site = {.place = _type_place_t::item, .level = parser->level + 1};
                uint32_t next = _part_expression(parser);
                parser->type_site = site;
                if (!parser->skipping && !_type_shaped(parser, next))
                {
                    _expected_at(parser, item_token, core::text("a type"));
                }
                _pend(parser, next);
            }
            parser->ends = outer;
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            for (uint32_t index = mark; parser->pending.count - mark > 1 && index < parser->pending.count; index++)
            {
                _as_type(parser, parser->pending.data[index]); // several items: type arguments, so types
            }
            return _list(parser, node_kind_t::bracket, mark, first_token, _previous(parser));
        }

        // `name = value` as an argument (E0517), from `first_token` to here.
        PYCO_SCRIPT_NOINLINE static void _named_argument(_parser_t *parser, uint32_t first_token)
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
            uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_PARENTHESIS);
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
            parser->ends = outer;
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
            uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_BRACE);
            while (!parser->skipping && _kind(parser) != token_kind_t::right_brace)
            {
                _pend(parser, _field_value(parser));
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            parser->ends = outer;
            if (!_expect(parser, token_kind_t::right_brace))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::struct_literal, mark, first_token, _previous(parser));
        }

        // Whether the statement ends after the `++` or `--` at the current token: the increment is then the statement's
        // own (04), and anywhere else it is E0415. A line break ends it whatever follows, a block statement's `{` on
        // the next line included (01, AQ371); a C-style `for`'s step (E0411) ends at the body's `{` on its own line.
        static bool _increment_ends_statement(const _parser_t *parser)
        {
            const token_t &next = parser->tokens[parser->at + 1];
            token_kind_t after = kind(next);
            if (next.flags & TOKEN_LINE_BREAK_BEFORE)
            {
                return true;
            }
            if (after == token_kind_t::left_brace)
            {
                return parser->header == parser->brackets + 1;
            }
            return after == token_kind_t::end || after == token_kind_t::right_brace || after == token_kind_t::semicolon;
        }

        // `++` or `--` after an operand where a value is used (E0415), from `first_token` through the operator: read as
        // the operand alone.
        PYCO_SCRIPT_NOINLINE static void _increment_as_value(_parser_t *parser, uint32_t first_token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0415, _span(parser, first_token, parser->at), _text(parser, parser->at));
            _advance(parser);
        }

        // Whether the `{` at the current token, in a header, begins a struct literal after all (E0612): one
        // that names a field, or `{}` with the body's `{` after it on its line. A block never begins with `.name =`.
        static bool _literal_in_header(const _parser_t *parser)
        {
            if (_kind_ahead(parser, 1) == token_kind_t::dot)
            {
                return _kind_ahead(parser, 2) == token_kind_t::identifier && _kind_ahead(parser, 3) == token_kind_t::equal;
            }
            return _kind_ahead(parser, 1) == token_kind_t::right_brace && _kind_ahead(parser, 2) == token_kind_t::left_brace && !(parser->tokens[parser->at + 2].flags & TOKEN_LINE_BREAK_BEFORE);
        }

        // A struct literal in a header without parentheses (E0612), whose fix adds them.
        PYCO_SCRIPT_NOINLINE static void _literal_needs_parentheses(_parser_t *parser, uint32_t literal)
        {
            source::range_t spanned = range(parser->tree, literal);
            diagnostics::report(parser->diagnostics, code_t::e0612, spanned);
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write the literal in parentheses"));
            diagnostics::edit(parser->diagnostics, {.start = spanned.start, .end = spanned.start}, core::text("("));
            diagnostics::edit(parser->diagnostics, {.start = spanned.end, .end = spanned.end}, core::text(")"));
        }

        // An operand and its suffixes, one chain (R2), at the operand's level (R11). A `{` on the line of something
        // type-shaped begins its literal (R8), and the chain goes on after it: `point{}.x`. In a header, outside the
        // brackets the header opens, `{` begins the body instead (R8), unless it is plainly a literal (E0612). `++` and
        // `--` after it are left to the statement when they end it, and are E0415 anywhere else.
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
                    bool in_header = parser->header == parser->brackets + 1;
                    if (in_header && !_literal_in_header(parser))
                    {
                        return type;
                    }
                    _as_type(parser, type);
                    uint32_t literal = _struct_literal(parser, type);
                    if (in_header && !parser->skipping)
                    {
                        _literal_needs_parentheses(parser, literal);
                    }
                    _pend(parser, literal);
                }
                else if (current == token_kind_t::plus_plus || current == token_kind_t::minus_minus)
                {
                    if (first_token == parser->statement && _increment_ends_statement(parser))
                    {
                        break;
                    }
                    _increment_as_value(parser, first_token);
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
            uint32_t outer = _follow(parser, ENDS_PARENTHESIS);
            uint32_t inner = _part_expression(parser);
            parser->ends = outer;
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
            uint32_t errors = diagnostics::errors_reported(parser->diagnostics);
            _advance(parser);
            parser->brackets++;
            uint32_t mark = _mark(parser);
            if (_kind(parser) == token_kind_t::right_bracket)
            {
                _advance(parser);
                parser->brackets--;
                if (_same_line(parser) && _begins_type(_kind(parser)))
                {
                    uint32_t element = _part_type_operand(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::array_type, first_token, _previous(parser), element, 0);
                }
                return _list(parser, node_kind_t::array_literal, mark, first_token, _previous(parser));
            }
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_BRACKET | ENDS_COLON);
            _type_site_t site = parser->type_site;
            parser->type_site = {.place = _type_place_t::key, .level = parser->level};
            uint32_t key = _expression(parser);
            parser->type_site = site;
            parser->ends = ENDS_COMMA | ENDS_BRACKET;
            if (!parser->skipping && _kind(parser) == token_kind_t::colon)
            {
                _advance(parser);
                parser->type_site = {.place = _type_shaped(parser, key) ? _type_place_t::value : _type_place_t::none, .level = parser->level};
                uint32_t value = _expression(parser);
                parser->type_site = site;
                _leave(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                if (_kind(parser) == token_kind_t::right_bracket && _kind_ahead(parser, 1) == token_kind_t::left_brace && !(parser->tokens[parser->at + 1].flags & TOKEN_LINE_BREAK_BEFORE) && _type_shaped(parser, key) && _type_shaped(parser, value))
                {
                    _as_type(parser, key);
                    _as_type(parser, value);
                    parser->ends = outer;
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
                    parser->ends = ENDS_COLON;
                    uint32_t entry_key = _expression(parser);
                    parser->ends = ENDS_COMMA | ENDS_BRACKET;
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
                parser->ends = outer;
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
                parser->ends = outer;
                _advance(parser);
                parser->brackets--;
                if (_same_line(parser) && _begins_type(_kind(parser)))
                {
                    uint32_t element = _part_type_operand(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::fixed_array_type, first_token, _previous(parser), _marked(parser, key, first_token, errors), element);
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
            parser->ends = outer;
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::array_literal, mark, first_token, _previous(parser));
        }

        static uint32_t _function_type(_parser_t *parser, uint8_t flags);
        static uint32_t _error_type(_parser_t *parser, uint32_t *last);
        static uint32_t _results(_parser_t *parser);
        static bool _results_follow(const _parser_t *parser);
        static void _annotations(_parser_t *parser);
        static void _misplaced_annotations(_parser_t *parser, uint32_t mark);
        static void _stray_annotations(_parser_t *parser);
        static uint32_t _part_block(_parser_t *parser);
        static uint32_t _statement(_parser_t *parser);
        static bool _starts_line_of_its_own(const _parser_t *parser);

        // ---- signatures (05, 12) ------------------------------------------------------------------------------------

        // `name: type`, another language's spelling of a parameter (E0519): the fix removes the colon.
        PYCO_SCRIPT_NOINLINE static void _colon_parameter(_parser_t *parser)
        {
            source::range_t colon = range(_token(parser));
            diagnostics::report(parser->diagnostics, code_t::e0519, colon);
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove the colon"));
            diagnostics::edit(parser->diagnostics, colon, {});
        }

        // A parameter's default value (E0516), from its `=` to here: read as absent.
        PYCO_SCRIPT_NOINLINE static void _default_value(_parser_t *parser, uint32_t first_token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0516, _span(parser, first_token, _previous(parser)));
        }

        // Whether the `[` at `open`, after a parameter's name, begins the parameter's type rather than type arguments
        // of a type the name would then be: `[]T`, a map type `[K: V]`, or `[N]` with a type after it, `[4]int`. Type
        // arguments are never empty, hold no `:` of their own, and end the entry.
        static bool _bracket_begins_type(const _parser_t *parser, uint32_t open)
        {
            if (kind(parser->tokens[open + 1]) == token_kind_t::right_bracket)
            {
                return true;
            }
            uint32_t depth = 0;
            for (uint32_t at = open; at < parser->last; at++)
            {
                token_kind_t current = kind(parser->tokens[at]);
                if (current == token_kind_t::left_bracket || current == token_kind_t::left_parenthesis)
                {
                    depth++;
                }
                else if (current == token_kind_t::right_bracket || current == token_kind_t::right_parenthesis)
                {
                    depth--;
                    if (depth == 0)
                    {
                        return _begins_type(kind(parser->tokens[at + 1]));
                    }
                }
                else if (current == token_kind_t::colon && depth == 1)
                {
                    return true;
                }
            }
            return false;
        }

        // One entry of a parameter list, in the one form a function's list and a function type's share: its
        // annotations, a mode, then a name and a type, or a type alone. Which it must be, the `{` after the signature
        // says (R8): _named_parameters and _parameter_types check it. E0519's colon and E0516's default are reported
        // here and read as absent.
        static uint32_t _parameter(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _annotations(parser);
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
            bool named = _kind(parser) == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::left_bracket && _bracket_begins_type(parser, parser->at + 1);
            uint32_t first = named ? _leaf(parser, node_kind_t::name) : _type(parser);
            if (!parser->skipping && _kind(parser) == token_kind_t::colon && _kind_of(parser, first) == node_kind_t::name)
            {
                _colon_parameter(parser);
                _advance(parser);
            }
            _pend(parser, first);
            if (!parser->skipping && _kind(parser) == token_kind_t::at)
            {
                _stray_annotations(parser);
            }
            if (!parser->skipping && _begins_type(_kind(parser)))
            {
                _pend(parser, _type(parser));
            }
            if (!parser->skipping && _kind(parser) == token_kind_t::equal)
            {
                uint32_t default_token = parser->at;
                _advance(parser);
                uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_PARENTHESIS);
                _expression(parser);
                parser->ends = outer;
                if (!parser->skipping)
                {
                    _default_value(parser, default_token);
                }
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::parameter, mark, first_token, _previous(parser), flags);
        }

        // `( parameter, ... )`, its entries at its own level, as a declaration's parts are (grammar.md "Nesting"); the
        // line endings inside are whitespace.
        static uint32_t _parameter_list(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            if (!_expect(parser, token_kind_t::left_parenthesis))
            {
                return 0;
            }
            parser->brackets++;
            uint32_t mark = _mark(parser);
            while (!parser->skipping && _kind(parser) != token_kind_t::right_parenthesis)
            {
                _pend(parser, _parameter(parser));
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
            return _list(parser, node_kind_t::parameters, mark, first_token, _previous(parser));
        }

        // `->` before a result type (E0518): the fix removes it, and the space after it.
        PYCO_SCRIPT_NOINLINE static void _arrow_before_results(_parser_t *parser)
        {
            diagnostics::report(parser->diagnostics, code_t::e0518, range(_token(parser)));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove the arrow"));
            diagnostics::edit(parser->diagnostics, {.start = _token(parser).start, .end = parser->tokens[parser->at + 1].start}, {});
        }

        // A signature's results when written, after E0518's `->` too, or 0.
        static uint32_t _signature_results(_parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::at)
            {
                _stray_annotations(parser);
            }
            if (_kind(parser) == token_kind_t::arrow && _same_line(parser))
            {
                _arrow_before_results(parser);
                _advance(parser);
                return _results(parser);
            }
            return _results_follow(parser) ? _results(parser) : 0;
        }

        // A signature's parameters and results, each one level below it (grammar.md "Nesting"): the list, whose
        // entries are at its level, and each result type, as _results reads them.
        static void _signature_parts(_parser_t *parser, uint32_t *parameters, uint32_t *results)
        {
            *parameters = 0;
            *results = 0;
            if (_enter(parser))
            {
                *parameters = _parameter_list(parser);
                _leave(parser);
            }
            if (!parser->skipping)
            {
                *results = _signature_results(parser);
            }
        }

        // A parameter without a type (E0513), at its name: read as one whose type is unknown.
        PYCO_SCRIPT_NOINLINE static void _untyped_parameter(_parser_t *parser, uint32_t name)
        {
            diagnostics::report(parser->diagnostics, code_t::e0513, range(parser->tree, name));
        }

        // A function's parameters name each one (05): an entry of one part is E0513 at it, and one whose first part
        // is not a name is E0121.
        static void _named_parameters(_parser_t *parser, uint32_t parameters)
        {
            for (uint32_t index = 0; index < child_count(parser->tree, parameters) && !parser->skipping; index++)
            {
                uint32_t parameter = child(parser->tree, parameters, index);
                uint32_t part = past_annotations(parser->tree, parameter);
                uint32_t name = child(parser->tree, parameter, part);
                if (_kind_of(parser, name) != node_kind_t::name)
                {
                    _expected_at(parser, _first_token(parser, name), core::text("a parameter's name"));
                }
                else if (part + 1 == child_count(parser->tree, parameter))
                {
                    _untyped_parameter(parser, name);
                }
            }
        }

        // An annotation of each parameter of a list that no host can read, an inline function's (19, E1910).
        static void _unread_annotations(_parser_t *parser, uint32_t parameters)
        {
            for (uint32_t index = 0; index < child_count(parser->tree, parameters) && !parser->skipping; index++)
            {
                const uint32_t parameter = child(parser->tree, parameters, index);
                const uint32_t past = past_annotations(parser->tree, parameter);
                for (uint32_t at = 0; at < past; at++)
                {
                    diagnostics::report(parser->diagnostics, code_t::e1910, range(parser->tree, child(parser->tree, parameter, at)));
                }
            }
        }

        // Annotations before what is no declaration, a type, a value, a result or a type parameter (19, E1910): each
        // reported, and the parser goes on past them. One on the next line belongs to what stands there.
        PYCO_SCRIPT_NOINLINE static void _stray_annotations(_parser_t *parser)
        {
            if (_line_ends(parser))
            {
                return;
            }
            const uint32_t mark = _mark(parser);
            _annotations(parser);
            if (!parser->skipping)
            {
                _misplaced_annotations(parser, mark);
            }
        }

        // A function type's parameters are types alone (12). Each entry's type waits in `pending`, in a parameter_type
        // when it has a mode, as _function_type builds them; an entry with a name is E0121, and one with an annotation
        // E1910 at it.
        static void _parameter_types(_parser_t *parser, uint32_t parameters)
        {
            for (uint32_t index = 0; index < child_count(parser->tree, parameters) && !parser->skipping; index++)
            {
                uint32_t parameter = child(parser->tree, parameters, index);
                uint32_t past = past_annotations(parser->tree, parameter);
                uint32_t first = child(parser->tree, parameter, past);
                if (child_count(parser->tree, parameter) > past + 1)
                {
                    _expected_at(parser, _first_token(parser, child(parser->tree, parameter, past + 1)), core::text("`,` or `)`"));
                    return;
                }
                uint8_t flags = parser->tree->nodes.data[parameter].flags;
                _pend(parser, flags ? _node(parser, node_kind_t::parameter_type, _first_token(parser, parameter), _last_token(parser, parameter), first, 0, flags) : first);
            }
        }

        // Whether the current token is `fn`, `func`, `fun` or `def` where `function` goes (E0520): followed by `(`, its
        // matching `)`, and then a `{`, `->` or a type on that line, since `fn(x)` may be a call of a user's `fn`. In a
        // header a `{` opens the body (R8), so there only `->` or a type does: `if fn(ready) {` is a call (R18).
        static bool _misspelled_function(const _parser_t *parser)
        {
            if (_kind(parser) != token_kind_t::identifier || _kind_ahead(parser, 1) != token_kind_t::left_parenthesis)
            {
                return false;
            }
            core::string_view_t word = _text(parser, parser->at);
            if (!core::equal(word, core::text("fn")) && !core::equal(word, core::text("func")) && !core::equal(word, core::text("fun")) && !core::equal(word, core::text("def")))
            {
                return false;
            }
            uint32_t depth = 0;
            uint32_t at = parser->at + 1;
            for (; at < parser->last; at++)
            {
                token_kind_t current = kind(parser->tokens[at]);
                depth += current == token_kind_t::left_parenthesis ? 1 : 0;
                depth -= current == token_kind_t::right_parenthesis ? 1 : 0;
                if (depth == 0)
                {
                    break;
                }
            }
            if (at >= parser->last || (parser->tokens[at + 1].flags & TOKEN_LINE_BREAK_BEFORE))
            {
                return false;
            }
            token_kind_t after = kind(parser->tokens[at + 1]);
            if (after == token_kind_t::left_brace)
            {
                return parser->header != parser->brackets + 1;
            }
            return after == token_kind_t::arrow || (after != token_kind_t::keyword_async && after != token_kind_t::left_parenthesis && _begins_type(after));
        }

        // `fn` and its kin in place of `function` (E0520), whose fix writes `function`.
        PYCO_SCRIPT_NOINLINE static void _misspelled(_parser_t *parser)
        {
            source::range_t word = range(_token(parser));
            diagnostics::report(parser->diagnostics, code_t::e0520, word, _text(parser, parser->at));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write `function`"));
            diagnostics::edit(parser->diagnostics, word, core::text("function"));
        }

        // The `function` of a signature, after `async` when `flags` says, or E0520's spelling of it.
        static void _function_word(_parser_t *parser, uint8_t flags)
        {
            if (flags & NODE_ASYNC)
            {
                _advance(parser);
            }
            if (_kind(parser) == token_kind_t::identifier)
            {
                _misspelled(parser);
            }
            _advance(parser);
        }

        // Whether a block follows the signature just read: a `{` on its line, or on the next, which is E0124's place.
        static bool _body_follows(const _parser_t *parser)
        {
            if (_kind(parser) != token_kind_t::left_brace)
            {
                return false;
            }
            uint32_t line = source::line_of(parser->registry, _token(parser).start);
            return line <= source::line_of(parser->registry, range(parser->tokens[parser->at - 1]).end) + 1;
        }

        // The function type of a signature whose parameters and results were read: its entries become types (12).
        static uint32_t _signature_type(_parser_t *parser, uint32_t first_token, uint32_t parameters, uint32_t results, uint8_t flags)
        {
            uint32_t mark = _mark(parser);
            _unread_annotations(parser, parameters);
            _parameter_types(parser, parameters);
            if (results)
            {
                _pend(parser, results);
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::function_type, mark, first_token, _previous(parser), flags);
        }

        // `function` at an operand, and `async function` (R8): an inline function when a block follows its signature
        // (12), its parameters, results and block one level below (R11), and a function type otherwise. An inline
        // function is never async, nor generic.
        static uint32_t _function_operand(_parser_t *parser, uint8_t flags)
        {
            uint32_t first_token = parser->at;
            _function_word(parser, flags);
            uint32_t parameters = 0;
            uint32_t results = 0;
            _signature_parts(parser, &parameters, &results);
            if (parser->skipping)
            {
                return 0;
            }
            if (!_body_follows(parser))
            {
                return _signature_type(parser, first_token, parameters, results, flags);
            }
            if (flags & NODE_ASYNC)
            {
                return _expected(parser, core::text("the end of the function type"));
            }
            _named_parameters(parser, parameters);
            _unread_annotations(parser, parameters);
            uint32_t block = _part_block(parser);
            if (parser->skipping)
            {
                return 0;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, parameters);
            if (results)
            {
                _pend(parser, results);
            }
            _pend(parser, block);
            return _list(parser, node_kind_t::inline_function, mark, first_token, _previous(parser));
        }

        // ---- `async`, `emit` and `match` ----------------------------------------------------------------------------

        // `async` or `emit` before an operand that is no call (E0121), reported over that operand.
        PYCO_SCRIPT_NOINLINE static uint32_t _not_a_call(_parser_t *parser, uint32_t operand)
        {
            uint32_t first_token = _first_token(parser, operand);
            diagnostics::report(parser->diagnostics, code_t::e0121, _span(parser, first_token, _last_token(parser, operand)), core::text("a call"), token_spelling(kind(parser->tokens[first_token])));
            parser->skipping = true;
            return 0;
        }

        // The call after `async` or `emit`, one level below it (R11), as a node of `made`: the longest postfix there,
        // whose last part must be its arguments (grammar.md "Ambiguities").
        static uint32_t _call_after(_parser_t *parser, node_kind_t made)
        {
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
            return _node(parser, made, first_token, _previous(parser), call, 0);
        }

        // `async` and the call it starts. `async[...]` is a task type, and `async function` a function type, which
        // E2311 refuses (the checker's).
        static uint32_t _start(_parser_t *parser)
        {
            token_kind_t next = _kind_ahead(parser, 1);
            if (next == token_kind_t::left_bracket)
            {
                return _type_operand(parser);
            }
            if (next == token_kind_t::keyword_function)
            {
                return _function_operand(parser, NODE_ASYNC);
            }
            return _call_after(parser, node_kind_t::start);
        }

        // `->` or `:` in place of a match arm's `=>` (E0707), whose fix writes `=>`, with a space before it where `:`
        // touched the pattern.
        PYCO_SCRIPT_NOINLINE static void _arm_arrow(_parser_t *parser)
        {
            source::range_t written = range(_token(parser));
            bool touching = _end_of(parser, parser->at - 1)._value == written.start._value;
            diagnostics::report(parser->diagnostics, code_t::e0707, written);
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write `=>`"));
            diagnostics::edit(parser->diagnostics, written, touching ? core::text(" =>") : core::text("=>"));
        }

        // A constant of a pattern (07): `-` and an integer, an integer, a character, a string, `true` or `false`.
        static uint32_t _pattern_constant(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            switch (_kind(parser))
            {
            case token_kind_t::minus:
            {
                _advance(parser);
                if (_kind(parser) != token_kind_t::integer)
                {
                    return _expected(parser, core::text("an integer"));
                }
                uint32_t value = _leaf(parser, node_kind_t::integer);
                return _node(parser, node_kind_t::unary, first_token, _previous(parser), value, 0);
            }
            case token_kind_t::integer:
                return _leaf(parser, node_kind_t::integer);
            case token_kind_t::character:
                return _leaf(parser, node_kind_t::character);
            case token_kind_t::string:
                return _leaf(parser, node_kind_t::string);
            case token_kind_t::keyword_true:
            case token_kind_t::keyword_false:
                return _leaf(parser, node_kind_t::boolean);
            default:
                return _expected(parser, core::text("a pattern"));
            }
        }

        // A pattern (07), a match arm's or an `is`'s: `.case(bindings)`, `.case`, a constant, a range of constants, or
        // `_`. `..` there is E0410, as in an index.
        static uint32_t _pattern(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            if (_kind(parser) == token_kind_t::blank)
            {
                return _leaf(parser, node_kind_t::blank);
            }
            if (_kind(parser) == token_kind_t::dot)
            {
                _advance(parser);
                if (_kind(parser) != token_kind_t::identifier && _kind(parser) != token_kind_t::keyword_none)
                {
                    return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text("a case's name"));
                }
                _advance(parser);
                uint32_t mark = _mark(parser);
                if (_kind(parser) == token_kind_t::left_parenthesis)
                {
                    _advance(parser);
                    parser->brackets++;
                    uint32_t first = parser->at;
                    while (_listed(parser, first, token_kind_t::right_parenthesis))
                    {
                        if (_kind(parser) == token_kind_t::identifier)
                        {
                            _pend(parser, _leaf(parser, node_kind_t::name));
                        }
                        else if (_kind(parser) == token_kind_t::blank)
                        {
                            _pend(parser, _leaf(parser, node_kind_t::blank));
                        }
                        else
                        {
                            token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text("a name or `_`"));
                            break;
                        }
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
                }
                return _list(parser, node_kind_t::case_pattern, mark, first_token, _previous(parser));
            }
            uint32_t low = _pattern_constant(parser);
            if (parser->skipping || !_is_range(_kind(parser)))
            {
                return low;
            }
            uint32_t operator_token = parser->at;
            token_kind_t written = _kind(parser);
            _advance(parser);
            uint32_t high = _pattern_constant(parser);
            if (parser->skipping)
            {
                return 0;
            }
            if (written == token_kind_t::dot_dot)
            {
                _dot_dot(parser, operator_token);
                return _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
            }
            return _node(parser, node_kind_t::range_pattern, first_token, _previous(parser), low, high, written == token_kind_t::dot_dot_equal ? NODE_INCLUSIVE : 0);
        }

        // A pattern, or two or more joined by `|` (005/04 R15): an `alternatives` node of them, made only when a `|`
        // follows, so a single pattern's tree is as before. Patterns are literal constants, so `|` here is no bitwise
        // operator; a line ending in one goes on, as after any binary operator (01).
        static uint32_t _patterns(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t first = _pattern(parser);
            // A `|` beginning a line is E0122, as any operator's, and still joins (_operator_continues).
            if (parser->skipping || _kind(parser) != token_kind_t::bar || !_operator_continues(parser))
            {
                return first;
            }
            uint32_t mark = _mark(parser);
            _pend(parser, first);
            for (bool joined = true; !parser->skipping && joined; joined = _kind(parser) == token_kind_t::bar && _operator_continues(parser))
            {
                _advance(parser);
                uint32_t next = _pattern(parser);
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                _pend(parser, next);
            }
            return _list(parser, node_kind_t::alternatives, mark, first_token, _previous(parser));
        }

        // One arm: `pattern => result`, the result a block, or a statement, which an expression is (07). The arm is a
        // statement of the match's block, and its result begins a statement of its own, for `++` (_postfix).
        static uint32_t _arm(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t pattern = _patterns(parser);
            if (parser->skipping)
            {
                return 0;
            }
            token_kind_t written = _kind(parser);
            if (written == token_kind_t::arrow || written == token_kind_t::colon)
            {
                _arm_arrow(parser);
            }
            else if (written != token_kind_t::fat_arrow)
            {
                return _expected(parser, token_spelling(token_kind_t::fat_arrow));
            }
            _advance(parser);
            uint32_t result = 0;
            if (_kind(parser) == token_kind_t::left_brace)
            {
                result = _part_block(parser);
            }
            else if (_enter(parser))
            {
                uint32_t statement = parser->statement;
                parser->statement = parser->at;
                result = _statement(parser);
                parser->statement = statement;
                _leave(parser);
            }
            if (!parser->skipping && !result)
            {
                _expected(parser, core::text("an arm's result")); // annotations before nothing, E1910's, leave none
            }
            if (parser->skipping)
            {
                return 0;
            }
            return _node(parser, node_kind_t::match_arm, first_token, _previous(parser), pattern, result);
        }

        static uint32_t _header_expression(_parser_t *parser, uint32_t ends);
        static bool _block_brace(_parser_t *parser);
        typedef uint32_t (*_parse_t)(_parser_t *parser);
        static uint32_t _item(_parser_t *parser, _parse_t parse, bool in_block);

        // `match subject { arms }` (07): the subject is a header's (R8), and the body a block whose statements are the
        // arms, each on a line of its own and each one level below the match. An arm with an error is an error node of
        // its own (R3).
        static uint32_t _match(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `match`
            uint32_t mark = _mark(parser);
            _pend(parser, _header_expression(parser, 0));
            if (parser->skipping || !_block_brace(parser))
            {
                return _drop(parser, mark);
            }
            _advance(parser); // `{`
            uint32_t brackets = parser->brackets;
            uint32_t header = parser->header;
            uint32_t ends = parser->ends;
            parser->brackets = 0;
            parser->header = 0;
            parser->ends = ENDS_BRACE;
            while (!parser->refused && _kind(parser) != token_kind_t::right_brace && _kind(parser) != token_kind_t::end)
            {
                if (!_enter(parser))
                {
                    break;
                }
                uint32_t arm = _item(parser, _arm, true);
                _leave(parser);
                if (arm)
                {
                    _pend(parser, arm);
                }
            }
            parser->brackets = brackets;
            parser->header = header;
            parser->ends = ends;
            if (!_expect(parser, token_kind_t::right_brace))
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::match, mark, first_token, _previous(parser));
        }

        // An operand: a name, a literal, `this`, a bracket's or a parenthesis's contents, a type form, which only a
        // literal's `{` makes a value (E0607 otherwise, the checker's), `.name`, which E0702 refuses, `async`, `emit`
        // (E2005 here, the checker's), `match`, or an inline function. A line that begins a definition or a statement
        // which can't go on with an expression is no operand: it is E0121 here, and the item it begins is parsed as
        // its own (R3).
        static uint32_t _primary(_parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::at)
            {
                _stray_annotations(parser);
            }
            uint32_t first_token = parser->at;
            if (_starts_line_of_its_own(parser))
            {
                return _expected(parser, core::text("an expression"));
            }
            switch (_kind(parser))
            {
            case token_kind_t::identifier:
                if (_misspelled_function(parser))
                {
                    return _function_operand(parser, 0);
                }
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
                return _type_operand(parser);
            case token_kind_t::keyword_function:
                return _function_operand(parser, 0);
            case token_kind_t::keyword_async:
                return _start(parser);
            case token_kind_t::keyword_emit:
                return _call_after(parser, node_kind_t::emit);
            case token_kind_t::keyword_match:
                return _match(parser);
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
        PYCO_SCRIPT_NOINLINE static void _one_result_in_parentheses(_parser_t *parser, uint32_t opening, uint32_t closing)
        {
            diagnostics::report(parser->diagnostics, code_t::e0523, _span(parser, opening, closing));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove the parentheses"));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[opening]), core::text(""));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[closing]), core::text(""));
        }

        // A function type's results: one type, or two or more in parentheses, each one level below. One in parentheses
        // is E0523, read as the one type, but a result that an `or` follows.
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
            bool one = parser->pending.count - mark == 1;
            bool joined = _continues(parser, token_kind_t::keyword_or);
            // `(int or fault) or problem`: the parentheses group a result that is another's success (grammar.md
            // `type_operand`), so taking them away would leave another type (AQ533).
            bool grouped = one && joined && _kind_of(parser, parser->pending.data[mark]) == node_kind_t::result_type;
            if (one && !grouped)
            {
                _one_result_in_parentheses(parser, first_token, _previous(parser));
            }
            if (!joined)
            {
                return _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
            }
            // `(a, b) or e` (08): the results are the success of one result type, its error type one level below.
            uint32_t success = one ? parser->pending.data[mark] : _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
            _drop(parser, mark);
            uint32_t error = 0;
            uint32_t last = 0;
            if (_enter(parser))
            {
                error = _error_type(parser, &last);
                _leave(parser);
            }
            if (parser->skipping)
            {
                return 0;
            }
            _pend(parser, _node(parser, node_kind_t::result_type, first_token, last, success, error));
            return _list(parser, node_kind_t::results, mark, first_token, _previous(parser));
        }

        static bool _results_follow(const _parser_t *parser)
        {
            return _same_line(parser) && _begins_type(_kind(parser));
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

        // A type in parentheses, which groups it (08's `[](level or load_error)`), the type one level below. The
        // parentheses make no node of their own.
        static uint32_t _parenthesized_type(_parser_t *parser)
        {
            _advance(parser); // `(`
            parser->brackets++;
            uint32_t inner = _part_type(parser);
            if (!_expect(parser, token_kind_t::right_parenthesis))
            {
                return 0;
            }
            parser->brackets--;
            return inner;
        }

        // A type that `or` does not join (grammar.md `type_operand`), each of its parts one level below it. `??` is two
        // `?` (R8). What `?`, `[]` and `[N]` take is one, so they bind tighter than `or`: `?level or load_error`.
        static uint32_t _type_operand(_parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::at)
            {
                _stray_annotations(parser);
            }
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
                    uint32_t element = _part_type_operand(parser);
                    return parser->skipping ? 0 : _node(parser, node_kind_t::array_type, first_token, _previous(parser), element, 0);
                }
                uint32_t inside_token = parser->at;
                uint32_t errors = diagnostics::errors_reported(parser->diagnostics);
                uint32_t outer = _follow(parser, ENDS_BRACKET | ENDS_COLON);
                _type_site_t site = parser->type_site;
                parser->type_site = {.place = _type_place_t::key, .level = parser->level + 1};
                uint32_t inside = _part_expression(parser); // a fixed array's length, or a map's key type
                parser->type_site = site;
                parser->ends = outer;
                if (!parser->skipping && _kind(parser) == token_kind_t::colon)
                {
                    if (!_type_shaped(parser, inside))
                    {
                        return _expected_at(parser, inside_token, core::text("a type"));
                    }
                    _as_type(parser, inside);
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
                uint32_t element = _part_type_operand(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::fixed_array_type, first_token, _previous(parser), _marked(parser, inside, first_token, errors), element);
            }
            case token_kind_t::question:
            {
                _advance(parser);
                uint32_t inner = _part_type_operand(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner, 0);
            }
            case token_kind_t::question_question:
            {
                _advance(parser);
                if (!_enter(parser))
                {
                    return 0;
                }
                uint32_t inner = _part_type_operand(parser);
                _leave(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                uint32_t inner_optional = _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner, 0);
                return _node(parser, node_kind_t::optional_type, first_token, _previous(parser), inner_optional, 0);
            }
            case token_kind_t::left_parenthesis:
                return _parenthesized_type(parser);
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

        // A second error type and those after it, `a or b or c` (E0810), from the `or` at `token` to here: read as the
        // first two alone.
        PYCO_SCRIPT_NOINLINE static void _second_error_type(_parser_t *parser, uint32_t token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0810, _span(parser, token, _previous(parser)));
        }

        // What follows a result type's success: `or` and its error type, at the level it is read at, and in `last` the
        // token it ends at, a `)` that groups it included. A second error type and those after it are E0810, read and
        // dropped.
        static uint32_t _error_type(_parser_t *parser, uint32_t *last)
        {
            _advance(parser); // `or`
            uint32_t error = _type_operand(parser);
            *last = _previous(parser);
            if (!_continues(parser, token_kind_t::keyword_or))
            {
                return error;
            }
            uint32_t second = parser->at;
            while (_continues(parser, token_kind_t::keyword_or))
            {
                _advance(parser);
                _type_operand(parser);
            }
            if (parser->skipping)
            {
                return 0;
            }
            _second_error_type(parser, second);
            return error;
        }

        // A type (grammar.md `type`): a type operand, or a result type, `T or E` (08), its success and its error type
        // at its own level, as an operator's operands are. Its range is all of it: `(int or fault) or problem` from the
        // `(`, which has no node of its own.
        static uint32_t _type(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t success = _type_operand(parser);
            if (!_continues(parser, token_kind_t::keyword_or))
            {
                return success;
            }
            uint32_t last = 0;
            uint32_t error = _error_type(parser, &last);
            return parser->skipping ? 0 : _node(parser, node_kind_t::result_type, first_token, last, success, error);
        }

        // ---- annotations (19) ---------------------------------------------------------------------------------------

        // `@name()` (E1903), whose fix removes the parentheses.
        PYCO_SCRIPT_NOINLINE static void _empty_arguments(_parser_t *parser, uint32_t open)
        {
            source::range_t written = _span(parser, open, open + 1);
            diagnostics::report(parser->diagnostics, code_t::e1903, written);
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove the parentheses"));
            diagnostics::edit(parser->diagnostics, written, {});
        }

        // A positional annotation argument after a named one (E1904), at it.
        PYCO_SCRIPT_NOINLINE static void _positional_after_named(_parser_t *parser, uint32_t argument)
        {
            diagnostics::report(parser->diagnostics, code_t::e1904, range(parser->tree, argument));
        }

        // `@name` or `@name(arguments)`: positional arguments first, then named ones written `name = value`, each one
        // level below. The name may be a keyword, since the `@` marks it (001/03 R3 as amended), and its token carries
        // the name as an identifier's does. Empty parentheses are E1903.
        static uint32_t _annotation(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `@`
            parser->tree->annotated = true;
            if (_kind(parser) != token_kind_t::identifier && !(token_flags(_kind(parser)) & TOKEN_KEYWORD))
            {
                return _expected(parser, core::text("an annotation's name"));
            }
            uint32_t mark = _mark(parser);
            _pend(parser, _leaf(parser, node_kind_t::name));
            if (_kind(parser) == token_kind_t::left_parenthesis)
            {
                uint32_t open = parser->at;
                _advance(parser);
                parser->brackets++;
                if (_kind(parser) == token_kind_t::right_parenthesis)
                {
                    _empty_arguments(parser, open);
                }
                uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_PARENTHESIS);
                bool named = false;
                while (!parser->skipping && _kind(parser) != token_kind_t::right_parenthesis)
                {
                    if (!_enter(parser))
                    {
                        break;
                    }
                    uint32_t argument_token = parser->at;
                    uint32_t argument = 0;
                    if (_kind(parser) == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::equal)
                    {
                        _advance(parser);
                        _advance(parser);
                        uint32_t value = _expression(parser);
                        argument = parser->skipping ? 0 : _node(parser, node_kind_t::named_argument, argument_token, _previous(parser), value, 0);
                        named = true;
                    }
                    else
                    {
                        argument = _expression(parser);
                        if (named && !parser->skipping)
                        {
                            _positional_after_named(parser, argument);
                        }
                    }
                    _leave(parser);
                    _pend(parser, argument);
                    if (_kind(parser) != token_kind_t::comma)
                    {
                        break;
                    }
                    _advance(parser);
                }
                parser->ends = outer;
                if (!_expect(parser, token_kind_t::right_parenthesis))
                {
                    return _drop(parser, mark);
                }
                parser->brackets--;
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::annotation, mark, first_token, _previous(parser));
        }

        // The annotations before a declaration, waiting in `pending`, each a part of it, one level below (R11). The
        // line ending after one is whitespace (01 rule 2), so they may stand on lines of their own above it.
        static void _annotations(_parser_t *parser)
        {
            while (!parser->skipping && _kind(parser) == token_kind_t::at)
            {
                if (!_enter(parser))
                {
                    return;
                }
                _pend(parser, _annotation(parser));
                _leave(parser);
            }
        }

        // Annotations that no declaration takes (E1910): on a local, a statement or an import, or before nothing. Each
        // is reported, and they are dropped.
        PYCO_SCRIPT_NOINLINE static void _misplaced_annotations(_parser_t *parser, uint32_t mark)
        {
            for (uint32_t index = mark; index < parser->pending.count; index++)
            {
                diagnostics::report(parser->diagnostics, code_t::e1910, range(parser->tree, parser->pending.data[index]));
            }
            _drop(parser, mark);
        }

        // ---- definitions (02, grammar.md "Definitions") -------------------------------------------------------------

        // A name of a definition's: an identifier, where a keyword is E0119.
        static uint32_t _definition_name(_parser_t *parser, core::string_view_t what)
        {
            if (_kind(parser) == token_kind_t::identifier)
            {
                return _leaf(parser, node_kind_t::name);
            }
            return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, what);
        }

        // `name` or `module.name`, a constraint (14).
        static uint32_t _qualified_name(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _pend(parser, _definition_name(parser, core::text("a constraint")));
            if (!parser->skipping && _kind(parser) == token_kind_t::dot && _kind_ahead(parser, 1) == token_kind_t::identifier)
            {
                uint32_t dot = parser->at;
                _advance(parser);
                _advance(parser);
                _pend(parser, _node(parser, node_kind_t::selector, dot, _previous(parser), 0, 0));
            }
            return _chain(parser, mark, first_token);
        }

        // `[T, K: hashable + io.writer]` (14), after a definition's name or a function's `function`: a part of the
        // definition, whose type parameters and constraints are at its level, as a declaration's parts are.
        static uint32_t _type_parameters(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `[`
            parser->brackets++;
            uint32_t mark = _mark(parser);
            uint32_t first = parser->at;
            while (_listed(parser, first, token_kind_t::right_bracket))
            {
                if (_kind(parser) == token_kind_t::at)
                {
                    _stray_annotations(parser);
                }
                uint32_t parameter_token = parser->at;
                uint32_t parameter_mark = _mark(parser);
                _pend(parser, _definition_name(parser, core::text("a type parameter's name")));
                if (!parser->skipping && _kind(parser) == token_kind_t::colon)
                {
                    _advance(parser);
                    _pend(parser, _qualified_name(parser));
                    while (!parser->skipping && _kind(parser) == token_kind_t::plus)
                    {
                        _advance(parser);
                        _pend(parser, _qualified_name(parser));
                    }
                }
                _pend(parser, parser->skipping ? _drop(parser, parameter_mark) : _list(parser, node_kind_t::type_parameter, parameter_mark, parameter_token, _previous(parser)));
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            if (!_expect(parser, token_kind_t::right_bracket))
            {
                return _drop(parser, mark);
            }
            parser->brackets--;
            return _list(parser, node_kind_t::type_parameters, mark, first_token, _previous(parser));
        }

        // A function's body (05): its block, a part of the definition, which `bodies` counts for E1710 and E1910.
        static uint32_t _function_body(_parser_t *parser)
        {
            parser->bodies++;
            uint32_t block = _part_block(parser);
            parser->bodies--;
            return block;
        }

        // After `name ::`, `function` with a block after its signature is a function (05), whose type parameters
        // follow `function` (14), and without one a function type, so the definition is an alias (R8). Its parts wait
        // in `pending` from `mark`, after the annotations and the name.
        static uint32_t _function_definition(_parser_t *parser, uint32_t mark, uint32_t first_token, uint8_t flags)
        {
            uint32_t signature_token = parser->at;
            _function_word(parser, flags);
            bool generic = _kind(parser) == token_kind_t::left_bracket;
            if (generic && _enter(parser))
            {
                _pend(parser, _type_parameters(parser));
                _leave(parser);
            }
            uint32_t parameters = 0;
            uint32_t results = 0;
            if (_enter(parser)) // the signature, a part of the definition whatever the `{` decides (R8)
            {
                _signature_parts(parser, &parameters, &results);
                _leave(parser);
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            if (!_body_follows(parser))
            {
                // A function type's alias, its type parameters kept for the checker's E1409 (03 R1, R8).
                _pend(parser, _signature_type(parser, signature_token, parameters, results, flags & NODE_ASYNC));
                return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::definition, mark, first_token, _previous(parser), flags & NODE_EXPORTED);
            }
            _named_parameters(parser, parameters);
            _pend(parser, parameters);
            if (results)
            {
                _pend(parser, results);
            }
            _pend(parser, _function_body(parser));
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::function_definition, mark, first_token, _previous(parser), flags);
        }

        // `name.method :: mutable async function(...) results { }` (06), after its head; the modifiers stand before
        // `function`, and the block is required.
        static uint32_t _method_definition(_parser_t *parser, uint32_t mark, uint32_t first_token, uint8_t flags)
        {
            if (_kind(parser) == token_kind_t::keyword_mutable)
            {
                flags |= NODE_MUTABLE;
                _advance(parser);
            }
            if (_kind(parser) == token_kind_t::keyword_async)
            {
                flags |= NODE_ASYNC;
                _advance(parser);
            }
            if (_kind(parser) != token_kind_t::keyword_function && !_misspelled_function(parser))
            {
                return _expected(parser, token_spelling(token_kind_t::keyword_function));
            }
            _function_word(parser, 0);
            // A method's own type parameters, kept for the checker's E1409 (14, plans/006-abstraction 03 R8).
            if (_kind(parser) == token_kind_t::left_bracket && _enter(parser))
            {
                _pend(parser, _type_parameters(parser));
                _leave(parser);
            }
            uint32_t parameters = 0;
            uint32_t results = 0;
            if (_enter(parser)) // the signature, a part of the definition
            {
                _signature_parts(parser, &parameters, &results);
                _leave(parser);
            }
            if (parser->skipping || !_block_brace(parser))
            {
                return _drop(parser, mark);
            }
            _named_parameters(parser, parameters);
            _pend(parser, parameters);
            if (results)
            {
                _pend(parser, results);
            }
            _pend(parser, _function_body(parser));
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::method_definition, mark, first_token, _previous(parser), flags);
        }

        // The `{ ... }` of a struct, an enum or an interface, whose line endings are whitespace as a literal's are
        // (01 rule 1): each entry, made by `entry`, one level below the definition, then a `,` or the `}`. `required`
        // names the entry the braces must hold one of, an enum's case or an interface's member (grammar.md: `"{" case
        // { "," case }`, `"{" member { "," member }`), E0121 at the `}` when they hold none (AQ107, 006/02 R9); empty
        // for a struct's, which may hold none.
        static void _definition_braces(_parser_t *parser, _parse_t entry, core::string_view_t required)
        {
            if (!_expect(parser, token_kind_t::left_brace))
            {
                return;
            }
            parser->brackets++;
            if (required.length > 0 && _kind(parser) == token_kind_t::right_brace)
            {
                // As an entry's error inside the braces leaves them: skipped to the definition's end, which drops it.
                PYCO_SCRIPT_UNUSED(_expected(parser, required));
                return;
            }
            uint32_t outer = _follow(parser, ENDS_COMMA | ENDS_BRACE);
            while (!parser->skipping && _kind(parser) != token_kind_t::right_brace)
            {
                if (!_enter(parser))
                {
                    break;
                }
                _pend(parser, entry(parser));
                _leave(parser);
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            parser->ends = outer;
            if (_expect(parser, token_kind_t::right_brace))
            {
                parser->brackets--;
            }
        }

        // `= value` after a field or a case, the value at the declaration's own level; nothing waits when there is
        // none.
        static void _entry_value(_parser_t *parser)
        {
            if (!parser->skipping && _kind(parser) == token_kind_t::equal)
            {
                _advance(parser);
                _pend(parser, _expression(parser));
            }
        }

        // A struct's field (06): its annotations, `name type`, and a default after `=`.
        static uint32_t _struct_field(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t errors = diagnostics::errors_reported(parser->diagnostics);
            uint32_t mark = _mark(parser);
            _annotations(parser);
            _pend(parser, _definition_name(parser, core::text("a field's name")));
            if (!parser->skipping)
            {
                _pend(parser, _type(parser));
            }
            _entry_value(parser);
            return parser->skipping ? _drop(parser, mark) : _marked(parser, _list(parser, node_kind_t::struct_field, mark, first_token, _previous(parser)), first_token, errors);
        }

        // A field of a case's payload (07): its annotations, its name and its type.
        static uint32_t _payload_field(_parser_t *parser)
        {
            const uint32_t first_token = parser->at;
            const uint32_t mark = _mark(parser);
            _annotations(parser);
            _pend(parser, _definition_name(parser, core::text("a payload field's name")));
            if (!parser->skipping)
            {
                _pend(parser, _type(parser));
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::payload_field, mark, first_token, _previous(parser));
        }

        // An enum's case (07): its annotations, its name, its payload's fields in parentheses, and a value after `=`.
        static uint32_t _enum_case(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t errors = diagnostics::errors_reported(parser->diagnostics);
            uint32_t mark = _mark(parser);
            _annotations(parser);
            _pend(parser, _definition_name(parser, core::text("a case's name")));
            if (!parser->skipping && _kind(parser) == token_kind_t::left_parenthesis && _enter(parser)) // what the payload's parentheses hold
            {
                _advance(parser);
                parser->brackets++;
                uint32_t first = parser->at;
                while (_listed(parser, first, token_kind_t::right_parenthesis))
                {
                    _pend(parser, _payload_field(parser));
                    if (_kind(parser) != token_kind_t::comma)
                    {
                        break;
                    }
                    _advance(parser);
                }
                _leave(parser);
                if (_expect(parser, token_kind_t::right_parenthesis))
                {
                    parser->brackets--;
                }
            }
            _entry_value(parser);
            return parser->skipping ? _drop(parser, mark) : _marked(parser, _list(parser, node_kind_t::enum_case, mark, first_token, _previous(parser)), first_token, errors);
        }

        // An interface's member (13): its annotations, `name :: mutable function(...) results`, a method's signature
        // without a block. `async` is kept for E2312, and `name type`, which is no method, for E1303 (both the
        // checker's).
        static uint32_t _interface_member(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _annotations(parser);
            _pend(parser, _definition_name(parser, core::text("a member's name")));
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            if (_kind(parser) != token_kind_t::colon_colon)
            {
                _pend(parser, _part_type(parser));
                return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::interface_field, mark, first_token, _previous(parser));
            }
            _advance(parser);
            uint8_t flags = 0;
            if (_kind(parser) == token_kind_t::keyword_mutable)
            {
                flags |= NODE_MUTABLE;
                _advance(parser);
            }
            if (_kind(parser) == token_kind_t::keyword_async)
            {
                flags |= NODE_ASYNC;
                _advance(parser);
            }
            if (!_expect(parser, token_kind_t::keyword_function))
            {
                return _drop(parser, mark);
            }
            uint32_t parameters = 0;
            uint32_t results = 0;
            _signature_parts(parser, &parameters, &results); // the member's signature is its part at its own level
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            _named_parameters(parser, parameters);
            _pend(parser, parameters);
            if (results)
            {
                _pend(parser, results);
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::interface_member, mark, first_token, _previous(parser), flags);
        }

        // Whether a definition's head begins at the current token (grammar.md "Ambiguities"): `name`, `name.name`,
        // `name[...]` or `name[...].name`, followed by `::`, or a keyword before `::`, which is E0119.
        static bool _definition_head(const _parser_t *parser)
        {
            token_kind_t current = _kind(parser);
            if (current != token_kind_t::identifier)
            {
                return (token_flags(current) & TOKEN_KEYWORD) && _kind_ahead(parser, 1) == token_kind_t::colon_colon;
            }
            uint32_t ahead = 1;
            if (_kind_ahead(parser, ahead) == token_kind_t::left_bracket)
            {
                // Type parameters hold names, `,`, and their constraints' `:`, `+` and `.`, and no bracket: a scan ends
                // at the next head's `[` at the latest, so a skip that asks at every line stays linear.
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

        // A definition (02), its annotations waiting in `pending` from `mark`, and `first_token` the first of them, or
        // its `export`, or its name. After its head and `::`, what follows decides what it defines (R8): `struct`,
        // `enum`, `interface`, `distinct`, `function` with a block (or a function type without), and otherwise a type
        // or an expression, a constant or an alias by what it denotes, `NAME :: T = value` being E0211's form (the
        // checker's, R12). A head with type parameters defines a generic struct or enum, and one with `.name` a
        // method. Its parts are one level below it.
        static uint32_t _definition(_parser_t *parser, uint32_t mark, uint32_t first_token, uint8_t flags)
        {
            if (_kind(parser) != token_kind_t::identifier)
            {
                if ((token_flags(_kind(parser)) & TOKEN_KEYWORD) && _kind_ahead(parser, 1) == token_kind_t::colon_colon)
                {
                    return _reserved(parser);
                }
                return _expected(parser, core::text("a definition"));
            }
            _pend(parser, _leaf(parser, node_kind_t::name));
            bool generic = _kind(parser) == token_kind_t::left_bracket;
            if (generic && _enter(parser))
            {
                _pend(parser, _type_parameters(parser));
                _leave(parser);
            }
            bool method = !parser->skipping && _kind(parser) == token_kind_t::dot;
            if (method)
            {
                _advance(parser);
                _pend(parser, _definition_name(parser, core::text("a method's name")));
            }
            if (!_expect(parser, token_kind_t::colon_colon))
            {
                return _drop(parser, mark);
            }
            if (method)
            {
                return _method_definition(parser, mark, first_token, flags);
            }
            node_kind_t made = node_kind_t::definition;
            token_kind_t keyword = _kind(parser);
            if (keyword == token_kind_t::keyword_struct || keyword == token_kind_t::keyword_enum)
            {
                _advance(parser);
                if (keyword == token_kind_t::keyword_enum && _kind(parser) == token_kind_t::identifier)
                {
                    _pend(parser, _leaf(parser, node_kind_t::name));
                }
                _definition_braces(parser, keyword == token_kind_t::keyword_struct ? _struct_field : _enum_case, keyword == token_kind_t::keyword_struct ? core::string_view_t{} : core::text("a case"));
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                return _list(parser, keyword == token_kind_t::keyword_struct ? node_kind_t::struct_definition : node_kind_t::enum_definition, mark, first_token, _previous(parser), flags);
            }
            // Type parameters before any other right side stay the definition's part, and the checker refuses them with
            // one code (E1409, plans/006-abstraction 03 R1, R8): an interface, a distinct type, an alias or a constant.
            if (keyword == token_kind_t::keyword_interface)
            {
                _advance(parser);
                _definition_braces(parser, _interface_member, core::text("a member")); // 13's grammar: one at least (006/02 R9)
                return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::interface_definition, mark, first_token, _previous(parser), flags);
            }
            if (keyword == token_kind_t::keyword_function || _misspelled_function(parser))
            {
                return _function_definition(parser, mark, first_token, flags);
            }
            if (keyword == token_kind_t::keyword_async && _kind_ahead(parser, 1) == token_kind_t::keyword_function)
            {
                return _function_definition(parser, mark, first_token, flags | NODE_ASYNC);
            }
            if (keyword == token_kind_t::keyword_distinct)
            {
                made = node_kind_t::distinct_definition;
                _advance(parser);
            }
            if (!_enter(parser))
            {
                return _drop(parser, mark);
            }
            _type_site_t site = parser->type_site;
            parser->type_site = {.place = _type_place_t::definition, .level = parser->level};
            _pend(parser, _expression(parser));
            parser->type_site = site;
            if (made == node_kind_t::definition && _continues(parser, token_kind_t::equal))
            {
                _advance(parser);
                _pend(parser, _expression(parser));
                made = node_kind_t::typed_definition;
            }
            _leave(parser);
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            return _list(parser, made, mark, first_token, _previous(parser), flags);
        }

        // ---- statements (04) ----------------------------------------------------------------------------------------

        // An expression of a header, an `if`'s, `while`'s, `for`'s or `match`'s, one level below its statement, where
        // outside the brackets the header opens a `{` begins the body (R8, E0612). `ends` says what else may follow it.
        static uint32_t _header_expression(_parser_t *parser, uint32_t ends)
        {
            uint32_t header = parser->header;
            uint32_t outer = _follow(parser, ENDS_BODY | ends);
            parser->header = parser->brackets + 1;
            uint32_t node = _part_expression(parser);
            parser->header = header;
            parser->ends = outer;
            return node;
        }

        // A block's `{` on a line after its header (E0124), whose fix joins the lines: machine when only whitespace
        // stands between, manual when a comment does, which joining them would remove.
        PYCO_SCRIPT_NOINLINE static void _brace_on_next_line(_parser_t *parser)
        {
            uint32_t brace = parser->at;
            diagnostics::report(parser->diagnostics, code_t::e0124, range(_token(parser)));
            bool blank = _blank_gap(parser, brace - 1, brace);
            diagnostics::fix(parser->diagnostics, blank ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, core::text("join the lines"));
            diagnostics::edit(parser->diagnostics, _gap(parser, brace - 1, brace), core::text(" "));
        }

        // Whether a block's `{` stands at the current token after a header: E0124 when on a later line than the
        // header's end (01 rule 6), and E0121 when there is none.
        static bool _block_brace(_parser_t *parser)
        {
            if (parser->skipping)
            {
                return false;
            }
            if (_kind(parser) != token_kind_t::left_brace)
            {
                _expected(parser, token_spelling(token_kind_t::left_brace));
                return false;
            }
            if (_token(parser).flags & TOKEN_LINE_BREAK_BEFORE)
            {
                _brace_on_next_line(parser);
            }
            return true;
        }

        // A block (02): `{`, its statements, and `}`. Its line endings are significant whatever brackets hold it (01
        // rule 1), no header's rule reaches into it, and its `}` ends its last statement (01 rule 4). A statement with
        // an error becomes an error node of its own (R3).
        static uint32_t _block(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `{`
            uint32_t brackets = parser->brackets;
            uint32_t header = parser->header;
            uint32_t ends = parser->ends;
            parser->brackets = 0;
            parser->header = 0;
            parser->ends = ENDS_BRACE;
            uint32_t mark = _mark(parser);
            while (!parser->refused && _kind(parser) != token_kind_t::right_brace && _kind(parser) != token_kind_t::end)
            {
                [[maybe_unused]] uint32_t before = parser->at;
                uint32_t item = _item(parser, _statement, true);
                PYCO_SCRIPT_ASSERT(parser->refused || parser->at > before, "each statement of a block takes a token");
                if (item)
                {
                    _pend(parser, item);
                }
            }
            parser->brackets = brackets;
            parser->header = header;
            parser->ends = ends;
            if (!_expect(parser, token_kind_t::right_brace))
            {
                return _drop(parser, mark);
            }
            return _list(parser, node_kind_t::block, mark, first_token, _previous(parser));
        }

        // A block after a header, one level below its statement (R11).
        static uint32_t _part_block(_parser_t *parser)
        {
            if (!_block_brace(parser) || !_enter(parser))
            {
                return 0;
            }
            uint32_t block = _block(parser);
            _leave(parser);
            return block;
        }

        // A statement's values, `a, b`, each one level below it, as one `expressions` node.
        static uint32_t _expression_list(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            uint32_t outer = _follow(parser, ENDS_COMMA | (parser->ends & ENDS_BRACE));
            _pend(parser, _part_expression(parser));
            while (!parser->skipping && _kind(parser) == token_kind_t::comma)
            {
                _advance(parser);
                _pend(parser, _part_expression(parser));
            }
            parser->ends = outer;
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::expressions, mark, first_token, _previous(parser));
        }

        static bool _is_compound_operator(token_kind_t kind)
        {
            switch (kind)
            {
            case token_kind_t::plus_equal:
            case token_kind_t::minus_equal:
            case token_kind_t::star_equal:
            case token_kind_t::slash_equal:
            case token_kind_t::percent_equal:
            case token_kind_t::ampersand_equal:
            case token_kind_t::bar_equal:
            case token_kind_t::caret_equal:
            case token_kind_t::shift_left_equal:
            case token_kind_t::shift_right_equal:
                return true;
            default:
                return false;
            }
        }

        // An `else` guard (08): the declaration of one value before `else`, then its block, one level below. Its names
        // are a name for each value an optional or a result holds, which the checker counts; a declaration of several
        // values is E0121 at the `else`.
        static uint32_t _guard(_parser_t *parser, uint32_t declaration)
        {
            if (child_count(parser->tree, parser->tree->nodes.data[declaration].second) != 1)
            {
                return _expected(parser, core::text("one value before a guard's `else`"));
            }
            uint32_t first_token = _first_token(parser, declaration);
            _advance(parser); // `else`
            uint32_t block = _part_block(parser);
            return parser->skipping ? 0 : _node(parser, node_kind_t::guard_declaration, first_token, _previous(parser), declaration, block);
        }

        // A statement that begins with an expression (grammar.md "Ambiguities"), told by what follows its expressions:
        // `:=` a declaration, whose expressions must be names and blanks, `=` or a compound operator an assignment,
        // `++` or `--` an increment, and the end of the statement an expression statement. Its parts are a level below.
        static uint32_t _simple_statement(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t outer = _follow(parser, ENDS_ASSIGN | ENDS_COMMA | (parser->ends & ENDS_BRACE));
            _pend(parser, _expression(parser));
            while (!parser->skipping && _kind(parser) == token_kind_t::comma)
            {
                _advance(parser);
                _pend(parser, _expression(parser));
            }
            parser->ends = outer;
            _leave(parser);
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            uint32_t count = parser->pending.count - mark;
            uint32_t last_token = _previous(parser);
            token_kind_t written = _kind(parser);
            if (written == token_kind_t::colon_equal)
            {
                for (uint32_t index = mark; index < parser->pending.count; index++)
                {
                    node_kind_t bound = _kind_of(parser, parser->pending.data[index]);
                    if (bound != node_kind_t::name && bound != node_kind_t::blank)
                    {
                        _expected_at(parser, _first_token(parser, parser->pending.data[index]), core::text("a name to declare"));
                        return _drop(parser, mark);
                    }
                }
                uint32_t bindings = _list(parser, node_kind_t::bindings, mark, first_token, last_token);
                _advance(parser);
                uint32_t values = _expression_list(parser);
                if (parser->skipping)
                {
                    return 0;
                }
                uint32_t declaration = _node(parser, node_kind_t::declaration, first_token, _previous(parser), bindings, values);
                if (_kind(parser) != token_kind_t::keyword_else || _line_ends(parser))
                {
                    return declaration;
                }
                return _guard(parser, declaration);
            }
            if (written == token_kind_t::equal)
            {
                uint32_t targets = _list(parser, node_kind_t::targets, mark, first_token, last_token);
                _advance(parser);
                uint32_t values = _expression_list(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::assignment, first_token, _previous(parser), targets, values);
            }
            if (count > 1)
            {
                _drop(parser, mark);
                return _expected(parser, core::text("`:=` or `=`"));
            }
            uint32_t first = parser->pending.data[mark];
            _drop(parser, mark);
            if (_is_compound_operator(written))
            {
                uint32_t operands = _mark(parser);
                _pend(parser, first);
                _pend(parser, parser->at);
                _advance(parser);
                _pend(parser, _part_expression(parser));
                if (parser->skipping)
                {
                    return _drop(parser, operands);
                }
                return _operator_list(parser, node_kind_t::compound_assignment, operands, first_token, _previous(parser));
            }
            if ((written == token_kind_t::plus_plus || written == token_kind_t::minus_minus) && !_line_ends(parser))
            {
                _advance(parser);
                return _node(parser, node_kind_t::increment, first_token, _previous(parser), first, 0);
            }
            return _node(parser, node_kind_t::expression_statement, first_token, last_token, first, 0);
        }

        // An `else` on the line after the `}` before it (E0125), whose fix joins the lines, as E0124's does; the
        // compiler reads it as standing on that line.
        PYCO_SCRIPT_NOINLINE static void _else_on_next_line(_parser_t *parser)
        {
            uint32_t written = parser->at;
            diagnostics::report(parser->diagnostics, code_t::e0125, range(_token(parser)));
            bool blank = _blank_gap(parser, written - 1, written);
            diagnostics::fix(parser->diagnostics, blank ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, core::text("join the lines"));
            diagnostics::edit(parser->diagnostics, _gap(parser, written - 1, written), core::text(" "));
        }

        // Whether names and blanks joined by commas, then `:=`, begin the condition at the current token, or `&` or
        // `&mutable` and one name or blank, then `:=` (07 R20).
        static bool _binds(const _parser_t *parser)
        {
            if (_kind(parser) == token_kind_t::ampersand)
            {
                uint32_t named = _kind_ahead(parser, 1) == token_kind_t::keyword_mutable ? 2 : 1;
                token_kind_t bound = _kind_ahead(parser, named);
                return (bound == token_kind_t::identifier || bound == token_kind_t::blank) && _kind_ahead(parser, named + 1) == token_kind_t::colon_equal;
            }
            for (uint32_t at = parser->at; at < parser->last; at += 2)
            {
                token_kind_t bound = kind(parser->tokens[at]);
                token_kind_t after = kind(parser->tokens[at + 1]);
                if ((bound != token_kind_t::identifier && bound != token_kind_t::blank) || after == token_kind_t::colon_equal)
                {
                    return bound == token_kind_t::identifier || bound == token_kind_t::blank;
                }
                if (after != token_kind_t::comma)
                {
                    return false;
                }
            }
            return false;
        }

        // An `if`'s or `else if`'s condition: an expression, or `names := value`, which binds the value of an optional
        // or each value of a result's success (08), a name for each, which the checker counts; or `&name := value` or
        // `&mutable name := value`, which binds one key's value in a map's storage (09, 07 R20), the node's flags
        // NODE_REFERENCE and NODE_MUTABLE as a reference loop's.
        static uint32_t _condition(_parser_t *parser)
        {
            if (!_binds(parser))
            {
                return _header_expression(parser, 0);
            }
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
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
            uint32_t names_token = parser->at;
            while (!parser->skipping && _kind(parser) != token_kind_t::colon_equal)
            {
                _pend(parser, _leaf(parser, _kind(parser) == token_kind_t::blank ? node_kind_t::blank : node_kind_t::name));
                if (_kind(parser) == token_kind_t::comma)
                {
                    _advance(parser);
                }
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            uint32_t bindings = _list(parser, node_kind_t::bindings, mark, names_token, _previous(parser));
            _advance(parser); // `:=`
            uint32_t value = _header_expression(parser, 0);
            return parser->skipping ? 0 : _node(parser, node_kind_t::binding_condition, first_token, _previous(parser), bindings, value, flags);
        }

        // `if c { } else if d { } else { }`, one node however many `else if`s it has (R2), its conditions and blocks
        // one level below it.
        static uint32_t _if_statement(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            while (!parser->skipping)
            {
                _advance(parser); // `if`
                _pend(parser, _condition(parser));
                _pend(parser, _part_block(parser));
                if (parser->skipping || _kind(parser) != token_kind_t::keyword_else)
                {
                    break;
                }
                if (_token(parser).flags & TOKEN_LINE_BREAK_BEFORE)
                {
                    _else_on_next_line(parser);
                }
                _advance(parser); // `else`
                if (_kind(parser) != token_kind_t::keyword_if)
                {
                    _pend(parser, _part_block(parser));
                    break;
                }
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::if_statement, mark, first_token, _previous(parser));
        }

        // `while condition { }`, or `while { }` with none (04), after its label when it has one.
        static uint32_t _while_statement(_parser_t *parser, uint32_t label)
        {
            uint32_t first_token = label ? _first_token(parser, label) : parser->at;
            uint32_t mark = _mark(parser);
            if (label)
            {
                _pend(parser, label);
            }
            _advance(parser); // `while`
            if (_kind(parser) != token_kind_t::left_brace)
            {
                _pend(parser, _header_expression(parser, 0));
            }
            _pend(parser, _part_block(parser));
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::while_statement, mark, first_token, _previous(parser));
        }

        // `for { }` without a range (E0412), whose fix writes `while`: the compiler reads it as `while { }`.
        PYCO_SCRIPT_NOINLINE static void _for_without_range(_parser_t *parser, uint32_t token)
        {
            diagnostics::report(parser->diagnostics, code_t::e0412, range(parser->tokens[token]));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write `while`"));
            diagnostics::edit(parser->diagnostics, range(parser->tokens[token]), core::text("while"));
        }

        // Whether the header after `for` is C's `init; condition; step` (E0411): a `;` outside its brackets before the
        // body's `{` or the end of its line.
        static bool _c_style_header(const _parser_t *parser)
        {
            uint32_t depth = 0;
            for (uint32_t at = parser->at; at < parser->last; at++)
            {
                const token_t &token = parser->tokens[at];
                if (depth == 0 && at > parser->at && (token.flags & TOKEN_LINE_BREAK_BEFORE) && (token_flags(kind(parser->tokens[at - 1])) & TOKEN_ENDS_LINE))
                {
                    return false;
                }
                switch (kind(token))
                {
                case token_kind_t::left_parenthesis:
                case token_kind_t::left_bracket:
                    depth++;
                    break;
                case token_kind_t::right_parenthesis:
                case token_kind_t::right_bracket:
                    depth = depth ? depth - 1 : 0;
                    break;
                case token_kind_t::left_brace:
                    if (depth == 0)
                    {
                        return false;
                    }
                    break;
                case token_kind_t::semicolon:
                    if (depth == 0)
                    {
                        return true;
                    }
                    break;
                default:
                    break;
                }
            }
            return false;
        }

        // The name a target writes, when it is a name or `this` or begins with one: `count`, `count.x`, `items[0]`,
        // `this.max`; else 0.
        static uint32_t _written_name(const _parser_t *parser, uint32_t target)
        {
            node_kind_t made = _kind_of(parser, target);
            if (made == node_kind_t::postfix)
            {
                target = child(parser->tree, target, 0);
                made = _kind_of(parser, target);
            }
            return made == node_kind_t::name || made == node_kind_t::receiver ? target : 0;
        }

        static bool _same_name(const _parser_t *parser, uint32_t name, core::string_view_t text)
        {
            return name && core::equal(_text(parser, _first_token(parser, name)), text);
        }

        // Whether a postfix calls a method: a member followed by its arguments, `limits.shrink()`. A `mutable` method
        // writes the value it is called on, and the call does not mark it (06), so to the parser, which can't tell a
        // `mutable` method from another, any method call may write it.
        static bool _calls_a_method(const _parser_t *parser, uint32_t postfix)
        {
            uint32_t count = child_count(parser->tree, postfix);
            for (uint32_t index = 1; index + 1 < count; index++)
            {
                if (_kind_of(parser, child(parser->tree, postfix, index)) == node_kind_t::selector && _kind_of(parser, child(parser->tree, postfix, index + 1)) == node_kind_t::arguments)
                {
                    return true;
                }
            }
            return false;
        }

        // Whether a name written is the counter or a name the bound reads.
        static bool _bounds_name(const _parser_t *parser, uint32_t written, core::string_view_t counter, const core::array_t<uint32_t> *names)
        {
            bool bound = _same_name(parser, written, counter);
            for (uint32_t read = 0; read < names->count && !bound && written; read++)
            {
                bound = _same_name(parser, written, _text(parser, _first_token(parser, names->data[read])));
            }
            return bound;
        }

        // Whether `body` writes the counter `counter`, or a name that `high` reads (R15): an assignment, a compound
        // assignment, `++`, `--` or a `&mutable` argument naming it, or a method called on it. The walk keeps its own
        // stack. In `writes`; false when the stack's allocator refused, which the caller refuses the parse for, never
        // taking the refusal for a write (AQ34).
        [[nodiscard]] static bool _writes_bounds(_parser_t *parser, uint32_t body, core::string_view_t counter, uint32_t high, bool *writes)
        {
            core::array_t<uint32_t> names = {.allocator = parser->tree->allocator};
            core::array_t<uint32_t> waiting = {.allocator = parser->tree->allocator};
            bool kept = core::push(&waiting, high);
            bool written = false;
            while (kept && !written && waiting.count)
            {
                uint32_t next = waiting.data[--waiting.count];
                node_kind_t made = _kind_of(parser, next);
                if (made == node_kind_t::name || made == node_kind_t::receiver)
                {
                    kept = core::push(&names, next);
                }
                for (uint32_t index = 0; index < child_count(parser->tree, next) && kept; index++)
                {
                    kept = core::push(&waiting, child(parser->tree, next, index));
                }
            }
            kept = kept && core::push(&waiting, body);
            while (kept && !written && waiting.count)
            {
                uint32_t next = waiting.data[--waiting.count];
                node_kind_t made = _kind_of(parser, next);
                if (made == node_kind_t::compound_assignment || made == node_kind_t::increment || made == node_kind_t::mutable_argument)
                {
                    written = _bounds_name(parser, _written_name(parser, child(parser->tree, next, 0)), counter, &names);
                }
                else if (made == node_kind_t::postfix && _calls_a_method(parser, next))
                {
                    written = _bounds_name(parser, _written_name(parser, next), counter, &names);
                }
                else if (made == node_kind_t::targets)
                {
                    for (uint32_t index = 0; index < child_count(parser->tree, next) && !written; index++)
                    {
                        written = _bounds_name(parser, _written_name(parser, child(parser->tree, next, index)), counter, &names);
                    }
                }
                for (uint32_t index = 0; index < child_count(parser->tree, next) && !written && kept; index++)
                {
                    kept = core::push(&waiting, child(parser->tree, next, index));
                }
            }
            core::destroy(&names);
            core::destroy(&waiting);
            *writes = written;
            return kept;
        }

        // C's `for init; condition; step` (E0411), over its header from `init` to `step`. A counting loop,
        // `for i := low; i < high; i++` (`<=`, `+= 1`), gets the range as its fix: machine when `high` holds no call,
        // `await` or `async` and the body writes neither `i` nor a name in `high`, manual otherwise (R15).
        PYCO_SCRIPT_NOINLINE static void _c_style_loop(_parser_t *parser, uint32_t init, uint32_t condition, uint32_t step, uint32_t body)
        {
            source::range_t header = _span(parser, _first_token(parser, init), _last_token(parser, step));
            diagnostics::report(parser->diagnostics, code_t::e0411, header);
            const tree_t *tree = parser->tree;
            if (_kind_of(parser, init) != node_kind_t::declaration || _kind_of(parser, condition) != node_kind_t::comparison)
            {
                return;
            }
            uint32_t bindings = child(tree, init, 0);
            uint32_t values = child(tree, init, 1);
            if (child_count(tree, bindings) != 1 || child_count(tree, values) != 1 || _kind_of(parser, child(tree, bindings, 0)) != node_kind_t::name)
            {
                return;
            }
            core::string_view_t counter = _text(parser, _first_token(parser, child(tree, bindings, 0)));
            token_kind_t compared = kind(parser->tokens[operator_token(tree, condition, 1)]);
            if (!_same_name(parser, child(tree, condition, 0), counter) || (compared != token_kind_t::less && compared != token_kind_t::less_equal))
            {
                return;
            }
            uint32_t stepped = child(tree, step, 0);
            bool counts = _kind_of(parser, step) == node_kind_t::increment && kind(parser->tokens[_last_token(parser, step)]) == token_kind_t::plus_plus;
            if (_kind_of(parser, step) == node_kind_t::compound_assignment)
            {
                uint32_t by = child(tree, step, 1);
                counts = kind(parser->tokens[operator_token(tree, step, 1)]) == token_kind_t::plus_equal && _kind_of(parser, by) == node_kind_t::integer && core::equal(_text(parser, _first_token(parser, by)), core::text("1"));
            }
            if (!counts || _kind_of(parser, stepped) != node_kind_t::name || !_same_name(parser, stepped, counter))
            {
                return;
            }
            uint32_t high = child(tree, condition, 1);
            bool holds = false;
            bool written = false;
            bool walked = _holds_call(parser, high, &holds) && _writes_bounds(parser, body, counter, high, &written);
            bool certain = !holds && !written;
            core::string_builder_t range_text = {.bytes = {.allocator = parser->tree->allocator}};
            bool built = walked && core::append(&range_text, counter) && core::append(&range_text, core::text(" in ")) && core::append(&range_text, source::text(parser->registry, range(tree, child(tree, values, 0))));
            built = built && core::append(&range_text, compared == token_kind_t::less ? core::text(" ..< ") : core::text(" ..= ")) && core::append(&range_text, source::text(parser->registry, range(tree, high)));
            if (built)
            {
                diagnostics::fix(parser->diagnostics, certain ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, core::text("loop over a range"));
                diagnostics::edit(parser->diagnostics, header, core::view(&range_text));
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&range_text);
        }

        // A statement in a C-style `for` header, one level below the loop, beginning a statement of its own for `++`.
        static uint32_t _header_statement(_parser_t *parser)
        {
            if (!_enter(parser))
            {
                return 0;
            }
            uint32_t statement = parser->statement;
            uint32_t header = parser->header;
            parser->statement = parser->at;
            parser->header = parser->brackets + 1;
            uint32_t node = _simple_statement(parser);
            parser->statement = statement;
            parser->header = header;
            _leave(parser);
            return node;
        }

        // `for name in iterable { }` (04, 09): a binding, maybe a position before it and `&` or `&mutable` before the
        // item, `in`, and an expression or a range with a step, after its label when it has one. `for { }` is E0412,
        // read as `while { }`, and a C-style header E0411, read as its init in a scope around `while condition` whose
        // body ends with its step; its `;`s are part of that one error.
        static uint32_t _for_statement(_parser_t *parser, uint32_t label)
        {
            uint32_t first_token = label ? _first_token(parser, label) : parser->at;
            uint32_t mark = _mark(parser);
            if (label)
            {
                _pend(parser, label);
            }
            uint32_t for_token = parser->at;
            _advance(parser); // `for`
            if (_kind(parser) == token_kind_t::left_brace)
            {
                _for_without_range(parser, for_token);
                _pend(parser, _part_block(parser));
                return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::while_statement, mark, first_token, _previous(parser));
            }
            if (_c_style_header(parser))
            {
                uint32_t init = _header_statement(parser);
                _expect(parser, token_kind_t::semicolon);
                uint32_t condition = _header_expression(parser, 0);
                _expect(parser, token_kind_t::semicolon);
                uint32_t step = _header_statement(parser);
                uint32_t body = _part_block(parser);
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                _c_style_loop(parser, init, condition, step, body);
                _pend(parser, init);
                _pend(parser, condition);
                _pend(parser, step);
                _pend(parser, body);
                return _list(parser, node_kind_t::c_style_for, mark, first_token, _previous(parser));
            }
            uint32_t bindings_token = parser->at;
            uint32_t bindings_mark = _mark(parser);
            uint8_t flags = 0;
            if ((_kind(parser) == token_kind_t::identifier || _kind(parser) == token_kind_t::blank) && _kind_ahead(parser, 1) == token_kind_t::comma)
            {
                _pend(parser, _leaf(parser, _kind(parser) == token_kind_t::blank ? node_kind_t::blank : node_kind_t::name));
                _advance(parser); // `,`
            }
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
            if (_kind(parser) == token_kind_t::identifier || _kind(parser) == token_kind_t::blank)
            {
                _pend(parser, _leaf(parser, _kind(parser) == token_kind_t::blank ? node_kind_t::blank : node_kind_t::name));
            }
            else
            {
                _drop(parser, mark);
                return token_flags(_kind(parser)) & TOKEN_KEYWORD ? _reserved(parser) : _expected(parser, core::text("a name or `_`"));
            }
            _pend(parser, _list(parser, node_kind_t::bindings, bindings_mark, bindings_token, _previous(parser)));
            if (!_expect(parser, token_kind_t::keyword_in))
            {
                return _drop(parser, mark);
            }
            uint32_t iterable_token = parser->at;
            uint32_t first = _header_expression(parser, ENDS_RANGE);
            if (!parser->skipping && _is_range(_kind(parser)))
            {
                uint32_t operator_token = parser->at;
                token_kind_t written = _kind(parser);
                _advance(parser);
                uint32_t range_mark = _mark(parser);
                _pend(parser, first);
                _pend(parser, _header_expression(parser, ENDS_BY));
                if (!parser->skipping && _kind(parser) == token_kind_t::keyword_by)
                {
                    _advance(parser);
                    _pend(parser, _header_expression(parser, 0));
                }
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                if (written == token_kind_t::dot_dot)
                {
                    _dot_dot(parser, operator_token);
                    _drop(parser, range_mark);
                    first = _node(parser, node_kind_t::error, iterable_token, _previous(parser), 0, 0);
                }
                else
                {
                    first = _list(parser, node_kind_t::range, range_mark, iterable_token, _previous(parser), written == token_kind_t::dot_dot_equal ? NODE_INCLUSIVE : 0);
                }
            }
            _pend(parser, first);
            _pend(parser, _part_block(parser));
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::for_statement, mark, first_token, _previous(parser), flags);
        }

        // `break` or `continue`, and the label's name after it on its line.
        static uint32_t _jump(_parser_t *parser, node_kind_t made)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            uint32_t mark = _mark(parser);
            if (_kind(parser) == token_kind_t::identifier && _same_line(parser))
            {
                _pend(parser, _leaf(parser, node_kind_t::name));
            }
            return _list(parser, made, mark, first_token, _previous(parser));
        }

        // Whether a token can begin an expression, so that `return` takes the values after it (rule 5 reads anything
        // else as what follows the statement).
        static bool _begins_expression(token_kind_t kind)
        {
            switch (kind)
            {
            case token_kind_t::identifier:
            case token_kind_t::blank:
            case token_kind_t::integer:
            case token_kind_t::floating:
            case token_kind_t::string:
            case token_kind_t::string_head:
            case token_kind_t::character:
            case token_kind_t::keyword_true:
            case token_kind_t::keyword_false:
            case token_kind_t::keyword_none:
            case token_kind_t::keyword_this:
            case token_kind_t::left_parenthesis:
            case token_kind_t::left_bracket:
            case token_kind_t::question:
            case token_kind_t::question_question:
            case token_kind_t::keyword_function:
            case token_kind_t::keyword_async:
            case token_kind_t::keyword_emit:
            case token_kind_t::keyword_match:
            case token_kind_t::keyword_await:
            case token_kind_t::keyword_try:
            case token_kind_t::keyword_if:
            case token_kind_t::keyword_not:
            case token_kind_t::dot:
            case token_kind_t::minus:
            case token_kind_t::bang:
            case token_kind_t::tilde:
            case token_kind_t::plus_plus:
            case token_kind_t::minus_minus:
                return true;
            default:
                return false;
            }
        }

        // `return` and its values, which start on its line: `return` ends a line (01 rule 2).
        static uint32_t _return_statement(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            uint32_t mark = _mark(parser);
            if (!_line_ends(parser) && _begins_expression(_kind(parser)))
            {
                uint32_t outer = _follow(parser, ENDS_COMMA | (parser->ends & ENDS_BRACE));
                _pend(parser, _part_expression(parser));
                while (!parser->skipping && _kind(parser) == token_kind_t::comma)
                {
                    _advance(parser);
                    _pend(parser, _part_expression(parser));
                }
                parser->ends = outer;
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::return_statement, mark, first_token, _previous(parser));
        }

        // `fail` and its error (08), which starts on its line.
        static uint32_t _fail_statement(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser);
            uint32_t error = _part_expression(parser);
            return parser->skipping ? 0 : _node(parser, node_kind_t::fail_statement, first_token, _previous(parser), error, 0);
        }

        // `export` where it can't stand (E1710): before an import, or before a definition in a function body. It is
        // read as absent.
        PYCO_SCRIPT_NOINLINE static void _misplaced_export(_parser_t *parser, uint32_t token)
        {
            diagnostics::report(parser->diagnostics, code_t::e1710, range(parser->tokens[token]));
        }

        // `name: T = value` or `name: T`, a local with its type written: E0205, the checker's (R12).
        static uint32_t _typed_declaration(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _pend(parser, _leaf(parser, node_kind_t::name));
            _advance(parser); // `:`
            _pend(parser, _part_type(parser));
            if (!parser->skipping && _kind(parser) == token_kind_t::equal)
            {
                _advance(parser);
                uint32_t outer = _follow(parser, parser->ends & ENDS_BRACE);
                _pend(parser, _part_expression(parser));
                parser->ends = outer;
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::typed_declaration, mark, first_token, _previous(parser));
        }

        // One statement (04): a block, `if`, `while`, `for`, `break`, `continue`, `return`, `defer`, a definition
        // (whose kinds a body does not hold are E0212, the checker's, R17), a label and its loop, or one that begins
        // with an expression. Annotations before one are E1910, and `export` before a definition in a body E1710.
        static uint32_t _statement(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            if (_kind(parser) == token_kind_t::at)
            {
                uint32_t mark = _mark(parser);
                _annotations(parser);
                if (parser->skipping)
                {
                    return _drop(parser, mark);
                }
                _misplaced_annotations(parser, mark);
                if (_line_ends(parser) || _kind(parser) == token_kind_t::right_brace)
                {
                    return 0;
                }
                first_token = parser->at;
                parser->statement = first_token;
            }
            if ((token_flags(_kind(parser)) & TOKEN_KEYWORD) && (_kind_ahead(parser, 1) == token_kind_t::colon_equal || _kind_ahead(parser, 1) == token_kind_t::colon_colon))
            {
                return _reserved(parser); // a keyword named as a local (E0119)
            }
            if (_kind(parser) == token_kind_t::keyword_export)
            {
                _misplaced_export(parser, parser->at);
                _advance(parser);
                first_token = parser->at;
                parser->statement = first_token;
            }
            switch (_kind(parser))
            {
            case token_kind_t::left_brace:
            {
                if (!_enter(parser))
                {
                    return 0;
                }
                uint32_t block = _block(parser);
                _leave(parser);
                return block;
            }
            case token_kind_t::keyword_if:
                return _if_statement(parser);
            case token_kind_t::keyword_while:
                return _while_statement(parser, 0);
            case token_kind_t::keyword_for:
                return _for_statement(parser, 0);
            case token_kind_t::keyword_break:
                return _jump(parser, node_kind_t::break_statement);
            case token_kind_t::keyword_continue:
                return _jump(parser, node_kind_t::continue_statement);
            case token_kind_t::keyword_return:
                return _return_statement(parser);
            case token_kind_t::keyword_fail:
                return _fail_statement(parser);
            case token_kind_t::keyword_defer:
            {
                _advance(parser);
                uint32_t block = _part_block(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::defer_statement, first_token, _previous(parser), block, 0);
            }
            case token_kind_t::plus_plus:
            case token_kind_t::minus_minus:
            {
                if (!_enter(parser))
                {
                    return 0;
                }
                uint32_t target = _expression(parser); // E0414, reported in _unary
                _leave(parser);
                return parser->skipping ? 0 : _node(parser, node_kind_t::increment, first_token, _previous(parser), target, 0);
            }
            case token_kind_t::identifier:
                if (_kind_ahead(parser, 1) == token_kind_t::colon)
                {
                    token_kind_t loop = _kind_ahead(parser, 2);
                    if (loop != token_kind_t::keyword_for && loop != token_kind_t::keyword_while)
                    {
                        return _typed_declaration(parser);
                    }
                    _advance(parser);
                    _advance(parser);
                    uint32_t label = _node(parser, node_kind_t::label, first_token, _previous(parser), 0, 0);
                    return loop == token_kind_t::keyword_for ? _for_statement(parser, label) : _while_statement(parser, label);
                }
                if (_definition_head(parser))
                {
                    return _definition(parser, _mark(parser), first_token, 0);
                }
                return _simple_statement(parser);
            default:
                if (_definition_head(parser))
                {
                    return _definition(parser, _mark(parser), first_token, 0);
                }
                return _simple_statement(parser);
            }
        }

        // ---- items and recovery (R3) --------------------------------------------------------------------------------

        // Whether a token can begin a statement, so that one standing where a statement has just ended is E0123 (01
        // rule 5) rather than E0121.
        static bool _begins_statement(token_kind_t kind)
        {
            switch (kind)
            {
            case token_kind_t::identifier:
            case token_kind_t::blank:
            case token_kind_t::keyword_this:
            case token_kind_t::keyword_if:
            case token_kind_t::keyword_while:
            case token_kind_t::keyword_for:
            case token_kind_t::keyword_return:
            case token_kind_t::keyword_fail:
            case token_kind_t::keyword_break:
            case token_kind_t::keyword_continue:
            case token_kind_t::keyword_defer:
            case token_kind_t::keyword_emit:
            case token_kind_t::keyword_match:
            case token_kind_t::keyword_await:
            case token_kind_t::keyword_try:
            case token_kind_t::keyword_async:
            case token_kind_t::keyword_export:
            case token_kind_t::keyword_import:
            case token_kind_t::at:
            case token_kind_t::plus_plus:
            case token_kind_t::minus_minus:
                return true;
            default:
                return false;
            }
        }

        // A second statement on the line where one has just ended (E0123), whose fix begins it on a line of its own at
        // the statement's depth. The compiler reads it as if a line ending stood before it (01 rule 5).
        PYCO_SCRIPT_NOINLINE static void _second_statement(_parser_t *parser, uint32_t statement)
        {
            diagnostics::report(parser->diagnostics, code_t::e0123, range(_token(parser)));
            diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("begin it on a line of its own"));
            _line_break_edit(parser, _gap(parser, parser->at - 1, parser->at), statement);
        }

        // `;` (E0106), read as the line ending it stands for. Its fix removes it, or, where a statement follows it on
        // its line, puts a line break in its place.
        PYCO_SCRIPT_NOINLINE static void _semicolon(_parser_t *parser, uint32_t statement)
        {
            uint32_t token = parser->at;
            const token_t &next = parser->tokens[token + 1];
            token_kind_t after = kind(next);
            bool follows = after != token_kind_t::end && after != token_kind_t::right_brace && after != token_kind_t::semicolon && !(next.flags & TOKEN_LINE_BREAK_BEFORE);
            diagnostics::report(parser->diagnostics, code_t::e0106, range(parser->tokens[token]));
            if (follows)
            {
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("put a line break in its place"));
                _line_break_edit(parser, {.start = parser->tokens[token].start, .end = next.start}, statement);
            }
            else
            {
                bool blank = token > 0 && _blank_gap(parser, token - 1, token);
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("remove it"));
                diagnostics::edit(parser->diagnostics, {.start = blank ? _end_of(parser, token - 1) : parser->tokens[token].start, .end = _end_of(parser, token)}, {});
            }
        }

        // The `;`s at the current token, each E0106.
        static void _semicolons(_parser_t *parser, uint32_t statement)
        {
            while (_kind(parser) == token_kind_t::semicolon)
            {
                _semicolon(parser, statement);
                _advance(parser);
            }
        }

        // After a statement: its line_end, `;` (E0106), or, when `in_block`, the block's `}` (01 rule 4). A token that
        // begins a statement is E0123, and anything else E0121.
        static void _end_statement(_parser_t *parser, uint32_t statement, bool in_block)
        {
            if (parser->skipping)
            {
                return;
            }
            if (_kind(parser) == token_kind_t::semicolon)
            {
                _semicolons(parser, statement);
                return;
            }
            if (_line_ends(parser) || (in_block && _kind(parser) == token_kind_t::right_brace))
            {
                return;
            }
            if (_begins_statement(_kind(parser)))
            {
                _second_statement(parser, statement);
                return;
            }
            _expected(parser, core::text("the end of the line"));
        }

        // Whether a definition starts at the current token, which a line break comes before (R3's third tier):
        // `import`, `export`, `@`, `from m import` (E1707's), or a definition's head. No head followed by `::` stands
        // inside an expression, so a skip that stops here never cuts a line that goes on, `b.c(1)` after `1 + *`
        // among them.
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
            if (current == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::identifier && core::equal(_text(parser, parser->at), core::text("from")))
            {
                return true;
            }
            return current == token_kind_t::identifier && _definition_head(parser);
        }

        // Whether a statement that can't go on with an expression begins at the current token: `return`, `fail`,
        // `while`, `for`, `break`, `continue`, `defer`, `name :=`, or a label and its loop.
        static bool _statement_starts(const _parser_t *parser)
        {
            switch (_kind(parser))
            {
            case token_kind_t::keyword_return:
            case token_kind_t::keyword_fail:
            case token_kind_t::keyword_while:
            case token_kind_t::keyword_for:
            case token_kind_t::keyword_break:
            case token_kind_t::keyword_continue:
            case token_kind_t::keyword_defer:
                return true;
            case token_kind_t::identifier:
            {
                token_kind_t next = _kind_ahead(parser, 1);
                token_kind_t loop = _kind_ahead(parser, 2);
                return next == token_kind_t::colon_equal || (next == token_kind_t::colon && (loop == token_kind_t::keyword_for || loop == token_kind_t::keyword_while));
            }
            default:
                return false;
            }
        }

        // Whether the current token, on a new line and not the first of the statement being parsed, begins an item
        // that no expression goes on with: where an operand was expected that is E0121, and a skip stops there.
        static bool _starts_line_of_its_own(const _parser_t *parser)
        {
            if (parser->at == parser->statement || !(_token(parser).flags & TOKEN_LINE_BREAK_BEFORE))
            {
                return false;
            }
            return _definition_starts(parser) || _statement_starts(parser);
        }

        // Skips the rest of an item that holds an error (R3) to the first of:
        // - its statement's end, the next line_end (01 rule 2) or `;`, so a line that ends in an operator or a `,` is
        //   skipped with the line it goes on to;
        // - a line that begins a definition or a statement no expression goes on with, even where rule 2 reads it as
        //   going on from the broken line before;
        // - when `in_block`, the `}` that closes the block, which it leaves for the block;
        // - the end of the file.
        // Each stop is outside the brackets opened since. It takes one token at least, so its block always moves on.
        static void _skip(_parser_t *parser, uint32_t first_token, bool in_block)
        {
            uint32_t depth = 0;
            bool moved = parser->at > first_token;
            while (_kind(parser) != token_kind_t::end)
            {
                if (depth == 0 && in_block && _kind(parser) == token_kind_t::right_brace && moved)
                {
                    break;
                }
                if (moved && depth == 0 && (_line_end_before(parser) || _kind(parser) == token_kind_t::semicolon || ((_token(parser).flags & TOKEN_LINE_BREAK_BEFORE) && (_definition_starts(parser) || _statement_starts(parser)))))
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

        // Where the body of a definition whose header is broken begins, so that its statements' errors are each
        // reported (R3, the reading's Q3): a `{` on the line of the error, outside the brackets opened since, that ends
        // its line or closes at once. 0 when there is none.
        static uint32_t _header_body(const _parser_t *parser)
        {
            uint32_t depth = 0;
            for (uint32_t at = parser->at; at < parser->last; at++)
            {
                const token_t &token = parser->tokens[at];
                if (at > parser->at && depth == 0 && (token.flags & TOKEN_LINE_BREAK_BEFORE) && (token_flags(kind(parser->tokens[at - 1])) & TOKEN_ENDS_LINE))
                {
                    return 0;
                }
                switch (kind(token))
                {
                case token_kind_t::left_parenthesis:
                case token_kind_t::left_bracket:
                    depth++;
                    break;
                case token_kind_t::left_brace:
                {
                    const token_t &next = parser->tokens[at + 1];
                    if (depth == 0 && ((next.flags & TOKEN_LINE_BREAK_BEFORE) || kind(next) == token_kind_t::right_brace))
                    {
                        return at;
                    }
                    depth++;
                    break;
                }
                case token_kind_t::right_parenthesis:
                case token_kind_t::right_bracket:
                case token_kind_t::right_brace:
                    depth = depth ? depth - 1 : 0;
                    break;
                default:
                    break;
                }
            }
            return 0;
        }

        // A statement skipped for its error that began `names :=` (07-1's audit): the declaration of those names, its
        // value an error node over the rest, so the checker declares them in error and a later use is no second
        // report of the one mistake. 0 for any other statement.
        static uint32_t _declaration_in_error(_parser_t *parser, uint32_t first_token)
        {
            uint32_t last_token = _previous(parser);
            uint32_t assign = first_token;
            while (true)
            {
                token_kind_t bound = kind(parser->tokens[assign]);
                if ((bound != token_kind_t::identifier && bound != token_kind_t::blank) || assign + 1 > last_token)
                {
                    return 0;
                }
                token_kind_t after = kind(parser->tokens[assign + 1]);
                if (after == token_kind_t::colon_equal)
                {
                    assign++;
                    break;
                }
                if (after != token_kind_t::comma || assign + 2 > last_token)
                {
                    return 0;
                }
                assign += 2;
            }
            uint32_t mark = _mark(parser);
            for (uint32_t token = first_token; token < assign; token += 2)
            {
                _pend(parser, _node(parser, kind(parser->tokens[token]) == token_kind_t::blank ? node_kind_t::blank : node_kind_t::name, token, token, 0, 0));
            }
            if (parser->refused)
            {
                return _drop(parser, mark);
            }
            uint32_t bindings = _list(parser, node_kind_t::bindings, mark, first_token, assign - 1);
            uint32_t value_token = assign < last_token ? assign + 1 : assign;
            _pend(parser, _node(parser, node_kind_t::error, value_token, last_token, 0, 0));
            uint32_t values = parser->refused ? 0 : _list(parser, node_kind_t::expressions, mark, value_token, last_token);
            return parser->refused ? 0 : _node(parser, node_kind_t::declaration, first_token, last_token, bindings, values);
        }

        // One item, made by `parse`: a statement, a match arm or the module's, with recovery. One that holds an error
        // becomes one error node over its tokens, skipped to its end (R3), and what it built is dropped. `in_block`
        // says a block's `}` may end it. Whether it holds one or not, one with an error in it is marked (AQ566).
        static uint32_t _item(_parser_t *parser, _parse_t parse, bool in_block)
        {
            uint32_t errors = diagnostics::errors_reported(parser->diagnostics);
            uint32_t first_token = parser->at;
            bool definition = _kind(parser) == token_kind_t::at || _kind(parser) == token_kind_t::keyword_export || _definition_head(parser);
            uint32_t nodes = parser->tree->nodes.count;
            uint32_t extra = parser->tree->extra.count;
            uint32_t pending = parser->pending.count;
            uint32_t open_chains = parser->open_chains.count;
            uint32_t level = parser->level;
            uint32_t brackets = parser->brackets;
            uint32_t header = parser->header;
            uint32_t ends = parser->ends;
            uint32_t statement = parser->statement;
            parser->statement = first_token;
            uint32_t item = parse(parser);
            _end_statement(parser, first_token, in_block);
            parser->statement = statement;
            if (!parser->skipping)
            {
                return _marked(parser, item, first_token, errors);
            }
            parser->level = level;
            parser->brackets = brackets;
            parser->header = header;
            parser->ends = ends;
            uint32_t body = definition && !parser->refused ? _header_body(parser) : 0;
            if (body)
            {
                // The body is parsed for its diagnostics alone: what it builds is dropped with the rest.
                parser->at = body;
                parser->skipping = false;
                parser->bodies++;
                _block(parser);
                parser->bodies--;
                parser->skipping = true;
            }
            _skip(parser, first_token, in_block);
            parser->tree->nodes.count = nodes;
            parser->tree->extra.count = extra;
            parser->pending.count = pending;
            parser->open_chains.count = open_chains;
            if (parser->refused)
            {
                return 0;
            }
            uint32_t error = in_block ? _declaration_in_error(parser, first_token) : 0;
            error = error ? error : _node(parser, node_kind_t::error, first_token, _previous(parser), 0, 0);
            parser->skipping = parser->refused;
            _semicolons(parser, first_token);
            return _marked(parser, error, first_token, errors);
        }

        // ---- the module (17) ----------------------------------------------------------------------------------------

        // `import a.b`, `import a.b as c` or `import a.b { d, e }`. Both `as` and a list is E1714, at the `as` and its
        // name, and the import keeps both.
        static uint32_t _import(_parser_t *parser, uint32_t first_token)
        {
            _advance(parser); // `import`
            uint32_t mark = _mark(parser);
            uint32_t path_token = parser->at;
            uint32_t path_mark = _mark(parser);
            _pend(parser, _definition_name(parser, core::text("a module's path")));
            while (!parser->skipping && _kind(parser) == token_kind_t::dot)
            {
                _advance(parser);
                _pend(parser, _definition_name(parser, core::text("a module's name")));
            }
            _pend(parser, parser->skipping ? _drop(parser, path_mark) : _list(parser, node_kind_t::module_path, path_mark, path_token, _previous(parser)));
            uint32_t alias_token = parser->at;
            bool aliased = !parser->skipping && _kind(parser) == token_kind_t::keyword_as;
            if (aliased)
            {
                _advance(parser);
                _pend(parser, _definition_name(parser, core::text("a name")));
            }
            if (!parser->skipping && _kind(parser) == token_kind_t::left_brace)
            {
                if (aliased)
                {
                    diagnostics::report(parser->diagnostics, code_t::e1714, _span(parser, alias_token, _previous(parser)));
                }
                uint32_t names_token = parser->at;
                _advance(parser);
                parser->brackets++;
                uint32_t names_mark = _mark(parser);
                // A list holds a name at least (17's grammar), so `{ }` is E0121 at its `}`; a comma may end it.
                for (bool first = true; !parser->skipping && (first || _kind(parser) != token_kind_t::right_brace); first = false)
                {
                    _pend(parser, _definition_name(parser, core::text("a name")));
                    if (_kind(parser) != token_kind_t::comma)
                    {
                        break;
                    }
                    _advance(parser);
                }
                if (_expect(parser, token_kind_t::right_brace))
                {
                    parser->brackets--;
                }
                _pend(parser, parser->skipping ? _drop(parser, names_mark) : _list(parser, node_kind_t::import_names, names_mark, names_token, _previous(parser)));
            }
            return parser->skipping ? _drop(parser, mark) : _list(parser, node_kind_t::import, mark, first_token, _previous(parser));
        }

        // `from m import a, b`, the spelling of other languages (E1707): its fix writes `import m { a, b }`, and it is
        // read so. `from` is not reserved; the line is recognized by its `import`.
        static uint32_t _from_import(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            _advance(parser); // `from`
            uint32_t mark = _mark(parser);
            uint32_t path_token = parser->at;
            uint32_t path_mark = _mark(parser);
            _pend(parser, _definition_name(parser, core::text("a module's path")));
            while (!parser->skipping && _kind(parser) == token_kind_t::dot)
            {
                _advance(parser);
                _pend(parser, _definition_name(parser, core::text("a module's name")));
            }
            uint32_t path_last = _previous(parser);
            _pend(parser, parser->skipping ? _drop(parser, path_mark) : _list(parser, node_kind_t::module_path, path_mark, path_token, path_last));
            if (!_expect(parser, token_kind_t::keyword_import))
            {
                return _drop(parser, mark);
            }
            uint32_t names_token = parser->at;
            uint32_t names_mark = _mark(parser);
            while (!parser->skipping)
            {
                _pend(parser, _definition_name(parser, core::text("a name")));
                if (_kind(parser) != token_kind_t::comma)
                {
                    break;
                }
                _advance(parser);
            }
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            uint32_t names_last = _previous(parser);
            _pend(parser, _list(parser, node_kind_t::import_names, names_mark, names_token, names_last));
            core::string_builder_t written = {.bytes = {.allocator = parser->tree->allocator}};
            bool built = core::append(&written, core::text("import ")) && core::append(&written, source::text(parser->registry, _span(parser, path_token, path_last)));
            built = built && core::append(&written, core::text(" { ")) && core::append(&written, source::text(parser->registry, _span(parser, names_token, names_last))) && core::append(&written, core::text(" }"));
            source::range_t whole = _span(parser, first_token, names_last);
            diagnostics::report(parser->diagnostics, code_t::e1707, whole);
            if (built)
            {
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("write a selective import"));
                diagnostics::edit(parser->diagnostics, whole, core::view(&written));
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&written);
            return _list(parser, node_kind_t::import, mark, first_token, names_last);
        }

        // An import after a definition (E1701): the fix moves it to the top of the file, after the imports there, with
        // its line when it stands on one of its own.
        PYCO_SCRIPT_NOINLINE static void _late_import(_parser_t *parser, uint32_t import)
        {
            source::range_t written = range(parser->tree, import);
            diagnostics::report(parser->diagnostics, code_t::e1701, written);
            // Lines and offsets alone, never columns, so a long line costs each import nothing (003-05-2's AL2 sweep).
            uint32_t base = source::file(parser->registry, parser->tree->file).base;
            uint32_t line = source::line_of(parser->registry, written.start);
            core::view_t<const uint32_t> starts = source::line_starts(parser->registry, parser->tree->file);
            uint32_t first = _first_token(parser, import);
            uint32_t after = _last_token(parser, import) + 1;
            bool alone = (first == 0 || (parser->tokens[first].flags & TOKEN_LINE_BREAK_BEFORE)) && (after >= parser->last || (parser->tokens[after].flags & TOKEN_LINE_BREAK_BEFORE));
            uint32_t line_start = starts.data[line - 1];
            if (!alone)
            {
                bool blank = first > 0 && _blank_gap(parser, first - 1, first);
                line_start = (blank ? _end_of(parser, first - 1)._value : written.start._value) - base;
            }
            uint32_t next_start = line < starts.count ? starts.data[line] : source::file(parser->registry, parser->tree->file).text.length;
            next_start = alone ? next_start : written.end._value - base;
            if (parser->imports_end >= line_start)
            {
                return; // no top lies before it to move it to: what came before it shares the imports' line
            }
            core::string_builder_t moved = {.bytes = {.allocator = parser->tree->allocator}};
            if (core::append(&moved, source::text(parser->registry, written)) && core::append_byte(&moved, '\n'))
            {
                diagnostics::fix(parser->diagnostics, diagnostics::applicability_t::machine, core::text("move the import to the top"));
                source::location_t top = source::location(parser->registry, parser->tree->file, parser->imports_end);
                diagnostics::edit(parser->diagnostics, {.start = top, .end = top}, core::view(&moved));
                source::location_t from = source::location(parser->registry, parser->tree->file, line_start);
                source::location_t to = source::location(parser->registry, parser->tree->file, next_start);
                diagnostics::edit(parser->diagnostics, {.start = from, .end = to}, {});
            }
            else
            {
                _refuse(parser);
            }
            core::destroy(&moved);
        }

        // Where an import that came late moves to: the start of the line after `import`, the last of the imports
        // that begin the file.
        static void _imports_end_after(_parser_t *parser, uint32_t import)
        {
            uint32_t line = source::line_of(parser->registry, range(parser->tree, import).end);
            core::view_t<const uint32_t> starts = source::line_starts(parser->registry, parser->tree->file);
            parser->imports_end = line < starts.count ? starts.data[line] : source::file(parser->registry, parser->tree->file).text.length;
        }

        // One item of the module (17): an import, which comes before every definition (E1701), a definition with its
        // annotations and `export`, or a statement, which E0213 refuses (the checker's, R16).
        static uint32_t _module_item(_parser_t *parser)
        {
            uint32_t first_token = parser->at;
            uint32_t mark = _mark(parser);
            _annotations(parser);
            if (parser->skipping)
            {
                return _drop(parser, mark);
            }
            uint8_t flags = 0;
            uint32_t export_token = parser->at;
            if (_kind(parser) == token_kind_t::keyword_export)
            {
                flags = NODE_EXPORTED;
                _advance(parser);
            }
            bool from = _kind(parser) == token_kind_t::identifier && _kind_ahead(parser, 1) == token_kind_t::identifier && core::equal(_text(parser, parser->at), core::text("from"));
            if (_kind(parser) == token_kind_t::keyword_import || from)
            {
                if (parser->pending.count > mark)
                {
                    _misplaced_annotations(parser, mark);
                }
                if (flags)
                {
                    _misplaced_export(parser, export_token);
                }
                uint32_t import = from ? _from_import(parser) : _import(parser, parser->at);
                if (parser->skipping)
                {
                    return 0;
                }
                if (parser->definitions_seen)
                {
                    _late_import(parser, import);
                }
                else
                {
                    _imports_end_after(parser, import);
                }
                return import;
            }
            parser->definitions_seen = true;
            if (_definition_head(parser))
            {
                return _definition(parser, mark, first_token, flags);
            }
            if (flags)
            {
                _drop(parser, mark);
                const bool annotated = _kind(parser) == token_kind_t::at;
                _expected(parser, core::text("a definition"));
                if (annotated)
                {
                    diagnostics::note(parser->diagnostics, core::text("annotations come first: `@name export update :: ...`"));
                }
                return 0;
            }
            if (parser->pending.count > mark)
            {
                _misplaced_annotations(parser, mark);
                if (_kind(parser) == token_kind_t::end)
                {
                    return 0;
                }
                parser->statement = parser->at;
            }
            return _statement(parser);
        }

        static void _module(_parser_t *parser)
        {
            uint32_t mark = _mark(parser);
            while (_kind(parser) != token_kind_t::end && !parser->refused)
            {
                [[maybe_unused]] uint32_t before = parser->at;
                uint32_t item = _item(parser, _module_item, false);
                PYCO_SCRIPT_ASSERT(parser->refused || parser->at > before, "each item of the module takes a token");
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
                .statement = 0,
                .header = 0,
                .ends = 0,
                .line_operator = UINT32_MAX,
                .type_site = {.place = _type_place_t::none, .level = 0},
                .bodies = 0,
                .definitions_seen = false,
                .imports_end = 0,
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
} // namespace pyco_script
