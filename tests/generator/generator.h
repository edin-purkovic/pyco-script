#pragma once
// generator/generator.h - the program generator (plans/003 10 R1): random programs of M3's subset, as source text, for
// the fuzzes' oracle (tests/generator/) and for the spec suite's mutators. A test library, never part of
// libpyco_script.a, which the dependency check holds, as it holds the interpreter and the evaluator.
//
// A program is one or more files: `main.pyco`, with `main` its entry, and modules `m_<k>.pyco` it imports. It is drawn
// under a swarm mask of features (R1), so each program uses some of them and rare pairs come up often. Every name is
// unique in its program, every binary operation is parenthesized, so no precedence or shadowing rule is met, and the
// operations that may trap are guarded (an operand masked, a divisor kept nonzero, a count kept in range, a float
// converted to an integer by `saturating_convert`), with traps planted on purpose by the mask's chance (R2). Loops are
// bounded by a counter or a range of literals; `break`, `continue` and `return` end the block they are in; calls go
// only to functions drawn before, so recursion is only the planted, bounded kind. A pressure function keeps up to
// `pressure_most` values live across a call, so its program may meet E9909, the one diagnostic the oracle allows, and
// only at that function's name (R12). With FEATURE_TWINS, folded twins are drawn beside the program, after it, each an
// expression of typed literals written twice, for the oracle to judge as side programs of their own (R15). With
// FEATURE_STRUCTS the root declares structs, nested and with defaults, which its functions take in each mode and
// return, and whose fields are read, assigned, passed `&mutable` and compared (plans/005-data 01 R13). With
// FEATURE_METHODS some of the root's functions are its structs' methods, plain and mutable, called on paths, `this` and
// temporaries, `this` passed on in them (plans/005-data 02 R9). With FEATURE_DISTINCT the root defines distinct types
// over its numeric types, whose values its expressions make, combine with their operators and built-in functions,
// compare and convert back, and aliases of its scalar types, written where their targets go (02 R9). With FEATURE_ENUMS
// the root defines enums, with payloads and without, each with a plain and a mutable method, whose values its
// expressions make, a payload's from expressions or literals, convert to their integers and back when they have no
// payloads, compare, take apart by `match`, a payload's fields bound in its plain method, and test by `is`, and its
// statements hold in locals that a mutable method changes. With FEATURE_MATCH its expressions and statements `match` on
// integers and bools, by constants and ranges, exhaustive by construction, and test them by `is` (plans/005-data 03
// R11). With FEATURE_OPTIONALS its expressions make optionals of its scalars, its structs and its enums, by
// `checked_*`, `checked_convert[T]` and wrapped ternary arms, nested at a rate, and take their values out by `??`, `?.`
// and `must` of one sure to hold a value, or compare them; its statements take them apart by `if :=` and the `else`
// guard, and hold them in locals a wrapping assigns and a mutable method changes through `?.`; and the root has a
// function returning one by `try` through a deferred block, which its expressions call (plans/005-data 04 R10). With
// FEATURE_RESULTS the root has an error enum and two functions returning results: one failing by `fail`, from an `else`
// guard too, through a deferred block at a rate, and one of two success values by `try` on it; its expressions take
// their values out by `??`, `must` of a call sure to succeed, or planted on one that fails, and `match`, and test them
// by `is` and `==`; its statements by `if :=`, the guard and `must` of two values (04 R10). With FEATURE_STRINGS its
// statements declare string locals, append literals to them, assign them joins and slices, and walk their characters by
// `for`, with offsets at a rate; its `int` and `bool` expressions read strings' lengths, a byte guarded by the length
// or planted past it, a slice planted inside a character, and their orderings and equality (005/05). No string is ever
// joined with another local or appended to itself, so every string grows by a literal at a time. With FEATURE_ARRAYS
// its statements declare locals of `[]int`, and with the features they need of `[]string`, `[][]int` and `[]s_N`, from
// literals, `[]T{}`, copies, slices and `split`; push onto them, in loops too; store into an element guarded by the
// length, compound and `++`, or planted past it; walk them by value with their positions at a rate, pushing onto the
// walked array itself; and pop an empty one where traps are planted. Its `int` and `bool` expressions read their
// lengths, an element guarded by the length or planted past it, a `pop` guarded likewise, and their equality
// (005/06-1). With FEATURE_VECTORS the root writes the vector family (005/08 Q14): a `vecN` function and an `ivecM`
// one, N and M drawn from 2 to 4, each taking every operator and its scalar forms, `min`, `max`, `abs` and `clamp`,
// swizzles read and written, and vectors in a struct in an array and in a map (an integer one's as keys), folded into
// an `int` by their bits, and a `clamp` whose last argument's call changes its first's variable (AQ281); its
// statements call both, an integer one's divisor kept from zero, or zero where traps are planted. The `vecN` function
// calls the family's quaternions and matrices (08-2), `matK` with K 4 where N is 4 and 3 otherwise, with no draw of
// their own: every operator of 15 on a `quat` and a `matK`, both products, a resize there and back, a swizzle read of
// a `quat` and one written whole and compound (AQ288), a column written by a product of itself (Q7), a distinct
// `quat` times a scalar (R9), defaults, and both in a struct in an array and a `quat` in a map. Each function also
// reads a construction through a selector before it is held (AQ294): a conversion, a built-in's result and its
// swizzle, and a distinct vector's.
//
// Each production of an operation is one row of `productions()`, which a case holds to the IR's table
// (ir::operation_info) and its conversions to 03's (ir::converts), so a new operation the generator lacks fails a case.

#include "generator/host_module.h"
#include "generator/places.h"
#include "test/test.h"

#include <pyco-script/src/internal.h>
#include <pyco-script/src/ir/ir.h>

namespace pyco_script
{
    namespace generator
    {
        // The swarm mask's features (R1): a program draws a mask, and only what it holds is generated.
        constexpr uint64_t FEATURE_NARROW_INTEGERS = uint64_t{1} << 0; // int8, int16, uint8, uint16
        constexpr uint64_t FEATURE_WIDE_INTEGERS = uint64_t{1} << 1;   // int64, uint32, uint64
        constexpr uint64_t FEATURE_FLOATS = uint64_t{1} << 2;          // float32, float64
        constexpr uint64_t FEATURE_BOOLS = uint64_t{1} << 3;           // bool values, comparisons and logic
        constexpr uint64_t FEATURE_BITS = uint64_t{1} << 4;            // the bitwise operators, shifts and rotations
        constexpr uint64_t FEATURE_CONVERSIONS = uint64_t{1} << 5;     // `T(x)` and the deliberate conversions
        constexpr uint64_t FEATURE_BUILT_INS = uint64_t{1} << 6;       // min, max, clamp, abs, the wrapping and saturating kin
        constexpr uint64_t FEATURE_CONSTANTS = uint64_t{1} << 7;       // module constants, untyped, adapting to their use
        constexpr uint64_t FEATURE_TERNARY = uint64_t{1} << 8;         // `if c then a else b`
        constexpr uint64_t FEATURE_BRANCHES = uint64_t{1} << 9;        // `if`, `else if`, `else`
        constexpr uint64_t FEATURE_LOOPS = uint64_t{1} << 10;          // `while`, `while { }` and `for`
        constexpr uint64_t FEATURE_JUMPS = uint64_t{1} << 11;          // `break`, `continue`, labels and early returns
        constexpr uint64_t FEATURE_DEFER = uint64_t{1} << 12;          // `defer`
        constexpr uint64_t FEATURE_CALLS = uint64_t{1} << 13;          // functions besides `main`, several results, calls nested in arguments
        constexpr uint64_t FEATURE_MODES = uint64_t{1} << 14;          // `&` and `&mutable` parameters
        constexpr uint64_t FEATURE_MODULES = uint64_t{1} << 15;        // modules imported by the root
        constexpr uint64_t FEATURE_RECURSION = uint64_t{1} << 16;      // a recursive function, bounded by its argument
        constexpr uint64_t FEATURE_PRESSURE = uint64_t{1} << 17;       // a function keeping many values live across a call
        constexpr uint64_t FEATURE_TRAPS = uint64_t{1} << 18;          // traps planted where a guard would be
        constexpr uint64_t FEATURE_TWINS = uint64_t{1} << 19;          // folded twins beside the program (R15)
        constexpr uint64_t FEATURE_STRUCTS = uint64_t{1} << 20;        // the root's structs and their fields (plans/005-data 01 R13)
        constexpr uint64_t FEATURE_METHODS = uint64_t{1} << 21;        // the root's structs' methods, with FEATURE_STRUCTS (02 R9)
        constexpr uint64_t FEATURE_DISTINCT = uint64_t{1} << 22;       // the root's distinct types and aliases (02 R9)
        constexpr uint64_t FEATURE_ENUMS = uint64_t{1} << 23;          // the root's enums, with payloads and without, and their methods (03 R11)
        constexpr uint64_t FEATURE_MATCH = uint64_t{1} << 24;          // `match` on integers and bools, and `is` (03 R11)
        constexpr uint64_t FEATURE_OPTIONALS = uint64_t{1} << 25;      // optionals, their forms, `checked_*` and `try` (04 R10)
        constexpr uint64_t FEATURE_RESULTS = uint64_t{1} << 26;        // results, `fail`, `try` on one and their forms (04 R10)
        constexpr uint64_t FEATURE_STRINGS = uint64_t{1} << 27;        // string locals, `+`, `+=`, slices, `length`, `byte` and `for` (005/05)
        constexpr uint64_t FEATURE_ARRAYS = uint64_t{1} << 28;         // dynamic arrays by value, their rows and their `for` (005/06-1)
        constexpr uint64_t FEATURE_MAPS = uint64_t{1} << 29;           // maps by value, their rows, `==`, text and `for` (005/07-1)
        constexpr uint64_t FEATURE_VECTORS = uint64_t{1} << 30;        // the vector family, float and integer (005/08 Q14)
        constexpr uint64_t FEATURE_MATH = uint64_t{1} << 31;           // 21's `math` in the root, its functions on scalars (005/09 Q15)
        // Function values (plans/006-abstraction 01 R15): the reach family's `r_N_through`, a call through a parameter
        // given a module function, an inline function capturing locals and passed on, `sort_by` keys and a built-in
        // made a value; the first feature past 32 bits, the mask widened to 64 for it.
        constexpr uint64_t FEATURE_FUNCTION_VALUES = uint64_t{1} << 32;
        // Interface values (plans/006-abstraction 02 R13): the reach family's `r_N_shapes`, an interface held by two
        // structs and a distinct scalar, its values converted at an argument, a return, an array's element, an `if`'s
        // and a `match`'s arms and written out, its members called, `mutable` on an element and on a shared copy, and
        // through `?.`; with function values, one captured by an inline function and one passed through a value.
        constexpr uint64_t FEATURE_INTERFACES = uint64_t{1} << 33;
        // Generics (plans/006-abstraction 03 R10): the reach family's `r_N_generics`, a generic drawn over a constraint
        // of the seven or an interface, or a generic struct with methods, its instances at two or three types it
        // admits and the twin of each written by hand, both called with one draw; the oracle holds each instance's
        // bytecode to its twin's (X7).
        constexpr uint64_t FEATURE_GENERICS = uint64_t{1} << 34;
        // The places family (plans/006-abstraction 05): functions that each take one use of one place or value, and the
        // text of a type that holds itself (generator/places.h), each called by `main` under an assertion of its own.
        constexpr uint64_t FEATURE_PLACES = uint64_t{1} << 35;
        // A host's module drawn with the program (generator/host_module.h, plans/007-boundary 07-4), its functions
        // called beside the root's twins of them: only for a caller that gives the program that host (`hosted`).
        constexpr uint64_t FEATURE_HOST = uint64_t{1} << 36;
        constexpr uint64_t FEATURE_ALL = (uint64_t{1} << 37) - 1; // every bit a feature, FEATURE_HOST the 37th

        struct options_t
        {
            uint64_t features;                  // the mask; 0 draws one, each feature with even chance
            uint32_t byte_budget;               // the whole program's text, after which only leaves are drawn
            uint32_t expression_depth;          // the deepest an expression nests
            uint32_t statement_depth;           // the deepest a block nests
            uint32_t function_most;             // functions besides `main`, across every file
            uint32_t module_most;               // modules besides the root
            uint32_t pressure_most;             // the most values a pressure function keeps live, past the frame's 255 (D19)
            uint32_t pressure_past_per_hundred; // its chance of more than its frame holds, so E9909 is met (AQ25)
            uint32_t trap_per_thousand;         // a planted trap's chance at each guard, with FEATURE_TRAPS
            bool literal_leaves;                // every leaf a literal, each expression over constants (AQ52's case)
            uint32_t constant_families;         // the families whose statements a constant runs, a bit each, where the root has them; 0 draws each (AQ670)
            bool hosted;                        // the caller compiles and runs it with a host of its own (`module`), so FEATURE_HOST may be drawn
        };

        // A pressure function keeps more values live than its frame holds 5 times in 100, so in about 2.5% of
        // programs, the feature being drawn half the time; 70 times in 100 it keeps 129 to 254, past r127 (AQ25), and
        // else 1 to 128.
        constexpr options_t DEFAULT_OPTIONS = {.features = 0, .byte_budget = 6000, .expression_depth = 4, .statement_depth = 3, .function_most = 6, .module_most = 2, .pressure_most = 300, .pressure_past_per_hundred = 5, .trap_per_thousand = 5, .literal_leaves = false, .constant_families = 0, .hosted = false};

        // The same for a caller that hosts what it draws, as the oracle does.
        constexpr options_t with_host(options_t options)
        {
            options.hosted = true;
            return options;
        }
        constexpr options_t HOSTED_OPTIONS = with_host(DEFAULT_OPTIONS);

        // ---- the productions ----------------------------------------------------------------------------------------

        // How a production is written.
        enum class shape_t : uint8_t
        {
            none = 0,
            infix,      // `(a op b)`
            prefix,     // `op(a)`: `-`, `~`, `!`
            call_one,   // `name(a)`
            call_two,   // `name(a, b)`
            call_three, // `name(a, b, c)`
            shift,      // `(a op count)`, the count of any integer type
            rotation,   // `name(a, count)`, the count of any integer type
            comparison, // `(a op b)`, a bool of two operands of another type
            conversion, // `T(x)`
            deliberate, // `name[T](x)`
        };

        // How a production keeps from trapping when it is not planted.
        enum class guard_t : uint8_t
        {
            none = 0,
            small_operands,   // each operand masked to 0..15 (`* ` the second to 0..7), so + and * fit int8
            unsigned_minuend, // `(a | 16) - (b & 15)`, so an unsigned difference is never negative
            divisor,          // the divisor masked to 1..7, an integer's, or kept from 0.5 up, a float's
            magnitude,        // the operand masked to 0..63, so `-` and `abs` never meet the smallest value
            count,            // a shift's count masked to 0..width - 1
            conversion,       // a checked conversion's operand masked to 0..63, or a float's saturated
        };

        // One way the generator writes an operation of the IR's table, on the operand types it serves.
        struct production_t
        {
            ir::opcode_t opcode;
            ir::operand_types_t operand_types;
            shape_t shape;
            guard_t guard;
            const char *spelling; // the operator, or the function's name
            ir::trap_t planted;   // what an unguarded one may raise; none when it never traps
        };

        core::view_t<const production_t> productions();
        // The operation `T(x)` is from `from` to `to`, by the generator's own reading of 03's table: `convert` when it
        // never traps, `convert_checked` when it may, and `step` for a pair that is no conversion (to bool, or the same
        // type). A case holds it to ir::converts.
        ir::opcode_t conversion_of(ir::type_t from, ir::type_t to);
        // Whether the deliberate conversion `opcode` (saturating_convert, wrapping_convert or bit_cast) is written from
        // `from` to `to`.
        bool deliberate_of(ir::opcode_t opcode, ir::type_t from, ir::type_t to);

        // ---- programs -----------------------------------------------------------------------------------------------

        // Where a part of a file's text is, for the reducer (generator/reducer.cpp): a function, which it deletes; a
        // statement, which it deletes; or an expression of `type`, which it replaces with a literal of that type.
        enum class range_kind_t : uint8_t
        {
            none = 0,
            function,
            statement,
            expression,
        };

        struct range_t
        {
            uint32_t file;
            uint32_t first; // bytes into the file's text
            uint32_t end;
            range_kind_t kind;
            ir::type_t type; // an expression's
        };

        // A file of the program: its path and its text, each in the program's `bytes`.
        struct file_t
        {
            uint32_t path_first;
            uint32_t path_length;
            uint32_t text_first;
            uint32_t text_length;
        };

        // What a program holds of the generator's constructs, for the census (R1).
        enum class construct_t : uint32_t
        {
            function = 0,
            by_value_parameter,
            reference_parameter,
            mutable_parameter,
            several_results,
            call,
            nested_call,
            module_call,
            recursion,
            if_statement,
            else_branch,
            while_loop,
            endless_loop,
            for_loop,
            label,
            break_statement,
            continue_statement,
            early_return,
            defer,
            constant,
            ternary,
            assert_statement,
            compound_assignment,
            multiple_assignment,
            discard,
            module,
            pressure,
            structure,            // a struct declared
            structure_value,      // a struct local, parameter or call result declared
            structure_result,     // a function's struct result
            field_read,           // a field path read
            field_write,          // a field path assigned
            copy_changed,         // a struct copied, then a field of the copy assigned
            structure_comparison, // `==` or `!=` of two structs
            field_reference,      // a field path passed `&mutable`
            not_a_number,         // a float field assigned a NaN, which `==` holds unequal to itself
            method,               // a plain method defined
            mutable_method,       // a mutable method defined
            method_call,          // a plain method called
            mutable_method_call,  // a mutable method called
            distinct_type,        // a distinct type defined
            alias,                // an alias defined
            alias_use,            // an alias written where its target goes
            distinct_conversion,  // a value converted to a distinct type, or from one to its base
            distinct_operation,   // an operator or a built-in function of a distinct type, or a comparison of two
            enumeration,          // an enum defined
            enum_conversion,      // an enum value converted to its integer, or an integer to an enum at run time
            enum_comparison,      // `==` or `!=` of two enum values
            enum_method_call,     // an enum's plain method called
            enum_mutable_call,    // an enum's mutable method called on a local
            match_expression,     // `match` as an expression
            match_statement,      // `match` as a statement
            match_range,          // a range among a match's patterns
            match_whole_range,    // an integer match covering its type by ranges alone, with no `_`
            alternatives,         // an arm's or an `is`'s patterns joined by `|` (005/04 R15)
            is_test,              // `value is pattern`
            payload_enumeration,  // an enum with payloads defined (005/03 R9)
            case_value,           // a case with a payload built from its fields' expressions
            binding,              // a payload's field bound by a case pattern and read
            optional_value,       // a `?T` drawn: a `checked_*`, a `checked_convert[T]`, a wrapped arm or `?T{}` (005/04 R10)
            nested_optional,      // a `??T`'s value taken back by `??`
            fallback,             // `a ?? b`, or a chain of them
            optional_step,        // `?.` of a field or a plain method
            mutable_step,         // `?.` of a mutable method on an optional local, written back whole (U4)
            must_call,            // `must` of an optional sure to hold a value, or planted on an empty one
            optional_comparison,  // `==` or `!=` of two optionals, or of one and `none`
            binding_if,           // `if value := maybe`, with its `else` or `else if` at a rate
            guard,                // `value := maybe else { ... }`, its block leaving by `break`, `continue` or `return`
            optional_local,       // a `?T` local, assigned a `T` by its wrapping, then read by `??`
            try_function,         // the root's function returning `?T` by `try`, through a deferred block
            try_call,             // its call, its `none` taken back by `??`
            result_function,      // the root's functions returning results, by `fail` and by `try` (005/04 R10)
            result_value,         // a result's value taken out by `??`, `must` or `match`, or tested by `is` or `==`
            result_binding,       // a result's two success values taken out by `if :=`, the guard or `must`
            string_local,         // a string local declared (005/05)
            string_join,          // `a + b` of a string local and a literal
            string_append,        // `v += "..."`
            string_slice,         // a string's slice, its whole, an empty one or one planted inside a character
            string_read,          // `length()`, or `byte(i)` guarded by the length or planted past it
            string_comparison,    // `<`, `<=`, `==` or `!=` of two strings
            string_loop,          // `for c in text`, or `for o, c in text`
            string_match,         // a string's `match` or `is` against distinct literals, `|` among them (R23)
            string_interpolation, // an interpolated string of values made at run time or constant, with specifiers (R7, R25)
            string_method,        // 10's methods: a search's bool, `find`'s offset or -1, and `trim()` (05-2)
            counted_constant,     // constants holding an empty `?string` in a struct, a `??string` and a payload (AQ152)
            array_local,          // an array local declared, of `[]int`, `[]string`, `[][]int` or `[]s_N` (005/06-1)
            array_literal,        // `[a, b]` or `[]T{}`
            array_push,           // `v.push(x)`
            array_store,          // `v[i] = x`, `+=` or `++`, guarded by the length or planted past it
            array_read,           // `length()`, or an element guarded by the length or planted past it
            array_pop,            // `pop()` guarded by the length, or of an empty array where traps are planted
            array_slice,          // `v[a ..< b]` within its length
            array_loop,           // `for x in v`, or `for i, x in v`
            array_comparison,     // `==` or `!=` of two arrays
            array_split,          // `text.split(separator)`, or planted with an empty separator made at run time
            holder_local,         // a local of the holder, `h_N`, whose fields are arrays (005/06-1b)
            holder_literal,       // `h_N { .a_I = [x], ... }` of values made at run time, declared, assigned or pushed (AQ167)
            field_array_method,   // `h.a_I.push(x)`, `pop()` or `length()` on a struct field's array (AQ166)
            field_array_store,    // `h.a_I[i] = x`, `+=` or `++`, or `h.a_G[i] = [x]`, guarded by the length (AQ166)
            optional_array,       // an array where `?[]int` is wanted, wrapped, or a `?[]int` read through `??` (AQ168)
            typed_slice_bounds,   // an array's slice whose bounds are of a drawn integer type, at and past its ends (R24)
            range_step,           // `for v in a ..< b by s`, a step up or down, constant or made at run time (R13)
            wide_struct,          // a struct past CONSTANT_INLINE_BYTES declared, copied, a leaf written, compared (R36)
            wide_enum,            // an enum with a case past it given a small case after a large one, `==` by bytes (R36)
            wide_optional,        // an optional of the wide struct, full and empty (R36)
            wide_array,           // an array of the wide struct: a literal, a `::` constant twice, a struct's default (R36),
                                  // and an element's field written by a value reading the array (AQ282)
            fixed_local,          // a `[4]int` written and read at run-time indexes, looped, measured, as text (06 R2)
            fixed_comparison,     // a listed `[4]int` from a function, copied, an element written, `==` (06 R2, R10)
            fixed_field,          // a struct holding `[F_N]f_T`, its length a constant declared after it (06 R34)
            fixed_fill,           // `[512]f_T` of a default not zero, filled in place, and a zero one a zero run (R35)
            fixed_slice,          // an alias's `[3]f_T{}` sliced at a run-time bound, a distinct type over it converted
                                  // both ways and compared, a loop over records, strings sliced (AQ184-AQ186, R39)
            fixed_empty,          // fields of no leaves, `[2000][0]int` and `[3000]f_E` past the inline bytes and
                                  // `[10]f_E` under them, beside an `int`, copied, compared and read (AQ190, AQ191)
            array_method,         // `insert`, `remove`, `swap`, `clear`, `reserve` or `sort` on a local, its index
                                  // guarded by the length or planted past it, a negative count planted (005/06-2c)
            array_search,         // `contains`, `index_of`, `last` or `reversed` of a local (005/06-2c)
            fixed_method,         // a fixed array's `contains`, `index_of`, `swap`, `reversed` and `sort`, of `[4]int`
                                  // and of `f_R`'s records (005/06-2c)
            array_reference_loop, // `for &x in v` or `for &mutable x in v`, the body never naming `v` (06-3, E1101)
            element_argument,     // `f(&mutable v[0])`, `f(v[0])` to a `&`, or a receiver `v[0].f()`, guarded (06-3)
            tree_built,           // `t_N`, a struct holding an array of itself, built, pushed into its own children
                                  // and inserted, copied, a deep leaf written, compared, searched, as text (06 R25)
            tree_walked,          // a chain of `t_N` built in a loop, then walked down by `kids[0]`, `pop()`, `remove(0)`
                                  // or `last()`, the walk's start compared and written as text (06 R25, R29's order)
            map_local,            // a local of `[int: int]`, `[string: int]` or `[int: []int]` (005/07-1)
            map_literal,          // a literal of one to three entries, its keys distinct literals, or `[K: V]{}`
            map_insert,           // `m[k] = v`, a new key or a present one's value, in loops too
            map_remove,           // `_ = m.remove(k)`, present or not, or `m.clear()`
            map_read,             // `m.length()`, `m[k] ?? d`, `m.contains(k)`, `m == m2` or its text, into a local
            map_loop,             // `for k, x in m`, its body free to write `m`, which walks the map as it began (R6)
            map_reference_loop,   // `for k, &x in m` or `for k, &mutable x in m`, the body never naming `m` (07 R7)
            map_binding,          // `if &mutable v := m[k] { } else { m[k] = x }`, the block never naming `m` (07 R20)
            map_this_write,       // a mutable method's map in `this` written by a loop of calls: an insert, a binding, a
                                  // `contains` read back, a reference walk, a removal, a `&` binding's read (AQ260)
            bound_index,          // an index written through, a store's or a `&mutable` argument's, a `match` binding
                                  // payloads (AQ245)
            span_call,            // an array, a fixed array or a part of either passed to a `&` span (005/07 R23)
            span_write,           // a `&mutable` span written, whole or a part, a part of a span passed on (R23, R27)
            lent_passed_over,     // a draw for a mutation that met a variable a call being written lends, and took
                                  // another (E0511's rule kept, AQ270: GL1's draw)
            hidden_passed_over,   // a draw that met a variable a reference holds, hidden, and took another (E1101's
                                  // rule kept, AQ270: RX15's draw)
            vector_call,          // the float vector family's function called with two vectors and a scalar (005/08 Q14)
            integer_vector_call,  // the integer one's, its divisor kept from zero or, planted, zero (Q14, AQ277)
            vectors_of_two,       // a call of the family whose float or integer vectors have 2 components (Q14: each type)
            vectors_of_three,     // 3 components
            vectors_of_four,      // 4 components
            quaternion_call,      // the family's quaternions and matrices, from the float function (005/08-2)
            matrices_of_three,    // a call of it whose matrices are `mat3`
            matrices_of_four,     // `mat4`
            strings_call,         // a call of 22's `strings` in a string expression, its count, width or fill drawn near
                                  // its edges, a trapping one with FEATURE_TRAPS (005-data 10 R8)
            strings_parse,        // `parse_int[T]` or `parse_float[T]` in a number's expression, `?? ` a literal, on a
                                  // text near its grammar's edges or a value's own text form (10-2)
            vector_operations,    // a float vector's `*` and `/` of two vectors and a scalar's `/` by one; an int
                                  // vector's `/` and `%` by a scalar and a scalar's by it (005/11 R2)
            vector_held,          // a vector in an optional, in an enum's payload and in a module constant (R2)
            map_nested,           // a map of maps, and an array of maps (R2)
            map_keyed,            // a map keyed by `bool`, and one keyed by an enum (R2)
            map_listed,           // a map's `keys()` and `values()` walked (R2)
            map_value_reference,  // `for k, &mutable list in m` over a map of arrays (R2)
            float_conversion,     // `checked_convert` and `saturating_convert` from a `float32` and a `float64` read at
                                  // run time, to every integer width (R2)
            fixed_reference,      // a fixed array's record element passed `&` and `&mutable`, and a method's receiver (R2)
            fixed_scalar_fill,    // a `[260]int` of one constant repeated, past CONSTANT_INLINE_BYTES (R2)
            scalar_insert,        // a scalar array's `insert` on a local its guard holds for (R2)
            struct_constant,      // a module constant of a root struct (R2)
            enum_constant,        // a module constant of an enum (R2)
            method_chain,         // a method called on a method call's result (R2)
            this_call,            // `this.f()` inside a method (R2)
            float_branch,         // a float's `<` and `<=` in an `if` with `||`, and its `==` and `!=`, as fused branches (R4)
            integer_narrowing,    // `checked_convert` and `saturating_convert` from a `uint64` read at run time to each
                                  // narrower unsigned width (R4)
            function_through,     // a call through a parameter given a module function, and the parameter passed on
                                  // (plans/006-abstraction 01)
            inline_capture,       // an inline function capturing a local, at a call
            sort_key,             // `sort_by` with an inline key and a built-in key
            built_in_value,       // a built-in made a function value, `abs`
            capture_counted,      // captures of a string parameter, an array local and a map local (Q11, AQ400)
            capture_struct,       // a struct local captured, and `this` in a method
            inline_nested,        // an inline function inside an inline function, capturing through both
            function_write_back,  // a scalar `&mutable` parameter of a function type, written back through the value
            sort_string_key,      // `sort_by` with a string key
            fixed_sort_key,       // a fixed array's `sort_by`, the `fixed_sort_by` row (AQ416)
            function_struct,      // a function value that gives a struct, declared, assigned and returned (AQ545)
            interface_conversion, // a value converted to an interface, at each place 02 R19 names (plans/006-abstraction 02)
            interface_member,     // a member called through an interface value, over an array of them
            interface_mutable,    // a `mutable` member called, on an element and on a copy sharing its block
            interface_optional,   // members called through `?.` on a `?shape`, read and `mutable`, present and not
            interface_scalar,     // a distinct scalar held, its members called through its made functions (R5)
            interface_captured,   // an interface value captured by an inline function, and one passed through a value
            interface_same_lowered, // two distinct types of `int` converted to one interface, each asserted by its own method (AQ442)
            generic_ordered,        // a generic over `ordered` and its twins (plans/006-abstraction 03 R10), each kind once a program
            generic_numeric,        // over `numeric`
            generic_integer,        // over `integer`
            generic_comparable,     // over `comparable`
            generic_hashable,       // over `hashable`, a map keyed by its parameter
            generic_defaulted,      // over `defaulted`, its parameter's default
            generic_printable,      // over `printable`, its parameter interpolated
            generic_interface,      // over an interface, its member called directly in each instance (X7)
            generic_struct,         // a generic struct with methods, at two types, beside a struct written for each
            generic_whole,          // a function drawn as any other, written as a generic's one instance, `f_N[Z](_z Z, ...)` (AQ682)
            constant_count,         // a distinct integer shifted or rotated by a plain constant, in one of its forms (AQ682)
            waiting_operand,        // constants that wait for a type, an `if`'s arms or a shift, beside a typed operand (AQ685)
            waiting_conversion,     // those given their type by a conversion, which reaches the arms
            vector_prefix,          // a chain's constants before a vector (AQ687)
            fixed_literal,          // a literal that is a `[4]int` by the one beside it alone (AQ691)
            constant_run,           // a call run at compile time as a constant, held to the same call at run time (04 Q11)
            constant_fields,        // one of those whose struct holds a float, compared field by field (006/05 R4)
            constant_scalar,        // a drawn constant's type and those it is made of, one of each kind 18 lets it hold (R4)
            constant_vector,        // a vector, a quaternion or a matrix
            constant_string,
            constant_enum,
            constant_optional,
            constant_struct,
            constant_fixed,
            constant_array,
            constant_map,
            constant_result,        // a result held in one of the others, `ok` or its error (AQ530)
            constant_generic,       // an enum or a struct of those that is a generic's instance, over its first part's type
            constant_empty_last,    // an enum of those whose case with no payload is its last, its tag not 0 (R14, AQ519)
            constant_work_search,   // a constant that does charged work (04 R24): a string built, searched and split
            constant_work_map,      // a map filled, read and an entry removed
            constant_work_sort,     // an array sorted, by itself or by a key
            constant_work_text,     // floats written at a precision
            constant_work_parse,    // integers or floats read from text
            constant_work_step,     // an optional's value written through `?.` (006/05, AQ626)
            constant_table,         // a constant that is a table of rows, read by the run's index (006/05 R16)
            constant_table_wide,    // one whose row is past 1,024 bytes, each a node of its own
            constant_table_filled,  // one with two filled rows or more, the others zero (AQ589)
            constant_table_repeated, // one whose rows are all the row's default, which is not zero
            reversed_declarations,  // a program whose files hold their declarations last first, so uses stand above (02)
            shuffled_declarations,  // one whose files hold them in a drawn order
            place_use,              // one use of one place or value, `pairs` counting which (006/05)
            place_constant,         // one of those run as a constant too
            cycle_text,             // the text of a type that holds itself, `cycles` counting which (AQ625)
            constant_operations,    // a constant that does every operation of one scalar type (006/05 R1, AQ670)
            constant_families,      // one that does the work of the root's own families
            host_pair,              // a function of the host's called beside its twin, `host_pairs` counting which (007/07-4)
            host_call,              // one with an effect of its own called where any function is
            host_property,          // a property of the host's read and written
            host_event,             // an event emitted
            count,
        };

        constexpr uint32_t CONSTRUCT_COUNT = static_cast<uint32_t>(construct_t::count);
        constexpr uint32_t TRAP_KINDS = static_cast<uint32_t>(ir::trap_t::negative_count) + 1;
        // The IR's operations, `trap` its table's last row.
        constexpr uint32_t OPCODE_SLOTS = static_cast<uint32_t>(ir::opcode_t::trap) + 1;

        // The most results `main` has.
        constexpr uint32_t MAIN_RESULTS_MOST = 3;

        // A folded twin (plans/003 10 R15): one expression drawn twice from the same draws, its leaves typed literals,
        // written once as drawn (`literal`), which the checker folds, and once with each leaf passed through
        // `_opaque_T` (`opaque`), which the runs compute. It is judged as a side program of its own
        // (write_twin_program), never inside the program.
        struct twin_t
        {
            ir::type_t type;
            uint32_t literal_first; // bytes into the program's `twin_bytes`
            uint32_t literal_length;
            uint32_t opaque_first;
            uint32_t opaque_length;
        };

        struct program_t
        {
            const allocator_t *allocator;
            core::array_t<char> bytes;     // every file's path and text
            core::array_t<file_t> files;   // main.pyco first
            core::array_t<range_t> ranges; // in the order written, an enclosing one before what it encloses
            core::array_t<char> pressure;  // the pressure functions' names, each followed by a NUL
            uint64_t features;             // the mask it was drawn under
            uint64_t constructs[CONSTRUCT_COUNT];
            uint64_t operations[OPCODE_SLOTS];          // by ir::opcode_t, each production written
            uint64_t types[ir::TYPE_COUNT];             // each value declared, by its type
            uint64_t planted[TRAP_KINDS];               // each trap planted, by its kind
            uint32_t pairs[PLACE_COUNT][USE_COUNT];     // the places family's functions, by the place and the use
            uint32_t cycles[CYCLE_STEP_COUNT][2][2];    // its texts, by the type written, its holder an enum, a constant
            uint64_t float_constants[OPCODE_SLOTS];     // by ir::opcode_t, float productions over constants taken back
            uint32_t most_live;                         // the most values a pressure function keeps live
            ir::type_t main_results[MAIN_RESULTS_MOST]; // `main`'s results, which a host's signature for it names
            uint32_t main_result_count;
            core::array_t<twin_t> twins; // with FEATURE_TWINS
            core::array_t<char> twin_bytes;
            // With FEATURE_GENERICS: each instance's name and its twin's, as the disassembly names them, NUL after each
            // (plans/006-abstraction 03 R10).
            core::array_t<char> generic_pairs;
            // With FEATURE_HOST: the module of its host's, one, which who runs the program offers it; else none.
            core::array_t<drawn_module::table_t> module;
            uint32_t host_pairs[HOST_ROLE_COUNT][HOST_FORM_COUNT]; // the functions `h_N`, by what each calls and how
            bool host_raises;                                      // its last call before `main` returns raises the module's trap
        };

        // Draws a program into `program`, which the caller destroys; false when its allocator refused.
        bool generate(test::random_t *random, const options_t &options, program_t *program);
        void destroy(program_t *program);
        core::string_view_t path(const program_t *program, uint32_t file);
        core::string_view_t text(const program_t *program, uint32_t file);
        // Whether `name` is a pressure function of the program, where E9909 may be met.
        bool is_pressure_function(const program_t *program, core::string_view_t name);
        // The names of the census's constructs, as it prints them.
        core::string_view_t construct_name(construct_t construct);
        // The shapes of the charged work a drawn constant does (006/05 R4), and one's program at its bound, the most
        // its draw gives: its constant `R_3`, and a `main` that does nothing. `other` is a sort by a key, a parse of
        // floats and a step to an array's own method. False when the allocator refused.
        enum class work_shape_t : uint8_t
        {
            search, // a string built, searched and split
            map,    // a map filled, read and an entry removed
            sort,
            text,   // floats written at a precision
            parse,
            step,   // an optional's value written through `?.`
        };
        constexpr uint32_t WORK_SHAPES = static_cast<uint32_t>(work_shape_t::step) + 1;
        bool work_at_its_bound(work_shape_t shape, bool other, core::string_builder_t *out);
        // The function that does every operation of the scalar type `which` (006/05 R1, AQ670), under OPERATION_TYPES,
        // called by a constant and by `main` with the type's edges as its operands, the first the largest where `pair`
        // has bit 0 and the second where it has bit 1; `main` returns whether the two are one value.
        constexpr uint32_t OPERATION_TYPES = 11;
        constexpr uint32_t EDGE_PAIRS = 4;
        // The families whose statements a constant runs, in `constant_families`' bits.
        constexpr uint32_t CONSTANT_FAMILIES = 7;
        const char *constant_family_name(uint32_t which);
        const char *operation_type_name(uint32_t which);
        bool operations_at_the_edges(uint32_t which, uint32_t pair, core::string_builder_t *out);
        // `program` copied into `copy`, which the caller destroys; false when the allocator refused.
        bool copy(const program_t *program, program_t *copy);

        // ---- the twins' side programs (R15) -------------------------------------------------------------------------

        core::string_view_t twin_literal(const program_t *program, uint32_t twin);
        core::string_view_t twin_opaque(const program_t *program, uint32_t twin);

        // Where a folded side program holds its two literal copies, bytes into its text.
        struct twin_spans_t
        {
            uint32_t constant_first; // `X :: <literal>`'s
            uint32_t local_first;    // `folded := <literal>`'s, in `main`
            uint32_t length;         // the literal twin's, the same at both
        };

        // The side program of a twin of `type`, into `side` (one file, main.pyco, after a line `# twins: T`), which the
        // caller destroys, with `_opaque_T` for each type its opaque twin passes through:
        // - folded: `X :: <literal>` and `main` returning X, the literal twin again as a local and the opaque twin, so
        //   the module constant's folding and the body's are each held to what the run computes;
        // - else `main` returning the opaque twin alone, which a twin that errs runs to the trap its error pairs with.
        // False when its allocator refused.
        bool write_twin_program(ir::type_t type, core::string_view_t literal, core::string_view_t opaque, bool folded, program_t *side, twin_spans_t *spans);
        // A side program's text read back, as the corpus holds one (`# twins: T`): its type from the mark, its twins
        // from the lines `X :: ` and `    computed := `. False when the text holds no such program.
        bool twin_of_text(core::string_view_t text, ir::type_t *type, core::string_view_t *literal, core::string_view_t *opaque);

        // ---- generic types that need each other (instances.cpp, 006 and 14) ----------------------------------------

        // Draws a program of generic types and functions whose structs' defaults and lengths, functions, constants and
        // aliases name each other's instances, into `generic`, and its twin, every instance written out as a
        // declaration of its own, into `written_out`: each the text of one file, `main` returning an int. The two end
        // alike, but for what a rule of the specification lets differ. False when the allocator refused.
        bool write_instances(test::random_t *random, const allocator_t *allocator, core::array_t<char> *generic, core::array_t<char> *written_out);
        // A program's text with its declarations in another order, into `out`: a blank line stands between each two of
        // them, as `write_instances` leaves them; from the last to the first, or shuffled. False when the allocator
        // refused.
        bool write_in_order(test::random_t *random, core::string_view_t text, bool reversed, core::array_t<char> *out);

        // ---- reduction (reducer.cpp, R4) ----------------------------------------------------------------------------

        // Whether `candidate` still fails as the program being reduced does: the same check, of the same kind (the
        // caller's to say, from the oracle's report). False also when it compiles no more, or fails otherwise.
        using holds_function_t = bool (*)(void *user_data, const program_t *candidate);

        struct reduced_t
        {
            uint32_t candidates; // tried
            uint32_t kept;       // that still failed, each now in the program
            bool finished;       // no deletion left that keeps the failure, within the bounds
            uint64_t milliseconds; // of processor time, as its bound is
        };

        constexpr uint32_t REDUCE_CANDIDATES_MOST = 10000;
        constexpr uint64_t REDUCE_MILLISECONDS_MOST = 60000;

        // Reduces `program` in place, delta debugging over its ranges, the largest first: a function or a statement
        // deleted, an expression replaced by a literal of its type, each kept while `holds` says the failure holds,
        // until none is left or the bounds are met. False when the allocator refused.
        bool reduce(program_t *program, holds_function_t holds, void *user_data, uint32_t candidates_most, uint64_t milliseconds_most, reduced_t *reduced);
    } // namespace generator
} // namespace pyco_script
