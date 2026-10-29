// syntax/syntax_dump.cpp - the syntax tree as text (syntax.h, plans/003 02 K5), for golden tests and for reading a
// parse. Each node is a line, indented two spaces a level: `(kind text line:column-line:column`, then its children,
// then the `)` that closes it at the end of its last line. The text is the source's own: a name's or a literal's token,
// an operator, a member's `.name`, a definition's name. A chain's operands after the first begin with the operator
// before them, as `+ (name b ...)`. The dump recurses once per level of the tree, whose depth the parser bounds (R4).

#include "syntax.h"

namespace pyco_script
{
    namespace syntax
    {
        struct _dump_t
        {
            const tree_t *tree;
            const source::registry_t *registry;
            core::string_builder_t *out;
            dump_options_t options;
            bool written; // false once `out` can't grow
        };

        static void _append(_dump_t *dump, core::string_view_t text)
        {
            dump->written = dump->written && core::append(dump->out, text);
        }

        static core::string_view_t _token_text(const _dump_t *dump, uint32_t token)
        {
            return source::text(dump->registry, range(core::at(&dump->tree->tokens.tokens, token)));
        }

        static void _position(_dump_t *dump, source::location_t location)
        {
            source::position_t position = source::position(dump->registry, location);
            dump->written = dump->written && core::append_unsigned(dump->out, position.line) && core::append_byte(dump->out, ':') && core::append_unsigned(dump->out, position.column);
        }

        // What a node's line shows after its kind, or nothing.
        static core::string_view_t _shown_text(const _dump_t *dump, uint32_t node)
        {
            const node_t &shown = core::at(&dump->tree->nodes, node);
            switch (kind(shown))
            {
            case node_kind_t::name:
            case node_kind_t::blank:
            case node_kind_t::integer:
            case node_kind_t::floating:
            case node_kind_t::string:
            case node_kind_t::string_part:
            case node_kind_t::character:
            case node_kind_t::boolean:
            case node_kind_t::unary:
            case node_kind_t::undotted_field_value:
            case node_kind_t::named_argument:
            case node_kind_t::label:
                return _token_text(dump, shown.first_token);
            case node_kind_t::implicit_case:
            case node_kind_t::selector:
                return source::text(dump->registry, range(dump->tree, node));
            case node_kind_t::case_pattern:
            {
                const source::range_t first = range(core::at(&dump->tree->tokens.tokens, shown.first_token));
                const source::range_t second = range(core::at(&dump->tree->tokens.tokens, shown.first_token + 1));
                return source::text(dump->registry, {.start = first.start, .end = second.end});
            }
            case node_kind_t::field_value:
                return _token_text(dump, shown.first_token + 1);
            case node_kind_t::comparison:
            case node_kind_t::compound_assignment:
                return _token_text(dump, operator_token(dump->tree, node, 1));
            case node_kind_t::slice:
            case node_kind_t::range_pattern:
                return _token_text(dump, core::at(&dump->tree->nodes, shown.first).last_token + 1);
            case node_kind_t::range:
                return _token_text(dump, core::at(&dump->tree->nodes, core::at(&dump->tree->extra, shown.first)).last_token + 1);
            case node_kind_t::increment:
            {
                // `count++`, or E0414's `++count`, which the compiler reads as it
                uint32_t written = kind(core::at(&dump->tree->tokens.tokens, shown.first_token)) == token_kind_t::plus_plus || kind(core::at(&dump->tree->tokens.tokens, shown.first_token)) == token_kind_t::minus_minus ? shown.first_token : shown.last_token;
                return _token_text(dump, written);
            }
            case node_kind_t::interpolation:
                return shown.flags & NODE_FORMATTED ? _token_text(dump, shown.last_token) : core::string_view_t{};
            case node_kind_t::parameter_type:
                return shown.flags & NODE_MUTABLE ? core::text("&mutable") : core::text("&");
            case node_kind_t::function_type:
                return shown.flags & NODE_ASYNC ? core::text("async") : core::string_view_t{};
            default:
                return {};
            }
        }

        // The words a node's flags stand for, after its text: `export`, `mutable` and `async` before a definition's
        // name, and a parameter's or a loop item's mode.
        static void _flag_words(_dump_t *dump, uint32_t node)
        {
            const node_t &shown = core::at(&dump->tree->nodes, node);
            switch (kind(shown))
            {
            case node_kind_t::parameter:
            case node_kind_t::for_statement:
                if (shown.flags & NODE_REFERENCE)
                {
                    _append(dump, shown.flags & NODE_MUTABLE ? core::text(" &mutable") : core::text(" &"));
                }
                return;
            case node_kind_t::definition:
            case node_kind_t::distinct_definition:
            case node_kind_t::typed_definition:
            case node_kind_t::function_definition:
            case node_kind_t::method_definition:
            case node_kind_t::struct_definition:
            case node_kind_t::enum_definition:
            case node_kind_t::interface_definition:
            case node_kind_t::interface_member:
                if (shown.flags & NODE_EXPORTED)
                {
                    _append(dump, core::text(" export"));
                }
                if (shown.flags & NODE_MUTABLE)
                {
                    _append(dump, core::text(" mutable"));
                }
                if (shown.flags & NODE_ASYNC)
                {
                    _append(dump, core::text(" async"));
                }
                return;
            default:
                return;
            }
        }

        // Whether a node's operands after the first show the token before them: chains, and every part of a ternary.
        static bool _shows_operators(node_kind_t kind)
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
            case node_kind_t::ternary:
                return true;
            default:
                return false;
            }
        }

        static void _node(_dump_t *dump, uint32_t node, uint32_t depth, core::string_view_t before)
        {
            const tree_t *tree = dump->tree;
            dump->written = dump->written && core::append_repeated(dump->out, ' ', depth * 2);
            if (before.length)
            {
                _append(dump, before);
                _append(dump, core::text(" "));
            }
            node_kind_t made = kind(core::at(&tree->nodes, node));
            _append(dump, core::text("("));
            _append(dump, node_name(made));
            core::string_view_t text = _shown_text(dump, node);
            if (text.length)
            {
                _append(dump, core::text(" "));
                _append(dump, text);
            }
            _flag_words(dump, node);
            source::range_t spanned = range(tree, node);
            _append(dump, core::text(" "));
            _position(dump, spanned.start);
            _append(dump, core::text("-"));
            _position(dump, spanned.end);
            if (dump->options.annotate)
            {
                dump->written = dump->written && dump->options.annotate(dump->options.user_data, node, dump->out);
            }
            bool operators = _shows_operators(made);
            uint32_t count = child_count(tree, node);
            for (uint32_t index = 0; index < count && dump->written; index++)
            {
                uint32_t operand = child(tree, node, index);
                // A chain's operator as the parser recorded it, and a ternary's words by their places: `if` before each
                // condition, `then` before each arm, `else` before the last (AQ27).
                core::string_view_t shown_before = {};
                if (made == node_kind_t::ternary)
                {
                    shown_before = index + 1 == count ? core::text("else") : index % 2 == 1 ? core::text("then")
                                                                                            : core::text("if");
                }
                else if (operators && index > 0)
                {
                    shown_before = _token_text(dump, operator_token(tree, node, index));
                }
                _append(dump, core::text("\n"));
                _node(dump, operand, depth + 1, shown_before);
            }
            _append(dump, core::text(")"));
        }

        bool dump(const tree_t *tree, const source::registry_t *registry, core::string_builder_t *out, const dump_options_t &options)
        {
            _dump_t state = {.tree = tree, .registry = registry, .out = out, .options = options, .written = true};
            if (tree->nodes.count == 0)
            {
                return true;
            }
            _node(&state, 0, 0, {});
            _append(&state, core::text("\n"));
            return state.written;
        }
    } // namespace syntax
} // namespace pyco_script
