// differential/drawn_host.cpp - a host that answers any call with something drawn (drawn_host.h).

#include "drawn_host.h"

#include "test/test.h"

#include <string.h>

namespace pyco_script
{
    namespace differential
    {
        namespace
        {
            struct drawing_t
            {
                vm::context_t *context;
                const drawn_host_t *host;
                test::random_t random;
            };
        } // namespace

        static bool _wrong(drawing_t *drawing)
        {
            return test::below(&drawing->random, 256) < drawing->host->wrong_values;
        }

        // A scalar's bits: small ones, and ones at its type's ends; an enum's, a case's; or, wrongly, a `bool`'s or an
        // enum's of any it has the width for, since a host's words widen each by its type (plans/008-speed 04 U8).
        static uint64_t _drawn_bits(drawing_t *drawing, uint32_t form)
        {
            const bytecode::program_t *program = bytecode::program(drawing->context->program);
            const bool wrong = _wrong(drawing);
            const bytecode::text_form_t *shown = &bytecode::text_form(program, form);
            while (shown->kind == bytecode::text_kind_t::distinct)
            {
                shown = &bytecode::text_form(program, shown->operand);
            }
            if (!wrong && shown->kind == bytecode::text_kind_t::enumeration && shown->child_count > 0)
            {
                const bytecode::text_child_t &named = bytecode::text_child(program, shown->first_child + test::below(&drawing->random, shown->child_count));
                return uint64_t{named.value_high} << 32 | named.value_low;
            }
            bytecode::type_t type = static_cast<bytecode::type_t>(shown->operand);
            uint32_t width = 8 * static_cast<uint32_t>(bytecode::scalar_layout(type).size);
            uint64_t bits = test::below(&drawing->random, 2) == 0 ? test::below(&drawing->random, 4) : test::next(&drawing->random);
            if (!wrong && type == bytecode::type_t::boolean)
            {
                return bits & 1;
            }
            return bytecode::is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - width)) >> (64 - width)) : bits << (64 - width) >> (64 - width);
        }

        static void _put_bits(uint8_t *to, bytecode::type_t type, uint64_t bits)
        {
            memcpy(to, &bits, bytecode::scalar_layout(type).size);
        }

        static uint64_t _stride(const bytecode::verified_program_t *verified, uint32_t type)
        {
            return type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(verified, type - bytecode::RECORD_BASE).size;
        }

        constexpr uint32_t _VALUE_BYTES = 512; // a value past it is left zero, which every type but an enum's holds

        // A value of `form` into the bytes at `to`, which are zero. As deep as its type nests.
        static void _drawn_value(drawing_t *drawing, uint32_t form, uint8_t *to)
        {
            const bytecode::verified_program_t *verified = drawing->context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            const bytecode::text_form_t &row = bytecode::text_form(program, form);
            switch (row.kind)
            {
            case bytecode::text_kind_t::scalar:
            case bytecode::text_kind_t::enumeration:
            case bytecode::text_kind_t::handle:
                _put_bits(to, static_cast<bytecode::type_t>(row.operand), _drawn_bits(drawing, form));
                return;
            case bytecode::text_kind_t::distinct:
                _drawn_value(drawing, row.operand, to);
                return;
            case bytecode::text_kind_t::string:
            {
                static const char TEXT[] = "one two h\xC3\xA9llo";
                static const uint32_t ENDS[] = {0, 3, 7, sizeof(TEXT) - 1, 10}; // the last inside a character: refused
                uint64_t word = 0;
                PYCO_SCRIPT_UNUSED(vm::make_string(drawing->context, TEXT, ENDS[test::below(&drawing->random, _wrong(drawing) ? 5 : 4)], &word));
                memcpy(to, &word, sizeof(word));
                return;
            }
            case bytecode::text_kind_t::array:
            case bytecode::text_kind_t::map:
            {
                bool map = row.kind == bytecode::text_kind_t::map;
                uint32_t parts[2] = {bytecode::text_child(program, row.first_child).form, map ? bytecode::text_child(program, row.first_child + 1).form : 0};
                uint64_t strides[2] = {_stride(verified, bytecode::form_type(program, parts[0])), map ? _stride(verified, bytecode::form_type(program, parts[1])) : 0};
                uint32_t count = test::below(&drawing->random, 4);
                uint64_t word = 0;
                alignas(16) uint8_t bytes[2][_VALUE_BYTES] = {};
                if (strides[0] * 3 > _VALUE_BYTES || strides[1] > _VALUE_BYTES)
                {
                    return;
                }
                for (uint32_t index = 0; index < count; index++)
                {
                    _drawn_value(drawing, parts[0], bytes[0] + (map ? 0 : index * strides[0]));
                    if (map)
                    {
                        _drawn_value(drawing, parts[1], bytes[1]);
                        PYCO_SCRIPT_UNUSED(vm::insert_entry(drawing->context, drawing->context->program, form, bytes[0], bytes[1], &word));
                        memset(bytes, 0, sizeof(bytes));
                    }
                }
                if (!map)
                {
                    PYCO_SCRIPT_UNUSED(vm::make_array(drawing->context, drawing->context->program, form, bytes[0], count, strides[0], &word));
                }
                memcpy(to, &word, sizeof(word));
                return;
            }
            case bytecode::text_kind_t::optional:
            {
                uint32_t present = _wrong(drawing) ? test::below(&drawing->random, 256) : test::below(&drawing->random, 2);
                _drawn_value(drawing, bytecode::text_child(program, row.first_child).form, to); // left where there is none, too
                to[bytecode::presence_offset(verified, row.operand)] = static_cast<uint8_t>(present);
                return;
            }
            case bytecode::text_kind_t::cases:
            case bytecode::text_kind_t::result:
            {
                uint32_t tag = _wrong(drawing) ? static_cast<uint32_t>(test::next(&drawing->random)) : test::below(&drawing->random, row.child_count);
                if (tag < row.child_count)
                {
                    _drawn_value(drawing, bytecode::text_child(program, row.first_child + tag).form, to + bytecode::field_offset(verified, row.operand, tag));
                }
                memcpy(to, &tag, sizeof(tag));
                return;
            }
            case bytecode::text_kind_t::structure:
            case bytecode::text_kind_t::payload:
            case bytecode::text_kind_t::vector:
                for (uint32_t index = 0; index < row.child_count; index++)
                {
                    _drawn_value(drawing, bytecode::text_child(program, row.first_child + index).form, to + bytecode::field_offset(verified, row.operand, index));
                }
                return;
            case bytecode::text_kind_t::fixed:
            {
                const bytecode::fixed_shape_t shape = bytecode::fixed_shape(verified, row.operand);
                for (uint32_t index = 0; index < shape.length; index++)
                {
                    _drawn_value(drawing, bytecode::text_child(program, row.first_child).form, to + uint64_t{index} * shape.stride);
                }
                return;
            }
            case bytecode::text_kind_t::span:
            case bytecode::text_kind_t::interface: // no host's function takes one
            case bytecode::text_kind_t::function:  // nor gives one
                return;
            }
        }

        // A value of `form` over the one lent at `at`: by the API's own write where it holds a count, else by its
        // bytes, as a host with a pointer writes.
        static void _write_over(drawing_t *drawing, uint32_t form, uint8_t *at)
        {
            const bytecode::verified_program_t *verified = drawing->context->program;
            uint32_t type = bytecode::form_type(bytecode::program(verified), form);
            uint64_t size = _stride(verified, type);
            alignas(16) uint8_t bytes[_VALUE_BYTES] = {};
            if (size > sizeof(bytes))
            {
                return;
            }
            _drawn_value(drawing, form, bytes);
            if (type >= bytecode::RECORD_BASE && bytecode::record_counted(verified, type - bytecode::RECORD_BASE))
            {
                PYCO_SCRIPT_UNUSED(vm::store_value(drawing->context, form, at, bytes));
            }
            else
            {
                memcpy(at, bytes, static_cast<size_t>(size));
            }
        }

        // An entry of the program's own started inside the call, by a function that may (03-1): one drawn of those that
        // take and give scalars alone, with numbers drawn, one the outermost's call starts with a budget of its own as
        // often as not. How it ended goes into
        // what is drawn next, so an engine that ran it otherwise answers otherwise.
        static void _enter(drawing_t *drawing)
        {
            vm::context_t *context = drawing->context;
            const bytecode::program_t *program = bytecode::program(context->program);
            uint32_t function = test::below(&drawing->random, bytecode::function_count(program));
            bytecode::function_t entry = bytecode::function(program, function);
            uint64_t arguments[bytecode::PARAMETERS_MAXIMUM] = {};
            uint64_t results[bytecode::RESULTS_MAXIMUM] = {};
            for (uint32_t index = 0; index < entry.parameters.count; index++)
            {
                if (entry.parameters.data[index] == bytecode::type_t::address)
                {
                    return;
                }
                uint32_t number = test::below(&drawing->random, entry.parameters.data[index] == bytecode::type_t::boolean ? 2 : 6);
                float single = static_cast<float>(number);
                double wide = number;
                arguments[index] = number;
                if (entry.parameters.data[index] == bytecode::type_t::float32)
                {
                    arguments[index] = 0;
                    memcpy(&arguments[index], &single, sizeof(single));
                }
                else if (entry.parameters.data[index] == bytecode::type_t::float64)
                {
                    memcpy(&arguments[index], &wide, sizeof(wide));
                }
            }
            bool own = test::below(&drawing->random, 2) == 0 && context->entry->depth == 1; // deeper, all it starts count together
            vm::ran_t ran = vm::run(context, context->program, function, {arguments, entry.parameters.count}, results, nullptr, own ? 1 + test::below(&drawing->random, 400) : 0);
            uint64_t ended = core::mix64(static_cast<uint64_t>(ran) << 32 | static_cast<uint64_t>(context->trap));
            ended = core::mix64(ended ^ (uint64_t{context->trap_frames} << 32 | context->trap_offset));
            for (uint32_t index = 0; index < entry.results.count && ran == vm::ran_t::returned; index++)
            {
                ended = core::mix64(ended ^ results[index]);
            }
            drawing->random.state ^= ended;
        }

        // A result given as the API gives one: its place asked for, and then its value.
        static void _give_scalar(host_call_t *call, uint32_t index, uint64_t bits)
        {
            if (vm::result_place(call, index, false) != nullptr)
            {
                vm::give_scalar(call, index, bits);
            }
        }

        static void _give_record(host_call_t *call, uint32_t index, const uint8_t *value)
        {
            if (vm::result_place(call, index, true) != nullptr)
            {
                vm::give_record(call, index, value);
            }
        }

        static void _answer(host_call_t *call, void *function_data)
        {
            const drawn_host_t *host = static_cast<const drawn_host_t *>(function_data);
            const bytecode::program_t *program = bytecode::program(call->context->program);
            const bytecode::host_callee_t &callee = *call->callee;
            uint64_t seed = core::mix64(host->seed ^ call->function);
            for (uint32_t index = 0; index < callee.parameter_count; index++)
            {
                seed = callee.places[index].record == bytecode::NO_RECORD ? core::mix64(seed ^ vm::arguments_of(call)[callee.places[index].at]) : seed;
            }
            drawing_t drawing = {.context = call->context, .host = host, .random = {.state = seed}};
            uint32_t broken = test::below(&drawing.random, 256) < host->broken_calls ? 1 + test::below(&drawing.random, 7) : 0;
            if (callee.nests && test::below(&drawing.random, 2) == 0)
            {
                _enter(&drawing);
            }
            for (uint32_t index = 0; index < callee.parameter_count; index++)
            {
                const bytecode::host_place_t &place = callee.places[index];
                if (!place.writes)
                {
                    continue;
                }
                if (place.record == bytecode::NO_RECORD)
                {
                    call->results[place.back] = _drawn_bits(&drawing, place.form);
                    continue;
                }
                uint8_t *at = reinterpret_cast<uint8_t *>(vm::arguments_of(call)[place.at]);
                if (bytecode::record(program, place.record).kind != bytecode::record_kind_t::span)
                {
                    _write_over(&drawing, place.form, at);
                    continue;
                }
                bytecode::span_slot_t span = {};
                memcpy(&span, at, sizeof(span));
                for (uint32_t element = 0; element < span.length && element < 8; element++)
                {
                    _write_over(&drawing, bytecode::text_child(program, bytecode::text_form(program, place.form).first_child).form, span.address + uint64_t{element} * span.size);
                }
            }
            for (uint32_t index = 0; index < callee.declared_count; index++)
            {
                const bytecode::host_place_t &place = callee.places[callee.parameter_count + index];
                if (broken == 1 && index + 1 == callee.declared_count)
                {
                    break; // the last never given
                }
                if (place.record == bytecode::NO_RECORD)
                {
                    _give_scalar(call, index, _drawn_bits(&drawing, place.form));
                    continue;
                }
                alignas(16) uint8_t bytes[_VALUE_BYTES] = {};
                if (_stride(call->context->program, bytecode::RECORD_BASE + place.record) <= sizeof(bytes))
                {
                    _drawn_value(&drawing, place.form, bytes);
                    _give_record(call, index, bytes);
                }
            }
            switch (broken)
            {
            case 2:
                call->raised = 1 + test::below(&drawing.random, bytecode::host_trap_count(program) + 1);
                break;
            case 3:
                call->raised = callee.traps.count > 0 ? 1 + callee.traps.data[test::below(&drawing.random, callee.traps.count)] : 0;
                break;
            case 4:
                _give_scalar(call, callee.declared_count, 0);
                break;
            case 5:
                vm::breach(call->context, vm::breach_t::destroyed_context);
                break;
            case 6:
            {
                uint64_t results[1] = {};
                if (!callee.nests) // of one that may, `_enter` starts them
                {
                    PYCO_SCRIPT_UNUSED(vm::run(call->context, call->context->program, 0, {}, results));
                }
                break;
            }
            case 7:
                call->raised = vm::RAISED_OUT_OF_MEMORY;
                break;
            default:
                break;
            }
        }

        void give_drawn_host(bytecode::verified_program_t *program, const drawn_host_t *host)
        {
            for (uint32_t index = 0; index < bytecode::host_function_count(bytecode::program(program)); index++)
            {
                bytecode::set_host_function(program, index, _answer, const_cast<drawn_host_t *>(host));
            }
        }
    } // namespace differential
} // namespace pyco_script
