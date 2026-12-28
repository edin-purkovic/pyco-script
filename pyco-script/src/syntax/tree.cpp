// syntax/tree.cpp - the syntax tree's node table and its reading (syntax.h): a node's children through its layout, its
// range through its tokens, and whether a finished tree keeps the invariants walks rely on. The parser (parser.cpp)
// builds trees; the dump (syntax_dump.cpp) and every later stage read them only through these.

#include "syntax.h"

namespace pyco_script
{
    namespace syntax
    {
        struct _node_row_t
        {
            const char *name;
            node_layout_t layout;
        };

        static const _node_row_t _NODES[] = {
#define PYCO_SCRIPT_NODE(name, dump_name, layout) {dump_name, node_layout_t::layout},
#include "nodes.inc"
#undef PYCO_SCRIPT_NODE
        };

        core::string_view_t node_name(node_kind_t kind)
        {
            return core::text(_NODES[static_cast<uint32_t>(kind)].name);
        }

        node_layout_t node_layout(node_kind_t kind)
        {
            return _NODES[static_cast<uint32_t>(kind)].layout;
        }

        uint32_t node_kind_count()
        {
            return PYCO_SCRIPT_COUNT_OF(_NODES);
        }

        uint32_t child_count(const tree_t *tree, uint32_t node)
        {
            const node_t &shown = core::at(&tree->nodes, node);
            switch (node_layout(kind(shown)))
            {
            case node_layout_t::leaf:
                return 0;
            case node_layout_t::one:
                return 1;
            case node_layout_t::two:
                return 2;
            case node_layout_t::list:
            case node_layout_t::operators:
                return shown.second;
            }
            return 0;
        }

        uint32_t child(const tree_t *tree, uint32_t node, uint32_t index)
        {
            const node_t &shown = core::at(&tree->nodes, node);
            PYCO_SCRIPT_ASSERT(index < child_count(tree, node), "a child the node has");
            switch (node_layout(kind(shown)))
            {
            case node_layout_t::leaf:
                return 0;
            case node_layout_t::one:
                return shown.first;
            case node_layout_t::two:
                return index == 0 ? shown.first : shown.second;
            case node_layout_t::list:
            case node_layout_t::operators:
                return core::at(&tree->extra, shown.first + index);
            }
            return 0;
        }

        uint32_t past_annotations(const tree_t *tree, uint32_t node)
        {
            const uint32_t count = child_count(tree, node);
            uint32_t index = 0;
            while (index < count && kind(core::at(&tree->nodes, child(tree, node, index))) == node_kind_t::annotation)
            {
                index++;
            }
            return index;
        }

        uint32_t operator_token(const tree_t *tree, uint32_t node, uint32_t index)
        {
            const node_t &shown = core::at(&tree->nodes, node);
            PYCO_SCRIPT_ASSERT(node_layout(kind(shown)) == node_layout_t::operators && index > 0 && index < shown.second, "an operator the node has");
            return core::at(&tree->extra, shown.first + shown.second + index - 1);
        }

        bool type_shaped(const tree_t *tree, uint32_t node)
        {
            node_kind_t made = kind(core::at(&tree->nodes, node));
            switch (made)
            {
            case node_kind_t::name:
            case node_kind_t::array_type:
            case node_kind_t::fixed_array_type:
            case node_kind_t::map_type:
            case node_kind_t::optional_type:
            case node_kind_t::result_type:
            case node_kind_t::function_type:
            case node_kind_t::task_type:
                return true;
            case node_kind_t::map_literal:
            {
                // `[K: V]` read where an expression could stand, with no `{` after it: a map type wherever a type is
                // required (`type_kind`).
                if (child_count(tree, node) != 1)
                {
                    return false;
                }
                uint32_t entry = child(tree, node, 0);
                return type_shaped(tree, child(tree, entry, 0)) && type_shaped(tree, child(tree, entry, 1));
            }
            case node_kind_t::postfix:
            {
                uint32_t count = child_count(tree, node);
                if (count > 3 || kind(core::at(&tree->nodes, child(tree, node, 0))) != node_kind_t::name)
                {
                    return false;
                }
                uint32_t index = 1;
                uint32_t suffix = child(tree, node, index);
                if (kind(core::at(&tree->nodes, suffix)) == node_kind_t::selector)
                {
                    if (kind(core::at(&tree->tokens.tokens, core::at(&tree->nodes, suffix).first_token)) != token_kind_t::dot)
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
                if (index + 1 != count || kind(core::at(&tree->nodes, suffix)) != node_kind_t::bracket)
                {
                    return false;
                }
                for (uint32_t item = 0; item < child_count(tree, suffix); item++)
                {
                    if (!type_shaped(tree, child(tree, suffix, item)))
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

        node_kind_t type_kind(const tree_t *tree, uint32_t node)
        {
            node_kind_t made = kind(core::at(&tree->nodes, node));
            return made == node_kind_t::map_literal && type_shaped(tree, node) ? node_kind_t::map_type : made;
        }

        uint32_t map_type_part(const tree_t *tree, uint32_t node, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(type_kind(tree, node) == node_kind_t::map_type && index < 2, "a map type's key or value");
            bool literal = kind(core::at(&tree->nodes, node)) == node_kind_t::map_literal;
            return child(tree, literal ? child(tree, node, 0) : node, index);
        }

        // Whether `written` is an operator a node of `made` may hold (the parser's reading of each, E0312's, E0313's
        // and E0314's trees included).
        static bool _operator_of_kind(node_kind_t made, token_kind_t written)
        {
            switch (made)
            {
            case node_kind_t::sum:
                return written == token_kind_t::plus || written == token_kind_t::minus;
            case node_kind_t::product:
                return written == token_kind_t::star || written == token_kind_t::slash || written == token_kind_t::percent || written == token_kind_t::star_star;
            case node_kind_t::shift:
                return written == token_kind_t::shift_left || written == token_kind_t::shift_right;
            case node_kind_t::bit_and:
                return written == token_kind_t::ampersand;
            case node_kind_t::bit_or:
                return written == token_kind_t::bar;
            case node_kind_t::bit_xor:
                return written == token_kind_t::caret;
            case node_kind_t::logic_and:
                return written == token_kind_t::and_and || written == token_kind_t::keyword_and;
            case node_kind_t::logic_or:
                return written == token_kind_t::bar_bar || written == token_kind_t::keyword_or;
            case node_kind_t::fallback:
                return written == token_kind_t::question_question;
            case node_kind_t::comparison:
                return written == token_kind_t::equal_equal || written == token_kind_t::bang_equal || written == token_kind_t::less || written == token_kind_t::less_equal || written == token_kind_t::greater ||
                       written == token_kind_t::greater_equal;
            case node_kind_t::compound_assignment:
                return written == token_kind_t::plus_equal || written == token_kind_t::minus_equal || written == token_kind_t::star_equal || written == token_kind_t::slash_equal || written == token_kind_t::percent_equal ||
                       written == token_kind_t::ampersand_equal || written == token_kind_t::bar_equal || written == token_kind_t::caret_equal || written == token_kind_t::shift_left_equal || written == token_kind_t::shift_right_equal;
            default:
                return false;
            }
        }

        // Whether a node of the `operators` layout keeps its run whole: two children at least, exactly two for a
        // comparison and a compound assignment, and each operator one of its kind's, after the child before it and
        // before its own.
        static bool _operators_well_formed(const tree_t *tree, uint32_t node)
        {
            const node_t &shown = tree->nodes.data[node];
            uint32_t count = shown.second;
            bool pair = kind(shown) == node_kind_t::comparison || kind(shown) == node_kind_t::compound_assignment;
            if (count < 2 || (pair && count != 2) || shown.first > tree->extra.count || 2 * count - 1 > tree->extra.count - shown.first)
            {
                return false;
            }
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t before = tree->extra.data[shown.first + index - 1];
                uint32_t after = tree->extra.data[shown.first + index];
                uint32_t written = tree->extra.data[shown.first + count + index - 1];
                if (before >= tree->nodes.count || after >= tree->nodes.count || written >= tree->tokens.tokens.count || !_operator_of_kind(kind(shown), kind(tree->tokens.tokens.data[written])))
                {
                    return false;
                }
                if (written <= tree->nodes.data[before].last_token || written >= tree->nodes.data[after].first_token)
                {
                    return false;
                }
            }
            return true;
        }

        bool well_formed(const tree_t *tree)
        {
            for (uint32_t node = 0; node < tree->nodes.count; node++)
            {
                const node_t &shown = tree->nodes.data[node];
                if (shown._kind >= node_kind_count() || shown.first_token > shown.last_token || shown.last_token >= tree->tokens.tokens.count)
                {
                    return false;
                }
                if (node_layout(kind(shown)) == node_layout_t::list && (shown.first > tree->extra.count || shown.second > tree->extra.count - shown.first))
                {
                    return false;
                }
                if (node_layout(kind(shown)) == node_layout_t::operators && !_operators_well_formed(tree, node))
                {
                    return false;
                }
                // The module, node 0, is made last but numbered first; every other parent comes after its children.
                for (uint32_t index = 0; index < child_count(tree, node); index++)
                {
                    uint32_t child_node = child(tree, node, index);
                    if (child_node == 0 || child_node >= tree->nodes.count || (node != 0 && child_node >= node))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        source::range_t range(const tree_t *tree, uint32_t node)
        {
            const node_t &shown = core::at(&tree->nodes, node);
            const token_t &first = core::at(&tree->tokens.tokens, shown.first_token);
            const token_t &last = core::at(&tree->tokens.tokens, shown.last_token);
            return {.start = first.start, .end = {._value = last.start._value + last.length}};
        }

        bool documentation(const tree_t *tree, uint32_t node, documentation_t *out)
        {
            uint32_t token = core::at(&tree->nodes, node).first_token;
            if (!(core::at(&tree->tokens.tokens, token).flags & TOKEN_DOCUMENTED))
            {
                return false;
            }
            // The runs are in token order: a binary search finds the one above `token`.
            const core::array_t<documentation_t> *runs = &tree->tokens.documentation;
            uint32_t low = 0;
            uint32_t high = runs->count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (runs->data[middle].token < token)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == runs->count || runs->data[low].token != token)
            {
                return false;
            }
            *out = runs->data[low];
            return true;
        }

        void destroy(tree_t *tree)
        {
            destroy(&tree->tokens);
            core::destroy(&tree->nodes);
            core::destroy(&tree->extra);
            *tree = {.allocator = tree->allocator};
        }
    } // namespace syntax
} // namespace pyco_script
