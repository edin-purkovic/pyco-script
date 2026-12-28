// differential/host_bridge.cpp - an oracle's call of a host's function, made as the VM makes it (host_bridge.h).

#include "host_bridge.h"

#include "differential.h"

#include <string.h>

namespace pyco_script
{
    namespace differential
    {
        // A value of `form` from its leaves into the bytes at `to`, its strings, arrays and maps the bridge's context's
        // to give back once the call has ended. As deep as its type nests. False when refused.
        static bool _raw(host_bridge_t *bridge, uint32_t form, uint8_t *to, host_caller::reading_t *from)
        {
            vm::context_t *machine = &bridge->machine;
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
                kept = kept && vm::make_array(machine, form, bytes.data, count, stride, &word);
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
                    kept = kept && vm::insert_entry(machine, form, bytes[0].data, bytes[1].data, &word);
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
            case bytecode::text_kind_t::span:
                break; // an argument's alone, below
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

        static bool _call(void *state, uint32_t function, source::range_t range, uint32_t index, host_caller::value_t *values, bytecode::trap_t *trap)
        {
            host_bridge_t *bridge = static_cast<host_bridge_t *>(state);
            vm::context_t *machine = &bridge->machine;
            const bytecode::verified_program_t *verified = bridge->program;
            const bytecode::program_t *program = bytecode::program(verified);
            const bytecode::host_callee_t &callee = bytecode::host_callee(verified, index);
            const uint32_t *row = _row_of(program, function, range, index);
            uint32_t count = callee.parameter_count + callee.declared_count;
            PYCO_SCRIPT_ASSERT(row != nullptr && count <= host_caller::VALUES_MAXIMUM, "a call of the program's");
            uint32_t window = row[0] >> 8 & 0xFF;
            uint32_t made = machine->made_count;
            area_t areas[host_caller::VALUES_MAXIMUM] = {};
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
                        kept = _raw(bridge, form, raw.data, &from) && vm::store_value(machine, form, area.bytes + which * area.stride, raw.data);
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
                machine->running = true;
                *trap = vm::call_host(machine, row);
                machine->running = false;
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

        bool make_bridge(const allocator_t *allocator, const bytecode::verified_program_t *program, host_bridge_t *bridge)
        {
            *bridge = {.machine = {}, .caller = {.state = bridge, .call = _call}, .allocator = allocator, .program = program, .caseless = *program, .calls = 0, .host_trap = 0, .breach = vm::breach_t::none, .breach_value = 0};
            bytecode::program_t *copied = &bridge->caseless._program;
            copied->block = static_cast<uint8_t *>(core::allocate(allocator, copied->size, bytecode::PLACE_ALIGNMENT));
            if (copied->block == nullptr ||
                !vm::create({.allocator = allocator, .recursion_limit = 1, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = false}, &bridge->machine))
            {
                core::free(allocator, copied->block, copied->size, bytecode::PLACE_ALIGNMENT);
                return false;
            }
            memcpy(copied->block, bytecode::program(program)->block, copied->size);
            for (uint32_t index = 0; index < bytecode::text_form_count(copied); index++)
            {
                bytecode::text_form_t *row = const_cast<bytecode::text_form_t *>(&bytecode::text_form(copied, index));
                row->kind = row->kind == bytecode::text_kind_t::enumeration ? bytecode::text_kind_t::scalar : row->kind;
            }
            bridge->machine.program = program;
            bridge->machine.run_allocator = allocator;
            return true;
        }

        void destroy(host_bridge_t *bridge)
        {
            vm::destroy(&bridge->machine);
            core::free(bridge->allocator, bridge->caseless._program.block, bridge->caseless._program.size, bytecode::PLACE_ALIGNMENT);
        }

        compared_t hosted_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, given_host_t give, void *user,
                                core::string_builder_t *difference, bytecode::trap_t *trap, uint32_t *host_trap, vm::breach_t *breach, core::view_t<const ir::function_t> plain)
        {
            bytecode::verified_program_t program = {};
            compared_t compared = generates_alike(allocator, ir, registry, &program, difference, plain);
            if (compared != compared_t::alike)
            {
                return compared;
            }
            give(&program, user);
            host_bridge_t bridges[2] = {};
            interpreter::outcome_t expected = {.allocator = allocator};
            evaluator::outcome_t outcome = {.allocator = allocator};
            core::array_t<uint64_t> arguments = {.allocator = allocator};
            bool bridged[2] = {make_bridge(allocator, &program, &bridges[0]), make_bridge(allocator, &program, &bridges[1])};
            bool ready = bridged[0] && bridged[1] && entry_arguments(bytecode::program(&program), entry, &arguments);
            if (ready)
            {
                interpreter::limits_t interpreting = limits;
                interpreting.host = &bridges[0].caller;
                ready = interpreter::run(ir, entry, {.data = nullptr, .count = 0}, interpreting, &expected) == interpreter::ran_t::ran;
            }
            if (ready)
            {
                const evaluator::limits_t evaluating = {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .unpaid = nullptr, .unpaid_limit = 0, .host = &bridges[1].caller};
                evaluator::ran_t ran = evaluator::run(bytecode::program(&program), entry, {.data = arguments.data, .count = arguments.count}, evaluating, &outcome, evaluator::mode_t::trusting);
                if (ran == evaluator::ran_t::gap)
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the evaluator found a gap of the verifier's: ")) && core::append(difference, evaluator::assumption_name(outcome.broken)));
                    compared = compared_t::different;
                }
                else if (ran != evaluator::ran_t::ran)
                {
                    ready = false;
                }
                else if (!same(&expected, &outcome, difference))
                {
                    compared = compared_t::different;
                }
                else if (bridges[0].calls != bridges[1].calls || (outcome.trap == bytecode::trap_t::host_trap && bridges[0].host_trap != bridges[1].host_trap) ||
                         (outcome.trap == bytecode::trap_t::host_breach && (bridges[0].breach != bridges[1].breach || bridges[0].breach_value != bridges[1].breach_value)))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the host was called otherwise from the IR than from the bytecode")));
                    compared = compared_t::different;
                }
                else
                {
                    compared = vm_alike(allocator, &program, entry, {.data = arguments.data, .count = arguments.count}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, 0, difference);
                }
                *trap = outcome.trap;
                *host_trap = bridges[1].host_trap;
                *breach = bridges[1].breach;
            }
            core::destroy(&arguments);
            evaluator::destroy(&outcome);
            interpreter::destroy(&expected);
            for (uint32_t side = 0; side < 2; side++)
            {
                if (bridged[side])
                {
                    destroy(&bridges[side]);
                }
            }
            bytecode::destroy(&program);
            return ready ? compared : compared_t::refused;
        }
    } // namespace differential
} // namespace pyco_script
