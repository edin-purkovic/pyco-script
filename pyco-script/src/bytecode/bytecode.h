#pragma once
// bytecode/bytecode.h - Pyco Script's bytecode (plans/003 07, 08): the opcode table, the instruction encoding, the
// program that functions run from, and the verifier, which holds a program to what the VM assumes. It is on the runtime
// side of the boundary (V1), building on core and source alone, so a runtime-only library holds no IR and no compiler;
// the compiler's codegen/ only calls the builder and the verifier here, and stage 09's VM runs what the verifier
// accepts.
//
// - **Registers** are 64-bit slots holding canonical bits (R2): a signed integer sign-extended, an unsigned one and a
//   bool zero-extended, a float32's bits in the low 32 and zeros above, a float64's bits. They carry no tags (D5): each
//   opcode fixes its operands' types, or a class of types it serves on canonical bits (R1). A function has 255
//   registers for its values, and the 256th is the parallel moves' temporary.
// - **An instruction** is one 32-bit word, `opcode | a << 8 | b << 16 | c << 24`, or two, the second holding an
//   immediate, a branch offset, a constant's, a table's or a function's index, or a fourth register (R3). An opcode of
//   the extended page is the primary `extended` with its code in `c`, a third register then in the second word.
// - **A program** is one immutable block (R6) in D18's sections, which the M8 file format writes as they are, shared
//   across threads (D8): its functions, their signatures' types, constant pools, code, jump tables, names, the
//   functions a host can call sorted by name for a binary search, and the optional debug info that maps an instruction
//   to its source range (R7, D18). Every function has a name, a root module's its own and any other's qualified by its
//   module's path (`physics.queries.raycast`), but a host finds only the root module's (20's entry points).

#include "../core/atomic.h"
#include "../source/source.h"

namespace pyco_script
{
    struct host_call_t; // a call of the host's while its function runs (vm.h)

    namespace bytecode
    {
        // ---- types --------------------------------------------------------------------------------------------------

        // The types a register holds in M3, in core's order (core::scalar_kind_t).
        enum class type_t : uint8_t
        {
            boolean = 0,
            int8,
            int16,
            int32,
            int64,
            uint8,
            uint16,
            uint32,
            uint64,
            float32,
            float64,
            address, // a struct parameter's or result's register: the address of a slot (plans/005-data 01 R5, R17)
        };

        // The scalar types, which every table by type counts; `address` is no scalar, and no row's type.
        constexpr uint32_t TYPE_COUNT = static_cast<uint32_t>(type_t::float64) + 1;

        constexpr bool is_scalar(type_t type)
        {
            return static_cast<uint32_t>(type) < TYPE_COUNT;
        }

        core::string_view_t type_name(type_t type); // as 03 writes it: "int32"
        core::scalar_kind_t scalar_kind(type_t type);
        bool is_integer(type_t type);
        bool is_float(type_t type);

        constexpr bool is_signed(type_t type)
        {
            return type == type_t::int8 || type == type_t::int16 || type == type_t::int32 || type == type_t::int64;
        }

        // Whether `bits` are canonical for `type`, as a register holds them.
        bool is_canonical(type_t type, uint64_t bits);

        // The type an opcode's register has, or the class of types one opcode serves (R1).
        enum class type_class_t : uint8_t
        {
            none = 0, // no register
            boolean,
            int8,
            int16,
            int32,
            int64,
            uint8,
            uint16,
            uint32,
            uint64,
            float32,
            float64,
            integer,          // any integer type
            signed_integer,   // any signed integer type
            unsigned_integer, // any unsigned integer type
            integer_or_bool,  // any integer type, or bool: equality
            unsigned_or_bool, // any unsigned integer type, or bool: equality with a zero-extended immediate
            narrow_integer,   // an integer type of 8 or 16 bits, which the row's second word names, as the next two
            narrow_signed,    // int8 or int16
            narrow_unsigned,  // uint8 or uint16
            scalar,           // any type: a move, and a load, whose type its `b` names
            address,          // a reference: a slot's address, which only `address_of` and an address parameter make
        };

        // Whether a register of `type` is one of the class.
        bool in_class(type_class_t type_class, type_t type);
        core::string_view_t class_name(type_class_t type_class);

        // ---- traps --------------------------------------------------------------------------------------------------

        // Every trap an instruction may raise in M3: 03's four, 04's `assertion_failed`, and the limits' three, a
        // call's room among them (plans/003 09 R2), as the IR names them (ir::trap_t), which a case holds to each
        // other.
        enum class trap_t : uint8_t
        {
            none = 0,
            integer_overflow,
            division_by_zero,
            shift_out_of_range,
            conversion_out_of_range,
            assertion_failed,
            budget_exhausted,
            stack_overflow,
            out_of_memory, // a call whose frame the host's allocator gives no room for (09 R2)
            none_unwrapped,    // `must` of an empty optional (08, plans/005-data 04 R11)
            failure_unwrapped, // `must` of a failed result (08)
            index_out_of_bounds, // a string's `byte(i)` or slice outside it (10, plans/005-data 05), an array's (09, 06)
            string_boundary,     // a string's slice whose end falls inside a character's bytes (10)
            array_empty,         // `pop()` of an empty array (09, plans/005-data 06 R16)
            empty_separator,     // `split("")` (10, plans/005-data 06 R16)
            invalid_step,        // a `for` whose `by` step is zero when the loop starts (09, plans/005-data 06 R13)
            negative_count,      // `reserve(count)` below 0 (09, plans/005-data 06-2c)
            // A member called on a zero interface slot (plans/006-abstraction 02 R4): no source program makes one
            // until host memory holds interface values (M5), but a trap half way and a forged program do.
            empty_interface,
            // A host's function called (plans/007-boundary 02): one of its own traps, which the context names; a
            // promise of its declaration it broke (T7), which ends the entry with a status of its own; and a call where
            // no host is, which the compile-time program's run alone meets (B8).
            host_trap,
            host_breach,
            no_host,
        };

        constexpr uint32_t TRAP_COUNT = static_cast<uint32_t>(trap_t::no_host) + 1;

        constexpr uint32_t trap_bit(trap_t trap)
        {
            return 1u << static_cast<uint32_t>(trap);
        }

        constexpr uint32_t TRAP_INTEGER_OVERFLOW = trap_bit(trap_t::integer_overflow);
        constexpr uint32_t TRAP_DIVISION_BY_ZERO = trap_bit(trap_t::division_by_zero);
        constexpr uint32_t TRAP_SHIFT_OUT_OF_RANGE = trap_bit(trap_t::shift_out_of_range);
        constexpr uint32_t TRAP_CONVERSION_OUT_OF_RANGE = trap_bit(trap_t::conversion_out_of_range);
        constexpr uint32_t TRAP_ASSERTION_FAILED = trap_bit(trap_t::assertion_failed);
        constexpr uint32_t TRAP_BUDGET_EXHAUSTED = trap_bit(trap_t::budget_exhausted);
        constexpr uint32_t TRAP_STACK_OVERFLOW = trap_bit(trap_t::stack_overflow);
        constexpr uint32_t TRAP_OUT_OF_MEMORY = trap_bit(trap_t::out_of_memory);
        constexpr uint32_t TRAP_NONE_UNWRAPPED = trap_bit(trap_t::none_unwrapped);
        constexpr uint32_t TRAP_FAILURE_UNWRAPPED = trap_bit(trap_t::failure_unwrapped);
        constexpr uint32_t TRAP_INDEX_OUT_OF_BOUNDS = trap_bit(trap_t::index_out_of_bounds);
        constexpr uint32_t TRAP_STRING_BOUNDARY = trap_bit(trap_t::string_boundary);
        constexpr uint32_t TRAP_ARRAY_EMPTY = trap_bit(trap_t::array_empty);
        constexpr uint32_t TRAP_EMPTY_SEPARATOR = trap_bit(trap_t::empty_separator);
        constexpr uint32_t TRAP_INVALID_STEP = trap_bit(trap_t::invalid_step);
        constexpr uint32_t TRAP_NEGATIVE_COUNT = trap_bit(trap_t::negative_count);
        constexpr uint32_t TRAP_EMPTY_INTERFACE = trap_bit(trap_t::empty_interface);
        constexpr uint32_t TRAP_HOST_TRAP = trap_bit(trap_t::host_trap);
        constexpr uint32_t TRAP_HOST_BREACH = trap_bit(trap_t::host_breach);
        constexpr uint32_t TRAP_NO_HOST = trap_bit(trap_t::no_host);

        core::string_view_t trap_name(trap_t trap); // as 03 writes it: "integer_overflow"
        // The trap core's evaluator reports, as bytecode names it.
        trap_t trap_of(core::scalar_trap_t trap);

        // ---- the opcode table (opcodes.inc) -------------------------------------------------------------------------

        // How an instruction's words hold its operands. `a` is the first word's second byte, `b` its third and `c` its
        // fourth; a second word, where the format has one, follows.
        enum class format_t : uint8_t
        {
            abc,                     // a written; b and c read
            abc_count,               // a written; b read, and c a count of any integer type
            abcd,                    // a written; b, c and d read, d the second word's low byte
            ab,                      // a written; b read
            ab_immediate,            // a written; b read; the second word an immediate of the type, by its extension
            a_type_immediate,        // a written, of the type b names; the second word an immediate, by its extension
            a_type_constant,         // a written, of the type b names; the second word a constant's index in the pool
            branch_registers,        // a and b read; the second word an offset, taken when the comparison holds
            branch_registers_unless, // a and b read; the second word an offset, taken when the comparison does not hold
            branch_short,            // a read; b and c a 16-bit immediate, b its low byte; the second word an offset
            branch_bool,             // a read, a bool; the second word an offset, taken when it is true
            branch_bool_unless,      // a read, a bool; the second word an offset, taken when it is false
            round_registers,         // a read and written, b read; the second word a `step`'s offset (008/01 C1)
            round_short,             // a read and written; b and c a 16-bit immediate; the second word as above
            round_array,             // a read and written, b an array's reference read; the second word as above
            jump,                    // the second word an offset
            switch_table,            // a read, the selector; the second word a jump table's index
            call,                    // a the window's start; b arguments, c results; the second word a function
            call_function,           // as `call`; the second word's low byte `d` a reference to a function value's slot,
                                     // the signature's index above it (plans/006-abstraction 01 R1)
            host_call,               // as `call`; the second word a host function's index (plans/007-boundary 02 B2)
            function_make,           // extended: a a mutable reference read, a function value's slot; the second word
                                     // a function's index
            function_make_captures,  // extended: as function_make, and b a reference read, the captures' slot
            member_call,             // as `call`, b counting register a, the receiver's, which the row writes; the second
                                     // word's low byte `d` a reference to an interface slot, the member's index in the
                                     // next, its signature's in the upper 16 bits (plans/006-abstraction 02 R1, R6)
            interface_make,          // extended: a a mutable reference written, an interface slot; b a reference read,
                                     // the held record's slot; the second word a method table's index (02 R1, R2)
            interface_make_scalar,   // extended: as interface_make, b a register read, the held scalar
            return_values,           // b registers from a
            step,                    // nothing
            inlined,                 // a calls counted, the deepest b levels past the frame, from the second word's on
            trap,                    // a the trap_t raised
            extended,                // c the extended page's code; the row's own format says the rest
            // Memory (plans/005-data 01 R4, R17): a frame's memory at a byte offset in the second word, or a slot
            // through a reference register; a record's index the second word's upper 24 bits, above `c`'s byte or
            // zeros.
            frame_load,      // a written, of the type b names; the second word an offset in the frame's memory
            frame_store,     // a read, of the type b names; the second word an offset in the frame's memory
            through_load,    // a written, of the type c names; b a reference read; the second word an offset in its slot
            through_store,   // a read, of the type c names; b a mutable reference read; the second word an offset
            address_of,      // a written, a reference; the second word a memory slot's offset in the frame's memory
            frame_release,   // a counted slot's record above the code's byte, its offset in the frame's memory the
                             // second word (plans/007-boundary 07-8)
            memory_copy,     // extended: a a mutable reference, b a reference, read; the record above the low byte
            memory_constant, // extended: a a mutable reference, read; the second word a struct constant's index
            memory_zero,     // extended: a a mutable reference, read; the record above the low byte
            memory_compare,  // extended: a written, a bool; b and c references read, c the low byte; the record above it
            memory_field,    // extended: a written, a reference; b a reference read; the second word an offset in b's record
            memory_case,     // extended: a a mutable reference, b a reference, read; a payload record above the low byte
                             // (plans/005-data 03 R9, C6): one slot an enum's, the other its case's payload's
            // A case whose payload has no slot (plans/008-speed 02 S15); a case's number is a byte in each.
            case_load, // a written, of the type c names; b a reference read; the second word `case_load_word`'s
            case_at,   // a written, a reference; b a reference read, an enum's; c the payload's offset in it; the
                       // case the second word's low byte, its payload's record above it
            case_make, // a a mutable reference, an enum's; b read, of its payload's one scalar's type; c
                       // `case_make_layout`'s; the case the second word's low byte, and above it the enum's size, or
                       // its record where it counts anything
            // Strings (plans/005-data 05 R6, R21): each reference a string's, a record of kind `string`, which the
            // verifier holds; an int32 register an offset, a length or a code point.
            string_pair,    // extended: a a mutable reference, b a reference, read
            string_join,    // extended: a a mutable reference, b and c references, read, c the second word's low byte
            string_compare, // extended: a written, a bool; b and c references read, c the low byte; the condition above it
            string_measure, // extended: a written, an int32; b a reference read
            string_at,      // extended: a written, of the row's type; b a reference read; c an int32 read, the low byte
            string_slice,   // extended: a a mutable reference, b a reference, read; the second word the first offset's
                            // register, the last's above it, then 1 above that for `..=` and 1 above that for offsets
                            // of an unsigned type (R24: one integer type, any)
            // The built-in call (plans/005-data 05 R6, R27): the second word's low byte the built-in, and the rest as
            // that built-in reads it: `text` a format's index above it.
            string_call, // extended: as its built-in says (built_in_info)
            // A trap with a message (plans/005-data 05 R28): `a` the trap_t raised, `b` a reference to the string slot
            // its failing path made, read.
            trap_message, // extended: a the trap, b a reference read
            // Dynamic arrays (plans/005-data 06 R1, R4, R5, R7): each array reference an array slot's, a record of kind
            // `array`, which the verifier holds; an index a register of any integer type, its canonical bits compared
            // in full against the length; no element's address in any register (R4). A scalar row names its element's
            // type, a record row its element's record above the second word's low byte.
            array_measure,      // a written, an int32; b a reference read
            array_at,           // a written, of the element's type; b a reference read; c an index; the second word the type
            array_put,          // a read, of the element's type; b a mutable reference read; c an index; the second word the type
            array_push,         // a a mutable reference read; b read, of the element's type; c the type
            array_pop,          // a written, of the element's type; b a mutable reference read; c the type
            array_slice,        // a a mutable reference, b a reference, read; the second word the first index's register,
                                // the last's above it, then 1 above that for `..=` and 1 above that for indexes of an
                                // unsigned type (R24: one integer type, any)
            array_record_at,    // extended: a a mutable reference, the element's slot; b a reference read; the second
                                // word's low byte `c`, the index; the element's record above it
            array_record_put,   // extended: a a reference read, the element's slot; b a mutable reference read; `c` and
                                // the record as array_record_at's
            array_record_push,  // extended: a a mutable reference read; b a reference read, the element's slot; the record
                                // above the second word's low byte
            array_record_pop,   // extended: a a mutable reference, the element's slot; b a mutable reference read; the
                                // record as array_record_push's
            array_split,        // extended: a a mutable reference, a []string's slot; b and c references read, strings, c
                                // the second word's low byte; the string's record above it
            // Fixed arrays (005/06 R2, R35): each fixed reference a fixed array record's, which the verifier holds;
            // an index as an array's. Each as its array row is, but the fills.
            // Each names the fixed array's record above the second word's low byte, whose length bounds an index and
            // whose one field is the element's type.
            fixed_at,         // a written, of the element's type; b a reference read; c an index; the low byte the type
            fixed_put,        // a read, of the element's type; b a mutable reference read; c an index; the low byte the type
            fixed_record_at,  // extended: a a mutable reference, the element's slot; b a reference read; the second word's
                              // low byte `c`, the index
            fixed_record_put, // extended: a a reference read, the element's slot; b a mutable reference read; `c` as
                              // fixed_record_at's
            fixed_fill,        // extended: a a mutable reference read, the fixed array; b read, of the element's type; the
                               // type in the second word's low byte
            fixed_record_fill, // extended: a a mutable reference read, the fixed array; b a reference read, the element's
                              // slot
            array_call,        // extended: 09's other methods on a dynamic array (005/06-2c), its method the second
                               // word's low byte, `c` the byte above it; each register by the method (array_method_t)
            array_insert,      // extended: a a mutable reference read, the array; b the value (a register of the type,
                               // or a reference read, the record's slot); the second word's low byte `c`, the index;
                               // the element's type, or its record, above it
            array_reserve,     // extended: a a mutable reference read, the array; b the count, of any integer type; the
                               // second word's low byte RESERVE_UNSIGNED or 0, the element's type or record above it
            fixed_method,      // extended: a fixed array's five methods, a row each (R7): a and b, `c` the second word's
                               // low byte, the fixed array's record above it, each register by the row
            whole_method,      // extended: a method over a whole array, fixed array or span (008/06 V7): a and b; the
                               // second word's low byte a scalar element's type for `whole_sum` and `whole_fill`, 0 for
                               // the rest; the collection's record above it
            fixed_slice,       // a a mutable reference, the `[]T` made; b a reference read, the fixed array; c the first
                               // index; the second word's low byte the end's register; each index's bits a uint64
                               // (005/06-2b-b, AQ184: codegen gives `..=`'s end and an index's sign in them)
            element_at,        // extended: a written, a reference to an element of b's array or fixed array, mutable for
                               // a row `_mutable`; b a reference read, mutable for one; the second word's low byte `c`,
                               // the index; the element's record above it (plans/005-data 06 R4, R43)
            optional_at,       // extended: a written, a mutable reference to the value of b's optional; b a mutable
                               // reference read; the optional's record above the second word's low byte, which is zero
                               // (plans/006-abstraction 05, AQ626)
            constant_address,  // extended: a written, a reference to a program constant's place, read-only; the second
                               // word its index (005/06 R41, 006/05 R16): the place holds the constant as a slot of its
                               // record would, and no row writes it or moves from it
            // Maps (plans/005-data 07 R1): each map reference a map slot's, a record of kind `map`, which the verifier
            // holds; a key or a value a register of its scalar type, or a reference read to a slot of its record. Each
            // names the map's record above the second word's low byte, whose fields are its key's and value's types.
            map_at,     // a, b and c by its row: `map_lookup` a a mutable reference, the `?V` written whole, b a reference
                        // read, the map, c the key; `map_insert` a a mutable reference read, the map, b the key, c the
                        // value; `map_next` a written, an int32, b a reference read, the map, c an int32 read;
                        // `map_key_at` and `map_value_at` a written, b a reference read, the map, c an int32 read; the
                        // second word's low byte the scalar type `map_key_at` or `map_value_at` writes, else 0
            map_method, // extended: a and b by its row, the second word's low byte `c`, the map's record above it
            // A vector's operation (plans/005-data 08 R19, R23), each operand by its row: `a` and `b` and the second
            // word's low byte `c` its destination's and its sources' addresses (`vector_equal`'s `a` a bool written,
            // a scalar form's `c` a value of the component's type, `c` zero where the row takes none); n, its vectors'
            // component count, in the next byte; then clamp's high bounds' address `d`, or a swizzle's lanes, two bits
            // each, with their count in the fourth byte.
            vector,
            // 21's `math` (plans/005-data 09 R17), each extended, its registers by its code, which the verifier holds:
            // `math_call` a written, of the row's float type; b, then the second word's low byte `c` and its second
            // byte `d`, read as the function takes them, each it does not take zero; the function
            // (core::math_function_t) the third byte. `integer_division` a written; b and the second word's low byte
            // `c` read, of one integer type; the function (core::integer_division_t) the second byte, the integer kind
            // (scalar_kind_t) the third, which the operands' and the result's type is.
            math_call,
            integer_division,
            // The rows of 8 and 16 bits (plans/008-speed 01 L1), each extended: `a` written, of the type the second
            // word's third byte names; `b` read, of that type; then `c`, the low byte, of that type too or a count of
            // any integer type, or an immediate of the type in the low 16 bits. Every other bit is zero (narrow_bits).
            narrow_abc,
            narrow_abc_count,
            narrow_ab,
            narrow_ab_immediate,
        };

        // `load_case`'s second word: the case, where its enum lies in b's record, by 4, since a tag is a uint32, and
        // where the field lies in the enum.
        struct case_load_t
        {
            uint32_t which;
            uint32_t place;
            uint32_t field;
        };
        constexpr uint32_t CASES_IN_ROW = 256;
        constexpr bool has_case_load_word(const case_load_t &row)
        {
            return row.which < CASES_IN_ROW && row.place % 4 == 0 && row.place / 4 < 4096 && row.field < 4096;
        }
        constexpr uint32_t case_load_word(const case_load_t &row)
        {
            return row.which | row.place / 4 << 8 | row.field << 20;
        }
        constexpr case_load_t case_load_of(uint32_t word)
        {
            return {.which = word & 0xFF, .place = (word >> 8 & 0xFFF) * 4, .field = word >> 20};
        }

        // `make_case_of`'s `c`: what its handler needs of the enum's layout. The scalar's type, the low four bits;
        // where the payload begins, 4, 8 or 16, by 4 in the next three, or 0 for an optional's `some`, whose value
        // begins it and whose presence comes right after; and the top one where the enum counts anything, so what stood
        // there is let go of by its record.
        constexpr uint8_t CASE_MAKE_COUNTS = 0x80;
        static_assert(TYPE_COUNT <= 16, "a scalar's type in four bits");
        constexpr uint8_t case_make_layout(uint32_t payload, type_t type, bool counts)
        {
            return static_cast<uint8_t>(static_cast<uint32_t>(type) | payload / 4 << 4 | (counts ? CASE_MAKE_COUNTS : 0));
        }

        // The zeros that `case_address` gives where the tag is another case's: the largest payload that has them.
        constexpr uint32_t NOTHING_BYTES = 256;

        constexpr bool is_narrow(format_t format)
        {
            return format == format_t::narrow_abc || format == format_t::narrow_abc_count || format == format_t::narrow_ab || format == format_t::narrow_ab_immediate;
        }

        // The bits of the second word that a narrow format's fields hold, which the verifier holds it to.
        constexpr uint32_t narrow_bits(format_t format)
        {
            return format == format_t::narrow_ab ? 0x00FF0000u : format == format_t::narrow_ab_immediate ? 0x00FFFFFFu : 0x00FF00FFu;
        }

        enum class page_t : uint8_t
        {
            primary = 0,
            extended,
        };

        // What a row does through the references it takes, the opcode table's `writes` (plans/005-data 06 R41): the
        // registers it writes through or moves from, each of which must hold a mutable reference, so no program
        // constant's; it only reads through every other reference it takes.
        enum class writes_t : uint8_t
        {
            none,       // it writes through no reference
            a,          // through a
            b,          // through b
            a_and_b,    // through a and b: a record pop's slot and its array
            a_moving_b, // through a, and b left zero: a move (005/05 R3)
            built_in,   // through a, unless its built-in writes a register (`built_in_writes`)
            method,     // by its method: through b for `remove`, through b and a for a record's, else through a but
                        // for `contains`
            d,          // through d: a `mutable` member call's interface slot, its block made its own (006/02 R6)
        };

        enum class opcode_t : uint16_t
        {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) name,
#include "opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
        };

        struct opcode_info_t
        {
            core::string_view_t name; // as the disassembler writes it
            format_t format;
            page_t page;
            uint8_t code; // its byte on its page, in the table's order
            type_class_t result;
            type_class_t operands;
            uint32_t traps; // TRAP_* bits
            bool evaluated; // core's evaluator computes it, as `evaluation` of `kind` and `other`
            core::operation_t evaluation;
            core::scalar_kind_t kind;
            core::scalar_kind_t other;
            writes_t writes;
            core::string_view_t semantics;
        };

        const opcode_info_t &opcode_info(opcode_t opcode);

        // Each row's page, in the table's order, and a row's code on its page: how many rows of its page come before it
        // (R3). Both are known at compile time, so the VM's dispatch tables are built from the table, and its switch's
        // cases are a row's code (plans/003 09 R1).
        constexpr page_t _PAGES[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) page_t::page,
#include "opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
        };

        constexpr uint8_t code_of(opcode_t opcode)
        {
            uint32_t index = static_cast<uint32_t>(opcode);
            uint32_t code = 0;
            for (uint32_t earlier = 0; earlier < index; earlier++)
            {
                code += _PAGES[earlier] == _PAGES[index] ? 1 : 0;
            }
            return static_cast<uint8_t>(code);
        }

        // A row's code as a constant of the build (AQ413): where the VM compares an instruction's code with a row's,
        // `code_of` is folded here, never a loop over `_PAGES` at run time, which release left unfolded in each fixed
        // method row (a 369-turn loop before its work).
        template <opcode_t opcode>
        inline constexpr uint8_t CODE = code_of(opcode);

        // The table's evaluation and kind columns name one of core's operations and kinds, or `none`, which is none, as
        // the table's expansions read them: opcode_info()'s and the VM's handlers'.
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

        uint32_t opcode_count();
        // The rows on a page, each a code from 0 on, the primary page's `extended` included.
        uint32_t page_count(page_t page);
        // The opcode of a page's code; false for a code no row has.
        bool opcode_at(page_t page, uint8_t code, opcode_t *opcode);

        // ---- instructions (opcodes.cpp) -----------------------------------------------------------------------------

        // An instruction, decoded: its registers and its second word, as its format reads them. `word` is an
        // immediate's 32 bits, an offset's (as two's complement), or an index; `d` is abcd's fourth register. A
        // memory row's record is `word >> 8` (record_of), its low byte `c` or zero.
        struct instruction_t
        {
            opcode_t opcode;
            uint8_t a;
            uint8_t b;
            uint8_t c;
            uint8_t d;
            uint32_t word;
        };

        // A `call_function`'s signature (plans/006-abstraction 01 R1): the second word's upper 24 bits, `d` below them.
        constexpr uint32_t signature_of(const instruction_t &instruction)
        {
            return instruction.word >> 8;
        }

        // A member call's member and its signature (plans/006-abstraction 02 R6, the auditor's ruling of 2026-11-23):
        // the second word is `d` in its low byte, the member's index among its interface's members in the next, and
        // the member's signature's index, without the receiver, in the upper 16 bits. Every interface's members'
        // signatures take the signature table's first entries, so each is under MEMBER_SIGNATURES_MAXIMUM unless the
        // program's interfaces hold more distinct ones, which is a limit at the definition; and an interface holds at
        // most MEMBERS_MAXIMUM members, the next limit there.
        constexpr uint32_t MEMBERS_MAXIMUM = 256;
        constexpr uint32_t MEMBER_SIGNATURES_MAXIMUM = 65536;

        constexpr uint32_t member_of(const instruction_t &instruction)
        {
            return (instruction.word >> 8) & 0xFF;
        }

        constexpr uint32_t member_signature_of(const instruction_t &instruction)
        {
            return instruction.word >> 16;
        }

        // A memory row's record: the second word's upper 24 bits (plans/005-data 01 R17).
        constexpr uint32_t record_of(const instruction_t &instruction)
        {
            return instruction.word >> 8;
        }

        // The record of the slot `release` lets go of (07-8): the first word's three bytes above its code.
        constexpr uint32_t released_record(const instruction_t &instruction)
        {
            return uint32_t{instruction.a} | uint32_t{instruction.b} << 8 | uint32_t{instruction.c} << 16;
        }

        // The scalar type `map_key_at` and `map_value_at` write (005/07): the second word's low byte.
        constexpr uint8_t map_part_type(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word);
        }

        // A scalar array row's element type (plans/005-data 06 R7): `array_load`'s and `array_store`'s the second
        // word's low byte, `array_push`'s and `array_pop`'s `c`.
        constexpr uint8_t element_type_of(const instruction_t &instruction)
        {
            return instruction.opcode == opcode_t::array_push || instruction.opcode == opcode_t::array_pop ? instruction.c : static_cast<uint8_t>(instruction.word);
        }

        // A string comparison's condition (plans/005-data 05 R6): the second word above its low byte. `==` and `!=`
        // are `equal_records`', a string compared by its bytes as any field is.
        enum class string_condition_t : uint8_t
        {
            less = 0,
            less_equal,
            greater,
            greater_equal,
        };

        constexpr uint32_t STRING_CONDITION_COUNT = static_cast<uint32_t>(string_condition_t::greater_equal) + 1;

        constexpr string_condition_t condition_of(const instruction_t &instruction)
        {
            return static_cast<string_condition_t>(instruction.word >> 8);
        }

        // A slice's offsets' registers, whether its last is in it, and whether they are of an unsigned type (plans/
        // 005-data 06 R24: a slice's bounds are a range's, of any one integer type): the second word's low byte, the
        // next, bit 16 and bit 17, every bit above them zero.
        constexpr uint8_t slice_first(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word);
        }

        constexpr uint8_t slice_last(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 8);
        }

        // An `array_call` row's method (005/06-2c), its second word's low byte, and each method's registers: `last` a
        // the `?T` slot, b the array, its `?T`'s record above the method byte (an empty array has no header to tell
        // it); `remove` a the element (a scalar's register written, its type in the second word's third byte), b the
        // array, c the index, `remove_record` a the element's slot; `clear` and `sort` a the array; `contains` a its
        // bool written, b the array, c the value (a register, or a record's slot); `index_of` a the `?int32` slot, b
        // the array, c the value; `reversed` a the destination array, b the array; `swap` a the array, b and c the
        // indexes. `insert` and `reserve` are rows of their own, carrying their element (ruled at 06-2c).
        enum class array_method_t : uint8_t
        {
            last = 0,
            remove,
            remove_record,
            clear,
            contains,
            index_of,
            sort,
            reversed,
            swap,
            sort_by, // a the array, b a reference to its keys' array, of its length (plans/006-abstraction 01 R13)
        };

        constexpr uint32_t ARRAY_METHOD_COUNT = static_cast<uint32_t>(array_method_t::sort_by) + 1;

        constexpr array_method_t array_method_of(const instruction_t &instruction)
        {
            return static_cast<array_method_t>(instruction.word & 0xFF);
        }

        // An `array_call` row's `c`: the second word's second byte.
        constexpr uint8_t array_method_third(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 8);
        }

        // A scalar `remove`'s element type, which it writes `a` with: the second word's third byte, every other
        // method's zero.
        constexpr uint8_t array_method_type(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 16);
        }

        // `last`'s `?T` record: the second word above its method byte.
        constexpr uint32_t array_method_record(const instruction_t &instruction)
        {
            return instruction.word >> 8;
        }

        // An `array_insert`'s or an `array_reserve`'s element (005/06-2c): the type of a scalar row, the record of a
        // record row, the second word above its low byte (`insert`'s `c`, `reserve`'s flags).
        constexpr uint32_t grown_element_of(const instruction_t &instruction)
        {
            return instruction.word >> 8;
        }

        // `reserve`'s count is of an unsigned type (its low byte's flag), so its bits are a uint64's: a count of any
        // integer type is read in full, below 0 `negative_count`, past R1's bound `out_of_memory` (005/06-2c).
        constexpr uint32_t RESERVE_UNSIGNED = 1;

        constexpr bool reserve_unsigned(const instruction_t &instruction)
        {
            return (instruction.word & RESERVE_UNSIGNED) != 0;
        }

        // A fixed array's slice's end register (005/06-2b-b): the second word's low byte, its record above it.
        constexpr uint8_t fixed_slice_end(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word);
        }

        constexpr bool slice_inclusive(const instruction_t &instruction)
        {
            return ((instruction.word >> 16) & 1) != 0;
        }

        constexpr bool slice_unsigned(const instruction_t &instruction)
        {
            return ((instruction.word >> 17) & 1) != 0;
        }

        constexpr uint32_t SLICE_INCLUSIVE = 1u << 16;
        constexpr uint32_t SLICE_UNSIGNED = 1u << 17;

        // The built-in functions a `string_call` row calls (plans/005-data 05 R6, R27), its second word's low byte,
        // each reading the rest of the word as its own and every bit it does not read zero:
        //
        //   text         a: a mutable reference to a string, appended to; b: its form's value; above: a format's index
        //   contains     a: a bool written; b and c: references to strings, c the second word's second byte
        //   starts_with  as `contains`
        //   ends_with    as `contains`
        //   find         a: a mutable reference to a `?int32`, written whole; b and c as `contains`'
        //   trim         a: a mutable reference to a string, written whole; b: a reference to a string
        //
        // 22's `strings` functions (plans/005-data 10 R5), core::strings_function_t's order after `trim`, each writing
        // `a` whole through a mutable reference and reading its sources through references, a scalar from a register:
        //
        //   to_upper     a: a string; b: a reference to a string
        //   to_lower     as `to_upper`
        //   repeat       a, b as `to_upper`; c: the count's int32 register, the second word's second byte
        //   join         a: a string; b: a reference to a []string; c: a reference to the separator's string
        //   pad_left     a, b as `to_upper`; c: the width's int32 register; d: the fill's, the third byte
        //   pad_right    as `pad_left`
        //   from_bytes   a: a `?string`; b: a reference to a []uint8
        //   to_bytes     a: a []uint8; b: a reference to a string
        //   parse_int    a: a `?T`; b: a reference to a string; T: an integer type_t, the second word's second byte
        //   parse_float  as `parse_int`, T `float32` or `float64`
        enum class built_in_t : uint8_t
        {
            text = 0,
            contains,
            starts_with,
            ends_with,
            find,
            trim,
            to_upper,
            to_lower,
            repeat,
            join,
            pad_left,
            pad_right,
            from_bytes,
            to_bytes,
            parse_int,
            parse_float,
        };

        constexpr uint32_t BUILT_IN_COUNT = static_cast<uint32_t>(built_in_t::parse_float) + 1;

        // A built-in's name, as the disassembler and the coverage run's counts write it: "trim", "pad_left".
        core::string_view_t built_in_name(built_in_t built_in);

        // The built-in of a `strings` function, and the function of a built-in that is one (R5).
        constexpr uint32_t BUILT_IN_STRINGS_FIRST = static_cast<uint32_t>(built_in_t::to_upper);

        constexpr bool is_strings_built_in(built_in_t built_in)
        {
            return static_cast<uint32_t>(built_in) >= BUILT_IN_STRINGS_FIRST && static_cast<uint32_t>(built_in) < BUILT_IN_COUNT;
        }

        constexpr core::strings_function_t strings_function_of(built_in_t built_in)
        {
            return static_cast<core::strings_function_t>(static_cast<uint32_t>(built_in) - BUILT_IN_STRINGS_FIRST);
        }

        constexpr built_in_t strings_built_in(core::strings_function_t function)
        {
            return static_cast<built_in_t>(static_cast<uint32_t>(function) + BUILT_IN_STRINGS_FIRST);
        }

        static_assert(BUILT_IN_COUNT - BUILT_IN_STRINGS_FIRST == core::STRINGS_FUNCTION_COUNT, "a built-in for each strings function, in its order");

        // A vector row's operands (plans/005-data 08 R23): its vectors' component count n, the second word's second
        // byte; clamp's high bounds' register `d`, the third; a swizzle's lanes, two bits each, in the third, and their
        // count in the fourth. What `c` is, an address, a scalar or nothing, is the row's (vector_c_of).
        constexpr uint32_t vector_count_of(const instruction_t &instruction)
        {
            return (instruction.word >> 8) & 0xFF;
        }

        constexpr uint8_t vector_d_of(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 16);
        }

        constexpr uint32_t swizzle_lanes_of(const instruction_t &instruction)
        {
            return (instruction.word >> 16) & 0xFF;
        }

        constexpr uint32_t swizzle_count_of(const instruction_t &instruction)
        {
            return instruction.word >> 24;
        }

        // A `math_call` row's function (core::math_function_t) and its `d`, and an `integer_division` row's function
        // (core::integer_division_t) and kind (plans/005-data 09 R17), by their bytes of the second word.
        constexpr uint32_t math_function_of(const instruction_t &instruction)
        {
            return (instruction.word >> 16) & 0xFF;
        }

        constexpr uint8_t math_d_of(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 8);
        }

        constexpr uint32_t division_function_of(const instruction_t &instruction)
        {
            return (instruction.word >> 8) & 0xFF;
        }

        constexpr uint32_t division_kind_of(const instruction_t &instruction)
        {
            return (instruction.word >> 16) & 0xFF;
        }

        // A narrow row's type (type_t), by its byte of the second word, and that word's byte for a type; and an
        // immediate's value, its low 16 bits as the type extends them.
        constexpr uint8_t narrow_type_of(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 16);
        }

        constexpr uint32_t narrow_word(type_t type)
        {
            return static_cast<uint32_t>(type) << 16;
        }

        constexpr uint64_t narrow_immediate(type_t type, uint32_t word)
        {
            uint16_t bits = static_cast<uint16_t>(word);
            return is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits))) : bits;
        }

        // An `integer_division` row's traps by its function (09 R17, R5): `div_floor`'s and `div_euclid`'s both, the
        // remainders' division_by_zero alone, so the IR's operation and the row it runs as trap alike (G3). An unsigned
        // kind's quotient can't overflow either, which is a narrower set at run time; the IR's operations hold the set
        // over every type they take, as 03's `/` does, so the set is by the function alone.
        constexpr uint32_t division_traps(uint32_t function)
        {
            return (function & 1) != 0 ? TRAP_DIVISION_BY_ZERO : TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO;
        }

        // `vector_math`'s function (core::math_function_t, plans/005-data 09 R6), the fourth byte; `matrix_math`'s and
        // `matrix_determinant`'s (core::matrix_function_t, 09-4) the same byte.
        constexpr uint32_t vector_function_of(const instruction_t &instruction)
        {
            return instruction.word >> 24;
        }

        // How many vectors a row's sources are: `vector_math`'s by its function, 1 to 3, and `matrix_math`'s, 1 or 2
        // (`slerp`'s); any other's by its `c` and clamp's `d`. A function code past the routine's is the verifier's to
        // refuse, and counts one here.
        uint32_t vector_sources_of(const instruction_t &instruction);

        // A vector row's source addresses in order, into `sources`, how many given: b, then c and d as the row takes
        // them (`vector_math`'s by its function's code, clamp's d). A scalar form's `c` is a value, no address, and
        // no source here. Every walk of a vector row's operands reads them so, never by its opcode alone (AQ306).
        uint32_t vector_source_registers(const instruction_t &instruction, uint8_t *sources);

        // Whether a vector row writes a value to `a` (`vector_equal`'s bool, `vector_dot`'s, `vector_length`'s,
        // `vector_distance`'s and `matrix_determinant`'s float32), its sources b and c alone; every other's `a` is its
        // destination's address, read.
        constexpr bool vector_writes_a(opcode_t opcode)
        {
            return opcode == opcode_t::vector_equal || opcode == opcode_t::vector_dot || opcode == opcode_t::vector_length || opcode == opcode_t::vector_distance ||
                   opcode == opcode_t::matrix_determinant;
        }

        enum class vector_c_t : uint8_t
        {
            none,    // `c` zero: a unary row, a conversion or a swizzle
            address, // a vector's address: a binary row, clamp's low bounds, `vector_equal`'s right side
            scalar,  // a value of the component's type: a scalar form's
        };
        vector_c_t vector_c_of(opcode_t opcode);

        constexpr built_in_t built_in_of(const instruction_t &instruction)
        {
            return static_cast<built_in_t>(instruction.word & 0xFF);
        }

        // Whether a built-in writes a value into `a`: the three that answer whether one string holds another.
        constexpr bool built_in_writes(built_in_t built_in)
        {
            return built_in == built_in_t::contains || built_in == built_in_t::starts_with || built_in == built_in_t::ends_with;
        }

        // A built-in's third register, `c`: the second word's second byte, for those that read two strings, and
        // `repeat`'s count's and a padding's width's register.
        constexpr uint8_t built_in_third(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 8);
        }

        // Whether a built-in's `c` is a reference to a string (a search's, `find`'s, `join`'s separator) rather than a
        // register of a value (`repeat`'s count, a padding's width).
        constexpr bool built_in_third_is_reference(built_in_t built_in)
        {
            return built_in == built_in_t::contains || built_in == built_in_t::starts_with || built_in == built_in_t::ends_with || built_in == built_in_t::find || built_in == built_in_t::join;
        }

        // A padding's fill's register, `d`: the second word's third byte.
        constexpr uint8_t built_in_fourth(const instruction_t &instruction)
        {
            return static_cast<uint8_t>(instruction.word >> 16);
        }

        // A parser's `T`, its result's scalar type_t: the second word's second byte (10-2).
        constexpr uint32_t built_in_type_of(const instruction_t &instruction)
        {
            return (instruction.word >> 8) & 0xFF;
        }

        // How many of a built-in's second word's bytes past its code it reads: `text` all three (its format), a search
        // and `find`, `repeat` and `join` one (`c`), a padding two (`c` and `d`), a parser one (its `T`), and `trim`
        // and the rest none; every other bit is zero.
        constexpr uint32_t built_in_bytes(built_in_t built_in)
        {
            switch (built_in)
            {
            case built_in_t::text:
                return 3;
            case built_in_t::contains:
            case built_in_t::starts_with:
            case built_in_t::ends_with:
            case built_in_t::find:
            case built_in_t::repeat:
            case built_in_t::join:
            case built_in_t::parse_int:
            case built_in_t::parse_float:
                return 1;
            case built_in_t::pad_left:
            case built_in_t::pad_right:
                return 2;
            case built_in_t::trim:
            case built_in_t::to_upper:
            case built_in_t::to_lower:
            case built_in_t::from_bytes:
            case built_in_t::to_bytes:
                return 0;
            }
            return 0;
        }

        // How many of those bytes are registers, `c` and then `d`: `text`'s format and a parser's `T` are none, so
        // every walk of a built-in's registers reads this, never built_in_bytes.
        constexpr uint32_t built_in_registers(built_in_t built_in)
        {
            return built_in == built_in_t::text || built_in == built_in_t::parse_int || built_in == built_in_t::parse_float ? 0 : built_in_bytes(built_in);
        }

        // A `text` row's format: the second word's upper 24 bits.
        constexpr uint32_t text_format_of(const instruction_t &instruction)
        {
            return instruction.word >> 8;
        }

        // How many words an instruction of `opcode` takes: 1, or 2 with a second word.
        uint32_t instruction_words(opcode_t opcode);
        // Writes the instruction's words into `out`, which has room for 2, and gives how many it wrote.
        uint32_t encode(const instruction_t &instruction, uint32_t *out);
        // The instruction at `at` of `code`'s `count` words, and its length in words. False when the words there are no
        // instruction: a code no row of its page has, or one cut short by the end.
        bool decode(const uint32_t *code, uint32_t count, uint32_t at, instruction_t *instruction, uint32_t *words);

        // A jump's or a branch's target: its offset counts words from the instruction's end.
        inline int64_t target_of(uint32_t at, uint32_t words, uint32_t word)
        {
            return static_cast<int64_t>(at) + words + static_cast<int32_t>(word);
        }

        // A short immediate's value, as the opcode's class extends it: sign extension for the signed types, zero
        // extension for the rest.
        uint64_t short_immediate(const instruction_t &instruction);
        // An immediate's value as a type extends it, from 32 bits.
        constexpr uint64_t extend(type_t type, uint32_t word)
        {
            return is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(word))) : word;
        }
        // What stands above an immediate's 32 bits as its type extends it, all ones or none: `load_immediate` holds it
        // in its first word's highest byte (plans/008-speed 04 U12), so a run widens the value by no type. The encoder
        // works it out and the decoder holds it to this, and no instruction names it.
        constexpr uint8_t widening(type_t type, uint32_t word)
        {
            return static_cast<uint8_t>(extend(type, word) >> 56);
        }

        // Whether a row takes the immediate: a remainder's asks nothing of its divisor (plans/008-speed 04 U12), where
        // 0 would trap, and the least value's quotient by -1 doesn't fit; nor a shift's of its count, and a mask is one
        // of any integer's type (U13).
        constexpr bool takes_immediate(opcode_t opcode, uint32_t word)
        {
            switch (opcode)
            {
            case opcode_t::remainder_immediate_int32:
                return word != 0 && word != UINT32_MAX;
            case opcode_t::shift_right_immediate_uint32:
                return word < 32;
            case opcode_t::bit_and_immediate:
                return word <= INT32_MAX;
            default:
                return true;
            }
        }

        // What an instruction's words hold, by its format and page, in this one place: which of the bytes `a`, `b` and
        // `c` are fields, how many words it takes, and which bits of the second word a field holds. Every other bit is
        // zero, which decoding requires, so an instruction has one encoding and a stray bit is refused, not ignored.
        // The encoder and decoder read it, and the VM's handlers at compile time (plans/003 09 R1).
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

        constexpr _fields_t _fields(format_t format, page_t page)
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
            case format_t::vector:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::math_call:
            case format_t::integer_division:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0x00FFFFFFu, .second_is_c = true, .second_is_d = false};
            case format_t::ab:
            case format_t::return_values:
                return {.a = true, .b = true, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::ab_immediate:
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::round_registers:
            case format_t::round_array:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::branch_short:
            case format_t::round_short:
            case format_t::call:
            case format_t::host_call:
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::call_function:
                // `d` in the low byte, the signature above it (006/01 R1).
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = true};
            case format_t::function_make:
                return {.a = true, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::function_make_captures:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::member_call:
                // `d` in the low byte, the member above it (006/02 R6).
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = true};
            case format_t::interface_make:
            case format_t::interface_make_scalar:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::switch_table:
                return {.a = true, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::jump:
                return {.a = false, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::trap:
                return {.a = true, .b = false, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::inlined:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::step:
            case format_t::extended:
                return {.a = false, .b = false, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::frame_load:
            case format_t::frame_store:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::through_load:
            case format_t::through_store:
            case format_t::case_load:
            case format_t::case_at:
            case format_t::case_make:
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::frame_release:
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::address_of:
            case format_t::memory_constant:
            case format_t::constant_address:
                return {.a = true, .b = false, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::element_at:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::memory_copy:
            case format_t::memory_case:
            case format_t::optional_at:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFFFFFF00u, .second_is_c = false, .second_is_d = false};
            case format_t::memory_zero:
                return {.a = true, .b = false, .c = false, .words = 2, .second = 0xFFFFFF00u, .second_is_c = false, .second_is_d = false};
            case format_t::memory_compare:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::memory_field:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::string_pair:
            case format_t::string_measure:
                return {.a = true, .b = true, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::string_join:
            case format_t::string_at:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFF, .second_is_c = true, .second_is_d = false};
            case format_t::string_compare:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFFFF, .second_is_c = true, .second_is_d = false};
            case format_t::string_slice:
                // Its bounds' registers, `..=`'s bit and the unsigned bit (R24).
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0x3FFFF, .second_is_c = false, .second_is_d = false};
            case format_t::string_call:
                // Every bit a field's, as its built-in reads them; the verifier holds the bits that built-in leaves
                // zero.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::trap_message:
                return {.a = true, .b = true, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::array_measure:
                return {.a = true, .b = true, .c = false, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::array_at:
            case format_t::array_put:
                return {.a = true, .b = true, .c = true, .words = 2, .second = 0xFF, .second_is_c = false, .second_is_d = false};
            case format_t::array_push:
            case format_t::array_pop:
                return {.a = true, .b = true, .c = true, .words = 1, .second = 0, .second_is_c = false, .second_is_d = false};
            case format_t::array_slice:
                // Its bounds' registers, `..=`'s bit and the unsigned bit (R24).
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0x3FFFF, .second_is_c = false, .second_is_d = false};
            case format_t::array_record_at:
            case format_t::array_record_put:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::array_record_push:
            case format_t::array_record_pop:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFFFFFF00u, .second_is_c = false, .second_is_d = false};
            case format_t::array_split:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::fixed_at:
            case format_t::fixed_put:
                // The element's type, and the fixed array's record above it.
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::fixed_fill:
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::fixed_record_fill:
                return {.a = true, .b = true, .c = false, .words = 2, .second = 0xFFFFFF00u, .second_is_c = false, .second_is_d = false};
            case format_t::array_call:
                // Its method, then `c` and a scalar `remove`'s element type, or `last`'s `?T` record.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::array_insert:
                // `c`, and the element's type or record above it.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::array_reserve:
                // Its flags in the low byte, the element's type or record above it.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::fixed_method:
                // `c`, and the fixed array's record above it, as fixed_record_at's.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            case format_t::whole_method:
                // A scalar element's type or 0, and the collection's record above it.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::fixed_slice:
                // The end's register, and the fixed array's record above it.
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::map_at:
                // The map's record above the low byte, a scalar key's or value's type or 0.
                return {.a = true, .b = true, .c = true, .words = 2, .second = UINT32_MAX, .second_is_c = false, .second_is_d = false};
            case format_t::map_method:
                // `c`, and the map's record above it, as fixed_method's.
                return {.a = true, .b = true, .c = false, .words = 2, .second = UINT32_MAX, .second_is_c = true, .second_is_d = false};
            }
            return {};
        }

        // ---- limits -------------------------------------------------------------------------------------------------

        // What the encoding bounds (R9): a register is a byte, values keep to the first 255, and one register is kept
        // for the parallel moves' temporary, the one past the highest a function uses, so at most the 256th (R13); a
        // call's argument and result counts are bytes too, and a branch's offset is 32 bits of words.
        constexpr uint32_t FRAME_REGISTERS_MAXIMUM = 256;
        constexpr uint32_t VALUE_REGISTERS_MAXIMUM = 255;     // E9909's number
        constexpr uint8_t TEMPORARY_REGISTER = 255;           // the highest the temporary can be
        constexpr uint32_t PARAMETERS_MAXIMUM = 255;          // E9910's: parameters
        constexpr uint32_t RESULTS_MAXIMUM = 255;             // E9910's: results, write-backs included
        constexpr uint32_t FUNCTION_WORDS_MAXIMUM = 1u << 30; // E9912's: within an offset's reach both ways

        // Whether a function of `words` words is within E9912's limit, as the builder checks each instruction.
        constexpr bool function_fits(uint64_t words)
        {
            return words <= FUNCTION_WORDS_MAXIMUM;
        }

        // A program's block is at most this many bytes, since its sections' offsets are 32 bits (D18's files hold them
        // so). Functions within their own limits can pass it together, so it is a limit of its own, which codegen
        // reports at the program's level (07-2).
        constexpr uint64_t PROGRAM_BYTES_MAXIMUM = UINT32_MAX;

        // The registers an instruction reads, in its operands' order, and those it writes, as its format says (R1),
        // the per-operand rules stage 08's verifier reads and codegen's structural check holds its notes to. A call
        // reads its arguments from its window and writes its results there, and every register from its window up is
        // its callee's (`clobber`); a return reads its values.
        struct registers_t
        {
            uint8_t reads[FRAME_REGISTERS_MAXIMUM];
            uint32_t read_count;
            uint8_t writes[FRAME_REGISTERS_MAXIMUM];
            uint32_t write_count;
            int32_t clobber; // a call's window, or -1
        };

        void registers_of(const instruction_t &instruction, registers_t *registers);

        // The registers an instruction writes through or moves from, by its row's `writes` (R41), into `registers`,
        // at most two; their count.
        uint32_t written_references(const instruction_t &instruction, uint8_t *registers);

        // What a row retains of the places its references name (005/06 R43, AQ209, AQ214): the register whose place's
        // bytes it copies into another place, so that every counted word among them, an array's storage among them,
        // gains a count; or none. A closed table by format with no default, a format's rows told apart where they
        // differ, every format of the table listed, so a format added unlisted is a build's error; `unlisted` only
        // for an opcode or an array method past the tables, which the tests hold no row gives. A call's references
        // are by their parameters' modes, not here. The IR's `touch_of` gives `copies` to each form that selects a row
        // retaining here, which a case holds both ways.
        enum class retains_t : uint8_t
        {
            none = 0,
            a,
            b,
            b_and_c, // `map_insert`: each of its key and its value that is a record's slot (005/07)
            unlisted,
        };

        retains_t retained_of(const instruction_t &instruction);
        retains_t retained_of(array_method_t method);

        // ---- layouts (layout.cpp) ----------------------------------------------------------------------------------

        // A value's size and alignment in bytes, as the host's C++ lays out the same struct (06 "Layout", 005/01 R6): a
        // scalar's are its width's, a bool's one byte; a struct's fields go in declaration order, each at the next
        // multiple of its alignment, and its size is rounded up to its largest alignment, a struct of no fields one
        // byte as C++'s. The one layout routine of the runtime's, which the loader and the compiler both use. A size is
        // counted in 64 bits and saturates at UINT64_MAX, so a struct nested past every limit is a size too large,
        // never a wrap. A value's depth is its nesting: a scalar's 0, and a struct's 1 more than its deepest field's,
        // so a struct of scalars alone, or of none, is 1 deep.
        struct layout_t
        {
            uint64_t size;
            uint32_t alignment;
            uint32_t depth;
        };

        // A struct nests at most this deep (plans/005-data 01 R21): the checker's E9918 and the loader's record_depth,
        // so an access's descent, a constant's walk and a comparison's walk each take at most this many levels.
        constexpr uint32_t RECORD_DEPTH_MAXIMUM = 64;

        // A scalar's size as a power of two, a register's for an address: two bits a type in one constant, so a row
        // that names its type at run time has the size in place, no table read and nothing called (008/01).
        constexpr uint32_t _size_shift(type_t type)
        {
            switch (type)
            {
            case type_t::boolean:
            case type_t::int8:
            case type_t::uint8:
                return 0;
            case type_t::int16:
            case type_t::uint16:
                return 1;
            case type_t::int32:
            case type_t::uint32:
            case type_t::float32:
                return 2;
            case type_t::int64:
            case type_t::uint64:
            case type_t::float64:
            case type_t::address: // a register's, never a field's
                break;
            }
            return 3;
        }

        constexpr uint32_t _size_shifts()
        {
            uint32_t shifts = 0;
            for (uint32_t type = 0; type <= static_cast<uint32_t>(type_t::address); type++)
            {
                shifts |= _size_shift(static_cast<type_t>(type)) << (2 * type);
            }
            return shifts;
        }

        constexpr uint32_t _SIZE_SHIFTS = _size_shifts();
        static_assert(static_cast<uint32_t>(type_t::address) < 16, "two bits for each type");

        constexpr uint32_t scalar_shift(type_t type)
        {
            return (_SIZE_SHIFTS >> (2 * static_cast<uint32_t>(type))) & 3;
        }

        constexpr uint64_t scalar_size(type_t type)
        {
            return uint64_t{1} << scalar_shift(type);
        }

        layout_t scalar_layout(type_t type);
        // The struct of `fields`' layouts, in order: each one's offset into `offsets`, when it is not null.
        layout_t lay_out(core::view_t<const layout_t> fields, uint64_t *offsets);
        // An enum with payloads (plans/005-data 03 R9, 20's layout): a uint32 tag at offset 0, then the union of its
        // cases' payloads, each `payloads`' layout of a case's struct (a case without one gives none), at the union's
        // alignment, `payload_offset` when it is not null; the size rounded up to the larger of 4 and that alignment,
        // and one level deeper than its deepest payload.
        layout_t lay_out_enumeration(core::view_t<const layout_t> payloads, uint64_t *payload_offset);
        // An optional (plans/005-data 04 R5, 20's layout): `struct { T value; uint8 present; }` by C's rules, its value
        // `value`'s layout at offset 0 and its presence byte at `presence_offset` when it is not null; one level deeper
        // than its value.
        layout_t lay_out_optional(layout_t value, uint64_t *presence_offset);
        // A fixed array of `length` `element`s (005/06 R2), 20's C array: its length times its element's size, which
        // the element's alignment already rounds, at that alignment, one level deeper than its element; of length 0,
        // one byte of alignment 1, as an empty struct is. In 64 bits, so a size past a limit is seen whole.
        layout_t lay_out_fixed(layout_t element, uint32_t length);

        // ---- records and slots (plans/005-data 01 R6, R17) ---------------------------------------------------------

        // A record is a struct's field types, each a scalar `type_t` below TYPE_COUNT or RECORD_BASE plus an earlier
        // record's index, so the records come in containment order and none holds itself (R6). It holds no offsets: the
        // loader lays each out with `lay_out_records`, which places each field as `lay_out` does, by the one definition
        // of a field's place, into the verified program's own table. An enum with payloads' record (plans/005-data 03
        // R9, C6) is of its own kind: its fields are its cases' payloads, each RECORD_BASE plus an earlier struct
        // record, the case's own and no other's, laid out by `lay_out_enumeration` after its tag, each payload's offset
        // the union's. An optional's record (plans/005-data 04 R5) is of its own too: its one field is its `some`
        // payload, RECORD_BASE plus an earlier struct record, its value and no other record's payload, at offset 0,
        // laid out by `lay_out_optional`, its presence byte after it. `make_case` names that payload, its case
        // OPTIONAL_SOME. A string's record (plans/005-data 05 R1, R4) has no fields: it is one word, aligned to 8, that
        // points at a string's count, length and capacity, then its bytes, or is 0 for "". A dynamic array's record
        // (plans/005-data 06 R1 (c)) has one field, its element's type, a scalar or RECORD_BASE plus an earlier record:
        // it is one word, aligned to 8, that points at an array's header (array_header_t), or is 0 for an empty array,
        // one level deeper than its element. A fixed array's record (005/06 R2) has one field, its element's type, a
        // scalar or RECORD_BASE plus an earlier record, and its length, the record's fourth word in the block (0 for
        // every other kind): its elements in place, laid out by `lay_out_fixed`, the record one level deeper than its
        // element, never walked by its length to be checked. A record that holds a string, an array or a map anywhere
        // in it is counted: every whole write of it retains what it writes before it releases what it overwrites, and
        // no scalar load or store reaches a string's, an array's or a map's word.
        constexpr uint32_t RECORD_BASE = 16;
        // A record's index fits the extended rows' 24 bits (R17), and a record's size and a frame's memory are below
        // 2^31 bytes (R12: E9915 and E9916).
        constexpr uint32_t RECORDS_MAXIMUM = 1u << 24;
        constexpr uint32_t NO_RECORD = UINT32_MAX;
        constexpr uint64_t MEMORY_BYTES_MAXIMUM = (1ull << 31) - 1;
        // An enum's cases (plans/005-data 03 R13): its tag's values, the checker's limit.
        constexpr uint32_t CASES_MAXIMUM = 65535;

        enum class record_kind_t : uint32_t
        {
            structure = 0,
            enumeration,
            optional,
            string,
            array,
            fixed,
            map, // a map (plans/005-data 07 R1): its fields its key's and its value's types, its slot one word
            // A span (plans/005-data 07 R11, R23, R28): its field its element's type; its slot 16 bytes, the address
            // of its first element (8), its length (a uint32, at most 2^31 - 1) and its element's size (a uint32), a
            // view of contiguous elements another owns. Made only by `span_make` and `span_slice` into a frame's slot
            // of its own, read by the span rows and passed by its address; never copied, stored, held in a field or a
            // constant, or a result. The length and the size are the VM's own, written by its span rows alone (and by
            // M5's entry from the parameter's record: a host gives an address and a length, never a size); the
            // verifier holds every element row to the record's element, and the oracle takes the size from the
            // record, never from the span's bytes. An index into it is compared in full, 64 bits; a span of length 0
            // may have any address, and no element of it is ever read.
            span,
            // A vector of 15 (plans/005-data 08 R2): its fields its components, 2 to 4 of one type, float32 or int32,
            // laid out as C's array of them; uncounted, and plain, compared by its bytes, where its components are
            // int32 (R1). Its rows read and write it through its slot's address (R19, R23).
            vector,
            // A `quat` (plans/005-data 08-2, R2): four float32 fields, `x y z w`; uncounted, and not plain. Its rows
            // are the vectors' of four components, and its two products' (R23).
            quaternion,
            // A matrix, `mat3` or `mat4` (R2): three or four fields, its columns, each an earlier float32 vector record
            // of its own count, column by column as C's arrays; uncounted, and not plain. Its component-wise rows are
            // the vectors' of 9 or 16 components, and its products' and its resize's of their own (R23).
            matrix,
            // A function value (plans/006-abstraction 01 R1, R3): no fields, its `length` word its signature's index;
            // its slot 16 bytes, the function's index (a uint32, then 4 zero bytes) and its captures' address, or 0 for
            // none. Made only by `function_make` and `function_make_captures` into a frame's slot of its own, read by
            // `call_function` alone and passed by its address; never copied, stored, held in a field or a constant, or
            // a result. One record a signature, so two function slots' records are equal exactly when their signatures
            // are.
            function,
            // An interface value (13, plans/006-abstraction 02 R1, R2, R3): its fields its members, each a member word
            // (MEMBER_MUTABLE), its `length` word 0; its slot 16 bytes, `interface_slot_t`: its block's address,
            // counted, then its method table's first entry, written and read together, both 0 in a zero slot. Its
            // block (`interface_block_t`) is the run's alone, since no constant holds one, and names the type it
            // holds, so a release reads the block and never a table.
            interface,
        };

        constexpr uint32_t RECORD_KIND_COUNT = static_cast<uint32_t>(record_kind_t::interface) + 1;

        // A record's shape, how its slot is laid out and walked (AQ295). A place that decides by a record's kind beyond
        // the one kind it admits takes its shape, naming the shapes it takes, and this switch names every kind with no
        // default, so a kind added is a compile error here and never falls through a list of what a kind is not (as
        // `vector`, `quaternion` and `matrix` fell through the verifier's list of what a payload may not be).
        enum class record_shape_t : uint32_t
        {
            fields,      // a struct, a vector, a `quat`, a matrix: its fields in order, each at its offset
            word,        // a string, an array, a map: one counted word
            view,        // a span: two words, a view of elements another owns, counted nowhere
            enumeration, // a tag, then its cases' payloads at one offset
            optional,    // its payload, then its presence
            fixed,       // its element, `length` times in place
            callable,    // a function value: its function's index and its captures' address, counted nowhere
            pair,        // an interface value: two words, written and read together, the first a counted block's
        };

        constexpr record_shape_t record_shape(record_kind_t kind)
        {
            switch (kind)
            {
            case record_kind_t::structure:
            case record_kind_t::vector:
            case record_kind_t::quaternion:
            case record_kind_t::matrix:
                return record_shape_t::fields;
            case record_kind_t::string:
            case record_kind_t::array:
            case record_kind_t::map:
                return record_shape_t::word;
            case record_kind_t::span:
                return record_shape_t::view;
            case record_kind_t::enumeration:
                return record_shape_t::enumeration;
            case record_kind_t::optional:
                return record_shape_t::optional;
            case record_kind_t::fixed:
                return record_shape_t::fixed;
            case record_kind_t::function:
                return record_shape_t::callable;
            case record_kind_t::interface:
                return record_shape_t::pair;
            }
            return record_shape_t::fields; // past RECORD_KIND_COUNT, which the verifier refuses (`record_kind`)
        }

        // Whether a record of `shape` holds its fields in its own bytes, so a counted field makes it counted and its
        // bytes may be plain: a struct-like one's, an enum's, an optional's, a fixed array's; never a word's (counted
        // where it stands, its fields types, no place) nor a span's (a view of another's). Every shape named (AQ295).
        constexpr bool record_holds_fields(record_shape_t shape)
        {
            switch (shape)
            {
            case record_shape_t::fields:
            case record_shape_t::enumeration:
            case record_shape_t::optional:
            case record_shape_t::fixed:
                return true;
            case record_shape_t::word:
            case record_shape_t::view:
            case record_shape_t::callable:
            case record_shape_t::pair:
                return false;
            }
            return false;
        }

        // Whether a constant may be of `shape`: any but a span's, a caller's temporary alone (07 R23), a function
        // value's (006/01 R1) and an interface value's (006/02 R1). Every shape named (AQ295). Memory safety rests on
        // the last: `member_call` reads a constant's place as it reads a slot (006/05 R16), so an interface's two words
        // there would be a block's address and a table's index from the block's bytes. The verifier's walk of a
        // constant, and of a program array's and map's elements, refuses the shape wherever it enters one
        // (`_canonical_fields`), so the only interface slot a constant holds is an absent optional's, all zero, and the
        // call traps `empty_interface`.
        constexpr bool record_may_be_constant(record_shape_t shape)
        {
            switch (shape)
            {
            case record_shape_t::fields:
            case record_shape_t::word:
            case record_shape_t::enumeration:
            case record_shape_t::optional:
            case record_shape_t::fixed:
                return true;
            case record_shape_t::view:
            case record_shape_t::callable:
            case record_shape_t::pair: // no constant holds an interface value (18's E1803)
                return false;
            }
            return false;
        }

        // A span's slot (R28), as the VM's rows write it and read it.
        struct span_slot_t
        {
            uint8_t *address;
            uint32_t length;
            uint32_t size;
        };
        static_assert(sizeof(span_slot_t) == 16 && alignof(span_slot_t) == 8, "a span's slot is the 16 bytes its record lays out");

        // A function value's slot (plans/006-abstraction 01 R1), as its make writes it and `call_function` reads it.
        struct function_slot_t
        {
            uint32_t function;
            uint32_t zero;
            uint8_t *captures; // its captures slot's address, or null for none
        };
        static_assert(sizeof(function_slot_t) == 16 && alignof(function_slot_t) == 8, "a function value's slot is the 16 bytes its record lays out");

        // The largest alignment a type may have (20, plans/007-boundary 01 H6): C++'s own for `new`, which a host's
        // struct of SIMD vectors asks for. Every block of a run and of a program is allocated at it (a frame's memory,
        // an array's, a map's, an interface value's, a string's, a constant's copy), so a value stands at its type's
        // alignment wherever its type puts it in the block.
        constexpr uint64_t PLACE_ALIGNMENT = 16;
        constexpr uint64_t place_aligned(uint64_t bytes)
        {
            return (bytes + PLACE_ALIGNMENT - 1) & ~(PLACE_ALIGNMENT - 1);
        }

        // An interface value's block (13, plans/006-abstraction 02 R1, R2, R7), where its slot's first word points: its
        // count; the type it holds, a scalar or RECORD_BASE plus a record, as an array header's `element`, so a release
        // walks the value by the block alone; the release queue's link, free while the block is live and written once
        // none holds it, its own word so `held` stays readable then; and the held value at
        // INTERFACE_VALUE_OFFSET, its record's size and alignment, never moved after. From the run allocator alone: no
        // constant holds an interface value, so no block is the program's. A block holding one word is 24 bytes.
        struct interface_block_t
        {
            uint32_t count;
            uint32_t held;
            interface_block_t *next;
        };

        static_assert(sizeof(interface_block_t) == 16, "an interface value's block header is 16 bytes (02 R1)");
        constexpr uint32_t INTERFACE_VALUE_OFFSET = 16;
        // An interface record's member word (02 R3): its signature's index, without the receiver, and this bit where
        // the member is `mutable`.
        constexpr uint32_t MEMBER_MUTABLE = 1u << 31;

        // An interface value's slot (02 R1): its block's address, counted, then its method table's first entry, written
        // and read together by every row that moves one; a zero slot is both words 0, its block passed over by a
        // retain, a release and a trap's walk, its table tested by a member call (`empty_interface`).
        struct interface_slot_t
        {
            interface_block_t *block;
            const uint32_t *table;
        };

        static_assert(sizeof(interface_slot_t) == 16 && alignof(interface_slot_t) == 8, "an interface value's slot is the 16 bytes its record lays out");

        // A string's header (plans/005-data 05 R1), where its word points: then its bytes, valid UTF-8. A count of
        // STRING_PROGRAMS is the program's, in its block, which no copy changes; any other is the run's, from the
        // context's allocator, freed by its last holder. A string reaches at most STRING_BYTES_MAXIMUM bytes, an
        // operation that would pass it trapping with `out_of_memory`.
        struct string_header_t
        {
            uint32_t count;
            uint32_t length;
            uint32_t capacity;
        };

        constexpr uint32_t STRING_PROGRAMS = UINT32_MAX;
        constexpr uint64_t STRING_BYTES_MAXIMUM = (1ull << 31) - 1;

        // A dynamic array's header (plans/005-data 06 R1 (c)), where its word points: its count, its length and its
        // capacity in elements, its element's type, its elements' first byte, and its owner, so any array's word is
        // released by its header alone, its elements walked by their type. An array's own storage has its elements
        // after its header and no owner; a slice's elements are inside its owner's, the block that holds them, never
        // another slice (owners never chain), and its capacity is its length. A count of ARRAY_PROGRAMS is the
        // program's, made by `verify` in the verified program's own memory (its elements' words translated to
        // addresses), which no copy changes; any other is the run's, from the context's run allocator, freed by its
        // last holder. It is written in place only when it is its own: its count 1 and no owner. A length is at
        // most ARRAY_LENGTH_MAXIMUM and an array's bytes fit 32 bits, both computed in 64 before the check; past
        // either is `out_of_memory`.
        struct array_header_t
        {
            uint32_t count;
            uint32_t length;
            uint32_t capacity;
            uint32_t element; // its element's type, a scalar or RECORD_BASE plus a record (R1 (c)'s fourth word)
            uint8_t *elements;
            array_header_t *owner;
        };

        static_assert(sizeof(array_header_t) == 32, "an array's header is 32 bytes (R1 (c))");
        constexpr uint32_t ARRAY_PROGRAMS = UINT32_MAX;
        constexpr uint64_t ARRAY_LENGTH_MAXIMUM = (1ull << 31) - 1;
        constexpr uint64_t ARRAY_BYTES_MAXIMUM = UINT32_MAX;

        // A map's block (plans/005-data 07 R1, R2, R14), where its word points: this header, then its entries in
        // insertion order, `capacity` of them, `entry_bytes` each: its stored hash (8 bytes, 0 for a dead entry, a live
        // one's with its low bit set), its key at 8 and its value at `value_offset`, each at its alignment, since the
        // header is 56 bytes, 8 short of a multiple of 16, and an entry a multiple of the larger of the two; then its
        // index, `1 << index_bits` slots of 8 bytes, each the hash's high 32 bits above the entry's number plus 1, or
        // 0, probed linearly from the hash's top `index_bits` bits, twice the entries' room, so an empty slot ends
        // every probe. A removal marks its entry dead and leaves its slot naming it; a compaction, when `used - length
        // > length` and `used >= 8`, moves the live entries down in order and rebuilds the index in place, allocating
        // nothing. A count of MAP_PROGRAMS is the program's, made at load under seed 0 (R21), which no copy changes;
        // any other is the run's, from the context's run allocator, under the run's seed, a copy of a program's map
        // included, its keys hashed again (AQ248); freed by its last holder, written in place only when it is its
        // own, count 1. Its length is at most MAP_LENGTH_MAXIMUM and its bytes (`map_block_bytes`) fit 32 bits, both
        // computed in 64 before any growth; past either is `out_of_memory`, and a program's map past either is refused
        // by the verifier.
        //
        // **A position is an entry's number in its block** (AQ255, the rows' meaning, which every engine and oracle
        // holds): dead entries counted, renumbered only by a compaction, on counts alone, the same under every seed
        // (R2). A removal compacts when `used - length > length` and `used >= 8` after it; an insert of a new key into
        // a full block (`used == capacity`) compacts first when the same bound holds, and, still full, doubles the
        // room with every entry and its number kept. A first block's room is 4; a copy made by R8 holds the live
        // entries alone, in order, numbered from 0, its room 4 doubled until it holds them (and the new key, for an
        // insert); a program's map has room for its length. `clear` on a map of its own empties it and keeps its
        // room. `map_next` gives the first live entry's number at or after a position, as a uint32; a row's position
        // that names no live entry traps `index_out_of_bounds` (R22).
        struct map_header_t
        {
            uint32_t count;
            uint32_t length;     // live entries
            uint32_t used;       // entries written, dead included
            uint32_t capacity;   // the entries' room
            uint32_t index_bits; // the index has 1 << index_bits slots
            uint32_t key;        // its key's type, a scalar or RECORD_BASE plus a record
            uint32_t value;      // its value's type, likewise
            uint32_t entry_bytes;
            uint32_t value_offset;
            // 1 past its place in the list of what a host's call makes, where one made or last grew it (vm.h's
            // `insert_entry`, plans/007-boundary 02 AQ705), or 0: good only where that list still names the map there.
            uint32_t made_at;
            uint32_t reserved[2]; // 0, the header's room to 56 bytes
            uint64_t seed;
        };

        static_assert((sizeof(map_header_t) + 8) % PLACE_ALIGNMENT == 0, "a map's first key, 8 bytes past its header, stands at every alignment a key may have");
        constexpr uint32_t MAP_PROGRAMS = UINT32_MAX;
        constexpr uint64_t MAP_LENGTH_MAXIMUM = (1ull << 31) - 1;
        constexpr uint64_t MAP_BYTES_MAXIMUM = UINT32_MAX;
        constexpr uint32_t MAP_KEY_OFFSET = 8; // an entry's key, after its stored hash
        // A dead entry's stored hash, which no live one's (its low bit set) equals.
        constexpr uint64_t MAP_DEAD = 0;
        // AQ243's keyed chain's first word, before the seed: a record key's hash starts from mix64(seed ^ this).
        constexpr uint64_t MAP_CHAIN = 0x9E3779B97F4A7C15ull;
        // The case `make_case` makes an optional's of its payload: its value, present.
        constexpr uint32_t OPTIONAL_SOME = 1;

        struct record_t
        {
            core::view_t<const uint32_t> fields;
            record_kind_t kind;
            // Its fourth word: a fixed array's length (005/06 R2), a function value's signature (006/01 R1), a struct's
            // place in the declared layouts, which `declared_layout` reads, and 0 for any other.
            uint32_t length;
            uint32_t first;  // its first field's index among the block's fields, by which a field's offset is kept
        };

        // A function's slot (R3, R17): a struct its frame's memory holds, at its byte offset there, or a struct
        // parameter's or result's, by its ordinal among the signature's struct parameters or results, an address in
        // the window, or an inline function's captures, the last.
        enum class slot_kind_t : uint32_t
        {
            memory = 0,
            parameter,
            result,
            // An inline function's captures (plans/006-abstraction 01 R1, R6): its last parameter, an address read
            // through `&`, placed after its results' slots, so `call_function` writes it past every argument a caller
            // passes, struct results' addresses included; a struct record of the captured values, its writer's.
            captures,
        };

        constexpr uint32_t SLOT_KIND_COUNT = static_cast<uint32_t>(slot_kind_t::captures) + 1;

        struct slot_t
        {
            slot_kind_t kind;
            uint32_t record;
            uint32_t place;
        };

        // A struct constant (R2, R17): typed by its record, each once in the program. A node (plans/005-data 06 R36):
        // its own bytes, its record's in offset order with every referenced range left out, and its references, three
        // words each in offset order: where in its record a field held apart starts, that field's node, an earlier
        // struct constant, or MEMORY_CONSTANT_ZERO for zeros, and that field's record. A constant with no field held
        // apart (CONSTANT_INLINE_BYTES, below) has none, its bytes its record's whole.
        struct memory_constant_t
        {
            uint32_t record;
            core::view_t<const uint8_t> bytes;
            core::view_t<const uint32_t> references;
        };
        constexpr uint32_t MEMORY_CONSTANT_ZERO = UINT32_MAX;
        // A struct constant's one form (AQ67, plans/005-data 06 R36, AQ180): a field whose record is past this many
        // bytes is a node reference, and an enum's union past its case's payload is a zero run when that tail is past
        // it, covering it exactly; nothing else is either. 1,024 by the auditor's ruling on 06-2a's two timed windows.
        // The IR's CONSTANT_INLINE_BYTES is this.
        constexpr uint64_t CONSTANT_INLINE_BYTES = 1024;
        // Whether a struct constant has a place, where a reference reads it with no copy (`constant_address`,
        // plans/006-abstraction 05 R16): it names no node and no zero run, so its bytes are its record's, whole. They
        // begin at a multiple of its record's alignment, 8 at least, from the block's start, itself at PLACE_ALIGNMENT
        // (`block_size`), so where its record may stand wherever a host loads the block. The one predicate for the
        // verifier's rule (`constant_place`), the verified program's places and codegen.
        inline bool constant_placed(const memory_constant_t &constant)
        {
            return constant.references.count == 0;
        }

        // An array of the program's (plans/005-data 06 R1): its element's type, a scalar or RECORD_BASE plus a record,
        // its length, and its elements' bytes, each laid out by its type one after another, a string's word there a
        // string's index and an array's word an earlier array's index, as a struct constant's are; each once in the
        // program. An array constant's word, in a struct constant or another array, names one by its index.
        struct array_constant_t
        {
            uint32_t element;
            uint32_t length;
            core::view_t<const uint8_t> bytes;
        };

        // A map of the program's (plans/005-data 07 R15): its record, a map's, its length, and its keys and values in
        // insertion order, its keys laid out by their type one after another, then its values likewise from the next
        // multiple of 8, their words as an array constant's are. No stored hash, no index and no seed: the loader
        // builds the block the run reads, under seed 0; the verifier refuses two equal keys. Each once in the program.
        //
        // The program's arrays and maps are made in one order (R22): a map is made after `arrays_before` arrays, its
        // count among them when it was added, so an array is made after the maps whose count is at most its index. A
        // constant names only constants made before it, an array's word an array's and a map's word a map's index plus
        // 1, so none reaches itself and the loader translates each word to one it has made.
        struct map_constant_t
        {
            uint32_t record;
            uint32_t length;
            core::view_t<const uint8_t> bytes;
            uint32_t arrays_before;
        };

        // Where a map constant's values begin in its bytes: its keys' size rounded up to 8.
        constexpr uint64_t map_values_offset(uint64_t length, uint64_t key_size)
        {
            return (length * key_size + 7) & ~uint64_t{7};
        }

        // ---- text forms (plans/005-data 05 R25, R27) ----------------------------------------------------------------

        // A text form says how to write a value of one type as text (10 "The text form of a value"): what its record
        // can't tell, the names, a distinct type's and an enum's, and a payload-less enum's cases; the value itself is
        // walked by its verified record. It is part of the program's meaning, kept without debug info. Forms are in
        // containment order, as records are: a child's form and a distinct type's base come before it. By kind, its
        // `operand`, its name and its children:
        //
        //   scalar       a scalar type below TYPE_COUNT           no name     none
        //   string       a string's record                       no name     none
        //   structure    a struct's record                       its name    a field each, in order: its name, its form
        //   enumeration  an integer type, its tag's              its name    a case each: its name and its value's bits
        //   cases        an enum with payloads' record           its name    a case each: its name, a `payload` form
        //   payload      a case's payload's struct record        no name     a field each: its form, no name
        //   optional     an optional's record                    no name     one: its value's form
        //   result       a result's record, `ok` then `failed`   no name     two: each a `payload` form, no name
        //   distinct     its base's form                         its name    none
        //   handle       uint64, whose bits it is                its name    none (20, plans/007-boundary 01)
        //   array        an array's record                        its type's  one: its element's form (06 R12)
        //
        // A name is the one 10 writes, a type of a module other than the root module's with its module's path. Every
        // word a kind does not use is zero.
        //   fixed        a fixed array's record, whose length is its elements'    one: its element's form (06 R12)
        //   map          a map's record                           no name     two: its key's form, its value's (07)
        enum class text_kind_t : uint32_t
        {
#define PYCO_SCRIPT_TEXT_KIND(name, written) name,
#include "text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
        };

        // From the one list (AQ249), so a kind added moves it.
        constexpr uint32_t TEXT_KIND_COUNT = 0
#define PYCO_SCRIPT_TEXT_KIND(name, written) +1
#include "text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
            ;

        struct text_form_t
        {
            text_kind_t kind;
            uint32_t name_first; // in the text names
            uint32_t name_length;
            uint32_t operand;
            uint32_t first_child; // in the text children
            uint32_t child_count;
        };

        struct text_child_t
        {
            uint32_t name_first;
            uint32_t name_length;
            uint32_t form;        // a field's or a payload's; zero for a payload-less enum's case
            uint32_t value_low;   // a payload-less enum's case: its value's bits, canonical for the tag's type; a
                                  // function's parameter: how it is passed, and a result: FUNCTION_RESULT
            uint32_t value_high;
        };

        // A format (R27): a form and a specifier (10 "Format specifiers"), interned, so a `string_call`'s `text` names
        // both in its 24 bits. The specifier's width and precision, each at most core::FORMAT_FIELD_MAXIMUM, in
        // `fields`, the precision above the width's 16 bits; in `flags` the padding's `0` (TEXT_ZERO_PAD), whether it
        // has a precision (TEXT_PRECISION; without one the precision is zero) and its letter above them
        // (core::specifier_letter_t). A width of 0 pads nothing, as none does. Its parts suit its form's kind as 10 has
        // them: padding and a width an integer's or a float's scalar form, a precision and `e` a float's, `x` and `b`
        // an integer's.
        struct text_format_t
        {
            uint32_t form;
            uint32_t fields;
            uint32_t flags;
        };

        constexpr uint32_t TEXT_ZERO_PAD = 1u << 0;
        constexpr uint32_t TEXT_PRECISION = 1u << 1;
        constexpr uint32_t TEXT_LETTER_SHIFT = 2;
        constexpr uint32_t TEXT_FLAGS = 0xF; // every flag bit a format has

        // Forms and formats are named by 24 bits, a row's (R27): past either, E9913, as records past RECORDS_MAXIMUM.
        constexpr uint32_t TEXT_FORMS_MAXIMUM = 1u << 24;

        // A specifier as a format holds it, and back.
        text_format_t text_format(uint32_t form, const core::format_specifier_t &specifier);
        core::format_specifier_t text_specifier(const text_format_t &format);

        // ---- programs (bytecode_program.cpp) ------------------------------------------------------------------------

        // The sections of a program's block, in their order: the functions' records, the signatures' types, the
        // constant pools, the code, the jump tables' directory and the tables, the names, the callable functions by
        // name, the debug entries, the parameters' modes (plans/003 09 R14), the debug info's paths (R15), then the
        // records and their fields, the functions' slots, and the struct constants' directory and bytes (plans/005-data
        // 01 R17), the strings' directory and headers (plans/005-data 05 R1), the text forms, their children, their
        // formats and their names (05 R25, R27), the arrays' directory and bytes (plans/005-data 06 R1), the struct
        // constants' references (06 R36), the maps' directory and bytes (07 R15), the signatures and their slots
        // (plans/006-abstraction 01 R3), the method tables and their functions (plans/006-abstraction 02 R3), and the
        // layouts of a host's structs (plans/007-boundary 01 H5), what the program uses of its host (01, 02), and the
        // forms of the functions a host can call and the root module's path (03-2).
        constexpr uint32_t SECTION_COUNT = 51;

        // Where a block's sections go: each section's offset and size in bytes, and the block's.
        struct block_layout_t
        {
            uint32_t offsets[SECTION_COUNT];
            uint32_t sizes[SECTION_COUNT];
            uint32_t size;
        };

        // The layout of a block whose sections are `sizes` bytes: the header first, then each section at the next
        // multiple of PLACE_ALIGNMENT, worked out in 64 bits. False when a section or the block would pass
        // PROGRAM_BYTES_MAXIMUM.
        bool lay_out_block(const uint64_t (&sizes)[SECTION_COUNT], block_layout_t *layout);

        // A program: one block from `allocator`, immutable once built, read through the functions below. They read the
        // block in place and check nothing, so they are for a program the builder made or `verify` accepted (plans/003
        // 08 R5): a block from anywhere else is verified before anything reads it.
        struct program_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint8_t *block;
            uint32_t size; // bytes
        };

        // A jump table: an entry for each selector from `low`, as a uint64 the selector minus `low` below `count`, and
        // the default offset for every other. Offsets count words from the `switch`'s end.
        struct table_t
        {
            uint64_t low;
            uint32_t count;
            int32_t default_offset;
            const int32_t *offsets;
        };

        // Where in its source a debug entry's instruction, or a function's name, is (plans/003 09 R15): its file's
        // index in the debug info's paths, and its start's and end's line and column, from 1, columns counted in code
        // points as source::position counts them, so a trap shows what a diagnostic at the same range shows. All zero
        // without debug info.
        struct debug_position_t
        {
            uint32_t file;
            uint32_t line;
            uint32_t column;
            uint32_t end_line;
            uint32_t end_column;
        };

        // A debug entry: an instruction's word offset in its function, its source range (R7), which the compiler's
        // comparisons read, and its position, which a loaded program renders without its sources.
        struct debug_entry_t
        {
            uint32_t offset;
            source::range_t range;
            debug_position_t position;
        };

        // A call whose function's rows stand in its place (plans/008-speed 03 T3): whose they are; how many levels past
        // its function's own frame it stands, from 1; the inlined call that it stands in, counted from 1 among the
        // function's and before it, or 0; the `call_inlined` that counts it, by its word; and, with debug info, where
        // the call was. A trap in one of its rows is reported as the call stack would have had it.
        struct inlined_call_t
        {
            uint32_t callee;
            uint32_t level;
            uint32_t around;
            uint32_t offset;
            source::range_t range;
            debug_position_t position;
        };

        // From word `offset` on, to the next run's, a function's rows are of its inlined call `call`, counted from 1,
        // or its own, 0. Those before the first run are its own.
        struct inlined_run_t
        {
            uint32_t offset;
            uint32_t call;
        };

        // How a parameter is passed (05 "Parameters"), a byte of the block's `modes` a parameter (plans/003 09 R14): a
        // host's signature names it, and a `&mutable` one is written back after the results. `&` is by value in M3.
        enum class parameter_mode_t : uint8_t
        {
            value = 0,
            reference,         // `&`
            mutable_reference, // `&mutable`
        };

        constexpr uint32_t PARAMETER_MODE_COUNT = static_cast<uint32_t>(parameter_mode_t::mutable_reference) + 1;

        // One function of a program, as views into its block.
        struct function_t
        {
            core::string_view_t name;
            core::view_t<const type_t> parameters;
            core::view_t<const parameter_mode_t> modes; // one for each parameter
            core::view_t<const type_t> results;         // the declared results, then a write-back for each `&mutable` parameter
            uint32_t write_back_count;                  // the `&mutable` modes' count
            uint32_t frame_size;                        // registers, the window's included
            core::view_t<const uint32_t> code;
            core::view_t<const uint64_t> constants;
            uint32_t table_count;
            source::range_t name_range;                // with debug info; else empty
            debug_position_t name_position;            // with debug info; else zero
            core::view_t<const debug_entry_t> entries; // with debug info, by offset; else none
            core::view_t<const slot_t> slots;
            uint32_t memory_size; // the frame's memory, bytes
            // Its counted slots (plans/005-data 05 R3, R19): memory slots side by side from `counted_first`, each of a
            // counted record, and no other memory slot of one; zeroed as the function enters, from the first one's
            // place to the last one's end, and released at each exit and at a trap. A counted record holds at least one
            // counted word, so the run is whole words from a multiple of 8; a fixed array of no element holds nothing,
            // whatever its element, so it is counted nowhere (AQ651).
            uint32_t counted_first;
            uint32_t counted_count;
            bool no_source; // FUNCTION_NO_SOURCE (006/01 R24): its name and entries placed nowhere
            core::view_t<const inlined_call_t> inlined; // the calls taken into it, in their rows' order (008/03)
            core::view_t<const inlined_run_t> inlined_runs;
        };

        // Which inlined call of `function` the row at word `offset` is of, counted from 1, or 0 for its own.
        uint32_t inlined_at(const function_t &function, uint32_t offset);

        // A signature (plans/006-abstraction 01 R3): a function's parameters, modes, results and write-backs, as
        // function_t gives them, and its address parameters' slots, each a `parameter` or a `result` slot numbered
        // among its kind from 0, as a function's slots past its memory slots are. Two equal signatures are one entry,
        // and one function record names each.
        struct signature_t
        {
            core::view_t<const type_t> parameters;
            core::view_t<const parameter_mode_t> modes; // one for each parameter
            core::view_t<const type_t> results;         // the declared results, then a write-back for each scalar `&mutable` parameter
            uint32_t write_back_count;
            core::view_t<const slot_t> slots;
        };

        uint32_t function_count(const program_t *program);
        function_t function(const program_t *program, uint32_t index);
        // The program's signatures (plans/006-abstraction 01 R3), a function value's and a `call_function`'s, read in
        // place: what a call's checks read of a callee, its parameters' and results' types, its modes, its write-backs'
        // count and a slot for each address parameter, in parameter order, as a function's non-memory slots are.
        uint32_t signature_count(const program_t *program);
        // A method table (plans/006-abstraction 02 R3), read in place: its interface's record, the type it is for, and
        // a function's index for each of the interface's members, in order.
        struct method_table_t
        {
            uint32_t interface;
            uint32_t held;
            core::view_t<const uint32_t> functions;
        };
        uint32_t method_table_count(const program_t *program);
        method_table_t method_table(const program_t *program, uint32_t index);
        signature_t signature(const program_t *program, uint32_t index);
        uint32_t record_count(const program_t *program);
        record_t record(const program_t *program, uint32_t index);
        // A struct's layout as its host declares it (plans/007-boundary 01 H5, H11): its size, its alignment, then each
        // field's offset, rising; empty for any other record, laid out by its fields' types alone.
        core::view_t<const uint32_t> declared_layout(const program_t *program, const record_t &row);
        uint32_t declared_layout_words(const program_t *program); // every declared layout's words
        // Its size and its alignment, before the offsets.
        constexpr uint32_t DECLARED_LAYOUT_WORDS = 2;
        uint32_t memory_constant_count(const program_t *program);
        memory_constant_t memory_constant(const program_t *program, uint32_t index);
        // The program's strings (plans/005-data 05 R1, W5), each a header of the program's count and its bytes in the
        // block, read in place; a struct constant's string word holds a string's index here, which a copy of it turns
        // into this header's address.
        uint32_t string_count(const program_t *program);
        // The sections the verified program reads its constants and strings from (06 R27).
        void constant_tables(const program_t *program, const uint32_t **constant_entries, const uint8_t **constant_bytes, const uint32_t **constant_references, const uint32_t **string_offsets, const uint8_t **strings);
        const string_header_t *string(const program_t *program, uint32_t index);
        // The program's arrays (plans/005-data 06 R1), read in place: an array constant's words are indexes, which the
        // verified program's own copy of each (`array_header`) holds as addresses.
        uint32_t array_count(const program_t *program);
        array_constant_t array_constant(const program_t *program, uint32_t index);
        uint32_t map_count(const program_t *program);
        map_constant_t map_constant(const program_t *program, uint32_t index);
        // The program's text forms, their children and names, and its formats (plans/005-data 05 R25, R27), read in
        // place.
        uint32_t text_form_count(const program_t *program);
        const text_form_t &text_form(const program_t *program, uint32_t index);
        const text_child_t &text_child(const program_t *program, uint32_t index); // a form's: its first_child plus one below its count
        uint32_t text_child_count(const program_t *program);
        core::string_view_t text_name(const program_t *program, uint32_t first, uint32_t length);
        uint32_t text_names_size(const program_t *program);
        uint32_t text_format_count(const program_t *program);
        const text_format_t &text_format_at(const program_t *program, uint32_t index);

        // What a program uses of its host, as the compiler saw it (plans/007-boundary 01 Y3, D18): what the program was
        // compiled against holds when each is the same in the host it is given to (host::held_against).
        //
        // A type by its text form alone: a value type's names it, its fields and their types, and its record's declared
        // layout says where each stands; an enum's holds its integer and its cases in their order; a handle's its name.
        uint32_t host_type_count(const program_t *program);
        uint32_t host_type(const program_t *program, uint32_t index);
        // The default a struct gives one of its own fields (007-boundary 03-3): the struct's text form, the field's
        // place in it, and the value, as a host constant's is held; or none, `past`, for one that no program holds
        // whole, which a script's code makes and no host has (AQ749).
        struct type_default_t
        {
            uint32_t form;
            uint32_t field;
            uint64_t value;
            bool past;
        };
        // A constant by its name, `test.LIMIT`, its type's text form, and its value: a scalar's bits, an enum's case's
        // index in its form, a string's index among the program's, or, of any type with a record else, the index of the
        // struct constant that holds it. Its name is empty in a block no verifier took, where it has no place.
        struct host_constant_t
        {
            core::string_view_t name;
            uint32_t form;
            uint64_t value;
        };
        uint32_t host_constant_count(const program_t *program);
        host_constant_t host_constant(const program_t *program, uint32_t index);

        // What a function of the host's may touch, as its declaration says it (20 "Effects"), in the public header's
        // order; and an event, which the header's `effect_t` doesn't have, since no function is declared one.
        enum class host_effect_t : uint32_t
        {
            writes = 0,      // every call happens, in order
            reads,           // reads the host's state: a call nobody uses may go
            pure,            // its arguments alone
            may_call_script, // may start an entry before it returns (03)
            event,           // what a script reaches by `emit` alone (05-1): it takes values, gives nothing back and
                             // raises no trap, and every one happens, in order
        };
        constexpr uint32_t HOST_EFFECT_COUNT = static_cast<uint32_t>(host_effect_t::event) + 1;

        // No type, for a host's function that is its module's own and no type's method.
        constexpr uint32_t NO_TYPE_FORM = UINT32_MAX;

        // A function of the host's the program calls (plans/007-boundary 02 B1, N1, N9): its module's path, or for a
        // method its type's form, which names the module too; its own name; its signature, whose struct results'
        // addresses are its last parameters; a form for each parameter but those, then for each declared result, a
        // scalar's among the signature's results and a record's a result slot, each kind in its order; and the traps
        // it may raise, by their indexes, rising. Its names are empty in a block no verifier took, where they have no
        // place.
        struct host_function_t
        {
            core::string_view_t module;
            uint32_t type_form; // NO_TYPE_FORM for none
            core::string_view_t name;
            uint32_t signature;
            host_effect_t effect;
            core::view_t<const uint32_t> forms;
            core::view_t<const uint32_t> traps;
        };
        uint32_t host_function_count(const program_t *program);
        host_function_t host_function(const program_t *program, uint32_t index);
        core::string_view_t host_effect_name(host_effect_t effect); // as the header has it: "may_call_script"

        // A trap of the host's that a function the program calls may raise: `scene.no_parent`.
        struct host_trap_t
        {
            core::string_view_t module;
            core::string_view_t name;
            core::string_view_t whole; // both, as a script would write it, `host_trap`'s alone
        };
        uint32_t host_trap_count(const program_t *program);
        host_trap_t host_trap(const program_t *program, uint32_t index);
        // Every record of `program`, in containment order (layout.cpp): each one's layout into `layouts` (a record's
        // count) and each field's offset into `offsets` (record_fields' count), saturating, each field placed as
        // `lay_out` places it (R6). Each field's record must come before its own, which the verifier checks first.
        // From `first` on, those before it laid out already (a growth of the compile-time program's, plans/006-
        // abstraction 04 R3 (b)), `offsets` from that record's first field: a record names a scalar or an earlier
        // record, an array's element and a map's value any, read as a word.
        void lay_out_records(const program_t *program, layout_t *layouts, uint64_t *offsets, uint32_t first = 0);
        // The jump table at `index` of the function at `function`.
        table_t table(const program_t *program, uint32_t function, uint32_t index);
        // The callable function named `name`, a root module's, by a binary search of their sorted names, each unique
        // (V8's handle is its index). Another module's function is never found, whatever its name.
        bool find(const program_t *program, core::string_view_t name, uint32_t *index);
        // A function a host can call (plans/007-boundary 03-2): its index, and a form for each parameter but its struct
        // results' addresses, which are its last, then for each declared result, as a host's function has them.
        struct callable_t
        {
            uint32_t function;
            core::view_t<const uint32_t> forms;
        };
        // Those the program has, by their sorted names: the name index `find` searches.
        uint32_t callable_count(const program_t *program);
        callable_t callable(const program_t *program, uint32_t index);
        // The place of `name` among them; false for a name of none.
        bool find_callable(const program_t *program, core::string_view_t name, uint32_t *index);
        // The root module's path, `main`, which a type of its own is named by to a host (03 Q6): its text forms name
        // one alone. Empty in a program no compiler wrote.
        core::string_view_t root_path(const program_t *program);
        // The defaults that the structs a host may keep values of give their own fields (03-3), by the structs' text
        // forms and then the fields' places, rising; a field without one begins as its type does. The first of
        // `form`'s, or where it would stand.
        uint32_t type_default_count(const program_t *program);
        type_default_t type_default(const program_t *program, uint32_t index);
        uint32_t first_type_default(const program_t *program, uint32_t form);
        // ---- what a program declares, for a host to read (20 "Reflection", plans/007-boundary 05-3; declared.cpp)
        // ----

        enum class declared_kind_t : uint32_t
        {
            function = 0,
            method,
            constant,
            structure,
            enumeration,
            interface,
            type, // another name of a type, or a distinct one
        };
        constexpr uint32_t DECLARED_KIND_COUNT = static_cast<uint32_t>(declared_kind_t::type) + 1;

        // What has a name inside a declaration, and a function's results, which have none.
        enum class member_kind_t : uint32_t
        {
            field = 0,
            enum_case,
            payload_field, // a case's
            parameter,     // a function's, a method's receiver the first, or an interface's member's
            result,
            member,         // an interface's
            type_parameter, // a generic's, its constraints its type's text
        };
        constexpr uint32_t MEMBER_KIND_COUNT = static_cast<uint32_t>(member_kind_t::type_parameter) + 1;

        constexpr uint32_t DECLARED_EXPORTED = 1u << 0;
        constexpr uint32_t DECLARED_GENERIC = 1u << 1;  // its types name its parameters, so it has no form of its own
        constexpr uint32_t DECLARED_INSTANCE = 1u << 2; // `box[int]`, a generic's with its types filled in, which `origin` gives
        constexpr uint32_t DECLARED_FLAGS = DECLARED_EXPORTED | DECLARED_GENERIC | DECLARED_INSTANCE;

        constexpr uint32_t NOT_LISTED = UINT32_MAX; // no form, no function, no array, no declaration

        // A name's, a type's or a comment's bytes in a listing's text: none for a length of 0.
        struct text_place_t
        {
            uint32_t first;
            uint32_t length;
        };

        // A module: its path, and its first declaration, whose run ends where the next module's begins.
        struct declared_module_t
        {
            text_place_t path;
            uint32_t first;
        };

        // A declaration of a module's, as they are written, a module's instances after its last. Its members and its
        // annotations are runs, each where the one before it ended, those of members' own members and of members after
        // every declaration's.
        struct declaration_t
        {
            text_place_t name; // a method's its type's and its own, `mover.update`, as `find` takes it
            declared_kind_t kind;
            uint32_t flags;             // DECLARED_*
            uint32_t form;              // its type's, or what a constant's type is; NOT_LISTED for a function and a generic
            text_place_t documentation; // its comment lines, each without its `#` and one blank after it (01)
            uint32_t first_member;
            uint32_t member_count;
            uint32_t first_annotation;
            uint32_t annotation_count;
            uint32_t origin;       // an instance's generic's declaration, or NOT_LISTED
            uint32_t held;         // a function's index where a host can call it; an annotated constant's array, its one element
            source::range_t range; // its name's, whose place a program with debug information keeps (`declared_place`)
        };

        struct member_t
        {
            text_place_t name;
            member_kind_t kind;
            parameter_mode_t mode; // a parameter's
            uint32_t form;         // its type's, or NOT_LISTED in a generic's and for a case and an interface's member
            text_place_t written;  // its type as its author wrote it; an instance's its type's whole name
            text_place_t documentation;
            uint64_t value; // a case's, its enum's integer type's bits
            uint32_t first_member;
            uint32_t member_count;
            uint32_t first_annotation;
            uint32_t annotation_count;
        };

        // An annotation: its name, and its values, an element of the one constant array that holds its every use's in
        // the order they stand here; NOT_LISTED twice for one with no parameters.
        struct annotation_t
        {
            text_place_t name;
            uint32_t array;
            uint32_t element;
        };

        // What the checker lists of a program (semantic::list_declarations), which the IR's builder and codegen hand
        // on: a type is the checker's, then the IR's text type, then the block's form, and what is held a symbol, then
        // a function or an array, each layer putting its own in its place. A text may stand in `text` more than once.
        struct listing_t
        {
            core::array_t<declared_module_t> modules;
            core::array_t<declaration_t> declarations;
            core::array_t<member_t> members;
            core::array_t<annotation_t> annotations;
            core::array_t<char> text;
        };
        listing_t listing(const allocator_t *allocator); // an empty one
        void destroy(listing_t *listing);

        // What a program lists, read in place; its texts are places in its own text, each text once.
        uint32_t declared_module_count(const program_t *program);
        declared_module_t declared_module(const program_t *program, uint32_t index);
        uint32_t declaration_count(const program_t *program);
        declaration_t declaration(const program_t *program, uint32_t index);
        uint32_t member_count(const program_t *program);
        member_t member(const program_t *program, uint32_t index);
        uint32_t annotation_count(const program_t *program);
        annotation_t annotation(const program_t *program, uint32_t index);
        core::string_view_t declared_text(const program_t *program, text_place_t place);
        // Where a declaration's name stands, its file by its place among the debug info's; all zero without that.
        debug_position_t declared_place(const program_t *program, uint32_t index);
        core::string_view_t declared_kind_name(declared_kind_t kind);
        core::string_view_t member_kind_name(member_kind_t kind);

        bool has_debug(const program_t *program);
        // The range of the instruction at `offset` of the function at `function`: false without debug info, or when it
        // has no entry, which an instruction that can't trap never has.
        bool debug_range(const program_t *program, uint32_t function, uint32_t offset, source::range_t *range);
        // The same instruction's position (R15), false as debug_range is.
        bool debug_position(const program_t *program, uint32_t function, uint32_t offset, debug_position_t *position);
        // The debug info's files, in the order their indices name them; none without debug info.
        uint32_t debug_path_count(const program_t *program);
        core::string_view_t debug_path(const program_t *program, uint32_t file); // file < debug_path_count
        void destroy(program_t *program);

        // ---- building (bytecode_program.cpp) ------------------------------------------------------------------------

        // What building a part of a program gave: it is kept, the allocator refused, which is no fault of the input
        // (D8), or it passes one of the limits above, which the caller reports as its E99xx at the function's name.
        enum class built_t : uint8_t
        {
            kept = 0,
            refused,
            limited,
        };

        struct _function_record_t
        {
            uint32_t name_first;
            uint32_t name_length;
            uint32_t types_first;
            uint32_t parameter_count;
            uint32_t result_count;
            uint32_t write_back_count;
            uint32_t modes_first;
            uint32_t frame_size;
            uint32_t code_first;
            uint32_t code_count;
            uint32_t constants_first;
            uint32_t constants_count;
            uint32_t tables_first;
            uint32_t tables_count;
            uint32_t debug_first;
            uint32_t debug_count;
            uint32_t name_start;
            uint32_t name_end;
            debug_position_t name_position;
            uint32_t slots_first;
            uint32_t slots_count;
            uint32_t memory_size;
            uint32_t counted_first;
            uint32_t counted_count;
            uint32_t flags; // FUNCTION_* (plans/006-abstraction 01 R24)
            uint32_t inlined_first; // its inlined calls and their runs (plans/008-speed 03 T3)
            uint32_t inlined_count;
            uint32_t runs_first;
            uint32_t runs_count;
        };

        // A function with no source of its own (006/01 R24): a built-in's function the compiler makes. Its name's
        // position and each of its debug entries are the no-place form, all zero; a trap inside it is reported at the
        // innermost frame below it that has a place, and it is never a host's to call. No other bit is set.
        constexpr uint32_t FUNCTION_NO_SOURCE = 1u << 0;
        // Every bit a function's record may hold, which the verifier holds it to and the format's fingerprint names
        // (AQ387).
        constexpr uint32_t FUNCTION_FLAGS = FUNCTION_NO_SOURCE;

        // A program as it is built: functions one at a time, each begun, its instructions emitted, its constants and
        // tables added, and ended, then the whole laid out by `finish`. Everything is in the order given, so the same
        // input gives the same bytes (V13), and constants are interned in a map looked up and never iterated. The two
        // maxima can only lower the encoding's, a larger value or 0 being the encoding's own (R14), so a test reaches
        // E9912's and E9913's reports at small numbers through the one check each has here.
        struct builder_t
        {
            const allocator_t *allocator;       // 0 = the heap
            bool debug;                         // whether the program keeps debug info (R7), which changes no other byte
            // With debug info, an entry for every instruction, not only those that can trap: the compile-time
            // program's, each of whose instructions can trap by the budget (plans/006-abstraction 04 R30). Set by
            // codegen's `open_generation` alone, since no host's block holds such entries.
            bool every_row;
            // With debug info, an entry for each instruction a work budget can end a run at too (`ends_by_work`,
            // charges.h), for a program whose stretches will be summed (plans/007-boundary 06 B6).
            bool work_rows;
            uint32_t inlined_call; // whose rows are emitted, of the open function's inlined calls, from 1, or 0 (008/03 T3)
            bool inlined_no_source; // of a function with no source
            const source::registry_t *registry; // with debug info, the sources the ranges are in, which the positions are of
            uint32_t function_words_maximum;    // a function's code words, at most FUNCTION_WORDS_MAXIMUM
            uint64_t program_bytes_maximum;     // the block's bytes, at most PROGRAM_BYTES_MAXIMUM
            // Bytes `finish` counts to that limit though the block doesn't hold them: a struct constant's whole form,
            // which the optimized level alone reads, so both levels refuse a program alike (plans/006-abstraction 05
            // R16). Set by codegen.
            uint64_t counted_bytes;
            core::array_t<_function_record_t> functions;
            core::array_t<uint8_t> types;
            core::array_t<uint8_t> modes;
            core::array_t<uint64_t> constants;
            core::array_t<uint32_t> code;
            core::array_t<uint32_t> table_directory; // each table's first word in `tables`
            core::array_t<uint32_t> tables;
            core::array_t<char> names;
            core::array_t<uint32_t> entries;            // the debug entries: offset, start, end and the position's five words for each
            core::array_t<uint32_t> callable;           // the functions a host can call, each its index, its first form and their count
            core::array_t<uint32_t> entry_forms;        // each one's forms, a run
            core::array_t<char> root_path;              // the root module's
            core::array_t<uint32_t> type_defaults;      // four words a field with a default of its struct's own
            core::array_t<uint32_t> modules;            // what the program declares, as block.h has each section (05-3)
            core::array_t<uint32_t> declarations;
            core::array_t<uint32_t> members;
            core::array_t<uint32_t> documentation;
            core::array_t<uint32_t> annotations;
            core::array_t<uint32_t> declaration_places;
            core::array_t<uint8_t> declared_text;
            core::array_t<uint32_t> records;            // each record's first field and field count
            core::array_t<uint32_t> record_fields;
            core::array_t<uint32_t> record_alignments; // each record's, 8 at least, which a constant of it starts at
            core::array_t<uint32_t> record_layouts;    // each declared layout's words, a run
            core::array_t<slot_t> slots;
            core::array_t<inlined_call_t> inlined;     // each function's, a run
            core::array_t<inlined_run_t> inlined_runs; // the same
            core::array_t<uint32_t> memory_constants; // each struct constant's record, first byte, size, first reference and count
            core::array_t<uint32_t> constant_references; // each reference's offset, node and record (06 R36)
            core::array_t<uint8_t> memory_bytes;
            core::array_t<uint32_t> string_directory; // each string's header's offset in `strings`
            core::array_t<uint8_t> strings;           // each string's header and bytes, at a multiple of 8
            core::array_t<uint32_t> array_directory;  // each array's element type, first byte, length and size
            core::array_t<uint8_t> array_bytes;       // each array's elements, at a multiple of 8
            core::array_t<uint32_t> map_directory;    // each map's record, first byte, length, size and arrays before it
            core::array_t<uint8_t> map_bytes;         // each map's keys and then its values, at a multiple of 8
            core::array_t<text_form_t> text_forms;     // in containment order (R25)
            core::array_t<text_child_t> text_children; // each form's, a run, in the forms' order
            core::array_t<text_format_t> text_formats;
            core::array_t<char> text_names; // each form's name and then its children's, in the forms' order
            // What the program uses of its host (plans/007-boundary 01, 02): the types' forms, the constants' words,
            // the functions', their forms and their traps, the traps', and all their names (block.h).
            core::array_t<uint32_t> host_types;
            core::array_t<uint32_t> host_constants;
            core::array_t<uint32_t> host_functions;
            core::array_t<uint32_t> host_function_forms;
            core::array_t<uint32_t> host_function_traps;
            core::array_t<uint32_t> host_traps;
            core::array_t<char> host_names;
            // The signatures (plans/006-abstraction 01 R3): six words each (block.h), their types and modes laid in
            // `types` and `modes` after every function's, their slots in `signature_slots`; interned by content, each
            // hash's first in `_signature_pool` and the rest chained, so two equal signatures are always one entry.
            core::array_t<uint32_t> signatures;
            core::array_t<uint8_t> signature_types;
            core::array_t<uint8_t> signature_modes;
            core::array_t<slot_t> signature_slots;
            core::array_t<uint32_t> _signature_chain;            // each signature's next of its hash, or UINT32_MAX
            core::hash_map_t<uint64_t, uint32_t> _signature_pool; // a hash's first signature
            core::hash_map_t<uint32_t, uint32_t> _function_records; // each signature's function record
            // The method tables (plans/006-abstraction 02 R3): three words each (block.h), their functions in
            // `method_table_functions`; one for each pair of a held type and an interface, in first-use order.
            core::array_t<uint32_t> method_tables;
            core::array_t<uint32_t> method_table_functions;
            core::hash_map_t<uint64_t, uint32_t> _pool;        // the open function's constants, by bits, to their index
            core::hash_map_t<uint64_t, uint32_t> _memory_pool; // the struct constants, by their bytes' and record's hash
            core::hash_map_t<uint64_t, uint32_t> _string_pool; // the strings, by their bytes' hash
            core::hash_map_t<uint64_t, uint32_t> _array_pool;  // the arrays, by their element type's and bytes' hash
            core::hash_map_t<uint64_t, uint32_t> _map_pool;    // the maps, by their record's and bytes' hash
            core::hash_map_t<uint64_t, uint32_t> _format_pool; // the formats, by their words
            bool _open;
            bool _made; // by make_builder alone, so a builder made by hand, whose containers may take the heap, is
                        // refused at its first function (005/05 AQ134)
            bool _limited; // a part of the program passed a limit of its own (`limit_program`), so `finish` is limited
        };

        // A builder whose every container allocates from `allocator` (0 = the heap), with debug info from `registry`
        // when `debug`, its maxima as builder_t's say, and `map_seed` the seed of its maps (V13): the one way a builder
        // is made, so no part of a program's build escapes the allocator it is given (plans/005-data 05 R13).
        builder_t make_builder(const allocator_t *allocator, bool debug, const source::registry_t *registry, uint32_t function_words_maximum, uint64_t program_bytes_maximum, uint64_t map_seed);
        // Begins a function: its name, its name's range, for a trap at its entry, and its signature. The modes are one
        // for each parameter, or none for every parameter by value, the `&mutable` ones `write_back_count`. Limited
        // past PARAMETERS_MAXIMUM or RESULTS_MAXIMUM.
        [[nodiscard]] built_t begin_function(builder_t *builder, core::string_view_t name, source::range_t name_range, core::view_t<const type_t> parameters, core::view_t<const parameter_mode_t> modes, core::view_t<const type_t> results,
                                             uint32_t write_back_count);
        // The open function's next instruction's word offset, where a branch to it points.
        uint32_t here(const builder_t *builder);
        // Appends an instruction, and with debug info its range when it can trap or is a `step` or a `call`. Limited
        // when the function would pass the builder's code-word maximum.
        [[nodiscard]] built_t emit(builder_t *builder, const instruction_t &instruction, source::range_t range);
        // The function begun last marked as having no source (006/01 R24): its name's position and every entry it
        // gives from here on the no-place form, whatever range it is given. Its first call, before any `emit`.
        void mark_no_source(builder_t *builder);
        // An inlined call of the open function's (plans/008-speed 03 T3), in the table alone: whose rows it left, the
        // inlined call that it stood in, counted from 1, or 0, and where it was. `at` is the row that counts it (T19):
        // the next to be emitted, a `call_inlined` of one call, or one that stands, which then counts it too.
        [[nodiscard]] built_t add_inlined(builder_t *builder, uint32_t callee, uint32_t around, source::range_t range, uint32_t at);
        // How many the open function has, and how deep one stands, by its index.
        uint32_t inlined_count(const builder_t *builder);
        uint32_t inlined_level(const builder_t *builder, uint32_t index);
        // How many calls the open function's `call_inlined` at `at` counts.
        uint32_t counted_inlined(const builder_t *builder, uint32_t at);
        // Whose rows are emitted from here on: the open function's inlined call `call`, or the function itself, 0.
        void set_inlined(builder_t *builder, uint32_t call, bool no_source);
        // Whether the open function's instruction at `at` is a `step` with a `call_inlined` after it, which a loop's
        // round then goes past too (plans/008-speed 04 U3).
        bool counts_after_step(const builder_t *builder, uint32_t at);
        // The round over the array at `array`'s register that takes its next element, where the open function's
        // instruction at `at` is a `step` with that element's row after it, at `index`'s register (plans/008-speed 04
        // E); or `round_less_int32`.
        opcode_t round_after_step(const builder_t *builder, uint32_t at, uint8_t index, uint8_t array);
        // The rounds over an array (plans/008-speed 04 E), each by the row that it does after its `step`, and whether
        // that row, its two words, is the round's: of the array at `array`'s register, at the index in `index`'s.
        inline constexpr opcode_t ROUNDS_OVER_AN_ARRAY[] = {opcode_t::round_array_load, opcode_t::round_array_element, opcode_t::round_array_element_mutable};
        inline bool takes_element(opcode_t round, uint32_t word, uint32_t second, uint8_t index, uint8_t array)
        {
            const uint8_t row = round == opcode_t::round_array_load ? CODE<opcode_t::array_load> : round == opcode_t::round_array_element ? CODE<opcode_t::array_element> : CODE<opcode_t::array_element_mutable>;
            return (word & 0xFF) == row && (word >> 16 & 0xFF) == array && (round == opcode_t::round_array_load ? word >> 24 : second & 0xFF) == index;
        }
        // Whether a run can end at a row of the opcode: by a trap, or by the work that it counts (007-boundary 06).
        bool may_end(const builder_t *builder, opcode_t opcode);
        // Sets the second word of the open function's instruction at `at`, a branch's offset once its target is known.
        void patch(builder_t *builder, uint32_t at, uint32_t word);
        // The open function's pool index of a constant, interned by its bits.
        [[nodiscard]] bool add_constant(builder_t *builder, uint64_t bits, uint32_t *index);
        // Adds a jump table to the open function and gives its index there.
        [[nodiscard]] bool add_table(builder_t *builder, uint64_t low, core::view_t<const int32_t> offsets, int32_t default_offset, uint32_t *index);
        // Adds a record of `kind` and `fields`, each a scalar type or RECORD_BASE plus an earlier record's index (an
        // enum's each a payload's struct record), and gives its index. Limited past RECORDS_MAXIMUM.
        [[nodiscard]] built_t add_record(builder_t *builder, record_kind_t kind, core::view_t<const uint32_t> fields, uint32_t *index);
        // Adds a struct's record whose layout its host declares (plans/007-boundary 01 H5): `layout` its size, its
        // alignment and each field's offset, as `declared_layout` gives them back. Limited past RECORDS_MAXIMUM.
        [[nodiscard]] built_t add_declared_record(builder_t *builder, core::view_t<const uint32_t> fields, core::view_t<const uint32_t> layout, uint32_t *index);
        // Adds a fixed array's record (005/06 R2): `element` a scalar type or RECORD_BASE plus an earlier record's
        // index, and `length` its elements. Limited past RECORDS_MAXIMUM.
        [[nodiscard]] built_t add_fixed_record(builder_t *builder, uint32_t element, uint32_t length, uint32_t *index);
        // A signature of the program's (plans/006-abstraction 01 R3), interned by its whole content, and its index:
        // `slots` one for each address parameter, in parameter order. Limited past RECORDS_MAXIMUM, since a function
        // record names each.
        [[nodiscard]] built_t add_signature(builder_t *builder, const signature_t &signature, uint32_t *index);
        // The function record of a signature added (R1, R3): one for each signature, made at its first asking.
        [[nodiscard]] built_t add_function_record(builder_t *builder, uint32_t signature, uint32_t *index);
        // An interface's record (plans/006-abstraction 02 R3): a member word each, in source order, its signature's
        // index without the receiver, MEMBER_MUTABLE set where the member is `mutable`. Not interned: two interfaces of
        // the same members are two types (13).
        [[nodiscard]] built_t add_interface_record(builder_t *builder, core::view_t<const uint32_t> members, uint32_t *index);
        // Sets an interface record's member word (R3): its signature's index, MEMBER_MUTABLE set where the member is
        // `mutable`. So a record is made before its members' signatures, which may name it (`merge(other shape)
        // shape`), its words zero until each is set.
        void set_interface_member(builder_t *builder, uint32_t record, uint32_t member, uint32_t word);
        // The method table of `held` (a scalar or RECORD_BASE plus a record) seen as the interface `record` (R3): a
        // function's index for each of its members, in order, each taking the held value's address first. A new table
        // at each asking, its caller asking once a pair of the checker's types, since two pairs may lower to one record
        // and one held type (AQ442). Limited past RECORDS_MAXIMUM tables.
        [[nodiscard]] built_t add_method_table(builder_t *builder, uint32_t record, uint32_t held, core::view_t<const uint32_t> functions, uint32_t *index);
        // Sets an array record's element (06 R25): a scalar type or RECORD_BASE plus any record's index, a later one
        // included, so a type that holds an array of itself names its record through an array record made before it.
        void set_array_element(builder_t *builder, uint32_t record, uint32_t element);
        // Sets a map record's value (005/07 R12), as set_array_element sets an array's element: a type that holds a map
        // of itself names its record through a map record made before it. Its key stays an earlier record (R3).
        void set_map_value(builder_t *builder, uint32_t record, uint32_t value);
        // Declares a slot of the open function, in the order the function's slots are numbered.
        [[nodiscard]] bool add_slot(builder_t *builder, const slot_t &slot);
        // A struct constant of `record`, a node (06 R36): its own bytes and its references, three words each, as
        // memory_constant_t holds them; and its index, interned by record, bytes and references.
        [[nodiscard]] bool add_memory_constant(builder_t *builder, uint32_t record, core::view_t<const uint8_t> bytes, core::view_t<const uint32_t> references, uint32_t *index);
        // Whether a struct constant added has a place, as `constant_placed` of it in the program.
        bool constant_placed(const builder_t *builder, uint32_t index);
        // A string of the program's, valid UTF-8 within STRING_BYTES_MAXIMUM bytes, and its index, interned by its
        // bytes.
        [[nodiscard]] bool add_string(builder_t *builder, core::string_view_t bytes, uint32_t *index);
        // An array of the program's (plans/005-data 06 R1): `length` elements of type `element`, their bytes laid out
        // one after another, a string's word a string's index and an array's an earlier array's; its index, interned by
        // its element type and bytes.
        [[nodiscard]] bool add_array(builder_t *builder, uint32_t element, uint32_t length, core::view_t<const uint8_t> bytes, uint32_t *index);
        // A map of the program's, of a map's `record`, `length` entries, `bytes` its keys and then its values as
        // map_constant_t lays them out, made after the arrays added so far (R22), so every array and map its bytes name
        // is added before it; its index in `*index`, the same as an equal map's added before. False when the allocator
        // refused, nothing then kept.
        [[nodiscard]] bool add_map(builder_t *builder, uint32_t record, uint32_t length, core::view_t<const uint8_t> bytes, uint32_t *index);
        // A text form's child, as add_text_form takes it: a field's or a case's name, its form, and a payload-less
        // enum's case's value bits.
        // What a function form's child is, in its value's place: how a parameter is passed, by `parameter_mode_t`'s
        // numbers, or a result.
        constexpr uint32_t FUNCTION_RESULT = 3;

        struct text_child_input_t
        {
            core::string_view_t name;
            uint32_t form;
            uint64_t value;
        };

        // Adds a text form (R25) of `kind`, `name`, `operand` and `children`, after every form it names, and gives its
        // index. Limited past TEXT_FORMS_MAXIMUM.
        [[nodiscard]] built_t add_text_form(builder_t *builder, text_kind_t kind, core::string_view_t name, uint32_t operand, core::view_t<const text_child_input_t> children, uint32_t *index);
        // Sets a text form's child's form (06 R25): an array form's element may be any form, a later one included.
        void set_text_child_form(builder_t *builder, uint32_t form, uint32_t child, uint32_t child_form);
        // Records a type of the host's the program uses by its text form, and a constant of the host's as
        // `host_constant` gives it back (plans/007-boundary 01): the forms rising, and the names, each once. False when
        // an allocator refuses.
        [[nodiscard]] bool add_host_type(builder_t *builder, uint32_t form);
        [[nodiscard]] bool add_host_constant(builder_t *builder, const host_constant_t &constant);
        // The words of one in the builder's `host_functions` and `host_traps`.
        constexpr uint32_t HOST_FUNCTION_WORDS = 9;
        constexpr uint32_t HOST_TRAP_WORDS = 3;
        // Records a function of the host's the program calls, and a trap of the host's, as `host_function` and
        // `host_trap` give them back: after every constant, the functions by their modules, their types' names and
        // their own, rising, and then the traps by theirs. A compile-time program's stand in any order. False when an
        // allocator refuses.
        [[nodiscard]] bool add_host_function(builder_t *builder, const host_function_t &function);
        [[nodiscard]] bool add_host_trap(builder_t *builder, const host_trap_t &trap);
        // Lists a function made already among those a host can call, which `find` then finds by its name, with its
        // forms (`callable_t`). False when an allocator refuses.
        [[nodiscard]] bool add_callable(builder_t *builder, uint32_t function, core::view_t<const uint32_t> forms);
        // The root module's path (`root_path`), given once. False when an allocator refuses.
        [[nodiscard]] bool set_root_path(builder_t *builder, core::string_view_t path);
        // A struct's default that isn't all zero, by its form, after the one before it. False when an allocator
        // refuses.
        [[nodiscard]] bool add_type_default(builder_t *builder, const type_default_t &row);
        // What the program declares, given once, whole, its forms, functions and arrays the block's: each text kept
        // once, in the order the rows name them. False when an allocator refuses.
        [[nodiscard]] bool set_listing(builder_t *builder, const listing_t &listing);
        // The format of `form` and `specifier` (R27), interned by both, and its index. Limited past TEXT_FORMS_MAXIMUM.
        [[nodiscard]] built_t add_text_format(builder_t *builder, uint32_t form, const core::format_specifier_t &specifier, uint32_t *index);
        // Ends the open function with its frame's size in registers, its memory's in bytes, and its counted slots, a
        // run of `counted_count` memory slots from `counted_first`. Limited past FRAME_REGISTERS_MAXIMUM or
        // MEMORY_BYTES_MAXIMUM.
        [[nodiscard]] built_t end_function(builder_t *builder, uint32_t frame_size, uint32_t memory_size, uint32_t counted_first = 0, uint32_t counted_count = 0);
        // Drops the open function, or the function just ended, and everything begun for it: its name, signature, code,
        // constants, tables, debug entries and slots, and its place among the callable, so the next function begun
        // takes its index. A record, a struct constant or a string it added stays, interned for any function to use
        // (005/05 AQ136: codegen's back-off to a function's unoptimized form).
        void abandon_function(builder_t *builder);
        // Marks the program past a limit of one of its parts that the builder can't hold it to, which `finish` then
        // reports as `limited` (E9913): a constant map whose block would pass MAP_BYTES_MAXIMUM, whose bytes are never
        // made (the final list of 005/07-1's reading).
        void limit_program(builder_t *builder);
        // Lays out the program, its block from the builder's allocator. The builder can then be destroyed. Limited when
        // the block would pass the builder's block-byte maximum, or a part was past its own (`limit_program`).
        [[nodiscard]] built_t finish(const builder_t *builder, program_t *program);
        // The compile-time program's block (plans/006-abstraction 04 R3 (b), R19), which grows: each section laid out
        // with room after its entries, so a growth writes its new entries there and no standing byte moves or changes.
        // The types' and the modes' sections keep room between their two parts, the functions' and then the
        // signatures', so neither part's entries move: a signature's first type and first mode count from its part's
        // start, at the functions' part's room's end (`types_split`, `modes_split`). What the block holds of the
        // builder's arrays whose sizes the header does not give is `written`. No function of it is a host's to call, so
        // its name index is empty. The room is the compile-time program's alone: a host's block is never laid out so.
        struct block_room_t
        {
            uint64_t capacities[SECTION_COUNT]; // each section's bytes from its offset, its room among them
            uint32_t types_split;
            uint32_t modes_split;
            uint32_t function_types; // the builder's `types`, `modes`, `array_bytes` and `map_bytes` written
            uint32_t function_modes;
            uint32_t array_bytes;
            uint32_t map_bytes;
        };
        // Lays out the program as `finish` does, each section with room for as many bytes again as it holds (at least
        // 64), its block from the builder's allocator. Limited as `finish` is.
        [[nodiscard]] built_t finish_room(const builder_t *builder, program_t *program, block_room_t *room);
        // What `extend` gave: the builder's new entries written into the block's room; no room for them in one
        // section or more, the block unchanged (the caller lays it out anew with `finish_room`, every section's room
        // grown with its size); or the builder past a limit, as `finish` is.
        enum class extended_t : uint8_t
        {
            kept = 0,
            no_room,
            limited,
        };
        // Writes into `block`, laid out by `finish_room` and extended since only by `extend`, the builder's entries it
        // does not hold yet, each section's after its standing ones, and sets the header's sizes and function count.
        [[nodiscard]] extended_t extend(const builder_t *builder, uint8_t *block, block_room_t *room);
        // The maxima a builder holds to, its fields clamped to the encoding's (R14).
        uint32_t function_words_maximum(const builder_t *builder);
        uint64_t program_bytes_maximum(const builder_t *builder);
        void destroy(builder_t *builder);

        // ---- types as canonical sets (bytecode_verifier.cpp) --------------------------------------------------------

        // What the verifier knows of a register's bits (plans/003 08 R25): that they are in a set of canonical values,
        // one of eight that the types' canonical bits make, or the values that an int32 and a uint32 have alike (plans/
        // 008-speed 04 U13). Several types share one: a signed type's are its
        // sign-extended bits, an unsigned type's and bool's its zero-extended ones, float32's uint32's, and int64's,
        // uint64's and float64's every 64 bits. So a free conversion (07's R1) reads a register of one type as another
        // with nothing to do. bytecode_verifier.cpp gives their order, the join and the transfer, which the evaluator
        // and the table's cases use too.
        enum class type_set_t : uint8_t
        {
            boolean = 0, // 0 and 1
            uint8,
            int8,
            uint16,
            int16,
            natural, // 0 to 2^31 - 1, in every type of 32 and 64 bits an integer has
            uint32, // float32's too
            int32,
            all, // every 64 bits: int64's, uint64's and float64's
        };

        constexpr uint32_t TYPE_SET_COUNT = static_cast<uint32_t>(type_set_t::all) + 1;

        // A function's slots (plans/005-data 01), each of which a reference in the verifier's 16-bit register states
        // can name: past the states of not reached, the sets and unset, two a slot, read-only and mutable (R17; E9917
        // at codegen).
        constexpr uint32_t SLOTS_MAXIMUM = (UINT16_MAX - (TYPE_SET_COUNT + 2) + 1) / 2;

        type_set_t type_set(type_t type); // the set of the type's canonical bits
        // Whether every value of `set` is canonical for `type`, so a register of the set can be read as the type.
        bool set_within(type_set_t set, type_t type);
        // Whether some type of the class holds every value of `set`, so a register of it can be the class's operand.
        bool set_in_class(type_class_t type_class, type_set_t set);
        type_set_t join_sets(type_set_t first, type_set_t second); // the least set holding both
        bool in_set(type_set_t set, uint64_t bits);
        // How many of an instruction's reads, from its first in registers_of's order, its written set joins: a class
        // row's operands, abc_count's value and not its count; 0 for a row of one result type, a load, or an
        // instruction that writes no one value.
        uint32_t joined_reads(const instruction_t &instruction);
        // The set that an instruction writing one value, a call's results aside, writes, given the sets of its joined
        // reads: the one transfer (R18). A class row's is the greatest lower bound of its class's sets that hold its
        // operands' join; false when none does, or for a load of no type.
        bool result_set(const instruction_t &instruction, const type_set_t *operands, uint32_t count, type_set_t *result);

        // ---- the verifier (bytecode_verifier.cpp) -------------------------------------------------------------------

        // The verifier's rules (rules.inc), in the order it checks them.
        enum class rule_t : uint16_t
        {
#define PYCO_SCRIPT_RULE(name, description) name,
#include "rules.inc"
#undef PYCO_SCRIPT_RULE
        };

        constexpr uint32_t NO_FUNCTION = UINT32_MAX;
        constexpr uint32_t NO_OFFSET = UINT32_MAX;

        // Why a program is rejected (V3): the first rule it breaks in the order `verify` checks them, which rules.inc's
        // header gives (AQ13), its function, NO_FUNCTION for the block's own rules, and its instruction's word offset
        // there, NO_OFFSET for a record's and frame_exact.
        struct rejection_t
        {
            rule_t rule;
            uint32_t function;
            uint32_t offset;
        };

        // What verifying gave: accepted, rejected with a rejection, or refused by the allocator, which is never a
        // rejection (06-2's owed item).
        enum class verified_t : uint8_t
        {
            accepted = 0,
            rejected,
            refused,
        };

        // A test's options for `verify`, never set on the API's path (codegen and the API call the forms without them).
        // `audit_pins` (06 R43): at every row, each register's pins held to its live references and each use's answer
        // to the walk the counts replaced, read whole, an assert on any difference, on every preset; the walk runs
        // only then.
        struct verify_options_t
        {
            bool audit_pins;
            // The compile-time program's block, laid out with room (`finish_room`, plans/006-abstraction 04 R19): each
            // section where the room puts it, zeros to the next, the signatures' types and modes past the functions'
            // parts' room. Set only by `verify_resumable`, which no host reaches: a host's block with room is refused
            // (`layout`).
            bool room;
            // Every instruction a debug entry (`builder_t::every_row`): the compile-time program's, each of whose
            // instructions can trap by the budget (04 R30). Set only by `verify_resumable` and the suites' cases; a
            // host's block keeps an entry for each instruction that can trap and none for another.
            bool every_row;
            // Each stretch of the code summed (`verified_program_t`), which a run that charges reads.
            // `verify_resumable` always sums them, since only a constant's run reads its program.
            bool stretches;
            // Null, or where an accepted function's slots and its references' targets are counted together, by its
            // index: what SLOTS_MAXIMUM bounds, so a case holds codegen's count for E9917 to it (006/05 AQ622).
            uint32_t *places;
        };

        // Whether the VM can run `program` with no check but those plans/003 08 R1 leaves it: an accepted program
        // reads and writes only its own frames, code, pools and tables, every loop counts a step, and it is the one
        // form the builder makes of its functions (R5, R12, R16). `allocator` is the verifier's scratch, freed before
        // it returns; a rejection is in `rejection`.
        [[nodiscard]] verified_t verify(const allocator_t *allocator, const program_t *program, rejection_t *rejection);
        [[nodiscard]] verified_t verify(const allocator_t *allocator, const program_t *program, rejection_t *rejection, const verify_options_t &options);

        // A program `verify` accepted, held as the proof that it was (plans/003 09 R6): the only kind the VM runs. The
        // verifying `verify` below is the one function that fills `_program`, by moving an accepted block into it, so a
        // program codegen made or a loader read is verified once, and the VM's entry needs no check of its own (D5).
        // What a call needs of its callee (AQ137), one dense record a function, which verify makes once so the VM's
        // call reads it in one place rather than the block's sections.
        struct callee_t
        {
            const uint32_t *code;
            const uint64_t *constants;
            uint32_t frame_size;
            uint32_t memory_size;
            uint32_t parameter_count;
            uint32_t counted_count;
            // Its counted slots, side by side in its frame's memory (05 R19): their rows in the block, and the run
            // they fill, from `counted_place` for `counted_bytes`, a multiple of 8, since every counted record holds a
            // word. A call zeroes the run and a return releases each slot from these, with no function_t built
            // (06 R27).
            const slot_t *counted_slots;
            uint32_t counted_place;
            uint32_t counted_bytes;
            uint64_t unused[2]; // to 64 bytes, so a call finds its callee by a shift
        };
        static_assert(sizeof(callee_t) == 64, "a callee found by a shift (plans/008-speed 03 T13)");

        // Where a value of a host's function's call, or of an entry's, stands (plans/007-boundary 02, 03-2), one for
        // each parameter and then one for each declared result, as their forms are given: made once, so a call reads no
        // section.
        struct host_place_t
        {
            uint64_t size;      // its value's bytes, a scalar's or its record's
            uint32_t alignment; // and what they stand at a multiple of
            uint32_t form;
            uint32_t record; // its record, or NO_RECORD for a scalar
            type_t type;     // a scalar's; `address` for a record's
            parameter_mode_t mode; // a parameter's; `value` for a result
            bool result;
            bool writes;  // lent for writing, or a result
            bool checked; // its form holds a `bool`, a presence, a tag or an enum's value, which T6's walk tests (N1)
            bool counted; // it, or for a span an element, holds a string, an array, a map or an interface value
            bool own;     // an entry reads it in bytes of its own: a struct by value, a span's slot, a text's string
            uint8_t at;   // its register in the window; for a scalar result, its place among the results
            uint8_t back; // a scalar `&mutable` parameter's place among the results, where its value goes back
        };

        // A host's function as the run calls it (B1): the address and what it is given, which no block holds, set by
        // `set_host_function`, and the places of its values.
        struct host_callee_t
        {
            void (*called)(host_call_t *call, void *function_data);
            void *function_data;
            const type_t *results; // the registers' types it gives back: its scalar results', then its write-backs'
            const host_place_t *places;
            uint32_t parameter_count; // of `places`, the declared results' after them
            uint32_t declared_count;
            uint32_t argument_count; // the window's, its struct results' addresses among them
            uint32_t result_count;   // the registers it gives back
            uint32_t scalar_count;   // of those, its declared results', before its write-backs
            uint64_t scalars; // a bit for each of its first 64 parameters that a register holds, and not its address
            uint64_t all;     // and one for each declared result, of 64 at most
            bool settled;     // `all` says every result, and none of what it gives back can hold what its type hasn't
            bool walked;      // whether what it is lent for writing holds a byte T6's walk tests
            bool nests;              // `may_call_script`: it may start an entry before it returns (03)
            bool takes_function; // a parameter is a script's function, so a call of it is numbered (04-3)
            core::view_t<const uint32_t> traps; // those it may raise, rising
        };

        // A function a host can call, as `call` reads it (03-2).
        struct entry_callee_t
        {
            uint32_t function;
            uint32_t parameter_count; // of `places`, the declared results' after them
            uint32_t declared_count;
            const host_place_t *places;
            uint32_t written_count; // what the entry writes: its results, and its `&mutable` parameters
            uint32_t lent_count;    // those and its parameters by `&` and of records: all but what is read first of all
            uint32_t form;     // of a function that is given, `function` then UINT32_MAX; else NO_TYPE_FORM
            uint32_t captures; // the register past its values', where the address of what a given function captured goes
            bool plain;   // each parameter holds nothing T4's walk tests
            bool writes;  // a record is written, in place or as a result
            bool counted; // something written is `counted`, so what the entry makes may outlive it (T1)
            bool holds;   // a parameter is `counted`, so whose program its blocks are of is asked (T3)
            uint64_t own_size; // the bytes of its `own` places, each from a multiple of PLACE_ALIGNMENT
        };

        // How a whole write of a record counts (plans/005-data 05 R4, 06 R3, R26): not at all; a string's word or an
        // array's word, a leaf the VM counts where it stands; or a record holding one or more, its fields walked.
        enum class counting_t : uint8_t
        {
            none,
            string,
            array,
            walked,
            map,       // a map's word, released by its header (005/07)
            interface, // an interface slot's block word, the slot's first, released by its block (006/02 R1, R7)
        };

        // A fixed array record's shape, as the run reads it at every element (005/06-2b-b, AQ187, as R27 (A) gave a
        // call its record): its length, its element's type word and its element's size; for any other record, an
        // element of UINT32_MAX. In sixteen bytes, so each row finds its own by a shift (plans/008-speed 04 U12).
        struct alignas(16) fixed_shape_t
        {
            uint32_t length;
            uint32_t element;
            uint32_t stride;
        };

        // Who holds a program (plans/007-boundary 03 Q1): its host, and each context where a result of an entry of its,
        // a value made for one or the report of one's trap still stands, on any thread. Whoever lets go last frees it.
        struct holds_t
        {
            uint32_t count;
            void (*let_go)(holds_t *holds); // the last time: the program's own, given back by who made it
        };

        // A text form as a type its host reads: its name's hash and its name, `mover` or `[]gfx.point`, and the
        // declaration that made it, or NOT_LISTED; a hash of 0 for one that no declaration, entry or call names.
        struct form_type_t
        {
            uint64_t type;
            uint32_t name_first;
            uint32_t name_length;
            uint32_t declaration;
        };

        struct verified_program_t
        {
            program_t _program;
            holds_t *_holds; // null for a program nobody shares, which lives as long as its maker lets it
            callee_t *_callees; // each function's, as `function` reads it
            layout_t *_layouts; // each record's, laid out by `lay_out_records` (R6)
            uint32_t *_offsets; // each record field's, as record_fields numbers them
            // Each record's: no float and no byte of no field anywhere in it, so `==` compares its bytes (R8). A record
            // with a gap is compared field by field, so what a host's struct holds in its unnamed bytes, which a copy
            // carries whole, changes no answer (plans/007-boundary 01); so are an optional, whose value says nothing
            // where there is none, and an enum with a payload shorter than its union (AQ750).
            bool *_plain;
            // Each record's: a payload's, its enum's record and its case there (plans/005-data 03 C6), and NO_RECORD
            // for a record no enum lists.
            uint32_t *_payload_enumerations;
            uint32_t *_payload_cases;
            // Each record's counting: whether it is a string or an array or holds one anywhere (plans/005-data 05 R4,
            // 06 R3), so a whole write of it counts, and whether it is such a leaf itself, counted with no walk (R26).
            // A byte a record, not a list of its strings' places, which nesting could make exponential in its fields:
            // the VM walks a counted record's fields, as `==` does, in time its size bounds.
            counting_t *_counting;
            // Each record's fixed array shape (AQ187).
            fixed_shape_t *_fixed_shapes;
            // The program's arrays as the run reads them (plans/005-data 06 R1): each one's header, count
            // ARRAY_PROGRAMS, and its elements, its strings' and arrays' words addresses, in one allocation of
            // `_array_bytes` bytes; `_array_headers` each array's, or null for an empty one, whose word is 0.
            uint8_t *_arrays;
            array_header_t **_array_headers;
            // Each struct constant's place, what `constant_address` gives, a read-only reference the verifier lets no
            // row write (AQ286, plans/006-abstraction 05 R16): its own bytes in the block when nothing in it is
            // counted; else, for one a `constant_address` names, a copy of them as a `copy_constant` leaves them in a
            // slot, each word its program string's, array's or map's address; null for one with no place
            // (`constant_placed`) and for a counted one no row names. The copies stand side by side in
            // `_constant_copies`, `_constant_copy_bytes` bytes, at most the block's own constants', and a growth's in
            // an allocation of their own, so no place moves while the program lives. With the address sanitizer every
            // place is a copy's, poisoned bytes around it, so a read outside a constant stops the program.
            const uint8_t **_constant_places;
            uint8_t *_constant_copies;
            uint64_t _constant_copy_bytes;
            // The block's struct constants and strings as the run reads them, inline (06 R27): each constant's record,
            // offset and size, three words, and their bytes; each string's offset in `_strings`.
            const uint32_t *_constant_entries;
            const uint8_t *_constant_bytes;
            const uint32_t *_constant_references;
            const uint32_t *_string_offsets;
            const uint8_t *_strings;
            uint32_t _constant_count;
            uint32_t _string_count;
            uint64_t _array_bytes;
            uint32_t _array_count;
            // The program's maps as the run reads them (plans/005-data 07 R15): each one's block, count MAP_PROGRAMS,
            // built at load under seed 0, in one allocation of `_map_bytes` bytes; `_map_words` each map's word.
            uint8_t *_maps;
            uint64_t *_map_words;
            uint64_t _map_bytes;
            uint32_t _map_count;
            const allocator_t *_allocator;
            uint32_t _record_count;
            // The host's functions the program calls, in `host_function`'s order, all their places in one array, and
            // for each text form whether a value of it holds a byte T6's walk tests; and in place of each enum's
            // cases among the text children, their values in rising order, so one is found by halves (AQ706).
            host_callee_t *_host_callees;
            host_place_t *_host_places;
            // The callable functions', in the name index's order, and then one for each function form: how any function
            // of that type is entered, whichever a script gives its host (04-3).
            entry_callee_t *_entry_callees;
            host_place_t *_entry_places;
            bool *_checked_forms;
            uint64_t *_case_values;
            uint64_t *_given_traps; // for each trap of its host's, its whole name's hash, by which a function raises it
            uint32_t _host_callee_count;
            uint32_t _host_place_count;
            uint32_t _entry_callee_count;
            uint32_t _entry_place_count;
            uint32_t _checked_form_count;
            uint32_t _case_value_count;
            uint32_t _given_trap_count;
            uint32_t _field_count;
            uint32_t _function_count;
            // The compile-time program's, whose tables grow with it (plans/006-abstraction 04 R3 (b), R19): each
            // table's room, by its count's name, a table grown geometrically; and each growth's arrays and maps in
            // allocations of their own (`_grown_blocks`, three words each: its address, its bytes and its alignment),
            // since a standing one's address is held in words. A program verified once has each room its count and
            // none grown.
            uint32_t _record_room;
            uint32_t _field_room;
            uint32_t _function_room;
            uint32_t _constant_room;
            uint32_t _array_room;
            uint32_t _map_room;
            core::array_t<uint64_t> _grown_blocks;
            // What `host::give_functions` keeps of the host for the functions a call uses, by names alone, since a host
            // may be gone and another stand at its address (AQ714), and `host::keep_types` of the program's own (03-2):
            // each type's text form here by its name's hash; the names of its functions' parameters, one after the
            // other, with where each ends, in the order of `_host_places`; and the types a host makes values of, whose
            // names follow those.
            core::hash_map_t<uint64_t, uint32_t> _given_types;
            core::array_t<char> _given_names;
            core::array_t<uint32_t> _given_name_ends;
            core::array_t<uint64_t> _asked_types;
            // Each text form's as its host asks for it (05-3), by the form: `host::keep_types` keeps them.
            core::array_t<form_type_t> _form_types;
            core::array_t<char> _form_names;
            // Each word of the code's that begins an instruction: the steps from it to the end of its stretch, which
            // the VM that charges adds where a run arrives (plans/007-boundary 06 G5). A stretch ends with the row that
            // leaves the straight line, itself in it: a branch, a jump, a switch, a call of a script's function, a
            // return, a trap; a host's function is called inside one. Each row's cost is `instruction_steps`; a sum
            // past 2^32 - 1, more than any constant may take, counts as that many. Null for a program verified without
            // `stretches`. `_stretch_code` is the word the table's first stands for, the first function's first.
            uint32_t *_stretch_steps;
            const uint32_t *_stretch_code;
            uint32_t _stretch_room;
        };

        inline void hold(const verified_program_t *verified)
        {
            if (verified->_holds != nullptr)
            {
                core::add_relaxed(&verified->_holds->count, 1); // by one that holds it already
            }
        }
        inline void let_go(const verified_program_t *verified)
        {
            holds_t *holds = verified->_holds;
            if (holds != nullptr && core::subtract_ordered(&holds->count, 1) == 1)
            {
                holds->let_go(holds);
            }
        }

        // The function at `index`'s call record, inline, since every call reads it.
        inline const callee_t &callee(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_function_count, "a function of the program");
            return verified->_callees[index];
        }

        // The first function's, for a run that finds each of its callees from it.
        inline const callee_t *callees(const verified_program_t *verified)
        {
            return verified->_callees;
        }

        // The host's function at `index`, as the run calls it.
        inline const host_callee_t &host_callee(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_host_callee_count, "a function of the program's host");
            return verified->_host_callees[index];
        }
        // The function a host can call at `index` of the name index's (`callable`).
        inline const entry_callee_t &entry_callee(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_entry_callee_count, "a function a host can call");
            return verified->_entry_callees[index];
        }
        // The same of any function whose type has the form `form`, a host's function's parameter's.
        const entry_callee_t &given_callee(const verified_program_t *verified, uint32_t form);
        // Gives the program the host's function at `index`: its address and what each call of it is given. Before the
        // program is run, and once; `host_functions_given` is whether each has its own, without which no entry runs.
        void set_host_function(verified_program_t *verified, uint32_t index, void (*called)(host_call_t *call, void *function_data), void *function_data);
        bool host_functions_given(const verified_program_t *verified);
        // What a host's type or trap is known by wherever a pointer or a number would be some host's: its whole name's
        // hash, `[]scene.node` or `scene.refused`, the same in every host and every run. 0 is no name's: a host
        // refuses one that has it, as it refuses the second of two of one hash.
        uint64_t name_hash(core::string_view_t name);
        uint64_t host_trap_hash(const verified_program_t *verified, uint32_t index); // of the program's trap `index`
        // What a hash that two types are asked for by has for its form: neither's.
        constexpr uint32_t TWO_TYPE_FORMS = NO_TYPE_FORM - 1;
        // The text form of each type that the functions the program calls and those a host can call take, give or hold
        // (N5, 03-2), by its name's hash; NO_TYPE_FORM for any other. Given a host anew, the last's are forgotten
        // first, the names below too. False when the allocator refuses.
        void forget_host(verified_program_t *verified);
        [[nodiscard]] bool set_host_type_form(verified_program_t *verified, uint64_t type, uint32_t form);
        uint32_t host_type_form(const verified_program_t *verified, uint64_t type);
        // A form's name, its hash and its declaration, kept once and read in place (form_type_t).
        [[nodiscard]] bool keep_form_type(verified_program_t *verified, uint32_t form, uint64_t type, core::string_view_t name);
        void set_form_declaration(verified_program_t *verified, uint32_t form, uint32_t declaration);
        form_type_t form_type_kept(const verified_program_t *verified, uint32_t form);
        core::string_view_t form_type_name(const verified_program_t *verified, uint32_t form);
        // An array constant's elements as the program holds them, null for an empty one.
        const uint8_t *array_elements(const verified_program_t *verified, uint32_t index);
        // The name of each value of each of the host's functions in turn, an empty one for a result, and then that of
        // value `at` of function `index`; empty until they are kept. False when the allocator refuses.
        [[nodiscard]] bool keep_host_name(verified_program_t *verified, core::string_view_t name);
        core::string_view_t host_value_name(const verified_program_t *verified, uint32_t index, uint32_t at);
        // The name of a type the host's functions make values of, kept after every value's, for a breach that names it:
        // its place among them by its hash, UINT32_MAX for any other, and its name by that place, empty past them. The
        // second of two of one hash stands after the first, its own hash 0.
        [[nodiscard]] bool keep_asked_type(verified_program_t *verified, uint64_t type, core::string_view_t name);
        uint32_t asked_type(const verified_program_t *verified, uint64_t type);
        core::string_view_t asked_type_name(const verified_program_t *verified, uint32_t at);
        // Whether a value of `form` holds a byte T6's walk tests: a `bool`, a presence, a tag or an enum's value.
        bool form_checked(const verified_program_t *verified, uint32_t form);

        // ---- what a host wrote, held to its type (host_values.cpp, plans/007-boundary 02 T6, N1) --------------------
        //
        // Each names a type by its text form, of a program that calls its host's functions. A value of a wrong byte, a
        // `bool` or a presence neither 0 nor 1, a tag or an enum's value of no case, would be trusted by every read.

        // Whether a string's, an array's or a map's word names one of the program's own, which counts nothing: by its
        // place alone, so a word that names no block any more may be asked about.
        bool is_programs(const verified_program_t *verified, uint64_t word);
        // What a form's value is in a register or a field: a scalar type, or RECORD_BASE plus a record.
        uint32_t form_type(const program_t *program, uint32_t form);
        // Whether a scalar's bits are canonical and, for an enum, one of its cases'.
        bool scalar_holds(const verified_program_t *verified, uint32_t form, uint64_t bits);
        // Whether the value at `at`, laid out as its record, holds what its type can.
        bool value_holds(const verified_program_t *verified, uint32_t form, const uint8_t *at);
        // What is wrong of one that doesn't, where its first wrong byte stands and what it is, at the end of `said`:
        // `, element 7, its field `kind` holds 9, which is no case of `tag``.
        void say_wrong_value(const verified_program_t *verified, uint32_t form, const uint8_t *at, core::clipped_t *said);
        // The same, and where it does, every byte of it that holds nothing made zero, an empty optional's value and
        // what is past a case's payload, as every write of a program's leaves them.
        bool settle_value(const verified_program_t *verified, uint32_t form, uint8_t *at);

        // Verifies `program` as `verify` does; when it is accepted, moves its block into `verified`, `program` then
        // holding nothing, and otherwise leaves `program` as it was and `verified` empty.
        [[nodiscard]] verified_t verify(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified);
        [[nodiscard]] verified_t verify(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified, const verify_options_t &options);
        // The compile-time program's verification, which resumes (plans/006-abstraction 04 R3 (b), R19).
        // `verify_resumable` verifies `program`, a block `finish_room` laid out, from nothing, as `verify` does with
        // the room's option, moves its block into `verified`, and keeps its state in `*resumable`; after `extend` has
        // written a growth into that block, `verify_more` verifies what the growth added by the same rules, each check
        // starting where the last one's held, and grows `verified`'s tables by it, its growth's arrays and maps in
        // allocations of their own. On anything but `accepted` both are spent: destroy them. `verified` and its block
        // do not move while `*resumable` lives.
        struct resumable_t;
        [[nodiscard]] verified_t verify_resumable(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified, resumable_t **resumable);
        [[nodiscard]] verified_t verify_more(resumable_t *resumable, verified_program_t *verified, rejection_t *rejection);
        void destroy(resumable_t *resumable);
        // The verified block of the compile-time program, which `extend` writes into.
        uint8_t *grown_block(verified_program_t *verified);
        // Whether two verified programs of one block, one verified from nothing and one grown to it, hold the same
        // tables (plans/006-abstraction 04 R19's equality): every record's layout, offsets, marks, counting, shape and
        // payloads, every function's call record and stretches, and every array, map and constant's place as the run
        // reads them, each word that names a program's array or map compared by the one it names. On a difference its
        // text is in `message`.
        [[nodiscard]] bool verified_alike(const verified_program_t *whole, const verified_program_t *grown, core::string_builder_t *message);
        // Whether its stretches are summed, so a run that charges may take it (verify_options_t).
        inline bool has_stretches(const verified_program_t *verified)
        {
            return verified->_stretch_steps != nullptr;
        }

        // Where the steps of a stretch stand, from where its first instruction does (`stretch_steps`): one number, so a
        // run keeps one register for the table. A growth moves the table, never a run's.
        inline uintptr_t stretch_bias(const verified_program_t *verified)
        {
            PYCO_SCRIPT_ASSERT(verified->_stretch_steps != nullptr, "a program whose stretches are summed (verify_options_t)");
            return reinterpret_cast<uintptr_t>(verified->_stretch_steps) - reinterpret_cast<uintptr_t>(verified->_stretch_code);
        }
        inline uint32_t stretch_steps(uintptr_t bias, const uint32_t *code)
        {
            return *reinterpret_cast<const uint32_t *>(bias + reinterpret_cast<uintptr_t>(code));
        }
        // The verified program's block, which the accessors above read.
        const program_t *program(const verified_program_t *verified);
        // A record's layout from the verified program's own table, inline, since every whole write asks (06 R27).
        inline layout_t record_layout(const verified_program_t *verified, uint32_t record)
        {
            PYCO_SCRIPT_ASSERT(record < verified->_record_count, "a record of the program");
            return verified->_layouts[record];
        }

        // A fixed array record's shape from the verified program's own table, inline, since every element row asks
        // (AQ187).
        inline fixed_shape_t fixed_shape(const verified_program_t *verified, uint32_t record)
        {
            PYCO_SCRIPT_ASSERT(record < verified->_record_count && verified->_fixed_shapes[record].element != UINT32_MAX, "a fixed array record of the program");
            return verified->_fixed_shapes[record];
        }

        // A struct constant and a string of the block, as `memory_constant` and `string` give them, inline for the run
        // (06 R27).
        inline memory_constant_t memory_constant(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_constant_count, "a struct constant of the program");
            const uint32_t *entry = verified->_constant_entries + 5 * index;
            return {.record = entry[0], .bytes = {.data = verified->_constant_bytes + entry[1], .count = entry[2]}, .references = {.data = verified->_constant_references + 3 * entry[3], .count = 3 * entry[4]}};
        }

        // A struct constant's place (AQ286), the address `constant_address` puts in its register: its own bytes, or its
        // copy where it is counted or the address sanitizer watches the reads. Null for a constant no
        // `constant_address` may name, or for a counted one that none does.
        inline const uint8_t *constant_place(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_constant_count, "a struct constant of the program");
            return verified->_constant_places[index];
        }

        inline const string_header_t *string(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_string_count, "a string of the program");
            return reinterpret_cast<const string_header_t *>(verified->_strings + verified->_string_offsets[index]);
        }

        // A field's offset, from the verified program's own table.
        uint32_t field_offset(const verified_program_t *verified, uint32_t record, uint32_t field);
        bool record_plain(const verified_program_t *verified, uint32_t record);
        // A payload record's enum record and its case there, which `make_case` and `unpack_case` name it by (C6), or
        // its optional's record and OPTIONAL_SOME (plans/005-data 04 R5).
        uint32_t payload_enumeration(const verified_program_t *verified, uint32_t record);
        uint32_t payload_case(const verified_program_t *verified, uint32_t record);
        // An optional record's presence byte's offset: its payload's size, just past it.
        uint32_t presence_offset(const verified_program_t *verified, uint32_t record);
        // How a record counts, and whether it is a string or an array or holds one (plans/005-data 05 R4, 06 R3):
        // inline, since every whole write of a record asks (R26).
        inline counting_t record_counting(const verified_program_t *verified, uint32_t record)
        {
            PYCO_SCRIPT_ASSERT(record < verified->_record_count, "a record of the program");
            return verified->_counting[record];
        }

        inline bool record_counted(const verified_program_t *verified, uint32_t record)
        {
            return record_counting(verified, record) != counting_t::none;
        }
        // The word of the program's array at `index` (plans/005-data 06 R1): its header in the verified program's own
        // memory, or 0 when it is empty.
        uint64_t array_word(const verified_program_t *verified, uint32_t index);
        // The word of the program's map at `index` (plans/005-data 07 R1, R15): its block in the verified program's own
        // memory, built at load under seed 0.
        uint64_t map_word(const verified_program_t *verified, uint32_t index);
        // What a key's walk reads (maps.cpp, plans/005-data 07 R22): the program's records, each field's offset by its
        // record's first field (`wide` the verifier's, `narrow` the verified program's, one of them set), and a
        // string's word as its header's address, or, `indexed`, as a constant holds it before the loader translates it:
        // 0 for the empty string, else the block's string index plus 1. So the check-only verifier and the loader order
        // and compare keys by one walk, and give one verdict. Indexed, `string_hashes` and `string_ranks` are the
        // strings' (`map_rank_strings`, by word): a string part's hash under seed 0 is read from them, never from its
        // bytes, and two string parts are ordered by their ranks, so no key's string is read twice (AQ247). Indexed
        // with `string_hashes` and no ranks, a growth of the compile-time program's (plans/006-abstraction 04 R3 (b)),
        // whose strings are not ranked again: two string parts are ordered by their hashes, then their lengths, then
        // their bytes, which is the ranks' order (`map_rank_strings`).
        struct map_keys_t
        {
            const program_t *program;
            const uint64_t *wide;
            const uint32_t *narrow;
            bool indexed;
            const uint64_t *string_hashes;
            const uint32_t *string_ranks;
        };

        map_keys_t map_keys_of(const verified_program_t *verified);
        // The block's strings ranked for its constant maps (plans/005-data 07 R15, AQ247), each by its word as a
        // constant holds it, 0 the empty string's and i + 1 string i's: its hash under seed 0 into `hashes`, its bytes
        // read once; then the words sorted by hash and length, reading no byte, and each run of one hash and one length
        // by its bytes on its own (heaps' sorts in `order`), and each given a rank in `ranks`, equal strings one rank,
        // unequal ones in that order. A run of r strings of L bytes costs its own sort's comparisons times L, and r
        // times L is those strings' bytes, so the work is the pool's bytes times a log, whatever they hash to. Each
        // array holds string_count(program) + 1 words.
        void map_rank_strings(const program_t *program, uint64_t *hashes, uint32_t *ranks, uint32_t *order);
        uint64_t map_hash(const map_keys_t &keys, uint32_t type, const uint8_t *key, uint64_t seed);
        int32_t map_keys_order(const map_keys_t &keys, uint32_t type, const uint8_t *left, const uint8_t *right);
        // A map key's hash under `seed` (plans/005-data 07 R3, AQ243; maps.cpp): an integer's, a `bool`'s or a
        // payload-less enum's `core::mix64(bits ^ seed)`; a string's `core::hash_bytes(bytes, length, seed)`; a
        // record's the keyed chain from `mix64(seed ^ MAP_CHAIN)`, each part (a field's scalar or string, an enum's
        // tag, then its case's fields) mixed in by `mix64(hash ^ part's hash)`. `key` is the key's bytes, `type` its
        // type word.
        uint64_t map_hash(const verified_program_t *verified, uint32_t type, const uint8_t *key, uint64_t seed);
        // Whether two keys of `type` are equal (R3's kinds): their scalars' bits, their strings' bytes, an enum's tag
        // and then its case's fields.
        bool map_keys_equal(const verified_program_t *verified, uint32_t type, const uint8_t *left, const uint8_t *right);
        // What a key's hash or comparison reads, by the same walk (plans/006-abstraction 04 R24, AQ502, AQ517): its
        // bytes, 8 for each scalar part, an enum's tag included, and each string part's length; and the turns the walk
        // takes over a record's parts, a scalar's or a string's own key taking none. What the charging VM charges
        // for a key hashed, and twice of for one compared; it reads the key and changes nothing.
        struct map_key_size_t
        {
            uint64_t bytes;
            uint64_t visits;
        };
        map_key_size_t map_key_size(const verified_program_t *verified, uint32_t type, const uint8_t *key);
        // Two keys' order, -1, 0 or 1, a total order whose 0 is `map_keys_equal`'s: part by part, a scalar's bits as
        // unsigned, a string by its length and then its bytes, or, indexed and ranked, by its rank (R15, AQ247).
        int32_t map_keys_order(const verified_program_t *verified, uint32_t type, const uint8_t *left, const uint8_t *right);
        // A map entry's layout for `key` and `value`, type words (R1, maps.cpp): its stored hash, its key at
        // MAP_KEY_OFFSET, its value at the next multiple of the value's alignment from the key's, the entry rounded to
        // the larger of the two alignments, 8 at least. The loader's blocks and the run's share it, so a copy moves an
        // entry's bytes whole.
        void map_entry_layout(const verified_program_t *verified, uint32_t key, uint32_t value, uint32_t *entry_bytes, uint32_t *value_offset);
        // The same arithmetic from the key's and the value's layouts, in 64 bits: what the verifier holds a constant
        // map's block to before there is a verified program (AQ246).
        constexpr void map_entry_layout_of(const layout_t &key, const layout_t &value, uint64_t *entry_bytes, uint64_t *value_offset)
        {
            uint64_t alignment = value.alignment == 0 ? 1 : value.alignment;
            uint64_t larger = key.alignment > alignment ? key.alignment : alignment;
            uint64_t whole = larger > 8 ? larger : 8;
            *value_offset = MAP_KEY_OFFSET + (key.size + alignment - 1) / alignment * alignment;
            *entry_bytes = (*value_offset + value.size + whole - 1) / whole * whole;
        }
        // Whether a map's block holds its rules (plans/005-data 07 R1, R2, R14, R15), the one check the tests hold
        // every block to, the loader's and the run's: its length at most what it used and that at most its room; its
        // index `map_index_bits` of its room; each entry dead (its stored hash 0, its bytes zero) or live (its stored
        // hash its key's under its seed with the low bit set), its live ones its length; each slot of its index empty
        // or naming an entry it used, its high 32 bits the entry's hash's; each live entry named by one slot, reached
        // from its home with no empty slot between. Linear in its slots and entries, each probe's length at most.
        bool map_block_holds(const verified_program_t *verified, const map_header_t *header);
        // The index's bits for room of `capacity` entries: its slots at least twice the room, at least 2.
        constexpr uint32_t map_index_bits(uint64_t capacity)
        {
            uint32_t bits = 1;
            while ((uint64_t{1} << bits) < 2 * capacity)
            {
                bits++;
            }
            return bits;
        }
        // A map's block's bytes with room for `capacity` entries of `entry_bytes` and an index of `index_bits`: its
        // header, its entries' room and its index, in 64 bits. The run's blocks, the loader's and the verifier's hold
        // to MAP_BYTES_MAXIMUM by it alike (AQ246).
        constexpr uint64_t map_block_bytes(uint64_t capacity, uint64_t entry_bytes, uint32_t index_bits)
        {
            return sizeof(map_header_t) + capacity * entry_bytes + (sizeof(uint64_t) << index_bits);
        }
        void destroy(verified_program_t *verified);

        // The most scratch `verify` takes from its allocator (R19), every array of it sized exactly: for a program
        // whose largest function has `words` words of code, its tables `entries` entries and defaults and `tables`
        // tables, at most VERIFY_SCRATCH_PER_WORD a word (the worst a frame of 256 with a block at every one-word
        // instruction: each block's 588, of which 512 are its states, two bytes a register since a reference names its
        // slot (plans/005-data 01 R17), 64 its sets and 12 its indexes, the write graph's 62 for an instruction, the
        // walks' 21 for a word, and the slots' dominance's 76 a block and 4 an edge (R18)), 8 a table's entry (its
        // edge's 4 among them) and 1 a table; for the program's records and their fields, a record's layout (16) and
        // its enum, a payload's (4, plans/005-data 03 C6), whether it is counted (1, 05 R4) and whether a map's key may
        // be of it (1, 07 R3), and whether a host's type names it (1, 007/01), and a field's offset (8); for the
        // largest function's slots, each one's written depth and log (8); for the text forms, each one's value's type
        // (4, 05 R25), whether a type of the host's names it and its place in the walk from those (5, 007/01); for the
        // longest constant map, its keys' order (4 an entry, 07 R22, whose entries are each at least a byte of the
        // block, AQ246); for the block's strings, where it has a map, each one's hash, rank and place in their sort
        // (16, AQ247, each string at least 20 bytes of the block), and the empty string's; and VERIFY_SCRATCH_FIXED,
        // 1,040 of it the walk a constant's fields take, two words a level of RECORD_DEPTH_MAXIMUM and one (R21). No
        // function is larger than its block's code, tables and slots, and the records and the forms (24 bytes each) are
        // the block's, so a host loading a block (D18) can give an allocator of 188 bytes a byte of the block and 1,136
        // more, and a refusal is `refused` (D8).
        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 751;
        constexpr uint64_t VERIFY_SCRATCH_PER_TABLE_ENTRY = 8;
        constexpr uint64_t VERIFY_SCRATCH_PER_TABLE = 1;
        constexpr uint64_t VERIFY_SCRATCH_PER_RECORD = 23;
        constexpr uint64_t VERIFY_SCRATCH_PER_FIELD = 8;
        constexpr uint64_t VERIFY_SCRATCH_PER_SLOT = 8;
        constexpr uint64_t VERIFY_SCRATCH_PER_TEXT_FORM = 9;
        constexpr uint64_t VERIFY_SCRATCH_FIXED = 1136;
        // A constant map's keys' order as the verifier sorts them, a word an entry of the longest map (07 R22).
        constexpr uint64_t VERIFY_SCRATCH_PER_MAP_ENTRY = 4;
        // A string's hash, rank and place in their sort, where the block has a map (AQ247), the empty string's among
        // the fixed.
        constexpr uint64_t VERIFY_SCRATCH_PER_STRING = 16;

        constexpr uint64_t verify_scratch_bound(uint64_t words, uint64_t entries, uint64_t tables, uint64_t records = 0, uint64_t fields = 0, uint64_t slots = 0, uint64_t text_forms = 0, uint64_t map_entries = 0,
                                                uint64_t strings = 0)
        {
            return VERIFY_SCRATCH_PER_WORD * words + VERIFY_SCRATCH_PER_TABLE_ENTRY * entries + VERIFY_SCRATCH_PER_TABLE * tables + VERIFY_SCRATCH_PER_RECORD * records + VERIFY_SCRATCH_PER_FIELD * fields +
                   VERIFY_SCRATCH_PER_SLOT * slots + VERIFY_SCRATCH_PER_TEXT_FORM * text_forms + VERIFY_SCRATCH_PER_MAP_ENTRY * map_entries + VERIFY_SCRATCH_PER_STRING * strings + VERIFY_SCRATCH_FIXED;
        }
        uint32_t rule_count();
        core::string_view_t rule_name(rule_t rule); // as rules.inc names it: "record_frame"
        core::string_view_t rule_text(rule_t rule); // what a program it rejects does

        // ---- the text writer (text_writer.cpp) ----------------------------------------------------------------------

        enum class text_written_t : uint8_t
        {
            written = 0,
            too_long, // past the limit, with `out` as it was
            refused,  // the allocator refused, with `out` as it was
        };

        // The library's writer of a value's text form (10, plans/005-data 05 R25, R27), one of the three R25 compares:
        // appends to `out` the value of format `format`'s form, by that format's specifier, walking its record by the
        // verified program's layouts and the form's names. `value` is a register's bits for a scalar's or an
        // enumeration's form, and otherwise the address of the record's bytes, as a reference holds it; a string's word
        // there points at its header, as the VM holds one. The text is held to `limit` bytes after each piece, a name,
        // a scalar or 64 KiB of a string, so it passes the limit by at most one piece, on a walk of its own bounded by
        // RECORD_DEPTH_MAXIMUM, never allocated. A tag of no case is written as its integer.
        [[nodiscard]] text_written_t append_text(core::string_builder_t *out, const verified_program_t *verified, uint32_t format, uint64_t value, uint64_t limit);

        // ---- the disassembler (disassembler.cpp) --------------------------------------------------------------------

        // The program as text, for golden tests: each function's index, name, signature, frame, constants and tables,
        // then its instructions, one a line at its word offset, a register as `r3`, a branch's target as `-> 12`, and
        // an instruction's source range as `@line:column` when the program has debug info and `registry` is given. The
        // format is stable: tests compare it byte for byte. False when `out` can't grow, or an instruction does not
        // decode, whose offset it then names.
        [[nodiscard]] bool disassemble(const program_t *program, const source::registry_t *registry, core::string_builder_t *out);
    } // namespace bytecode
} // namespace pyco_script
