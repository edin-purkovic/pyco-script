// differential/host_bridge.cpp - an oracle's call of a host's function, made as the VM makes it (host_bridge.h).

#include "host_bridge.h"

#include "differential.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace differential
    {
        // A value of `form` from its leaves into the bytes at `to`, its strings, arrays and maps the bridge's context's
        // to give back once the call has ended. As deep as its type nests. False when refused.
        static bool _raw(host_bridge_t *bridge, uint32_t form, uint8_t *to, host_caller::reading_t *from)
        {
            vm::context_t *machine = &bridge->context.machine;
            const bytecode::verified_program_t *verified = machine->program;
            const bytecode::program_t *program = bytecode::program(verified);
            const bytecode::text_form_t &row = bytecode::text_form(program, form);
            bool kept = true;
            switch (row.kind)
            {
            case bytecode::text_kind_t::scalar:
            case bytecode::text_kind_t::enumeration:
            case bytecode::text_kind_t::handle:
            {
                uint64_t bits = host_caller::next(from);
                memcpy(to, &bits, bytecode::scalar_layout(static_cast<bytecode::type_t>(row.operand)).size);
                return true;
            }
            case bytecode::text_kind_t::distinct:
                return _raw(bridge, row.operand, to, from);
            case bytecode::text_kind_t::string:
            {
                core::string_view_t text = host_caller::text_at(*from, host_caller::next(from));
                uint64_t word = 0;
                kept = vm::make_string(machine, text.data, text.length, &word);
                memcpy(to, &word, sizeof(word));
                return kept;
            }
            case bytecode::text_kind_t::array:
            {
                uint32_t count = 0;
                host_caller::reading_t elements = host_caller::elements_at(*from, host_caller::next(from), &count);
                uint32_t element = bytecode::text_child(program, row.first_child).form;
                uint32_t type = bytecode::form_type(program, element);
                uint64_t stride = type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(verified, type - bytecode::RECORD_BASE).size;
                core::array_t<uint8_t> bytes = {.allocator = bridge->allocator};
                kept = core::resize(&bytes, static_cast<uint32_t>(count * stride));
                if (kept && bytes.count > 0)
                {
                    memset(bytes.data, 0, bytes.count);
                }
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    kept = _raw(bridge, element, bytes.data + index * stride, &elements);
                }
                uint64_t word = 0;
                kept = kept && vm::make_array(machine, machine->program, form, bytes.data, count, stride, &word);
                memcpy(to, &word, sizeof(word));
                core::destroy(&bytes);
                return kept;
            }
            case bytecode::text_kind_t::map:
            {
                uint32_t count = 0;
                host_caller::reading_t entries = host_caller::elements_at(*from, host_caller::next(from), &count);
                uint32_t parts[2] = {bytecode::text_child(program, row.first_child).form, bytecode::text_child(program, row.first_child + 1).form};
                core::array_t<uint8_t> bytes[2] = {{.allocator = bridge->allocator}, {.allocator = bridge->allocator}};
                for (uint32_t part = 0; part < 2; part++)
                {
                    uint32_t type = bytecode::form_type(program, parts[part]);
                    kept = kept && core::resize(&bytes[part], type < bytecode::TYPE_COUNT ? 8u : static_cast<uint32_t>(bytecode::record_layout(verified, type - bytecode::RECORD_BASE).size));
                }
                uint64_t word = 0;
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    for (uint32_t part = 0; part < 2 && kept; part++)
                    {
                        memset(bytes[part].data, 0, bytes[part].count);
                        kept = _raw(bridge, parts[part], bytes[part].data, &entries);
                    }
                    kept = kept && vm::insert_entry(machine, machine->program, form, bytes[0].data, bytes[1].data, &word);
                }
                memcpy(to, &word, sizeof(word));
                core::destroy(&bytes[0]);
                core::destroy(&bytes[1]);
                return kept;
            }
            case bytecode::text_kind_t::optional:
                kept = _raw(bridge, bytecode::text_child(program, row.first_child).form, to, from);
                to[bytecode::presence_offset(verified, row.operand)] = static_cast<uint8_t>(host_caller::next(from));
                return kept;
            case bytecode::text_kind_t::cases:
            case bytecode::text_kind_t::result:
            {
                uint32_t tag = static_cast<uint32_t>(host_caller::next(from));
                memcpy(to, &tag, sizeof(tag));
                for (uint32_t index = 0; index < row.child_count && kept; index++)
                {
                    // Every case's leaves stand there, all but its own zero, whose bytes are the union's.
                    core::array_t<uint8_t> other = {.allocator = bridge->allocator};
                    uint32_t payload = bytecode::text_child(program, row.first_child + index).form;
                    kept = index == tag || core::resize(&other, static_cast<uint32_t>(bytecode::record_layout(verified, bytecode::text_form(program, payload).operand).size + 1));
                    kept = kept && _raw(bridge, payload, index == tag ? to + bytecode::field_offset(verified, row.operand, index) : other.data, from);
                    core::destroy(&other);
                }
                return kept;
            }
            case bytecode::text_kind_t::structure:
            case bytecode::text_kind_t::payload:
            case bytecode::text_kind_t::vector:
                for (uint32_t index = 0; index < row.child_count && kept; index++)
                {
                    kept = _raw(bridge, bytecode::text_child(program, row.first_child + index).form, to + bytecode::field_offset(verified, row.operand, index), from);
                }
                return kept;
            case bytecode::text_kind_t::fixed:
            {
                const bytecode::fixed_shape_t shape = bytecode::fixed_shape(verified, row.operand);
                for (uint32_t index = 0; index < shape.length && kept; index++)
                {
                    kept = _raw(bridge, bytecode::text_child(program, row.first_child).form, to + uint64_t{index} * shape.stride, from);
                }
                return kept;
            }
            case bytecode::text_kind_t::span:      // an argument's alone, below
            case bytecode::text_kind_t::interface: // no host's function's
            case bytecode::text_kind_t::function:  // an argument's alone, below
                break;
            }
            return false;
        }

        // The same by a type word, for what a function captured, whose struct has no form. An array and a map are read
        // by the form of their type, which a program has when it shows such a value as text or passes one to its host.
        static bool _raw_of(host_bridge_t *bridge, uint32_t type, uint8_t *to, host_caller::reading_t *from)
        {
            const bytecode::verified_program_t *verified = bridge->program;
            const bytecode::program_t *program = bytecode::program(verified);
            if (type < bytecode::TYPE_COUNT)
            {
                const uint64_t bits = host_caller::next(from);
                memcpy(to, &bits, bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                return true;
            }
            const uint32_t record = type - bytecode::RECORD_BASE;
            const bytecode::record_t row = bytecode::record(program, record);
            bool kept = true;
            switch (row.kind)
            {
            case bytecode::record_kind_t::structure:
            case bytecode::record_kind_t::vector:
            case bytecode::record_kind_t::quaternion:
            case bytecode::record_kind_t::matrix:
                for (uint32_t field = 0; field < row.fields.count && kept; field++)
                {
                    kept = _raw_of(bridge, row.fields.data[field], to + bytecode::field_offset(verified, record, field), from);
                }
                return kept;
            case bytecode::record_kind_t::fixed:
            {
                const bytecode::fixed_shape_t shape = bytecode::fixed_shape(verified, record);
                for (uint32_t index = 0; index < shape.length && kept; index++)
                {
                    kept = _raw_of(bridge, row.fields.data[0], to + uint64_t{index} * shape.stride, from);
                }
                return kept;
            }
            case bytecode::record_kind_t::string:
            {
                const core::string_view_t text = host_caller::text_at(*from, host_caller::next(from));
                uint64_t word = 0;
                kept = vm::make_string(&bridge->context.machine, text.data, text.length, &word);
                memcpy(to, &word, sizeof(word));
                return kept;
            }
            case bytecode::record_kind_t::optional:
            case bytecode::record_kind_t::enumeration:
            case bytecode::record_kind_t::array:
            case bytecode::record_kind_t::map:
                for (uint32_t form = 0; form < bytecode::text_form_count(program); form++)
                {
                    if (bytecode::text_form(program, form).kind != bytecode::text_kind_t::distinct && bytecode::form_type(program, form) == type)
                    {
                        return _raw(bridge, form, to, from);
                    }
                }
                printf("a function's capture has a type that the program shows no value of as text, so the bridge can't make it\n");
                return false;
            case bytecode::record_kind_t::span:
            case bytecode::record_kind_t::function:
            case bytecode::record_kind_t::interface: // a generated program captures none
                break;
            }
            return false;
        }

        // The leaves of `count` values of `type`, side by side at `at`.
        static bool _leaves(const bytecode::verified_program_t *program, uint32_t type, const uint8_t *at, uint32_t count, uint64_t stride, core::array_t<uint64_t> *out, host_caller::value_t *value)
        {
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                const uint8_t *from = at + index * stride;
                if (type >= bytecode::TYPE_COUNT)
                {
                    kept = record_leaves(program, type - bytecode::RECORD_BASE, from, out, &value->text, &value->elements);
                    continue;
                }
                uint32_t size = static_cast<uint32_t>(bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                uint64_t bits = 0;
                memcpy(&bits, from, size);
                bits = bytecode::is_signed(static_cast<bytecode::type_t>(type)) ? static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - 8 * size)) >> (64 - 8 * size)) : bits;
                kept = core::push(out, bits);
            }
            return kept;
        }

        // The row that calls the host's function at `index` in the program's function, at `range` when it has debug
        // info: so the call's place is the script's, as the VM's is.
        static const uint32_t *_row_of(const bytecode::program_t *program, uint32_t function, source::range_t range, uint32_t index)
        {
            const bytecode::function_t shown = bytecode::function(program, function);
            const uint32_t *first = nullptr;
            bytecode::instruction_t instruction = {};
            uint32_t words = 0;
            for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &instruction, &words); at += words)
            {
                if (instruction.opcode != bytecode::opcode_t::host_call || instruction.word != index)
                {
                    continue;
                }
                source::range_t named = {};
                first = first == nullptr ? shown.code.data + at : first;
                if (bytecode::debug_range(program, function, at, &named) && named.start._value == range.start._value && named.end._value == range.end._value)
                {
                    return shown.code.data + at;
                }
            }
            return first;
        }

        namespace
        {
            // A record's place for one value of the call: its bytes, or a span's slot and what it views.
            struct area_t
            {
                uint8_t *bytes;
                size_t size;
                uint32_t type;
                uint32_t count;
                uint64_t stride;
                bytecode::span_slot_t span;
            };
        } // namespace

        // A function's slot as the VM has one, from its function's index and its captures' leaves, those in `area`,
        // with a count of its own for all they hold.
        static bool _given(host_bridge_t *bridge, const host_caller::value_t &value, area_t *area, bytecode::function_slot_t *slot)
        {
            const bytecode::verified_program_t *verified = bridge->program;
            host_caller::reading_t from = host_caller::reading(&value);
            const uint32_t named = static_cast<uint32_t>(host_caller::next(&from));
            const bytecode::function_t function = bytecode::function(bytecode::program(verified), named);
            uint32_t captures = bytecode::NO_RECORD;
            for (uint32_t at = 0; at < function.slots.count; at++)
            {
                captures = function.slots.data[at].kind == bytecode::slot_kind_t::captures ? function.slots.data[at].record : captures;
            }
            *slot = {.function = named, .captures = nullptr};
            if (captures == bytecode::NO_RECORD)
            {
                return true;
            }
            area->type = bytecode::RECORD_BASE + captures;
            area->stride = bytecode::record_layout(verified, captures).size;
            area->count = 1;
            area->size = static_cast<size_t>(area->stride);
            area->bytes = static_cast<uint8_t *>(core::allocate(bridge->allocator, area->size + 1, bytecode::PLACE_ALIGNMENT));
            if (area->bytes == nullptr)
            {
                return false;
            }
            memset(area->bytes, 0, area->size + 1);
            core::array_t<uint8_t> raw = {.allocator = bridge->allocator};
            bool kept = core::resize(&raw, static_cast<uint32_t>(area->size));
            if (kept)
            {
                memset(raw.data, 0, raw.count);
                kept = _raw_of(bridge, area->type, raw.data, &from);
            }
            if (kept)
            {
                memcpy(area->bytes, raw.data, area->size);
                vm::retain_value(verified, captures, area->bytes);
            }
            core::destroy(&raw);
            slot->captures = area->bytes;
            return kept;
        }

        static bool _call(void *state, uint32_t function, source::range_t range, uint32_t index, host_caller::value_t *values, host_caller::standing_t *standing, bytecode::trap_t *trap)
        {
            host_bridge_t *bridge = static_cast<host_bridge_t *>(state);
            vm::context_t *machine = &bridge->context.machine;
            const bytecode::verified_program_t *verified = bridge->program;
            const bytecode::program_t *program = bytecode::program(verified);
            const bytecode::host_callee_t &callee = bytecode::host_callee(verified, index);
            const uint32_t *row = _row_of(program, function, range, index);
            uint32_t count = callee.parameter_count + callee.declared_count;
            PYCO_SCRIPT_ASSERT(row != nullptr && count <= host_caller::VALUES_MAXIMUM, "a call of the program's");
            uint32_t window = row[0] >> 8 & 0xFF;
            uint32_t made = machine->made_count;
            area_t areas[host_caller::VALUES_MAXIMUM] = {};
            bytecode::function_slot_t functions[host_caller::VALUES_MAXIMUM] = {};
            bool kept = true;
            machine->program = &bridge->caseless;
            for (uint32_t at = 0; at < count && kept; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                area_t &area = areas[at];
                if (place.record == bytecode::NO_RECORD)
                {
                    if (!place.result)
                    {
                        machine->registers[window + place.at] = values[at].leaves.data[0];
                    }
                    continue;
                }
                if (bytecode::text_form(program, place.form).kind == bytecode::text_kind_t::function)
                {
                    kept = _given(bridge, values[at], &area, &functions[at]);
                    machine->registers[window + place.at] = reinterpret_cast<uintptr_t>(&functions[at]);
                    continue;
                }
                bool span = bytecode::record(program, place.record).kind == bytecode::record_kind_t::span;
                uint32_t form = span ? bytecode::text_child(program, bytecode::text_form(program, place.form).first_child).form : place.form;
                host_caller::reading_t from = host_caller::reading(&values[at]);
                area.type = bytecode::form_type(program, form);
                area.stride = area.type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(area.type)).size : bytecode::record_layout(verified, area.type - bytecode::RECORD_BASE).size;
                area.count = 1;
                from = span ? host_caller::elements_at(from, from.leaves[0], &area.count) : from;
                area.size = static_cast<size_t>(area.count * area.stride);
                area.bytes = static_cast<uint8_t *>(core::allocate(bridge->allocator, area.size + 1, bytecode::PLACE_ALIGNMENT));
                kept = area.bytes != nullptr;
                if (!kept)
                {
                    continue;
                }
                memset(area.bytes, 0, area.size + 1);
                for (uint32_t which = 0; which < area.count && kept && !place.result; which++)
                {
                    core::array_t<uint8_t> raw = {.allocator = bridge->allocator};
                    kept = core::resize(&raw, static_cast<uint32_t>(area.stride));
                    if (kept)
                    {
                        memset(raw.data, 0, raw.count);
                        kept = _raw(bridge, form, raw.data, &from) && vm::store_value(machine, form, area.bytes + which * area.stride, raw.data) == vm::stored_t::stored;
                    }
                    core::destroy(&raw);
                }
                area.span = {.address = area.bytes, .length = area.count, .size = static_cast<uint32_t>(area.stride)};
                machine->registers[window + place.at] = span ? reinterpret_cast<uintptr_t>(&area.span) : reinterpret_cast<uintptr_t>(area.bytes);
            }
            machine->program = verified;
            *trap = bytecode::trap_t::none;
            if (kept)
            {
                machine->frames[0] = {.function = function, .base = 0, .call = nullptr, .constants = nullptr, .memory = nullptr, .chunk = 0, .used = 0, .counted = 0};
                machine->frame_count = 1;
                vm::entry_t entry = {.outer = nullptr, .depth = 1, .first_frame = 0, .program = verified, .run_allocator = nullptr, .step_budget = 0, .steps = 0, .chunk = 0, .used = 0};
                machine->entry = &entry;
                // An entry inside this call stands one level past the oracle's, and counts on in its steps.
                machine->recursion_limit = standing->recursion_limit - standing->depth + 1;
                machine->step_budget = standing->step_budget;
                machine->steps = standing->steps;
                machine->deepest = 1;
                *trap = vm::call_host(machine, row);
                machine->entry = nullptr;
                standing->steps = machine->steps;
                standing->deepest = standing->depth + machine->deepest - 1 > standing->deepest ? standing->depth + machine->deepest - 1 : standing->deepest;
                bridge->calls++;
                bridge->host_trap = machine->host_trap;
                bridge->breach = machine->breach;
                bridge->breach_value = machine->breach_value;
            }
            for (uint32_t at = 0; at < count && kept && *trap == bytecode::trap_t::none; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (!place.writes)
                {
                    continue;
                }
                host_caller::clear(&values[at]);
                if (place.record == bytecode::NO_RECORD)
                {
                    kept = core::push(&values[at].leaves, machine->registers[window + (place.result ? place.at : place.back)]);
                    continue;
                }
                bool span = bytecode::record(program, place.record).kind == bytecode::record_kind_t::span;
                if (!span)
                {
                    kept = _leaves(verified, areas[at].type, areas[at].bytes, 1, areas[at].stride, &values[at].leaves, &values[at]);
                    continue;
                }
                core::array_t<uint64_t> gathered = {.allocator = bridge->allocator};
                kept = _leaves(verified, areas[at].type, areas[at].bytes, areas[at].count, areas[at].stride, &gathered, &values[at]) && core::push(&values[at].leaves, uint64_t{values[at].elements.count} << 32 | areas[at].count);
                for (uint32_t leaf = 0; leaf < gathered.count && kept; leaf++)
                {
                    kept = core::push(&values[at].elements, gathered.data[leaf]);
                }
                core::destroy(&gathered);
            }
            for (uint32_t at = 0; at < count; at++)
            {
                for (uint32_t which = 0; areas[at].bytes != nullptr && areas[at].type >= bytecode::TYPE_COUNT && which < areas[at].count; which++)
                {
                    vm::release_area(machine, areas[at].type - bytecode::RECORD_BASE, areas[at].bytes + which * areas[at].stride);
                }
                core::free(bridge->allocator, areas[at].bytes, areas[at].size + 1, bytecode::PLACE_ALIGNMENT);
            }
            vm::release_made(machine, made);
            return kept;
        }

        bool make_bridge(const allocator_t *allocator, const bytecode::verified_program_t *program, host_bridge_t *bridge, void *user_data)
        {
            *bridge = {.context = {.allocator = allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = allocator}}, .user_data = user_data}, .caller = {.state = bridge, .call = _call}, .allocator = allocator, .program = program, .caseless = *program, .calls = 0, .host_trap = 0, .breach = vm::breach_t::none, .breach_value = 0};
            bytecode::program_t *copied = &bridge->caseless._program;
            copied->block = static_cast<uint8_t *>(core::allocate(allocator, copied->size, bytecode::PLACE_ALIGNMENT));
            bridge->caseless._checked_forms = static_cast<bool *>(core::allocate(allocator, size_t{program->_checked_form_count} + 1, alignof(bool)));
            if (copied->block == nullptr || bridge->caseless._checked_forms == nullptr ||
                !vm::create({.allocator = allocator, .recursion_limit = 1, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = false}, &bridge->context.machine))
            {
                core::free(allocator, copied->block, copied->size, bytecode::PLACE_ALIGNMENT);
                core::free(allocator, bridge->caseless._checked_forms, size_t{program->_checked_form_count} + 1, alignof(bool));
                return false;
            }
            memcpy(copied->block, bytecode::program(program)->block, copied->size);
            memcpy(bridge->caseless._checked_forms, program->_checked_forms, program->_checked_form_count);
            for (uint32_t index = 0; index < bytecode::text_form_count(copied); index++)
            {
                bytecode::text_form_t *row = const_cast<bytecode::text_form_t *>(&bytecode::text_form(copied, index));
                bridge->caseless._checked_forms[index] = bridge->caseless._checked_forms[index] && row->kind != bytecode::text_kind_t::enumeration;
                row->kind = row->kind == bytecode::text_kind_t::enumeration ? bytecode::text_kind_t::scalar : row->kind;
            }
            bridge->context.machine.program = program;
            bridge->context.machine.run_allocator = allocator;
            return true;
        }

        void destroy(host_bridge_t *bridge)
        {
            vm::destroy(&bridge->context.machine);
            core::free(bridge->allocator, bridge->caseless._program.block, bridge->caseless._program.size, bytecode::PLACE_ALIGNMENT);
            core::free(bridge->allocator, bridge->caseless._checked_forms, size_t{bridge->caseless._checked_form_count} + 1, alignof(bool));
        }

        hosted_end_t end_of(const host_bridge_t *bridge)
        {
            return {.calls = bridge->calls, .host_trap = bridge->host_trap, .breach = bridge->breach, .breach_value = bridge->breach_value};
        }

        compared_t hosted_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, compared_host_t *hosted, core::string_builder_t *difference,
                                bytecode::trap_t *trap, core::view_t<const ir::function_t> plain)
        {
            bytecode::verified_program_t program = {};
            interpreter::outcome_t expected = {.allocator = allocator};
            interpreter::ran_t ran = interpreter::ran_t::refused;
            compared_t compared = interpret(allocator, ir, registry, entry, limits, hosted, &expected, &ran, difference, plain);
            compared = compared == compared_t::alike && ran != interpreter::ran_t::ran ? compared_t::refused : compared;
            if (compared == compared_t::alike)
            {
                *trap = static_cast<bytecode::trap_t>(expected.trap);
                compared = run_alike(allocator, ir, registry, entry, limits, &expected, &program, difference, nullptr, plain, hosted);
            }
            interpreter::destroy(&expected);
            bytecode::destroy(&program);
            return compared;
        }
    } // namespace differential
} // namespace pyco_script
