// compile_time/compile_time.cpp - a constant's run (plans/006-abstraction 04 R4, R18): the compile-time program
// declared by the run's closure and the constant's made function, each function built, verified and generated, the
// made function run in the compile's one context under 18's limits, and its value walked out into the checker's
// neutral tree (`semantic::run_values_t`).
//
// What a run makes is counted in the context (vm::counter_t, R6) from the compile's memory so far, and its value's
// copy on the way back too. A builder's or codegen's limit met beneath the run is reported into the check's list as
// the program's own build reports it (R18's one reporter). The program grows (R3 (b), R19): each run declares, builds,
// verifies and generates what its closure adds, each function once a compile.

#include "compile_time.h"

#include <pyco-script/src/core/float_environment.h>
#include <pyco-script/src/vm/vm_compile_time.h>

#include <string.h>

namespace pyco_script
{
    namespace compile_time
    {
        // 18's limits of a constant expression's run (compile_time.h).
        constexpr uint64_t _STEPS = STEPS;
        constexpr uint32_t _DEPTH = DEPTH;
        // A value's nesting at most E9907's 256 levels, what a literal can write (R18), and 18's memory limit, 2^24
        // bytes and elements over a compile (R6, U1).
        constexpr uint32_t _NESTING = 256;
        constexpr uint64_t _MEMORY = uint64_t{1} << 24;
        // The context's first stacks and its frames' memory's chunk, the compile's own and never the host's
        // configuration's (pyco_script_config.h), so the count is a function of the program alone (AQ476): 18's limits
        // are the same for every host. The first state, one chunk among it, counts nothing; past it, a chunk counts its
        // bytes, 64 KiB or a frame's own memory when that is larger.
        constexpr uint32_t _REGISTERS = 4096;
        constexpr uint64_t _CHUNK = uint64_t{1} << 16;

        static void *_allocate(void *user_data, size_t size, size_t alignment)
        {
            recording_allocator_t *recording = static_cast<recording_allocator_t *>(user_data);
            void *block = core::allocate(recording->parent, size, alignment);
            recording->refused = recording->refused || block == nullptr;
            return block;
        }

        static void *_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            recording_allocator_t *recording = static_cast<recording_allocator_t *>(user_data);
            void *block = core::reallocate(recording->parent, pointer, old_size, new_size, alignment);
            recording->refused = recording->refused || (block == nullptr && new_size > 0);
            return block;
        }

        static void _free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            recording_allocator_t *recording = static_cast<recording_allocator_t *>(user_data);
            core::free(recording->parent, pointer, size, alignment);
        }

        // The made function's struct result's area, as a host gives one (plans/005-data 01 R10): the result slot's
        // record laid out, zeroed, and released once read.
        struct _area_t
        {
            uint32_t record;
            uint8_t *bytes;
            uint64_t size;
        };

        // A value of the run's still to be walked out: its node in the tree, its bytecode type (a scalar, or
        // RECORD_BASE plus a record), where its bytes are, and its level, the tree's root at 1.
        struct _pending_t
        {
            uint32_t node;
            uint32_t type;
            const uint8_t *at;
            uint32_t level;
        };

        // A scalar's canonical bits from its bytes in memory (07 R1): a signed integer narrower than 64 bits
        // sign-extended.
        static uint64_t _scalar_bits(const uint8_t *bytes, bytecode::type_t scalar)
        {
            uint32_t width = static_cast<uint32_t>(bytecode::scalar_layout(scalar).size);
            uint64_t bits = 0;
            memcpy(&bits, bytes, width);
            if (bytecode::is_signed(scalar) && width < 8 && ((bits >> (8 * width - 1)) & 1) != 0)
            {
                bits |= ~uint64_t{0} << (8 * width);
            }
            return bits;
        }

        static uint64_t _size_of(const bytecode::verified_program_t *verified, uint32_t type)
        {
            return type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(verified, type - bytecode::RECORD_BASE).size;
        }

        // `count` nodes for a node's children, after every node written, the tree's room grown geometrically (AQ477:
        // an exact resize at every parent is quadratic where the allocator moves); false when refused.
        static bool _children(semantic::run_values_t *values, const _pending_t &parent, uint32_t count, uint32_t *first)
        {
            *first = values->nodes.count;
            if (!core::reserve_grown(&values->nodes, uint64_t{values->nodes.count} + count) || !core::resize(&values->nodes, values->nodes.count + count))
            {
                return false;
            }
            values->nodes.data[parent.node].first = *first;
            values->nodes.data[parent.node].count = count;
            return true;
        }

        // Charges `units` of the copy, in 18's terms, against what stays alive once the run ends: the compile's
        // constants and the copy so far. The run's storage and what it grew of the context are given back as it ends,
        // so neither is beside it: the value is counted once, as its copy (AQ481).
        static bool _copy_charged(const vm::counter_t *counter, uint64_t *charged, uint64_t units)
        {
            uint64_t held = counter->base + *charged;
            if (held > counter->limit || units > counter->limit - held)
            {
                return false;
            }
            *charged += units;
            return true;
        }

        // The way back (R4, R18): the result walked out of the context into the checker's tree, every kind a constant
        // can hold, by one loop over a stack of its own (K3), so a value that holds an array of itself costs no
        // native stack however deep its data. Shared storage comes back as its own copy, which is charged: every node
        // and every string's byte made counts against 18's memory limit, so a value small in the context and large
        // unfolded ends E9903 `memory`. A value nested past E9907's 256 levels, deeper than a literal can write, ends
        // E9903 `nesting`, so every later walk of a constant's value is bounded. An interface value is
        // a node that says so, which the checker refuses (AQ531). A kind refused by its type first, a span and a
        // function value, is a fault of ours.
        static semantic::run_end_t _walk_out(const bytecode::verified_program_t *verified, const bytecode::function_t &made, const uint64_t *results, uint32_t record, const uint8_t *area, const vm::counter_t *counter,
                                             uint64_t *charged, semantic::run_values_t *values, semantic::run_report_t *report)
        {
            const bytecode::program_t *block = bytecode::program(verified);
            if (area == nullptr)
            {
                PYCO_SCRIPT_ASSERT(made.results.count == 1, "a made function's value is its one result");
                return core::push(&values->nodes, semantic::run_value_t{.kind = semantic::run_kind_t::scalar, .bits = results[0], .first = 0, .count = 0}) ? semantic::run_end_t::ran : semantic::run_end_t::refused;
            }
            core::array_t<_pending_t> pending = {.allocator = values->nodes.allocator};
            semantic::run_end_t end = semantic::run_end_t::ran;
            if (!core::resize(&values->nodes, 1) || !core::push(&pending, _pending_t{.node = 0, .type = bytecode::RECORD_BASE + record, .at = area, .level = 1}))
            {
                end = semantic::run_end_t::refused;
            }
            while (end == semantic::run_end_t::ran && pending.count > 0)
            {
                _pending_t top = pending.data[--pending.count];
                semantic::run_value_t &node = values->nodes.data[top.node];
                node = {.kind = semantic::run_kind_t::scalar, .bits = 0, .first = 0, .count = 0};
                if (top.level > _NESTING)
                {
                    report->limit = semantic::run_limit_t::nesting;
                    end = semantic::run_end_t::limited;
                    break;
                }
                if (top.type < bytecode::TYPE_COUNT)
                {
                    node.bits = _scalar_bits(top.at, static_cast<bytecode::type_t>(top.type));
                    continue;
                }
                uint32_t held = top.type - bytecode::RECORD_BASE;
                bytecode::record_t row = bytecode::record(block, held);
                uint64_t word = 0;
                uint32_t first = 0;
                bool kept = true;
                switch (row.kind)
                {
                case bytecode::record_kind_t::string:
                {
                    // Its word the header's address, or 0 for "".
                    memcpy(&word, top.at, sizeof(word));
                    const bytecode::string_header_t *header = reinterpret_cast<const bytecode::string_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t length = header == nullptr ? 0 : header->length;
                    uint32_t start = values->bytes.count;
                    if (!_copy_charged(counter, charged, length))
                    {
                        report->limit = semantic::run_limit_t::memory;
                        end = semantic::run_end_t::limited;
                        break;
                    }
                    kept = core::reserve_grown(&values->bytes, uint64_t{start} + length) && core::resize(&values->bytes, start + length);
                    if (kept && length > 0)
                    {
                        memcpy(values->bytes.data + start, header + 1, length);
                    }
                    values->nodes.data[top.node] = {.kind = semantic::run_kind_t::string, .bits = 0, .first = start, .count = length};
                    break;
                }
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                    // A struct's fields, a vector's or a `quat`'s components, a matrix's columns, in order.
                    values->nodes.data[top.node].kind = semantic::run_kind_t::record;
                    kept = _children(values, top, static_cast<uint32_t>(row.fields.count), &first);
                    for (uint32_t field = 0; kept && field < row.fields.count; field++)
                    {
                        kept = core::push(&pending, _pending_t{.node = first + field, .type = row.fields.data[field], .at = top.at + bytecode::field_offset(verified, held, field), .level = top.level + 1});
                    }
                    break;
                case bytecode::record_kind_t::optional:
                {
                    // Its payload's one field when present (20).
                    bool present = top.at[bytecode::presence_offset(verified, held)] != 0;
                    values->nodes.data[top.node].kind = semantic::run_kind_t::optional;
                    kept = _children(values, top, present ? 1 : 0, &first);
                    if (kept && present)
                    {
                        uint32_t payload = row.fields.data[0] - bytecode::RECORD_BASE;
                        const uint8_t *at = top.at + bytecode::field_offset(verified, held, 0) + bytecode::field_offset(verified, payload, 0);
                        kept = core::push(&pending, _pending_t{.node = first, .type = bytecode::record(block, payload).fields.data[0], .at = at, .level = top.level + 1});
                    }
                    break;
                }
                case bytecode::record_kind_t::enumeration:
                {
                    // Its tag, its case's index, then that case's payload's fields (005/03 R9); a result's too, an enum
                    // of `ok` and `failed` (005/04 R6).
                    uint32_t tag = 0;
                    memcpy(&tag, top.at, sizeof(tag));
                    PYCO_SCRIPT_ASSERT(tag < row.fields.count, "an enum's tag names one of its cases");
                    uint32_t payload = row.fields.data[tag] - bytecode::RECORD_BASE;
                    bytecode::record_t fields = bytecode::record(block, payload);
                    const uint8_t *at = top.at + bytecode::field_offset(verified, held, tag);
                    values->nodes.data[top.node].kind = semantic::run_kind_t::variant;
                    values->nodes.data[top.node].bits = tag;
                    kept = _children(values, top, static_cast<uint32_t>(fields.fields.count), &first);
                    for (uint32_t field = 0; kept && field < fields.fields.count; field++)
                    {
                        kept = core::push(&pending, _pending_t{.node = first + field, .type = fields.fields.data[field], .at = at + bytecode::field_offset(verified, payload, field), .level = top.level + 1});
                    }
                    break;
                }
                case bytecode::record_kind_t::array:
                case bytecode::record_kind_t::fixed:
                {
                    // A dynamic array's elements from its header, 0 for the empty array; a fixed array's inline, whose
                    // bytes may be fewer than a header's address (AQ585: `[4]uint8`'s were read as one).
                    bool fixed = row.kind == bytecode::record_kind_t::fixed;
                    if (!fixed)
                    {
                        memcpy(&word, top.at, sizeof(word));
                    }
                    const bytecode::array_header_t *header = fixed ? nullptr : reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t element = fixed ? row.fields.data[0] : header == nullptr ? 0 : header->element;
                    uint32_t length = fixed ? row.length : header == nullptr ? 0 : header->length;
                    const uint8_t *elements = fixed ? top.at : header == nullptr ? nullptr : header->elements;
                    uint64_t stride = length > 0 ? _size_of(verified, element) : 0;
                    values->nodes.data[top.node].kind = semantic::run_kind_t::array;
                    if (!_copy_charged(counter, charged, length))
                    {
                        report->limit = semantic::run_limit_t::memory;
                        end = semantic::run_end_t::limited;
                        break;
                    }
                    kept = _children(values, top, length, &first);
                    for (uint32_t index = 0; kept && index < length; index++)
                    {
                        kept = core::push(&pending, _pending_t{.node = first + index, .type = element, .at = elements + uint64_t{index} * stride, .level = top.level + 1});
                    }
                    break;
                }
                case bytecode::record_kind_t::map:
                {
                    // Its live entries in its order, each its key then its value; 0 for the empty map.
                    memcpy(&word, top.at, sizeof(word));
                    const bytecode::map_header_t *map = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t length = map == nullptr ? 0 : map->length;
                    values->nodes.data[top.node].kind = semantic::run_kind_t::map;
                    if (!_copy_charged(counter, charged, length))
                    {
                        report->limit = semantic::run_limit_t::memory;
                        end = semantic::run_end_t::limited;
                        break;
                    }
                    kept = _children(values, top, 2 * length, &first);
                    values->nodes.data[top.node].count = length;
                    const uint8_t *entries = map == nullptr ? nullptr : reinterpret_cast<const uint8_t *>(map + 1);
                    for (uint32_t position = 0, entry = 0; kept && map != nullptr && position < map->used; position++)
                    {
                        const uint8_t *at = entries + uint64_t{position} * map->entry_bytes;
                        uint64_t stored = 0;
                        memcpy(&stored, at, sizeof(stored));
                        if (stored == bytecode::MAP_DEAD)
                        {
                            continue;
                        }
                        kept = core::push(&pending, _pending_t{.node = first + 2 * entry, .type = map->key, .at = at + bytecode::MAP_KEY_OFFSET, .level = top.level + 1}) &&
                               core::push(&pending, _pending_t{.node = first + 2 * entry + 1, .type = map->value, .at = at + map->value_offset, .level = top.level + 1});
                        entry++;
                    }
                    break;
                }
                case bytecode::record_kind_t::interface:
                    // No constant holds one, and the checker reports it where it stands in the value (AQ531): the place
                    // alone goes back, never what it holds.
                    values->nodes.data[top.node].kind = semantic::run_kind_t::interface;
                    break;
                case bytecode::record_kind_t::span:
                case bytecode::record_kind_t::function:
                    // Every kind named, no default (AQ295): a kind added is a compile error here.
                    PYCO_SCRIPT_ASSERT(false, "a constant holds no span and no function value (each refused by its type)");
                    end = semantic::run_end_t::faulted;
                    break;
                }
                end = end == semantic::run_end_t::ran && !kept ? semantic::run_end_t::refused : end;
            }
            core::destroy(&pending);
            return end;
        }

        // The label of the frame at `frame` of a trap's stack, which has a source (R8): at the operation that trapped
        // for the innermost, else at the call it made toward the next, naming the function with no source that call
        // reached when the next frame is one.
        static semantic::run_label_t _frame_label(const vm::context_t *machine, const bytecode::program_t *block, uint32_t frame)
        {
            bool innermost = frame + 1 == machine->frame_count;
            semantic::run_label_t label = {.range = {}, .function = bytecode::function(block, machine->frames[frame].function).name, .through = {}, .trapped = innermost};
            if (innermost)
            {
                label.range = machine->trap_range;
                return label;
            }
            PYCO_SCRIPT_UNUSED(bytecode::debug_range(block, machine->frames[frame].function, vm::compile_time::call_offset(machine, frame + 1), &label.range));
            bytecode::function_t next = bytecode::function(block, machine->frames[frame + 1].function);
            label.through = next.no_source ? next.name : core::string_view_t{};
            return label;
        }

        // A trap's labels (R8, said exactly), the routine every error a run's stack stands under takes (E1802's, and
        // E1801's once a host call, `emit` or a coroutine can be met, X11): one a frame with a source past the
        // expression's own, from the innermost out; past sixteen, the eight innermost and the eight outermost, and
        // the count left out. Its message, a trap's own, kept with them.
        static void _trap_labels(const vm::context_t *machine, const bytecode::program_t *block, semantic::run_report_t *report)
        {
            report->label_count = 0;
            report->labels_left_out = 0;
            uint32_t sourced = 0;
            for (uint32_t frame = 1; frame < machine->frame_count; frame++)
            {
                sourced += bytecode::function(block, machine->frames[frame].function).no_source ? 0 : 1;
            }
            constexpr uint32_t HALF = semantic::RUN_LABELS_MOST / 2;
            uint32_t at = 0; // the place among the labelled frames, innermost 0
            for (uint32_t frame = machine->frame_count; frame-- > 1;)
            {
                if (bytecode::function(block, machine->frames[frame].function).no_source)
                {
                    continue;
                }
                if (sourced <= semantic::RUN_LABELS_MOST || at < HALF || at >= sourced - HALF)
                {
                    report->labels[report->label_count++] = _frame_label(machine, block, frame);
                }
                at++;
            }
            report->labels_left_out = sourced - report->label_count;
            report->message = machine->has_message ? core::string_view_t{.data = machine->message, .length = machine->message_length} : core::string_view_t{};
        }

        // The run of a generated program's made function in the state's context, its end, and its value or report.
        static semantic::run_end_t _execute(state_t *state, const bytecode::verified_program_t *verified, uint32_t index, uint64_t memory, semantic::run_values_t *values, semantic::run_report_t *report)
        {
            if (!state->machine_made)
            {
                if (!vm::compile_time::create({.allocator = &state->recording._view, .recursion_limit = _DEPTH, .step_budget = state->steps, .register_capacity = _REGISTERS, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = _CHUNK, .first_chunk = true}, &state->machine))
                {
                    return semantic::run_end_t::refused;
                }
                state->machine_made = true;
                // Its count (R6): the first state counts nothing, so 18's 2^24 is what the program's own makes are held
                // to; `kept` is what a run grows past it, given back after each run (AQ476).
                state->counter = {.base = 0, .used = 0, .kept = 0, .limit = _MEMORY, .past = false, .owed = 0, .inner = nullptr, .counting = {}};
                state->machine.counter = &state->counter;
            }
            vm::compile_time::set_limits(&state->machine, _DEPTH, state->steps);
            // The compile's constants so far are alive while it runs (U1); the run holds nothing yet, nor has it grown
            // the context (AQ476).
            PYCO_SCRIPT_ASSERT(state->counter.used == 0 && state->counter.kept == 0, "a run starts holding nothing (R6)");
            state->counter.base = memory;
            state->counter.past = false;
            bytecode::function_t made = bytecode::function(bytecode::program(verified), index);
            // A struct result's area, the one slot not in the frame's memory: the made function takes no parameter.
            _area_t area = {.record = 0, .bytes = nullptr, .size = 0};
            for (uint32_t slot = 0; slot < made.slots.count; slot++)
            {
                if (made.slots.data[slot].kind == bytecode::slot_kind_t::result)
                {
                    area.record = made.slots.data[slot].record;
                    area.size = bytecode::record_layout(verified, area.record).size;
                }
                PYCO_SCRIPT_ASSERT(made.slots.data[slot].kind != bytecode::slot_kind_t::parameter && made.slots.data[slot].kind != bytecode::slot_kind_t::captures, "a made function takes nothing");
            }
            uint64_t argument = 0;
            if (area.size > 0)
            {
                area.bytes = static_cast<uint8_t *>(core::allocate(state->allocator, area.size, 8));
                if (area.bytes == nullptr)
                {
                    return semantic::run_end_t::refused;
                }
                memset(area.bytes, 0, area.size);
                argument = reinterpret_cast<uint64_t>(area.bytes);
            }
            uint64_t results[bytecode::RESULTS_MAXIMUM] = {};
            state->recording.refused = false;
            vm::ran_t ran = vm::compile_time::run(&state->machine, verified, index, {.data = &argument, .count = area.bytes != nullptr ? 1u : 0u}, results, &state->recording._view);
            state->steps_run = vm::compile_time::saturated_sum(state->steps_run, state->machine.steps);
            semantic::run_end_t end = semantic::run_end_t::ran;
            if (ran == vm::ran_t::trapped)
            {
                bytecode::trap_t trap = state->machine.trap;
                report->trap = static_cast<uint32_t>(trap);
                // E1802 stands at the call the constant's expression made toward the trap (18, R8), or at the trap
                // when it is the expression's own; each call of the stack is 04-2's label.
                report->at = vm::compile_time::trap_place(&state->machine).range;
                source::range_t call = {};
                if (state->machine.frame_count > 1 && bytecode::debug_range(bytecode::program(verified), state->machine.frames[0].function, vm::compile_time::call_offset(&state->machine, 1), &call))
                {
                    report->at = call;
                }
                // A limit of 18's (R5): the steps, the depth, or the memory its count refused; an allocation the
                // compile's allocator refused ends the compile `refused`, never a trap the source made; any other
                // `out_of_memory`, a string's or an array's own bound, is the source's trap (E1802).
                if (trap == bytecode::trap_t::budget_exhausted || trap == bytecode::trap_t::stack_overflow)
                {
                    report->limit = trap == bytecode::trap_t::budget_exhausted ? semantic::run_limit_t::steps : semantic::run_limit_t::depth;
                    end = semantic::run_end_t::limited;
                }
                else if (trap == bytecode::trap_t::out_of_memory && state->counter.past)
                {
                    report->limit = semantic::run_limit_t::memory;
                    end = semantic::run_end_t::limited;
                }
                else if (state->recording.refused) // the copy of a trap's message too, whatever the trap (R28, AQ588)
                {
                    end = semantic::run_end_t::refused;
                }
                else
                {
                    end = semantic::run_end_t::trapped;
                    _trap_labels(&state->machine, bytecode::program(verified), report); // read before `shrink` drops the frames
                }
            }
            else
            {
                uint64_t charged = 0;
                end = _walk_out(verified, made, results, area.record, area.bytes, &state->counter, &charged, values, report);
                report->memory = memory + charged; // its own storage given back below, its value's copy held
            }
            if (area.bytes != nullptr)
            {
                vm::compile_time::release_area(&state->machine, area.record, area.bytes);
                core::free(state->allocator, area.bytes, area.size, 8);
            }
            PYCO_SCRIPT_ASSERT(state->counter.used == 0, "a run gives back all it held, returned or trapped (R6)");
            // Every run starts alike (AQ476): the stacks and the frames' memory a run grew given back, and the count
            // of them with them.
            if (!vm::compile_time::shrink(&state->machine) && end != semantic::run_end_t::faulted)
            {
                end = semantic::run_end_t::refused;
            }
            PYCO_SCRIPT_ASSERT(state->counter.kept == 0 || end == semantic::run_end_t::refused, "a run's growth of the context given back (AQ476)");
            return end;
        }

        // The compile-time program grown by a run's request (R3 (b), R19): what its closure adds declared, each new
        // function built and IR-verified once, the constant's made function among them, and every new function
        // generated into the open generation, which then makes the whole program, verified, into `verified`. Its end,
        // `ran` when the program is whole. Anything else spends the state.
        static semantic::run_end_t _grown(state_t *state, const semantic::model_t *model, const semantic::run_request_t &request, const bytecode::verified_program_t **verified, uint32_t *index, core::string_builder_t *fault)
        {
            const allocator_t *allocator = state->allocator;
            ir::program_t *ir = &state->ir;
            if (!state->program_made)
            {
                *ir = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1};
                state->program_made = true;
                if (!ir::begin_growth(model, state->program, ir, {.map_seed = state->map_seed}))
                {
                    return semantic::run_end_t::refused;
                }
                codegen::generated_t opened =
                    codegen::open_generation(allocator, ir, state->registry, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = state->map_seed, .unoptimized = {}}, state->options, &state->generation);
                if (opened != codegen::generated_t::generated)
                {
                    return semantic::run_end_t::refused;
                }
            }
            // A limit met beneath the run, a builder's or codegen's, is the program's own build's, reported into the
            // check's list where that build reports it, now (R18's one reporter); the compile then fails, and that
            // build never runs.
            diagnostics::list_t *beneath = request.diagnostics;
            uint32_t reported = diagnostics::count(beneath);
            ir::grown_t before = ir::counts(ir);
            const ir::growth_t growth = {.functions = request.functions, .records = request.records, .types = request.types, .conversions = request.conversions, .built_ins = request.built_ins};
            if (!ir::grow(model, state->program, state->registry, ir, growth) || !ir::declare_constant(model, state->program, ir, request.constant, request.signature, index))
            {
                return semantic::run_end_t::refused;
            }
            for (uint32_t function = before.functions; function < ir->functions.count; function++)
            {
                ir::built_t built = ir::build_function(model, state->program, state->registry, beneath, ir, function);
                if (built != ir::built_t::built)
                {
                    return built == ir::built_t::refused ? semantic::run_end_t::refused : semantic::run_end_t::faulted;
                }
            }
            if (diagnostics::count(beneath) > reported)
            {
                return semantic::run_end_t::erroneous; // E9908, at the function or the constant past it
            }
            ir::verified_t held = ir::verify_grown(ir, before, fault);
            for (uint32_t function = before.functions; held == ir::verified_t::held && function < ir->functions.count; function++)
            {
                held = ir::verify(ir, function, fault);
            }
            if (held != ir::verified_t::held)
            {
                return held == ir::verified_t::refused ? semantic::run_end_t::refused : semantic::run_end_t::faulted;
            }
            // The made function is the program's entry, so a limit of the program's whole is at the constant.
            ir->entry = static_cast<int32_t>(*index);
            codegen::generated_t generated = codegen::generate_grown(state->generation, beneath, verified, fault);
            return generated == codegen::generated_t::generated ? semantic::run_end_t::ran
                   : generated == codegen::generated_t::refused ? semantic::run_end_t::refused
                   : generated == codegen::generated_t::limited ? semantic::run_end_t::erroneous
                                                                : semantic::run_end_t::faulted;
        }

        static semantic::run_end_t _run(void *user_data, const semantic::model_t *model, const semantic::run_request_t &request, semantic::run_values_t *values, semantic::run_report_t *report)
        {
            state_t *state = static_cast<state_t *>(user_data);
            if (state->spent)
            {
                return semantic::run_end_t::erroneous; // the compile has its error already
            }
            const bytecode::verified_program_t *verified = nullptr;
            uint32_t index = 0;
            semantic::run_end_t end = _grown(state, model, request, &verified, &index, &state->fault);
            state->spent = end != semantic::run_end_t::ran;
            if (end == semantic::run_end_t::ran)
            {
                // The run computes in Pyco Script's float environment whatever the driver's (03, R13).
                core::float_environment_t entered = core::enter_float_environment();
                end = _execute(state, verified, index, request.memory, values, report);
                core::leave_float_environment(entered);
            }
            return end;
        }

        state_t state(const allocator_t *allocator, const semantic::program_t *program, const source::registry_t *registry, uint64_t map_seed, const codegen::grown_options_t &options, uint64_t steps)
        {
            return {.allocator = allocator,
                    .program = program,
                    .registry = registry,
                    .steps = steps == 0 ? _STEPS : steps,
                    .map_seed = map_seed,
                    .options = options,
                    .ir = {},
                    .generation = nullptr,
                    .program_made = false,
                    .spent = false,
                    .recording = {.parent = allocator, .refused = false, ._view = {}},
                    .counter = {},
                    .machine = {},
                    .machine_made = false,
                    .fault = {.bytes = {.allocator = allocator}},
                    .steps_run = 0};
        }

        semantic::runner_t runner(state_t *state)
        {
            state->recording._view = {.allocate = _allocate, .reallocate = _reallocate, .free = _free, .user_data = &state->recording};
            return {.user_data = state, .run = _run};
        }

        void growths(const state_t *state, uint32_t *laid_out, uint32_t *extended)
        {
            *laid_out = 0;
            *extended = 0;
            if (state->generation != nullptr)
            {
                codegen::growths(state->generation, laid_out, extended);
            }
        }

        void destroy(state_t *state)
        {
            if (state->machine_made)
            {
                vm::compile_time::destroy(&state->machine);
                state->machine_made = false;
            }
            codegen::close_generation(state->generation);
            state->generation = nullptr;
            if (state->program_made)
            {
                ir::destroy(&state->ir);
                state->program_made = false;
            }
            core::destroy(&state->fault.bytes);
        }
    } // namespace compile_time
} // namespace pyco_script
