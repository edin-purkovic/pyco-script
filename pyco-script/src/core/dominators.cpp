// core/dominators.cpp - dominators.h: Lengauer and Tarjan's immediate dominators, moved from the IR verifier, whose
// earlier Cooper, Harvey and Kennedy walks were quadratic on a node of many predecessors under a chain of dominators,
// such as an `else if` chain's merge (003-06-1's AM1).

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        // Lengauer and Tarjan's `eval` in its simple form: the label of least semidominator on the forest's path from
        // `v` to its root, with that path compressed. The path is walked twice with an explicit stack, top first, as
        // the recursive `compress` would.
        static uint32_t _evaluate(const dominator_work_t &work, uint32_t v)
        {
            uint32_t *ancestor = work.ancestor;
            uint32_t *label = work.label;
            const uint32_t *semi = work.semi;
            if (ancestor[v] == 0)
            {
                return v;
            }
            uint32_t depth = 0;
            for (uint32_t at = v; ancestor[ancestor[at]] != 0; at = ancestor[at])
            {
                work.stack[depth++] = at;
            }
            while (depth > 0)
            {
                uint32_t at = work.stack[--depth];
                uint32_t above = ancestor[at];
                if (semi[label[above]] < semi[label[at]])
                {
                    label[at] = label[above];
                }
                ancestor[at] = ancestor[above];
            }
            return label[v];
        }

        void dominators(const flow_graph_t &graph, const dominator_work_t &work, uint32_t *dominator)
        {
            uint32_t reached = graph.reached;
            uint32_t *semi = work.semi;
            uint32_t *immediate = work.immediate;
            for (uint32_t number = 0; number <= reached; number++)
            {
                semi[number] = number;
                work.label[number] = number;
                immediate[number] = 0;
                work.ancestor[number] = 0;
                work.bucket[number] = 0;
                work.bucket_next[number] = 0;
            }
            // Semidominators in reverse preorder, each evaluated over a forest whose paths are compressed, then each
            // immediate dominator from its semidominator's.
            for (uint32_t w = reached; w >= 2; w--)
            {
                uint32_t node = graph.vertex[w];
                for (uint32_t edge = graph.first_predecessor[node]; edge < graph.first_predecessor[node + 1]; edge++)
                {
                    uint32_t from = graph.preorder[graph.predecessors[edge]];
                    if (from == 0)
                    {
                        continue; // a predecessor not reached constrains nothing
                    }
                    uint32_t u = _evaluate(work, from);
                    semi[w] = semi[u] < semi[w] ? semi[u] : semi[w];
                }
                // w waits in its semidominator's bucket, and joins its parent's tree in the forest.
                work.bucket_next[w] = work.bucket[semi[w]];
                work.bucket[semi[w]] = w;
                uint32_t parent = graph.parent[w];
                work.ancestor[w] = parent;
                for (uint32_t v = work.bucket[parent]; v != 0; v = work.bucket_next[v])
                {
                    uint32_t u = _evaluate(work, v);
                    immediate[v] = semi[u] < semi[v] ? u : parent;
                }
                work.bucket[parent] = 0;
            }
            for (uint32_t w = 2; w <= reached; w++)
            {
                if (immediate[w] != semi[w])
                {
                    immediate[w] = immediate[immediate[w]];
                }
            }
            if (reached > 0)
            {
                dominator[graph.vertex[1]] = graph.vertex[1];
            }
            for (uint32_t w = 2; w <= reached; w++)
            {
                dominator[graph.vertex[w]] = graph.vertex[immediate[w]];
            }
        }

        void dominator_children(uint32_t count, const uint32_t *dominator, uint32_t *first_child, uint32_t *children, uint32_t *placed)
        {
            for (uint32_t node = 0; node <= count; node++)
            {
                first_child[node] = 0;
            }
            for (uint32_t node = 1; node < count; node++)
            {
                first_child[dominator[node] + 1]++;
            }
            for (uint32_t node = 0; node < count; node++)
            {
                first_child[node + 1] += first_child[node];
                placed[node] = 0;
            }
            for (uint32_t node = 1; node < count; node++)
            {
                uint32_t parent = dominator[node];
                children[first_child[parent] + placed[parent]++] = node;
            }
        }
    } // namespace core
} // namespace pyco_script
