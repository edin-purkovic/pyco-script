#pragma once
// core/dominators.h - immediate dominators of a flow graph given by index arrays (plans/005-data 01 R18): the one
// routine the IR's verifier and the bytecode's both call, as layout.cpp is the one layout routine. It allocates
// nothing: its work arrays are the caller's, each sized exactly, so the bytecode verifier keeps its scratch bound
// (R19). internal.h includes this file; include internal.h, not this.

namespace pyco_script
{
    namespace core
    {
        // A flow graph of `count` nodes, node 0 the entry: each node's predecessors in CSR form, `first_predecessor` of
        // count + 1 and `predecessors`; and a depth-first walk from the entry, `preorder` each node's number from 1 (0
        // for one not reached), `vertex` each number's node and `parent` each number's parent's number in the walk's
        // tree, both of `reached` + 1 entries.
        struct flow_graph_t
        {
            uint32_t count;
            const uint32_t *first_predecessor;
            const uint32_t *predecessors;
            const uint32_t *preorder;
            const uint32_t *vertex;
            const uint32_t *parent;
            uint32_t reached;
        };

        // Lengauer and Tarjan's work, each array of `reached` + 1 entries, by preorder number: semidominators,
        // immediate dominators, the forest's ancestors and labels, the buckets, a list through `bucket_next` from each
        // number's `bucket`, and the stack its `eval` walks a forest path with.
        struct dominator_work_t
        {
            uint32_t *semi;
            uint32_t *immediate;
            uint32_t *ancestor;
            uint32_t *label;
            uint32_t *bucket;
            uint32_t *bucket_next;
            uint32_t *stack;
        };

        // Each reached node's immediate dominator into `dominator`, by node, the entry its own; a node not reached is
        // left as it was. Lengauer and Tarjan's "A Fast Algorithm for Finding Dominators in a Flowgraph" (1979), its
        // simple form, O(m log n) for m edges and n nodes on any graph, with no recursion.
        void dominators(const flow_graph_t &graph, const dominator_work_t &work, uint32_t *dominator);

        // The dominator tree's children in CSR form, from each node's immediate dominator (the entry its own), every
        // node reached: `first_child` of count + 1, `children` of count - 1, each node's children in node order, and
        // `placed` count entries of work.
        void dominator_children(uint32_t count, const uint32_t *dominator, uint32_t *first_child, uint32_t *children, uint32_t *placed);

        // ---- what every way has done (plans/008-speed 03 T18) -------------------------------------------------------

        // Of at most 64 things that a node may do and that nothing undoes, a bit each, those that every way from the
        // entry has done as it comes to each node: `done` what each node does, `before` what is asked, the entry's
        // none. Each node's successors in CSR form, `first_successor` of count + 1 and `successors`; every node is
        // reached. `queue` and `queued`, of count entries each, are work.
        //
        // Exact on any graph, one whose loop is entered at two places too, as codegen makes of a loop whose test holds
        // a branch: each node is asked again only when what it says has lost a bit, at most 64 times, so the work is
        // linear in the edges.
        void done_before(uint32_t count, const uint32_t *first_successor, const uint32_t *successors, const uint64_t *done, uint64_t *before, uint32_t *queue, uint32_t *queued);
    } // namespace core
} // namespace pyco_script
