#pragma once
// generator/generator.h - the program generator (plans/003 10 R1): random programs of M3's subset, as source text, for
// the fuzzes' oracle (tests/generator/) and for the spec suite's mutators. A test library, never part of libpyco.a,
// which the dependency check holds, as it holds the interpreter and the evaluator.
//
// A program is one or more files: `main.pyco`, with `main` its entry, and modules `m_<k>.pyco` it imports. It is drawn
// under a swarm mask of features (R1), so each program uses some of them and rare pairs come up often. Every name is
// unique in its program, every binary operation is parenthesized, so no precedence or shadowing rule is met, and the
// operations that may trap are guarded (an operand masked, a divisor kept nonzero, a count kept in range, a float
// converted to an integer by `saturating_convert`), with traps planted on purpose by the mask's chance (R2). Loops are
// bounded by a counter or a range of literals; `break`, `continue` and `return` end the block they are in; calls go
// only to functions drawn before, so recursion is only the planted, bounded kind. A pressure function keeps up to
// `pressure_most` values live across a call, so its program may meet E9909, the one diagnostic the oracle allows, and
// only at that function's name (R12).
//
// Each production of an operation is one row of `productions()`, which a case holds to the IR's table
// (ir::operation_info) and its conversions to 03's (ir::converts), so a new operation the generator lacks fails a case.

#include "test/test.h"

#include <pyco/src/internal.h>
#include <pyco/src/ir/ir.h>

namespace pyco
{
    namespace generator
    {
        // The swarm mask's features (R1): a program draws a mask, and only what it holds is generated.
        constexpr uint32_t FEATURE_NARROW_INTEGERS = 1u << 0; // int8, int16, uint8, uint16
        constexpr uint32_t FEATURE_WIDE_INTEGERS = 1u << 1;   // int64, uint32, uint64
        constexpr uint32_t FEATURE_FLOATS = 1u << 2;          // float32, float64
        constexpr uint32_t FEATURE_BOOLS = 1u << 3;           // bool values, comparisons and logic
        constexpr uint32_t FEATURE_BITS = 1u << 4;            // the bitwise operators, shifts and rotations
        constexpr uint32_t FEATURE_CONVERSIONS = 1u << 5;     // `T(x)` and the deliberate conversions
        constexpr uint32_t FEATURE_BUILT_INS = 1u << 6;       // min, max, clamp, abs, the wrapping and saturating kin
        constexpr uint32_t FEATURE_CONSTANTS = 1u << 7;       // module constants, untyped, adapting to their use
        constexpr uint32_t FEATURE_TERNARY = 1u << 8;         // `if c then a else b`
        constexpr uint32_t FEATURE_BRANCHES = 1u << 9;        // `if`, `else if`, `else`
        constexpr uint32_t FEATURE_LOOPS = 1u << 10;          // `while`, `while { }` and `for`
        constexpr uint32_t FEATURE_JUMPS = 1u << 11;          // `break`, `continue`, labels and early returns
        constexpr uint32_t FEATURE_DEFER = 1u << 12;          // `defer`
        constexpr uint32_t FEATURE_CALLS = 1u << 13;          // functions besides `main`, several results, calls nested in arguments
        constexpr uint32_t FEATURE_MODES = 1u << 14;          // `&` and `&mutable` parameters
        constexpr uint32_t FEATURE_MODULES = 1u << 15;        // modules imported by the root
        constexpr uint32_t FEATURE_RECURSION = 1u << 16;      // a recursive function, bounded by its argument
        constexpr uint32_t FEATURE_PRESSURE = 1u << 17;       // a function keeping many values live across a call
        constexpr uint32_t FEATURE_TRAPS = 1u << 18;          // traps planted where a guard would be
        constexpr uint32_t FEATURE_ALL = (1u << 19) - 1;

        struct options_t
        {
            uint32_t features;                  // the mask; 0 draws one, each feature with even chance
            uint32_t byte_budget;               // the whole program's text, after which only leaves are drawn
            uint32_t expression_depth;          // the deepest an expression nests
            uint32_t statement_depth;           // the deepest a block nests
            uint32_t function_most;             // functions besides `main`, across every file
            uint32_t module_most;               // modules besides the root
            uint32_t pressure_most;             // the most values a pressure function keeps live, past the frame's 255 (D19)
            uint32_t pressure_past_per_hundred; // its chance of more than its frame holds, so E9909 is met (AQ25)
            uint32_t trap_per_thousand;         // a planted trap's chance at each guard, with FEATURE_TRAPS
        };

        // A pressure function keeps more values live than its frame holds 5 times in 100, so in about 2.5% of
        // programs, the feature being drawn half the time; 70 times in 100 it keeps 129 to 254, past r127 (AQ25), and
        // else 1 to 128.
        constexpr options_t DEFAULT_OPTIONS = {.features = 0, .byte_budget = 6000, .expression_depth = 4, .statement_depth = 3, .function_most = 6, .module_most = 2, .pressure_most = 300, .pressure_past_per_hundred = 5, .trap_per_thousand = 5};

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
            count,
        };

        constexpr uint32_t CONSTRUCT_COUNT = static_cast<uint32_t>(construct_t::count);
        constexpr uint32_t TRAP_KINDS = static_cast<uint32_t>(ir::trap_t::out_of_memory) + 1;
        // The IR's operations, `trap` its table's last row.
        constexpr uint32_t OPCODE_SLOTS = static_cast<uint32_t>(ir::opcode_t::trap) + 1;

        struct program_t
        {
            const allocator_t *allocator;
            core::array_t<char> bytes;     // every file's path and text
            core::array_t<file_t> files;   // main.pyco first
            core::array_t<range_t> ranges; // in the order written, an enclosing one before what it encloses
            core::array_t<char> pressure;  // the pressure functions' names, each followed by a NUL
            uint32_t features;             // the mask it was drawn under
            uint64_t constructs[CONSTRUCT_COUNT];
            uint64_t operations[OPCODE_SLOTS]; // by ir::opcode_t, each production written
            uint64_t types[ir::TYPE_COUNT];    // each value declared, by its type
            uint64_t planted[TRAP_KINDS];      // each trap planted, by its kind
            uint32_t most_live;                // the most values a pressure function keeps live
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
        // `program` copied into `copy`, which the caller destroys; false when the allocator refused.
        bool copy(const program_t *program, program_t *copy);

        // ---- reduction (reducer.cpp, R4) ----------------------------------------------------------------------------

        // Whether `candidate` still fails as the program being reduced does: the same check, of the same kind (the
        // caller's to say, from the oracle's report). False also when it compiles no more, or fails otherwise.
        using holds_function_t = bool (*)(void *user_data, const program_t *candidate);

        struct reduced_t
        {
            uint32_t candidates; // tried
            uint32_t kept;       // that still failed, each now in the program
            bool finished;       // no deletion left that keeps the failure, within the bounds
            uint64_t milliseconds;
        };

        constexpr uint32_t REDUCE_CANDIDATES_MOST = 10000;
        constexpr uint64_t REDUCE_MILLISECONDS_MOST = 60000;

        // Reduces `program` in place, delta debugging over its ranges, the largest first: a function or a statement
        // deleted, an expression replaced by a literal of its type, each kept while `holds` says the failure holds,
        // until none is left or the bounds are met. False when the allocator refused.
        bool reduce(program_t *program, holds_function_t holds, void *user_data, uint32_t candidates_most, uint64_t milliseconds_most, reduced_t *reduced);
    } // namespace generator
} // namespace pyco
