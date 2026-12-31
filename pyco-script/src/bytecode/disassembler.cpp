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

        static void _specifier(_disassembly_t *disassembly, const text_format_t &format);

        // Each text kind's name, from the one list (text_kinds.inc, AQ249).
        static const char *const _TEXT_KINDS[] = {
#define PYCO_SCRIPT_TEXT_KIND(name, written) written,
#include "text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
        };
        static_assert(PYCO_SCRIPT_COUNT_OF(_TEXT_KINDS) == TEXT_KIND_COUNT, "a name for each text kind");

        // A text name, or its place as numbers when it passes the names (an unverified program's).
        static void _text_name(_disassembly_t *disassembly, uint32_t first, uint32_t length)
        {
            if (uint64_t{first} + length <= text_names_size(disassembly->program))
            {
                _text(disassembly, text_name(disassembly->program, first, length));
                return;
            }
            _text(disassembly, core::text("name "));
            _unsigned(disassembly, first);
            _text(disassembly, core::text("+"));
            _unsigned(disassembly, length);
        }

        // A `text` write's format (plans/005-data 05 R27), decoded: its form's index, kind and name or type, then its
        // specifier as 10 writes one, after a `:`, when it has one; an index past the program's as a number alone.
        static void _text_format(_disassembly_t *disassembly, uint32_t index)
        {
            const program_t *program = disassembly->program;
            _text(disassembly, core::text("text "));
            if (index >= text_format_count(program))
            {
                _text(disassembly, core::text("format "));
                _unsigned(disassembly, index);
                return;
            }
            const text_format_t &format = text_format_at(program, index);
            _text(disassembly, core::text("#"));
            _unsigned(disassembly, format.form);
            if (format.form < text_form_count(program))
            {
                const text_form_t &form = text_form(program, format.form);
                uint32_t kind = static_cast<uint32_t>(form.kind);
                _text(disassembly, core::text(" "));
                _text(disassembly, kind < PYCO_SCRIPT_COUNT_OF(_TEXT_KINDS) ? core::text(_TEXT_KINDS[kind]) : core::text("?"));
                if (form.name_length != 0)
                {
                    _text(disassembly, core::text(" "));
                    _text_name(disassembly, form.name_first, form.name_length);
                }
                if (form.kind == text_kind_t::scalar || form.kind == text_kind_t::enumeration || form.kind == text_kind_t::handle)
                {
                    _text(disassembly, core::text(" "));
                    _text(disassembly, form.operand < TYPE_COUNT ? type_name(static_cast<type_t>(form.operand)) : core::text("?"));
                }
            }
            _specifier(disassembly, format);
        }

        // A format's specifier as 10 writes one, after ` :`, when it has one (R27).
        static void _specifier(_disassembly_t *disassembly, const text_format_t &format)
        {
            core::format_specifier_t specifier = text_specifier(format);
            if (!specifier.zero_pad && specifier.width == 0 && !specifier.has_precision && specifier.letter == core::specifier_letter_t::none)
            {
                return;
            }
            static const char *const LETTERS[] = {"", "x", "b", "e"};
            static_assert(PYCO_SCRIPT_COUNT_OF(LETTERS) == static_cast<uint32_t>(core::specifier_letter_t::scientific) + 1, "a letter for each specifier letter");
            _text(disassembly, core::text(" :"));
            _text(disassembly, core::text(specifier.zero_pad ? "0" : ""));
            if (specifier.width != 0)
            {
                _unsigned(disassembly, specifier.width);
            }
            if (specifier.has_precision)
            {
                _text(disassembly, core::text("."));
                _unsigned(disassembly, specifier.precision);
            }
            uint32_t letter = static_cast<uint32_t>(specifier.letter);
            _text(disassembly, core::text(letter < 4 ? LETTERS[letter] : "?"));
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

        // A memory row's place, `[frame + 8]` or `[r2 + 4]`, after its type when `typed`: `int32 [frame + 8]`, a type
        // past them as a number, 255 too (AQ68: address_of is untyped by its row, never by a type byte).
        static void _place(_disassembly_t *disassembly, bool typed, uint8_t type_byte, int32_t base, uint32_t offset)
        {
            type_t type = type_t::int64;
            if (typed)
            {
                if (_type_of(type_byte, &type))
                {
                    _text(disassembly, type_name(type));
                }
                else
                {
                    _text(disassembly, core::text("type "));
                    _unsigned(disassembly, type_byte);
                }
                _text(disassembly, core::text(" "));
            }
            _text(disassembly, core::text("["));
            if (base < 0)
            {
                _text(disassembly, core::text("frame"));
            }
            else
            {
                _register(disassembly, static_cast<uint8_t>(base));
            }
            _text(disassembly, core::text(" + "));
            _unsigned(disassembly, offset);
            _text(disassembly, core::text("]"));
        }

        static void _record_of(_disassembly_t *disassembly, const instruction_t &instruction)
        {
            _text(disassembly, core::text(", record "));
            _unsigned(disassembly, record_of(instruction));
        }

        // A type word as a record's field holds it: a scalar's name, `record 2`, or `type 13` for neither.
        static void _type_word(_disassembly_t *disassembly, uint32_t type)
        {
            if (type < TYPE_COUNT)
            {
                _text(disassembly, type_name(static_cast<type_t>(type)));
            }
            else if (type >= RECORD_BASE)
            {
                _text(disassembly, core::text("record "));
                _unsigned(disassembly, type - RECORD_BASE);
            }
            else
            {
                _text(disassembly, core::text("type "));
                _unsigned(disassembly, type);
            }
        }

        // An array row's array and index (plans/005-data 06): ` r1, r2[r3]`.
        static void _element_place(_disassembly_t *disassembly, uint8_t value, uint8_t array, uint8_t index)
        {
            _text(disassembly, core::text(" "));
            _register(disassembly, value);
            _text(disassembly, core::text(", "));
            _register(disassembly, array);
            _text(disassembly, core::text("["));
            _register(disassembly, index);
            _text(disassembly, core::text("]"));
        }

        // A host's name, `scene.node`: its module's path or its type's, and its own.
        static void _host_name(_disassembly_t *disassembly, core::string_view_t scope, core::string_view_t name)
        {
            disassembly->kept = disassembly->kept && core::append_escaped(disassembly->out, scope) && core::append(disassembly->out, core::text(".")) && core::append_escaped(disassembly->out, name);
        }

        static void _host_function_name(_disassembly_t *disassembly, const host_function_t &called)
        {
            bool typed = called.type_form < text_form_count(disassembly->program);
            const text_form_t form = typed ? text_form(disassembly->program, called.type_form) : text_form_t{};
            bool named = typed && uint64_t{form.name_first} + form.name_length <= text_names_size(disassembly->program);
            _host_name(disassembly, named ? text_name(disassembly->program, form.name_first, form.name_length) : called.module, called.name);
        }

        static void _host_trap_name(_disassembly_t *disassembly, uint32_t index)
        {
            const host_trap_t trap = index < host_trap_count(disassembly->program) ? host_trap(disassembly->program, index) : host_trap_t{.module = core::text("?"), .name = core::text("?")};
            _host_name(disassembly, trap.module, trap.name);
        }

        static void _operands(_disassembly_t *disassembly, uint32_t function_index, const function_t &shown, const instruction_t &instruction, uint32_t at, uint32_t words)
        {
            const opcode_info_t &info = opcode_info(instruction.opcode);
            type_t type = type_t::int64;
            switch (info.format)
            {
            case format_t::math_call:
            case format_t::integer_division:
                // `math_float32 r1, r2, r3, r4, function 11`, `integer_division r1, r2, r3, function 0, kind 3`.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.c);
                if (info.format == format_t::math_call)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, math_d_of(instruction));
                    _text(disassembly, core::text(", function "));
                    _unsigned(disassembly, math_function_of(instruction));
                }
                else
                {
                    _text(disassembly, core::text(", function "));
                    _unsigned(disassembly, division_function_of(instruction));
                    _text(disassembly, core::text(", kind "));
                    _unsigned(disassembly, division_kind_of(instruction));
                }
                return;
            case format_t::abc:
            case format_t::abc_count:
            case format_t::abcd:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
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
            case format_t::narrow_ab:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                return;
            case format_t::ab_immediate:
            case format_t::narrow_ab_immediate:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                if (info.format == format_t::narrow_ab_immediate)
                {
                    if (!_type_of(narrow_type_of(instruction), &type))
                    {
                        _text(disassembly, core::text("type "));
                        _unsigned(disassembly, narrow_type_of(instruction));
                        return;
                    }
                    _value(disassembly, type, narrow_immediate(type, instruction.word));
                    return;
                }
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
            case format_t::round_registers:
            case format_t::round_array:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _target(disassembly, at, words, instruction.word);
                return;
            case format_t::branch_short:
            case format_t::round_short:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                if (info.operands == type_class_t::signed_integer || info.operands == type_class_t::int32)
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
            case format_t::call_function:
                // `call_function r3 signature 1, r4, 2 in, 1 out` (006/01 R1): the value's reference, its signature,
                // the window and its counts, the captures' register the one after the arguments.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.d);
                _text(disassembly, core::text(" signature "));
                _unsigned(disassembly, signature_of(instruction));
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.b);
                _text(disassembly, core::text(" in, "));
                _unsigned(disassembly, instruction.c);
                _text(disassembly, core::text(" out"));
                return;
            case format_t::member_call:
                // `member_call r3 member 1 signature 2, r4, 2 in, 1 out` (006/02 R6): the interface slot's reference,
                // the member, the window and its counts, its first register the receiver's.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.d);
                _text(disassembly, core::text(" member "));
                _unsigned(disassembly, member_of(instruction));
                _text(disassembly, core::text(" signature "));
                _unsigned(disassembly, member_signature_of(instruction));
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.b);
                _text(disassembly, core::text(" in, "));
                _unsigned(disassembly, instruction.c);
                _text(disassembly, core::text(" out"));
                return;
            case format_t::interface_make:
            case format_t::interface_make_scalar:
                // `interface_make r2, r5, table 3` (006/02 R2): the interface slot's reference, the held value's
                // reference or register, the method table.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", table "));
                _unsigned(disassembly, instruction.word);
                return;
            case format_t::function_make:
            case format_t::function_make_captures:
                // `function_make_captures r2, function 3 main.function@7:22, captures r5` (R5).
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", function "));
                _unsigned(disassembly, instruction.word);
                if (instruction.word < function_count(disassembly->program))
                {
                    _text(disassembly, core::text(" "));
                    _text(disassembly, function(disassembly->program, instruction.word).name);
                }
                if (info.format == format_t::function_make_captures)
                {
                    _text(disassembly, core::text(", captures "));
                    _register(disassembly, instruction.b);
                }
                return;
            case format_t::host_call:
                // `host_call 2 test.square, r4, 1 in, 1 out` (007-boundary 02): the host's function, the window and its
                // counts.
                _text(disassembly, core::text(" "));
                _unsigned(disassembly, instruction.word);
                if (instruction.word < host_function_count(disassembly->program))
                {
                    _text(disassembly, core::text(" "));
                    _host_function_name(disassembly, host_function(disassembly->program, instruction.word));
                }
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.b);
                _text(disassembly, core::text(" in, "));
                _unsigned(disassembly, instruction.c);
                _text(disassembly, core::text(" out"));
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
            case format_t::frame_load:
            case format_t::through_load:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                if (info.format == format_t::frame_load)
                {
                    _place(disassembly, true, instruction.b, -1, instruction.word);
                }
                else
                {
                    _place(disassembly, true, instruction.c, instruction.b, instruction.word);
                }
                return;
            case format_t::frame_store:
            case format_t::through_store:
                _text(disassembly, core::text(" "));
                if (info.format == format_t::frame_store)
                {
                    _place(disassembly, true, instruction.b, -1, instruction.word);
                }
                else
                {
                    _place(disassembly, true, instruction.c, instruction.b, instruction.word);
                }
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.a);
                return;
            case format_t::address_of:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _place(disassembly, false, 0, -1, instruction.word);
                return;
            case format_t::frame_release:
                _text(disassembly, core::text(" "));
                _place(disassembly, false, 0, -1, instruction.word);
                _text(disassembly, core::text(", record "));
                _unsigned(disassembly, released_record(instruction));
                return;
            case format_t::memory_copy:
            case format_t::memory_case:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _record_of(disassembly, instruction);
                return;
            case format_t::case_load:
            {
                // `load_case r1, int32 [r0 + 8], case 2, 4`: the enum's place, its case, and the field's place in it.
                const case_load_t loads = case_load_of(instruction.word);
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _place(disassembly, true, instruction.c, instruction.b, loads.place);
                _text(disassembly, core::text(", case "));
                _unsigned(disassembly, loads.which);
                _text(disassembly, core::text(" + "));
                _unsigned(disassembly, loads.field);
                return;
            }
            case format_t::case_at:
                // `case_address r1, r0 + 4, case 2, record 9`: the payload's place in the enum, and its record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(" + "));
                _unsigned(disassembly, instruction.c);
                _text(disassembly, core::text(", case "));
                _unsigned(disassembly, instruction.word & 0xFF);
                _record_of(disassembly, instruction);
                return;
            case format_t::case_make:
                // `make_case_of r1, r2, case 2, 8 bytes`, or its record where the enum counts anything.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", case "));
                _unsigned(disassembly, instruction.word & 0xFF);
                if ((instruction.c & CASE_MAKE_COUNTS) != 0)
                {
                    _record_of(disassembly, instruction);
                    return;
                }
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, instruction.word >> 8);
                _text(disassembly, core::text(" bytes"));
                return;
            case format_t::memory_zero:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _record_of(disassembly, instruction);
                return;
            case format_t::memory_constant:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", struct constant "));
                _unsigned(disassembly, instruction.word);
                return;
            case format_t::constant_address:
                // A program constant read in place (R41): its place's address, a read-only reference.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", struct constant "));
                _unsigned(disassembly, instruction.word);
                _text(disassembly, core::text(" in place"));
                return;
            case format_t::memory_compare:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.c);
                _record_of(disassembly, instruction);
                return;
            case format_t::memory_field:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(" + "));
                _unsigned(disassembly, instruction.word);
                return;
            case format_t::return_values:
                if (instruction.opcode == opcode_t::return_none)
                {
                    return;
                }
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                if (instruction.opcode == opcode_t::return_values)
                {
                    _text(disassembly, core::text(", "));
                    _unsigned(disassembly, instruction.b);
                }
                return;
            case format_t::string_pair:
            case format_t::string_measure:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                return;
            case format_t::string_join:
            case format_t::string_at:
            case format_t::string_compare:
            {
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.c);
                // A comparison's condition, as `<` writes it; one past them as a number.
                static const char *const CONDITIONS[] = {"<", "<=", ">", ">="};
                static_assert(PYCO_SCRIPT_COUNT_OF(CONDITIONS) == STRING_CONDITION_COUNT, "a name for each string condition");
                uint32_t condition = static_cast<uint32_t>(condition_of(instruction));
                if (info.format == format_t::string_compare)
                {
                    _text(disassembly, core::text(", "));
                    if (condition < STRING_CONDITION_COUNT)
                    {
                        _text(disassembly, core::text(CONDITIONS[condition]));
                    }
                    else
                    {
                        _text(disassembly, core::text("condition "));
                        _unsigned(disassembly, condition);
                    }
                }
                return;
            }
            case format_t::string_call:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                if (built_in_of(instruction) == built_in_t::text)
                {
                    _text_format(disassembly, text_format_of(instruction));
                    return;
                }
                {
                    // 10's methods and 22's functions by name, and the registers past `b` the built-in reads: a second
                    // string's, a count's, or a width's and a fill's (005-data 10 R5); a parser's `T` by its name.
                    uint32_t built_in = static_cast<uint32_t>(built_in_of(instruction));
                    if (built_in >= BUILT_IN_COUNT)
                    {
                        _text(disassembly, core::text("built-in "));
                        _unsigned(disassembly, built_in);
                        return;
                    }
                    _text(disassembly, built_in_name(built_in_of(instruction)));
                    if (built_in_of(instruction) == built_in_t::parse_int || built_in_of(instruction) == built_in_t::parse_float)
                    {
                        _text(disassembly, core::text(" "));
                        _text(disassembly, built_in_type_of(instruction) < TYPE_COUNT ? type_name(static_cast<type_t>(built_in_type_of(instruction))) : core::text("?"));
                    }
                    if (built_in_registers(built_in_of(instruction)) >= 1)
                    {
                        _text(disassembly, core::text(" "));
                        _register(disassembly, built_in_third(instruction));
                    }
                    if (built_in_registers(built_in_of(instruction)) == 2)
                    {
                        _text(disassembly, core::text(", "));
                        _register(disassembly, built_in_fourth(instruction));
                    }
                }
                return;
            case format_t::string_slice:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, slice_first(instruction));
                _text(disassembly, core::text(slice_inclusive(instruction) ? " ..= " : " ..< "));
                _register(disassembly, slice_last(instruction));
                return;
            case format_t::array_measure:
            case format_t::array_split:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                if (info.format == format_t::array_split)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.c);
                    _record_of(disassembly, instruction);
                }
                return;
            case format_t::array_at:
            case format_t::array_put:
                _element_place(disassembly, instruction.a, instruction.b, instruction.c);
                _text(disassembly, core::text(", "));
                _type_word(disassembly, element_type_of(instruction));
                return;
            case format_t::array_push:
            case format_t::array_pop:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _type_word(disassembly, element_type_of(instruction));
                return;
            case format_t::array_record_at:
            case format_t::array_record_put:
            case format_t::element_at:
                _element_place(disassembly, instruction.a, instruction.b, instruction.c);
                _record_of(disassembly, instruction);
                return;
            case format_t::optional_at:
                // `optional_value_mutable r1, r2, record 4` (006/05, AQ626): the optional's record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _record_of(disassembly, instruction);
                return;
            case format_t::fixed_at:
            case format_t::fixed_put:
                // `fixed_load r1, r2[r3], int32, record 4` (005/06 R2): the element's type, the array's record.
                _element_place(disassembly, instruction.a, instruction.b, instruction.c);
                _text(disassembly, core::text(", "));
                _type_word(disassembly, element_type_of(instruction));
                _record_of(disassembly, instruction);
                return;
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
                _element_place(disassembly, instruction.a, instruction.b, instruction.c);
                _record_of(disassembly, instruction);
                return;
            case format_t::fixed_fill:
                // `fixed_fill r1, r2, int32, record 4` (005/06 R35): the element's value and type, the array's record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _type_word(disassembly, element_type_of(instruction));
                _record_of(disassembly, instruction);
                return;
            case format_t::fixed_record_fill:
            case format_t::array_record_push:
            case format_t::array_record_pop:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _record_of(disassembly, instruction);
                return;
            case format_t::array_slice:
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, slice_first(instruction));
                _text(disassembly, core::text(slice_inclusive(instruction) ? " ..= " : " ..< "));
                _register(disassembly, slice_last(instruction));
                return;
            case format_t::array_call:
            {
                // `array_call contains r1, r2, r3` (005/06-2c): its method's name, then the registers it uses, a scalar
                // `remove`'s element type, and `last`'s `?T` record.
                static const char *const METHODS[] = {"last", "remove", "remove_record", "clear", "contains", "index_of", "sort", "reversed", "swap", "sort_by"};
                static_assert(PYCO_SCRIPT_COUNT_OF(METHODS) == ARRAY_METHOD_COUNT, "a name for each array method");
                array_method_t method = array_method_of(instruction);
                _text(disassembly, core::text(" "));
                _text(disassembly, static_cast<uint32_t>(method) < ARRAY_METHOD_COUNT ? core::text(METHODS[static_cast<uint32_t>(method)]) : core::text("?"));
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                if (method != array_method_t::clear && method != array_method_t::sort)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.b);
                }
                if (method == array_method_t::remove || method == array_method_t::remove_record || method == array_method_t::contains || method == array_method_t::index_of || method == array_method_t::swap)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, array_method_third(instruction));
                }
                if (method == array_method_t::remove)
                {
                    _text(disassembly, core::text(", "));
                    _type_word(disassembly, array_method_type(instruction));
                }
                if (method == array_method_t::last)
                {
                    _text(disassembly, core::text(", record "));
                    _unsigned(disassembly, array_method_record(instruction));
                }
                return;
            }
            case format_t::array_insert:
            case format_t::array_reserve:
                // `array_insert r1, r2, r3, int32` (005/06-2c): the array, the value or the count (`unsigned` for an
                // unsigned type's), `insert`'s index, and the element's type or record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                if (info.format == format_t::array_insert)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.c);
                }
                else if (reserve_unsigned(instruction))
                {
                    _text(disassembly, core::text(" unsigned"));
                }
                if (instruction.opcode == opcode_t::array_insert || instruction.opcode == opcode_t::array_reserve)
                {
                    _text(disassembly, core::text(", "));
                    _type_word(disassembly, grown_element_of(instruction));
                }
                else
                {
                    _record_of(disassembly, instruction);
                }
                return;
            case format_t::whole_method:
                // `whole_sum r1, r2, int32, record 4`: a scalar element's type, then the collection's record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                if (instruction.opcode == opcode_t::whole_sum || instruction.opcode == opcode_t::whole_fill)
                {
                    _text(disassembly, core::text(", "));
                    _type_word(disassembly, element_type_of(instruction));
                }
                _record_of(disassembly, instruction);
                return;
            case format_t::fixed_method:
                // `fixed_contains r1, r2, r3, record 4`: the registers its row uses, the fixed array's record.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                if (instruction.opcode != opcode_t::fixed_sort)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.b);
                }
                if (instruction.opcode != opcode_t::fixed_sort && instruction.opcode != opcode_t::fixed_reversed)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.c);
                }
                _record_of(disassembly, instruction);
                return;
            case format_t::map_at:
            case format_t::vector:
            {
                // `vector_add r1, r2, r3, n 3`, `vector_clamp r1, r2, r3, r4, n 3`, `swizzle_read r1, r2, lanes 2 1 0`
                // (plans/005-data 08 R23): its registers by its row, then its count or its lanes.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                if (instruction.opcode == opcode_t::matrix_math || instruction.opcode == opcode_t::matrix_determinant)
                {
                    // `matrix_math r1, r2, r3, d r4, function 13` (09-4): its places, its scalar's register, its code.
                    uint8_t sources[3] = {};
                    uint32_t count = vector_source_registers(instruction, sources);
                    for (uint32_t source = 0; source < count; source++)
                    {
                        _text(disassembly, core::text(", "));
                        _register(disassembly, sources[source]);
                    }
                    uint32_t function = vector_function_of(instruction);
                    if (instruction.opcode == opcode_t::matrix_math && function < core::MATRIX_FUNCTION_COUNT && core::matrix_takes_scalar(static_cast<core::matrix_function_t>(function)))
                    {
                        _text(disassembly, core::text(", d "));
                        _register(disassembly, vector_d_of(instruction));
                    }
                    _text(disassembly, core::text(", function "));
                    _unsigned(disassembly, function);
                    return;
                }
                if (instruction.opcode == opcode_t::vector_math)
                {
                    // `vector_math r1, r2, r3, r4, n 3, function 11`: its sources by its code (005/09).
                    uint8_t sources[3] = {};
                    uint32_t count = vector_source_registers(instruction, sources);
                    for (uint32_t source = 0; source < count; source++)
                    {
                        _text(disassembly, core::text(", "));
                        _register(disassembly, sources[source]);
                    }
                    _text(disassembly, core::text(", n "));
                    _unsigned(disassembly, vector_count_of(instruction));
                    _text(disassembly, core::text(", function "));
                    _unsigned(disassembly, vector_function_of(instruction));
                    return;
                }
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                if (vector_c_of(instruction.opcode) != vector_c_t::none)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.c);
                }
                if (instruction.opcode == opcode_t::vector_clamp || instruction.opcode == opcode_t::ivector_clamp)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, vector_d_of(instruction));
                }
                if (instruction.opcode == opcode_t::swizzle_read || instruction.opcode == opcode_t::swizzle_write)
                {
                    _text(disassembly, core::text(", lanes"));
                    for (uint32_t index = 0; index < swizzle_count_of(instruction) && index < 4; index++)
                    {
                        _text(disassembly, core::text(" "));
                        _unsigned(disassembly, (swizzle_lanes_of(instruction) >> (2 * index)) & 3);
                    }
                    return;
                }
                _text(disassembly, core::text(", n "));
                _unsigned(disassembly, vector_count_of(instruction));
                return;
            }
            case format_t::map_method:
            {
                // `map_insert r1, r2, r3, record 4` (005/07): the registers its row uses, the map's record.
                registers_t used = {};
                registers_of(instruction, &used);
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                if (instruction.opcode != opcode_t::map_clear && instruction.opcode != opcode_t::map_own)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.b);
                }
                if (used.read_count + used.write_count == 3)
                {
                    _text(disassembly, core::text(", "));
                    _register(disassembly, instruction.c);
                }
                if (instruction.opcode == opcode_t::map_key_at || instruction.opcode == opcode_t::map_value_at)
                {
                    _text(disassembly, core::text(", "));
                    _type_word(disassembly, map_part_type(instruction));
                }
                _record_of(disassembly, instruction);
                return;
            }
            case format_t::fixed_slice:
                // `fixed_slice r1, r2, r3 ..< r4, record 5` (AQ184): the end past the last element kept.
                _text(disassembly, core::text(" "));
                _register(disassembly, instruction.a);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.c);
                _text(disassembly, core::text(" ..< "));
                _register(disassembly, fixed_slice_end(instruction));
                _record_of(disassembly, instruction);
                return;
            case format_t::trap_message:
                _text(disassembly, core::text(" "));
                _text(disassembly, instruction.a < TRAP_COUNT ? trap_name(static_cast<trap_t>(instruction.a)) : core::text("?"));
                _text(disassembly, core::text(", "));
                _register(disassembly, instruction.b);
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
            case format_t::inlined:
                _text(disassembly, core::text(" "));
                _unsigned(disassembly, instruction.a);
                _text(disassembly, core::text(", level "));
                _unsigned(disassembly, instruction.b);
                _text(disassembly, core::text(", i"));
                _unsigned(disassembly, uint64_t{instruction.word} + 1);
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
                if (_type_of(byte, &type) || types.data[index] == type_t::address)
                {
                    _text(disassembly, type_name(types.data[index]));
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
            if (shown.memory_size > 0)
            {
                _text(disassembly, core::text(", memory "));
                _unsigned(disassembly, shown.memory_size);
            }
            if (shown.counted_count > 0)
            {
                // Its counted slots (plans/005-data 05 R19): `counted slots 1 to 3`.
                _text(disassembly, core::text(", counted slots "));
                _unsigned(disassembly, shown.counted_first);
                _text(disassembly, core::text(" to "));
                _unsigned(disassembly, uint64_t{shown.counted_first} + shown.counted_count - 1);
            }
            _position(disassembly, shown.name_range);
            _text(disassembly, core::text("\n"));
            // Its slots (plans/005-data 01 R17): `slot 0: memory, record 1 at 16`, `slot 2: result 0, record 0`.
            // One name for each kind, held to their count, so no kind reads past them (AQ470: `captures`, 01-1's, had
            // none, and a captures slot read past the table).
            static const char *const KINDS[] = {"memory", "parameter", "result", "captures"};
            static_assert(PYCO_SCRIPT_COUNT_OF(KINDS) == SLOT_KIND_COUNT, "a name for each slot kind");
            for (uint32_t slot = 0; slot < shown.slots.count; slot++)
            {
                const slot_t &held = shown.slots.data[slot];
                uint32_t kind = static_cast<uint32_t>(held.kind);
                _text(disassembly, core::text("  slot "));
                _unsigned(disassembly, slot);
                _text(disassembly, core::text(": "));
                if (kind >= SLOT_KIND_COUNT)
                {
                    // A kind past them as a number, its place named, since what a place means is its kind's (AQ68):
                    // `slot 1: kind 7, record 0, place 8`.
                    _text(disassembly, core::text("kind "));
                    _unsigned(disassembly, kind);
                    _text(disassembly, core::text(", record "));
                    _unsigned(disassembly, held.record);
                    _text(disassembly, core::text(", place "));
                    _unsigned(disassembly, held.place);
                    _text(disassembly, core::text("\n"));
                    continue;
                }
                _text(disassembly, core::text(KINDS[kind]));
                if (held.kind != slot_kind_t::memory)
                {
                    _text(disassembly, core::text(" "));
                    _unsigned(disassembly, held.place);
                }
                _text(disassembly, core::text(", record "));
                _unsigned(disassembly, held.record);
                if (held.kind == slot_kind_t::memory)
                {
                    _text(disassembly, core::text(" at "));
                    _unsigned(disassembly, held.place);
                }
                _text(disassembly, core::text("\n"));
            }
            // Its inlined calls (plans/008-speed 03 T3): `inlined 2: function 0 in 1, level 2, counted at 0`.
            for (uint32_t call = 0; call < shown.inlined.count; call++)
            {
                const inlined_call_t &held = shown.inlined.data[call];
                _text(disassembly, core::text("  inlined "));
                _unsigned(disassembly, uint64_t{call} + 1);
                _text(disassembly, core::text(": function "));
                _unsigned(disassembly, held.callee);
                if (held.around != 0)
                {
                    _text(disassembly, core::text(" in "));
                    _unsigned(disassembly, held.around);
                }
                _text(disassembly, core::text(", level "));
                _unsigned(disassembly, held.level);
                _text(disassembly, core::text(", counted at "));
                _unsigned(disassembly, held.offset);
                _position(disassembly, held.range);
                _text(disassembly, core::text("\n"));
            }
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
            uint32_t run = 0;
            while (at < shown.code.count && disassembly->kept)
            {
                // Whose rows follow, where that changes: `of 2`, or `of its own`.
                for (; run < shown.inlined_runs.count && shown.inlined_runs.data[run].offset <= at; run++)
                {
                    _text(disassembly, core::text("  of "));
                    if (shown.inlined_runs.data[run].call != 0)
                    {
                        _unsigned(disassembly, shown.inlined_runs.data[run].call);
                    }
                    else
                    {
                        _text(disassembly, core::text("its own"));
                    }
                    _text(disassembly, core::text("\n"));
                }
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
                const opcode_info_t &row = opcode_info(instruction.opcode);
                if (is_narrow(row.format))
                {
                    // `add_int8`, the operation and its type (008/01 A4).
                    static constexpr uint32_t OPERATION_ENDS = 6; // before `narrow`
                    uint8_t named = narrow_type_of(instruction);
                    _text(disassembly, {.data = row.name.data, .length = row.name.length - OPERATION_ENDS});
                    _text(disassembly, named < TYPE_COUNT ? type_name(static_cast<type_t>(named)) : core::text("narrow"));
                }
                else
                {
                    _text(disassembly, row.name);
                }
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

        // A struct's layout as its host declares it (plans/007-boundary 01 H5): `; declared: 48 bytes, aligned to 16,
        // its fields at 4, 8, 16`; or where its words should be, for one past the section's end, which only a block no
        // verifier took has.
        static void _declared_layout(_disassembly_t *disassembly, const record_t &row)
        {
            if (row.kind != record_kind_t::structure || row.length == 0)
            {
                return;
            }
            if (uint64_t{row.length} - 1 + DECLARED_LAYOUT_WORDS + row.fields.count > declared_layout_words(disassembly->program))
            {
                _text(disassembly, core::text("; declared at "));
                _unsigned(disassembly, row.length - 1);
                return;
            }
            core::view_t<const uint32_t> declared = declared_layout(disassembly->program, row);
            _text(disassembly, core::text("; declared: "));
            _unsigned(disassembly, declared.data[0]);
            _text(disassembly, core::text(" bytes, aligned to "));
            _unsigned(disassembly, declared.data[1]);
            for (uint32_t field = DECLARED_LAYOUT_WORDS; field < declared.count; field++)
            {
                _text(disassembly, core::text(field == DECLARED_LAYOUT_WORDS ? ", its fields at " : ", "));
                _unsigned(disassembly, declared.data[field]);
            }
        }

        // A text of the listing's after a word, in backticks; nothing for none.
        static void _listed_text(_disassembly_t *disassembly, const char *word, text_place_t place)
        {
            if (place.length == 0)
            {
                return;
            }
            _text(disassembly, core::text(word));
            _text(disassembly, core::text(" `"));
            _text(disassembly, declared_text(disassembly->program, place));
            _text(disassembly, core::text("`"));
        }

        static void _listed_number(_disassembly_t *disassembly, const char *word, uint32_t number)
        {
            if (number == NOT_LISTED)
            {
                return;
            }
            _text(disassembly, core::text(word));
            _unsigned(disassembly, number);
        }

        // The annotations from `first`, `@range of array 2 element 0`.
        static void _listed_annotations(_disassembly_t *disassembly, uint32_t first, uint32_t count)
        {
            for (uint32_t at = first; at < first + count; at++)
            {
                const annotation_t row = annotation(disassembly->program, at);
                _text(disassembly, core::text(" @"));
                _text(disassembly, declared_text(disassembly->program, row.name));
                _listed_number(disassembly, " of array ", row.array);
                _listed_number(disassembly, " element ", row.element);
            }
        }

        // The members from `first`, a line each, a member's own members under it.
        static void _listed_members(_disassembly_t *disassembly, uint32_t first, uint32_t count, const char *indent)
        {
            for (uint32_t at = first; at < first + count; at++)
            {
                const member_t row = member(disassembly->program, at);
                _text(disassembly, core::text(indent));
                _text(disassembly, member_kind_name(row.kind));
                _listed_text(disassembly, "", row.name);
                if (row.mode != parameter_mode_t::value)
                {
                    _text(disassembly, core::text(row.mode == parameter_mode_t::reference ? " by reference" : " by mutable reference"));
                }
                _listed_text(disassembly, " written", row.written);
                _listed_number(disassembly, " of form ", row.form);
                if (row.kind == member_kind_t::enum_case)
                {
                    _text(disassembly, core::text(" = "));
                    _unsigned(disassembly, row.value);
                }
                _listed_text(disassembly, " documented", row.documentation);
                _listed_annotations(disassembly, row.first_annotation, row.annotation_count);
                _text(disassembly, core::text("\n"));
                if (row.member_count > 0)
                {
                    _listed_members(disassembly, row.first_member, row.member_count, "    ");
                }
            }
        }

        // What the program declares (05-3): `declares in `main`:`, a line a declaration and one a member.
        static void _listing(_disassembly_t *disassembly)
        {
            const program_t *program = disassembly->program;
            for (uint32_t module = 0; module < declared_module_count(program); module++)
            {
                const declared_module_t row = declared_module(program, module);
                const uint32_t end = module + 1 < declared_module_count(program) ? declared_module(program, module + 1).first : declaration_count(program);
                _listed_text(disassembly, "declares in", row.path);
                _text(disassembly, core::text(":\n"));
                for (uint32_t index = row.first; index < end; index++)
                {
                    const declaration_t declared = declaration(program, index);
                    _text(disassembly, declared_kind_name(declared.kind));
                    _listed_text(disassembly, "", declared.name);
                    _text(disassembly, core::text((declared.flags & DECLARED_EXPORTED) != 0 ? " exported" : ""));
                    _text(disassembly, core::text((declared.flags & DECLARED_GENERIC) != 0 ? " generic" : ""));
                    _listed_number(disassembly, " instance of ", declared.origin);
                    _listed_number(disassembly, " of form ", declared.form);
                    _listed_number(disassembly, declared.kind == declared_kind_t::constant ? " in array " : " called at ", declared.held);
                    _listed_text(disassembly, " documented", declared.documentation);
                    _listed_annotations(disassembly, declared.first_annotation, declared.annotation_count);
                    _text(disassembly, core::text("\n"));
                    _listed_members(disassembly, declared.first_member, declared.member_count, "  ");
                }
            }
        }

        // The records and the struct constants (plans/005-data 01 R17): `record 1: record 0, float64, bool`, an enum's
        // `record 3: enum of record 0, record 1` (03 R9), and `struct constant 0: record 0, 01 00 00 00 02 00 00 00`.
        static void _records(_disassembly_t *disassembly)
        {
            for (uint32_t index = 0; index < record_count(disassembly->program); index++)
            {
                record_t row = record(disassembly->program, index);
                core::view_t<const uint32_t> fields = row.fields;
                _text(disassembly, core::text("record "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(":"));
                // Each kind by its word (AQ470's rule: a table an enum's value indexes held to its count), a struct's
                // none: `enum of`, `optional of` its payload (005/04 R5), `map of` its key then its value (005/07),
                // `span of` (R23), `vector of` (005/08 R2), `quaternion of` and `matrix of` its columns (08-2),
                // `interface of` its members' signatures (006/02 R1, R3); a fixed array's length and a function
                // value's signature after its word (005/06 R2, 006/01 R1). A kind past them as a number, as a slot's
                // is (AQ68).
                static const char *const KIND_WORDS[] = {"", " enum of", " optional of", " string", " array of", " fixed ", " map of", " span of", " vector of", " quaternion of", " matrix of", " function of signature ", " interface of"};
                static_assert(PYCO_SCRIPT_COUNT_OF(KIND_WORDS) == RECORD_KIND_COUNT, "a word for each record kind");
                uint32_t kind = static_cast<uint32_t>(row.kind);
                if (kind < RECORD_KIND_COUNT)
                {
                    _text(disassembly, core::text(KIND_WORDS[kind]));
                    if (row.kind == record_kind_t::fixed || row.kind == record_kind_t::function)
                    {
                        _unsigned(disassembly, row.length);
                    }
                    if (row.kind == record_kind_t::fixed)
                    {
                        _text(disassembly, core::text(" of"));
                    }
                }
                else
                {
                    _text(disassembly, core::text(" kind "));
                    _unsigned(disassembly, kind);
                    _text(disassembly, core::text(","));
                }
                for (uint32_t field = 0; field < fields.count; field++)
                {
                    _text(disassembly, core::text(field == 0 ? " " : ", "));
                    uint32_t type = fields.data[field];
                    if (row.kind == record_kind_t::interface)
                    {
                        // A member word: its signature's index, `mutable` for a member that changes its value (R6).
                        _text(disassembly, core::text((type & MEMBER_MUTABLE) != 0 ? "mutable signature " : "signature "));
                        _unsigned(disassembly, type & ~MEMBER_MUTABLE);
                        continue;
                    }
                    if (type < TYPE_COUNT)
                    {
                        _text(disassembly, type_name(static_cast<type_t>(type)));
                    }
                    else if (type >= RECORD_BASE)
                    {
                        _text(disassembly, core::text("record "));
                        _unsigned(disassembly, type - RECORD_BASE);
                    }
                    else
                    {
                        _text(disassembly, core::text("type "));
                        _unsigned(disassembly, type);
                    }
                }
                _declared_layout(disassembly, row);
                _text(disassembly, core::text("\n"));
            }
            // The signatures (006/01 R3): `signature 0: (& int32, address) -> (int32); slots parameter record 4 at 0`.
            for (uint32_t index = 0; index < signature_count(disassembly->program) && disassembly->kept; index++)
            {
                signature_t shown = signature(disassembly->program, index);
                _text(disassembly, core::text("signature "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": "));
                _types(disassembly, shown.parameters, shown.modes);
                _text(disassembly, core::text(" -> "));
                _types(disassembly, shown.results);
                _text(disassembly, core::text(", "));
                _unsigned(disassembly, shown.write_back_count);
                _text(disassembly, core::text(" written back"));
                for (uint32_t slot = 0; slot < shown.slots.count; slot++)
                {
                    const slot_t &held = shown.slots.data[slot];
                    _text(disassembly, core::text(slot == 0 ? "; slots " : ", "));
                    _text(disassembly, core::text(held.kind == slot_kind_t::parameter ? "parameter" : held.kind == slot_kind_t::result ? "result" : held.kind == slot_kind_t::captures ? "captures" : "memory"));
                    _text(disassembly, core::text(" record "));
                    _unsigned(disassembly, held.record);
                    _text(disassembly, core::text(" at "));
                    _unsigned(disassembly, held.place);
                }
                _text(disassembly, core::text("\n"));
            }
            for (uint32_t index = 0; index < memory_constant_count(disassembly->program); index++)
            {
                memory_constant_t constant = memory_constant(disassembly->program, index);
                _text(disassembly, core::text("struct constant "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": record "));
                _unsigned(disassembly, constant.record);
                _text(disassembly, core::text(","));
                for (uint32_t byte = 0; byte < constant.bytes.count; byte++)
                {
                    _text(disassembly, core::text(" "));
                    disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, constant.bytes.data[byte], {.base = 16, .width = 2, .zero_pad = true});
                }
                // Its references (06 R36): `at <offset>: constant <node>` or `at <offset>: <count> zeros`.
                for (uint32_t at = 0; at + 2 < constant.references.count; at += 3)
                {
                    _text(disassembly, core::text("; at "));
                    _unsigned(disassembly, constant.references.data[at]);
                    if (constant.references.data[at + 1] == MEMORY_CONSTANT_ZERO)
                    {
                        _text(disassembly, core::text(": "));
                        _unsigned(disassembly, constant.references.data[at + 2]);
                        _text(disassembly, core::text(" zeros"));
                        continue;
                    }
                    _text(disassembly, core::text(": constant "));
                    _unsigned(disassembly, constant.references.data[at + 1]);
                }
                _text(disassembly, core::text("\n"));
            }
            // The strings (plans/005-data 05 R1): `string 0: "héllo"`, a quote, a backslash and a byte below 0x20 or
            // 0x7F escaped, `\"`, `\\` and `\x0a`, the rest as they are.
            for (uint32_t index = 0; index < string_count(disassembly->program); index++)
            {
                const string_header_t *held = string(disassembly->program, index);
                const uint8_t *bytes = reinterpret_cast<const uint8_t *>(held + 1);
                _text(disassembly, core::text("string "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": \""));
                for (uint32_t byte = 0; byte < held->length && disassembly->kept; byte++)
                {
                    uint8_t shown_byte = bytes[byte];
                    if (shown_byte == '"' || shown_byte == '\\')
                    {
                        disassembly->kept = core::append_byte(disassembly->out, '\\') && core::append_byte(disassembly->out, static_cast<char>(shown_byte));
                    }
                    else if (shown_byte < 0x20 || shown_byte == 0x7F)
                    {
                        disassembly->kept = core::append(disassembly->out, core::text("\\x")) && core::append_unsigned(disassembly->out, shown_byte, {.base = 16, .width = 2, .zero_pad = true});
                    }
                    else
                    {
                        disassembly->kept = core::append_byte(disassembly->out, static_cast<char>(shown_byte));
                    }
                }
                _text(disassembly, core::text("\"\n"));
            }
            // The arrays (plans/005-data 06 R1): `array 0: int32 x3, 01 00 00 00 ...`, its bytes as the block has them.
            for (uint32_t index = 0; index < array_count(disassembly->program); index++)
            {
                array_constant_t held = array_constant(disassembly->program, index);
                _text(disassembly, core::text("array "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": "));
                _type_word(disassembly, held.element);
                _text(disassembly, core::text(" x"));
                _unsigned(disassembly, held.length);
                _text(disassembly, core::text(held.bytes.count > 0 ? "," : ""));
                for (uint32_t byte = 0; byte < held.bytes.count; byte++)
                {
                    _text(disassembly, core::text(" "));
                    disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, held.bytes.data[byte], {.base = 16, .width = 2, .zero_pad = true});
                }
                _text(disassembly, core::text("\n"));
            }
            // The maps (plans/005-data 07 R15, R22): `map 0: record 4 x2 after 1 array, 01 00 ...`, its keys and then
            // its values as the block has them.
            for (uint32_t index = 0; index < map_count(disassembly->program); index++)
            {
                map_constant_t held = map_constant(disassembly->program, index);
                _text(disassembly, core::text("map "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": record "));
                _unsigned(disassembly, held.record);
                _text(disassembly, core::text(" x"));
                _unsigned(disassembly, held.length);
                _text(disassembly, core::text(" after "));
                _unsigned(disassembly, held.arrays_before);
                _text(disassembly, core::text(held.arrays_before == 1 ? " array" : " arrays"));
                _text(disassembly, core::text(held.bytes.count > 0 ? "," : ""));
                for (uint32_t byte = 0; byte < held.bytes.count; byte++)
                {
                    _text(disassembly, core::text(" "));
                    disassembly->kept = disassembly->kept && core::append_unsigned(disassembly->out, held.bytes.data[byte], {.base = 16, .width = 2, .zero_pad = true});
                }
                _text(disassembly, core::text("\n"));
            }
            // The text forms and the formats (plans/005-data 05 R25, R27): `text form 2: struct point, record 1: x form
            // 0, name form 1`, an enumeration's cases by their values, `level, int32: low 0, high 5`, a distinct type's
            // base `form 3`, a function's parameters as they are passed and then what it gives, `form 0, &mutable form
            // 2, gives form 0`, and `format 3: form 0 :05x`.
            const program_t *program = disassembly->program;
            for (uint32_t index = 0; index < text_form_count(program); index++)
            {
                const text_form_t &form = text_form(program, index);
                uint32_t kind = static_cast<uint32_t>(form.kind);
                _text(disassembly, core::text("text form "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": "));
                if (kind < PYCO_SCRIPT_COUNT_OF(_TEXT_KINDS))
                {
                    _text(disassembly, core::text(_TEXT_KINDS[kind]));
                }
                else
                {
                    _text(disassembly, core::text("kind "));
                    _unsigned(disassembly, kind);
                }
                if (form.name_length != 0)
                {
                    _text(disassembly, core::text(" "));
                    _text_name(disassembly, form.name_first, form.name_length);
                }
                bool typed = form.kind == text_kind_t::scalar || form.kind == text_kind_t::enumeration || form.kind == text_kind_t::handle;
                _text(disassembly, core::text(", "));
                if (typed && form.operand < TYPE_COUNT)
                {
                    _text(disassembly, type_name(static_cast<type_t>(form.operand)));
                }
                else
                {
                    _text(disassembly, typed ? core::text("type ") : form.kind == text_kind_t::distinct ? core::text("form ") : core::text("record "));
                    _unsigned(disassembly, form.operand);
                }
                for (uint32_t child = 0; child < form.child_count; child++)
                {
                    _text(disassembly, core::text(child == 0 ? ": " : ", "));
                    if (uint64_t{form.first_child} + child >= text_child_count(program))
                    {
                        _text(disassembly, core::text("child "));
                        _unsigned(disassembly, uint64_t{form.first_child} + child);
                        continue;
                    }
                    const text_child_t &row = text_child(program, form.first_child + child);
                    if (row.name_length != 0)
                    {
                        _text_name(disassembly, row.name_first, row.name_length);
                        _text(disassembly, core::text(" "));
                    }
                    if (form.kind == text_kind_t::enumeration)
                    {
                        uint64_t bits = uint64_t{row.value_high} << 32 | row.value_low;
                        _value(disassembly, form.operand < TYPE_COUNT ? static_cast<type_t>(form.operand) : type_t::uint64, bits);
                        continue;
                    }
                    if (form.kind == text_kind_t::function)
                    {
                        _text(disassembly, core::text(row.value_low == static_cast<uint32_t>(parameter_mode_t::reference)           ? "&"
                                                      : row.value_low == static_cast<uint32_t>(parameter_mode_t::mutable_reference) ? "&mutable "
                                                      : row.value_low == FUNCTION_RESULT                                            ? "gives "
                                                      : row.value_low != static_cast<uint32_t>(parameter_mode_t::value)             ? "in no way "
                                                                                                                                    : ""));
                    }
                    _text(disassembly, core::text("form "));
                    _unsigned(disassembly, row.form);
                }
                _text(disassembly, core::text("\n"));
            }
            for (uint32_t index = 0; index < text_format_count(program); index++)
            {
                const text_format_t &format = text_format_at(program, index);
                _text(disassembly, core::text("format "));
                _unsigned(disassembly, index);
                _text(disassembly, core::text(": form "));
                _unsigned(disassembly, format.form);
                _specifier(disassembly, format);
                _text(disassembly, core::text("\n"));
            }
            // What the program uses of its host (plans/007-boundary 01): `host type: form 3`, and `host constant
            // test.LIMIT: form 0, 10`, a scalar's value by its type, an enum's `case 2`, a string's `string 1`, any
            // other's `constant 4`.
            for (uint32_t index = 0; index < host_type_count(program); index++)
            {
                _text(disassembly, core::text("host type: form "));
                _unsigned(disassembly, host_type(program, index));
                _text(disassembly, core::text("\n"));
            }
            for (uint32_t index = 0; index < host_constant_count(program); index++)
            {
                const host_constant_t constant = host_constant(program, index);
                const text_form_t *form = constant.form < text_form_count(program) ? &text_form(program, constant.form) : nullptr;
                _text(disassembly, core::text("host constant "));
                disassembly->kept = disassembly->kept && core::append_escaped(disassembly->out, constant.name);
                _text(disassembly, core::text(": form "));
                _unsigned(disassembly, constant.form);
                _text(disassembly, core::text(", "));
                if (form != nullptr && form->kind == text_kind_t::scalar && form->operand < TYPE_COUNT)
                {
                    _value(disassembly, static_cast<type_t>(form->operand), constant.value);
                }
                else
                {
                    bool enumeration = form != nullptr && form->kind == text_kind_t::enumeration;
                    bool string = form != nullptr && form->kind == text_kind_t::string;
                    _text(disassembly, core::text(enumeration ? "case " : string ? "string " : "constant "));
                    _unsigned(disassembly, constant.value);
                }
                _text(disassembly, core::text("\n"));
            }
            // `host function test.square: signature 0, pure, forms 0, 0`, a method's by its type,
            // `test.object.doubled`, and `, traps test.refused` where it names any; then `host trap test.refused`.
            for (uint32_t index = 0; index < host_function_count(program); index++)
            {
                const host_function_t called = host_function(program, index);
                _text(disassembly, core::text("host function "));
                _host_function_name(disassembly, called);
                _text(disassembly, core::text(": signature "));
                _unsigned(disassembly, called.signature);
                _text(disassembly, core::text(", "));
                _text(disassembly, host_effect_name(called.effect));
                for (uint32_t at = 0; at < called.forms.count; at++)
                {
                    _text(disassembly, core::text(at == 0 ? ", forms " : ", "));
                    _unsigned(disassembly, called.forms.data[at]);
                }
                for (uint32_t at = 0; at < called.traps.count; at++)
                {
                    _text(disassembly, core::text(at == 0 ? ", traps " : ", "));
                    _host_trap_name(disassembly, called.traps.data[at]);
                }
                _text(disassembly, core::text("\n"));
            }
            for (uint32_t index = 0; index < host_trap_count(program); index++)
            {
                _text(disassembly, core::text("host trap "));
                _host_trap_name(disassembly, index);
                _text(disassembly, core::text("\n"));
            }
            // `callable main: forms 0, 2`, a function a host can call, its values' forms (03-2).
            for (uint32_t index = 0; index < callable_count(program); index++)
            {
                const callable_t entry = callable(program, index);
                _text(disassembly, core::text("callable "));
                disassembly->kept = disassembly->kept && core::append_escaped(disassembly->out, function(program, entry.function).name);
                for (uint32_t at = 0; at < entry.forms.count; at++)
                {
                    _text(disassembly, core::text(at == 0 ? ": forms " : ", "));
                    _unsigned(disassembly, entry.forms.data[at]);
                }
                _text(disassembly, core::text("\n"));
            }
            // `default of form 3 field 1: 100`, a value as a host constant's, in a struct a host may keep a value of
            // (03-3).
            for (uint32_t index = 0; index < type_default_count(program); index++)
            {
                const type_default_t row = type_default(program, index);
                _text(disassembly, core::text("default of form "));
                _unsigned(disassembly, row.form);
                _text(disassembly, core::text(" field "));
                _unsigned(disassembly, row.field);
                _text(disassembly, core::text(row.past ? ": past what a program holds" : ": "));
                if (!row.past)
                {
                    _unsigned(disassembly, row.value);
                }
                _text(disassembly, core::text("\n"));
            }
            _listing(disassembly);
        }

        bool disassemble(const program_t *program, const source::registry_t *registry, core::string_builder_t *out)
        {
            _disassembly_t disassembly = {.program = program, .registry = registry, .out = out, .kept = true};
            _records(&disassembly);
            bool decoded = true;
            for (uint32_t index = 0; index < function_count(program) && disassembly.kept && decoded; index++)
            {
                decoded = _function(&disassembly, index);
            }
            return disassembly.kept && decoded;
        }
    } // namespace bytecode
} // namespace pyco_script
