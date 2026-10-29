// bytecode/disassembler.cpp - a program as text (bytecode.h), for golden tests: every operand as its format reads it,
// a value as its type writes it, and a branch's target as the word offset it reaches.

#include "bytecode.h"

namespace pyco_script
{
    namespace bytecode
    {
        struct _disassembly_t
        {
            const program_t *program;
            const source::registry_t *registry;
            core::string_builder_t *out;
            bool kept;
        };

        static void _text(_disassembly_t *disassembly, core::string_view_t text)
        {
            disassembly->kept = disassembly->kept && core::append(disassembly->out, text);
        }

        static void _unsigned(_disassembly_t *disassembly, uint64_t value)
        {
            disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, value);
        }

        static void _register(_disassembly_t *disassembly, uint8_t index)
        {
            _text(disassembly, core::text("r"));
            _unsigned(disassembly, index);
        }

        // A value's bits as its type writes them: an integer in decimal, a bool as `true` or `false`, a float in 03's
        // text form.
        static void _value(_disassembly_t *disassembly, type_t type, uint64_t bits)
        {
            if (!disassembly->kept)
            {
                return;
            }
            core::string_builder_t *out = disassembly->out;
            switch (type)
            {
            case type_t::boolean:
                disassembly->kept = core::append(out, core::text(bits != 0 ? "true" : "false"));
                return;
            case type_t::float32:
                disassembly->kept = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)));
                return;
            case type_t::float64:
                disassembly->kept = core::append_float(out, core::float64_of(bits));
                return;
            default:
                disassembly->kept = is_signed(type) ? core::append_integer(out, static_cast<int64_t>(bits)) : core::append_unsigned(out, bits);
                return;
            }
        }

        static void _type_and_value(_disassembly_t *disassembly, type_t type, uint64_t bits)
        {
            _text(disassembly, type_name(type));
            _text(disassembly, core::text(" "));
            _value(disassembly, type, bits);
        }

        static void _target(_disassembly_t *disassembly, uint32_t at, uint32_t words, uint32_t word)
        {
            _text(disassembly, core::text(" -> "));
            int64_t target = target_of(at, words, word);
            disassembly->kept = disassembly->kept && core::append_integer(disassembly->out, target);
        }

        // A type operand's byte: a type, or past them, which the verifier refuses and the dump shows as a number.
        static bool _type_of(uint8_t byte, type_t *type)
        {
            if (byte >= TYPE_COUNT)
            {
                return false;
            }
            *type = static_cast<type_t>(byte);
            return true;
        }

        static void _operands(_disassembly_t *disassembly, uint32_t function_index, const function_t &shown, const instruction_t &instruction, uint32_t at, uint32_t words)
        {
            const opcode_info_t &info = opcode_info(instruction.opcode);
            type_t type = type_t::int64;
            switch (info.format)
            {
            case format_t::abc:
            case format_t::abc_count:
            case format_t::abcd:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.c);
                if (info.format == format_t::abcd)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.d);
                }
                return;
            case format_t::ab:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                return;
            case format_t::ab_immediate:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                // The row's type, of one concrete type, extends its immediate.
                type = static_cast<type_t>(static_cast<uint32_t>(info.result) - 1);
                _value(disassembly, type, extend(type, instruction.word));
                return;
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                if (!_type_of(instruction.b, &type))
                {
                    _text(disassembly, core::text("type "));
                    _unsigned(disassembly, instruction.b);
                    return;
                }
                if (info.format == format_t::a_type_immediate)
                {
                    _type_and_value(disassembly, type, extend(type, instruction.word));
                    return;
                }
                _text(disassembly, type_name(type));
                _text(disassembly, core::text(" constant "));
                _unsigned(disassembly, instruction.word);
                if (instruction.word < shown.constants.count)
                {
                    _text(disassembly, core::text(" ("));
                    _value(disassembly, type, shown.constants.data[instruction.word]);
                    _text(disassembly, core::text(")"));
                }
                return;
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _target(disassembly, at, words, instruction.word);
                return;
            case format_t::branch_short:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                if (info.operands == type_class_t::signed_integer)
                {
                    disassembly->kept = disassembly->kept && core::append_integer(disassembly->out, static_cast<int64_t>(short_immediate(instruction)));
                }
                else
                {
                    _unsigned(disassembly, short_immediate(instruction));
                }
                _target(disassembly, at, words, instruction.word);
                return;
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _target(disassembly, at, words, instruction.word);
                return;
            case format_t::jump:
                _target(disassembly, at, words, instruction.word);
                return;
            case format_t::switch_table:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", table "));
                _unsigned(disassembly, instruction.word);
                return;
            case format_t::call:
                _text(disassembly, core::text(" "));
                _unsigned(disassembly, instruction.word);
                if (instruction.word < function_count(disassembly->program))
                {
                    _text(disassembly, core::text(" "));
                    _text(disassembly, function(disassembly->program, instruction.word).name);
                }
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.b);
                _text(disassembly, core::text(" in, "));
                _unsigned(disassembly, instruction.c);
                _text(disassembly, core::text(" out"));
                return;
            case format_t::return_values:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.b);
                return;
            case format_t::trap:
                _text(disassembly, core::text(" "));
                if (instruction.a < TRAP_COUNT)
                {
                    _text(disassembly, trap_name(static_cast<trap_t>(instruction.a)));
                }
                else
                {
                    _unsigned(disassembly, instruction.a);
                }
                return;
            case format_t::step:
            case format_t::extended:
                return;
            }
            PYCO_SCRIPT_UNUSED(function_index);
        }

        static void _position(_disassembly_t *disassembly, source::range_t range)
        {
            if (!disassembly->registry || range.start._value == 0)
            {
                return;
            }
            source::position_t position = source::position(disassembly->registry, range.start);
            _text(disassembly, core::text(" @"));
            _unsigned(disassembly, position.line);
            _text(disassembly, core::text(":"));
            _unsigned(disassembly, position.column);
        }

        // A signature's types, each parameter's after its mode when it has one: `& int32`, `&mutable int32` (plans/003
        // 09 R14), a byte that is no mode as its number.
        static void _types(_disassembly_t *disassembly, core::view_t<const type_t> types, core::view_t<const parameter_mode_t> modes = {})
        {
            _text(disassembly, core::text("("));
            for (uint32_t index = 0; index < types.count; index++)
            {
                if (index > 0)
                {
                    _text(disassembly, core::text(", "));
                }
                uint8_t mode = index < modes.count ? static_cast<uint8_t>(modes.data[index]) : 0;
                if (mode == static_cast<uint8_t>(parameter_mode_t::reference))
                {
                    _text(disassembly, core::text("& "));
                }
                else if (mode == static_cast<uint8_t>(parameter_mode_t::mutable_reference))
                {
                    _text(disassembly, core::text("&mutable "));
                }
                else if (mode != 0)
                {
                    _text(disassembly, core::text("mode "));
                    _unsigned(disassembly, mode);
                    _text(disassembly, core::text(" "));
                }
                uint8_t byte = static_cast<uint8_t>(types.data[index]);
                type_t type = type_t::int64;
                if (_type_of(byte, &type))
                {
                    _text(disassembly, type_name(type));
                }
                else
                {
                    _unsigned(disassembly, byte);
                }
            }
            _text(disassembly, core::text(")"));
        }

        // A function's header and tables, then its instructions. False for an instruction that does not decode, named
        // by its offset.
        static bool _function(_disassembly_t *disassembly, uint32_t index)
        {
            const function_t shown = function(disassembly->program, index);
            _text(disassembly, core::text("function "));
            _unsigned(disassembly, index);
            _text(disassembly, core::text(" "));
            _text(disassembly, shown.name);
            _text(disassembly, core::text(" "));
            _types(disassembly, shown.parameters, shown.modes);
            _text(disassembly, core::text(" -> "));
            _types(disassembly, shown.results);
            if (shown.write_back_count > 0)
            {
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, shown.write_back_count);
                _text(disassembly, core::text(" written back"));
            }
            _text(disassembly, core::text(", frame "));
            _unsigned(disassembly, shown.frame_size);
            _position(disassembly, shown.name_range);
            _text(disassembly, core::text("\n"));
            for (uint32_t constant = 0; constant < shown.constants.count; constant++)
            {
                _text(disassembly, core::text("  constant "));
                _unsigned(disassembly, constant);
                _text(disassembly, core::text(": 0x"));
                disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, shown.constants.data[constant], {.base = 16, .width = 16, .zero_pad = true});
                _text(disassembly, core::text("\n"));
            }
            for (uint32_t number = 0; number < shown.table_count; number++)
            {
                table_t shown_table = table(disassembly->program, index, number);
                _text(disassembly, core::text("  table "));
                _unsigned(disassembly, number);
                _text(disassembly, core::text(": from "));
                _unsigned(disassembly, shown_table.low);
                _text(disassembly, core::text(", default "));
                disassembly->kept = disassembly->kept && core::append_integer(disassembly->out, shown_table.default_offset);
                for (uint32_t entry = 0; entry < shown_table.count; entry++)
                {
                    _text(disassembly, core::text(entry == 0 ? ", entries " : " "));
                    disassembly->kept = disassembly->kept && core::append_integer(disassembly->out, shown_table.offsets[entry]);
                }
                _text(disassembly, core::text("\n"));
            }
            uint32_t at = 0;
            while (at < shown.code.count && disassembly->kept)
            {
                instruction_t instruction = {};
                uint32_t words = 0;
                if (!decode(shown.code.data, shown.code.count, at, &instruction, &words))
                {
                    _text(disassembly, core::text("  "));
                    _unsigned(disassembly, at);
                    _text(disassembly, core::text(" does not decode\n"));
                    return false;
                }
                _text(disassembly, core::text("  "));
                disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, at, {.base = 10, .width = 4, .zero_pad = false});
                _text(disassembly, core::text("  "));
                _text(disassembly, opcode_info(instruction.opcode).name);
                _operands(disassembly, index, shown, instruction, at, words);
                source::range_t range = {};
                if (debug_range(disassembly->program, index, at, &range))
                {
                    _position(disassembly, range);
                }
                _text(disassembly, core::text("\n"));
                at += words;
            }
            return true;
        }

        bool disassemble(const program_t *program, const source::registry_t *registry, core::string_builder_t *out)
        {
            _disassembly_t disassembly = {.program = program, .registry = registry, .out = out, .kept = true};
            bool decoded = true;
            for (uint32_t index = 0; index < function_count(program) && disassembly.kept && decoded; index++)
            {
                decoded = _function(&disassembly, index);
            }
            return disassembly.kept && decoded;
        }
    } // namespace bytecode
} // namespace pyco_script
