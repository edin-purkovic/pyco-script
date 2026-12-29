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
#include <pyco-script/src/vm/vm_charging.h>

#include <string.h>

namespace pyco_script
{
    namespace compile_time
    {
        // 18's limits of a constant expression's run (compile_time.h).
        constexpr uint64_t _STEPS = STEPS;
        constexpr uint32_t _DEPTH = DEPTH;
        // A value's nesting at most E9907's 256 levels, what a literal can write (R18).
        constexpr uint32_t _NESTING = 256;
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

        // A run of siblings the way back has still to read: the nodes from `node` on, `left` of them, at `level`, each
        // `stride` past the one before from `at`. An array's elements are all of `type`; a record's fields are read by
        // `record`, a map's entries, each a key then its value, by `map`. So its stack grows with the value's nesting,
        // never with its length (AQ664).
        struct _pending_t
        {
            uint32_t node;
            uint32_t left;
            uint32_t level;
            uint32_t type;                      // an element's
            uint32_t record;                    // the fields' record, or _NO_RECORD
            uint32_t field;                     // the next of them
            const bytecode::map_header_t *map;  // the entries' map, null for none
            const uint8_t *at;                  // the next element, the record's bytes, or the next entry
            uint64_t stride;
        };
        constexpr uint32_t _NO_RECORD = UINT32_MAX;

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

        // Charges a value's part to what stays alive once the run ends, in 18's terms: the compile's constants and this
        // value so far. The run's storage and what it grew of the context are given back as it ends, so neither is
        // beside it: the value is counted once, as what is kept of it (AQ481).
        static bool _kept_charged(const vm::counter_t *counter, uint64_t *charged, uint64_t units)
        {
            uint64_t held = counter->base + *charged;
            if (held > counter->limit || units > counter->limit - held)
            {
                return false;
            }
            *charged += units;
            return true;
        }

        // `count` nodes for a node's children, after every node written, each counted before any is made (KEPT_VALUE):
        // `limited` past the memory limit, `refused` when the allocator refused. The tree's room is for one long
        // list or many small parents (reserve_long, AQ477).
        static semantic::run_end_t _children(semantic::run_values_t *values, uint32_t parent, uint32_t count, const vm::counter_t *counter, uint64_t *charged, uint32_t *first)
        {
            *first = values->nodes.count;
            if (!_kept_charged(counter, charged, uint64_t{count} * vm::charging::KEPT_VALUE))
            {
                return semantic::run_end_t::limited;
            }
            uint64_t needed = uint64_t{values->nodes.count} + count;
            if (!core::reserve_long(&values->nodes, needed) || !core::resize(&values->nodes, static_cast<uint32_t>(needed)))
            {
                return semantic::run_end_t::refused;
            }
            values->nodes.data[parent].first = *first;
            values->nodes.data[parent].count = count;
            return semantic::run_end_t::ran;
        }

        // The next value of a run of siblings, its type to `type`: an element, a field at its offset, or a live entry's
        // key and then its value, the removed entries passed.
        static const uint8_t *_next_value(const bytecode::verified_program_t *verified, _pending_t *run, uint32_t *type)
        {
            const uint8_t *at = run->at;
            if (run->map != nullptr)
            {
                uint64_t stored = 0;
                memcpy(&stored, run->at, sizeof(stored));
                while (stored == bytecode::MAP_DEAD)
                {
                    run->at += run->stride;
                    memcpy(&stored, run->at, sizeof(stored));
                }
                bool key = run->field == 0;
                *type = key ? run->map->key : run->map->value;
                at = run->at + (key ? bytecode::MAP_KEY_OFFSET : run->map->value_offset);
                run->field = key ? 1 : 0;
                run->at += key ? 0 : run->stride;
            }
            else if (run->record != _NO_RECORD)
            {
                *type = bytecode::record(bytecode::program(verified), run->record).fields.data[run->field];
                at = run->at + bytecode::field_offset(verified, run->record, run->field);
                run->field++;
            }
            else
            {
                *type = run->type;
                run->at += run->stride;
            }
            return at;
        }

        // The way back (R4, R18): the result walked out of the context into the checker's tree, every kind a constant
        // can hold, by one loop over a stack of its own (K3), a run of siblings an entry, so a value that holds an
        // array of itself costs no native stack however deep its data and a long one no more than a short. Shared
        // storage comes back as its own copy, which is charged: every value inside it and every string's bytes count
        // against 18's memory limit before they are made, so a value small in the context and large unfolded ends
        // E9903 `memory`. A value nested past E9907's 256 levels, deeper than a literal can write, ends E9903
        // `nesting`, so every later walk of a constant's value is bounded. An interface value is a node that says so,
        // which the checker refuses (AQ531). A kind refused by its type first, a span and a function value, is a fault
        // of ours.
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
            const _pending_t root = {.node = 0, .left = 1, .level = 1, .type = bytecode::RECORD_BASE + record, .record = _NO_RECORD, .field = 0, .map = nullptr, .at = area, .stride = 0};
            if (!core::resize(&values->nodes, 1) || !core::push(&pending, root))
            {
                end = semantic::run_end_t::refused;
            }
            while (end == semantic::run_end_t::ran && pending.count > 0)
            {
                _pending_t *top = &pending.data[pending.count - 1];
                if (top->left == 0)
                {
                    pending.count--;
                    continue;
                }
                uint32_t node = top->node++;
                top->left--;
                uint32_t level = top->level;
                uint32_t type = 0;
                const uint8_t *at = _next_value(verified, top, &type);
                values->nodes.data[node] = {.kind = semantic::run_kind_t::scalar, .bits = 0, .first = 0, .count = 0};
                if (level > _NESTING)
                {
                    report->limit = semantic::run_limit_t::nesting;
                    end = semantic::run_end_t::limited;
                    break;
                }
                if (type < bytecode::TYPE_COUNT)
                {
                    values->nodes.data[node].bits = _scalar_bits(at, static_cast<bytecode::type_t>(type));
                    continue;
                }
                uint32_t held = type - bytecode::RECORD_BASE;
                bytecode::record_t row = bytecode::record(block, held);
                uint64_t word = 0;
                // The value's own children, a run of them read after it: none for a string and an interface value.
                _pending_t below = {.node = 0, .left = 0, .level = level + 1, .type = 0, .record = _NO_RECORD, .field = 0, .map = nullptr, .at = at, .stride = 0};
                switch (row.kind)
                {
                case bytecode::record_kind_t::string:
                {
                    // Its word the header's address, or 0 for "".
                    memcpy(&word, at, sizeof(word));
                    const bytecode::string_header_t *header = reinterpret_cast<const bytecode::string_header_t *>(static_cast<uintptr_t>(word));
                    uint32_t length = header == nullptr ? 0 : header->length;
                    uint32_t start = values->bytes.count;
                    if (!_kept_charged(counter, charged, vm::charging::kept_text(length)))
                    {
                        end = semantic::run_end_t::limited;
                    }
                    else if (!core::reserve_long(&values->bytes, uint64_t{start} + length) || !core::resize(&values->bytes, start + length))
                    {
                        end = semantic::run_end_t::refused;
                    }
                    else if (length > 0)
                    {
                        memcpy(values->bytes.data + start, header + 1, length);
                    }
                    values->nodes.data[node] = {.kind = semantic::run_kind_t::string, .bits = 0, .first = start, .count = length};
                    break;
                }
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                    // A struct's fields, a vector's or a `quat`'s components, a matrix's columns, in order.
                    values->nodes.data[node].kind = semantic::run_kind_t::record;
                    below.left = static_cast<uint32_t>(row.fields.count);
                    below.record = held;
                    break;
                case bytecode::record_kind_t::optional:
                    // Its payload's one field when present (20).
                    values->nodes.data[node].kind = semantic::run_kind_t::optional;
                    below.left = at[bytecode::presence_offset(verified, held)] != 0 ? 1 : 0;
                    below.record = row.fields.data[0] - bytecode::RECORD_BASE;
                    below.at = at + bytecode::field_offset(verified, held, 0);
                    break;
                case bytecode::record_kind_t::enumeration:
                {
                    // Its tag, its case's index, then that case's payload's fields (005/03 R9); a result's too, an enum
                    // of `ok` and `failed` (005/04 R6).
                    uint32_t tag = 0;
                    memcpy(&tag, at, sizeof(tag));
                    PYCO_SCRIPT_ASSERT(tag < row.fields.count, "an enum's tag names one of its cases");
                    values->nodes.data[node].kind = semantic::run_kind_t::variant;
                    values->nodes.data[node].bits = tag;
                    below.record = row.fields.data[tag] - bytecode::RECORD_BASE;
                    below.left = static_cast<uint32_t>(bytecode::record(block, below.record).fields.count);
                    below.at = at + bytecode::field_offset(verified, held, tag);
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
                        memcpy(&word, at, sizeof(word));
                    }
                    const bytecode::array_header_t *header = fixed ? nullptr : reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(word));
                    values->nodes.data[node].kind = semantic::run_kind_t::array;
                    below.type = fixed ? row.fields.data[0] : header == nullptr ? 0 : header->element;
                    below.left = fixed ? row.length : header == nullptr ? 0 : header->length;
                    below.at = fixed ? at : header == nullptr ? nullptr : header->elements;
                    below.stride = below.left > 0 ? _size_of(verified, below.type) : 0;
                    break;
                }
                case bytecode::record_kind_t::map:
                {
                    // Its live entries in its order, each its key then its value; 0 for the empty map.
                    memcpy(&word, at, sizeof(word));
                    const bytecode::map_header_t *map = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(word));
                    values->nodes.data[node].kind = semantic::run_kind_t::map;
                    below.map = map;
                    below.left = map == nullptr ? 0 : 2 * map->length;
                    below.at = map == nullptr ? nullptr : reinterpret_cast<const uint8_t *>(map + 1);
                    below.stride = map == nullptr ? 0 : map->entry_bytes;
                    break;
                }
                case bytecode::record_kind_t::interface:
                    // No constant holds one, and the checker reports it where it stands in the value (AQ531): the place
                    // alone goes back, never what it holds.
                    values->nodes.data[node].kind = semantic::run_kind_t::interface;
                    break;
                case bytecode::record_kind_t::span:
                case bytecode::record_kind_t::function:
                    // Every kind named, no default (AQ295): a kind added is a compile error here.
                    PYCO_SCRIPT_ASSERT(false, "a constant holds no span and no function value (each refused by its type)");
                    end = semantic::run_end_t::faulted;
                    break;
                }
                // An optional's presence and a case's tag, a value of the model beside what it holds.
                bool named = row.kind == bytecode::record_kind_t::optional || row.kind == bytecode::record_kind_t::enumeration;
                if (named && !_kept_charged(counter, charged, vm::charging::KEPT_VALUE))
                {
                    end = semantic::run_end_t::limited;
                }
                if (end == semantic::run_end_t::ran && below.left > 0)
                {
                    end = _children(values, node, below.left, counter, charged, &below.node);
                    if (end == semantic::run_end_t::ran && !core::push(&pending, below))
                    {
                        end = semantic::run_end_t::refused;
                    }
                    if (row.kind == bytecode::record_kind_t::map)
                    {
                        values->nodes.data[node].count = below.map->length; // its entries, not their two nodes each
                    }
                }
                if (end == semantic::run_end_t::limited)
                {
                    report->limit = semantic::run_limit_t::memory;
                }
            }
            core::destroy(&pending);
            return end;
        }

        // The label of the frame at `frame` of a trap's stack, which has a source (R8): at the operation that trapped
        // for the innermost, else at the call it made toward the next, naming the function with no source that call
        // reached when the next frame is one.
        static semantic::run_label_t _frame_label(const vm::context_t *machine, const bytecode::verified_program_t *verified, uint32_t frame)
        {
            const bytecode::program_t *block = bytecode::program(verified);
            bool innermost = frame + 1 == machine->frame_count;
            semantic::run_label_t label = {.range = {}, .function = bytecode::function(block, machine->frames[frame].function).name, .through = {}, .trapped = innermost};
            if (innermost)
            {
                label.range = machine->trap_range;
                return label;
            }
            PYCO_SCRIPT_UNUSED(bytecode::debug_range(block, machine->frames[frame].function, vm::charging::call_offset(machine, verified, frame + 1), &label.range));
            bytecode::function_t next = bytecode::function(block, machine->frames[frame + 1].function);
            label.through = next.no_source ? next.name : core::string_view_t{};
            return label;
        }

        // A trap's labels (R8, said exactly), the routine every error a run's stack stands under takes (E1802's, and
        // E1801's, a host's function's call and, once they can be met, `emit` and a coroutine, X11): one a frame with a
        // source past the expression's own, from the innermost out; past sixteen, the eight innermost and the eight
        // outermost, and the count left out. Its message, a trap's own, kept with them.
        static void _trap_labels(const vm::context_t *machine, const bytecode::verified_program_t *verified, semantic::run_report_t *report)
        {
            const bytecode::program_t *block = bytecode::program(verified);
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
                    report->labels[report->label_count++] = _frame_label(machine, verified, frame);
                }
                at++;
            }
            report->labels_left_out = sourced - report->label_count;
            report->message = machine->has_message ? core::string_view_t{.data = machine->message, .length = machine->message_length} : core::string_view_t{};
        }

        // The host's function the run stopped at, named (plans/007-boundary 02 B8).
        static void _name_host_function(const vm::context_t *machine, const bytecode::program_t *block, semantic::run_report_t *report)
        {
            const bytecode::function_t running = bytecode::function(block, machine->trap_function);
            bytecode::instruction_t instruction = {};
            uint32_t words = 0;
            bool decoded = bytecode::decode(running.code.data, running.code.count, machine->trap_offset, &instruction, &words);
            PYCO_SCRIPT_ASSERT(decoded && instruction.opcode == bytecode::opcode_t::host_call, "a run ends `no_host` at a host's function's call alone");
            if (decoded && instruction.word < bytecode::host_function_count(block))
            {
                const bytecode::host_function_t called = bytecode::host_function(block, instruction.word);
                bool typed = called.type_form < bytecode::text_form_count(block);
                const bytecode::text_form_t form = typed ? bytecode::text_form(block, called.type_form) : bytecode::text_form_t{};
                report->host_scope = typed ? bytecode::text_name(block, form.name_first, form.name_length) : called.module;
                report->host_name = called.name;
            }
        }

        // The run of a generated program's made function in the state's context, its end, and its value or report.
        static semantic::run_end_t _execute(state_t *state, const bytecode::verified_program_t *verified, uint32_t index, uint64_t memory, semantic::run_values_t *values, semantic::run_report_t *report)
        {
            if (!state->machine_made)
            {
                if (!vm::charging::create({.allocator = &state->recording._view, .recursion_limit = _DEPTH, .step_budget = 0, .register_capacity = _REGISTERS, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = _CHUNK, .first_chunk = true}, &state->machine))
                {
                    return semantic::run_end_t::refused;
                }
                state->machine_made = true;
                // Its count (R6): the first state counts nothing, so 18's memory limit is what the program's own makes
                // are held to; `kept` is what a run grows past it, given back after each run (AQ476).
                // Its limit in time is one on work (plans/007-boundary 06 B1); its steps, among them, have none.
                state->counter = vm::run_counter(vm::charging::MEMORY, state->steps, &state->far);
                state->machine.counter = &state->counter;
            }
            // The compile's constants so far are alive while it runs (U1); the run holds nothing yet, nor has it grown
            // the context (AQ476).
            PYCO_SCRIPT_ASSERT(state->counter.used == 0 && state->counter.kept == 0, "a run starts holding nothing (R6)");
            state->counter.base = memory;
            state->counter.past = false;
            state->counter.work = 0;
            state->counter.near_bytes = 0;
            if (state->far != nullptr)
            {
                state->far->fresh = true;
            }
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
                area.bytes = static_cast<uint8_t *>(core::allocate(state->allocator, area.size, bytecode::PLACE_ALIGNMENT));
                if (area.bytes == nullptr)
                {
                    return semantic::run_end_t::refused;
                }
                memset(area.bytes, 0, area.size);
                argument = reinterpret_cast<uint64_t>(area.bytes);
            }
            uint64_t results[bytecode::RESULTS_MAXIMUM] = {};
            state->recording.refused = false;
            vm::ran_t ran = vm::charging::run(&state->machine, verified, index, {.data = &argument, .count = area.bytes != nullptr ? 1u : 0u}, results, &state->recording._view);
            state->steps_run = bytecode::saturated_sum(state->steps_run, state->counter.work);
            semantic::run_end_t end = semantic::run_end_t::ran;
            if (ran == vm::ran_t::trapped)
            {
                bytecode::trap_t trap = state->machine.trap;
                report->trap = static_cast<uint32_t>(trap);
                // E1802 stands at the call the constant's expression made toward the trap (18, R8), or at the trap
                // when it is the expression's own; each call of the stack is 04-2's label.
                report->at = vm::charging::trap_place(&state->machine).range;
                source::range_t call = {};
                if (state->machine.frame_count > 1 && bytecode::debug_range(bytecode::program(verified), state->machine.frames[0].function, vm::charging::call_offset(&state->machine, verified, 1), &call))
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
                    end = trap == bytecode::trap_t::no_host ? semantic::run_end_t::called_host : semantic::run_end_t::trapped;
                    if (trap == bytecode::trap_t::no_host)
                    {
                        _name_host_function(&state->machine, bytecode::program(verified), report);
                    }
                    _trap_labels(&state->machine, verified, report); // read before `shrink` drops the frames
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
                vm::charging::release_area(&state->machine, area.record, area.bytes);
                core::free(state->allocator, area.bytes, area.size, bytecode::PLACE_ALIGNMENT);
            }
            PYCO_SCRIPT_ASSERT(state->counter.used == 0, "a run gives back all it held, returned or trapped (R6)");
            // Every run starts alike (AQ476): the stacks and the frames' memory a run grew given back, and the count
            // of them with them.
            if (!vm::charging::shrink(&state->machine) && end != semantic::run_end_t::faulted)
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
                    .far = nullptr,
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
                vm::charging::destroy(&state->machine);
                core::free(&state->recording._view, state->far, sizeof(vm::far_pages_t), alignof(vm::far_pages_t));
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
