// syntax/tree.cpp - the syntax tree's node table and its reading (syntax.h): a node's children through its layout, its
// range through its tokens, and whether a finished tree keeps the invariants walks rely on. The parser (parser.cpp)
// builds trees; the dump (dump.cpp) and every later stage read them only through these.

#include "syntax.h"

namespace pyco
{
    namespace syntax
    {
        struct _node_row_t
        {
            const char *name;
            node_layout_t layout;
        };

        static const _node_row_t _NODES[] = {
#define PYCO_NODE(name, dump_name, layout) {dump_name, node_layout_t::layout},
#include "nodes.inc"
#undef PYCO_NODE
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
            return PYCO_COUNT_OF(_NODES);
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
                return shown.second;
            }
            return 0;
        }

        uint32_t child(const tree_t *tree, uint32_t node, uint32_t index)
        {
            const node_t &shown = core::at(&tree->nodes, node);
            PYCO_ASSERT(index < child_count(tree, node), "a child the node has");
            switch (node_layout(kind(shown)))
            {
            case node_layout_t::leaf:
                return 0;
            case node_layout_t::one:
                return shown.first;
            case node_layout_t::two:
                return index == 0 ? shown.first : shown.second;
            case node_layout_t::list:
                return core::at(&tree->extra, shown.first + index);
            }
            return 0;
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
} // namespace pyco
