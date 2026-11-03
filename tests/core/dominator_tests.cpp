// tests/core/dominator_tests.cpp - core's immediate dominators (core/dominators.h, plans/005-data 01 R18), the one
// routine both verifiers call: on random graphs, nodes not reached among them, each node's dominators by the chain of
// immediate dominators against a brute force, a node dominating another when the other is no longer reached from the
// entry with it taken out; and the tree's children against its immediate dominators.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>

using namespace pyco_script;

namespace
{
    constexpr uint32_t _NODES = 40;

    struct _graph_t
    {
        uint32_t count;
        bool edge[_NODES][_NODES];
    };

    // Whether `target` is reached from node 0 with `removed` taken out (UINT32_MAX for none).
    bool _reached(const _graph_t &graph, uint32_t target, uint32_t removed)
    {
        bool seen[_NODES] = {};
        uint32_t stack[_NODES] = {};
        uint32_t depth = 0;
        if (removed == 0)
        {
            return false;
        }
        seen[0] = true;
        stack[depth++] = 0;
        while (depth > 0)
        {
            uint32_t node = stack[--depth];
            for (uint32_t next = 0; next < graph.count; next++)
            {
                if (graph.edge[node][next] && !seen[next] && next != removed)
                {
                    seen[next] = true;
                    stack[depth++] = next;
                }
            }
        }
        return seen[target];
    }
} // namespace

void dominators_hold_on_random_graphs(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t graphs = 0;
    uint32_t unreached = 0;
    bool held = true;
    for (; graphs < 2000 && held; graphs++)
    {
        _graph_t graph = {.count = 1 + test::below(&random, _NODES), .edge = {}};
        for (uint32_t node = 0; node < graph.count; node++)
        {
            // Mostly a chain on, then a few edges anywhere, back edges and self loops among them; some nodes left
            // without the chain's edge, so some are not reached.
            if (node + 1 < graph.count && test::below(&random, 8) != 0)
            {
                graph.edge[node][node + 1] = true;
            }
            for (uint32_t extra = test::below(&random, 3); extra > 0; extra--)
            {
                graph.edge[node][test::below(&random, graph.count)] = true;
            }
        }
        // Predecessors in CSR form, and the walk's preorder from the entry, as both verifiers make them.
        uint32_t first_predecessor[_NODES + 1] = {};
        uint32_t predecessors[_NODES * _NODES] = {};
        for (uint32_t from = 0; from < graph.count; from++)
        {
            for (uint32_t to = 0; to < graph.count; to++)
            {
                first_predecessor[to + 1] += graph.edge[from][to] ? 1 : 0;
            }
        }
        for (uint32_t node = 0; node < graph.count; node++)
        {
            first_predecessor[node + 1] += first_predecessor[node];
        }
        uint32_t filled[_NODES] = {};
        for (uint32_t from = 0; from < graph.count; from++)
        {
            for (uint32_t to = 0; to < graph.count; to++)
            {
                if (graph.edge[from][to])
                {
                    predecessors[first_predecessor[to] + filled[to]++] = from;
                }
            }
        }
        uint32_t preorder[_NODES] = {};
        uint32_t vertex[_NODES + 1] = {};
        uint32_t parent[_NODES + 1] = {};
        uint32_t stack[2 * _NODES] = {};
        uint32_t depth = 0;
        uint32_t number = 1;
        preorder[0] = number;
        vertex[number] = 0;
        stack[depth++] = 0;
        stack[depth++] = 0;
        while (depth > 0)
        {
            uint32_t node = stack[depth - 2];
            uint32_t next = stack[depth - 1];
            if (next >= graph.count)
            {
                depth -= 2;
                continue;
            }
            stack[depth - 1]++;
            if (!graph.edge[node][next] || preorder[next] != 0)
            {
                continue;
            }
            preorder[next] = ++number;
            vertex[number] = next;
            parent[number] = preorder[node];
            stack[depth++] = next;
            stack[depth++] = 0;
        }
        uint32_t semi[_NODES + 1] = {};
        uint32_t immediate[_NODES + 1] = {};
        uint32_t ancestor[_NODES + 1] = {};
        uint32_t label[_NODES + 1] = {};
        uint32_t bucket[_NODES + 1] = {};
        uint32_t bucket_next[_NODES + 1] = {};
        uint32_t path[_NODES + 1] = {};
        uint32_t dominator[_NODES] = {};
        for (uint32_t node = 0; node < graph.count; node++)
        {
            dominator[node] = UINT32_MAX;
        }
        core::dominators({.count = graph.count, .first_predecessor = first_predecessor, .predecessors = predecessors, .preorder = preorder, .vertex = vertex, .parent = parent, .reached = number},
                         {.semi = semi, .immediate = immediate, .ancestor = ancestor, .label = label, .bucket = bucket, .bucket_next = bucket_next, .stack = path}, dominator);
        // Each reached node's dominators, by its chain of immediate dominators, against the brute force; a node not
        // reached left as it was.
        for (uint32_t node = 0; node < graph.count && held; node++)
        {
            if (preorder[node] == 0)
            {
                unreached++;
                held = dominator[node] == UINT32_MAX;
                continue;
            }
            bool chained[_NODES] = {};
            for (uint32_t at = node;; at = dominator[at])
            {
                chained[at] = true;
                if (at == 0)
                {
                    break;
                }
            }
            for (uint32_t other = 0; other < graph.count && held; other++)
            {
                bool dominates = other == node || (preorder[other] != 0 && !_reached(graph, node, other));
                held = dominates == chained[other];
                if (!held)
                {
                    printf("graph %u of %u nodes: node %u's dominators by the routine and by brute force differ at %u\n", graphs, graph.count, node, other);
                }
            }
        }
        // The tree's children from its immediate dominators, when every node is reached.
        if (held && number == graph.count && graph.count > 0)
        {
            uint32_t first_child[_NODES + 1] = {};
            uint32_t children[_NODES] = {};
            uint32_t placed[_NODES] = {};
            core::dominator_children(graph.count, dominator, first_child, children, placed);
            for (uint32_t node = 0; node < graph.count && held; node++)
            {
                for (uint32_t child = first_child[node]; child < first_child[node + 1] && held; child++)
                {
                    held = dominator[children[child]] == node && children[child] != 0 && (child == first_child[node] || children[child - 1] < children[child]);
                }
            }
            held = held && first_child[graph.count] == graph.count - 1;
        }
    }
    printf("pyco-script-core-tests: dominators on %u random graphs, %u nodes not reached among them\n", graphs, unreached);
    PYCO_SCRIPT_CHECK(context, held && graphs == 2000 && unreached > 0);
}
