// bytecode/opcodes.cpp - the opcode table's rows (opcodes.inc), each row's code on its page, the types and traps, and
// the instruction encoding (bytecode.h). A row's code is its place among its page's rows in the table's order, worked
// out at compile time, so moving a row to the other page renumbers both pages and changes no handler.

#include "bytecode.h"

namespace pyco_script
{
    namespace bytecode
    {
        // ---- types --------------------------------------------------------------------------------------------------

        static const char *const TYPE_NAMES[] = {"bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64"};
        static_assert(PYCO_SCRIPT_COUNT_OF(TYPE_NAMES) == TYPE_COUNT, "a name for each type (AQ470's class)");

        core::string_view_t type_name(type_t type)
        {
            uint32_t index = static_cast<uint32_t>(type);
            return core::text(index < TYPE_COUNT ? TYPE_NAMES[index] : (type == type_t::address ? "address" : "?"));
        }

        core::scalar_kind_t scalar_kind(type_t type)
        {
            static_assert(static_cast<uint32_t>(core::scalar_kind_t::float64) == TYPE_COUNT - 1, "bytecode's types are core's kinds, in core's order");
            return static_cast<core::scalar_kind_t>(type);
        }

        bool is_integer(type_t type)
        {
            return is_scalar(type) && type != type_t::boolean && type != type_t::float32 && type != type_t::float64;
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
            case type_class_t::narrow_integer:
                return is_integer(type) && _width(type) <= 16;
            case type_class_t::narrow_signed:
                return is_signed(type) && _width(type) <= 16;
            case type_class_t::narrow_unsigned:
                return is_integer(type) && !is_signed(type) && _width(type) <= 16;
            case type_class_t::scalar:
                return is_scalar(type);
            case type_class_t::address:
                return type == type_t::address;
            default:
                // The classes of one type follow none, in the types' order.
                return static_cast<uint32_t>(type_class) - 1 == static_cast<uint32_t>(type);
            }
        }

        static const char *const CLASS_NAMES[] = {"none", "bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64", "integer", "signed integer", "unsigned integer", "integer or bool", "unsigned integer or bool", "integer of 8 or 16 bits", "signed integer of 8 or 16 bits", "unsigned integer of 8 or 16 bits", "scalar", "address"};
        static_assert(PYCO_SCRIPT_COUNT_OF(CLASS_NAMES) == static_cast<uint32_t>(type_class_t::address) + 1, "a name for each type class (AQ470's class)");

        core::string_view_t class_name(type_class_t type_class)
        {
            uint32_t index = static_cast<uint32_t>(type_class);
            return core::text(index < PYCO_SCRIPT_COUNT_OF(CLASS_NAMES) ? CLASS_NAMES[index] : "?");
        }

        // ---- traps --------------------------------------------------------------------------------------------------

        static const char *const TRAP_NAMES[] = {"none", "integer_overflow", "division_by_zero", "shift_out_of_range", "conversion_out_of_range", "assertion_failed", "budget_exhausted", "stack_overflow", "out_of_memory", "none_unwrapped", "failure_unwrapped", "index_out_of_bounds", "string_boundary", "array_empty", "empty_separator", "invalid_step", "negative_count", "empty_interface", "host_trap", "host_breach", "no_host"};
        static_assert(PYCO_SCRIPT_COUNT_OF(TRAP_NAMES) == TRAP_COUNT, "a name for each trap (AQ470's class)");

        core::string_view_t trap_name(trap_t trap)
        {
            uint32_t index = static_cast<uint32_t>(trap);
            return core::text(index < TRAP_COUNT ? TRAP_NAMES[index] : "?");
        }

        static const char *const HOST_EFFECT_NAMES[] = {"writes", "reads", "pure", "may_call_script", "event"};
        static_assert(PYCO_SCRIPT_COUNT_OF(HOST_EFFECT_NAMES) == HOST_EFFECT_COUNT, "a name for each effect of a host's function (AQ470's class)");

        core::string_view_t host_effect_name(host_effect_t effect)
        {
            uint32_t index = static_cast<uint32_t>(effect);
            return core::text(index < HOST_EFFECT_COUNT ? HOST_EFFECT_NAMES[index] : "?");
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
            PYCO_SCRIPT_ASSERT(false, "a scalar trap");
            return trap_t::none;
        }

        // ---- the table ----------------------------------------------------------------------------------------------

        static constexpr format_t FORMATS[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) format_t::format,
#include "opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
        };

        constexpr uint32_t OPCODE_COUNT = PYCO_SCRIPT_COUNT_OF(_PAGES);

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
            return format == format_t::ab || format == format_t::abc || format == format_t::abc_count || format == format_t::memory_copy || format == format_t::memory_constant || format == format_t::memory_zero ||
                   format == format_t::memory_compare || format == format_t::memory_field || format == format_t::memory_case || format == format_t::string_pair || format == format_t::string_join ||
                   format == format_t::string_compare || format == format_t::string_measure || format == format_t::string_at || format == format_t::string_slice || format == format_t::string_call ||
                   format == format_t::trap_message || format == format_t::array_record_at || format == format_t::array_record_put || format == format_t::array_record_push ||
                   format == format_t::array_record_pop || format == format_t::array_split || format == format_t::fixed_record_at || format == format_t::fixed_record_put || format == format_t::fixed_fill || format == format_t::fixed_record_fill ||
                   format == format_t::array_call || format == format_t::fixed_method || format == format_t::whole_method || format == format_t::array_insert || format == format_t::array_reserve ||
                   format == format_t::constant_address || format == format_t::element_at || format == format_t::optional_at || format == format_t::map_method || format == format_t::vector ||
                   format == format_t::math_call || format == format_t::integer_division || is_narrow(format) || format == format_t::function_make || format == format_t::function_make_captures ||
                   format == format_t::interface_make || format == format_t::interface_make_scalar;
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
                uint32_t page = static_cast<uint32_t>(_PAGES[index]);
                if (pages.counts[page] >= 256)
                {
                    pages.fits = false;
                    continue;
                }
                pages.rows[page][pages.counts[page]++] = static_cast<uint16_t>(index);
                pages.extended_fits = pages.extended_fits && (_PAGES[index] == page_t::primary || _extended_format(FORMATS[index]));
            }
            return pages;
        }

        static constexpr _pages_t LAYOUT = _layout();
        static_assert(LAYOUT.fits, "each page holds at most 256 opcodes (R3)");
        static_assert(LAYOUT.extended_fits, "an extended opcode is of a format the extended encoding has: ab, abc, abc_count or a memory row's");
        static_assert(_PAGES[static_cast<uint32_t>(opcode_t::extended)] == page_t::primary, "`extended` is a primary opcode");

        static const opcode_info_t OPCODES[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics)                                                                                              \
    {core::text(#name), format_t::format, page_t::page, code_of(opcode_t::name), type_class_t::result, type_class_t::operands, traps, _evaluations::evaluation != _evaluations::none, _evaluations::evaluation, \
     _kinds::kind, _kinds::other, writes_t::writes, core::text(semantics)},
#include "opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
        };

        const opcode_info_t &opcode_info(opcode_t opcode)
        {
            uint32_t index = static_cast<uint32_t>(opcode);
            PYCO_SCRIPT_ASSERT(index < OPCODE_COUNT, "an opcode");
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
            PYCO_SCRIPT_ASSERT(info.format != format_t::extended, "an instruction is of a row, never of `extended` itself");
            _fields_t fields = _fields(info.format, info.page);
            bool extended = info.page == page_t::extended;
            // An extended row is `extended`, its code in `c`; an immediate's load holds its widening there.
            uint8_t code = extended ? OPCODES[static_cast<uint32_t>(opcode_t::extended)].code : info.code;
            uint8_t above = info.format == format_t::a_type_immediate ? widening(static_cast<type_t>(instruction.b), instruction.word) : static_cast<uint8_t>(0);
            uint8_t c = extended ? info.code : (fields.c ? instruction.c : above);
            out[0] = _word(code, fields.a ? instruction.a : 0, fields.b ? instruction.b : 0, c);
            if (fields.words == 1)
            {
                return 1;
            }
            // A memory comparison's second word holds `c` and its record above it, `call_function`'s `d` and its
            // signature above it (006/01 R1); abc's and abcd's hold their byte alone.
            out[1] = fields.second_is_c ? (instruction.c | (instruction.word & fields.second & 0xFFFFFF00u)) : (fields.second_is_d ? (instruction.d | (instruction.word & fields.second & 0xFFFFFF00u)) : instruction.word);
            return 2;
        }

        vector_c_t vector_c_of(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::vector_scale:
            case opcode_t::vector_divide_scalar:
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_scalar_remainder:
                return vector_c_t::scalar;
            case opcode_t::vector_negate:
            case opcode_t::vector_absolute:
            case opcode_t::ivector_negate:
            case opcode_t::ivector_absolute:
            case opcode_t::vector_to_ivector:
            case opcode_t::ivector_to_vector:
            case opcode_t::swizzle_read:
            case opcode_t::swizzle_write:
            case opcode_t::matrix_resize: // its one source (08-2)
            case opcode_t::vector_normalize:
            case opcode_t::vector_length:
            case opcode_t::matrix_determinant: // its one matrix (09-4)
                return vector_c_t::none;
            default:
                return vector_c_t::address;
            }
        }

        uint32_t vector_sources_of(const instruction_t &instruction)
        {
            if (instruction.opcode == opcode_t::matrix_math)
            {
                uint32_t function = vector_function_of(instruction);
                return function < core::MATRIX_FUNCTION_COUNT && core::matrix_second_count(static_cast<core::matrix_function_t>(function)) != 0 ? 2 : 1;
            }
            if (instruction.opcode == opcode_t::vector_math)
            {
                uint32_t function = vector_function_of(instruction);
                return function < core::MATH_FUNCTION_COUNT ? core::math_operands(static_cast<core::math_function_t>(function)) : 1;
            }
            bool clamp = instruction.opcode == opcode_t::vector_clamp || instruction.opcode == opcode_t::ivector_clamp;
            return 1 + (vector_c_of(instruction.opcode) == vector_c_t::address ? 1 : 0) + (clamp ? 1 : 0);
        }

        uint32_t vector_source_registers(const instruction_t &instruction, uint8_t *sources)
        {
            bool math = instruction.opcode == opcode_t::vector_math || instruction.opcode == opcode_t::matrix_math;
            uint32_t taken = vector_sources_of(instruction);
            bool clamp = instruction.opcode == opcode_t::vector_clamp || instruction.opcode == opcode_t::ivector_clamp;
            uint32_t count = 0;
            sources[count++] = instruction.b;
            if (math ? taken >= 2 : vector_c_of(instruction.opcode) == vector_c_t::address)
            {
                sources[count++] = instruction.c;
            }
            if (clamp || (math && taken == 3))
            {
                sources[count++] = vector_d_of(instruction);
            }
            return count;
        }

        retains_t retained_of(const instruction_t &instruction)
        {
            switch (opcode_info(instruction.opcode).format)
            {
            // Rows of registers, branches and the frame's own fields: no place's bytes copied.
            case format_t::vector: // a vector's components, uncounted (plans/005-data 08 R1)
            case format_t::math_call:
            case format_t::integer_division:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            case format_t::abc:
            case format_t::abc_count:
            case format_t::abcd:
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::round_registers:
            case format_t::round_short:
            case format_t::round_array:
            case format_t::jump:
            case format_t::switch_table:
            case format_t::trap:
            case format_t::extended:
            case format_t::step:
            case format_t::inlined:
            case format_t::frame_load:
            case format_t::frame_store:
            case format_t::through_load:
            case format_t::through_store:
            case format_t::address_of:
            case format_t::frame_release:
            case format_t::memory_field:
            case format_t::case_load:
            case format_t::case_at:   // a reference made, for reading, as an element's
            case format_t::case_make: // from a scalar's register, no place at all
            case format_t::constant_address:
            case format_t::element_at: // a reference made, its binding the `writes` table's
            case format_t::optional_at:
            case format_t::return_values:
            case format_t::call: // by its parameters' modes (`_pin_uses`)
            case format_t::call_function: // likewise, by its signature's modes
            case format_t::member_call:   // likewise, by its member's (006/02 R6)
            case format_t::host_call:     // likewise, by its signature's (007-boundary 02)
                return retains_t::none;
            // An interface value made: b's record copied into its block, each count it holds retained, so b is no
            // place left holding a count it gave away; a scalar's register no place at all (006/02 R2).
            case format_t::interface_make:
                return retains_t::b;
            case format_t::interface_make_scalar:
                return retains_t::none;
            // A function value made: its function's index and its captures slot's address, no place's bytes copied; the
            // captures slot pinned by the verifier's walk (006/01 R5).
            case format_t::function_make:
            case format_t::function_make_captures:
                return retains_t::none;
            // A place zeroed, compared or filled from a constant: nothing of a referenced place's held; a program
            // constant is never pinned.
            case format_t::memory_zero:
            case format_t::memory_compare:
            case format_t::memory_constant:
                return retains_t::none;
            // `copy` retains b's slot; `move_record` moves it, b written (`writes`' a_moving_b), no count gained.
            case format_t::memory_copy:
                return instruction.opcode == opcode_t::copy ? retains_t::b : retains_t::none;
            // `make_case` copies b's payload into a's enum, `unpack_case` b's enum's payload out (AQ214); an enum's
            // union holds no referenced place (`field_offset` refuses an address into one), so `unpack_case`'s source
            // is never pinned, and it is listed as the copy it is.
            case format_t::memory_case:
                return retains_t::b;
            // A string's rows copy their bytes into storage of their own, gaining no count of the source (the VM's
            // `_join_text`, `_slice_text`, `_append_bytes`); a string's place is never on a chain.
            case format_t::string_pair:
            case format_t::string_join:
            case format_t::string_compare:
            case format_t::string_measure:
            case format_t::string_at:
            case format_t::string_slice:
            case format_t::string_call: // `text` reads b's value, a struct's among them, writing its text form
            case format_t::array_split: // its pieces new strings
            case format_t::trap_message: // its message's bytes copied, at the run's end
                return retains_t::none;
            // A scalar element's rows: a register's value, no place's.
            case format_t::array_measure:
            case format_t::array_at:
            case format_t::array_put:
            case format_t::array_push:
            case format_t::array_pop:
            case format_t::fixed_at:
            case format_t::fixed_put:
            case format_t::fixed_fill:
            case format_t::array_reserve:
                return retains_t::none;
            // A record element loaded out, or a record pushed, filled or inserted: the source's slot or element.
            case format_t::array_record_at:
            case format_t::fixed_record_at:
            case format_t::array_record_push:
            case format_t::fixed_record_fill:
                return retains_t::b;
            // A record element stored: a's slot, copied into b's array.
            case format_t::array_record_put:
            case format_t::fixed_record_put:
                return retains_t::a;
            // A record element popped is moved out, b written (a_and_b), no count gained.
            case format_t::array_record_pop:
                return retains_t::none;
            // A slice of an array shares its storage; a fixed array's slice copies its elements into a new array.
            case format_t::array_slice:
            case format_t::fixed_slice:
                return retains_t::b;
            case format_t::array_insert:
                return instruction.opcode == opcode_t::array_insert_record ? retains_t::b : retains_t::none;
            case format_t::array_call:
                return retained_of(array_method_of(instruction));
            // `fixed_reversed` copies b's elements into a's fixed array; the rest compare, sort or swap in place.
            case format_t::fixed_method:
                return instruction.opcode == opcode_t::fixed_reversed ? retains_t::b : retains_t::none;
            // A record filled with is copied into each element; the rest make numbers and vectors, which hold no count.
            case format_t::whole_method:
                return instruction.opcode == opcode_t::whole_fill_record ? retains_t::b : retains_t::none;
            // A map's rows (005/07): a lookup, `keys`, `values` and an entry's key or value copy out of b's map; an
            // insert copies its key and its value in, each a record's slot or a register (whose bits hold no place);
            // a removal moves its value out, b written; the rest read lengths, keys and positions.
            case format_t::map_at:
                switch (instruction.opcode)
                {
                case opcode_t::map_lookup:
                case opcode_t::map_key_at:
                case opcode_t::map_value_at:
                    return retains_t::b;
                case opcode_t::map_insert:
                    return retains_t::b_and_c;
                default:
                    return retains_t::none;
                }
            case format_t::map_method:
                switch (instruction.opcode)
                {
                case opcode_t::map_keys:
                case opcode_t::map_values:
                case opcode_t::map_key_at_record:
                case opcode_t::map_value_at_record:
                    return retains_t::b;
                default:
                    return retains_t::none;
                }
            }
            return retains_t::unlisted;
        }

        retains_t retained_of(array_method_t method)
        {
            switch (method)
            {
            case array_method_t::last:     // b's last element copied into a's `?T`
            case array_method_t::reversed: // b's elements copied into a's new array
                return retains_t::b;
            case array_method_t::remove:        // the element moved out, b written
            case array_method_t::remove_record: // the element moved into a's slot, b written
            case array_method_t::clear:
            case array_method_t::contains:
            case array_method_t::index_of:
            case array_method_t::sort:
            case array_method_t::swap:
            case array_method_t::sort_by: // its elements moved in place by its keys, which it only reads
                return retains_t::none;
            }
            return retains_t::unlisted;
        }

        uint32_t written_references(const instruction_t &instruction, uint8_t *registers)
        {
            switch (opcode_info(instruction.opcode).writes)
            {
            case writes_t::none:
                return 0;
            case writes_t::a:
                registers[0] = instruction.a;
                return 1;
            case writes_t::b:
                registers[0] = instruction.b;
                return 1;
            case writes_t::d:
                registers[0] = instruction.d;
                return 1;
            case writes_t::a_and_b:
            case writes_t::a_moving_b:
                registers[0] = instruction.a;
                registers[1] = instruction.b;
                return 2;
            case writes_t::built_in:
                if (built_in_writes(built_in_of(instruction)))
                {
                    return 0; // a register, `a`, and the strings it reads
                }
                registers[0] = instruction.a;
                return 1;
            case writes_t::method:
                switch (array_method_of(instruction))
                {
                case array_method_t::contains:
                    return 0;
                case array_method_t::remove:
                    registers[0] = instruction.b;
                    return 1;
                case array_method_t::remove_record:
                    registers[0] = instruction.b;
                    registers[1] = instruction.a;
                    return 2;
                case array_method_t::last:
                case array_method_t::clear:
                case array_method_t::index_of:
                case array_method_t::sort:
                case array_method_t::reversed:
                case array_method_t::swap:
                case array_method_t::sort_by:
                    registers[0] = instruction.a;
                    return 1;
                }
                // A method past the list writes through every register it may name, which the verifier refuses first.
                registers[0] = instruction.a;
                registers[1] = instruction.b;
                return 2;
            }
            return 0;
        }

        // A map row's registers (005/07, opcodes.inc): `a` written for a row giving a scalar (`map_next`, `map_length`,
        // `map_contains`, `map_find`, `map_key_at` and `map_value_at`), else read, a reference written through or not;
        // then b and c as the row reads them.
        static void _map_registers(const instruction_t &instruction, registers_t *registers)
        {
            opcode_t opcode = instruction.opcode;
            bool scalar = opcode == opcode_t::map_next || opcode == opcode_t::map_length || opcode == opcode_t::map_contains || opcode == opcode_t::map_find || opcode == opcode_t::map_key_at || opcode == opcode_t::map_value_at;
            if (scalar)
            {
                registers->writes[registers->write_count++] = instruction.a;
            }
            else
            {
                registers->reads[registers->read_count++] = instruction.a;
            }
            // `map_clear` and `map_own` (R7) read their map alone; `map_value_store` its map, a position and a value.
            bool alone = opcode == opcode_t::map_clear || opcode == opcode_t::map_own;
            if (!alone)
            {
                registers->reads[registers->read_count++] = instruction.b;
            }
            if (!alone && opcode != opcode_t::map_length && opcode != opcode_t::map_keys && opcode != opcode_t::map_values)
            {
                registers->reads[registers->read_count++] = instruction.c;
            }
        }

        void registers_of(const instruction_t &instruction, registers_t *registers)
        {
            registers->read_count = 0;
            registers->write_count = 0;
            registers->clobber = -1;
            switch (opcode_info(instruction.opcode).format)
            {
            case format_t::math_call:
            {
                // `a` written; b, c and d read as its function takes them, by its code (09 R17).
                registers->writes[registers->write_count++] = instruction.a;
                uint32_t function = math_function_of(instruction);
                uint32_t operands = function < core::MATH_FUNCTION_COUNT ? core::math_operands(static_cast<core::math_function_t>(function)) : 1;
                registers->reads[registers->read_count++] = instruction.b;
                if (operands >= 2)
                {
                    registers->reads[registers->read_count++] = instruction.c;
                }
                if (operands >= 3)
                {
                    registers->reads[registers->read_count++] = math_d_of(instruction);
                }
                break;
            }
            case format_t::integer_division:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::vector:
                // Its destination's address read, or `vector_equal`'s bool and `vector_dot`'s, `vector_length`'s and
                // `matrix_determinant`'s float32 written; its sources' addresses, a scalar form's value, a third
                // source's `d` and `matrix_math`'s scalar `d` read (plans/005-data 08 R23, 09 R6, 09-4).
                if (vector_writes_a(instruction.opcode))
                {
                    registers->writes[registers->write_count++] = instruction.a;
                }
                else
                {
                    registers->reads[registers->read_count++] = instruction.a;
                }
                {
                    // The sources by vector_source_registers, and a scalar form's value `c` beside them.
                    uint8_t sources[3] = {};
                    uint32_t count = vector_source_registers(instruction, sources);
                    for (uint32_t source = 0; source < count; source++)
                    {
                        registers->reads[registers->read_count++] = sources[source];
                    }
                    if (vector_c_of(instruction.opcode) == vector_c_t::scalar)
                    {
                        registers->reads[registers->read_count++] = instruction.c;
                    }
                    if (instruction.opcode == opcode_t::matrix_math && vector_function_of(instruction) < core::MATRIX_FUNCTION_COUNT &&
                        core::matrix_takes_scalar(static_cast<core::matrix_function_t>(vector_function_of(instruction))))
                    {
                        registers->reads[registers->read_count++] = vector_d_of(instruction); // the angle's or t's float32 (09-4)
                    }
                }
                break;
            case format_t::abcd:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                registers->reads[registers->read_count++] = instruction.d;
                break;
            case format_t::abc:
            case format_t::abc_count:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::constant_address:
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
            case format_t::round_registers:
            case format_t::round_array:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::round_short:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.a;
                break;
            case format_t::call:
            case format_t::host_call:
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
            case format_t::call_function:
                // As a call's, and `d`, its function value's reference, read after them; the captures' register a + b
                // is the window's, which the call clobbers (006/01 R1).
                for (uint32_t slot = 0; slot < instruction.b; slot++)
                {
                    registers->reads[registers->read_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                registers->reads[registers->read_count++] = instruction.d;
                for (uint32_t slot = 0; slot < instruction.c; slot++)
                {
                    registers->writes[registers->write_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                registers->clobber = instruction.a;
                break;
            case format_t::member_call:
                // As a call's, but register a, the receiver's, which the row writes before the callee reads it, so it
                // is no read; `d`, the interface slot's reference, read after the arguments (006/02 R6).
                for (uint32_t slot = 1; slot < instruction.b; slot++)
                {
                    registers->reads[registers->read_count++] = static_cast<uint8_t>(instruction.a + slot);
                }
                registers->reads[registers->read_count++] = instruction.d;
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
            case format_t::inlined:
            case format_t::trap:
            case format_t::extended:
            case format_t::frame_release:
                break;
            case format_t::frame_load:
            case format_t::address_of:
                registers->writes[registers->write_count++] = instruction.a;
                break;
            case format_t::frame_store:
            case format_t::memory_constant:
            case format_t::memory_zero:
            case format_t::function_make:
                registers->reads[registers->read_count++] = instruction.a;
                break;
            case format_t::through_load:
            case format_t::case_load:
            case format_t::case_at:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::case_make:
            case format_t::through_store:
            case format_t::memory_copy:
            case format_t::memory_case:
            case format_t::function_make_captures:
            case format_t::interface_make:
            case format_t::interface_make_scalar:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::memory_compare:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::memory_field:
            case format_t::optional_at:
            case format_t::string_measure:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::string_pair:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::string_join:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::string_compare:
            case format_t::string_at:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::string_slice:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = slice_first(instruction);
                registers->reads[registers->read_count++] = slice_last(instruction);
                break;
            case format_t::string_call:
                // `text` reads the string it appends to and its value (R27); a search writes its bool and reads its two
                // strings; `find` and `trim` read the slot they write whole, as a reference, and their strings.
                if (built_in_writes(built_in_of(instruction)))
                {
                    registers->writes[registers->write_count++] = instruction.a;
                }
                else
                {
                    registers->reads[registers->read_count++] = instruction.a;
                }
                registers->reads[registers->read_count++] = instruction.b;
                // A second string's reference, or `repeat`'s count and a padding's width and fill (R5); a parser's `T`
                // is no register (built_in_registers).
                if (built_in_registers(built_in_of(instruction)) >= 1)
                {
                    registers->reads[registers->read_count++] = built_in_third(instruction);
                }
                if (built_in_registers(built_in_of(instruction)) == 2)
                {
                    registers->reads[registers->read_count++] = built_in_fourth(instruction);
                }
                break;
            case format_t::trap_message:
                // `a` a trap, no register; `b` its message's reference (R28).
                registers->reads[registers->read_count++] = instruction.b;
                break;
            // Arrays (plans/005-data 06): a reference is read, the slot written through it or not.
            case format_t::array_measure:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::array_at:
            case format_t::fixed_at:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::element_at:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::array_put:
            case format_t::array_record_at:
            case format_t::array_record_put:
            case format_t::array_split:
            case format_t::fixed_put:
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::array_push:
            case format_t::array_record_push:
            case format_t::array_record_pop:
            case format_t::fixed_fill:
            case format_t::fixed_record_fill:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::array_pop:
                registers->writes[registers->write_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::array_slice:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = slice_first(instruction);
                registers->reads[registers->read_count++] = slice_last(instruction);
                break;
            case format_t::array_call:
            {
                // Each method's registers (array_method_t): a scalar's `remove` and `contains` write `a`; every other
                // register is read, a reference or a value.
                array_method_t method = array_method_of(instruction);
                if (method == array_method_t::remove || method == array_method_t::contains)
                {
                    registers->writes[registers->write_count++] = instruction.a;
                }
                else
                {
                    registers->reads[registers->read_count++] = instruction.a;
                }
                bool second = method != array_method_t::clear && method != array_method_t::sort;
                bool third = method == array_method_t::remove || method == array_method_t::remove_record || method == array_method_t::contains || method == array_method_t::index_of || method == array_method_t::swap;
                if (second)
                {
                    registers->reads[registers->read_count++] = instruction.b;
                }
                if (third)
                {
                    registers->reads[registers->read_count++] = array_method_third(instruction);
                }
                break;
            }
            case format_t::array_insert:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                break;
            case format_t::array_reserve:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::whole_method:
                // `whole_sum` writes `a`; the rest read it, a reference; b a reference, or `whole_fill`'s value.
                if (instruction.opcode == opcode_t::whole_sum)
                {
                    registers->writes[registers->write_count++] = instruction.a;
                }
                else
                {
                    registers->reads[registers->read_count++] = instruction.a;
                }
                registers->reads[registers->read_count++] = instruction.b;
                break;
            case format_t::fixed_method:
                // `fixed_contains` writes `a`; the rest read it; `sort` reads a alone, `reversed` a and b.
                if (instruction.opcode == opcode_t::fixed_contains)
                {
                    registers->writes[registers->write_count++] = instruction.a;
                }
                else
                {
                    registers->reads[registers->read_count++] = instruction.a;
                }
                if (instruction.opcode != opcode_t::fixed_sort)
                {
                    registers->reads[registers->read_count++] = instruction.b;
                }
                if (instruction.opcode != opcode_t::fixed_sort && instruction.opcode != opcode_t::fixed_reversed && instruction.opcode != opcode_t::fixed_sort_by)
                {
                    registers->reads[registers->read_count++] = instruction.c;
                }
                break;
            case format_t::fixed_slice:
                registers->reads[registers->read_count++] = instruction.a;
                registers->reads[registers->read_count++] = instruction.b;
                registers->reads[registers->read_count++] = instruction.c;
                registers->reads[registers->read_count++] = fixed_slice_end(instruction);
                break;
            case format_t::map_at:
            case format_t::map_method:
                _map_registers(instruction, registers);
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
            // Every bit no field holds is zero, and an immediate's widening its type's.
            const bool widens = opcode_info(opcode).format == format_t::a_type_immediate;
            uint32_t unused = (fields.a ? 0 : 0xFF00u) | (fields.b ? 0 : 0xFF0000u) | (fields.c || extended || widens ? 0 : 0xFF000000u);
            uint32_t second = fields.words == 2 ? code[at + 1] : 0;
            if ((first & unused) != 0 || (second & ~fields.second) != 0 || (widens && first >> 24 != widening(static_cast<type_t>(static_cast<uint8_t>(first >> 16)), second)))
            {
                return false;
            }
            *instruction = {
                .opcode = opcode,
                .a = static_cast<uint8_t>(first >> 8),
                .b = static_cast<uint8_t>(first >> 16),
                .c = fields.second_is_c ? static_cast<uint8_t>(second) : (extended || widens ? static_cast<uint8_t>(0) : static_cast<uint8_t>(first >> 24)),
                .d = fields.second_is_d ? static_cast<uint8_t>(second) : static_cast<uint8_t>(0),
                .word = fields.second_is_c || fields.second_is_d ? second & 0xFFFFFF00u : second,
            };
            *words = fields.words;
            return true;
        }

        uint64_t short_immediate(const instruction_t &instruction)
        {
            uint16_t bits = static_cast<uint16_t>(instruction.b | instruction.c << 8);
            const type_class_t operands = opcode_info(instruction.opcode).operands;
            if (operands == type_class_t::signed_integer || operands == type_class_t::int32)
            {
                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits)));
            }
            return bits;
        }
        core::string_view_t built_in_name(built_in_t built_in)
        {
            static const char *const NAMES[] = {"text", "contains", "starts_with", "ends_with", "find", "trim", "to_upper", "to_lower", "repeat", "join", "pad_left", "pad_right", "from_bytes", "to_bytes", "parse_int", "parse_float"};
            static_assert(PYCO_SCRIPT_COUNT_OF(NAMES) == BUILT_IN_COUNT, "a name for every built-in");
            uint32_t index = static_cast<uint32_t>(built_in);
            return index < BUILT_IN_COUNT ? core::text(NAMES[index]) : core::string_view_t{};
        }
    } // namespace bytecode
} // namespace pyco_script
