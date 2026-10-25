// bytecode/opcodes.cpp - the opcode table's rows (opcodes.inc), each row's code on its page, the types and traps, and
// the instruction encoding (bytecode.h). A row's code is its place among its page's rows in the table's order, worked
// out at compile time, so moving a row to the other page renumbers both pages and changes no handler.

#include "bytecode.h"

namespace pyco
{
    namespace bytecode
    {
        // ---- types --------------------------------------------------------------------------------------------------

        static const char *const TYPE_NAMES[TYPE_COUNT] = {"bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64"};

        core::string_view_t type_name(type_t type)
        {
            uint32_t index = static_cast<uint32_t>(type);
            return core::text(index < TYPE_COUNT ? TYPE_NAMES[index] : "?");
        }

        core::scalar_kind_t scalar_kind(type_t type)
        {
            static_assert(static_cast<uint32_t>(core::scalar_kind_t::float64) == TYPE_COUNT - 1, "bytecode's types are core's kinds, in core's order");
            return static_cast<core::scalar_kind_t>(type);
        }

        bool is_integer(type_t type)
        {
            return type != type_t::boolean && type != type_t::float32 && type != type_t::float64;
        }

        bool is_signed(type_t type)
        {
            return type == type_t::int8 || type == type_t::int16 || type == type_t::int32 || type == type_t::int64;
        }

        bool is_float(type_t type)
        {
            return type == type_t::float32 || type == type_t::float64;
        }

        static uint32_t _width(type_t type)
        {
            switch (type)
            {
            case type_t::boolean:
                return 1;
            case type_t::int8:
            case type_t::uint8:
                return 8;
            case type_t::int16:
            case type_t::uint16:
                return 16;
            case type_t::int32:
            case type_t::uint32:
            case type_t::float32:
                return 32;
            default:
                return 64;
            }
        }

        bool is_canonical(type_t type, uint64_t bits)
        {
            uint32_t width = _width(type);
            if (width == 64)
            {
                return true;
            }
            if (!is_signed(type))
            {
                return (bits >> width) == 0;
            }
            uint64_t mask = (1ull << width) - 1;
            uint64_t low = bits & mask;
            uint64_t extended = (low >> (width - 1)) != 0 ? (low | ~mask) : low;
            return bits == extended;
        }

        bool in_class(type_class_t type_class, type_t type)
        {
            switch (type_class)
            {
            case type_class_t::none:
                return false;
            case type_class_t::integer:
                return is_integer(type);
            case type_class_t::signed_integer:
                return is_signed(type);
            case type_class_t::unsigned_integer:
                return is_integer(type) && !is_signed(type);
            case type_class_t::integer_or_bool:
                return is_integer(type) || type == type_t::boolean;
            case type_class_t::unsigned_or_bool:
                return (is_integer(type) && !is_signed(type)) || type == type_t::boolean;
            case type_class_t::scalar:
                return true;
            default:
                // The classes of one type follow none, in the types' order.
                return static_cast<uint32_t>(type_class) - 1 == static_cast<uint32_t>(type);
            }
        }

        static const char *const CLASS_NAMES[] = {"none", "bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64", "integer", "signed integer", "unsigned integer", "integer or bool", "unsigned integer or bool", "scalar"};

        core::string_view_t class_name(type_class_t type_class)
        {
            uint32_t index = static_cast<uint32_t>(type_class);
            return core::text(index < PYCO_COUNT_OF(CLASS_NAMES) ? CLASS_NAMES[index] : "?");
        }

        // ---- traps --------------------------------------------------------------------------------------------------

        static const char *const TRAP_NAMES[TRAP_COUNT] = {"none", "integer_overflow", "division_by_zero", "shift_out_of_range", "conversion_out_of_range", "assertion_failed", "budget_exhausted", "stack_overflow"};

        core::string_view_t trap_name(trap_t trap)
        {
            uint32_t index = static_cast<uint32_t>(trap);
            return core::text(index < TRAP_COUNT ? TRAP_NAMES[index] : "?");
        }

        trap_t trap_of(core::scalar_trap_t trap)
        {
            switch (trap)
            {
            case core::scalar_trap_t::none:
                return trap_t::none;
            case core::scalar_trap_t::integer_overflow:
                return trap_t::integer_overflow;
            case core::scalar_trap_t::division_by_zero:
                return trap_t::division_by_zero;
            case core::scalar_trap_t::shift_out_of_range:
                return trap_t::shift_out_of_range;
            case core::scalar_trap_t::conversion_out_of_range:
                return trap_t::conversion_out_of_range;
            }
            PYCO_ASSERT(false, "a scalar trap");
            return trap_t::none;
        }

        // ---- the table ----------------------------------------------------------------------------------------------

        // The table's evaluation and kind columns name one of core's operations and kinds, or `none`, which is none.
        namespace _evaluations
        {
            using enum core::operation_t;
            constexpr core::operation_t none = static_cast<core::operation_t>(UINT32_MAX);
        } // namespace _evaluations

        namespace _kinds
        {
            using enum core::scalar_kind_t;
            constexpr core::scalar_kind_t none = static_cast<core::scalar_kind_t>(UINT32_MAX);
        } // namespace _kinds

        static constexpr page_t PAGES[] = {
#define PYCO_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, semantics) page_t::page,
#include "opcodes.inc"
#undef PYCO_OPCODE
        };

        static constexpr format_t FORMATS[] = {
#define PYCO_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, semantics) format_t::format,
#include "opcodes.inc"
#undef PYCO_OPCODE
        };

        constexpr uint32_t OPCODE_COUNT = PYCO_COUNT_OF(PAGES);

        // A row's code: how many rows of its page come before it.
        static constexpr uint8_t _code(opcode_t opcode)
        {
            uint32_t index = static_cast<uint32_t>(opcode);
            uint32_t code = 0;
            for (uint32_t earlier = 0; earlier < index; earlier++)
            {
                code += PAGES[earlier] == PAGES[index] ? 1 : 0;
            }
            return static_cast<uint8_t>(code);
        }

        // Each page's codes to their rows, and how many each page holds.
        struct _pages_t
        {
            uint16_t rows[2][256];
            uint32_t counts[2];
            bool fits;          // each page holds at most 256 rows
            bool extended_fits; // every extended row's format is one the encoding gives the extended page
        };

        static constexpr bool _extended_format(format_t format)
        {
            return format == format_t::ab || format == format_t::abc || format == format_t::abc_count;
        }

        static constexpr _pages_t _layout()
        {
            _pages_t pages = {};
            for (uint32_t page = 0; page < 2; page++)
            {
                for (uint32_t code = 0; code < 256; code++)
                {
                    pages.rows[page][code] = UINT16_MAX;
                }
            }
            pages.fits = true;
            pages.extended_fits = true;
            for (uint32_t index = 0; index < OPCODE_COUNT; index++)
            {
                uint32_t page = static_cast<uint32_t>(PAGES[index]);
                if (pages.counts[page] >= 256)
                {
                    pages.fits = false;
                    continue;
                }
                pages.rows[page][pages.counts[page]++] = static_cast<uint16_t>(index);
                pages.extended_fits = pages.extended_fits && (PAGES[index] == page_t::primary || _extended_format(FORMATS[index]));
            }
            return pages;
        }

        static constexpr _pages_t LAYOUT = _layout();
        static_assert(LAYOUT.fits, "each page holds at most 256 opcodes (R3)");
        static_assert(LAYOUT.extended_fits, "an extended opcode is of a format the extended encoding has: ab, abc or abc_count");
        static_assert(PAGES[static_cast<uint32_t>(opcode_t::extended)] == page_t::primary, "`extended` is a primary opcode");

        static const opcode_info_t OPCODES[] = {
#define PYCO_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, semantics)                                                                                                          \
    {core::text(#name), format_t::format, page_t::page, _code(opcode_t::name), type_class_t::result, type_class_t::operands, traps, _evaluations::evaluation != _evaluations::none, _evaluations::evaluation, \
     _kinds::kind, _kinds::other, core::text(semantics)},
#include "opcodes.inc"
#undef PYCO_OPCODE
        };

        const opcode_info_t &opcode_info(opcode_t opcode)
        {
            uint32_t index = static_cast<uint32_t>(opcode);
            PYCO_ASSERT(index < OPCODE_COUNT, "an opcode");
            return OPCODES[index];
        }

        uint32_t opcode_count()
        {
            return OPCODE_COUNT;
        }

        uint32_t page_count(page_t page)
        {
            return LAYOUT.counts[static_cast<uint32_t>(page)];
        }

        bool opcode_at(page_t page, uint8_t code, opcode_t *opcode)
        {
            uint16_t row = LAYOUT.rows[static_cast<uint32_t>(page)][code];
            if (row == UINT16_MAX)
            {
                return false;
            }
            *opcode = static_cast<opcode_t>(row);
            return true;
        }

        // ---- instructions -------------------------------------------------------------------------------------------

        // What an instruction's words hold, by its format and page, in this one place: which of the bytes `a`, `b` and
        // `c` are fields, how many words it takes, and which bits of the second word a field holds. Every other bit is
        // zero, which decoding requires, so an instruction has one encoding and a stray bit is refused, not ignored.
        struct _fields_t
        {
            bool a;
            bool b;
            bool c;           // an extended row's `c` byte is its code, which is no field of the row's
            uint32_t words;   // 1, or 2 with a second word
            uint32_t second;  // the second word's bits a field holds
            bool second_is_c; // the second word's low byte is `c`: an extended row's third register
            bool second_is_d; // the second word's low byte is `d`: abcd's fourth register
        };

        static _fields_t _fields(format_t format, page_t page)
        {
            switch (format)
            {
            case format_t::abc:
            case format_t::abc_count:
                if (page == page_t::extended)
                {
                    return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFF, .second_is_c = true, .second_is_d = false};
                }
                return {.a = true, .b = true, .c = true, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::abcd:
                return {.a = true, .b = true, .c = true, .words = 2, .second = 0xFF, .second_is_c = false, .second_is_d = true};
            case format_t::ab:
            case format_t::return_values:
                return {.a = true, .b = true, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::ab_immediate:
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::branch_short:
            case format_t::call:
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::switch_table:
                return {.a = true, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::jump:
                return {.a = false, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::trap:
                return {.a = true, .b = false, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::step:
            case format_t::extended:
                return {.a = false, .b = false, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            }
            return {};
        }

        static _fields_t _fields_of(opcode_t opcode)
        {
            const opcode_info_t &info = opcode_info(opcode);
            return _fields(info.format, info.page);
        }

        uint32_t instruction_words(opcode_t opcode)
        {
            return _fields_of(opcode).words;
        }

        static uint32_t _word(uint8_t code, uint8_t a, uint8_t b, uint8_t c)
        {
            return static_cast<uint32_t>(code) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(b) << 16 | static_cast<uint32_t>(c) << 24;
        }

        uint32_t encode(const instruction_t &instruction, uint32_t *out)
        {
            const opcode_info_t &info = opcode_info(instruction.opcode);
            PYCO_ASSERT(info.format != format_t::extended, "an instruction is of a row, never of `extended` itself");
            _fields_t fields = _fields(info.format, info.page);
            bool extended = info.page == page_t::extended;
            // An extended row is `extended`, its code in `c`.
            uint8_t code = extended ? OPCODES[static_cast<uint32_t>(opcode_t::extended)].code : info.code;
            uint8_t c = extended ? info.code : (fields.c ? instruction.c : 0);
            out[0] = _word(code, fields.a ? instruction.a : 0, fields.b ? instruction.b : 0, c);
            if (fields.words == 1)
            {
                return 1;
            }
            out[1] = fields.second_is_c ? instruction.c : (fields.second_is_d ? instruction.d : instruction.word);
            return 2;
        }

        void registers_of(const instruction_t &instruction, registers_t *registers)
        {
            registers->read_count = 0;
            registers->write_count = 0;
            registers->clobber = -1;
            switch (opcode_info(instruction.opcode).format)
            {
            case format_t::abcd:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                registers->reads[registers->read_count++] = instruction.d;
                break;
            case format_t::abc:
            case format_t::abc_count:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::ab:
            case format_t::ab_immediate:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
                registers->writes[registers->write_count++] = instruction.a;
                break;
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::switch_table:
                registers->reads[registers->read_count++] = instruction.a;
                break;
            case format_t::call:
                for (uint32_t slot = 0; slot < instruction.b; slot++)
                {
                    registers->reads[registers->read_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                for (uint32_t slot = 0; slot < instruction.c; slot++)
                {
                    registers->writes[registers->write_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                registers->clobber = instruction.a;
                break;
            case format_t::return_values:
                for (uint32_t slot = 0; slot < instruction.b; slot++)
                {
                    registers->reads[registers->read_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                break;
            case format_t::jump:
            case format_t::step:
            case format_t::trap:
            case format_t::extended:
                break;
            }
        }

        bool decode(const uint32_t *code, uint32_t count, uint32_t at, instruction_t *instruction, uint32_t *words)
        {
            if (at >= count)
            {
                return false;
            }
            uint32_t first = code[at];
            opcode_t opcode = opcode_t::extended;
            if (!opcode_at(page_t::primary, static_cast<uint8_t>(first), &opcode))
            {
                return false;
            }
            bool extended = opcode == opcode_t::extended;
            if (extended && !opcode_at(page_t::extended, static_cast<uint8_t>(first >> 24), &opcode))
            {
                return false;
            }
            _fields_t fields = _fields_of(opcode);
            if (fields.words > count - at)
            {
                return false;
            }
            // Every bit no field holds is zero.
            uint32_t unused = (fields.a ? 0 : 0xFF00u) | (fields.b ? 0 : 0xFF0000u) | (fields.c || extended ? 0 : 0xFF000000u);
            uint32_t second = fields.words == 2 ? code[at + 1] : 0;
            if ((first & unused) != 0 || (second & ~fields.second) != 0)
            {
                return false;
            }
            *instruction = {
                .opcode = opcode,
                .a = static_cast<uint8_t>(first >> 8),
                .b = static_cast<uint8_t>(first >> 16),
                .c = fields.second_is_c ? static_cast<uint8_t>(second) : (extended ? static_cast<uint8_t>(0) : static_cast<uint8_t>(first >> 24)),
                .d = fields.second_is_d ? static_cast<uint8_t>(second) : static_cast<uint8_t>(0),
                .word = fields.second_is_c || fields.second_is_d ? 0 : second,
            };
            *words = fields.words;
            return true;
        }

        uint64_t short_immediate(const instruction_t &instruction)
        {
            uint16_t bits = static_cast<uint16_t>(instruction.b | instruction.c << 8);
            if (opcode_info(instruction.opcode).operands == type_class_t::signed_integer)
            {
                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits)));
            }
            return bits;
        }

        uint64_t extend(type_t type, uint32_t word)
        {
            if (is_signed(type))
            {
                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(word)));
            }
            return word;
        }
    } // namespace bytecode
} // namespace pyco
