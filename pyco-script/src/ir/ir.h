#pragma once
// ir/ir.h - Pyco Script's SSA IR (plans/003 06): what the checker's resolved model is lowered to, target-independent
// and typed, before any target's code. It builds on semantic/ (V1) and reads only its model (V2, 05 R8): never a name
// or a type's spelling (L3).
//
// A program is every function of every module, in symbol id order, each called by its index (R1). A function is SSA
// over block arguments: a block has parameters, and each edge of a terminator passes one value for each parameter of
// its target, so no phi keeps a predecessor list. Its values (block parameters, instruction results and constants) are
// one id space, each of one IR type, and an instruction has any number of results, so a call defines one per result.
// Everything is held in flat arrays per function, indexed and never pointed into (D8).
//
// Beside the graph, the builder keeps a tree of structured regions on SPIR-V's merge-block model (R2): the function's,
// a selection's for each `if` chain, ternary, `&&` or `||` chain and `assert`, and a loop's for each loop. An exit that
// model has no form for, a `return` from inside a region, a labelled jump past a loop, or an edge of a defer chain, is
// recorded on each region it leaves. The verifier holds the regions and the graph to each other (R6), and the bytecode
// target ignores them in M3.

#include "../semantic/semantic.h"
#include "../bytecode/bytecode.h"

namespace pyco_script
{
    namespace ir
    {
        // ---- types --------------------------------------------------------------------------------------------------

        // The IR's own types (R1): the 11 scalar types at fixed handles, with their signedness, since a trap depends on
        // it, and from TYPE_COUNT on a program's structs, each its index in the program's `structures` past them
        // (005/01 R3). None of the checker's untyped kinds reaches the IR. A struct is never an SSA value: it lives in
        // a slot (below), which only the slot operations read and write.
        struct type_t
        {
            uint32_t _value;
        };

        inline bool same(type_t first, type_t second)
        {
            return first._value == second._value;
        }

        constexpr type_t TYPE_NONE = {0};
        constexpr type_t TYPE_BOOL = {1};
        constexpr type_t TYPE_INT8 = {2};
        constexpr type_t TYPE_INT16 = {3};
        constexpr type_t TYPE_INT32 = {4};
        constexpr type_t TYPE_INT64 = {5};
        constexpr type_t TYPE_UINT8 = {6};
        constexpr type_t TYPE_UINT16 = {7};
        constexpr type_t TYPE_UINT32 = {8};
        constexpr type_t TYPE_UINT64 = {9};
        constexpr type_t TYPE_FLOAT32 = {10};
        constexpr type_t TYPE_FLOAT64 = {11};
        constexpr uint32_t TYPE_COUNT = TYPE_FLOAT64._value + 1;

        bool is_scalar(type_t type);     // bool or a number
        bool is_structure(type_t type);  // a program's struct
        bool is_integer(type_t type);    // int8 to uint64
        bool is_signed(type_t type);     // the signed integers
        bool is_float(type_t type);      // float32 and float64
        uint32_t bit_width(type_t type); // a scalar's bits; bool's 8
        // A scalar type as core's evaluator reads its bits.
        core::scalar_kind_t scalar_kind(type_t type);
        core::string_view_t type_name(type_t type); // a scalar's as the dump writes it: "int32"
        // The IR's type of a scalar type of the checker's; TYPE_NONE for any other.
        type_t type_of(semantic::type_t type);

        // ---- traps --------------------------------------------------------------------------------------------------

        // Every trap an operation may raise (R3): 03's four, 04's `assertion_failed`, the limits' three, a call's room
        // among them (plans/003 09 R2), and 08's two, appended at the end (005/04 R11).
        enum class trap_t : uint32_t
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
            none_unwrapped,    // `must` of an empty optional (08)
            failure_unwrapped, // `must` of a failed result (08)
            index_out_of_bounds, // a string's `byte(i)` or slice outside it (10, plans/005-data 05)
            string_boundary,     // a string's slice whose end falls inside a character's bytes (10)
            array_empty,         // `pop()` of an empty array (09, plans/005-data 06 R16)
            empty_separator,     // `split("")` (10, plans/005-data 06 R16)
            invalid_step,        // a `for` whose `by` step is zero when the loop starts (09, plans/005-data 06 R13)
            negative_count,      // `reserve(count)` below 0 (09, plans/005-data 06-2c)
            empty_interface,     // a member called on a zero interface slot (plans/006-abstraction 02 R4)
            host_trap,           // one of the host's own, raised by its function (20, plans/007-boundary 02)
            host_breach,         // what a host's function did that its declaration doesn't allow (02 T7)
            no_host,             // a host's function called in a constant's run (18, 02 B8)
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

        core::string_view_t trap_name(trap_t trap); // as 03 and the runner's tags write it: "integer_overflow"
        // The trap core's evaluator reports, as the IR names it.
        trap_t trap_of(core::scalar_trap_t trap);

        // ---- operations (operations.inc) ----------------------------------------------------------------------------

        enum class opcode_t : uint32_t
        {
#define PYCO_SCRIPT_OPERATION(name, dump_name, form, operand_types, traps, evaluated, destination) name,
#include "operations.inc"
#undef PYCO_SCRIPT_OPERATION
        };

        // What an instruction of an operation holds: its value operands, its results, its slot accesses (R3), and a
        // terminator's edges.
        enum class form_t : uint32_t
        {
            unary,         // one operand, one result of its type
            binary,        // two operands of one type, one result of it
            ternary,       // three operands of one type, one result of it
            shift,         // a value and a count of any integer type; one result of the value's type
            comparison,    // two operands of one type; a bool
            overflow,      // two integer operands of one type; a bool: whether its tested operation traps on them
            fits,          // one operand; a bool: whether its conversion to the immediate's scalar type holds it
            conversion,    // one operand; one result of the type converted to
            step,          // nothing: a count of V14's
            call,          // the callee's parameters; its results, write-backs included; the immediate is its index
            host_call,     // as `call`; the immediate is a host's function's index (plans/007-boundary 02 B2)
            jump,          // one edge
            branch,        // a bool; an edge for true, then one for false
            switch_branch, // a selector, then a constant for each edge but the last; the edge of the first equal
                           // constant, or else the last
            return_values, // one value for each of the function's scalar results, write-backs included
            trap,          // nothing; the immediate is its trap_t
            trap_message,  // one access to a string, the trap's message; the immediate is its trap_t (005/05 R28)
            load,          // one access to a scalar; one result of its type
            store,         // one access to a scalar, and one operand of its type
            copy,          // two accesses of one struct type: the destination, then the source
            copy_constant, // one access to a struct; the immediate is the program's constant of its type
            zero,          // one access to a struct, every scalar of it made zero (005/01 R18)
            compare,       // two accesses of one struct type; a bool
            make_case,     // an access to an enum slot, written whole, then one to the case's payload slot, an empty one's
                           // too, as bytecode's row names the case by it (005/03 R9, C6); the immediate is the case
            unpack_case,   // an access to a payload slot, written whole, then one to an enum slot; the immediate is the
                           // case, whose payload it copies when the tag is that case, and zeros otherwise
            make_case_of,  // an access to an enum slot or an optional's, written whole, and one operand, the one scalar
                           // that the case's payload is; the immediate is the case (plans/008-speed 02 S15)
            append,        // two accesses to strings: the destination, appended to, then the piece (005/05)
            join,          // three accesses to strings: the destination, written whole, then the two joined
            measure,       // one access to a string; its length, an int32 (`int`), which R1's bound keeps below 2^31
            byte,          // one access to a string, and an int32 offset; the byte there, a uint8
            slice,         // two accesses to strings: the destination, written whole, then the source; two int32
                           // offsets, its first and its last; the immediate is 1 when the last is in the slice
            decode,        // one access to a string, and an int32 offset; an int32: the code point there, or the next
                           // one's offset
            move,          // two accesses of one struct type: the destination, written whole, then the source, left
                           // zero
            find,          // three accesses: a `?int` written whole, then the string searched and the one sought (005/05)
            trim,          // two accesses to strings: the destination, written whole, then the source
            text,          // an access to a string, appended to, then the value: an access to a struct's slot, or one
                           // operand of a scalar type, as its text type's `type` is; the immediate is that text type,
                           // and `specifier` its format specifier (005/05 R25, R27)
            strings_call,  // 22's (005-data 10 R5), by the immediate's function (core::strings_function_t): the
                           // destination written whole, then the sources; `to_upper` and `to_lower` a string from a
                           // string, `repeat` a string from a string and an int32 count, `join` a string from a
                           // []string and a separator, the paddings a string from a string and two int32 operands,
                           // the width and the fill, `from_bytes` a ?string from a []uint8, `to_bytes` a []uint8 from
                           // a string
            // Arrays (005/06): each array access an array slot's, an index an operand of any integer type, compared
            // in full; no element's address anywhere (R4).
            array_measure,      // one access to an array; its length, an int32
            array_load,         // one access to an array, and an index; the element, of its scalar type
            array_store,        // one access to an array, written in it, then an index and the element's value
            array_push,         // one access to an array, grown, and the element's value
            array_pop,          // one access to an array, shrunk; its last element, of its scalar type
            array_slice,        // two accesses to arrays of one type: the destination, written whole, then the source;
                                // two int32 bounds, its first and its last; the immediate is 1 when the last is in it
            array_record_load,  // an access to the element's slot, written whole, then one to the array; an index
            array_record_store, // an access to the array, written in it, then one to the element's slot; an index
            array_record_push,  // an access to the array, grown, then one to the element's slot
            array_record_pop,   // an access to the element's slot, written whole, then one to the array, shrunk
            array_split,        // three accesses: a []string written whole, then the string split and the separator
            array_call,         // 09's other methods, one an operation (005/06-2c), its accesses and operands by its method
                                // and its element (a scalar's value an operand, a record's a slot): see operations.inc
            // Fixed arrays (005/06 R2), inline in their slot: each fixed access a fixed array's place, an index an
            // operand of any integer type, compared in full in its own type against the length (R8), a constant one
            // too, so no path ever steps into an element (R4, 06-3's element references).
            fixed_load,         // one access to a fixed array, and an index; the element, of its scalar type
            fixed_store,        // one access to a fixed array, written in it, then an index and the element's value
            fixed_record_load,  // an access to the element's slot, written whole, then one to the fixed array; an index
            fixed_record_store, // an access to the fixed array, written in it, then one to the element's slot; an index
            fixed_fill,         // one access to a fixed array, written in it, every element; the element's value (R35)
            fixed_record_fill,  // an access to the fixed array, written in it, every element, then one to the element's slot
            fixed_slice,        // an access to a `[]T` of the element, written whole, then one to the fixed array; its first
                                // index and its end, of one 64-bit integer type (AQ184)
            // An element by reference (plans/005-data 06 R4, R43): an access to an element slot, bound to the element,
            // then one to the array or fixed array that holds it; an index of any integer type; the immediate 1 when it
            // is bound for writing, which makes a dynamic array its own first, after the bounds. Or a case's payload,
            // its container the enum, with no index, the immediate its case (`case_reference`, plans/008-speed 02 S16).
            element_reference,
            // Maps (005/07 R1): each map access a map slot's; a key or a value an operand when it is a scalar and a
            // slot of its type when it is a record (as an array's element is in `array_call`).
            map_measure, // one access to a map; its length, an int32
            map_call,    // a map's operation, its accesses, operands and results by its opcode: see operations.inc
            span_call,   // a span's operation (005/07 R23), its accesses, operands and results by its opcode, likewise
            vector_call, // a vector's operation (005/08 R16), its accesses, operands and results by its opcode, likewise
            // A function value (plans/006-abstraction 01 R1, R5, R14): `function_make` an access to the value's slot,
            // written whole, then one to its function's captures slot when it takes one, read; the immediate the
            // function. `call_indirect` an access to the value's slot, read, then a call's operands, results and
            // accesses by the signature the immediate names, as `call`'s by its callee's.
            function_make,
            call_indirect,
            // An interface value (plans/006-abstraction 02 R1, R2, R3, R12): `interface_make` an access to the value's
            // slot, written whole, then the held value, read: an access to a struct's place for `interface_make`, one
            // scalar operand for `interface_make_value`; the immediate its method table. `member_call` an access to
            // the value's slot, read, or for `member_call_mutable` made its block's own, then a call's operands,
            // results and accesses by the member's signature, the immediate the member, as `call_indirect`'s.
            interface_make,
            member_call,
        };

        // What an operation's value operands may be.
        enum class operand_types_t : uint32_t
        {
            none = 0,
            integers,
            signed_integers,
            floats,
            numeric,
            scalars,
            bools,
        };

        // Whether the place an operation writes whole may be one that it reads (operations.inc).
        enum class destination_t : uint32_t
        {
            apart = 0,
            shared,
        };

        struct operation_info_t
        {
            core::string_view_t name; // as the dump writes it
            form_t form;
            operand_types_t operand_types;
            uint32_t traps; // TRAP_* bits
            bool evaluated; // core's evaluator computes it, as `evaluation`
            core::operation_t evaluation;
            destination_t destination;
        };

        const operation_info_t &operation_info(opcode_t opcode);
        // The operation of core's evaluator an `overflow` or `fits` instruction tests, whose meaning is whether that
        // operation traps (005/04 R7): `add`, `subtract`, `multiply` or `convert`. Its row's `evaluated` is false,
        // since its result is no value the operation computes.
        core::operation_t tested_operation(opcode_t opcode);
        uint32_t opcode_count();
        bool is_terminator(opcode_t opcode);
        // Whether an instruction of it has an effect beyond its results, so DCE keeps it whether or not they are used
        // (R7): every operation that may trap, `step` and `call`, and every write of a slot (005/01 R3: kept until M6).
        bool has_effect(opcode_t opcode);
        // Whether an instruction of `form` calls a function: the program's own, or its host's.
        bool is_call(form_t form);
        // Whether a conversion operation converts `from` to `to`, by 03's tables.
        bool converts(opcode_t opcode, type_t from, type_t to);

        // ---- functions ----------------------------------------------------------------------------------------------

        // A value of a function: an index into its values, 0 for none.
        struct value_t
        {
            uint32_t _value;
        };

        enum class value_kind_t : uint32_t
        {
            none = 0,
            parameter, // of a block: `owner` is the block, `index` its place
            result,    // of an instruction: `owner` is the instruction, `index` its place
            constant,  // `bits` in the type, as core's evaluator holds them; interned, so one per type and bits
        };

        struct value_row_t
        {
            value_kind_t kind;
            type_t type;
            uint32_t owner;
            uint32_t index;
            uint64_t bits;
        };

        constexpr uint32_t NO_BLOCK = UINT32_MAX;

        // The entry of a defer chain's deferred block (R4), where only a defer chain's edges go.
        constexpr uint32_t BLOCK_CLEANUP = 1u << 0;
        // The end of a defer chain, whose edges go where the chain's exits go.
        constexpr uint32_t BLOCK_DISPATCH = 1u << 1;

        // A block: its parameters, values from `first_parameter` on, and its instructions, from `first_instruction`
        // on, the last a terminator. Block 0 is the entry, whose parameters are the function's.
        struct block_t
        {
            uint32_t first_parameter;
            uint32_t parameter_count;
            uint32_t first_instruction;
            uint32_t instruction_count;
            uint32_t region; // the innermost region it is in
            uint32_t flags;  // BLOCK_*
        };

        // An edge of a terminator: its target, and one argument for each of the target's parameters.
        struct edge_t
        {
            uint32_t target;
            uint32_t first_argument;
            uint32_t argument_count;
        };

        // An instruction: its value operands from `first_operand` on in the function's operands, its results, the
        // values from `first_result` on, its slot accesses from `first_access` on, and a terminator's edges from
        // `first_edge` on. Its range is where a trap it raises is reported (R3): an operator's token, a conversion's, a
        // built-in's or a call's postfix, an `assert` call, or a loop's keyword for its `step`.
        struct instruction_t
        {
            opcode_t opcode;
            uint32_t block;
            uint32_t first_operand;
            uint32_t operand_count;
            uint32_t first_result;
            uint32_t result_count;
            uint32_t first_edge;
            uint32_t edge_count;
            uint32_t immediate; // a call's callee, a trap's trap_t, a copied constant's index; 0 otherwise
            source::range_t range;
            uint32_t first_access;
            uint32_t access_count;
            // A text write's format specifier (005/05 R27), its own field as pack_specifier holds it: the checker's,
            // read again from its source (R7); 0 for every other operation, and for a write with none.
            uint64_t specifier;
            uint32_t inlined; // the inlined call that the row came from, in the function's `inlined`, or 0 for its own
        };

        // A call that inlining took (plans/008-speed 03 T1, T3): the function whose rows stand in its place, where the
        // call was, and the inlined call that it stands in, an earlier one, or 0. `call_inlined` counts it as the call
        // would have been counted, and a trap in one of its rows is reported as the call stack would have had it.
        struct inlined_t
        {
            uint32_t callee;
            source::range_t range;
            uint32_t around;
        };

        // A specifier (10 "Format specifiers") in 64 bits, the IR's own encoding: its width and precision, each at most
        // core::FORMAT_FIELD_MAXIMUM, and its `0`, its precision's presence and its letter. 0 is no specifier.
        uint64_t pack_specifier(const core::format_specifier_t &specifier);
        core::format_specifier_t unpack_specifier(uint64_t packed);

        // A slot of a function (005/01 R3): a struct's place, never an SSA value, so nothing can hold, store, return
        // or join an address. A local or a temporary is the function's own; a parameter or a result is the caller's
        // slot the call names, for the call's duration, a parameter's by its place among the function's parameters
        // and a result's among its results.
        enum class slot_kind_t : uint32_t
        {
            none = 0,
            local,
            temporary,
            parameter,
            result,
            // An element of an array or a fixed array, bound by `element_reference` (plans/005-data 06 R4, R43): its
            // accesses read and write the element itself, where it stands, from its binding on.
            element,
            // An inline function's captures (plans/006-abstraction 01 R1, R6): the caller's struct of the captured
            // values, read-only, which a call through the function's value passes after every argument; index 0, one
            // at most, and no part of the function's signature.
            captures,
        };

        struct slot_t
        {
            slot_kind_t kind;
            type_t type; // a struct
            uint32_t index;
        };

        // A slot operand of an instruction: a slot, and a path of field indices into it (R3), from `first_index` on
        // in the function's `path`. An empty path is the whole slot.
        struct access_t
        {
            uint32_t slot;
            uint32_t first_index;
            uint32_t index_count;
        };

        enum class region_kind_t : uint32_t
        {
            function = 0, // the body: region 0, with the entry as its header and no merge
            selection,    // an `if` chain, a ternary, an `&&` or `||` chain or an `assert`
            loop,
        };

        // What a payload read in its enum's place may be (plans/008-speed 02 S16), which its row in bytecode holds: a
        // case numbered below the first, and a payload no larger than the second, the zeros that stand for another
        // case's. Any other is unpacked.
        constexpr uint32_t CASES_IN_PLACE = 256;
        constexpr uint64_t PAYLOAD_IN_PLACE = 256;

        // The exits a region records, which the merge-block model has no form for (R2), each a capability (R8).
        constexpr uint32_t REGION_EXIT_RETURN = 1u << 0; // a `return` inside it
        constexpr uint32_t REGION_EXIT_JUMP = 1u << 1;   // a labelled `break` or `continue` past a loop it is in
        constexpr uint32_t REGION_EXIT_DEFER = 1u << 2;  // an edge of a defer chain, into its cleanup or out of it

        // A region: its header, which dominates every block in it, and where control leaves it: a selection's merge,
        // and a loop's merge, its body's entry, whose first instruction is the iteration's step (R5), and its continue
        // target. A merge is NO_BLOCK when no path reaches it.
        struct region_t
        {
            region_kind_t kind;
            uint32_t parent; // the function's region is its own parent
            uint32_t header;
            uint32_t merge;
            uint32_t body;
            uint32_t continue_target;
            uint32_t exits; // REGION_EXIT_*
        };

        // A constant's interning key, by type and bits.
        struct constant_key_t
        {
            uint64_t bits;
            uint32_t type;
        };

        inline uint64_t hash(const constant_key_t &key, uint64_t seed)
        {
            return core::mix64(key.bits ^ core::mix64(static_cast<uint64_t>(key.type) ^ seed));
        }

        inline bool equal(const constant_key_t &first, const constant_key_t &second)
        {
            return first.bits == second.bits && first.type == second.type;
        }

        // A function's signature in its program's `types`: its parameters' types, then its results', its declared
        // results first and then a write-back for each scalar `&mutable` parameter, in parameter order (R4: `&mutable`
        // is copy-in and copy-out for a scalar). `&` parameters are by value. A struct parameter of any mode, and a
        // struct result, is a slot of the callee's, the caller's slot it names (005/01 R3, R5), and no write-back.
        // Its parameters' modes are in the program's `modes`, which codegen gives the bytecode (plans/003 09 R14).
        struct signature_t
        {
            uint32_t first_type;
            uint32_t first_mode;
            uint32_t parameter_count;
            uint32_t result_count; // the declared results and the write-backs
            uint32_t write_back_count;
        };

        constexpr uint32_t SLOTS_BY_WAYS = 64; // of a function's `ways`, that both verifiers take (plans/008-speed 03 T18)

        // A function: what it is, from its symbol to whether it is built, which every pass keeps, and its body, from
        // `values` on, which building fills and a pass rebuilds.
        struct function_t
        {
            semantic::symbol_t symbol;
            uint32_t file;        // the program's file it is in
            source::range_t name; // its name's range
            // Where its limits are reported, E9908 and the code generator's E9909, E9912, E9913, E9916 and E9917: its
            // name's range, or for an instance's function, an inline function's written in one among them, the call
            // or type that asked for the instance, with a note naming it, `limit_note_length` bytes at
            // `limit_note_first` in the program's `names`, 0 for none (plans/006-abstraction 03 AQ453). Read by those
            // reports alone.
            source::range_t limited_at;
            uint32_t limit_note_first;
            uint32_t limit_note_length;
            // Whether a host can call it: a function or a method of the root module that takes no function value and is
            // no instance (20's entry points). Any other
            // is named in bytecode by its module's dotted path before its own name, the path at `module_path` in the
            // program's `module_paths`.
            bool callable;
            // Of one a host can call, in `entry_texts`: its run of text types, each parameter's and then each declared
            // result's (plans/007-boundary 03-2).
            uint32_t first_text;
            // A function with no source of its own (plans/006-abstraction 01 R24): a built-in's the compiler makes,
            // every instruction's range empty, never callable; a trap inside it is reported at its caller's call.
            bool no_source;
            uint32_t module_path_first;
            uint32_t module_path_length;
            // A name its source doesn't hold (006/01 R7, R22), at `own_name_first` in the program's `names`: an inline
            // function's, `main.function@7:22`; a made built-in's, `math.sqrt`. Its length 0 for a function its
            // `name` range names.
            uint32_t own_name_first;
            uint32_t own_name_length;
            semantic::type_t made_form; // a made built-in's form, the checker's signature its value had (R22); else 0
            // A method table's made function for a held scalar (006/02 R5): the struct of the scalar alone it takes,
            // which it loads, calls its method, `symbol`, by value and stores the write-back into; for a built-in
            // type's method (R16) the held record it takes; else TYPE_NONE.
            type_t adapted;
            // A method table's made function for a built-in type's method (006/02 R16): the method's resolution, its
            // operation lowered as its call's is, on the receiver's place and the member's parameters; else none.
            semantic::resolution_t built_in_method;
            // A constant's run's made function (plans/006-abstraction 04 R4, 01 R24): the constant whose expression it
            // returns, its one body that expression's lowering, as `return <expression>` in a function of no
            // parameters; no source name of its own and never callable. 0 for any other function.
            semantic::symbol_t constant;
            signature_t signature;
            uint32_t ways;                     // how many of its slots more than one way writes, no write before them
            bool built;                        // false until built, and for a function E9908 stopped
            core::array_t<value_row_t> values; // [0] is none
            core::array_t<block_t> blocks;     // [0] is the entry
            core::array_t<instruction_t> instructions;
            core::array_t<value_t> operands;
            core::array_t<edge_t> edges;
            core::array_t<value_t> arguments;
            core::array_t<region_t> regions; // [0] is the function's
            core::array_t<slot_t> slots;     // [0] is none
            core::array_t<access_t> accesses;
            core::array_t<uint32_t> path;
            core::array_t<inlined_t> inlined; // the calls taken, [0] none; empty where none was
            core::hash_map_t<constant_key_t, uint32_t> _constants;
        };

        // How many levels of the call stack past the function's own frame a row of `inlined` stands at.
        uint32_t inlined_levels(const function_t *function, uint32_t inlined);
        // Where a trap in a row of `inlined`, at `*range` of the function `index`, is reported: in the innermost
        // function whose rows it came through that has a source, at the row or at the call that it made (006/01 R24).
        struct program_t;
        uint32_t reported_in(const program_t *program, uint32_t index, uint32_t inlined, source::range_t *range);

        // A function's body, listed once (plans/003 08 AQ10): `_empty_body` gives `function` new empty arrays from
        // `allocator` and leaves the rest of it as it is, so a function made anew from another, copied whole, keeps all
        // that it is; `_destroy_body` frees them.
        void _empty_body(function_t *function, const allocator_t *allocator, uint64_t map_seed);
        void _destroy_body(function_t *function);
        // `to` made a copy of `from`, its body's arrays its own from `allocator`, its constants' map left empty, which
        // only building reads: the form a function had before its passes, kept for codegen's limits (005/05 AQ136).
        // False when the allocator refused, `to` then holding nothing to free.
        [[nodiscard]] bool copy_function(function_t *to, const function_t *from, const allocator_t *allocator);

        // What a program's struct row is (005/03 R9): a struct; a case's payload, a struct of the case's fields; or an
        // enum with payloads, whose fields are its tag, a uint32, and then each case's payload in case order, every
        // case's apart, so the interpreter never overlaps them and a VM that reads a stale byte of the union differs
        // from it. Only `make_case`, `unpack_case`, the tag's `load` at [0] and an enum's whole writes reach one.
        //
        // An optional (005/04 R5) is 20's `{ T value; uint8 present; }`: its fields are its `some` payload, the row
        // before it, a struct of one field, the value, then its presence, a bool, as bytecode's record holds it. Any
        // load into it is plain, the value's at [0, 0], the presence's at [1]; it is written only whole, by a whole
        // write or `make_case` of case 1 from that payload, so an empty optional's value is all zero (W3), and no
        // access that writes, or that a call may write through, enters it.
        enum class structure_kind_t : uint32_t
        {
            structure = 0,
            payload,
            enumeration,
            optional,
            string, // a string (005/05 R1): no fields and one leaf, the word that points at its bytes, counted below
            array,  // a dynamic array (005/06 R1): one field, its element's type, and one leaf, its word, counted below
            fixed,  // a fixed array (005/06 R2): one field, its element's type, `length` of them inline, its leaves theirs
            map,    // a map (005/07 R1): two fields, its key's type and its value's, and one leaf, its word, counted below
            span,   // a span (005/07 R11, R23): one field, its element's type, and two leaves, the elements' address and
                    // the length, neither counted: a view of storage another owns, a parameter's or a call's temporary
            vector, // a vector of 15 (005/08 R2): its components' fields, 2 to 4 of `float` or `int`, laid out as C's array of
                    // them, uncounted and plain where they are `int` (R1)
            quaternion, // `quat` (08-2): four `float` fields, `x y z w`, uncounted and not plain
            matrix,     // `mat3`, `mat4` (08-2): its columns' fields, each a `float` vector of its count, uncounted
            function,   // a function value (plans/006-abstraction 01 R1): no fields and two leaves, its function's index
                        // and its captures' place, neither counted; a caller's slot of its own or a parameter's, made
                        // by `function_make` alone and read by `call_indirect` alone, its signature `signature`
            interface,  // an interface value (plans/006-abstraction 02 R1, R2): no fields and two leaves, its block and
                        // its method table, the block counted; its members from `first_member` on in the program's
                        // `members`, `member_count` of them, made by `interface_make` alone and called by `member_call`
        };

        // An interface's member (02 R3): its signature's index in the program's `signatures`, the receiver not in it,
        // and whether it is `mutable`, its receiver then `&mutable` and the held value made its block's own first (R6).
        struct interface_member_t
        {
            uint32_t signature;
            bool is_mutable;
        };

        // A method table (02 R3): an interface's type, the type a value of it holds, a scalar or a struct that is no
        // view, no function value and no interface, and its functions from `first_function` on in the program's
        // `method_table_functions`, one a member in the interface's order. Each takes the held value's place first, by
        // `&` or, for a `mutable` member, `&mutable`: the held struct's, or a scalar's in a struct of that one field
        // alone (R5), then the member's signature.
        struct method_table_t
        {
            type_t interface;
            type_t held;
            uint32_t first_function;
        };

        // A program's struct (005/01 R3): its definition's symbol, for its name and its module's (a payload's: its
        // case's), and its fields' types from `first_field` on in the program's `fields`, each with the number of
        // scalars before it in `field_leaves`, so a struct is `leaves` scalars in field order however it nests: how the
        // interpreter holds it, by field index, never the runtime's bytes. An optional and its payload have no symbol:
        // the checker's optional type names both (005/04 U5).
        struct structure_t
        {
            semantic::symbol_t symbol;
            uint32_t first_field;
            uint32_t field_count;
            uint32_t leaves;
            structure_kind_t kind;
            // An optional's or a result's checker type, its payloads' too, by which each is named and its fields typed;
            // 0 for any other (005/04 U5).
            semantic::type_t checker_type;
            uint32_t which; // a result's payload's case: semantic::RESULT_OK or RESULT_FAILED
            bool strings;   // it is a string or an array or holds one in a field, so its writes count (005/05 R4, 06 R3)
            bool arrays;    // it is an array or holds one in a field (005/06), CAPABILITY_ARRAYS's
            bool maps;      // it is a map or holds one in a field (005/07), CAPABILITY_MAPS's
            // Its bytes and alignment as 20 lays it out (bytecode::lay_out and its kin), so a constant's node is
            // decided by its type alone (005/06 R36).
            uint64_t bytes;
            uint32_t alignment;
            uint32_t depth;
            // A field of it, a case's payload or an element it holds is held apart (`held_apart`), so a constant's node
            // may leave it out (`node_is_whole`).
            bool parts_apart;
            uint32_t length; // a fixed array's elements (005/06 R2), 0 for any other kind
            uint32_t signature; // a function value's, its index in the program's `signatures` (006/01 R3), 0 for any other kind
            uint32_t first_member; // an interface's, in the program's `members` (006/02 R3), 0 for any other kind
            uint32_t member_count; // an interface's, at least one (R9); 0 for any other kind
            // A struct's whose layout is given to it (plans/007-boundary 01 H5): 1 plus its first word in the program's
            // `layout_words`; 0 for one laid out by its fields' types, and for any other kind.
            uint32_t declared;
        };

        // An array the program holds (005/06 R1): its element's type, its length, and its elements' leaves from
        // `first_leaf` on in the program's `leaves`, each element's in field order, a string's leaf a string's index
        // and an array's leaf an earlier array's index. An array's leaf in a struct constant is its index here. An
        // element whose type is past CONSTANT_INLINE_BYTES is one leaf (`table_leaves`): its value's node, a struct
        // constant made before it, or CONSTANT_ZERO for one all zero (plans/006-abstraction 05 R16).
        struct array_constant_t
        {
            type_t element;
            uint32_t length;
            uint32_t first_leaf;
        };

        // A map the program holds (005/07 R1): its type, its entries' count, and its entries' leaves from `first_leaf`
        // on in the program's `leaves`, each entry its key's then its value's in field order, as an array's elements,
        // a string's leaf a string's index, an array's an array's and a map's an earlier map's, and a key or a value
        // past CONSTANT_INLINE_BYTES one leaf, as an array's element is. Its keys are distinct (E0906). A map's leaf in
        // a struct constant is its index here plus 1, the empty map's 0.
        struct map_constant_t
        {
            type_t map;
            uint32_t length;
            uint32_t first_leaf;
        };

        // A struct constant a `copy_constant` reads, a node (005/06 R36): its type, its own scalars in field order from
        // `first_leaf` on in the program's `leaves`, as their bits, and its references from `first_reference` on in
        // the program's `constant_references`, in leaf order. A field whose type is past CONSTANT_INLINE_BYTES is no
        // leaves of its own here but a reference to its value's node, an earlier constant, or to zeros; so a constant
        // is held by its structure, each model value's node once, and its leaves are its own scalars and those of
        // fields of at most CONSTANT_INLINE_BYTES. A field past them that has no scalar (`[2000][0]int`) is neither a
        // leaf nor a reference here (AQ190). A constant of at most CONSTANT_INLINE_BYTES has no reference.
        // `marks` holds what its leaves alone can't tell (CONSTANT_REPEATED and the four below it).
        struct structure_constant_t
        {
            type_t type;
            uint32_t first_leaf;
            uint32_t first_reference;
            uint32_t reference_count;
            uint32_t marks;
        };
        // A fixed array of at least two elements, past CONSTANT_INLINE_BYTES, of one value: its leaves are one
        // element's, or, for an element past CONSTANT_INLINE_BYTES, one reference to its node at leaf 0. So
        // `[1000000]int{ 7 }` is one leaf.
        constexpr uint32_t CONSTANT_REPEATED = 1u << 0;
        // A value past CONSTANT_INLINE_BYTES whose every bit is zero: no leaf and no reference. A field or an element
        // that is one names CONSTANT_ZERO instead, never this.
        constexpr uint32_t CONSTANT_ZEROS = 1u << 1;
        // It is repeated, or a node it references is filled: the block holds such a value whole or not at all, since a
        // node of the block's lists its every element.
        constexpr uint32_t CONSTANT_FILLED = 1u << 2;
        // The builder's judgement of a constant that is read where it stands (plans/006-abstraction 05 R16,
        // `whole_limits_t`), for one whose node leaves a part out (`node_is_whole`): the block may hold its bytes
        // whole, once, or may not. Neither until a read asks. Only a WHOLE one of the filled and the zeros is ever
        // copied.
        constexpr uint32_t CONSTANT_WHOLE = 1u << 3;
        constexpr uint32_t CONSTANT_PAST = 1u << 4;

        // A field of a constant held apart (005/06 R36): where its leaves start in the constant's leaves as a whole
        // (its own and every reference's, in field order), its type, and its node, an earlier constant of that type,
        // or CONSTANT_ZERO for zeros (an enum's other cases' payloads).
        struct constant_reference_t
        {
            uint32_t leaf;
            uint32_t constant;
            type_t type;
        };
        constexpr uint32_t CONSTANT_ZERO = UINT32_MAX;
        // A field of a constant whose type is past this many bytes is held apart (005/06 R36): decided by its type
        // alone, so a small constant is still one node copied in one piece. 1,024 by the auditor's ruling on the two
        // timed windows (06-2a): a struct of ordinary size copies as it did before R36, and the worst block is about
        // 80 bytes a source byte. The block's rule (bytecode.h), which the verifier holds as a constant's one form.
        constexpr uint64_t CONSTANT_INLINE_BYTES = bytecode::CONSTANT_INLINE_BYTES;

        // What a program's constants held whole may take (plans/006-abstraction 05 R16): the struct constants marked
        // CONSTANT_WHOLE, and the arrays and maps whose element, key or value is past CONSTANT_INLINE_BYTES. A few
        // hundred bytes of source can name gigabytes, so each is judged when it is first asked for, by itself: it is
        // held when its bytes are at most `alone`, or at most twice those its nodes hold, each node once. Over the
        // program the whole ones' bytes are at most `base` and twice every node's made so far, its own among them, and
        // never past `total`; and the walks that count a large one's nodes visit at most `walk` nodes and references,
        // or WALK_PER_NODE for each the program holds. Past either of those two the order of declarations may change a
        // program's speed, never what it computes. A value refused is made by code, once a function's call before the
        // outermost loop that reads it.
        struct whole_limits_t
        {
            uint64_t alone; // 0 for the limits below, as each
            uint64_t base;
            uint64_t total;
            uint64_t walk;
        };
        constexpr uint64_t WHOLE_ALONE_MAXIMUM = uint64_t{4} << 20;
        constexpr uint64_t WHOLE_BASE_MAXIMUM = uint64_t{64} << 20;
        constexpr uint64_t WHOLE_TOTAL_MAXIMUM = uint64_t{1} << 30;
        constexpr uint64_t WHOLE_WALK_MAXIMUM = uint64_t{1} << 20;
        constexpr uint64_t WALK_PER_NODE = 16;

        // A string the program holds (005/05 R1, W5): its bytes from `first` in the program's `string_bytes`. A
        // string's leaf in a struct constant is its index among the program's strings.
        struct string_constant_t
        {
            uint32_t first;
            uint32_t length;
        };

        // ---- text types (005/05 R25, R27) ---------------------------------------------------------------------------

        // How a value of a checker's type is written as text (10 "The text form of a value"): its names and what its
        // IR type can't tell, the IR's own form of what bytecode's text forms hold. A text type's children and its
        // base come before it, so each is built from types already built. By kind, its name and its children:
        //
        //   scalar       no name     none
        //   string       no name     none
        //   structure    its name    a field each: its name and its text type
        //   enumeration  its name    a case each: its name and its value's bits, as the IR holds its tag
        //   cases        its name    a case each: its name and a `payload` text type of the case's payload struct
        //   payload      no name     a field each: its text type
        //   optional     no name     one: its value's text type
        //   result       no name     two: `ok`'s payload and `failed`'s, each a `payload` text type
        //   distinct     its name    none; `base` its base's text type
        //   array        its type's  one: its element's text type (005/06 R12)
        //   fixed        its type's  one: its element's text type, its elements in place (005/06 R12)
        //   map          its type's  two: its key's text type and its value's (005/07)
        //
        // `type` is its value's IR type: a scalar, or a struct (a string's, an enum's, an optional's, a payload's). A
        // name is the one 10 writes, a type of another module than the root module's with its module's path.
        //
        // Its kinds are the bytecode's, from one list (`../bytecode/text_kinds.inc`), so codegen's conversion is their
        // value and a kind added has its dump's name (AQ249).
        enum class text_kind_t : uint32_t
        {
#define PYCO_SCRIPT_TEXT_KIND(name, written) name,
#include "../bytecode/text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
        };

        struct text_type_t
        {
            text_kind_t kind;
            uint32_t name_first; // in the program's text_names
            uint32_t name_length;
            type_t type;
            uint32_t base; // a distinct type's base's text type
            uint32_t first_child;
            uint32_t child_count;
        };

        struct text_child_t
        {
            uint32_t name_first;
            uint32_t name_length;
            uint32_t text_type; // a field's or a case's payload's; 0 for a payload-less enum's case
            uint64_t value;     // a payload-less enum's case: its value's bits
        };

        // A constant of its host the program uses (plans/007-boundary 01 Y3): its name with its module's path, its text
        // type, and its value: a scalar's bits, an enum's case's place among its cases, a string's among the program's
        // strings, or, of any type with a structure else, its struct constant, which the block may hold whole.
        struct host_constant_t
        {
            uint32_t name_first; // in the program's host_names
            uint32_t name_length;
            uint32_t text_type;
            uint64_t value;
        };

        // The default that a struct a host may keep a value of gives one of its fields itself (plans/007-boundary
        // 03-3): the struct by its text type, the field's place in it, and the value, as a host constant's is, or that
        // no program holds it whole. None where that is zero and so is its type's.
        struct type_default_t
        {
            uint32_t text_type;
            uint32_t field;
            uint64_t value;
            bool past;
        };

        // A function of its host's the program calls (plans/007-boundary 02 B1, N1, N9): its module's path, or for a
        // method its type, by its text type, whose name holds the module; its own name; its signature; what it may
        // touch; a text type for each parameter and then each declared result; and the traps it may raise, by their
        // indexes, rising.
        struct host_function_t
        {
            uint32_t names_first; // in the program's host_names: its module's path, then its own name
            uint32_t module_length;
            uint32_t name_length;
            uint32_t type_text; // UINT32_MAX for none
            signature_t signature;
            bytecode::host_effect_t effect;
            uint32_t first_text; // in host_function_texts, a run of its parameters' and declared results'
            uint32_t first_trap; // in host_function_traps
            uint32_t trap_count;
        };

        // A trap of its host's that one of them may raise: `scene.no_parent`, its two names one after the other.
        struct host_trap_t
        {
            uint32_t names_first;
            uint32_t module_length;
            uint32_t name_length;
        };

        // A program: every function of every module, in symbol id order, each called by its index here (R1). A
        // function is built by build_function alone, so a compile-time call can build its callee on demand (V15), and a
        // call needs only its callee's signature.
        struct program_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<function_t> functions;
            core::array_t<structure_t> structures;              // TYPE_COUNT + index is its type
            // Each struct's `equality_marks`, by its index: made once at the declaration, after which no build adds a
            // struct, read by the builder and every function's check, and held by `verify_program` (AQ447). The
            // compile-time program's grow, each growth's made for its own structs (plans/006-abstraction 04 R3 (b)).
            core::array_t<bool> equatable;
            core::array_t<type_t> fields;                       // the structs' fields' types
            core::array_t<uint32_t> field_leaves;               // the scalars before each field in its struct
            core::array_t<uint32_t> layout_words;               // the structs' given layouts, a run each: its size, its alignment, its fields' offsets
            core::array_t<structure_constant_t> constants;      // the struct constants the functions copy
            core::array_t<uint64_t> leaves;                     // their scalars
            core::array_t<constant_reference_t> constant_references; // their fields held apart (005/06 R36)
            core::array_t<string_constant_t> strings;           // the program's strings, a string leaf their index
            core::array_t<uint8_t> string_bytes;                // their bytes, valid UTF-8 (005/05 R1)
            type_t string_type;                                 // the string's structure, TYPE_NONE when none is used
            core::array_t<array_constant_t> arrays;             // the program's arrays, an array leaf their index (005/06)
            core::array_t<map_constant_t> maps;                 // the program's maps, a map leaf their index (005/07)
            core::hash_map_t<uint32_t, uint32_t> _by_structure; // a checker's struct type to its type here
            core::hash_map_t<uint32_t, uint32_t> _by_constant;  // a checker's struct value to its constant here
            core::hash_map_t<uint32_t, uint32_t> _by_array;     // a checker's array value to its array here (005/06)
            core::hash_map_t<uint32_t, uint32_t> _by_map;       // a checker's map value to its map here (005/07)
            // A checker's value to 1 when it holds an array or a map `whole_limits_t` refuses, which code builds, or
            // to 2 (plans/006-abstraction 05 R16): one verdict a value, whichever function asks first.
            core::hash_map_t<uint32_t, uint32_t> _past_tables;
            whole_limits_t whole_limits;
            uint64_t _node_bytes;  // what the struct constants' nodes hold, each once
            uint64_t _whole_bytes; // what the constants held whole take
            uint64_t _walked;      // the nodes and references the walks of large ones visited
            core::array_t<uint32_t> _visited; // the walk that last visited each struct constant
            uint32_t _walks;
            core::hash_map_t<uint32_t, uint32_t> _by_string;    // a checker's string value to its leaf here (AQ252)
            core::hash_map_t<uint32_t, uint32_t> _by_optional;  // a checker's type to the IR's type of its optional
            core::array_t<type_t> types;                        // the signatures'
            core::array_t<semantic::parameter_mode_t> modes;    // the signatures' parameters', one each
            // The function types' signatures (plans/006-abstraction 01 R3, R14), each in `types` and `modes` as a
            // function's is: a function value's structure names one, and a `call_indirect` the one it calls by.
            core::array_t<signature_t> signatures;
            // The interfaces' members, each interface's a run, and the method tables (plans/006-abstraction 02 R3),
            // each table's functions a run in `method_table_functions` of its interface's member count.
            core::array_t<interface_member_t> members;
            core::array_t<method_table_t> method_tables;
            core::array_t<uint32_t> method_table_functions;
            core::array_t<char> module_paths;                   // every module's dotted path but the root's, once each
            core::array_t<char> names;                          // the functions' own names (006/01 R7, R22)
            core::array_t<text_type_t> text_types;              // the text writes' types and theirs, in containment order (005/05 R25)
            core::array_t<text_child_t> text_children;          // each text type's, a run
            core::array_t<char> text_names;                     // their names
            core::hash_map_t<uint64_t, uint32_t> _by_text;      // a checker's type, or a case's or a result's payload, to its text type
            // What the program uses of its host (plans/007-boundary 01 Y3, D18): its types by their text types, each
            // struct whose layout is given, and each enum without payloads and each handle, those a used one holds
            // among them; and its constants by their names, rising. The compile-time program has none.
            core::array_t<uint32_t> host_types;
            core::array_t<host_constant_t> host_constants;
            // The functions of its host's it calls, by their modules, types and names, rising, and their traps by
            // theirs (02). The compile-time program holds those a constant's run would call, each as it is met.
            core::array_t<host_function_t> host_functions;
            core::array_t<uint32_t> host_function_texts;
            core::array_t<uint32_t> host_function_traps;
            core::array_t<host_trap_t> host_traps;
            core::array_t<char> root_path;       // the root module's dotted path, `main`
            core::array_t<uint32_t> entry_texts; // of the functions a host can call, each one's a run (03-2)
            core::array_t<type_default_t> type_defaults;
            // What it declares, for a host to read (05-3): a type a text type, a function its index, an annotated
            // constant's value and each annotation's an array of `arrays`.
            bytecode::listing_t listing;
            core::array_t<char> host_names; // `test.LIMIT`, each constant's, and the functions' and the traps'
            // The distinct formats the built functions' text writes give, a text type's and a specifier each, as the
            // builder meets them (005/05 R27): a count no pass changes, which codegen holds E9913 to, so an
            // interpolation the optimizer removes changes no verdict (D19's AQ136 bullet).
            core::hash_map_t<uint64_t, uint32_t> _formats;
            uint32_t format_count;
            // The constant ": " a failed result's `must` message puts between its message and the error's text form
            // (005/05 R28), made once at its first use; UINT32_MAX before.
            uint32_t _separator;
            core::hash_map_t<uint32_t, uint32_t> _by_symbol;    // a function symbol's id to its index
            core::hash_map_t<uint32_t, uint32_t> _by_captures;  // an inline function's symbol to its captures' type (006/01 R6)
            core::hash_map_t<uint64_t, uint32_t> _by_made;      // a built-in's made function by its symbol and form (R22)
            core::hash_map_t<uint32_t, uint32_t> _by_host;      // a host's function's row by its symbol (007-boundary 02)
            // A held scalar's struct of it alone, which a method table's function takes (006/02 R5): the scalar's type
            // here to the struct's.
            core::hash_map_t<uint32_t, uint32_t> _by_wrap;
            core::hash_map_t<uint64_t, uint32_t> _by_table; // a method table by the checker's interface type and held type, the pair's
            // A built-in method's made function (006/02 R16), by the checker's held type, the method and the member's
            // signature: held << 32 | resolution << 24 | signature.
            core::hash_map_t<uint64_t, uint32_t> _by_built_in;
            int32_t entry;                                      // the model's entry's index, or -1
            uint64_t map_seed;                                  // every map built into it, as `declare` was given (V13)
            // The compile-time program's, made at its `begin_growth` (plans/006-abstraction 04 R3 (b)): each file's
            // module, and each module's path's first byte in `module_paths`, so a growth names a function's module
            // without a pass over the program.
            core::array_t<uint32_t> _file_modules;
            core::array_t<uint32_t> _path_firsts;
        };

        // ---- building (builder.cpp) ---------------------------------------------------------------------------------

        // A function's IR is at most this many operands, plus this many for each byte of its source from its name to
        // its closing `}`, block arguments included (Found 9, E9908): counted as R4 constructs it, each edge to a join
        // passing a value for each slot its construct writes, before the join takes the values its edges agree on.
        // SSA can be quadratic in the source, and this is linear in it, so hostile input costs at most a constant
        // factor more than written code of its size, in the IR and in the builder's work alike.
        constexpr uint32_t FUNCTION_OPERANDS_BASE = 4096;
        constexpr uint32_t FUNCTION_OPERANDS_PER_BYTE = 32;

        // The builder's options: the seed of every map built into the program and of the builder's own (V13, plans/003
        // 10 R8), 0 by default, and what its constants held whole may take.
        struct build_options_t
        {
            uint64_t map_seed;
            whole_limits_t whole_limits; // the tests' to lower
            bool unlisted;               // the tests' and the size's measure: what the program declares is left out
        };

        // Lists every function of a compiled model, with its signature, and builds none. False when the allocator
        // refuses.
        [[nodiscard]] bool declare(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const build_options_t &options = {});
        // The compile-time program (plans/006-abstraction 04 R4, R18, R3 (b), R19), one a compile, which grows: each
        // run declares what its closure adds, each function and record once. `begin_growth` makes it empty but for the
        // string's structure, which any growth may use; each `grow` then declares, as `declare` does but of the
        // growth's alone and in its order: the structs and enums `records` names (each typed whole: a struct the check
        // is still typing is none of them) and the inline functions' captures; a record for each of `types`, given
        // ascending, as `declare` makes one for a type of the checker's table (an interface's, a function value's for
        // any signature that lowers, a vector, a `quat` or a matrix met, an array, a map, a span, a fixed array, a
        // result and an optional), and each conversion's held scalar's struct; their fields, layouts, signatures and
        // members and their equality marks; the functions `functions` names (each checked, the inline functions under
        // them among them); the built-ins made function values that `built_ins` names, by their index in the model's
        // `built_in_values`; and the method tables of `conversions`, by their pair's index in the model's
        // `conversions`, whose records and functions are all declared. A growth's records, functions and tables are
        // after every standing one, and no standing one changes. False when the allocator refuses.
        struct growth_t
        {
            core::view_t<const semantic::symbol_t> functions;
            core::view_t<const semantic::symbol_t> records;
            core::view_t<const semantic::type_t> types;
            core::view_t<const uint32_t> conversions;
            core::view_t<const uint32_t> built_ins;
        };
        [[nodiscard]] bool begin_growth(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, const build_options_t &options = {});
        [[nodiscard]] bool grow(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const growth_t &growth);
        // A program's counts, before a growth: what the growth adds is past them, and `verify_grown` holds it.
        struct grown_t
        {
            uint32_t functions;
            uint32_t structures;
            uint32_t members;
            uint32_t method_tables;
            uint32_t method_table_functions;
            uint32_t constants;
            uint32_t arrays;
            uint32_t maps;
            uint64_t leaves;
        };
        grown_t counts(const program_t *program);
        // A constant's run's made function declared in `ir` (plans/006-abstraction 04 R4): its symbol the constant's,
        // named at the constant's name, its signature `signature`, the checker's `function() T` for the constant's
        // type, its index in `*index`; false when refused. Built by `build_function` as any other.
        [[nodiscard]] bool declare_constant(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, semantic::symbol_t constant, semantic::type_t signature, uint32_t *index);
        // How a build ended (AQ469): built, a limit it passed reported and the function left unbuilt among them; an
        // allocator refused; or a fault of ours, a model holding what no lowering takes, which a compile ends
        // `faulted`, never `refused`.
        enum class built_t : uint32_t
        {
            built = 0,
            refused,
            faulted,
        };

        // Builds the function at `index` of a declared program from the model (R4), and reports E9908 at its name into
        // `diagnostics` when its IR would pass the limit, leaving it unbuilt. Its builder recurses over the tree's
        // nesting alone (R11).
        [[nodiscard]] built_t build_function(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, uint32_t index);
        // Declares the program, then builds every function in order, until one ends otherwise than built.
        [[nodiscard]] built_t build_program(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, const build_options_t &options = {});
        void destroy(program_t *program);
        // The index of a function symbol's function; false when it has none.
        bool function_of(const program_t *program, semantic::symbol_t symbol, uint32_t *index);
        // The index of a built-in's function made in `form`, a checker's signature (006/01 R18, R22); false when the
        // program made none.
        bool made_function_of(const program_t *program, semantic::symbol_t symbol, semantic::type_t form, uint32_t *index);
        // The IR's type of a checker's type in a declared program: a scalar's or a struct's; TYPE_NONE for any other.
        type_t type_in(const program_t *program, semantic::type_t type);
        // A struct type's row, and the type of its field at `index`.
        const structure_t &structure(const program_t *program, type_t type);
        // A struct's layout as it is given (plans/007-boundary 01): its size, its alignment, then each field's offset,
        // as bytecode::declared_layout holds them; empty for one laid out by its fields' types.
        core::view_t<const uint32_t> given_layout(const program_t *program, const structure_t &row);
        type_t field_type(const program_t *program, type_t type, uint32_t index);
        // A text type of the program's (005/05 R25), and its child at `index`.
        const text_type_t &text_type(const program_t *program, uint32_t index);
        const text_child_t &text_child(const program_t *program, const text_type_t &type, uint32_t index);
        core::string_view_t text_name(const program_t *program, uint32_t first, uint32_t length);
        // An optional's fields and its one case (005/04 R5): its `some` payload at [0], which holds its value as its
        // field 0, its presence at [1], and `make_case` of case 1 writing it present.
        constexpr uint32_t OPTIONAL_PAYLOAD = 0;
        constexpr uint32_t OPTIONAL_PRESENCE = 1;
        constexpr uint32_t OPTIONAL_SOME = 1;
        // Whether a type is an optional, an optional's `some` payload, the row before it, and its value's type.
        bool is_optional(const program_t *program, type_t type);
        type_t optional_payload(type_t optional);
        type_t optional_value(const program_t *program, type_t optional);
        // Whether a type is the string's structure (005/05 R1), and whether one holds a string anywhere in its fields,
        // so its writes count (R4).
        bool is_string(const program_t *program, type_t type);
        bool holds_strings(const program_t *program, type_t type);
        // Whether a type is a dynamic array's structure, and its element's type (005/06 R1).
        bool is_array(const program_t *program, type_t type);
        type_t array_element(const program_t *program, type_t type);
        // A map (005/07 R1): its structure's two fields, its key's type and its value's.
        bool is_map(const program_t *program, type_t type);
        type_t map_key(const program_t *program, type_t type);
        type_t map_value(const program_t *program, type_t type);
        // A span's (005/07 R11, R23): its structure's kind, and its one field's type, its element's.
        bool is_span(const program_t *program, type_t type);
        // A function value's (006/01 R1): its structure's kind, and its signature's index in the program's.
        bool is_function_value(const program_t *program, type_t type);
        uint32_t function_value_signature(const program_t *program, type_t type);
        // Whether two signatures of a program are one: their parameters' and results' types and modes, and their
        // write-backs (006/01 R3).
        bool same_signature(const program_t *program, const signature_t &first, const signature_t &second);
        // A function's captures slot (006/01 R6), or 0 when it takes none.
        uint32_t captures_slot(const function_t *function);
        // Each struct's mark in `marks`, by its index: whether an equality may compare a value of it, false for an
        // interface value's and a function value's and for every struct that holds one by any path an equality's walk
        // takes, an array's element and a map's key and value included (006/02 R20, AQ435). A worklist over the
        // fields' reverse edges, linear in the structs and their fields. From `first` on, those before it standing in
        // `marks` as made, since a struct names only those before it or of its own growth (04 R3 (b)). False when
        // refused.
        [[nodiscard]] bool equality_marks(const program_t *program, core::array_t<bool> *marks, uint32_t first = 0);
        // An interface value's (006/02 R1, R3): its structure's kind, and its member at `member`, below its count.
        bool is_interface(const program_t *program, type_t type);
        const interface_member_t &interface_member(const program_t *program, type_t type, uint32_t member);
        // A function's name as bytecode and a trap's frames give it, its module's path apart: its own name when it has
        // one (006/01 R7, R22), else its `name` range's text.
        core::string_view_t function_name(const program_t *program, const source::registry_t *registry, const function_t *function);
        // A limit `function` passes (AQ453): `code` at its `limited_at`, with its note when it has one.
        void report_limit(diagnostics::list_t *diagnostics, const program_t *program, const function_t *function, diagnostics::code_t code);
        // An inline function's captures' struct (006/01 R6), or TYPE_NONE when it captures nothing.
        type_t captures_type(const program_t *program, semantic::symbol_t function);
        type_t span_element(const program_t *program, type_t type);
        // A fixed array's (005/06 R2): its structure's kind, and its one field's type; its length is the structure's.
        bool is_fixed(const program_t *program, type_t type);
        type_t fixed_element(const program_t *program, type_t type);
        // A vector of 15 (005/08 R2): its component's type, float32 or int32, and its count, 2 to 4.
        bool is_vector(const program_t *program, type_t type);
        type_t vector_component(const program_t *program, type_t type);
        uint32_t vector_count(const program_t *program, type_t type);
        // A `quat`'s and a matrix's (08-2), and any of 15's types: its scalar components' count, a matrix's columns'
        // in order (16 at most); 0 for any other type.
        bool is_quaternion(const program_t *program, type_t type);
        bool is_matrix(const program_t *program, type_t type);
        uint32_t matrix_count(const program_t *program, type_t type); // its columns, 3 or 4
        uint32_t math_components(const program_t *program, type_t type);
        // A vector operation's shape (005/08 R16), which says its accesses and operands: the destination first, written
        // whole, wherever it has one.
        enum class vector_shape_t : uint32_t
        {
            binary,        // the destination and two vectors of its type
            scalar,        // the destination and one vector of its type; one operand, a scalar of its component
            unary,         // the destination and one vector of its type
            clamp,         // the destination and three vectors of its type: the value, its low and high bounds
            equal,         // two vectors of one float type; a bool
            convert,       // the destination and one vector of its count and the other component
            swizzle_read,  // the destination and the source, of one component; the immediate its lanes and count
            swizzle_write, // the target, written at the immediate's lanes, and the source, of the lanes' count
            product,       // the destination and two sources by the product's types (08-2)
            resize,        // the destination, a matrix, and one matrix of the other size (08-2)
            math,          // `vector_math`: the destination and its function's sources, of its type; the immediate the
                           // function (core::math_function_t, 09 R15)
            reduce,        // `vector_dot`, `vector_length`, `vector_distance`: their sources, of one type; a `float`
                    matrix,        // `matrix_math`: the destination and its function's sources, as core::matrix_first_count
                           // and _second_count give, then its one `float` operand where it takes one;
                           // `matrix_determinant`: its matrix and a `float` (09-4, R26)
        };
        vector_shape_t vector_shape(opcode_t opcode);
        // Whether the first access of a row on vectors, quaternions or matrices is its destination: one that gives a
        // value, a comparison, a reduction or a determinant, has none and reads them all (AQ819).
        bool vector_has_destination(opcode_t opcode);
        // Whether an operation is one of 21's `math` operations, which the capability `math` covers (09 R15).
        bool is_math_operation(opcode_t opcode);
        // Whether an array's method is one over a whole array, `sum`, `min`, `max` or `fill` (09, plans/008-speed 06
        // V7), which a fixed array and a span parameter have too.
        bool is_whole_method(opcode_t opcode);
        // A product's or a resize's routine (core/vectors.h, 08-2), by its opcode and its first source's type.
        core::product_t vector_product(const program_t *program, opcode_t opcode, type_t first);
        // Whether a vector operation's vectors are of `int`, which traps per component (Q4); a conversion's, its
        // source's.
        bool vector_operation_is_integer(opcode_t opcode);
        // The routine's operation (core/vectors.h) a vector operation computes; `add` for the conversions and
        // swizzles, which compute none.
        core::vector_operation_t vector_operation(opcode_t opcode);
        // A swizzle's immediate (R5): `count` lanes, each 0 to 3, two bits each from the low ones, the count above
        // them.
        constexpr uint32_t swizzle_immediate(const uint32_t *lanes, uint32_t count)
        {
            uint32_t immediate = count << 8;
            for (uint32_t index = 0; index < count; index++)
            {
                immediate |= lanes[index] << (2 * index);
            }
            return immediate;
        }
        constexpr uint32_t swizzle_count(uint32_t immediate)
        {
            return immediate >> 8;
        }
        constexpr uint32_t swizzle_lane(uint32_t immediate, uint32_t index)
        {
            return (immediate >> (2 * index)) & 3;
        }
        // Whether a type is a result, R9's enum record of `ok` and `failed` with its checker type (005/04 R5), and how
        // many success values its `ok` holds.
        bool is_result(const program_t *program, type_t type);
        uint32_t success_count(const program_t *program, type_t result);
        // The scalars a type is: 1 for a scalar, a struct's leaves.
        uint32_t leaf_count(const program_t *program, type_t type);
        // Whether a constant holds a value of `type` apart, by its type alone (005/06 R36): a record past
        // CONSTANT_INLINE_BYTES.
        bool held_apart(const program_t *program, type_t type);
        // The leaves an array's element, a map's key or its value takes among its table's: one when it is held apart,
        // its node's index or CONSTANT_ZERO.
        uint32_t table_leaves(const program_t *program, type_t type);
        // What a struct constant's leaves and references are of: its type, or, a repeated one's, its one element's.
        type_t constant_listed(const program_t *program, const structure_constant_t &constant);
        // A struct constant's own leaves: those of what it lists less its references'; none of a zeros one.
        uint64_t own_leaves(const program_t *program, const structure_constant_t &constant);
        // Whether the block's node of a struct constant holds its every byte, so its place needs no other form:
        // neither another node nor a run of zeros stands for a part of it. By its type, never by its references here,
        // which name no field that has no scalar (AQ653): none of its parts is held apart; or, an enum's, neither its
        // own case's payload nor what the union leaves past it is past CONSTANT_INLINE_BYTES. An absent optional whose
        // value is held apart is never judged so: it is all zero, so its constant is a zeros one.
        bool node_is_whole(const program_t *program, const structure_constant_t &constant);
        // The type an access reaches through its path, and the scalars before it in its slot; TYPE_NONE for a path that
        // leaves its type, which the verifier reports.
        type_t access_type(const program_t *program, const function_t *function, const access_t &access, uint32_t *leaf);
        // The signature a call's operands, results and accesses after its first follow (006/02 R12): a `call`'s its
        // callee's; a `call_indirect`'s the one its immediate names; a member call's its member's, of the interface its
        // first access reads. Of a verified instruction alone.
        const signature_t &call_signature(const program_t *program, const function_t *function, const instruction_t &row);
        // Whether two places meet (06 R25): one slot, and one's path of fields a prefix of the other's.
        bool paths_meet(uint32_t first_slot, core::view_t<const uint32_t> first_path, uint32_t second_slot, core::view_t<const uint32_t> second_path);
        // Whether a record source's place meets the chain of places a writing row's destination lies in (06 R25,
        // AQ227, AQ232): the destination's own place, then, while that place is inside an element slot, the access the
        // slot's binding bound it in, each by paths_meet. `binding` holds each element slot's binding, its first
        // `element_reference`, or UINT32_MAX. The IR verifier refuses a writing row whose source meets its array's
        // chain, and the builder copies such a source to a temporary first by this same test, so they cannot disagree.
        // Each hop leaves an element slot for the slot it was bound in, so the walk is the bindings' depth.
        bool meets_chain(const function_t *function, uint32_t source_slot, core::view_t<const uint32_t> source_path, uint32_t slot, core::view_t<const uint32_t> path, core::view_t<const uint32_t> binding);

        // ---- verifying (ir_verifier.cpp) ----------------------------------------------------------------------------

        // What a check of a function found: every invariant held, a violation, which a caller makes an internal error
        // and never a diagnostic, or an allocator's refusal, which is no fault of the IR, so a caller reports it as the
        // refusal it is (D8).
        enum class verified_t : uint32_t
        {
            held = 0,
            violated, // `message` names the first violation
            refused,  // an allocator refused, and `message` is as it was
        };

        // Whether a built function keeps the IR's invariants (R6): its structure, SSA dominance, reachability, types,
        // positions, regions and counts. It is the compiler's check on itself, run after the builder and after every
        // pass that changed it, in every build, and after every pass where asserts are on. On a violation it appends
        // the first one's text to `message`, naming the function, the block, the instruction and the rule. It needs no
        // recursion. Refused when its scratch can't grow. It presumes the program's own tables, which `verify_program`
        // holds once before any function's check: the method tables, the struct constants and the equality marks
        // (AQ447).
        [[nodiscard]] verified_t verify(const program_t *program, uint32_t function, core::string_builder_t *message);
        // Whether `row`'s access `index` writes its slot whole (005/01 R18, the verifier's rule): a copy's, a
        // zeroing's, a move's and an operation's destination, its first access, or a call's struct result, never a
        // field, nor an element slot but at its binding. Codegen's table of slot effects is held to it (AQ291).
        bool writes_slot_whole(const program_t *program, const function_t *function, const instruction_t &row, uint32_t index);
        // Whether the program's own tables hold, each once, after the build. Its interfaces' members and its method
        // tables (plans/006-abstraction 02 R3, R5): each a run of the program's in order, each entry its member's for
        // the held value. Its struct constants by their structure (005/06 R36): each node's references in leaf order
        // and apart, each inside it, a field of its type starting there, and an earlier node of that type or zeros, so
        // a constant copied n times is held once (AQ180 (c)); a function's `copy_constant` is held by `verify` to name
        // a constant of its access's type.
        [[nodiscard]] verified_t verify_program(const program_t *program, core::string_builder_t *message);
        // The same of what a growth added past `before` (plans/006-abstraction 04 R3 (b)), what stands held already:
        // each table, struct constant, equality mark and leaf past its count, each run starting where the standing
        // ones end. From counts of zero it is `verify_program`.
        [[nodiscard]] verified_t verify_grown(const program_t *program, const grown_t &before, core::string_builder_t *message);

        // Whether a row binds an element for writing: an `element_reference` by its immediate, a `case_reference`
        // never.
        inline bool binds_writable(const instruction_t &row)
        {
            return row.opcode == opcode_t::element_reference && row.immediate != 0;
        }

        // The one scalar that a case's payload is, or an optional's value, which `make_case_of` makes the whole of: its
        // type, or TYPE_NONE for a payload of any other shape, or of a case that the row has no room for.
        type_t scalar_payload(const program_t *program, type_t type, uint64_t which);

        // How an instruction's access touches its place, for an element's pin (005/06 R43). `copies` is the class the
        // bytecode's `retained_of` must give the row the form selects (AQ214), which a case holds by walking compiled
        // programs' forms against their rows.
        enum class touch_t : uint8_t
        {
            reads,          // reads it, or a part of it, where it stands
            copies,         // copies it, or what it holds, into another place, so its arrays' storage gains a count: a
                            // copy's or a case's source, a record stored, pushed, inserted or filled, a struct passed
                            // by value, a slice's source, a record element loaded out, `last` and `reversed` (AQ209)
            writes,         // writes it, whole or in part, moves from it, or is the element slot a binding binds
            refers,         // passes it by `&`, or makes a span of it for reading, which a call takes
            refers_mutable, // passes it by `&mutable`
            binds,          // holds an element bound for reading
            binds_mutable,  // holds an element bound for writing, which makes a dynamic array its own
        };

        // The touch of `row`'s access `index`, by the accesses its form's line gives; a call's struct parameters by
        // their modes.
        touch_t touch_of(const program_t *program, const function_t *function, const instruction_t &row, uint32_t index);

        // ---- passes (passes.cpp) ------------------------------------------------------------------------------------

        // M3's passes (R7), in the order `optimize` runs them, each once and each linear in the function's IR. None
        // changes a result (D6): folding computes what an instruction computes, through the evaluator the VM's handlers
        // instantiate; CFG simplification removes only edges no execution takes; copy propagation replaces a value with
        // its equal; numbering keeps the first of the rows that give one value or bind one element; forwarding takes
        // copies out, each row then naming the place it copied from or to; and DCE removes
        // only what has no effect and no use. Each keeps every remaining instruction's
        // range, the regions (R2) and the counts (R5).
        enum class pass_t : uint32_t
        {
            constants = 0, // sparse conditional constant propagation, folding through core's evaluator
            control_flow,  // CFG simplification by R2's rules
            copies,        // copy propagation of block parameters
            numbering,     // what is known already not worked out again (plans/008-speed 02 N, numbering.cpp)
            forwarding,    // a copy's source read where it stands, or made where it goes (F, forwarding.cpp)
            promotion,     // a small struct's fields kept as values (P, promotion.cpp)
            dead_code,     // dead code elimination, rooted in every effect the table gives
        };

        constexpr uint32_t PASS_COUNT = static_cast<uint32_t>(pass_t::dead_code) + 1;

        core::string_view_t pass_name(pass_t pass); // as a message names it: "constants"
        // Runs one pass on a built function, which is then compacted and renumbered (R9): its blocks in reverse
        // postorder from the entry, a block's successors in its edges' order, and its values in that walk, each
        // constant at its first use. False when an allocator refused, the function then as it was.
        [[nodiscard]] bool run_pass(program_t *program, uint32_t function, pass_t pass);
        // Runs R7's passes in order on a built function, made anew after each that changes it and verified then (R6);
        // one that promotion changed has the first three once more after it (008/02 S17).
        // On a violation it appends the pass's name and the verifier's text to `message`; a function not built is one
        // too. Refused when a pass or the verifier was, the function then as the passes before it left it, which still
        // verifies. `without` leaves passes out, a bit each by pass_t, for a test that asks which one gave what it
        // found (008 Z4).
        [[nodiscard]] verified_t optimize(program_t *program, uint32_t function, core::string_builder_t *message, uint32_t without = 0);

        // ---- inlining (inlining.cpp, plans/008-speed 03 I) ----------------------------------------------------------

        // A program's direct calls as an inliner reads them: its functions, callees before their callers (T9); which of
        // them are in a cycle of calls (T6); how many calls name each; and, once a function has had its passes, the
        // rows that taking it costs, or 0 where it isn't taken.
        struct calls_t
        {
            core::array_t<uint32_t> order;
            core::array_t<uint8_t> cyclic;
            core::array_t<uint32_t> callers;
            core::array_t<uint32_t> rows;
            core::array_t<uint32_t> applies;  // the rows of one whose every call goes through its own parameters, or 0
            core::array_t<uint64_t> bytes;    // what its own slots hold in its frame's memory
        };

        // How much is taken (T10): a callee of so many rows, or of so many where one call names it and no host may; and
        // into one caller so many times its own rows, or so many, whichever is more.
        struct inline_limits_t
        {
            uint32_t rows = 32;
            uint32_t rows_of_one = 96;
            uint32_t growth = 4;
            uint32_t least_growth = 256;
            // A caller holds a body's slots in its frame's memory on every way, whether or not it comes by the call
            // (T26): a callee of so many bytes of its own, and so many into one caller, less where it is in a cycle of
            // calls, whose every level pays them (T6).
            uint32_t bytes = 256;
            uint32_t caller_bytes = 1024;
            uint32_t cyclic_bytes = 128;
        };

        void destroy(calls_t *calls);
        [[nodiscard]] bool read_calls(const program_t *program, calls_t *calls);
        void read_callee(const program_t *program, calls_t *calls, uint32_t function);
        [[nodiscard]] bool inline_calls(program_t *program, uint32_t function, calls_t *calls, const inline_limits_t &limits, bool *changed);

        constexpr uint32_t WITHOUT_INLINING = 1u << 31; // of `without`
        // And the passes that make values live longer than the source has them (plans/008-speed 02 S7).
        constexpr uint32_t WITHOUT_MEMORY = 1u << static_cast<uint32_t>(pass_t::numbering) | 1u << static_cast<uint32_t>(pass_t::forwarding) | 1u << static_cast<uint32_t>(pass_t::promotion);
        // Every built function of a program verified, copied into `plain` as it was built, and optimized, callees
        // before their callers.
        [[nodiscard]] verified_t optimize_program(program_t *program, core::array_t<function_t> *plain, uint32_t *plain_count, core::string_builder_t *message, uint32_t without = 0);

        // ---- capabilities (capabilities.cpp) ------------------------------------------------------------------------

        // What a target can run (R8, V4), each a bit of the set it declares. M3's are read from the operation table's
        // trap kinds, the IR's types, the call graph and the regions' recorded exits, so no list of their own can
        // disagree with what the IR holds.
        constexpr uint32_t CAPABILITY_INT64 = 1u << 0;      // 64-bit integers: an int64 or a uint64 value
        constexpr uint32_t CAPABILITY_FLOAT64 = 1u << 1;    // a float64 value
        constexpr uint32_t CAPABILITY_TRAPS = 1u << 2;      // an operation that may trap with 03's, 04's, 08's or 10's kinds
        constexpr uint32_t CAPABILITY_COUNTS = 1u << 3;     // V14's counts: a step, and a call's budget, depth and room
        constexpr uint32_t CAPABILITY_RECURSION = 1u << 4;  // a call in a cycle of the call graph
        constexpr uint32_t CAPABILITY_EXITS = 1u << 5;      // an exit R2's merge-block model has no form for
        constexpr uint32_t CAPABILITY_STRUCTURES = 1u << 6;   // a struct: a slot, or a type of the signature (005/01 R3)
        constexpr uint32_t CAPABILITY_ENUMERATIONS = 1u << 7; // an enum with payloads: a slot of one or of a payload (005/03 R9)
        constexpr uint32_t CAPABILITY_STRINGS = 1u << 8;      // a string: a slot or a signature's type that holds one (005/05)
        constexpr uint32_t CAPABILITY_ARRAYS = 1u << 9;       // an array: a slot or a signature's type that holds one (005/06)
        constexpr uint32_t CAPABILITY_MAPS = 1u << 10;        // a map: a slot or a signature's type that holds one (005/07)
        constexpr uint32_t CAPABILITY_MATH = 1u << 11;        // one of 21's `math` operations (plans/005-data 09 R15)
        constexpr uint32_t CAPABILITY_HOST = 1u << 12;        // a call of a host's function (plans/007-boundary 02 B10)
        constexpr uint32_t CAPABILITY_COUNT = 13;
        static_assert(CAPABILITY_HOST == 1u << (CAPABILITY_COUNT - 1), "the count is the last capability's bit and one");
        // Bytecode, the one target built, declares every capability, structs' since stage 01's compiler (005/01 R20's
        // 01-3): a struct's slots are frame memory and references (R17, R19, R22); an enum with payloads' since 03-2's
        // (005/03 R9), its record of its cases' payloads, made and unpacked by `make_case` and `unpack_case`; strings'
        // since 05-1's (005/05 R1, R3), counted fields its records hold.
        constexpr uint32_t CAPABILITIES_BYTECODE = (1u << CAPABILITY_COUNT) - 1;

        core::string_view_t capability_name(uint32_t capability); // one CAPABILITY_* bit, as a message names it: "float64"

        // What a program uses, and the first capability a target lacks.
        struct capabilities_t
        {
            uint32_t used;         // every CAPABILITY_* bit the program's built functions use
            uint32_t lacking;      // the first use the target lacks, in function order: one bit, or 0 for none
            uint32_t function;     // the function of that use
            source::range_t range; // where: its instruction's range, or else the function's name
        };

        // Which capabilities a program's built functions use, and the first use the target `declared` lacks (R8): one
        // walk of each function's signature, instructions and regions, with recursion from the call graph's strongly
        // connected components, found without recursion. In M3 it is a result, not a catalogue code, since no target
        // lacks anything. It is checked on the IR as built, so what it finds never depends on the optimization level,
        // and the passes only remove what a program uses. False when an allocator refused.
        [[nodiscard]] bool check_capabilities(const program_t *program, uint32_t declared, capabilities_t *result);

        // ---- the dump (ir_dump.cpp) ---------------------------------------------------------------------------------

        // The program as text, for golden tests (K6): each function's index, name and signature, then a built one's
        // regions and its blocks with their parameters, instructions and edges, each position as `@line:column`. The
        // format is stable: tests compare it byte for byte. False when `out` can't grow.
        [[nodiscard]] bool dump(const program_t *program, const semantic::model_t *model, const core::interner_t *interner, const source::registry_t *registry, core::string_builder_t *out);
        [[nodiscard]] bool dump_function(const program_t *program, const semantic::model_t *model, const core::interner_t *interner, const source::registry_t *registry, uint32_t function, core::string_builder_t *out);
    } // namespace ir
} // namespace pyco_script
