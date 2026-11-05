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
            core::destroy(&state->feeds);
            core::destroy(&state->region_last);
            core::destroy(&state->outermost_loop);
            core::destroy(&state->header_loop);
            core::destroy(&state->loads);
            core::destroy(&state->hoisted);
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
            core::destroy(&state->structure_layouts);
            core::destroy(&state->field_offsets);
            core::destroy(&state->constant_indices);
            core::destroy(&state->record_stack);
            core::destroy(&state->record_words);
            core::destroy(&state->record_layouts);
            core::destroy(&state->constant_bytes);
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
                    .feeds = {.allocator = allocator},
                    .region_last = {.allocator = allocator},
                    .outermost_loop = {.allocator = allocator},
                    .header_loop = {.allocator = allocator},
                    .loads = {.allocator = allocator},
                    .hoisted = {.allocator = allocator, .seed = map_seed},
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
                    .starting = {.allocator = allocator},
                    .next_start = {.allocator = allocator},
                    .ending = {.allocator = allocator},
                    .next_end = {.allocator = allocator},
                    .highest = _NONE,
                    .positions = 0,
                    .temporary_used = false,
                    .temporary = 0,
                    .out_of_registers = false,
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
                    .slots_past = false,
                    .memory_past = false,
                    .structure_records = {.allocator = allocator},
                    .structure_layouts = {.allocator = allocator},
                    .field_offsets = {.allocator = allocator},
                    .constant_indices = {.allocator = allocator},
                    .records_past = false,
                    .record_stack = {.allocator = allocator},
                    .record_words = {.allocator = allocator},
                    .record_layouts = {.allocator = allocator},
                    .constant_bytes = {.allocator = allocator}};
        }

        // What one function gave.
        enum class _function_result_t : uint32_t
        {
            kept = 0,
            refused,
            limited,
            faulted,
        };

        static _function_result_t _function(_function_state_t *state, const source::registry_t *registry, diagnostics::list_t *diagnostics, core::array_t<bytecode::type_t> *parameters, core::array_t<bytecode::parameter_mode_t> *modes,
                                            core::array_t<bytecode::type_t> *results, core::string_builder_t *name)
        {
            const ir::program_t *ir = state->ir;
            const ir::function_t *function = state->function;
            const ir::signature_t &signature = function->signature;
            if (!_signature_of(ir, signature, parameters, modes, results))
            {
                return _function_result_t::refused;
            }
            // A function whose signature holds a struct is no host's to call in stage 01 (R10): `find` gives the zero
            // handle.
            bool callable = function->callable && !_has_structures(ir, signature);
            // A root module's function is named as written, which a host finds it by (20); any other has its module's
            // path before its name, and no host finds it.
            core::clear(name);
            bool qualified = !function->callable && function->module_path_length > 0;
            bool named = !qualified || (core::append(name, {.data = ir->module_paths.data + function->module_path_first, .length = function->module_path_length}) && core::append_byte(name, '.'));
            if (!named || !core::append(name, source::text(registry, function->name)))
            {
                return _function_result_t::refused;
            }
            // A result's success values count as its results (005/04 R13), though one record carries them, since a
            // destructuring and `return a, b` treat them as several.
            uint32_t declared = signature.result_count - signature.write_back_count;
            if (declared == 1 && ir::is_result(ir, ir->types.data[signature.first_type + signature.parameter_count]) &&
                ir::success_count(ir, ir->types.data[signature.first_type + signature.parameter_count]) + signature.write_back_count > bytecode::RESULTS_MAXIMUM)
            {
                diagnostics::report(diagnostics, diagnostics::code_t::e9910, function->name);
                return _function_result_t::limited;
            }
            bytecode::built_t begun = bytecode::begin_function(state->builder, core::view(name), function->name, {.data = parameters->data, .count = parameters->count}, {.data = modes->data, .count = modes->count}, {.data = results->data, .count = results->count},
                                                               signature.write_back_count, callable);
            if (begun == bytecode::built_t::refused)
            {
                return _function_result_t::refused;
            }
            if (begun == bytecode::built_t::limited)
            {
                diagnostics::report(diagnostics, diagnostics::code_t::e9910, function->name);
                return _function_result_t::limited;
            }
            // The first allocation hoists every loaded constant before its loop; one past r254 is tried again with each
            // constant loaded at its use, and only then is E9909 (AQ4), unless more IR values than the registers are
            // live at a block's start, which no loading changes (R15).
            state->hoisting = true;
            if (!_allocate(state) || state->refused)
            {
                if (state->records_past)
                {
                    diagnostics::report(diagnostics, diagnostics::code_t::e9913, function->name);
                    return _function_result_t::limited;
                }
                return _function_result_t::refused;
            }
            // R19's limits, at the function's name: its struct values live at once, and its frame's memory.
            if (state->slots_past || state->memory_past)
            {
                diagnostics::report(diagnostics, state->slots_past ? diagnostics::code_t::e9917 : diagnostics::code_t::e9916, function->name);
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
                diagnostics::report(diagnostics, diagnostics::code_t::e9909, function->name);
                return _function_result_t::limited;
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
                    diagnostics::report(diagnostics, diagnostics::code_t::e9912, function->name);
                    return _function_result_t::limited;
                }
                return _function_result_t::refused;
            }
            ir::verified_t checked = _check(state);
            if (checked != ir::verified_t::held)
            {
                return checked == ir::verified_t::refused ? _function_result_t::refused : _function_result_t::faulted;
            }
            bytecode::built_t ended = bytecode::end_function(state->builder, state->frame_size, state->memory_size);
            if (ended != bytecode::built_t::kept)
            {
                PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("a frame past the encoding's registers")));
                return _function_result_t::faulted;
            }
            return _function_result_t::kept;
        }

        generated_t generate(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, diagnostics::list_t *diagnostics, bytecode::verified_program_t *program, core::string_builder_t *message,
                             const options_t &options)
        {
            *program = {};
            bytecode::program_t built = {.allocator = allocator, .block = nullptr, .size = 0};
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
            bytecode::builder_t builder = {.allocator = allocator,
                                           .debug = options.debug,
                                           .registry = registry,
                                           .function_words_maximum = options.function_words_maximum,
                                           .program_bytes_maximum = options.program_bytes_maximum,
                                           .functions = {.allocator = allocator},
                                           .types = {.allocator = allocator},
                                           .modes = {.allocator = allocator},
                                           .constants = {.allocator = allocator},
                                           .code = {.allocator = allocator},
                                           .table_directory = {.allocator = allocator},
                                           .tables = {.allocator = allocator},
                                           .names = {.allocator = allocator},
                                           .entries = {.allocator = allocator},
                                           .callable = {.allocator = allocator},
                                           ._pool = {.allocator = allocator, .seed = options.map_seed},
                                           ._open = false};
            _lookup_t lookup = {.rows = {.allocator = allocator}};
            _function_state_t state = _make_state(allocator, options.map_seed);
            core::array_t<bytecode::type_t> parameters = {.allocator = allocator};
            core::array_t<bytecode::parameter_mode_t> modes = {.allocator = allocator};
            core::array_t<bytecode::type_t> results = {.allocator = allocator};
            core::string_builder_t name = {.bytes = {.allocator = allocator}};
            state.ir = ir;
            state.lookup = &lookup;
            // The program's records and struct constants, each made once, on first use.
            if (!_fill(&state.structure_records, ir->structures.count, _NONE) || !_fill(&state.structure_layouts, ir->structures.count, bytecode::layout_t{}) || !_fill(&state.field_offsets, ir->fields.count, uint64_t{0}) ||
                !_fill(&state.constant_indices, ir->constants.count, _NONE))
            {
                _destroy_state(&state);
                core::destroy(&lookup.rows);
                bytecode::destroy(&builder);
                return generated_t::refused;
            }
            state.builder = &builder;
            state.message = message;
            state.moves = _make_moves(allocator);
            generated_t generated = state.moves == nullptr ? generated_t::refused : generated_t::generated;
            for (uint32_t index = 0; index < ir->functions.count && generated == generated_t::generated; index++)
            {
                // A function with R7's tests is laid out from a copy of it with each in existing rows (005/04 R16).
                const ir::function_t *function = &ir->functions.data[index];
                ir::function_t expanded = {};
                bool expanding = function->built && _has_tests(function);
                if (expanding && !_expand_tests(allocator, function, &expanded))
                {
                    generated = generated_t::refused;
                    break;
                }
                state.function = expanding ? &expanded : function;
                state.index = index;
                state.refused = false;
                _function_result_t result = _function(&state, registry, diagnostics, &parameters, &modes, &results, &name);
                generated = result == _function_result_t::kept ? generated_t::generated : (result == _function_result_t::refused ? generated_t::refused : (result == _function_result_t::limited ? generated_t::limited : generated_t::faulted));
                if (expanding)
                {
                    ir::_destroy_body(&expanded);
                }
            }
            if (generated == generated_t::generated)
            {
                bytecode::built_t finished = bytecode::finish(&builder, &built);
                if (finished == bytecode::built_t::limited)
                {
                    // At the entry's name, the function the host runs, or the first function's (R14).
                    uint32_t at = ir->entry >= 0 ? static_cast<uint32_t>(ir->entry) : 0;
                    diagnostics::report(diagnostics, diagnostics::code_t::e9913, ir->functions.count > 0 ? ir->functions.data[at].name : source::range_t{});
                    generated = generated_t::limited;
                }
                else if (finished == bytecode::built_t::refused)
                {
                    generated = generated_t::refused;
                }
                else
                {
                    // Every program codegen makes is verified (plans/003 08 R6), once, into the proof the VM takes (09
                    // R6): a rejection is codegen's own fault.
                    bytecode::rejection_t rejection = {};
                    bytecode::verified_t verified = bytecode::verify(allocator, &built, &rejection, program);
                    if (verified == bytecode::verified_t::refused)
                    {
                        generated = generated_t::refused;
                    }
                    else if (verified == bytecode::verified_t::rejected)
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
                        generated = generated_t::faulted;
                    }
                }
            }
            _destroy_moves(allocator, state.moves);
            _destroy_state(&state);
            core::destroy(&lookup.rows);
            core::destroy(&parameters);
            core::destroy(&modes);
            core::destroy(&results);
            core::destroy(&name.bytes);
            bytecode::destroy(&builder);
            if (generated != generated_t::generated)
            {
                bytecode::destroy(program);
                *program = {};
            }
            bytecode::destroy(&built);
            return generated;
        }
    } // namespace codegen
} // namespace pyco_script
