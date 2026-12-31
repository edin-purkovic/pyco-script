// codegen/codegen.cpp - generate() (plans/003 07): every function of the IR in its order, each allocated, emitted and
// checked, into one program through bytecode/'s builder, with the limits the encoding sets reported at their names
// (R9, R14): E9910 by the signature, E9909 by the allocation, E9912 by the code's size, and E9913 by the block's.

#include "generator.h"

namespace pyco_script
{
    namespace codegen
    {
        void _destroy_state(_function_state_t *state)
        {
            core::destroy(&state->order);
            core::destroy(&state->rank);
            core::destroy(&state->stack);
            core::destroy(&state->innermost_loop);
            core::destroy(&state->list_first);
            core::destroy(&state->list_last);
            core::destroy(&state->item_next);
            core::destroy(&state->block_start);
            core::destroy(&state->position);
            core::destroy(&state->uses);
            core::destroy(&state->fused);
            core::destroy(&state->dropped);
            core::destroy(&state->unzeroed);
            core::destroy(&state->counted_live);
            core::destroy(&state->counted_quiet);
            core::destroy(&state->counted_meets);
            core::destroy(&state->begins_way);
            core::destroy(&state->quiet_words);
            core::destroy(&state->slot_root);
            core::destroy(&state->access_ends);
            core::destroy(&state->releases);
            core::destroy(&state->slot_constant);
            core::destroy(&state->constant_writer);
            core::destroy(&state->slot_case);
            core::destroy(&state->feeds);
            core::destroy(&state->region_last);
            core::destroy(&state->outermost_loop);
            core::destroy(&state->header_loop);
            core::destroy(&state->loads);
            core::destroy(&state->hoisted);
            core::destroy(&state->again_words);
            core::destroy(&state->path_numbers);
            core::destroy(&state->comes_back);
            core::destroy(&state->loop_comes_back);
            core::destroy(&state->every_round);
            core::destroy(&state->reached_over);
            core::destroy(&state->loop_loads);
            core::destroy(&state->next_loop_load);
            core::destroy(&state->ranges);
            core::destroy(&state->first_range);
            core::destroy(&state->live);
            core::destroy(&state->live_values);
            core::destroy(&state->live_place);
            core::destroy(&state->live_in);
            core::destroy(&state->live_in_first);
            core::destroy(&state->live_in_count);
            core::destroy(&state->registers);
            core::destroy(&state->hints);
            core::destroy(&state->placed_first);
            core::destroy(&state->calls_to);
            core::destroy(&state->next_on_register);
            core::destroy(&state->wanted);
            core::destroy(&state->whole_registers);
            core::destroy(&state->whole_windows);
            core::destroy(&state->header_registers);
            core::destroy(&state->edge_sunk);
            core::destroy(&state->rounds);
            core::destroy(&state->sets);
            core::destroy(&state->counts);
            core::destroy(&state->unread);
            core::destroy(&state->lets_go);
            core::destroy(&state->inlined_calls);
            core::destroy(&state->windows);
            core::destroy(&state->starting);
            core::destroy(&state->next_start);
            core::destroy(&state->ending);
            core::destroy(&state->next_end);
            core::destroy(&state->labels);
            core::destroy(&state->fixups);
            core::destroy(&state->table_labels);
            core::destroy(&state->switches);
            core::destroy(&state->stubs);
            core::destroy(&state->edge_stub);
            core::destroy(&state->renames);
            core::destroy(&state->rename_pairs);
            core::destroy(&state->table_offsets);
            core::destroy(&state->notes);
            core::destroy(&state->note_reads);
            core::destroy(&state->note_writes);
            core::destroy(&state->aliases);
            core::destroy(&state->decoded);
            core::destroy(&state->decoded_offsets);
            core::destroy(&state->leaders);
            core::destroy(&state->holdings);
            core::destroy(&state->state);
            core::destroy(&state->reached);
            core::destroy(&state->rename_at);
            core::destroy(&state->targets);
            core::destroy(&state->element_places);
            core::destroy(&state->access_feeds);
            core::destroy(&state->slot_bytecode);
            core::destroy(&state->slot_offset);
            core::destroy(&state->slot_address);
            core::destroy(&state->slot_first);
            core::destroy(&state->slot_last);
            core::destroy(&state->slot_starting);
            core::destroy(&state->slot_next);
            core::destroy(&state->frame_slots);
            core::destroy(&state->frame_offsets);
            core::destroy(&state->frame_types);
            core::destroy(&state->slot_ending);
            core::destroy(&state->slot_end_next);
            core::destroy(&state->parameter_slots);
            core::destroy(&state->frame_next);
            core::destroy(&state->free_head);
            core::destroy(&state->entry_values);
            core::destroy(&state->structure_records);
            core::destroy(&state->record_waited);
            core::destroy(&state->structure_layouts);
            core::destroy(&state->field_offsets);
            core::destroy(&state->constant_indices);
            core::destroy(&state->whole_indices);
            core::destroy(&state->array_indices);
            core::destroy(&state->map_indices);
            core::destroy(&state->string_indices);
            core::destroy(&state->record_stack);
            core::destroy(&state->record_fills);
            core::destroy(&state->record_words);
            core::destroy(&state->record_layouts);
            core::destroy(&state->constant_bytes);
            core::destroy(&state->text_forms);
            core::destroy(&state->text_waited);
            core::destroy(&state->method_tables);
            core::destroy(&state->table_functions);
            core::destroy(&state->text_stack);
            core::destroy(&state->text_fills);
            core::destroy(&state->text_children);
        }

        _function_state_t _make_state(const allocator_t *allocator, uint64_t map_seed)
        {
            return {.allocator = allocator,
                    .ir = nullptr,
                    .function = nullptr,
                    .index = 0,
                    .lookup = nullptr,
                    .builder = nullptr,
                    .message = nullptr,
                    .refused = false,
                    .faulted = false,
                    .emitting = UINT32_MAX,
                    .emitting_rows = 0,
                    .emitting_kept = 0,
                    .hoisting = true,
                    .order = {.allocator = allocator},
                    .rank = {.allocator = allocator},
                    .stack = {.allocator = allocator},
                    .innermost_loop = {.allocator = allocator},
                    .list_first = {.allocator = allocator},
                    .list_last = {.allocator = allocator},
                    .item_next = {.allocator = allocator},
                    .block_start = {.allocator = allocator},
                    .position = {.allocator = allocator},
                    .uses = {.allocator = allocator},
                    .fused = {.allocator = allocator},
                    .dropped = {.allocator = allocator},
                    .unzeroed = {.allocator = allocator},
                    .counted_live = {.allocator = allocator},
                    .counted_quiet = {.allocator = allocator},
                    .counted_meets = {.allocator = allocator},
                    .begins_way = {.allocator = allocator},
                    .slot_root = {.allocator = allocator},
                    .access_ends = {.allocator = allocator},
                    .releases = {.allocator = allocator},
                    .release_next = 0,
                    .quiet_words = {.allocator = allocator},
                    .slot_constant = {.allocator = allocator},
                    .constant_writer = {.allocator = allocator},
                    .slot_case = {.allocator = allocator},
                    .feeds = {.allocator = allocator},
                    .region_last = {.allocator = allocator},
                    .outermost_loop = {.allocator = allocator},
                    .header_loop = {.allocator = allocator},
                    .loads = {.allocator = allocator},
                    .hoisted = {.allocator = allocator, .seed = map_seed},
                    .path_numbers = {.allocator = allocator, .seed = map_seed},
                    .comes_back = {.allocator = allocator},
                    .loop_comes_back = {.allocator = allocator},
                    .every_round = {.allocator = allocator},
                    .reached_over = {.allocator = allocator},
                    .shapes_loops = false,
                    .placing = placing_t::cheaper,
                    .words_left = 0,
                    .again_words = {.allocator = allocator},
                    .round = _NONE,
                    .rounds = {.allocator = allocator},
                    .sets = {.allocator = allocator},
                    .counts = {.allocator = allocator},
                    .unread = {.allocator = allocator},
                    .lets_go = {.allocator = allocator},
                    .inlined_calls = {.allocator = allocator},
                    .inlined = 0,
                    .joined = _NONE,
                    .loop_loads = {.allocator = allocator},
                    .next_loop_load = {.allocator = allocator},
                    .ranges = {.allocator = allocator},
                    .first_range = {.allocator = allocator},
                    .live = {.allocator = allocator},
                    .live_values = {.allocator = allocator},
                    .live_place = {.allocator = allocator},
                    .live_in = {.allocator = allocator},
                    .live_in_first = {.allocator = allocator},
                    .live_in_count = {.allocator = allocator},
                    .registers = {.allocator = allocator},
                    .hints = {.allocator = allocator},
                    .windows = {.allocator = allocator},
                    .placed_first = {.allocator = allocator},
                    .calls_to = {.allocator = allocator},
                    .next_on_register = {.allocator = allocator},
                    .wanted = {.allocator = allocator},
                    .whole_registers = {.allocator = allocator},
                    .whole_windows = {.allocator = allocator},
                    .header_registers = {.allocator = allocator},
                    .edge_sunk = {.allocator = allocator},
                    .starting = {.allocator = allocator},
                    .next_start = {.allocator = allocator},
                    .ending = {.allocator = allocator},
                    .next_end = {.allocator = allocator},
                    .highest = _NONE,
                    .positions = 0,
                    .temporary_used = false,
                    .temporary = 0,
                    .out_of_registers = false,
                    .registers_bounded = false,
                    .live_past_registers = false,
                    .labels = {.allocator = allocator},
                    .fixups = {.allocator = allocator},
                    .table_labels = {.allocator = allocator},
                    .switches = {.allocator = allocator},
                    .stubs = {.allocator = allocator},
                    .edge_stub = {.allocator = allocator},
                    .renames = {.allocator = allocator},
                    .rename_pairs = {.allocator = allocator},
                    .table_offsets = {.allocator = allocator},
                    .moves = nullptr,
                    .notes = {.allocator = allocator},
                    .note_reads = {.allocator = allocator},
                    .note_writes = {.allocator = allocator},
                    .aliases = {.allocator = allocator},
                    .frame_size = 0,
                    .limited = false,
                    .decoded = {.allocator = allocator},
                    .decoded_offsets = {.allocator = allocator},
                    .leaders = {.allocator = allocator},
                    .holdings = {.allocator = allocator},
                    .state = {.allocator = allocator},
                    .reached = {.allocator = allocator},
                    .rename_at = {.allocator = allocator},
                    .access_feeds = {.allocator = allocator},
                    .slot_bytecode = {.allocator = allocator},
                    .slot_offset = {.allocator = allocator},
                    .slot_address = {.allocator = allocator},
                    .slot_first = {.allocator = allocator},
                    .slot_last = {.allocator = allocator},
                    .slot_starting = {.allocator = allocator},
                    .slot_next = {.allocator = allocator},
                    .frame_slots = {.allocator = allocator},
                    .frame_offsets = {.allocator = allocator},
                    .frame_types = {.allocator = allocator},
                    .slot_ending = {.allocator = allocator},
                    .slot_end_next = {.allocator = allocator},
                    .parameter_slots = {.allocator = allocator},
                    .frame_next = {.allocator = allocator},
                    .free_head = {.allocator = allocator},
                    .entry_values = {.allocator = allocator},
                    .targets = {.allocator = allocator},
                    .element_places = {.allocator = allocator},
                    .slots_maximum = bytecode::SLOTS_MAXIMUM,
                    .places = nullptr,
                    .slots_past = false,
                    .memory_past = false,
                    .structure_records = {.allocator = allocator},
                    .record_waited = {.allocator = allocator},
                    .structure_layouts = {.allocator = allocator},
                    .field_offsets = {.allocator = allocator},
                    .constant_indices = {.allocator = allocator},
                    .whole_indices = {.allocator = allocator},
                    .array_indices = {.allocator = allocator},
                    .map_indices = {.allocator = allocator},
                    .string_indices = {.allocator = allocator},
                    .records_past = false,
                    .member_signatures_maximum = bytecode::MEMBER_SIGNATURES_MAXIMUM,
                    .record_stack = {.allocator = allocator},
                    .record_fills = {.allocator = allocator},
                    .record_words = {.allocator = allocator},
                    .record_layouts = {.allocator = allocator},
                    .constant_bytes = {.allocator = allocator},
                    .text_forms = {.allocator = allocator},
                    .text_waited = {.allocator = allocator},
                    .text_stack = {.allocator = allocator},
                    .text_fills = {.allocator = allocator},
                    .text_children = {.allocator = allocator},
                    .method_tables = {.allocator = allocator},
                    .table_functions = {.allocator = allocator}};
        }

        // What one function gave.
        enum class _function_result_t : uint32_t
        {
            kept = 0,
            refused,
            limited,
            faulted,
        };

        // A limit reported at `at`, unless `diagnostics` is null: a form tried quietly, which a back-off replaces
        // (AQ136).
        // A limit the function passes, where it reports its limits (plans/006-abstraction 03 AQ453).
        static void _limit(diagnostics::list_t *diagnostics, const _function_state_t *state, diagnostics::code_t code)
        {
            if (diagnostics != nullptr)
            {
                ir::report_limit(diagnostics, state->ir, state->function, code);
            }
        }

        // `measured`: the function's limits alone, up to its allocation, nothing begun in the builder but records
        // (AQ136).
        static _function_result_t _function(_function_state_t *state, const source::registry_t *registry, diagnostics::list_t *diagnostics, core::array_t<bytecode::type_t> *parameters, core::array_t<bytecode::parameter_mode_t> *modes,
                                            core::array_t<bytecode::type_t> *results, core::string_builder_t *name, bool measured)
        {
            const ir::program_t *ir = state->ir;
            const ir::function_t *function = state->function;
            const ir::signature_t &signature = function->signature;
            // An inline function's captures' address last, read through `&` (006/01 R1, R6).
            if (!_signature_of(ir, signature, parameters, modes, results) ||
                (ir::captures_slot(function) != 0 && (!core::push(parameters, bytecode::type_t::address) || !core::push(modes, bytecode::parameter_mode_t::reference))))
            {
                return _function_result_t::refused;
            }
            // A root module's function is named as written, which a host finds it by (20); any other has its module's
            // path before its name, and no host finds it.
            core::clear(name);
            bool qualified = !function->callable && function->module_path_length > 0;
            bool named = !qualified || (core::append(name, {.data = ir->module_paths.data + function->module_path_first, .length = function->module_path_length}) && core::append_byte(name, '.'));
            if (!named || !core::append(name, ir::function_name(ir, registry, function)))
            {
                return _function_result_t::refused;
            }
            // A result's success values count as its results (005/04 R13), though one record carries them, since a
            // destructuring and `return a, b` treat them as several.
            uint32_t declared = signature.result_count - signature.write_back_count;
            if (declared == 1 && ir::is_result(ir, ir->types.data[signature.first_type + signature.parameter_count]) &&
                ir::success_count(ir, ir->types.data[signature.first_type + signature.parameter_count]) + signature.write_back_count > bytecode::RESULTS_MAXIMUM)
            {
                _limit(diagnostics, state, diagnostics::code_t::e9910);
                return _function_result_t::limited;
            }
            bytecode::built_t begun = measured ? (parameters->count > bytecode::PARAMETERS_MAXIMUM || results->count > bytecode::RESULTS_MAXIMUM ? bytecode::built_t::limited : bytecode::built_t::kept)
                                               : bytecode::begin_function(state->builder, core::view(name), function->name, {.data = parameters->data, .count = parameters->count}, {.data = modes->data, .count = modes->count},
                                                                          {.data = results->data, .count = results->count}, signature.write_back_count);
            if (begun == bytecode::built_t::refused)
            {
                return _function_result_t::refused;
            }
            if (begun == bytecode::built_t::limited)
            {
                _limit(diagnostics, state, diagnostics::code_t::e9910);
                // An inline function's captures are one more parameter (006/01 R16): said where they make the limit.
                if (diagnostics != nullptr && ir::captures_slot(function) != 0 && parameters->count == bytecode::PARAMETERS_MAXIMUM + 1)
                {
                    diagnostics::label(diagnostics, function->name, core::text("its captures take one more parameter, past the last it has room for"));
                }
                return _function_result_t::limited;
            }
            // A function with no source of its own, a built-in's, keeps that mark in bytecode (006/01 R24).
            if (!measured && function->no_source)
            {
                bytecode::mark_no_source(state->builder);
            }
            // The first allocation hoists every loaded constant before its loop; one past r254 is tried again with each
            // constant loaded at its use, and only then is E9909 (AQ4), unless more IR values than the registers are
            // live at a block's start, which no loading changes (R15).
            state->hoisting = true;
            if (!_allocate(state) || state->refused)
            {
                if (state->records_past)
                {
                    _limit(diagnostics, state, diagnostics::code_t::e9913);
                    return _function_result_t::limited;
                }
                return _function_result_t::refused;
            }
            // R19's limits, at the function's name: its places for struct values and the references into them, and its
            // frame's memory.
            if (state->slots_past || state->memory_past)
            {
                _limit(diagnostics, state, state->slots_past ? diagnostics::code_t::e9917 : diagnostics::code_t::e9916);
                return _function_result_t::limited;
            }
            if (state->out_of_registers && !state->live_past_registers)
            {
                state->hoisting = false;
                if (!_allocate(state) || state->refused)
                {
                    return _function_result_t::refused;
                }
            }
            if (state->out_of_registers)
            {
                _limit(diagnostics, state, diagnostics::code_t::e9909);
                return _function_result_t::limited;
            }
            if (measured)
            {
                return _function_result_t::kept;
            }
            if (!_declare_slots(state))
            {
                return _function_result_t::refused;
            }
            if (!_emit(state))
            {
                if (state->faulted)
                {
                    return _function_result_t::faulted;
                }
                if (state->limited)
                {
                    _limit(diagnostics, state, diagnostics::code_t::e9912);
                    return _function_result_t::limited;
                }
                return _function_result_t::refused;
            }
            ir::verified_t checked = _check(state);
            if (checked != ir::verified_t::held)
            {
                return checked == ir::verified_t::refused ? _function_result_t::refused : _function_result_t::faulted;
            }
            bytecode::built_t ended = bytecode::end_function(state->builder, state->frame_size, state->memory_size, state->counted_first, state->counted_count);
            if (ended != bytecode::built_t::kept)
            {
                PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("a frame past the encoding's registers")));
                return _function_result_t::faulted;
            }
            return _function_result_t::kept;
        }

        // ---- AQ136's bounds -----------------------------------------------------------------------------------------
        //
        // What codegen's form of a function can need at most, from its IR alone (codegen.h). Each counts by the most
        // codegen writes for each IR part, so a form under a bound can't pass the limit it guards:
        // - registers: every IR value its own register at once, a constant's or an address's load one more at each
        //   operand and access that takes one (a hoisted constant's load is one operand's), a call's window above all
        //   of them, its arguments and results, the frame's own window of parameters and results, and the temporary;
        // - instructions: an IR instruction's own rows, at most three (a terminator's conditional and its jump, a
        //   call's row); at each operand a constant's load, a move into a window and a cycle's break through the
        //   temporary, and a comparison of a switch chain, four; at each result a move out and its break, two; at each
        //   access its `address_of` and an `address_field` for each step of its path; at each edge argument a move, a
        //   break and a constant's load, three; at each edge a stub's jump and a conditional, two, and a loop's hoisted
        //   constants, at most every constant of the function; at each block two; the return's moves of the frame's
        //   results; at each access a `release` after it, and one at the merge and one at the continue target of each
        //   region it is in (`_counted_meetings`), and at each block _WAY_RELEASES; every instruction at most two
        //   words;
        // - bytes: a function's record (28 words), its types and modes, a constant (8 bytes) and a debug entry (32) for
        //   each instruction, its code, its switch tables (a header of three words and at most four entries a case,
        //   the default among them), its name with its module's path, its name index's word, and a slot (12 bytes) for
        //   each IR slot, parameter and result; the program's records (three words each) and their fields (a word
        //   each) for every structure and field and the string's, every struct constant's entry and bytes (at most
        //   16 a leaf), every string's word, header and bytes, each padded to 8, the paths with debug info, and the
        //   block's header and its sections' alignment.

        static uint64_t _parameters_and_results(const ir::function_t *function)
        {
            return uint64_t{function->signature.parameter_count} + function->signature.result_count;
        }

        static uint64_t _register_bound(const ir::function_t *function)
        {
            uint64_t window = 0;
            for (uint32_t index = 0; index < function->instructions.count; index++)
            {
                const ir::instruction_t &row = function->instructions.data[index];
                uint64_t call = ir::is_call(ir::operation_info(row.opcode).form) ? uint64_t{row.operand_count} + row.access_count + row.result_count : 0;
                window = call > window ? call : window;
            }
            return uint64_t{function->values.count} + function->operands.count + function->accesses.count + window + _parameters_and_results(function) + 2;
        }

        // The regions within one another, at most, the function's own not among them.
        static uint64_t _deepest_region(const ir::function_t *function)
        {
            uint64_t deepest = 0;
            for (uint32_t index = 0; index < function->regions.count; index++)
            {
                uint64_t depth = 0;
                for (uint32_t region = index; region != 0; region = function->regions.data[region].parent)
                {
                    depth++;
                }
                deepest = depth > deepest ? depth : deepest;
            }
            return deepest;
        }

        static uint64_t _instructions_bound(const ir::function_t *function)
        {
            uint64_t constants = 0;
            for (uint32_t value = 0; value < function->values.count; value++)
            {
                constants += function->values.data[value].kind == ir::value_kind_t::constant ? 1 : 0;
            }
            uint64_t results = 0;
            for (uint32_t index = 0; index < function->instructions.count; index++)
            {
                results += function->instructions.data[index].result_count;
            }
            uint64_t paths = 0;
            for (uint32_t access = 0; access < function->accesses.count; access++)
            {
                paths += 1 + uint64_t{function->accesses.data[access].index_count};
            }
            uint64_t releases = uint64_t{function->accesses.count} * (1 + 2 * _deepest_region(function)) + _WAY_RELEASES * uint64_t{function->blocks.count};
            return 3 * uint64_t{function->instructions.count} + 4 * uint64_t{function->operands.count} + 2 * results + paths + releases + 3 * uint64_t{function->arguments.count} +
                   uint64_t{function->edges.count} * (2 + constants) + 2 * uint64_t{function->blocks.count} + 2 * _parameters_and_results(function) + 8;
        }

        static uint64_t _words_bound(const ir::function_t *function)
        {
            return 2 * _instructions_bound(function);
        }

        static uint64_t _function_bytes_bound(const ir::function_t *function)
        {
            uint64_t instructions = _instructions_bound(function);
            uint64_t tables = 0;
            for (uint32_t index = 0; index < function->instructions.count; index++)
            {
                const ir::instruction_t &row = function->instructions.data[index];
                tables += row.opcode == ir::opcode_t::switch_branch ? 4 * (3 + 4 * uint64_t{row.operand_count} + 1) : 0;
            }
            uint64_t name = uint64_t{function->module_path_length} + 1 + (function->name.end._value - function->name.start._value);
            return 112 + 2 * _parameters_and_results(function) + 8 * instructions + 32 * instructions + 4 * 2 * instructions + tables + name + 4 + 12 * (uint64_t{function->slots.count} + _parameters_and_results(function)) + 64;
        }

        bool function_bounds(const allocator_t *allocator, const ir::program_t *ir, const ir::function_t *function, bounds_t *bounds)
        {
            PYCO_SCRIPT_UNUSED(ir);
            ir::function_t expanded = {};
            bool expanding = function->built && _has_tests(function);
            if (expanding && !_expand_tests(allocator, function, &expanded))
            {
                return false;
            }
            const ir::function_t *laid = expanding ? &expanded : function;
            *bounds = {.registers = _register_bound(laid), .words = _words_bound(laid), .bytes = _function_bytes_bound(laid)};
            if (expanding)
            {
                ir::_destroy_body(&expanded);
            }
            return true;
        }

        // A value's bytes in an array's or a map's, at most.
        static uint64_t _part_bytes(const ir::program_t *ir, ir::type_t type)
        {
            return ir::is_structure(type) ? ir::structure(ir, type).bytes : sizeof(uint64_t);
        }

        // A struct constant's node in the block, at most (005/06 R36, AQ653): five words and the bytes to the next
        // multiple of its alignment, 16 at most, its own bytes, its record's less those of its parts held apart, and
        // three words for each of those, a node or a run of zeros. By its type alone, since a part with no scalar has
        // neither leaf nor reference in the IR; an enum's two parts are its own case's payload and what the union
        // leaves past it, each its own bytes only within CONSTANT_INLINE_BYTES. A repeated one or one of zeros is never
        // a node.
        static uint64_t _node_bytes_bound(const ir::program_t *ir, const ir::structure_constant_t &node)
        {
            if ((node.marks & (ir::CONSTANT_REPEATED | ir::CONSTANT_ZEROS)) != 0)
            {
                return 0;
            }
            const ir::structure_t &type = ir::structure(ir, node.type);
            uint64_t own = type.bytes;
            uint64_t parts = 0;
            if (type.parts_apart && type.kind == ir::structure_kind_t::enumeration)
            {
                own = type.alignment + 2 * ir::CONSTANT_INLINE_BYTES;
                parts = 2;
            }
            else if (type.parts_apart)
            {
                uint64_t times = type.kind == ir::structure_kind_t::fixed ? type.length : 1;
                for (uint32_t field = 0; field < type.field_count; field++)
                {
                    ir::type_t held = ir->fields.data[type.first_field + field];
                    own -= ir::held_apart(ir, held) ? times * ir::structure(ir, held).bytes : 0;
                    parts += ir::held_apart(ir, held) ? times : 0;
                }
            }
            return 5 * sizeof(uint32_t) + bytecode::PLACE_ALIGNMENT + own + 3 * sizeof(uint32_t) * parts;
        }

        uint64_t program_bytes_bound(const ir::program_t *ir, const source::registry_t *registry, bool debug)
        {
            uint64_t bytes = 4096 + 64 * uint64_t{bytecode::SECTION_COUNT};
            bytes += 12 * (uint64_t{ir->structures.count} + 2) + 4 * (uint64_t{ir->fields.count} + 2);
            // Each constant's node, and its bytes whole where the builder judged it.
            for (uint32_t index = 0; index < ir->constants.count; index++)
            {
                const ir::structure_constant_t &node = ir->constants.data[index];
                bytes += _node_bytes_bound(ir, node);
                bytes += (node.marks & ir::CONSTANT_WHOLE) != 0 ? _WHOLE_ROW_BYTES + ir::structure(ir, node.type).bytes : 0;
            }
            // Each array's elements and each map's keys and values, at multiples of 8, and their directories' rows.
            for (uint32_t index = 0; index < ir->arrays.count; index++)
            {
                bytes += 16 + 8 + ir->arrays.data[index].length * _part_bytes(ir, ir->arrays.data[index].element);
            }
            for (uint32_t index = 0; index < ir->maps.count; index++)
            {
                const ir::map_constant_t &map = ir->maps.data[index];
                bytes += 20 + 16 + map.length * (_part_bytes(ir, ir::map_key(ir, map.map)) + _part_bytes(ir, ir::map_value(ir, map.map)));
            }
            bytes += 4 + 4 * uint64_t{ir->strings.count} + ir->string_bytes.count + 24 * uint64_t{ir->strings.count};
            // The text forms, their children and names, one for each of the IR's, and the formats (005/05 R27).
            bytes += sizeof(bytecode::text_form_t) * uint64_t{ir->text_types.count} + sizeof(bytecode::text_child_t) * uint64_t{ir->text_children.count} + ir->text_names.count +
                     sizeof(bytecode::text_format_t) * uint64_t{ir->format_count};
            // The structs' given layouts, and what it uses of its host (plans/007-boundary 01).
            bytes += sizeof(uint32_t) * (uint64_t{ir->layout_words.count} + ir->host_types.count + 5 * uint64_t{ir->host_constants.count}) + ir->host_names.count;
            // The defaults its structs give their fields (03-3), four words each.
            bytes += 4 * sizeof(uint32_t) * uint64_t{ir->type_defaults.count};
            // What it declares (05-3): its rows, a place a declaration with debug information, and its texts, each with
            // where it ends.
            const bytecode::listing_t &listing = ir->listing;
            bytes += sizeof(uint32_t) * (1 + 3 * uint64_t{listing.modules.count} + 17 * uint64_t{listing.declarations.count} + 14 * uint64_t{listing.members.count} + 4 * uint64_t{listing.annotations.count}) + listing.text.count;
            // Its functions and their traps (02 B1): a row each, their forms and traps, a dot in each name, and their
            // signatures, six words, a type and a mode a value and a slot of three words.
            bytes += sizeof(uint32_t) * (15 * uint64_t{ir->host_functions.count} + uint64_t{ir->host_function_texts.count} + ir->host_function_traps.count + 3 * uint64_t{ir->host_traps.count}) + ir->host_functions.count + ir->host_traps.count;
            for (uint32_t index = 0; index < ir->host_functions.count; index++)
            {
                bytes += 14 * (uint64_t{ir->host_functions.data[index].signature.parameter_count} + ir->host_functions.data[index].signature.result_count);
            }
            for (uint32_t file = 0; debug && registry != nullptr && file < source::file_count(registry); file++)
            {
                bytes += 16 + source::file(registry, file).path.length;
            }
            return bytes;
        }

        // One program's generation: its builder, its state, and the scratch every function's generation shares.
        struct _generation_t
        {
            bytecode::builder_t builder;
            _lookup_t lookup;
            _function_state_t state;
            core::array_t<bytecode::type_t> parameters;
            core::array_t<bytecode::parameter_mode_t> modes;
            core::array_t<bytecode::type_t> results;
            core::string_builder_t name;
            uint64_t bytes_bound; // a plain generation's: its functions' shares of the program's bytes bound
            bool optimized;       // the optimized level's own generation: entry zeros dropped (R41)
            // Constants read in place (R41, plans/006-abstraction 05 R16): in the optimized level's own generation, and
            // in the compile-time program's under every option, whose constants' steps are then the program's alone.
            bool reads_constants;
        };

        // Every container on `allocator` (AQ128: the records', slots' and struct constants' were the heap's); false
        // when it refused, the generation then ended by _end_generation as any other.
        static bool _begin_generation(_generation_t *generation, const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, core::string_builder_t *message, const options_t &options)
        {
            *generation = {.builder = bytecode::make_builder(allocator, options.debug, registry, options.function_words_maximum, options.program_bytes_maximum, options.map_seed),
                           .lookup = {.rows = {.allocator = allocator}},
                           .state = _make_state(allocator, options.map_seed),
                           .parameters = {.allocator = allocator},
                           .modes = {.allocator = allocator},
                           .results = {.allocator = allocator},
                           .name = {.bytes = {.allocator = allocator}}};
            generation->builder.work_rows = options.stretches;
            _function_state_t *state = &generation->state;
            state->ir = ir;
            state->lookup = &generation->lookup;
            state->builder = &generation->builder;
            state->message = message;
            state->placing = options.placing;
            state->slots_maximum = options.slots_maximum != 0 && options.slots_maximum < bytecode::SLOTS_MAXIMUM ? options.slots_maximum : bytecode::SLOTS_MAXIMUM;
            // The program's records and struct constants, each made once, on first use.
            if (!_fill(&state->structure_records, ir->structures.count, _NONE) || !_fill(&state->record_waited, ir->structures.count, 0u) || !_fill(&state->structure_layouts, ir->structures.count, bytecode::layout_t{}) || !_fill(&state->field_offsets, ir->fields.count, uint64_t{0}) ||
                !_fill(&state->constant_indices, ir->constants.count, _NONE) || !_fill(&state->whole_indices, ir->constants.count, _NONE) || !_fill(&state->array_indices, ir->arrays.count, _NONE) || !_fill(&state->map_indices, ir->maps.count, _NONE) ||
                !_fill(&state->string_indices, ir->strings.count, _NONE) ||
                !_fill(&state->text_forms, ir->text_types.count, _NONE) || !_fill(&state->text_waited, ir->text_types.count, 0u) || !_fill(&state->method_tables, ir->method_tables.count, _NONE))
            {
                return false;
            }
            state->moves = _make_moves(allocator);
            return state->moves != nullptr;
        }

        static void _end_generation(_generation_t *generation, const allocator_t *allocator)
        {
            if (generation->state.moves != nullptr)
            {
                _destroy_moves(allocator, generation->state.moves);
            }
            _destroy_state(&generation->state);
            core::destroy(&generation->lookup.rows);
            core::destroy(&generation->parameters);
            core::destroy(&generation->modes);
            core::destroy(&generation->results);
            core::destroy(&generation->name.bytes);
            bytecode::destroy(&generation->builder);
        }

        // One function into a generation, its limits reported into `diagnostics`, or none when it is null. A function
        // with R7's tests is laid out from a copy of it with each in existing rows (005/04 R16).
        // `plain`: a plain form, measured for its limits alone where its bounds allow, emitted only where its words'
        // bound reaches the function's limit or `exact` asks for it (AQ136).
        static _function_result_t _one_function(_generation_t *generation, const ir::function_t *function, uint32_t index, const source::registry_t *registry, diagnostics::list_t *diagnostics, bool plain = false, bool exact = false)
        {
            _function_state_t *state = &generation->state;
            ir::function_t expanded = {};
            bool expanding = function->built && _has_tests(function);
            if (expanding && !_expand_tests(state->allocator, function, &expanded))
            {
                return _function_result_t::refused;
            }
            state->function = expanding ? &expanded : function;
            state->index = index;
            state->refused = false;
            bool measured = false;
            state->registers_bounded = false;
            // The entry's zeroing stands in for a `zero`, and a constant is read in place, in the optimized program
            // and never in O0's or the plain one each limit is measured on (plans/005-data 06 R41): those keep every
            // `zero` and every constant's copy, so the two levels' runs compare.
            state->drops_entry_zeros = generation->optimized && !plain;
            state->reads_constants_in_place = generation->reads_constants && !plain;
            state->shapes_loops = generation->optimized && !plain;
            const uint64_t words_maximum = state->builder->function_words_maximum > 0 && state->builder->function_words_maximum < bytecode::FUNCTION_WORDS_MAXIMUM ? state->builder->function_words_maximum : bytecode::FUNCTION_WORDS_MAXIMUM;
            const uint64_t words = state->shapes_loops ? _words_bound(state->function) : words_maximum;
            state->words_left = words < words_maximum ? words_maximum - words : 0;
            if (plain)
            {
                measured = !exact && _words_bound(state->function) < words_maximum;
                state->registers_bounded = measured && _register_bound(state->function) < bytecode::FRAME_REGISTERS_MAXIMUM;
                generation->bytes_bound += _function_bytes_bound(state->function);
            }
            _function_result_t result = _function(state, registry, diagnostics, &generation->parameters, &generation->modes, &generation->results, &generation->name, measured);
            state->registers_bounded = false;
            if (expanding)
            {
                ir::_destroy_body(&expanded);
            }
            return result;
        }

        // A function past a limit that its plain form fits (plans/008-speed 03 T8), in the first form between the two
        // that fits it as well: each made from the plain one in `lesser`, which is the IR's program with rows of its
        // own for its functions, so that nobody else's is touched. `limited` where neither does.
        static _function_result_t _lesser_form(_generation_t *real, ir::program_t *lesser, const ir::program_t *ir, const options_t &options, uint32_t index, const source::registry_t *registry, core::string_builder_t *message)
        {
            constexpr uint32_t WITHOUT[] = {ir::WITHOUT_INLINING, ir::WITHOUT_INLINING | ir::WITHOUT_MEMORY};
            if (lesser->functions.count == 0)
            {
                if (!core::resize(&lesser->functions, ir->functions.count))
                {
                    return _function_result_t::refused;
                }
                memcpy(lesser->functions.data, ir->functions.data, sizeof(ir::function_t) * ir->functions.count);
            }
            _function_result_t result = _function_result_t::limited;
            for (uint32_t form = ir->functions.data[index].inlined.count > 0 ? 0 : 1; form < PYCO_SCRIPT_COUNT_OF(WITHOUT) && result == _function_result_t::limited; form++)
            {
                ir::function_t *function = &lesser->functions.data[index];
                if (!ir::copy_function(function, &options.unoptimized.data[index], lesser->allocator))
                {
                    return _function_result_t::refused;
                }
                const ir::verified_t held = ir::optimize(lesser, index, message, WITHOUT[form]);
                result = held == ir::verified_t::held ? _one_function(real, function, index, registry, nullptr) : held == ir::verified_t::refused ? _function_result_t::refused : _function_result_t::faulted;
                ir::_destroy_body(function);
                if (result == _function_result_t::limited && real->builder.functions.count > index)
                {
                    bytecode::abandon_function(&real->builder);
                }
                if (result == _function_result_t::kept && options.forms != nullptr)
                {
                    options.forms[index] = static_cast<generated_form_t>(static_cast<uint32_t>(generated_form_t::calls_standing) + form);
                }
            }
            return result;
        }

        // How a generation ended whose state's last work was not kept.
        static generated_t _state_ended(const _function_state_t *state)
        {
            return state->records_past ? generated_t::limited : (state->faulted ? generated_t::faulted : generated_t::refused);
        }

        // A generation's interfaces first (plans/006-abstraction 02, the member call's encoding): their records, then
        // their members' signatures, before any function's.
        static generated_t _interfaces_first(_generation_t *generation)
        {
            return _intern_interfaces(&generation->state) ? generated_t::generated : _state_ended(&generation->state);
        }

        // The plain program whole, every function emitted, into `built`: a generation of its own in `plain`'s place,
        // its limits already reported but E9913's, which `limited` says (AQ136).
        static generated_t _plain_program(_generation_t *plain, const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, diagnostics::list_t *diagnostics, core::string_builder_t *message,
                                          const options_t &options, bytecode::program_t *built)
        {
            _end_generation(plain, allocator);
            if (!_begin_generation(plain, allocator, ir, registry, message, options))
            {
                return generated_t::refused;
            }
            generated_t first = _interfaces_first(plain);
            if (first != generated_t::generated)
            {
                return first;
            }
            for (uint32_t index = 0; index < ir->functions.count; index++)
            {
                _function_result_t result = _one_function(plain, &options.unoptimized.data[index], index, registry, diagnostics, true, true);
                if (result != _function_result_t::kept)
                {
                    return result == _function_result_t::refused ? generated_t::refused : (result == _function_result_t::limited ? generated_t::limited : generated_t::faulted);
                }
            }
            if (!_add_host_uses(&plain->state) || !_add_listing(&plain->state))
            {
                return _state_ended(&plain->state);
            }
            plain->builder.counted_bytes = _whole_bytes_left(&plain->state);
            bytecode::built_t finished = bytecode::finish(&plain->builder, built);
            return finished == bytecode::built_t::kept ? generated_t::generated : (finished == bytecode::built_t::limited ? generated_t::limited : generated_t::refused);
        }

        // Every program codegen makes is verified (plans/003 08 R6), once, into the proof the VM takes (09 R6): a
        // rejection is codegen's own fault.
        static generated_t _verified(const allocator_t *allocator, bytecode::program_t *built, bytecode::verified_program_t *program, core::string_builder_t *message, bool stretches)
        {
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(allocator, built, &rejection, program, bytecode::verify_options_t{.stretches = stretches});
            if (verified == bytecode::verified_t::refused)
            {
                return generated_t::refused;
            }
            if (verified == bytecode::verified_t::rejected)
            {
                core::clear(message);
                bool written = core::append(message, core::text("the bytecode verifier rejects "));
                if (rejection.function == bytecode::NO_FUNCTION)
                {
                    written = written && core::append(message, core::text("the block"));
                }
                else
                {
                    written = written && core::append(message, core::text("function ")) && core::append_unsigned(message, rejection.function);
                }
                if (rejection.offset != bytecode::NO_OFFSET)
                {
                    written = written && core::append(message, core::text(" at offset ")) && core::append_unsigned(message, rejection.offset);
                }
                PYCO_SCRIPT_UNUSED(written && core::append(message, core::text(": ")) && core::append(message, bytecode::rule_text(rejection.rule)));
                return generated_t::faulted;
            }
            return generated_t::generated;
        }

        generated_t generate(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, diagnostics::list_t *diagnostics, bytecode::verified_program_t *program, core::string_builder_t *message,
                             const options_t &options)
        {
            *program = {};
            // Every function built, or the program is no compiled one: the pipeline runs codegen only on a compilation
            // with no error, and E9908 is one.
            for (uint32_t index = 0; index < ir->functions.count; index++)
            {
                if (!ir->functions.data[index].built)
                {
                    PYCO_SCRIPT_UNUSED(core::append(message, core::text("function ")) && core::append_unsigned(message, index) && core::append(message, core::text(" is not built")));
                    return generated_t::faulted;
                }
            }
            // Bytecode holds every capability (005/03 C7), so a program using one it does not is the compiler's fault.
            ir::capabilities_t used = {};
            if (!ir::check_capabilities(ir, ir::CAPABILITIES_BYTECODE, &used))
            {
                return generated_t::refused;
            }
            if (used.lacking != 0)
            {
                PYCO_SCRIPT_UNUSED(core::append(message, core::text("the program uses a capability bytecode does not declare: ")) && core::append(message, ir::capability_name(used.lacking)));
                return generated_t::faulted;
            }
            // Every limit of the program as a whole is reported at the entry's name, the function the host runs, or the
            // first function's (R14).
            source::range_t entry = ir->functions.count > 0 ? ir->functions.data[ir->entry >= 0 ? static_cast<uint32_t>(ir->entry) : 0].name : source::range_t{};
            // The text forms and formats, by the IR's counts, which no pass changes, so an interpolation the optimizer
            // removes changes no verdict (005/05 R27, D19's AQ136 bullet): past what 24 bits name, E9913, as records.
            if (ir->text_types.count > bytecode::TEXT_FORMS_MAXIMUM || ir->format_count > bytecode::TEXT_FORMS_MAXIMUM)
            {
                diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
                return generated_t::limited;
            }
            // A level-independent program (005/05 AQ136, D6): at the optimized level `options.unoptimized` holds each
            // function's form before its passes, which is generated first, into a program of its own, as O0 would, and
            // every limit is that program's, reported as at O0. The optimized form is then generated, quietly; a
            // function that passes a limit its plain form fits is abandoned and its plain form generated instead, and a
            // program past 4 GiB where the plain one fits is the plain program whole.
            bool plain_level = options.unoptimized.count > 0;
            PYCO_SCRIPT_ASSERT(!plain_level || options.unoptimized.count == ir->functions.count, "a plain form for each function");
            _generation_t real = {};
            _generation_t plain = {};
            ir::program_t lesser = *ir; // `_lesser_form`'s, its functions' rows its own, made where one is needed
            lesser.allocator = allocator;
            lesser.functions = {.allocator = allocator};
            generated_t generated = _begin_generation(&real, allocator, ir, registry, message, options) && (!plain_level || _begin_generation(&plain, allocator, ir, registry, message, options)) ? generated_t::generated : generated_t::refused;
            real.optimized = plain_level;
            real.reads_constants = plain_level;
            real.state.places = options.places;
            generated = generated == generated_t::generated ? _interfaces_first(&real) : generated;
            generated = generated == generated_t::generated && plain_level ? _interfaces_first(&plain) : generated;
            if (generated == generated_t::limited)
            {
                // Past the records' limit by the interfaces and their signatures alone (006/02).
                diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
            }
            for (uint32_t index = 0; index < ir->functions.count && generated == generated_t::generated; index++)
            {
                _function_result_t result = _function_result_t::kept;
                if (plain_level)
                {
                    result = _one_function(&plain, &options.unoptimized.data[index], index, registry, diagnostics, true);
                }
                if (result == _function_result_t::kept)
                {
                    result = _one_function(&real, &ir->functions.data[index], index, registry, plain_level ? nullptr : diagnostics);
                    if (plain_level && result == _function_result_t::limited)
                    {
                        // Past a limit its plain form fits: a lesser form, and where none of them fits that one, in the
                        // optimized one's place, as it was measured, every `zero` and every constant's copy in it. A
                        // constant read in place is a target of its own, so the function could pass E9917 at this level
                        // alone (006/05 AQ628).
                        if (real.builder.functions.count > index)
                        {
                            bytecode::abandon_function(&real.builder);
                        }
                        result = _lesser_form(&real, &lesser, ir, options, index, registry, message);
                        if (result == _function_result_t::limited)
                        {
                            result = _one_function(&real, &options.unoptimized.data[index], index, registry, diagnostics, true, true);
                            if (options.forms != nullptr)
                            {
                                options.forms[index] = generated_form_t::plain;
                            }
                        }
                    }
                }
                generated = result == _function_result_t::kept ? generated_t::generated : (result == _function_result_t::refused ? generated_t::refused : (result == _function_result_t::limited ? generated_t::limited : generated_t::faulted));
            }
            bytecode::program_t built = {.allocator = allocator, .block = nullptr, .size = 0};
            bytecode::program_t plain_built = {.allocator = allocator, .block = nullptr, .size = 0};
            // The plain program's bytes: under their bound it fits, and past it, it is generated whole, exactly, to
            // say.
            uint64_t bytes_maximum = options.program_bytes_maximum > 0 && options.program_bytes_maximum < bytecode::PROGRAM_BYTES_MAXIMUM ? options.program_bytes_maximum : bytecode::PROGRAM_BYTES_MAXIMUM;
            bool plain_whole = false;
            if (generated == generated_t::generated && plain_level && plain.bytes_bound + program_bytes_bound(ir, registry, options.debug) > bytes_maximum)
            {
                generated = _plain_program(&plain, allocator, ir, registry, diagnostics, message, options, &plain_built);
                if (generated == generated_t::limited)
                {
                    diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
                }
                plain_whole = true;
            }
            if (generated == generated_t::generated && (!_add_host_uses(&real.state) || !_add_listing(&real.state)))
            {
                generated = _state_ended(&real.state);
                if (generated == generated_t::limited)
                {
                    diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
                }
            }
            if (generated == generated_t::generated)
            {
                real.builder.counted_bytes = _whole_bytes_left(&real.state);
                bytecode::built_t finished = bytecode::finish(&real.builder, &built);
                if (finished == bytecode::built_t::limited && plain_level)
                {
                    // Past 4 GiB where the plain program fits: that program, whole.
                    bytecode::destroy(&built);
                    generated = plain_whole ? generated_t::generated : _plain_program(&plain, allocator, ir, registry, diagnostics, message, options, &plain_built);
                    if (generated == generated_t::limited)
                    {
                        diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
                    }
                    built = plain_built;
                    plain_built = {.allocator = allocator, .block = nullptr, .size = 0};
                }
                else if (finished == bytecode::built_t::limited)
                {
                    diagnostics::report(diagnostics, diagnostics::code_t::e9913, entry);
                    generated = generated_t::limited;
                }
                else if (finished == bytecode::built_t::refused)
                {
                    generated = generated_t::refused;
                }
            }
            if (generated == generated_t::generated)
            {
                generated = _verified(allocator, &built, program, message, options.stretches);
            }
            _end_generation(&real, allocator);
            core::destroy(&lesser.functions);
            if (plain_level)
            {
                _end_generation(&plain, allocator);
            }
            if (generated != generated_t::generated)
            {
                bytecode::destroy(program);
                *program = {};
            }
            bytecode::destroy(&built);
            bytecode::destroy(&plain_built);
            return generated;
        }

        // The compile-time program's generation (04 R3 (b)): its one generation, the IR's structs whose interfaces it
        // has made, and the program: its block's room, its verified form and the verifier's state kept for the next
        // growth (R19).
        struct open_generation_t
        {
            _generation_t generation;
            const allocator_t *allocator;
            const source::registry_t *registry;
            uint32_t structures;
            bool spent; // a growth ended it
            grown_options_t options;
            bytecode::block_room_t room;
            bytecode::verified_program_t verified;
            bytecode::resumable_t *resumable;
            uint32_t laid_out;
            uint32_t extended;
            uint32_t growths; // begun, the plant's count
        };

        generated_t open_generation(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, const options_t &options, const grown_options_t &grown, open_generation_t **generation)
        {
            PYCO_SCRIPT_ASSERT(options.unoptimized.count == 0, "the compile-time program is generated at O0");
            *generation = static_cast<open_generation_t *>(core::allocate(allocator, sizeof(open_generation_t), alignof(open_generation_t)));
            if (*generation == nullptr)
            {
                return generated_t::refused;
            }
            **generation = {.generation = {}, .allocator = allocator, .registry = registry, .structures = 0, .spent = false, .options = grown, .room = {}, .verified = {}, .resumable = nullptr, .laid_out = 0, .extended = 0, .growths = 0};
            if (!_begin_generation(&(*generation)->generation, allocator, ir, registry, nullptr, options))
            {
                close_generation(*generation);
                *generation = nullptr;
                return generated_t::refused;
            }
            // Every instruction of the compile-time program can trap by the budget, each counted as a step (006/04
            // R30), so each has a debug entry, which `verify_resumable` holds.
            (*generation)->generation.builder.every_row = true;
            (*generation)->generation.reads_constants = true;
            if (grown.member_signatures_maximum > 0 && grown.member_signatures_maximum < bytecode::MEMBER_SIGNATURES_MAXIMUM)
            {
                (*generation)->generation.state.member_signatures_maximum = grown.member_signatures_maximum;
            }
            return generated_t::generated;
        }

        // A rejection's text, as `_verified` gives it.
        static generated_t _rejected(const bytecode::rejection_t &rejection, core::string_builder_t *message)
        {
            core::clear(message);
            bool written = core::append(message, core::text("the bytecode verifier rejects the compile-time program's "));
            written = written && (rejection.function == bytecode::NO_FUNCTION ? core::append(message, core::text("block")) : core::append(message, core::text("function ")) && core::append_unsigned(message, rejection.function));
            written = written && (rejection.offset == bytecode::NO_OFFSET || (core::append(message, core::text(" at offset ")) && core::append_unsigned(message, rejection.offset)));
            PYCO_SCRIPT_UNUSED(written && core::append(message, core::text(": ")) && core::append(message, bytecode::rule_text(rejection.rule)));
            return generated_t::faulted;
        }

        // The block, grown by what the builder added: written into its room and what it adds verified (`verify_more`),
        // or, when the room runs out, in the test mode, or at the first growth, laid out anew and verified from
        // nothing.
        static generated_t _grown_program(open_generation_t *open, diagnostics::list_t *diagnostics, const ir::function_t *entry, core::string_builder_t *message)
        {
            bytecode::rejection_t rejection = {};
            bytecode::extended_t extended = open->resumable != nullptr && !open->options.anew_every_growth ? bytecode::extend(&open->generation.builder, bytecode::grown_block(&open->verified), &open->room) : bytecode::extended_t::no_room;
            if (extended == bytecode::extended_t::limited)
            {
                ir::report_limit(diagnostics, open->generation.state.ir, entry, diagnostics::code_t::e9913);
                return generated_t::limited;
            }
            bytecode::verified_t verified = bytecode::verified_t::accepted;
            if (extended == bytecode::extended_t::kept)
            {
                open->extended++;
                verified = bytecode::verify_more(open->resumable, &open->verified, &rejection);
            }
            else
            {
                // Anew: nothing of the old block is kept, nor anything that pointed into it (R19).
                bytecode::destroy(open->resumable);
                open->resumable = nullptr;
                bytecode::destroy(&open->verified);
                open->verified = {};
                bytecode::program_t built = {.allocator = open->allocator, .block = nullptr, .size = 0};
                bytecode::built_t finished = bytecode::finish_room(&open->generation.builder, &built, &open->room);
                if (finished != bytecode::built_t::kept)
                {
                    if (finished == bytecode::built_t::limited)
                    {
                        ir::report_limit(diagnostics, open->generation.state.ir, entry, diagnostics::code_t::e9913);
                    }
                    return finished == bytecode::built_t::limited ? generated_t::limited : generated_t::refused;
                }
                open->laid_out++;
                verified = bytecode::verify_resumable(open->allocator, &built, &rejection, &open->verified, &open->resumable);
                bytecode::destroy(&built);
            }
            if (verified != bytecode::verified_t::accepted)
            {
                return verified == bytecode::verified_t::refused ? generated_t::refused : _rejected(rejection, message);
            }
            if (!open->options.equal_after_growth)
            {
                return generated_t::generated;
            }
            // The equality (R19): the block verified from nothing, with the room's rules, every table compared.
            bytecode::verified_program_t whole = {};
            bytecode::resumable_t *again = nullptr;
            bytecode::program_t view = {.allocator = open->allocator, .block = bytecode::grown_block(&open->verified), .size = bytecode::program(&open->verified)->size};
            bytecode::rejection_t whole_rejection = {};
            bytecode::verified_t whole_verified = bytecode::verify_resumable(open->allocator, &view, &whole_rejection, &whole, &again);
            bool alike = whole_verified == bytecode::verified_t::accepted && bytecode::verified_alike(&whole, &open->verified, message);
            if (whole_verified == bytecode::verified_t::rejected)
            {
                PYCO_SCRIPT_UNUSED(_rejected(whole_rejection, message));
            }
            bytecode::destroy(again);
            // The block is the grown program's: taken back before the whole one is destroyed.
            whole._program = {};
            bytecode::destroy(&whole);
            if (whole_verified == bytecode::verified_t::refused)
            {
                return generated_t::refused;
            }
            return alike ? generated_t::generated : generated_t::faulted;
        }

        generated_t generate_grown(open_generation_t *open, diagnostics::list_t *diagnostics, const bytecode::verified_program_t **program, core::string_builder_t *message)
        {
            *program = nullptr;
            PYCO_SCRIPT_ASSERT(!open->spent, "a spent generation grows no more");
            _generation_t *generation = &open->generation;
            _function_state_t *state = &generation->state;
            const ir::program_t *ir = state->ir;
            state->message = message;
            uint32_t first = generation->builder.functions.count; // the IR's functions generated, in its order
            open->spent = true;
            open->growths++;
            if (open->options.fault_at_growth == open->growths)
            {
                PYCO_SCRIPT_UNUSED(core::append(message, core::text("the tests' planted fault of a growth")));
                return generated_t::faulted;
            }
            for (uint32_t index = first; index < ir->functions.count; index++)
            {
                if (!ir->functions.data[index].built)
                {
                    PYCO_SCRIPT_UNUSED(core::append(message, core::text("function ")) && core::append_unsigned(message, index) && core::append(message, core::text(" is not built")));
                    return generated_t::faulted;
                }
            }
            // Bytecode holds every capability (005/03 C7): a program's capabilities lack none of its, so no growth's
            // functions are read for them (the whole program's check is `generate`'s). A target declaring fewer does
            // not compile until a growth's check is written (R3's list).
            static_assert(ir::CAPABILITIES_BYTECODE == (1u << ir::CAPABILITY_COUNT) - 1, "bytecode declares every capability");
            // A limit of the program's whole at the constant's expression, noting it is the constant's compile-time
            // program's: the made function's `limited_at` and note, the entry's.
            PYCO_SCRIPT_ASSERT(ir->entry >= 0 && static_cast<uint32_t>(ir->entry) < ir->functions.count, "the made function is the compile-time program's entry");
            const ir::function_t *entry = &ir->functions.data[ir->entry];
            if (ir->text_types.count > bytecode::TEXT_FORMS_MAXIMUM || ir->format_count > bytecode::TEXT_FORMS_MAXIMUM)
            {
                ir::report_limit(diagnostics, ir, entry, diagnostics::code_t::e9913);
                return generated_t::limited;
            }
            // The tables of what the growth added, each made on first use.
            if (!_fill_grown(&state->structure_records, ir->structures.count, _NONE) || !_fill_grown(&state->record_waited, ir->structures.count, 0u) || !_fill_grown(&state->structure_layouts, ir->structures.count, bytecode::layout_t{}) ||
                !_fill_grown(&state->field_offsets, ir->fields.count, uint64_t{0}) || !_fill_grown(&state->constant_indices, ir->constants.count, _NONE) || !_fill_grown(&state->whole_indices, ir->constants.count, _NONE) || !_fill_grown(&state->array_indices, ir->arrays.count, _NONE) ||
                !_fill_grown(&state->map_indices, ir->maps.count, _NONE) || !_fill_grown(&state->string_indices, ir->strings.count, _NONE) || !_fill_grown(&state->text_forms, ir->text_types.count, _NONE) || !_fill_grown(&state->text_waited, ir->text_types.count, 0u) ||
                !_fill_grown(&state->method_tables, ir->method_tables.count, _NONE))
            {
                return generated_t::refused;
            }
            generated_t generated = generated_t::generated;
            if (!_intern_interfaces(state, open->structures))
            {
                generated = _state_ended(state);
                if (generated == generated_t::limited)
                {
                    ir::report_limit(diagnostics, ir, entry, diagnostics::code_t::e9913);
                }
            }
            open->structures = ir->structures.count;
            if (generated == generated_t::generated && !_add_host_functions(state, state->builder->host_functions.count / bytecode::HOST_FUNCTION_WORDS))
            {
                generated = _state_ended(state);
            }
            for (uint32_t index = first; index < ir->functions.count && generated == generated_t::generated; index++)
            {
                _function_result_t result = _one_function(generation, &ir->functions.data[index], index, open->registry, diagnostics);
                generated = result == _function_result_t::kept ? generated_t::generated : (result == _function_result_t::refused ? generated_t::refused : (result == _function_result_t::limited ? generated_t::limited : generated_t::faulted));
            }
            if (generated == generated_t::generated)
            {
                generated = _grown_program(open, diagnostics, entry, message);
            }
            open->spent = generated != generated_t::generated;
            state->message = nullptr;
            *program = generated == generated_t::generated ? &open->verified : nullptr;
            return generated;
        }

        void growths(const open_generation_t *generation, uint32_t *laid_out, uint32_t *extended)
        {
            *laid_out = generation->laid_out;
            *extended = generation->extended;
        }

        void close_generation(open_generation_t *generation)
        {
            if (generation != nullptr)
            {
                const allocator_t *allocator = generation->allocator;
                bytecode::destroy(generation->resumable);
                bytecode::destroy(&generation->verified);
                _end_generation(&generation->generation, allocator);
                core::free(allocator, generation, sizeof(open_generation_t), alignof(open_generation_t));
            }
        }
    } // namespace codegen
} // namespace pyco_script
