// ir/builder.cpp - the IR builder (ir.h, plans/003 06 R4): each function of a compiled model built from its tree and
// the model's side arrays alone (V2), never a name or a type's spelling (L3).
//
// **SSA by structured construction.** Pyco Script has no `goto`, so every join is known when it is built, and only a
// variable written inside a construct can differ where the construct joins. Before a function is built, one walk of its
// tree (the pre-walk) records each construct's written slots: each loop's, `if`'s, ternary's, `&&` or `||` chain's, and
// each block's that holds a `defer`. A slot is a local, a parameter or a loop variable, numbered in declaration order,
// or one of the pseudo-slots a defer chain carries: the selector, which says where the chain goes, and the values a
// `return` has in flight.
//
// While building, each slot's current value is one array entry, so a read is one lookup. A join is a block several
// edges reach: each edge records its construct's written slots' values when it is made, and when the join is built it
// takes a parameter for each slot whose edges disagree, and the agreed value for the rest. A loop's header takes a
// parameter for each slot the loop writes, since its back edges come after its body. A branch's other target is a join
// of one edge, which restores the values the branch saw. So the construction costs the source plus the IR it makes.
//
// **`defer`.** Each deferred block is built once, as a cleanup chain (R4). An exit after the j-th `defer` of a block
// sets the selector and enters the j-th cleanup; each cleanup runs its deferred block and enters the one before it; the
// first ends in a `switch` on the selector, to the block's continuation, a loop's merge or continue target, the return,
// or the enclosing block's chain at the place this block stands in it.
//
// Code that can't run is not built: after a `return`, `break` or `continue`, or a construct that ends every path, the
// builder has no current block and skips the rest of the block. The builder recurses over the tree's nesting alone, at
// most 256 levels (R11), its handlers keeping little in their frames.

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        using code_t = diagnostics::code_t;
        using node_kind_t = syntax::node_kind_t;
        using token_kind_t = syntax::token_kind_t;

        // ---- declaring ----------------------------------------------------------------------------------------------

        bool declare(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const build_options_t &options)
        {
            PYCO_SCRIPT_UNUSED(registry); // a function's place is its tree's, which names its file
            ir->entry = -1;
            ir->map_seed = options.map_seed;
            ir->_by_symbol.seed = ir->_by_symbol._capacity == 0 ? options.map_seed : ir->_by_symbol.seed;
            const semantic::type_table_t *types = &model->types;
            // Each file's module, and each module's path but the root's in `module_paths`, once: the root is the
            // program's first module (the resolver's order), whose functions a host can call (20).
            core::array_t<uint32_t> module_of = {.allocator = ir->allocator};
            core::array_t<uint32_t> path_first = {.allocator = ir->allocator};
            bool declared_all = core::resize(&module_of, program->files.count) && core::resize(&path_first, program->modules.count);
            for (uint32_t file = 0; file < module_of.count && declared_all; file++)
            {
                module_of.data[file] = 0;
            }
            for (uint32_t module = 0; module < program->modules.count && declared_all; module++)
            {
                const semantic::module_t &row = program->modules.data[module];
                for (uint32_t file = row.first_file; file < row.first_file + row.file_count; file++)
                {
                    module_of.data[file] = module;
                }
                path_first.data[module] = ir->module_paths.count;
                for (uint32_t at = 0; module > 0 && at < row.path.length && declared_all; at++)
                {
                    declared_all = core::push(&ir->module_paths, row.path.data[at]);
                }
            }
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && declared_all; symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if (row.kind != semantic::symbol_kind_t::function)
                {
                    continue;
                }
                const allocator_t *allocator = ir->allocator;
                const syntax::tree_t *tree = core::at(&program->files, row.file);
                uint32_t module = module_of.data[row.file];
                function_t function = {
                    .symbol = {symbol},
                    .file = row.file,
                    .name = syntax::range(tree, row.name_node),
                    .callable = module == 0,
                    .module_path_first = module < path_first.count ? path_first.data[module] : 0,
                    .module_path_length = module == 0 ? 0 : program->modules.data[module].path.length,
                    .signature = {.first_type = ir->types.count, .first_mode = ir->modes.count},
                    .built = false,
                };
                _empty_body(&function, allocator, ir->map_seed);
                semantic::type_t signature = row.type;
                uint32_t parameters = semantic::parameter_count(types, signature);
                bool kept = true;
                for (uint32_t index = 0; index < parameters && kept; index++)
                {
                    kept = core::push(&ir->types, type_of(semantic::parameter_type(types, signature, index))) && core::push(&ir->modes, semantic::parameter_mode(types, signature, index));
                }
                // The declared results: one type, or a `results` type of none or several.
                semantic::type_t result = semantic::result_type(types, signature);
                uint32_t declared = 0;
                if (semantic::kind_of(types, result) == semantic::type_kind_t::results)
                {
                    declared = semantic::result_count(types, result);
                    for (uint32_t index = 0; index < declared && kept; index++)
                    {
                        kept = core::push(&ir->types, type_of(semantic::result_at(types, result, index)));
                    }
                }
                else
                {
                    declared = 1;
                    kept = kept && core::push(&ir->types, type_of(result));
                }
                // Then a write-back for each `&mutable` parameter, in parameter order.
                uint32_t write_backs = 0;
                for (uint32_t index = 0; index < parameters && kept; index++)
                {
                    if (semantic::parameter_mode(types, signature, index) == semantic::parameter_mode_t::mutable_reference)
                    {
                        kept = core::push(&ir->types, type_of(semantic::parameter_type(types, signature, index)));
                        write_backs++;
                    }
                }
                function.signature.parameter_count = parameters;
                function.signature.result_count = declared + write_backs;
                function.signature.write_back_count = write_backs;
                uint32_t index = ir->functions.count;
                declared_all = kept && core::push(&ir->functions, function) && core::insert(&ir->_by_symbol, symbol, index);
                if (declared_all && model->entry._value == symbol)
                {
                    ir->entry = static_cast<int32_t>(index);
                }
            }
            core::destroy(&module_of);
            core::destroy(&path_first);
            return declared_all;
        }

        // ---- the builder's state ------------------------------------------------------------------------------------

        // A run of slots in the builder's `written_slots`.
        struct _range_t
        {
            uint32_t first;
            uint32_t count;
        };

        // The selector of a defer chain, and then the values a `return` takes through one.
        constexpr uint32_t _SELECTOR_SLOT = 0;
        constexpr uint32_t _FIRST_RETURN_SLOT = 1;
        constexpr uint32_t _NO_PENDING = UINT32_MAX;
        constexpr uint32_t _NO_JOIN = UINT32_MAX;
        constexpr uint32_t _NO_SLOT = UINT32_MAX;

        // Where a defer chain's selector sends it: the block's own continuation, the return, or a loop's `break` or
        // `continue`, by the loop's place among those open.
        constexpr uint32_t _CODE_FALLTHROUGH = 0;
        constexpr uint32_t _CODE_RETURN = 1;

        static uint32_t _code_break(uint32_t loop)
        {
            return 2 + 2 * loop;
        }

        static uint32_t _code_continue(uint32_t loop)
        {
            return 3 + 2 * loop;
        }

        // A block several edges may reach. It takes `extras` values of `extra_type` from each edge before its slots':
        // a `&&` chain's or a ternary's value.
        struct _join_t
        {
            uint32_t block;  // NO_BLOCK until an edge reaches it
            uint32_t region; // the region it is built in
            _range_t slots;
            uint32_t extras;
            type_t extra_type;
            uint32_t flags; // BLOCK_* for its block
            uint32_t first_pending;
        };

        // An edge made before its join was built, with the values it passes from `first_value` on in `snapshots`.
        struct _pending_t
        {
            uint32_t edge;
            uint32_t first_value;
            uint32_t next;
        };

        struct _loop_t
        {
            uint32_t node;
            uint32_t region;
            uint32_t merge;         // a join
            uint32_t continue_join; // a `for`'s continue target, a join; _NO_JOIN for a `while`
            uint32_t header;        // a `while`'s header, its continue target, a block of the header's slots
            _range_t header_slots;
        };

        // A block being built, and its `defer`s.
        struct _scope_t
        {
            uint32_t node;
            uint32_t region;
            uint32_t loops; // the loops open when it began, which its chain's exits may reach
            uint32_t first_defer;
            uint32_t defer_count;
            uint32_t first_mark;   // its chain's codes in `marks`, one byte each, once it has a `defer`
            uint32_t continuation; // the join after its chain
        };

        struct _defer_t
        {
            uint32_t node;
            uint32_t cleanup; // a join
        };

        // The pre-walk's open blocks and constructs.
        struct _walk_block_t
        {
            uint32_t defers; // `defer`s so far
            uint32_t loops;  // the loops open when it began
        };

        struct _open_t
        {
            uint32_t node;
            uint32_t first; // its writes in `collected`
            uint32_t first_slot;
            uint32_t depth;
            bool block;
        };

        struct _values_t
        {
            value_t first; // consecutive values from it
            uint32_t count;
        };

        struct _builder_t
        {
            const semantic::model_t *model;
            const semantic::program_t *program;
            program_t *ir;
            function_t *function;
            const syntax::tree_t *tree;
            uint32_t file;
            const allocator_t *allocator;
            bool refused; // an allocator refused
            bool limited; // E9908: the function's IR passed its limit
            uint64_t limit;
            // What E9908 counts: every operand, every argument of an edge to a loop header, and every value an edge to
            // a join records for the slots its construct writes, which is the IR as R4 constructs it, before a join
            // takes the values its edges agree on. So the builder's work, too, is bounded by the source's size.
            uint64_t counted;
            uint32_t current; // the block being built, NO_BLOCK where no code can run
            uint32_t region;
            uint32_t declared_results;
            uint32_t first_parameter_slot;
            uint32_t parameter_count;
            // Slots: by symbol, each one's type, the depth of the block that declares it, and its current value.
            core::hash_map_t<uint32_t, uint32_t> slots;
            core::array_t<type_t> slot_types;
            core::array_t<uint32_t> slot_depths;
            core::array_t<value_t> values;
            // The pre-walk's: each construct's written slots, by its node.
            core::hash_map_t<uint32_t, _range_t> written;
            core::array_t<uint32_t> written_slots;
            core::array_t<uint32_t> collected;
            core::array_t<_open_t> open;
            core::array_t<_walk_block_t> walk_blocks;
            core::array_t<uint32_t> walk_loops; // their nodes
            // Building's.
            core::array_t<_join_t> joins;
            core::array_t<_pending_t> pending;
            core::array_t<value_t> snapshots;
            core::array_t<_loop_t> loops;
            core::array_t<_scope_t> scopes;
            core::array_t<_defer_t> defers;
            core::array_t<uint8_t> marks;
            core::array_t<value_t> scratch;      // a call's or a return's operands, used as a stack
            core::array_t<uint32_t> write_backs; // a call's `&mutable` arguments' slots, used as a stack
            core::array_t<value_t> positions;    // a join's values while it is built
            _range_t return_slots;               // the return join's: the return values, then `&mutable` parameters
            uint32_t return_join;
            value_t extra; // the extra value of the join last built
        };

        static bool _stopped(const _builder_t *builder)
        {
            return builder->refused || builder->limited;
        }

        static void _refused(_builder_t *builder)
        {
            builder->refused = true;
        }

        template <typename T>
        static void _push(_builder_t *builder, core::array_t<T> *array, const T &value)
        {
            if (!core::push(array, value))
            {
                _refused(builder);
            }
        }

        // ---- the tree and the model ---------------------------------------------------------------------------------

        static const syntax::node_t &_node(const _builder_t *builder, uint32_t node)
        {
            return core::at(&builder->tree->nodes, node);
        }

        static node_kind_t _kind(const _builder_t *builder, uint32_t node)
        {
            return syntax::kind(_node(builder, node));
        }

        static uint32_t _count(const _builder_t *builder, uint32_t node)
        {
            return syntax::child_count(builder->tree, node);
        }

        static uint32_t _child(const _builder_t *builder, uint32_t node, uint32_t index)
        {
            return syntax::child(builder->tree, node, index);
        }

        static token_kind_t _token(const _builder_t *builder, uint32_t token)
        {
            return syntax::kind(core::at(&builder->tree->tokens.tokens, token));
        }

        static source::range_t _range(const _builder_t *builder, uint32_t node)
        {
            return syntax::range(builder->tree, node);
        }

        static source::range_t _token_range(const _builder_t *builder, uint32_t token)
        {
            return syntax::range(core::at(&builder->tree->tokens.tokens, token));
        }

        static semantic::symbol_t _symbol(const _builder_t *builder, uint32_t node)
        {
            return semantic::symbol_of(builder->model, builder->file, node);
        }

        // A node's IR type: its use type, after any adaptation (05 R7).
        static type_t _type(const _builder_t *builder, uint32_t node)
        {
            return type_of(semantic::type_of(builder->model, builder->file, node));
        }

        static uint32_t _slot(const _builder_t *builder, semantic::symbol_t symbol)
        {
            const uint32_t *found = core::find(&builder->slots, symbol._value);
            return found ? *found : _NO_SLOT;
        }

        static _range_t _written(const _builder_t *builder, uint32_t node)
        {
            const _range_t *found = core::find(&builder->written, node);
            return found ? *found : _range_t{0, 0};
        }

        // ---- the pre-walk -------------------------------------------------------------------------------------------

        // A new slot, or _NO_SLOT once the builder has stopped, when its arrays may not hold it.
        static uint32_t _declare_slot(_builder_t *builder, semantic::symbol_t symbol, type_t type, uint32_t depth)
        {
            uint32_t slot = builder->slot_types.count;
            _push(builder, &builder->slot_types, type);
            _push(builder, &builder->slot_depths, depth);
            _push(builder, &builder->values, value_t{0});
            if (symbol._value != 0 && !core::insert(&builder->slots, symbol._value, slot))
            {
                _refused(builder);
            }
            return _stopped(builder) ? _NO_SLOT : slot;
        }

        static void _write(_builder_t *builder, uint32_t slot)
        {
            if (slot != _NO_SLOT)
            {
                _push(builder, &builder->collected, slot);
            }
        }

        static void _walk_open(_builder_t *builder, uint32_t node, bool block, uint32_t depth)
        {
            _push(builder, &builder->open, _open_t{.node = node, .first = builder->collected.count, .first_slot = builder->slot_types.count, .depth = depth, .block = block});
        }

        static bool _slot_less(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first < second;
        }

        // Closes the innermost construct. Kept, its written slots are what its writes name, once each, but those it
        // declares itself: a block holding a `defer` keeps its own locals, which its chain's deferred blocks read, and
        // drops its nested blocks'. The parent's writes then include what it kept.
        static void _walk_close(_builder_t *builder, bool kept)
        {
            if (builder->open.count == 0)
            {
                return; // its opening was refused
            }
            _open_t open = core::at(&builder->open, builder->open.count - 1);
            builder->open.count--;
            if (!kept || _stopped(builder))
            {
                return;
            }
            core::view_t<uint32_t> writes = {.data = builder->collected.data + open.first, .count = builder->collected.count - open.first};
            if (!core::stable_sort(writes, _slot_less, nullptr, builder->allocator))
            {
                _refused(builder);
                return;
            }
            _range_t range = {.first = builder->written_slots.count, .count = 0};
            for (uint32_t index = 0; index < writes.count; index++)
            {
                uint32_t slot = writes.data[index];
                bool repeated = index > 0 && writes.data[index - 1] == slot;
                bool own = slot >= open.first_slot && !(open.block && core::at(&builder->slot_depths, slot) <= open.depth);
                if (!repeated && !own)
                {
                    _push(builder, &builder->written_slots, slot);
                    range.count++;
                }
            }
            if (_stopped(builder))
            {
                return; // a push refused: the range counts slots `written_slots` may not hold
            }
            if (!core::insert(&builder->written, open.node, range))
            {
                _refused(builder);
            }
            builder->collected.count = open.first;
            for (uint32_t index = 0; index < range.count; index++)
            {
                _push(builder, &builder->collected, core::at(&builder->written_slots, range.first + index));
            }
        }

        // Whether an exit to the loop at `loop` among those open, or out of the function for UINT32_MAX, passes a
        // defer chain: a block between it and its destination holds a `defer` before it.
        static bool _walk_passes_chain(const _builder_t *builder, uint32_t loop)
        {
            for (uint32_t index = builder->walk_blocks.count; index > 0; index--)
            {
                const _walk_block_t &block = core::at(&builder->walk_blocks, index - 1);
                if (loop != UINT32_MAX && block.loops <= loop)
                {
                    return false;
                }
                if (block.defers > 0)
                {
                    return true;
                }
            }
            return false;
        }

        // The loop a `break` or `continue` names by its label, its node; 0 for the innermost.
        static uint32_t _labelled_loop(const _builder_t *builder, uint32_t node)
        {
            if (_count(builder, node) == 0)
            {
                return 0;
            }
            semantic::symbol_t label = _symbol(builder, _child(builder, node, 0));
            return label._value != 0 ? semantic::symbol(builder->model, label).node : UINT32_MAX;
        }

        // The loop a `break` or `continue` leaves, by its place among the pre-walk's open loops; UINT32_MAX for none.
        static uint32_t _walk_jump_target(const _builder_t *builder, uint32_t node)
        {
            uint32_t loop = _labelled_loop(builder, node);
            for (uint32_t index = builder->walk_loops.count; index > 0; index--)
            {
                if (loop == 0 || core::at(&builder->walk_loops, index - 1) == loop)
                {
                    return index - 1;
                }
            }
            return UINT32_MAX;
        }

        static void _walk_block(_builder_t *builder, uint32_t block, uint32_t depth);

        static void _walk_expression(_builder_t *builder, uint32_t node, uint32_t depth)
        {
            if (_stopped(builder) || semantic::value_of(builder->model, builder->file, node)._value != 0)
            {
                return; // a constant computes nothing when it runs
            }
            node_kind_t kind = _kind(builder, node);
            if (kind == node_kind_t::mutable_argument)
            {
                _write(builder, _slot(builder, _symbol(builder, _child(builder, node, 0))));
                return;
            }
            bool construct = kind == node_kind_t::ternary || kind == node_kind_t::logic_and || kind == node_kind_t::logic_or;
            if (construct)
            {
                _walk_open(builder, node, false, depth);
            }
            uint32_t count = syntax::node_layout(kind) == syntax::node_layout_t::leaf ? 0 : _count(builder, node);
            for (uint32_t index = 0; index < count; index++)
            {
                _walk_expression(builder, _child(builder, node, index), depth);
            }
            if (construct)
            {
                _walk_close(builder, true);
            }
        }

        static void _walk_target(_builder_t *builder, uint32_t target)
        {
            if (_kind(builder, target) == node_kind_t::name)
            {
                _write(builder, _slot(builder, _symbol(builder, target)));
            }
        }

        PYCO_SCRIPT_NOINLINE static void _walk_statement(_builder_t *builder, uint32_t node, uint32_t depth)
        {
            switch (_kind(builder, node))
            {
            case node_kind_t::declaration:
            {
                uint32_t bindings = _child(builder, node, 0);
                _walk_expression(builder, _child(builder, node, 1), depth);
                for (uint32_t index = 0; index < _count(builder, bindings); index++)
                {
                    uint32_t binding = _child(builder, bindings, index);
                    if (_kind(builder, binding) == node_kind_t::name)
                    {
                        semantic::symbol_t symbol = _symbol(builder, binding);
                        type_t type = type_of(semantic::symbol(builder->model, symbol).type);
                        _write(builder, _declare_slot(builder, symbol, type, depth));
                    }
                }
                break;
            }
            case node_kind_t::assignment:
            {
                uint32_t targets = _child(builder, node, 0);
                _walk_expression(builder, _child(builder, node, 1), depth);
                for (uint32_t index = 0; index < _count(builder, targets); index++)
                {
                    _walk_target(builder, _child(builder, targets, index));
                }
                break;
            }
            case node_kind_t::compound_assignment:
                _walk_expression(builder, _child(builder, node, 1), depth);
                _walk_target(builder, _child(builder, node, 0));
                break;
            case node_kind_t::increment:
                _walk_target(builder, _child(builder, node, 0));
                break;
            case node_kind_t::expression_statement:
                _walk_expression(builder, _child(builder, node, 0), depth);
                break;
            case node_kind_t::if_statement:
                _walk_open(builder, node, false, depth);
                for (uint32_t index = 0; index < _count(builder, node); index++)
                {
                    uint32_t part = _child(builder, node, index);
                    if (_kind(builder, part) == node_kind_t::block)
                    {
                        _walk_block(builder, part, depth + 1);
                    }
                    else
                    {
                        _walk_expression(builder, part, depth);
                    }
                }
                _walk_close(builder, true);
                break;
            case node_kind_t::while_statement:
            {
                uint32_t count = _count(builder, node);
                _walk_open(builder, node, false, depth);
                for (uint32_t index = 0; index + 1 < count; index++)
                {
                    uint32_t part = _child(builder, node, index);
                    if (_kind(builder, part) != node_kind_t::label)
                    {
                        _walk_expression(builder, part, depth);
                    }
                }
                _push(builder, &builder->walk_loops, node);
                _walk_block(builder, _child(builder, node, count - 1), depth + 1);
                builder->walk_loops.count--;
                _walk_close(builder, true);
                break;
            }
            case node_kind_t::for_statement:
            {
                uint32_t count = _count(builder, node);
                uint32_t index = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
                uint32_t bindings = _child(builder, node, index);
                uint32_t range = _child(builder, node, index + 1);
                for (uint32_t bound = 0; bound < _count(builder, range); bound++)
                {
                    _walk_expression(builder, _child(builder, range, bound), depth);
                }
                _walk_open(builder, node, false, depth);
                // The variable is the body's, new for each iteration.
                uint32_t name = _child(builder, bindings, 0);
                semantic::symbol_t variable = _symbol(builder, name);
                _declare_slot(builder, variable, _type(builder, range), depth + 1);
                _push(builder, &builder->walk_loops, node);
                _walk_block(builder, _child(builder, node, count - 1), depth + 1);
                builder->walk_loops.count--;
                _walk_close(builder, true);
                break;
            }
            case node_kind_t::break_statement:
            case node_kind_t::continue_statement:
                if (_walk_passes_chain(builder, _walk_jump_target(builder, node)))
                {
                    _write(builder, _SELECTOR_SLOT);
                }
                break;
            case node_kind_t::return_statement:
                for (uint32_t index = 0; index < _count(builder, node); index++)
                {
                    _walk_expression(builder, _child(builder, node, index), depth);
                }
                if (_walk_passes_chain(builder, UINT32_MAX))
                {
                    _write(builder, _SELECTOR_SLOT);
                    for (uint32_t index = 0; index < builder->declared_results; index++)
                    {
                        _write(builder, _FIRST_RETURN_SLOT + index);
                    }
                }
                break;
            case node_kind_t::defer_statement:
                if (builder->walk_blocks.count > 0)
                {
                    core::at(&builder->walk_blocks, builder->walk_blocks.count - 1).defers++;
                }
                _walk_block(builder, _child(builder, node, 0), depth + 1);
                break;
            case node_kind_t::block:
                _walk_block(builder, node, depth + 1);
                break;
            default:
                break; // a local constant computes nothing when it runs
            }
        }

        static void _walk_block(_builder_t *builder, uint32_t block, uint32_t depth)
        {
            _push(builder, &builder->walk_blocks, _walk_block_t{.defers = 0, .loops = builder->walk_loops.count});
            _walk_open(builder, block, true, depth);
            for (uint32_t index = 0; index < _count(builder, block) && !_stopped(builder); index++)
            {
                _walk_statement(builder, _child(builder, block, index), depth);
            }
            if (builder->walk_blocks.count == 0)
            {
                return; // its push was refused
            }
            bool defers = core::at(&builder->walk_blocks, builder->walk_blocks.count - 1).defers > 0;
            if (defers)
            {
                _write(builder, _SELECTOR_SLOT); // its end, falling through its chain
            }
            _walk_close(builder, defers);
            builder->walk_blocks.count--;
        }

        // ---- values and instructions --------------------------------------------------------------------------------

        // Counts what E9908 limits, and stops the builder past the limit.
        static void _limit(_builder_t *builder, uint32_t count)
        {
            builder->counted += count;
            if (builder->counted > builder->limit)
            {
                builder->limited = true;
            }
        }

        // A new value, or none ({0}) when its push was refused: no helper hands out the index of a row not there.
        static value_t _new_value(_builder_t *builder, const value_row_t &row)
        {
            uint32_t value = builder->function->values.count;
            if (!core::push(&builder->function->values, row))
            {
                _refused(builder);
                return {0};
            }
            return {value};
        }

        static value_t _constant(_builder_t *builder, type_t type, uint64_t bits)
        {
            constant_key_t key = {.bits = bits, .type = type._value};
            if (const uint32_t *found = core::find(&builder->function->_constants, key))
            {
                return {*found};
            }
            value_t value = _new_value(builder, {.kind = value_kind_t::constant, .type = type, .owner = 0, .index = 0, .bits = bits});
            if (value._value != 0 && !core::insert(&builder->function->_constants, key, value._value))
            {
                _refused(builder);
            }
            return value;
        }

        // A new block, or NO_BLOCK when its push was refused.
        static uint32_t _new_block(_builder_t *builder, uint32_t region, uint32_t flags)
        {
            uint32_t block = builder->function->blocks.count;
            if (!core::push(&builder->function->blocks, block_t{.first_parameter = 0, .parameter_count = 0, .first_instruction = 0, .instruction_count = 0, .region = region, .flags = flags}))
            {
                _refused(builder);
                return NO_BLOCK;
            }
            return block;
        }

        static void _start(_builder_t *builder, uint32_t block)
        {
            if (_stopped(builder))
            {
                return;
            }
            core::at(&builder->function->blocks, block).first_instruction = builder->function->instructions.count;
            builder->current = block;
        }

        static value_t _parameter(_builder_t *builder, uint32_t block, type_t type)
        {
            block_t &row = core::at(&builder->function->blocks, block);
            if (row.parameter_count == 0)
            {
                row.first_parameter = builder->function->values.count;
            }
            uint32_t index = row.parameter_count++;
            return _new_value(builder, {.kind = value_kind_t::parameter, .type = type, .owner = block, .index = index, .bits = 0});
        }

        // An instruction at the end of the current block, with its operands and results. UINT32_MAX when the builder
        // has stopped or no code can run here.
        static uint32_t _emit(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t operand_count, const type_t *result_types, uint32_t result_count, uint32_t immediate, source::range_t range)
        {
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return UINT32_MAX;
            }
            function_t *function = builder->function;
            uint32_t instruction = function->instructions.count;
            instruction_t row = {
                .opcode = opcode,
                .block = builder->current,
                .first_operand = function->operands.count,
                .operand_count = operand_count,
                .first_result = function->values.count,
                .result_count = result_count,
                .first_edge = function->edges.count,
                .edge_count = 0,
                .immediate = immediate,
                .range = range,
            };
            for (uint32_t index = 0; index < operand_count; index++)
            {
                _push(builder, &function->operands, operands[index]);
            }
            for (uint32_t index = 0; index < result_count; index++)
            {
                _new_value(builder, {.kind = value_kind_t::result, .type = result_types[index], .owner = instruction, .index = index, .bits = 0});
            }
            if (result_count == 0)
            {
                row.first_result = 0;
            }
            _push(builder, &function->instructions, row);
            if (_stopped(builder))
            {
                // A push refused, here or before: the instruction may not be there for a caller to read.
                return UINT32_MAX;
            }
            core::at(&function->blocks, builder->current).instruction_count++;
            _limit(builder, operand_count);
            return instruction;
        }

        static value_t _operation(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t count, type_t type, source::range_t range)
        {
            uint32_t instruction = _emit(builder, opcode, operands, count, &type, 1, 0, range);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        static value_t _unary_operation(_builder_t *builder, opcode_t opcode, value_t operand, type_t type, source::range_t range)
        {
            return _operation(builder, opcode, &operand, 1, type, range);
        }

        static value_t _binary_operation(_builder_t *builder, opcode_t opcode, value_t left, value_t right, type_t type, source::range_t range)
        {
            const value_t operands[2] = {left, right};
            return _operation(builder, opcode, operands, 2, type, range);
        }

        // A terminator with `edge_count` edges, each to be given its target: its first edge's index, or UINT32_MAX.
        // No code can run after it.
        static uint32_t _terminate(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t operand_count, uint32_t edge_count, uint32_t immediate, source::range_t range)
        {
            uint32_t instruction = _emit(builder, opcode, operands, operand_count, nullptr, 0, immediate, range);
            builder->current = NO_BLOCK;
            if (instruction == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            function_t *function = builder->function;
            uint32_t first = function->edges.count;
            for (uint32_t index = 0; index < edge_count; index++)
            {
                _push(builder, &function->edges, edge_t{.target = NO_BLOCK, .first_argument = 0, .argument_count = 0});
            }
            core::at(&function->instructions, instruction).first_edge = first;
            core::at(&function->instructions, instruction).edge_count = edge_count;
            return _stopped(builder) ? UINT32_MAX : first;
        }

        // ---- joins --------------------------------------------------------------------------------------------------

        // A new join, or _NO_JOIN when its push was refused.
        static uint32_t _join(_builder_t *builder, uint32_t region, _range_t slots, uint32_t extras, type_t extra_type, uint32_t flags)
        {
            uint32_t join = builder->joins.count;
            if (!core::push(&builder->joins, _join_t{.block = NO_BLOCK, .region = region, .slots = slots, .extras = extras, .extra_type = extra_type, .flags = flags, .first_pending = _NO_PENDING}))
            {
                _refused(builder);
                return _NO_JOIN;
            }
            return join;
        }

        // A slot's value where an edge leaves: a slot that holds none yet, such as a local declared after a `defer`
        // that an earlier exit's chain passes, holds its type's zero, which nothing reads.
        static value_t _slot_value(_builder_t *builder, uint32_t slot)
        {
            value_t value = core::at(&builder->values, slot);
            return value._value != 0 ? value : _constant(builder, core::at(&builder->slot_types, slot), 0);
        }

        static void _edge_to_block(_builder_t *builder, uint32_t edge, uint32_t block, const value_t *arguments, uint32_t count)
        {
            if (edge == UINT32_MAX || _stopped(builder))
            {
                return;
            }
            function_t *function = builder->function;
            edge_t &row = core::at(&function->edges, edge);
            row.target = block;
            row.first_argument = function->arguments.count;
            row.argument_count = count;
            for (uint32_t index = 0; index < count; index++)
            {
                _push(builder, &function->arguments, arguments[index]);
            }
            _limit(builder, count);
        }

        // An edge to a loop header of `slots`, passing their current values.
        static void _edge_to_header(_builder_t *builder, uint32_t edge, uint32_t block, value_t first, _range_t slots)
        {
            uint32_t base = builder->scratch.count;
            if (first._value != 0)
            {
                _push(builder, &builder->scratch, first);
            }
            for (uint32_t index = 0; index < slots.count; index++)
            {
                _push(builder, &builder->scratch, _slot_value(builder, core::at(&builder->written_slots, slots.first + index)));
            }
            if (!_stopped(builder))
            {
                _edge_to_block(builder, edge, block, builder->scratch.data + base, builder->scratch.count - base);
            }
            builder->scratch.count = base;
        }

        static void _edge_to_join(_builder_t *builder, uint32_t edge, uint32_t join, value_t extra)
        {
            if (edge == UINT32_MAX || _stopped(builder))
            {
                return;
            }
            _join_t &row = core::at(&builder->joins, join);
            if (row.block == NO_BLOCK)
            {
                uint32_t block = _new_block(builder, row.region, row.flags);
                core::at(&builder->joins, join).block = block;
            }
            const _join_t joined = core::at(&builder->joins, join);
            core::at(&builder->function->edges, edge).target = joined.block;
            uint32_t first = builder->snapshots.count;
            if (joined.extras)
            {
                _push(builder, &builder->snapshots, extra);
            }
            for (uint32_t index = 0; index < joined.slots.count; index++)
            {
                _push(builder, &builder->snapshots, _slot_value(builder, core::at(&builder->written_slots, joined.slots.first + index)));
            }
            _limit(builder, builder->snapshots.count - first);
            uint32_t pending = builder->pending.count;
            _push(builder, &builder->pending, _pending_t{.edge = edge, .first_value = first, .next = joined.first_pending});
            if (!_stopped(builder))
            {
                core::at(&builder->joins, join).first_pending = pending;
            }
        }

        // Builds a join's block, if any edge reaches it, and makes it the current block: a parameter for each value its
        // edges disagree on, and the agreed value for the rest. Its extra value is then `builder->extra`.
        static bool _start_join(_builder_t *builder, uint32_t join)
        {
            if (_stopped(builder))
            {
                return false;
            }
            const _join_t row = core::at(&builder->joins, join);
            if (row.first_pending == _NO_PENDING)
            {
                builder->current = NO_BLOCK;
                return false;
            }
            uint32_t positions = row.extras + row.slots.count;
            builder->positions.count = 0;
            for (uint32_t position = 0; position < positions && !_stopped(builder); position++)
            {
                const _pending_t &head = core::at(&builder->pending, row.first_pending);
                value_t agreed = core::at(&builder->snapshots, head.first_value + position);
                for (uint32_t pending = head.next; pending != _NO_PENDING && agreed._value != 0;)
                {
                    const _pending_t &edge = core::at(&builder->pending, pending);
                    agreed = core::at(&builder->snapshots, edge.first_value + position)._value == agreed._value ? agreed : value_t{0};
                    pending = edge.next;
                }
                if (agreed._value == 0)
                {
                    type_t type = position < row.extras ? row.extra_type : core::at(&builder->slot_types, core::at(&builder->written_slots, row.slots.first + position - row.extras));
                    agreed = _parameter(builder, row.block, type);
                    // A parameter is marked by its kind, so the edges below pass it their own values.
                }
                _push(builder, &builder->positions, agreed);
            }
            if (_stopped(builder))
            {
                return false;
            }
            function_t *function = builder->function;
            for (uint32_t pending = row.first_pending; pending != _NO_PENDING;)
            {
                const _pending_t edge = core::at(&builder->pending, pending);
                edge_t &target = core::at(&function->edges, edge.edge);
                target.first_argument = function->arguments.count;
                target.argument_count = 0;
                for (uint32_t position = 0; position < positions; position++)
                {
                    value_t value = core::at(&builder->positions, position);
                    const value_row_t &kind = core::at(&function->values, value._value);
                    if (kind.kind == value_kind_t::parameter && kind.owner == row.block)
                    {
                        _push(builder, &function->arguments, core::at(&builder->snapshots, edge.first_value + position));
                        core::at(&function->edges, edge.edge).argument_count++;
                    }
                }
                pending = edge.next;
            }
            for (uint32_t index = 0; index < row.slots.count; index++)
            {
                core::at(&builder->values, core::at(&builder->written_slots, row.slots.first + index)) = core::at(&builder->positions, row.extras + index);
            }
            builder->extra = row.extras ? core::at(&builder->positions, 0) : value_t{0};
            _start(builder, row.block);
            return true;
        }

        // ---- regions ------------------------------------------------------------------------------------------------

        static uint32_t _open_region(_builder_t *builder, region_kind_t kind, uint32_t header)
        {
            uint32_t region = builder->function->regions.count;
            _push(builder, &builder->function->regions, region_t{.kind = kind, .parent = builder->region, .header = header, .merge = NO_BLOCK, .body = NO_BLOCK, .continue_target = NO_BLOCK, .exits = 0});
            if (!_stopped(builder))
            {
                builder->region = region;
            }
            return region;
        }

        static void _close_region(_builder_t *builder, uint32_t region, uint32_t merge)
        {
            if (_stopped(builder))
            {
                return;
            }
            region_t &row = core::at(&builder->function->regions, region);
            row.merge = merge;
            builder->region = row.parent;
        }

        static uint32_t _depth(const _builder_t *builder, uint32_t region)
        {
            uint32_t depth = 0;
            while (region != 0)
            {
                region = core::at(&builder->function->regions, region).parent;
                depth++;
            }
            return depth;
        }

        // Records `kind` on every region an edge from `from` to a block in `to` leaves: those below where the two meet.
        static void _mark_exits(_builder_t *builder, uint32_t from, uint32_t to, uint32_t kind)
        {
            if (_stopped(builder))
            {
                return;
            }
            core::array_t<region_t> *regions = &builder->function->regions;
            uint32_t from_depth = _depth(builder, from);
            uint32_t to_depth = _depth(builder, to);
            for (; from_depth > to_depth; from_depth--)
            {
                core::at(regions, from).exits |= kind;
                from = core::at(regions, from).parent;
            }
            for (; to_depth > from_depth; to_depth--)
            {
                to = core::at(regions, to).parent;
            }
            while (from != to)
            {
                core::at(regions, from).exits |= kind;
                from = core::at(regions, from).parent;
                to = core::at(regions, to).parent;
            }
        }

        // A `return` here leaves every region it is in but the function's.
        static void _mark_return(_builder_t *builder, uint32_t region)
        {
            while (region != 0 && !_stopped(builder))
            {
                core::at(&builder->function->regions, region).exits |= REGION_EXIT_RETURN;
                region = core::at(&builder->function->regions, region).parent;
            }
        }

        static uint32_t _join_region(const _builder_t *builder, uint32_t join)
        {
            return core::at(&builder->joins, join).region;
        }

        // ---- defer chains -------------------------------------------------------------------------------------------

        // The innermost block below `below` on the scope stack that holds a `defer`, inside the loop at `loop` among
        // those open (UINT32_MAX for any): the chain an exit passes first. UINT32_MAX for none.
        static uint32_t _chain_scope(const _builder_t *builder, uint32_t below, uint32_t loop)
        {
            for (uint32_t index = below; index > 0; index--)
            {
                const _scope_t &scope = core::at(&builder->scopes, index - 1);
                if (loop != UINT32_MAX && scope.loops <= loop)
                {
                    return UINT32_MAX;
                }
                if (scope.defer_count > 0)
                {
                    return index - 1;
                }
            }
            return UINT32_MAX;
        }

        // The last cleanup of a scope's chain so far, which an exit from where it stands enters.
        static uint32_t _last_cleanup(const _builder_t *builder, uint32_t scope)
        {
            const _scope_t &row = core::at(&builder->scopes, scope);
            return core::at(&builder->defers, row.first_defer + row.defer_count - 1).cleanup;
        }

        static void _mark_code(_builder_t *builder, uint32_t scope, uint32_t code)
        {
            const _scope_t &row = core::at(&builder->scopes, scope);
            core::at(&builder->marks, row.first_mark + code) = 1;
        }

        // An edge, already made, into a scope's chain with the selector set to `code`.
        static void _into_chain(_builder_t *builder, uint32_t edge, uint32_t scope, uint32_t code, uint32_t from)
        {
            _mark_code(builder, scope, code);
            uint32_t cleanup = _last_cleanup(builder, scope);
            _edge_to_join(builder, edge, cleanup, value_t{0});
            if (!_stopped(builder))
            {
                _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER); // a refused join is not read
            }
        }

        // An exit through `scope`'s chain: the selector set, then a jump into its last cleanup.
        static void _enter_chain(_builder_t *builder, uint32_t scope, uint32_t code, source::range_t range)
        {
            core::at(&builder->values, _SELECTOR_SLOT) = _constant(builder, TYPE_UINT32, code);
            uint32_t from = builder->region;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _into_chain(builder, edge, scope, code, from);
        }

        static uint32_t _return_join(_builder_t *builder)
        {
            if (builder->return_join == _NO_JOIN)
            {
                builder->return_join = _join(builder, 0, builder->return_slots, 0, TYPE_NONE, 0);
            }
            return builder->return_join;
        }

        // Where an exit at a loop goes when no chain stands between: its merge, or its continue target.
        static void _to_loop(_builder_t *builder, uint32_t edge, uint32_t loop, bool continued, uint32_t kind, uint32_t from)
        {
            const _loop_t row = core::at(&builder->loops, loop);
            uint32_t to = row.region;
            if (!continued)
            {
                _edge_to_join(builder, edge, row.merge, value_t{0});
                to = _stopped(builder) ? to : _join_region(builder, row.merge);
            }
            else if (row.continue_join != _NO_JOIN)
            {
                _edge_to_join(builder, edge, row.continue_join, value_t{0});
            }
            else
            {
                _edge_to_header(builder, edge, row.header, value_t{0}, row.header_slots);
            }
            if (kind != 0)
            {
                _mark_exits(builder, from, to, kind);
            }
        }

        // One edge of a chain's dispatch, for `code`: the scope's continuation, the next chain out, or the exit itself.
        static void _route(_builder_t *builder, uint32_t scope, uint32_t code, uint32_t edge)
        {
            uint32_t from = builder->region;
            if (code == _CODE_FALLTHROUGH)
            {
                _scope_t &row = core::at(&builder->scopes, scope);
                if (row.continuation == _NO_JOIN)
                {
                    uint32_t continuation = _join(builder, row.region, _written(builder, row.node), 0, TYPE_NONE, 0);
                    core::at(&builder->scopes, scope).continuation = continuation;
                }
                _edge_to_join(builder, edge, core::at(&builder->scopes, scope).continuation, value_t{0});
                return;
            }
            uint32_t loop = code == _CODE_RETURN ? UINT32_MAX : (code - 2) / 2;
            uint32_t outer = _chain_scope(builder, scope, loop);
            if (outer != UINT32_MAX)
            {
                _into_chain(builder, edge, outer, code, from);
                return;
            }
            if (code == _CODE_RETURN)
            {
                uint32_t join = _return_join(builder);
                _edge_to_join(builder, edge, join, value_t{0});
                _mark_exits(builder, from, 0, REGION_EXIT_DEFER);
                return;
            }
            _to_loop(builder, edge, loop, (code - 2) % 2 == 1, REGION_EXIT_DEFER, from);
        }

        // The end of a chain: a jump when its exits all go one way, else a `switch` on the selector.
        static void _dispatch(_builder_t *builder, uint32_t scope)
        {
            const _scope_t row = core::at(&builder->scopes, scope);
            uint32_t codes = 2 + 2 * row.loops;
            uint32_t edges = 0;
            for (uint32_t code = 0; code < codes; code++)
            {
                edges += core::at(&builder->marks, row.first_mark + code);
            }
            if (_stopped(builder) || builder->current == NO_BLOCK || edges == 0)
            {
                return;
            }
            // The selector, then a case for each edge but the last, which takes every other code.
            uint32_t base = builder->scratch.count;
            _push(builder, &builder->scratch, _slot_value(builder, _SELECTOR_SLOT));
            for (uint32_t code = 0; code < codes && builder->scratch.count - base < edges; code++)
            {
                if (core::at(&builder->marks, row.first_mark + code))
                {
                    _push(builder, &builder->scratch, _constant(builder, TYPE_UINT32, code));
                }
            }
            core::at(&builder->function->blocks, builder->current).flags |= BLOCK_DISPATCH;
            source::range_t range = _token_range(builder, _node(builder, row.node).last_token);
            uint32_t first = edges == 1 ? _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range) : _terminate(builder, opcode_t::switch_branch, builder->scratch.data + base, edges, edges, 0, range);
            builder->scratch.count = base;
            uint32_t edge = 0;
            for (uint32_t code = 0; code < codes && first != UINT32_MAX; code++)
            {
                if (core::at(&builder->marks, row.first_mark + code))
                {
                    _route(builder, scope, code, first + edge++);
                }
            }
        }

        static void _block(_builder_t *builder, uint32_t block);

        // A scope's chain, built at its end: each cleanup that an edge reaches, its deferred block, then the next, the
        // first one's end the dispatch.
        static void _build_chain(_builder_t *builder, uint32_t scope)
        {
            const _scope_t row = core::at(&builder->scopes, scope);
            for (uint32_t index = row.defer_count; index > 0 && !_stopped(builder); index--)
            {
                const _defer_t defer = core::at(&builder->defers, row.first_defer + index - 1);
                if (!_start_join(builder, defer.cleanup))
                {
                    continue;
                }
                _block(builder, _child(builder, defer.node, 0));
                if (builder->current == NO_BLOCK)
                {
                    continue;
                }
                if (index > 1)
                {
                    source::range_t range = _range(builder, defer.node);
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                    _edge_to_join(builder, edge, core::at(&builder->defers, row.first_defer + index - 2).cleanup, value_t{0});
                }
                else
                {
                    _dispatch(builder, scope);
                }
            }
        }

        // ---- expressions --------------------------------------------------------------------------------------------

        static value_t _value(_builder_t *builder, uint32_t node);

        // A node the model folded: that constant, in the node's use type.
        static value_t _model_constant(_builder_t *builder, semantic::value_t value)
        {
            const semantic::constant_t &constant = semantic::constant(builder->model, value);
            type_t type = type_of(constant.type);
            if (!is_scalar(type))
            {
                return {0}; // an untyped value where a typed one is used: the verifier names the operand it lacks
            }
            return _constant(builder, type, constant.bits);
        }

        static opcode_t _arithmetic_opcode(token_kind_t written, type_t type)
        {
            bool floats = is_float(type);
            switch (written)
            {
            case token_kind_t::plus:
            case token_kind_t::plus_equal:
            case token_kind_t::plus_plus:
                return floats ? opcode_t::float_add : opcode_t::add;
            case token_kind_t::minus:
            case token_kind_t::minus_equal:
            case token_kind_t::minus_minus:
                return floats ? opcode_t::float_subtract : opcode_t::subtract;
            case token_kind_t::star:
            case token_kind_t::star_equal:
                return floats ? opcode_t::float_multiply : opcode_t::multiply;
            case token_kind_t::slash:
            case token_kind_t::slash_equal:
                return floats ? opcode_t::float_divide : opcode_t::divide;
            case token_kind_t::percent:
            case token_kind_t::percent_equal:
                return floats ? opcode_t::float_remainder : opcode_t::remainder;
            case token_kind_t::ampersand:
            case token_kind_t::ampersand_equal:
                return opcode_t::bit_and;
            case token_kind_t::bar:
            case token_kind_t::bar_equal:
                return opcode_t::bit_or;
            case token_kind_t::caret:
            case token_kind_t::caret_equal:
                return opcode_t::bit_xor;
            case token_kind_t::shift_left:
            case token_kind_t::shift_left_equal:
                return opcode_t::shift_left;
            case token_kind_t::shift_right:
            case token_kind_t::shift_right_equal:
                return opcode_t::shift_right;
            default:
                PYCO_SCRIPT_ASSERT(false, "an arithmetic operator");
                return opcode_t::add;
            }
        }

        static bool _is_untyped(const _builder_t *builder, uint32_t node)
        {
            return semantic::is_untyped(semantic::type_of(builder->model, builder->file, node));
        }

        // A chain of one operator kind, left to right (03): its leading untyped constants come folded from the model,
        // in the chain's type (prefix_of), and each later operand is applied at its operator's token.
        PYCO_SCRIPT_NOINLINE static value_t _chain(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            type_t type = _type(builder, node);
            value_t accumulated = {0};
            uint32_t next = 1;
            semantic::value_t prefix = semantic::prefix_of(builder->model, builder->file, node);
            if (prefix._value != 0)
            {
                while (next < count && _is_untyped(builder, _child(builder, node, next)))
                {
                    next++;
                }
                accumulated = _model_constant(builder, prefix);
            }
            else
            {
                accumulated = _value(builder, _child(builder, node, 0));
            }
            for (uint32_t index = next; index < count && !_stopped(builder); index++)
            {
                uint32_t operand = _child(builder, node, index);
                value_t right = _value(builder, operand);
                uint32_t written = syntax::operator_token(builder->tree, node, index);
                accumulated = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), accumulated, right, type, _token_range(builder, written));
            }
            return accumulated;
        }

        PYCO_SCRIPT_NOINLINE static value_t _unary(_builder_t *builder, uint32_t node)
        {
            uint32_t token = _node(builder, node).first_token;
            uint32_t inner = _child(builder, node, 0);
            value_t operand = _value(builder, inner);
            type_t type = _type(builder, inner);
            opcode_t opcode = opcode_t::logic_not;
            switch (_token(builder, token))
            {
            case token_kind_t::minus:
                opcode = is_float(type) ? opcode_t::float_negate : opcode_t::negate;
                break;
            case token_kind_t::tilde:
                opcode = opcode_t::bit_not;
                break;
            default:
                break; // `!`, or E0313's `not` read as it
            }
            return _unary_operation(builder, opcode, operand, type, _token_range(builder, token));
        }

        PYCO_SCRIPT_NOINLINE static value_t _shift(_builder_t *builder, uint32_t node)
        {
            uint32_t count_node = _child(builder, node, 1);
            value_t value = _value(builder, _child(builder, node, 0));
            value_t count = _value(builder, count_node);
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            return _binary_operation(builder, _arithmetic_opcode(_token(builder, written), TYPE_INT32), value, count, _type(builder, node), _token_range(builder, written));
        }

        PYCO_SCRIPT_NOINLINE static value_t _comparison(_builder_t *builder, uint32_t node)
        {
            uint32_t first = _child(builder, node, 0);
            value_t left = _value(builder, first);
            value_t right = _value(builder, _child(builder, node, 1));
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            opcode_t opcode = opcode_t::equal;
            switch (_token(builder, written))
            {
            case token_kind_t::bang_equal:
                opcode = opcode_t::not_equal;
                break;
            case token_kind_t::less:
                opcode = opcode_t::less;
                break;
            case token_kind_t::less_equal:
                opcode = opcode_t::less_equal;
                break;
            case token_kind_t::greater:
                opcode = opcode_t::greater;
                break;
            case token_kind_t::greater_equal:
                opcode = opcode_t::greater_equal;
                break;
            default:
                break;
            }
            return _binary_operation(builder, opcode, left, right, TYPE_BOOL, _token_range(builder, written));
        }

        // A branch on `condition` to a new block of the current region, which it makes current, and to `otherwise`.
        static void _branch(_builder_t *builder, value_t condition, uint32_t otherwise, bool otherwise_on_true, value_t extra, source::range_t range)
        {
            uint32_t then = _new_block(builder, builder->region, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &condition, 1, 2, 0, range);
            if (edge != UINT32_MAX)
            {
                _edge_to_block(builder, otherwise_on_true ? edge + 1 : edge, then, nullptr, 0);
                _edge_to_join(builder, otherwise_on_true ? edge : edge + 1, otherwise, extra);
            }
            _start(builder, then);
        }

        // `a && b && c` and `a || b || c` (03 "Logic"): each operand in its own block, the deciding one jumping to the
        // merge with its value, which the merge's parameter takes (R4).
        PYCO_SCRIPT_NOINLINE static value_t _logic(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            bool conjunction = _kind(builder, node) == node_kind_t::logic_and;
            source::range_t range = _range(builder, node);
            uint32_t merge = _join(builder, builder->region, _written(builder, node), 1, TYPE_BOOL, 0);
            uint32_t selection = UINT32_MAX;
            value_t decided = _constant(builder, TYPE_BOOL, conjunction ? 0 : 1);
            for (uint32_t index = 0; index < count && !_stopped(builder); index++)
            {
                value_t operand = _value(builder, _child(builder, node, index));
                if (index + 1 == count)
                {
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                    _edge_to_join(builder, edge, merge, operand);
                    break;
                }
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                _branch(builder, operand, merge, !conjunction, decided, range);
            }
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            if (selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return builder->extra;
        }

        // `if c then a else if d then b else e` (04 "The ternary"): each condition in turn, each arm jumping to the
        // merge with its value.
        PYCO_SCRIPT_NOINLINE static value_t _ternary(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            source::range_t range = _range(builder, node);
            _range_t slots = _written(builder, node);
            uint32_t merge = _join(builder, builder->region, slots, 1, _type(builder, node), 0);
            uint32_t selection = UINT32_MAX;
            uint32_t index = 0;
            for (; index + 1 < count && !_stopped(builder); index += 2)
            {
                value_t condition = _value(builder, _child(builder, node, index));
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                uint32_t otherwise = _join(builder, selection, slots, 0, TYPE_NONE, 0);
                _branch(builder, condition, otherwise, false, value_t{0}, range);
                value_t arm = _value(builder, _child(builder, node, index + 1));
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                _edge_to_join(builder, edge, merge, arm);
                _start_join(builder, otherwise);
            }
            value_t last = _value(builder, _child(builder, node, count - 1));
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_join(builder, edge, merge, last);
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            if (selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return builder->extra;
        }

        // `T(x)` (03 "Conversions"): nothing for the same type, `convert` where every value fits or rounds, and
        // `convert_checked` where one may not.
        static value_t _conversion(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            uint32_t argument = _child(builder, arguments, 0);
            value_t value = _value(builder, argument);
            type_t from = _type(builder, argument);
            type_t to = _type(builder, node);
            if (same(from, to))
            {
                return value;
            }
            opcode_t opcode = converts(opcode_t::convert, from, to) ? opcode_t::convert : opcode_t::convert_checked;
            return _unary_operation(builder, opcode, value, to, _range(builder, node));
        }

        static uint32_t _argument_node(const _builder_t *builder, uint32_t argument)
        {
            node_kind_t kind = _kind(builder, argument);
            return kind == node_kind_t::mutable_argument || kind == node_kind_t::reference_argument ? _child(builder, argument, 0) : argument;
        }

        // `assert(condition)` (04): a branch to a block that holds only `trap assertion_failed`, at the call (R4).
        PYCO_SCRIPT_NOINLINE static void _assertion(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            value_t condition = _value(builder, _argument_node(builder, _child(builder, arguments, 0)));
            source::range_t range = _range(builder, node);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder))
            {
                return; // the region may not be there to read
            }
            uint32_t failed = _new_block(builder, selection, 0);
            uint32_t passed = _new_block(builder, core::at(&builder->function->regions, selection).parent, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &condition, 1, 2, 0, range);
            _edge_to_block(builder, edge, passed, nullptr, 0);
            _edge_to_block(builder, edge == UINT32_MAX ? edge : edge + 1, failed, nullptr, 0);
            _start(builder, failed);
            _terminate(builder, opcode_t::trap, nullptr, 0, 0, static_cast<uint32_t>(trap_t::assertion_failed), range);
            _close_region(builder, selection, passed);
            _start(builder, passed);
        }

        static opcode_t _built_in_opcode(semantic::built_in_t built_in, type_t type)
        {
            switch (built_in)
            {
            case semantic::built_in_t::min:
                return opcode_t::minimum;
            case semantic::built_in_t::max:
                return opcode_t::maximum;
            case semantic::built_in_t::clamp:
                return opcode_t::clamp;
            case semantic::built_in_t::abs:
                return is_float(type) ? opcode_t::float_absolute : opcode_t::absolute;
            case semantic::built_in_t::wrapping_add:
                return opcode_t::wrapping_add;
            case semantic::built_in_t::wrapping_sub:
                return opcode_t::wrapping_subtract;
            case semantic::built_in_t::wrapping_mul:
                return opcode_t::wrapping_multiply;
            case semantic::built_in_t::wrapping_neg:
                return opcode_t::wrapping_negate;
            case semantic::built_in_t::saturating_add:
                return opcode_t::saturating_add;
            case semantic::built_in_t::saturating_sub:
                return opcode_t::saturating_subtract;
            case semantic::built_in_t::saturating_mul:
                return opcode_t::saturating_multiply;
            case semantic::built_in_t::saturating_neg:
                return opcode_t::saturating_negate;
            case semantic::built_in_t::rotate_left:
                return opcode_t::rotate_left;
            case semantic::built_in_t::rotate_right:
                return opcode_t::rotate_right;
            case semantic::built_in_t::saturating_convert:
                return opcode_t::saturating_convert;
            case semantic::built_in_t::wrapping_convert:
                return opcode_t::wrapping_convert;
            case semantic::built_in_t::bit_cast:
                return opcode_t::bit_cast;
            case semantic::built_in_t::none:
            case semantic::built_in_t::assertion:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a scalar function");
            return opcode_t::minimum;
        }

        // A built-in scalar function's call, or a deliberate conversion's (03): an unsigned `abs` is its operand, and a
        // conversion to the same type is the value itself.
        PYCO_SCRIPT_NOINLINE static value_t _built_in(_builder_t *builder, uint32_t node, semantic::built_in_t built_in, uint32_t arguments)
        {
            uint32_t count = _count(builder, arguments);
            value_t operands[3] = {};
            for (uint32_t index = 0; index < count && index < 3; index++)
            {
                operands[index] = _value(builder, _argument_node(builder, _child(builder, arguments, index)));
            }
            type_t type = _type(builder, node);
            type_t from = _type(builder, _argument_node(builder, _child(builder, arguments, 0)));
            bool conversion = built_in == semantic::built_in_t::saturating_convert || built_in == semantic::built_in_t::wrapping_convert || built_in == semantic::built_in_t::bit_cast;
            if ((conversion && same(from, type)) || (built_in == semantic::built_in_t::abs && is_integer(type) && !is_signed(type)))
            {
                return operands[0];
            }
            return _operation(builder, _built_in_opcode(built_in, type), operands, count < 3 ? count : 3, type, _range(builder, node));
        }

        // A call of a script function (05): each argument left to right, a `&mutable` one its variable's value, then
        // the call, then each write-back assigned to its variable (R4). Its declared results, consecutive values.
        PYCO_SCRIPT_NOINLINE static _values_t _call(_builder_t *builder, uint32_t node, uint32_t callee, uint32_t arguments)
        {
            uint32_t index = 0;
            if (!function_of(builder->ir, _symbol(builder, callee), &index))
            {
                return {{0}, 0};
            }
            const signature_t signature = core::at(&builder->ir->functions, index).signature;
            uint32_t base = builder->scratch.count;
            uint32_t slots = builder->write_backs.count;
            uint32_t count = _count(builder, arguments);
            for (uint32_t argument = 0; argument < count && !_stopped(builder); argument++)
            {
                uint32_t written = _child(builder, arguments, argument);
                value_t value = {0};
                if (_kind(builder, written) == node_kind_t::mutable_argument)
                {
                    uint32_t slot = _slot(builder, _symbol(builder, _child(builder, written, 0)));
                    value = slot == _NO_SLOT ? value_t{0} : _slot_value(builder, slot);
                    _push(builder, &builder->write_backs, slot);
                }
                else
                {
                    value = _value(builder, written);
                }
                _push(builder, &builder->scratch, value);
            }
            if (_stopped(builder))
            {
                builder->scratch.count = base;
                builder->write_backs.count = slots;
                return {{0}, 0};
            }
            const type_t *results = builder->ir->types.data + signature.first_type + signature.parameter_count;
            uint32_t instruction = _emit(builder, opcode_t::call, builder->scratch.data + base, builder->scratch.count - base, results, signature.result_count, index, _range(builder, node));
            builder->scratch.count = base;
            if (instruction == UINT32_MAX)
            {
                builder->write_backs.count = slots;
                return {{0}, 0};
            }
            uint32_t first = core::at(&builder->function->instructions, instruction).first_result;
            uint32_t declared = signature.result_count - signature.write_back_count;
            for (uint32_t write_back = 0; slots + write_back < builder->write_backs.count; write_back++)
            {
                uint32_t slot = core::at(&builder->write_backs, slots + write_back);
                if (slot != _NO_SLOT)
                {
                    core::at(&builder->values, slot) = {first + declared + write_back};
                }
            }
            builder->write_backs.count = slots;
            return {{first}, declared};
        }

        // A postfix's values: a call's declared results, or one value.
        PYCO_SCRIPT_NOINLINE static _values_t _postfix(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t callee = _child(builder, node, 0);
            uint32_t next = 1;
            if (count > 2 && semantic::resolution_of(builder->model, builder->file, _child(builder, node, 1)) == semantic::resolution_t::export_name)
            {
                callee = _child(builder, node, 1); // `shapes.area(...)`: the selector stands for the function
                next = 2;
            }
            if (next < count && semantic::resolution_of(builder->model, builder->file, _child(builder, node, next)) == semantic::resolution_t::type_argument)
            {
                next++; // a deliberate conversion's type argument, which its use type gives
            }
            if (next >= count)
            {
                return {{0}, 0};
            }
            uint32_t suffix = _child(builder, node, next);
            switch (semantic::resolution_of(builder->model, builder->file, suffix))
            {
            case semantic::resolution_t::conversion:
                return {_conversion(builder, node, suffix), 1};
            case semantic::resolution_t::call:
                return _call(builder, node, callee, suffix);
            case semantic::resolution_t::built_in_call:
            {
                semantic::built_in_t built_in = semantic::symbol(builder->model, _symbol(builder, callee)).built_in;
                if (built_in == semantic::built_in_t::assertion)
                {
                    _assertion(builder, node, suffix);
                    return {{0}, 0};
                }
                return {_built_in(builder, node, built_in, suffix), 1};
            }
            default:
                return {{0}, 0}; // nothing a compiled program holds: the verifier names the operand it lacks
            }
        }

        // A postfix's values, or a folded one's constant.
        static _values_t _values(_builder_t *builder, uint32_t node)
        {
            semantic::value_t value = semantic::value_of(builder->model, builder->file, node);
            if (value._value != 0)
            {
                return {_model_constant(builder, value), 1};
            }
            if (_kind(builder, node) == node_kind_t::postfix)
            {
                return _postfix(builder, node);
            }
            return {_value(builder, node), 1};
        }

        static value_t _value(_builder_t *builder, uint32_t node)
        {
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return {0};
            }
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, node);
            if (folded._value != 0)
            {
                return _model_constant(builder, folded);
            }
            switch (_kind(builder, node))
            {
            case node_kind_t::parenthesized:
                return _value(builder, _child(builder, node, 0));
            case node_kind_t::name:
            {
                uint32_t slot = _slot(builder, _symbol(builder, node));
                return slot == _NO_SLOT ? value_t{0} : core::at(&builder->values, slot);
            }
            case node_kind_t::unary:
                return _unary(builder, node);
            case node_kind_t::sum:
            case node_kind_t::product:
            case node_kind_t::bit_and:
            case node_kind_t::bit_or:
            case node_kind_t::bit_xor:
                return _chain(builder, node);
            case node_kind_t::logic_and:
            case node_kind_t::logic_or:
                return _logic(builder, node);
            case node_kind_t::shift:
                return _shift(builder, node);
            case node_kind_t::comparison:
                return _comparison(builder, node);
            case node_kind_t::ternary:
                return _ternary(builder, node);
            case node_kind_t::postfix:
            {
                _values_t values = _postfix(builder, node);
                return values.count == 1 ? values.first : value_t{0};
            }
            default:
                return {0}; // nothing a compiled program holds: the verifier names the operand it lacks
            }
        }

        // ---- statements ---------------------------------------------------------------------------------------------

        static void _assign(_builder_t *builder, uint32_t target, value_t value)
        {
            if (_kind(builder, target) != node_kind_t::name)
            {
                return; // `_`, which drops it
            }
            uint32_t slot = _slot(builder, _symbol(builder, target));
            if (slot != _NO_SLOT)
            {
                core::at(&builder->values, slot) = value;
            }
        }

        // `a, b := x, y` and `a = x` (02, 04): every value left to right, then each name in order, so `a, b = b, a`
        // swaps; or one call's results, in order. `_` drops a value.
        PYCO_SCRIPT_NOINLINE static void _assignment(_builder_t *builder, uint32_t names, uint32_t expressions)
        {
            uint32_t count = _count(builder, expressions);
            uint32_t targets = _count(builder, names);
            if (count == 1 && targets > 1)
            {
                _values_t results = _values(builder, _child(builder, expressions, 0));
                for (uint32_t index = 0; index < targets && index < results.count; index++)
                {
                    _assign(builder, _child(builder, names, index), {results.first._value + index});
                }
                return;
            }
            if (count == 1 && targets == 1 && _kind(builder, _child(builder, names, 0)) == node_kind_t::blank)
            {
                _values(builder, _child(builder, expressions, 0)); // a discard: for what it does
                return;
            }
            uint32_t base = builder->scratch.count;
            for (uint32_t index = 0; index < count && !_stopped(builder); index++)
            {
                _push(builder, &builder->scratch, _value(builder, _child(builder, expressions, index)));
            }
            for (uint32_t index = 0; index < targets && index < count && !_stopped(builder); index++)
            {
                _assign(builder, _child(builder, names, index), core::at(&builder->scratch, base + index));
            }
            builder->scratch.count = base;
        }

        // `target op= value` (04): the target read, the value, the operation at the operator's token, then the write.
        PYCO_SCRIPT_NOINLINE static void _compound_assignment(_builder_t *builder, uint32_t node)
        {
            uint32_t target = _child(builder, node, 0);
            uint32_t slot = _slot(builder, _symbol(builder, target));
            if (slot == _NO_SLOT)
            {
                return;
            }
            value_t left = core::at(&builder->values, slot);
            value_t right = _value(builder, _child(builder, node, 1));
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            type_t type = core::at(&builder->slot_types, slot);
            core::at(&builder->values, slot) = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written));
        }

        // `count++` and `count--` (04): `+= 1` and `-= 1`, at the `++` or `--`.
        PYCO_SCRIPT_NOINLINE static void _increment(_builder_t *builder, uint32_t node)
        {
            uint32_t slot = _slot(builder, _symbol(builder, _child(builder, node, 0)));
            if (slot == _NO_SLOT)
            {
                return;
            }
            type_t type = core::at(&builder->slot_types, slot);
            uint32_t written = _node(builder, node).last_token;
            uint64_t one = same(type, TYPE_FLOAT32) ? core::bits_of(1.0f) : (same(type, TYPE_FLOAT64) ? core::bits_of(1.0) : 1);
            value_t value = core::at(&builder->values, slot);
            core::at(&builder->values, slot) = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), value, _constant(builder, type, one), type, _token_range(builder, written));
        }

        // `if`, its `else if`s and its `else` (04): each condition, a branch to its block and to the next part, which
        // a join of that one edge restores to what the branch saw, and every block that ends jumping to the merge.
        PYCO_SCRIPT_NOINLINE static void _if(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            _range_t slots = _written(builder, node);
            uint32_t merge = _join(builder, builder->region, slots, 0, TYPE_NONE, 0);
            uint32_t selection = UINT32_MAX;
            for (uint32_t index = 0; index < count && !_stopped(builder) && builder->current != NO_BLOCK;)
            {
                uint32_t part = _child(builder, node, index);
                if (_kind(builder, part) == node_kind_t::block)
                {
                    _block(builder, part);
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, part));
                    _edge_to_join(builder, edge, merge, value_t{0});
                    break;
                }
                value_t condition = _value(builder, part);
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                bool last = index + 2 >= count;
                uint32_t otherwise = last ? merge : _join(builder, selection, slots, 0, TYPE_NONE, 0);
                _branch(builder, condition, otherwise, false, value_t{0}, _range(builder, part));
                uint32_t block = _child(builder, node, index + 1);
                _block(builder, block);
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, block));
                _edge_to_join(builder, edge, merge, value_t{0});
                if (!last)
                {
                    _start_join(builder, otherwise);
                }
                index += 2;
            }
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (_start_join(builder, merge) && selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
        }

        // A loop's keyword, `while` or `for`, where its step is (R3): after its label, when it has one.
        static source::range_t _keyword(const _builder_t *builder, uint32_t node)
        {
            uint32_t first = _child(builder, node, 0);
            uint32_t token = _kind(builder, first) == node_kind_t::label ? _node(builder, first).last_token + 1 : _node(builder, node).first_token;
            return _token_range(builder, token);
        }

        static void _push_loop(_builder_t *builder, const _loop_t &loop)
        {
            _push(builder, &builder->loops, loop);
        }

        // `[label:] while [condition] { }` (04): a header taking every slot the loop writes, its condition there and a
        // branch to the body or the merge, and the body's entry starting with the iteration's step (R5). With no
        // condition, or the model's `true` for it, the loop is endless (R4) and its header is its body's entry.
        PYCO_SCRIPT_NOINLINE static void _while(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t first = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
            uint32_t condition = first + 1 < count ? _child(builder, node, first) : 0;
            semantic::value_t folded = condition != 0 ? semantic::value_of(builder->model, builder->file, condition) : semantic::value_t{0};
            bool endless = condition == 0 || (folded._value != 0 && semantic::constant(builder->model, folded).bits == 1);
            _range_t slots = _written(builder, node);
            uint32_t parent = builder->region;
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _keyword(builder, node));
            _edge_to_header(builder, edge, header, value_t{0}, slots);
            _start(builder, header);
            for (uint32_t index = 0; index < slots.count && !_stopped(builder); index++)
            {
                uint32_t slot = core::at(&builder->written_slots, slots.first + index);
                core::at(&builder->values, slot) = _parameter(builder, header, core::at(&builder->slot_types, slot));
            }
            uint32_t merge = _join(builder, parent, slots, 0, TYPE_NONE, 0);
            uint32_t body = header;
            if (!endless)
            {
                value_t tested = _value(builder, condition);
                body = _new_block(builder, loop, 0);
                uint32_t branch = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, _range(builder, condition));
                if (branch != UINT32_MAX)
                {
                    _edge_to_block(builder, branch, body, nullptr, 0);
                    _edge_to_join(builder, branch + 1, merge, value_t{0});
                }
                _start(builder, body);
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = body;
                row.continue_target = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, _keyword(builder, node));
            uint32_t loops = builder->loops.count;
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = _NO_JOIN, .header = header, .header_slots = slots});
            _block(builder, _child(builder, node, count - 1));
            uint32_t back = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _keyword(builder, node));
            _edge_to_header(builder, back, header, value_t{0}, slots);
            builder->loops.count = loops; // its own, which a refused push never added
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `[label:] for name in first ..< last { }` (04): the bounds once each, a guard, then the body's entry, which
        // is the loop's header, with the variable and every slot the body writes. The continue target advances with
        // `wrapping_add` where `i < last` holds, so no value past the end is computed (R4): `..<` loops while the next
        // is below `last`, and `..=` leaves when `i` is `last`.
        PYCO_SCRIPT_NOINLINE static void _for(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t index = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
            uint32_t bindings = _child(builder, node, index);
            uint32_t range = _child(builder, node, index + 1);
            bool inclusive = (_node(builder, range).flags & syntax::NODE_INCLUSIVE) != 0;
            type_t type = _type(builder, range);
            value_t first = _value(builder, _child(builder, range, 0));
            value_t last = _value(builder, _child(builder, range, 1));
            source::range_t keyword = _keyword(builder, node);
            value_t guard = _binary_operation(builder, inclusive ? opcode_t::less_equal : opcode_t::less, first, last, TYPE_BOOL, _range(builder, range));
            _range_t slots = _written(builder, node);
            uint32_t variable = _slot(builder, _symbol(builder, _child(builder, bindings, 0)));
            uint32_t merge = _join(builder, builder->region, slots, 0, TYPE_NONE, 0);
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &guard, 1, 2, 0, _range(builder, range));
            if (branch != UINT32_MAX)
            {
                _edge_to_header(builder, branch, header, first, slots);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, header);
            value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, type); // a refused header is not read
            if (variable != _NO_SLOT)
            {
                core::at(&builder->values, variable) = current;
            }
            for (uint32_t slot = 0; slot < slots.count && !_stopped(builder); slot++)
            {
                uint32_t written = core::at(&builder->written_slots, slots.first + slot);
                core::at(&builder->values, written) = _parameter(builder, header, core::at(&builder->slot_types, written));
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);
            uint32_t advance = _join(builder, loop, slots, 0, TYPE_NONE, 0);
            uint32_t loops = builder->loops.count;
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_slots = slots});
            _block(builder, _child(builder, node, count - 1));
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, keyword);
            _edge_to_join(builder, edge, advance, value_t{0});
            builder->loops.count = loops; // its own, which a refused push never added
            if (_start_join(builder, advance))
            {
                core::at(&builder->function->regions, loop).continue_target = builder->current;
                value_t next = _binary_operation(builder, opcode_t::wrapping_add, current, _constant(builder, type, 1), type, keyword);
                value_t tested = _binary_operation(builder, inclusive ? opcode_t::equal : opcode_t::less, inclusive ? current : next, last, TYPE_BOOL, keyword);
                uint32_t back = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, keyword);
                if (back != UINT32_MAX)
                {
                    _edge_to_header(builder, inclusive ? back + 1 : back, header, next, slots);
                    _edge_to_join(builder, inclusive ? back : back + 1, merge, value_t{0});
                }
            }
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `break` and `continue` (04): through each chain between it and its loop, innermost first, or straight to the
        // loop's merge or continue target. A labelled one past a loop records the jump on each region it leaves.
        PYCO_SCRIPT_NOINLINE static void _jump(_builder_t *builder, uint32_t node)
        {
            uint32_t labelled = _labelled_loop(builder, node);
            uint32_t loop = UINT32_MAX;
            for (uint32_t index = builder->loops.count; index > 0 && loop == UINT32_MAX; index--)
            {
                loop = labelled == 0 || core::at(&builder->loops, index - 1).node == labelled ? index - 1 : UINT32_MAX;
            }
            if (loop == UINT32_MAX)
            {
                return;
            }
            bool continued = _kind(builder, node) == node_kind_t::continue_statement;
            uint32_t scope = _chain_scope(builder, builder->scopes.count, loop);
            source::range_t range = _range(builder, node);
            if (scope != UINT32_MAX)
            {
                _enter_chain(builder, scope, continued ? _code_continue(loop) : _code_break(loop), range);
                return;
            }
            uint32_t from = builder->region;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _to_loop(builder, edge, loop, continued, loop + 1 == builder->loops.count ? 0 : REGION_EXIT_JUMP, from);
        }

        // `return` (05): its values, a forwarded call's results included, then through each chain to the function's
        // return, or straight out with every `&mutable` parameter's write-back.
        PYCO_SCRIPT_NOINLINE static void _return(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t base = builder->scratch.count;
            if (count == 1 && builder->declared_results > 1)
            {
                _values_t results = _values(builder, _child(builder, node, 0));
                for (uint32_t index = 0; index < results.count; index++)
                {
                    _push(builder, &builder->scratch, value_t{results.first._value + index});
                }
            }
            else
            {
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    _push(builder, &builder->scratch, _value(builder, _child(builder, node, index)));
                }
            }
            uint32_t scope = _chain_scope(builder, builder->scopes.count, UINT32_MAX);
            source::range_t range = _range(builder, node);
            if (scope != UINT32_MAX)
            {
                for (uint32_t index = 0; index < builder->declared_results && base + index < builder->scratch.count; index++)
                {
                    core::at(&builder->values, _FIRST_RETURN_SLOT + index) = core::at(&builder->scratch, base + index);
                }
                builder->scratch.count = base;
                _enter_chain(builder, scope, _CODE_RETURN, range);
                return;
            }
            for (uint32_t index = 0; index < builder->return_slots.count - builder->declared_results; index++)
            {
                _push(builder, &builder->scratch, _slot_value(builder, core::at(&builder->written_slots, builder->return_slots.first + builder->declared_results + index)));
            }
            uint32_t region = builder->region;
            if (!_stopped(builder))
            {
                _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, range);
            }
            builder->scratch.count = base;
            _mark_return(builder, region);
        }

        // `defer { }` (04): its block, run at each exit after it, as its chain's next cleanup.
        PYCO_SCRIPT_NOINLINE static void _defer(_builder_t *builder, uint32_t node)
        {
            if (builder->scopes.count == 0)
            {
                return;
            }
            uint32_t scope = builder->scopes.count - 1;
            _scope_t &row = core::at(&builder->scopes, scope);
            if (row.defer_count == 0)
            {
                // Its chain's codes: its own continuation, the return, and each open loop's `break` and `continue`.
                row.first_mark = builder->marks.count;
                for (uint32_t code = 0; code < 2 + 2 * row.loops; code++)
                {
                    _push(builder, &builder->marks, uint8_t{0});
                }
            }
            const _scope_t open = core::at(&builder->scopes, scope);
            uint32_t cleanup = _join(builder, open.region, _written(builder, open.node), 0, TYPE_NONE, BLOCK_CLEANUP);
            // A nested block's defers are gone by its end, so this block's are the last.
            _push(builder, &builder->defers, _defer_t{.node = node, .cleanup = cleanup});
            if (!_stopped(builder))
            {
                core::at(&builder->scopes, scope).defer_count++;
            }
        }

        PYCO_SCRIPT_NOINLINE static void _statement(_builder_t *builder, uint32_t node)
        {
            switch (_kind(builder, node))
            {
            case node_kind_t::declaration:
                _assignment(builder, _child(builder, node, 0), _child(builder, node, 1));
                break;
            case node_kind_t::assignment:
                _assignment(builder, _child(builder, node, 0), _child(builder, node, 1));
                break;
            case node_kind_t::compound_assignment:
                _compound_assignment(builder, node);
                break;
            case node_kind_t::increment:
                _increment(builder, node);
                break;
            case node_kind_t::expression_statement:
                _values(builder, _child(builder, node, 0));
                break;
            case node_kind_t::if_statement:
                _if(builder, node);
                break;
            case node_kind_t::while_statement:
                _while(builder, node);
                break;
            case node_kind_t::for_statement:
                _for(builder, node);
                break;
            case node_kind_t::break_statement:
            case node_kind_t::continue_statement:
                _jump(builder, node);
                break;
            case node_kind_t::return_statement:
                _return(builder, node);
                break;
            case node_kind_t::defer_statement:
                _defer(builder, node);
                break;
            case node_kind_t::block:
                _block(builder, node);
                break;
            default:
                break; // a local constant computes nothing when it runs
            }
        }

        // A block's statements, until one ends what follows it, then its chain, when it has a `defer`, and the
        // continuation after the chain.
        static void _block(_builder_t *builder, uint32_t block)
        {
            uint32_t scope = builder->scopes.count;
            _push(builder, &builder->scopes, _scope_t{.node = block, .region = builder->region, .loops = builder->loops.count, .first_defer = builder->defers.count, .defer_count = 0, .first_mark = 0, .continuation = _NO_JOIN});
            uint32_t count = _count(builder, block);
            for (uint32_t index = 0; index < count && builder->current != NO_BLOCK && !_stopped(builder); index++)
            {
                _statement(builder, _child(builder, block, index));
            }
            if (_stopped(builder))
            {
                return;
            }
            const _scope_t row = core::at(&builder->scopes, scope);
            if (row.defer_count > 0)
            {
                if (builder->current != NO_BLOCK)
                {
                    _enter_chain(builder, scope, _CODE_FALLTHROUGH, _token_range(builder, _node(builder, block).last_token));
                }
                _build_chain(builder, scope);
                uint32_t continuation = core::at(&builder->scopes, scope).continuation;
                if (continuation == _NO_JOIN || !_start_join(builder, continuation))
                {
                    builder->current = NO_BLOCK;
                }
                builder->marks.count = row.first_mark;
            }
            builder->defers.count = row.first_defer;
            builder->scopes.count = scope;
        }

        // ---- functions ----------------------------------------------------------------------------------------------

        static void _destroy(_builder_t *builder)
        {
            core::destroy(&builder->slots);
            core::destroy(&builder->slot_types);
            core::destroy(&builder->slot_depths);
            core::destroy(&builder->values);
            core::destroy(&builder->written);
            core::destroy(&builder->written_slots);
            core::destroy(&builder->collected);
            core::destroy(&builder->open);
            core::destroy(&builder->walk_blocks);
            core::destroy(&builder->walk_loops);
            core::destroy(&builder->joins);
            core::destroy(&builder->pending);
            core::destroy(&builder->snapshots);
            core::destroy(&builder->loops);
            core::destroy(&builder->scopes);
            core::destroy(&builder->defers);
            core::destroy(&builder->marks);
            core::destroy(&builder->scratch);
            core::destroy(&builder->write_backs);
            core::destroy(&builder->positions);
        }

        static void _clear(function_t *function)
        {
            core::destroy(&function->values);
            core::destroy(&function->blocks);
            core::destroy(&function->instructions);
            core::destroy(&function->operands);
            core::destroy(&function->edges);
            core::destroy(&function->arguments);
            core::destroy(&function->regions);
            core::destroy(&function->_constants);
        }

        // The function's slots before its pre-walk: the selector, the return values, then its parameters, which start
        // as the entry's parameters.
        static void _parameters(_builder_t *builder, uint32_t parameters)
        {
            const function_t *function = builder->function;
            const type_t *types = builder->ir->types.data + function->signature.first_type;
            _declare_slot(builder, {0}, TYPE_UINT32, 0);
            for (uint32_t index = 0; index < builder->declared_results; index++)
            {
                _declare_slot(builder, {0}, types[function->signature.parameter_count + index], 0);
            }
            builder->first_parameter_slot = builder->slot_types.count;
            builder->parameter_count = function->signature.parameter_count;
            // The return join's slots: the return values, then each `&mutable` parameter, whose write-back it is.
            builder->return_slots.first = builder->written_slots.count;
            for (uint32_t index = 0; index < builder->declared_results; index++)
            {
                _push(builder, &builder->written_slots, _FIRST_RETURN_SLOT + index);
            }
            const semantic::type_table_t *table = &builder->model->types;
            semantic::type_t signature = semantic::symbol(builder->model, function->symbol).type;
            for (uint32_t index = 0; index < function->signature.parameter_count && !_stopped(builder); index++)
            {
                semantic::symbol_t symbol = _symbol(builder, _child(builder, parameters, index));
                uint32_t slot = _declare_slot(builder, symbol, types[index], 0);
                if (slot != _NO_SLOT && semantic::parameter_mode(table, signature, index) == semantic::parameter_mode_t::mutable_reference)
                {
                    _push(builder, &builder->written_slots, slot);
                }
            }
            builder->return_slots.count = builder->written_slots.count - builder->return_slots.first;
        }

        // A return of the return join's slots: the return values, then each `&mutable` parameter's write-back.
        static void _return_slots(_builder_t *builder, source::range_t range)
        {
            uint32_t base = builder->scratch.count;
            for (uint32_t index = 0; index < builder->return_slots.count; index++)
            {
                _push(builder, &builder->scratch, _slot_value(builder, core::at(&builder->written_slots, builder->return_slots.first + index)));
            }
            if (!_stopped(builder))
            {
                _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, range);
            }
            builder->scratch.count = base;
        }

        // The function's phases in order, each begun only while the builder has not stopped: past a refusal, what a
        // phase made may be short, and a later one would read it (AQ32's class). A refused function is cleared.
        static void _build_phases(_builder_t *builder, uint32_t parameters, uint32_t block)
        {
            _parameters(builder, parameters);
            if (_stopped(builder))
            {
                return;
            }
            _walk_block(builder, block, 1);
            if (_stopped(builder))
            {
                return;
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            for (uint32_t parameter = 0; parameter < builder->parameter_count && !_stopped(builder); parameter++)
            {
                core::at(&builder->values, builder->first_parameter_slot + parameter) = _parameter(builder, entry, core::at(&builder->slot_types, builder->first_parameter_slot + parameter));
            }
            if (_stopped(builder))
            {
                return;
            }
            _block(builder, block);
            if (_stopped(builder))
            {
                return;
            }
            source::range_t end = _token_range(builder, _node(builder, block).last_token);
            // Falling off the end returns, when the function has no results; one with results never can (E0501), so a
            // reachable end there is left without a terminator, which the verifier reports as an internal error.
            if (builder->current != NO_BLOCK && builder->declared_results == 0)
            {
                _return_slots(builder, end);
            }
            if (builder->return_join != _NO_JOIN && _start_join(builder, builder->return_join))
            {
                _return_slots(builder, end);
            }
        }

        bool build_function(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, uint32_t index)
        {
            PYCO_SCRIPT_UNUSED(registry);
            function_t *function = &core::at(&ir->functions, index);
            if (function->built)
            {
                return true;
            }
            const semantic::symbol_row_t &row = semantic::symbol(model, function->symbol);
            const syntax::tree_t *tree = core::at(&program->files, row.file);
            const allocator_t *allocator = ir->allocator;
            _builder_t builder = {
                .model = model,
                .program = program,
                .ir = ir,
                .function = function,
                .tree = tree,
                .file = row.file,
                .allocator = allocator,
                .refused = false,
                .limited = false,
                .limit = 0,
                .counted = 0,
                .current = NO_BLOCK,
                .region = 0,
                .declared_results = function->signature.result_count - function->signature.write_back_count,
                .first_parameter_slot = 0,
                .parameter_count = 0,
                .slots = {.allocator = allocator, .seed = ir->map_seed},
                .slot_types = {.allocator = allocator},
                .slot_depths = {.allocator = allocator},
                .values = {.allocator = allocator},
                .written = {.allocator = allocator, .seed = ir->map_seed},
                .written_slots = {.allocator = allocator},
                .collected = {.allocator = allocator},
                .open = {.allocator = allocator},
                .walk_blocks = {.allocator = allocator},
                .walk_loops = {.allocator = allocator},
                .joins = {.allocator = allocator},
                .pending = {.allocator = allocator},
                .snapshots = {.allocator = allocator},
                .loops = {.allocator = allocator},
                .scopes = {.allocator = allocator},
                .defers = {.allocator = allocator},
                .marks = {.allocator = allocator},
                .scratch = {.allocator = allocator},
                .write_backs = {.allocator = allocator},
                .positions = {.allocator = allocator},
                .return_slots = {0, 0},
                .return_join = _NO_JOIN,
                .extra = {0},
            };
            uint32_t count = syntax::child_count(tree, row.node);
            uint32_t block = syntax::child(tree, row.node, count - 1);
            uint32_t parameters = syntax::child(tree, row.node, 1);
            source::range_t extent = {.start = function->name.start, .end = syntax::range(tree, block).end};
            builder.limit = FUNCTION_OPERANDS_BASE + static_cast<uint64_t>(FUNCTION_OPERANDS_PER_BYTE) * (extent.end._value - extent.start._value);
            // The first value is none, the entry is block 0, and the function's region is region 0.
            _new_value(&builder, {.kind = value_kind_t::none, .type = TYPE_NONE, .owner = 0, .index = 0, .bits = 0});
            _push(&builder, &function->regions, region_t{.kind = region_kind_t::function, .parent = 0, .header = 0, .merge = NO_BLOCK, .body = NO_BLOCK, .continue_target = NO_BLOCK, .exits = 0});
            _build_phases(&builder, parameters, block);
            bool refused = builder.refused;
            bool limited = builder.limited;
            _destroy(&builder);
            if (refused)
            {
                _clear(function);
                return false;
            }
            if (limited)
            {
                _clear(function);
                diagnostics::report(diagnostics, code_t::e9908, function->name);
                return true;
            }
            function->built = true;
            return true;
        }

        bool build_program(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, const build_options_t &options)
        {
            if (!declare(model, program, registry, ir, options))
            {
                return false;
            }
            for (uint32_t index = 0; index < ir->functions.count; index++)
            {
                if (!build_function(model, program, registry, diagnostics, ir, index))
                {
                    return false;
                }
            }
            return true;
        }
    } // namespace ir
} // namespace pyco_script
