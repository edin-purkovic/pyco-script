// generator/generator.cpp - the program generator (generator.h, plans/003 10 R1, R2): source text drawn from M3's
// subset under a swarm mask, its productions read from one table, each guarded unless a trap is planted, with the
// ranges the reducer needs and the census the fuzz prints.

#include "generator.h"

#include <pyco-script/src/core/numbers.h>

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace generator
    {
        using ir::opcode_t;
        using ir::operand_types_t;
        using ir::trap_t;
        using ir::type_t;

        // ---- the productions ----------------------------------------------------------------------------------------

        static const production_t _PRODUCTIONS[] = {
            {opcode_t::add, operand_types_t::integers, shape_t::infix, guard_t::small_operands, "+", trap_t::integer_overflow},
            {opcode_t::subtract, operand_types_t::integers, shape_t::infix, guard_t::unsigned_minuend, "-", trap_t::integer_overflow},
            {opcode_t::multiply, operand_types_t::integers, shape_t::infix, guard_t::small_operands, "*", trap_t::integer_overflow},
            {opcode_t::divide, operand_types_t::integers, shape_t::infix, guard_t::divisor, "/", trap_t::division_by_zero},
            {opcode_t::remainder, operand_types_t::integers, shape_t::infix, guard_t::divisor, "%", trap_t::division_by_zero},
            {opcode_t::negate, operand_types_t::signed_integers, shape_t::prefix, guard_t::magnitude, "-", trap_t::integer_overflow},
            {opcode_t::absolute, operand_types_t::signed_integers, shape_t::call_one, guard_t::magnitude, "abs", trap_t::integer_overflow},
            {opcode_t::shift_left, operand_types_t::integers, shape_t::shift, guard_t::count, "<<", trap_t::shift_out_of_range},
            {opcode_t::shift_right, operand_types_t::integers, shape_t::shift, guard_t::count, ">>", trap_t::shift_out_of_range},
            {opcode_t::convert_checked, operand_types_t::numeric, shape_t::conversion, guard_t::conversion, "", trap_t::conversion_out_of_range},
            {opcode_t::float_add, operand_types_t::floats, shape_t::infix, guard_t::none, "+", trap_t::none},
            {opcode_t::float_subtract, operand_types_t::floats, shape_t::infix, guard_t::none, "-", trap_t::none},
            {opcode_t::float_multiply, operand_types_t::floats, shape_t::infix, guard_t::none, "*", trap_t::none},
            {opcode_t::float_divide, operand_types_t::floats, shape_t::infix, guard_t::divisor, "/", trap_t::none},
            {opcode_t::float_remainder, operand_types_t::floats, shape_t::infix, guard_t::divisor, "%", trap_t::none},
            {opcode_t::float_negate, operand_types_t::floats, shape_t::prefix, guard_t::none, "-", trap_t::none},
            {opcode_t::float_absolute, operand_types_t::floats, shape_t::call_one, guard_t::none, "abs", trap_t::none},
            {opcode_t::bit_and, operand_types_t::integers, shape_t::infix, guard_t::none, "&", trap_t::none},
            {opcode_t::bit_or, operand_types_t::integers, shape_t::infix, guard_t::none, "|", trap_t::none},
            {opcode_t::bit_xor, operand_types_t::integers, shape_t::infix, guard_t::none, "^", trap_t::none},
            {opcode_t::bit_not, operand_types_t::integers, shape_t::prefix, guard_t::none, "~", trap_t::none},
            {opcode_t::logic_not, operand_types_t::bools, shape_t::prefix, guard_t::none, "!", trap_t::none},
            {opcode_t::equal, operand_types_t::scalars, shape_t::comparison, guard_t::none, "==", trap_t::none},
            {opcode_t::not_equal, operand_types_t::scalars, shape_t::comparison, guard_t::none, "!=", trap_t::none},
            {opcode_t::less, operand_types_t::numeric, shape_t::comparison, guard_t::none, "<", trap_t::none},
            {opcode_t::less_equal, operand_types_t::numeric, shape_t::comparison, guard_t::none, "<=", trap_t::none},
            {opcode_t::greater, operand_types_t::numeric, shape_t::comparison, guard_t::none, ">", trap_t::none},
            {opcode_t::greater_equal, operand_types_t::numeric, shape_t::comparison, guard_t::none, ">=", trap_t::none},
            {opcode_t::minimum, operand_types_t::numeric, shape_t::call_two, guard_t::none, "min", trap_t::none},
            {opcode_t::maximum, operand_types_t::numeric, shape_t::call_two, guard_t::none, "max", trap_t::none},
            {opcode_t::clamp, operand_types_t::numeric, shape_t::call_three, guard_t::none, "clamp", trap_t::none},
            {opcode_t::wrapping_add, operand_types_t::integers, shape_t::call_two, guard_t::none, "wrapping_add", trap_t::none},
            {opcode_t::wrapping_subtract, operand_types_t::integers, shape_t::call_two, guard_t::none, "wrapping_sub", trap_t::none},
            {opcode_t::wrapping_multiply, operand_types_t::integers, shape_t::call_two, guard_t::none, "wrapping_mul", trap_t::none},
            {opcode_t::wrapping_negate, operand_types_t::integers, shape_t::call_one, guard_t::none, "wrapping_neg", trap_t::none},
            {opcode_t::saturating_add, operand_types_t::integers, shape_t::call_two, guard_t::none, "saturating_add", trap_t::none},
            {opcode_t::saturating_subtract, operand_types_t::integers, shape_t::call_two, guard_t::none, "saturating_sub", trap_t::none},
            {opcode_t::saturating_multiply, operand_types_t::integers, shape_t::call_two, guard_t::none, "saturating_mul", trap_t::none},
            {opcode_t::saturating_negate, operand_types_t::integers, shape_t::call_one, guard_t::none, "saturating_neg", trap_t::none},
            {opcode_t::rotate_left, operand_types_t::integers, shape_t::rotation, guard_t::none, "rotate_left", trap_t::none},
            {opcode_t::rotate_right, operand_types_t::integers, shape_t::rotation, guard_t::none, "rotate_right", trap_t::none},
            {opcode_t::convert, operand_types_t::scalars, shape_t::conversion, guard_t::none, "", trap_t::none},
            {opcode_t::saturating_convert, operand_types_t::numeric, shape_t::deliberate, guard_t::none, "saturating_convert", trap_t::none},
            {opcode_t::wrapping_convert, operand_types_t::integers, shape_t::deliberate, guard_t::none, "wrapping_convert", trap_t::none},
            {opcode_t::bit_cast, operand_types_t::numeric, shape_t::deliberate, guard_t::none, "bit_cast", trap_t::none},
            // 21's `math` (005/09 Q15), in the root alone, which imports it: each function on its scalars, an integer
            // division's divisor kept from zero as `/`'s is (1..7, so never -1), or zero where traps are planted.
            {opcode_t::math_floor, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.floor", trap_t::none},
            {opcode_t::math_ceil, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.ceil", trap_t::none},
            {opcode_t::math_trunc, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.trunc", trap_t::none},
            {opcode_t::math_round, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.round", trap_t::none},
            {opcode_t::math_sqrt, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.sqrt", trap_t::none},
            {opcode_t::math_fract, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.fract", trap_t::none},
            {opcode_t::math_sign, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.sign", trap_t::none},
            {opcode_t::math_radians, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.radians", trap_t::none},
            {opcode_t::math_degrees, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.degrees", trap_t::none},
            {opcode_t::math_mod, operand_types_t::floats, shape_t::call_two, guard_t::none, "math.mod", trap_t::none},
            {opcode_t::math_step, operand_types_t::floats, shape_t::call_two, guard_t::none, "math.step", trap_t::none},
            {opcode_t::math_mix, operand_types_t::floats, shape_t::call_three, guard_t::none, "math.mix", trap_t::none},
            {opcode_t::math_smoothstep, operand_types_t::floats, shape_t::call_three, guard_t::none, "math.smoothstep", trap_t::none},
            {opcode_t::math_sin, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.sin", trap_t::none},
            {opcode_t::math_cos, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.cos", trap_t::none},
            {opcode_t::math_tan, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.tan", trap_t::none},
            {opcode_t::math_asin, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.asin", trap_t::none},
            {opcode_t::math_acos, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.acos", trap_t::none},
            {opcode_t::math_atan, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.atan", trap_t::none},
            {opcode_t::math_exp, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.exp", trap_t::none},
            {opcode_t::math_exp2, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.exp2", trap_t::none},
            {opcode_t::math_log, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.log", trap_t::none},
            {opcode_t::math_log2, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.log2", trap_t::none},
            {opcode_t::math_log10, operand_types_t::floats, shape_t::call_one, guard_t::none, "math.log10", trap_t::none},
            {opcode_t::math_atan2, operand_types_t::floats, shape_t::call_two, guard_t::none, "math.atan2", trap_t::none},
            {opcode_t::math_pow, operand_types_t::floats, shape_t::call_two, guard_t::none, "math.pow", trap_t::none},
            {opcode_t::div_floor, operand_types_t::integers, shape_t::call_two, guard_t::divisor, "math.div_floor", trap_t::division_by_zero},
            {opcode_t::mod_floor, operand_types_t::integers, shape_t::call_two, guard_t::divisor, "math.mod_floor", trap_t::division_by_zero},
            {opcode_t::div_euclid, operand_types_t::integers, shape_t::call_two, guard_t::divisor, "math.div_euclid", trap_t::division_by_zero},
            {opcode_t::mod_euclid, operand_types_t::integers, shape_t::call_two, guard_t::divisor, "math.mod_euclid", trap_t::division_by_zero},
        };

        core::view_t<const production_t> productions()
        {
            return {_PRODUCTIONS, PYCO_SCRIPT_COUNT_OF(_PRODUCTIONS)};
        }

        ir::opcode_t conversion_of(type_t from, type_t to)
        {
            if (ir::same(from, to) || ir::same(to, ir::TYPE_BOOL))
            {
                return opcode_t::step;
            }
            if (ir::same(from, ir::TYPE_BOOL) || ir::is_float(to))
            {
                return opcode_t::convert; // a bool is 0 or 1; an integer or a float rounds to the nearest float
            }
            if (ir::is_float(from))
            {
                return opcode_t::convert_checked; // truncated, and out of range for NaN, an infinity or a large value
            }
            // An integer to an integer: every value fits a type of its signedness at least as wide, and an unsigned
            // one fits a signed type wider than it.
            bool same_signedness = ir::is_signed(from) == ir::is_signed(to) && ir::bit_width(to) >= ir::bit_width(from);
            bool widened = !ir::is_signed(from) && ir::is_signed(to) && ir::bit_width(to) > ir::bit_width(from);
            bool holds = same_signedness || widened;
            return holds ? opcode_t::convert : opcode_t::convert_checked;
        }

        bool deliberate_of(opcode_t opcode, type_t from, type_t to)
        {
            if (ir::same(from, ir::TYPE_BOOL) || ir::same(to, ir::TYPE_BOOL) || ir::same(from, to))
            {
                return false;
            }
            switch (opcode)
            {
            case opcode_t::saturating_convert:
                return ir::is_integer(to) || (ir::same(from, ir::TYPE_FLOAT64) && ir::same(to, ir::TYPE_FLOAT32));
            case opcode_t::wrapping_convert:
                return ir::is_integer(from) && ir::is_integer(to);
            case opcode_t::bit_cast:
                return ir::bit_width(from) == ir::bit_width(to);
            default:
                return false;
            }
        }

        static const char *const _CONSTRUCT_NAMES[] = {"functions", "by-value parameters", "& parameters", "&mutable parameters", "several results", "calls", "nested calls", "module calls", "recursions", "ifs", "elses", "whiles", "endless loops", "fors", "labels", "breaks", "continues", "early returns",
                                                       "defers", "constants", "ternaries", "asserts", "compound assignments", "multiple assignments", "discards", "modules", "pressure functions",
                                                       "structs", "struct values", "struct results", "field reads", "field writes", "copies changed", "struct comparisons", "field references", "NaN fields",
                                                       "methods", "mutable methods", "method calls", "mutable method calls", "distinct types", "aliases", "alias uses", "distinct conversions",
                                                       "distinct operations", "enums", "enum conversions", "enum comparisons", "enum method calls", "enum mutable method calls", "match expressions",
                                                       "match statements", "match ranges", "matches by whole ranges", "alternatives", "is tests", "enums with payloads", "case values", "bindings",
                                                       "optional values", "nested optionals", "fallbacks", "optional steps", "mutable optional steps", "musts", "optional comparisons",
                                                       "if bindings", "guards", "optional locals", "try functions", "try calls", "result functions", "result values",
                                                       "result bindings", "string locals", "string joins", "string appends", "string slices", "string reads",
                                                       "string comparisons", "string loops", "string matches", "string interpolations", "string methods",
                                                       "counted constants", "array locals", "array literals", "array pushes", "array stores",
                                                       "array reads", "array pops", "array slices", "array loops", "array comparisons", "splits",
                                                       "holder locals", "holder literals", "field array methods", "field array stores",
                                                       "arrays into optionals", "typed slice bounds", "range steps", "wide structs", "wide enums", "wide optionals", "wide arrays",
                                                       "fixed locals", "fixed comparisons", "fixed fields", "fixed fills", "fixed slices", "fixed empties", "array methods", "array searches", "fixed methods",
                                                       "array reference loops", "element arguments", "trees built", "trees walked", "map locals", "map literals", "map inserts", "map removals",
                                                       "map reads", "map loops", "map reference loops", "map bindings", "map writes through this",
                                                       "bound indexes", "span calls", "span writes", "lent passed over", "hidden passed over",
                                                       "vector calls", "integer vector calls", "vectors of two", "vectors of three", "vectors of four",
                                                       "quaternion calls", "matrices of three", "matrices of four", "strings calls", "strings parses",
                                                       "vector operations", "vectors held", "nested maps", "maps keyed", "maps listed", "map value references",
                                                       "float conversions", "fixed references", "fixed scalar fills", "scalar inserts", "struct constants",
                                                       "enum constants", "method chains", "this calls", "float branches", "integer narrowings",
                                                       "calls through values", "inline captures", "sort keys", "built-in values",
                                                       "counted captures", "struct captures", "nested inline functions", "write-backs through values",
                                                       "string sort keys", "fixed sort keys", "structs from values", "interface conversions", "member calls", "mutable member calls",
                                                       "member calls through ?.", "held scalars", "interface captures", "two held types of one lowered type",
                                                       "generics over ordered", "generics over numeric", "generics over integer", "generics over comparable",
                                                       "generics over hashable", "generics over defaulted", "generics over printable", "generics over an interface",
                                                       "generic structs", "functions as instances", "shifts by constants", "constants that wait beside a value", "constants that wait converted", "constants before a vector", "literals beside a fixed array", "constants run", "constants compared by fields", "scalars in constants", "vectors in constants",
                                                       "strings in constants", "enums in constants", "optionals in constants", "structs in constants", "fixed arrays in constants", "arrays in constants",
                                                       "maps in constants", "results in constants", "generic instances in constants", "empty cases last in constants", "constants searching text", "constants filling maps", "constants sorting", "constants writing floats", "constants parsing", "constants stepping through optionals", "tables of rows in constants", "tables of wide rows in constants", "tables of several filled rows in constants", "tables of one row repeated in constants",
                                                       "declarations reversed", "declarations shuffled",
                                                       "uses of a place", "uses of a place run as constants", "texts of a type that holds itself", "operations of a type in constants", "families in constants", "calls of a host's function", "calls of one among others", "a host's property", "events emitted"};
        static_assert(PYCO_SCRIPT_COUNT_OF(_CONSTRUCT_NAMES) == CONSTRUCT_COUNT, "a name for each construct");

        core::string_view_t construct_name(construct_t construct)
        {
            return core::text(_CONSTRUCT_NAMES[static_cast<uint32_t>(construct)]);
        }

        // ---- the generator's state ----------------------------------------------------------------------------------

        constexpr uint32_t _PARAMETERS_MOST = 4;
        constexpr uint32_t _USES_MOST = 6; // the places family's functions in a program
        constexpr uint32_t _HOST_PAIRS_MOST = 6; // the host family's
        constexpr uint32_t _HOST_FUNCTIONS_MOST = 5; // drawn for its module, besides the three each has
        constexpr uint32_t _RESULTS_MOST = 3;
        static_assert(_RESULTS_MOST <= MAIN_RESULTS_MOST, "main's results fit the program's record of them");

        enum class _mode_t : uint8_t
        {
            value = 0,
            reference,
            mutable_reference,
        };

        // A value in scope: a local, a parameter or a loop's variable.
        struct _variable_t
        {
            uint32_t number;
            type_t type;
            bool assignable; // a local or a `&mutable` parameter, and not a loop's counter or variable
        };

        // A function the program has: drawn, then written.
        struct _function_t
        {
            uint32_t number;
            uint32_t module; // 0 the root, k the module m_k
            bool exported;
            bool recursive; // its first parameter is the depth, an int
            bool method;    // a method of its first parameter's struct, its receiver, with FEATURE_METHODS (02 R9)
            // Written as a generic, `f_n[Z](_z Z, ...)`, each call giving `_z` one constant, so its whole body is
            // checked and built as an instance is (AQ682), with FEATURE_GENERICS.
            bool instance;
            // One of the host's module, `game.f_<host_index>`, over scalars (FEATURE_HOST); and whether a function
            // calls one, itself or by another, so no constant runs it.
            bool hosted;
            bool calls_host;
            uint32_t host_index;
            uint32_t parameter_count;
            type_t parameters[_PARAMETERS_MOST];
            _mode_t modes[_PARAMETERS_MOST];
            uint32_t result_count;
            type_t results[_RESULTS_MOST];
        };

        // The program's scalar types in the order of the host's table's kinds (drawn_module::kind_t).
        constexpr type_t _KIND_TYPES[] = {ir::TYPE_BOOL, ir::TYPE_INT8, ir::TYPE_INT16, ir::TYPE_INT32, ir::TYPE_INT64, ir::TYPE_UINT8, ir::TYPE_UINT16, ir::TYPE_UINT32, ir::TYPE_UINT64, ir::TYPE_FLOAT32, ir::TYPE_FLOAT64};

        // How an expression is written: in the program, or as one of a folded twin's two copies (R15).
        enum class _twin_mode_t : uint8_t
        {
            none = 0,
            literal, // its leaves as drawn, which the checker folds
            opaque,  // each leaf through `_opaque_T`, which the runs compute
        };

        // The root's structs (plans/005-data 01 R13): at most three, each of at most four fields, a field a scalar
        // or an earlier struct, so a struct nests at most three deep and a field path is at most three fields.
        constexpr uint32_t _STRUCTURES_MOST = 3;
        constexpr uint32_t _FIELDS_MOST = 4;
        constexpr uint32_t _PATH_MOST = _STRUCTURES_MOST;

        // A struct the root declares; its type is ir::TYPE_COUNT past the scalars plus its index among them.
        struct _structure_t
        {
            uint32_t number;
            uint32_t field_count;
            type_t fields[_FIELDS_MOST];
            uint32_t field_numbers[_FIELDS_MOST];
        };

        // A field path from a struct variable: each field's index into the struct the path has reached, and the type
        // it ends at.
        struct _path_t
        {
            uint32_t root;
            type_t root_type;
            uint32_t count;
            uint32_t fields[_PATH_MOST];
            type_t type;
        };

        // A distinct type or an alias of the root, with FEATURE_DISTINCT: its name's number and the type it is over.
        struct _defined_t
        {
            uint32_t number;
            type_t base;
        };

        // An enum of the root, with FEATURE_ENUMS (005/03 R11): its name's number, its underlying integer type, and its
        // cases, each with its name's number and its value, a position or one above every position. One with payloads
        // has none of those but its cases' fields, each a scalar, and its `weight`'s type, `int`, as its underlying.
        constexpr uint32_t _CASES_MOST = 6;
        constexpr uint32_t _PAYLOAD_FIELDS_MOST = 3;

        struct _enumeration_t
        {
            uint32_t number;
            type_t underlying;
            uint32_t case_count;
            uint32_t cases[_CASES_MOST];
            uint64_t values[_CASES_MOST];
            bool payloads;
            uint32_t field_counts[_CASES_MOST];
            type_t fields[_CASES_MOST][_PAYLOAD_FIELDS_MOST];
        };

        // A module constant: untyped, an integer from 0 to 100 or a float, adapting to the operand beside it.
        struct _constant_t
        {
            uint32_t number;
            uint32_t module;
            bool is_float;
        };

        // The wide family's names (005/06 R36, `_write_wide`): its part, value and whole structs, the enum with a case
        // past the inline bytes, its plain holder and the function giving that holder's default from a frame of its
        // own, the struct of optionals, the struct holding an array, and the `::` array.
        enum _wide_name_t : uint32_t
        {
            _WIDE_PART,
            _WIDE_VALUE,
            _WIDE_WHOLE,
            _WIDE_ENUM,
            _WIDE_HOLDER,
            _WIDE_FRESH,
            _WIDE_OPTIONALS,
            _WIDE_KEEPER,
            _WIDE_ARRAY,
            _WIDE_NAMES,
        };

        // The fixed family's names (005/06-2b): its element, its holder, its length constant, its filled holder, its
        // zero holder, its listing function, an alias of three elements and a distinct type over that alias.
        enum _fixed_name_t : uint32_t
        {
            _FIXED_ELEMENT,
            _FIXED_HOLDER,
            _FIXED_LENGTH,
            _FIXED_FILLED,
            _FIXED_ZERO,
            _FIXED_LISTED,
            _FIXED_ROW,
            _FIXED_DISTINCT,
            _FIXED_EMPTY,
            _FIXED_HOLLOW,
            _FIXED_NAMES,
        };

        struct _state_t
        {
            test::random_t *random;
            options_t options;
            program_t *program;
            core::string_builder_t out; // the file being written
            uint32_t module;            // the file's module: 0 the root
            uint32_t file;              // its index among the program's files, once it is added
            uint32_t indent;
            uint32_t written; // the finished files' bytes
            core::array_t<_variable_t> scope;
            core::array_t<_function_t> functions;
            core::array_t<_constant_t> constants;
            core::array_t<_structure_t> structures; // the root's, with FEATURE_STRUCTS
            core::array_t<_defined_t> distincts;    // the root's distinct types, with FEATURE_DISTINCT
            core::array_t<_defined_t> aliases;      // the root's aliases, with FEATURE_DISTINCT
            core::array_t<_enumeration_t> enumerations; // the root's enums, with FEATURE_ENUMS
            core::array_t<uint32_t> labels;         // each enclosing loop's label, 0 for none
            uint32_t next_name;
            uint32_t loop_depth;
            bool in_defer;
            uint32_t current; // the function being written, an index into `functions`, or UINT32_MAX for `main`
            // The variables the calls being written lend: each `&mutable` argument's root and each element argument's
            // array, which no mutation in another argument may touch (E0511), so `_pick_variable` passes them over when
            // it picks for a mutation. A call adds its own while its arguments are written, a nested call's to its
            // caller's, and restores the count after.
            uint32_t lent[256];
            uint32_t lent_count;
            // The variables references hold, hidden from the draws (`_hide`): each one's scope index and the type and
            // assignability it had, so a draw that would have taken one counts its passing over (AQ270).
            uint32_t hidden_index[16];
            type_t hidden_type[16];
            bool hidden_assignable[16];
            uint32_t hidden_count;
            type_t main_results[_RESULTS_MOST];
            uint32_t main_result_count;
            uint32_t pressure_number; // the pressure function's, 0 for none
            uint32_t receiver;        // the variable that is `this` in the method being written, or UINT32_MAX
            _twin_mode_t twin;        // R15's twin being written, `none` for the program
            uint32_t conditional;     // a twin's: the branches and second operands of logic enclosing what is written
            bool twin_planted;        // a twin's: its one planted trap is written
            uint32_t try_number;      // the root's function returning `?T` by `try`, with FEATURE_OPTIONALS, or 0
            uint32_t counted_number;  // the root's function over constants holding an empty `?string` (AQ152), or 0
            type_t try_type;          // its `T`, an integer type, and its two parameters'
            uint32_t result_number;   // the root's function returning `T or E`, with FEATURE_RESULTS, or 0
            uint32_t pair_number;     // its function returning `(T, T) or E` by `try` on it
            uint32_t uses[_USES_MOST]; // the root's places family, `u_N` each, with FEATURE_PLACES
            uint32_t uses_count;
            uint32_t host_pairs[_HOST_PAIRS_MOST]; // the root's host family, `h_N` each, with FEATURE_HOST
            uint32_t host_pair_count;              // the last of them raises where the program's `host_raises`
            mixed_t mixed;                         // and what its module has for the rest of the program
            bool mixes;                            // from the root's functions on; not in what a constant runs
            uint32_t fault_number;    // their error enum, `low` and `high(T)`
            type_t result_type;       // their `T`, an integer type, and their parameters'
            type_t payload_structure; // the last root struct an enum's payload holds, or TYPE_NONE (AQ112)
            uint32_t holder_number;   // the root's holder, with FEATURE_ARRAYS, or 0
            uint32_t holder_fields[3]; // its fields' numbers: its `[]int`, its `[][]int`, and its `?[]int` or 0
            uint32_t wide[_WIDE_NAMES]; // the root's wide family (005/06 R36), with FEATURE_STRUCTS, each name's number or 0
            uint32_t fixed[_FIXED_NAMES]; // the root's fixed family (005/06-2b), with FEATURE_ARRAYS and FEATURE_STRUCTS
            uint32_t tree_number;       // the root's tree, `t_N :: struct { v int, kids []t_N }` (06 R25), with
                                        // FEATURE_ARRAYS and FEATURE_STRUCTS, or 0
            uint32_t span_number;       // the root's span family, `p_N` and its kin (005/07 R23), with FEATURE_ARRAYS, or 0
            uint32_t vector_number;     // the root's vector family, `g_N` and its kin (005/08 Q14), with FEATURE_VECTORS, or 0
            uint32_t vector_length;     // its float vectors' length, 2 to 4
            uint32_t cell_length;       // its integer vectors' length, 2 to 4
            uint32_t matrix_size;       // its matrices' size: 4 where vector_length is, else 3, with no draw (08-2)
            uint32_t counter_number;    // the root's counter, `k_N :: struct { m [int: int] }` and its mutable methods
                                        // (AQ260), with FEATURE_MAPS and FEATURE_STRUCTS, or 0
            uint32_t reach_number;      // the root's reach family, `r_N` and its parts (005/11 R2), or 0
            uint32_t reach_parts;       // its parts written, by _REACH_* bit
            uint32_t reach_generic;     // with _REACH_GENERICS, the kind of generic its part drew (_GENERIC_KINDS)
            uint64_t unbudgeted;        // the wide family's bytes, its declarations' and its statements', outside the budget
            bool kept;                // false once an allocator refused
        };

        static bool _has(const _state_t *state, uint64_t feature)
        {
            return (state->program->features & feature) != 0;
        }

        static uint32_t _below(_state_t *state, uint32_t bound)
        {
            return test::below(state->random, bound);
        }

        static bool _chance(_state_t *state, uint32_t per_thousand)
        {
            return _below(state, 1000) < per_thousand;
        }

        // A twin is bounded by its depth, and its two copies' lengths differ, so their draws must not hang on either.
        static bool _spent(const _state_t *state)
        {
            return state->twin == _twin_mode_t::none && state->written + state->out.bytes.count - state->unbudgeted >= state->options.byte_budget;
        }

        static void _write(_state_t *state, const char *text)
        {
            state->kept = state->kept && core::append(&state->out, core::text(text));
        }

        static void _write_unsigned(_state_t *state, uint64_t value)
        {
            state->kept = state->kept && core::append_unsigned(&state->out, value);
        }

        static void _write_name(_state_t *state, const char *prefix, uint32_t number)
        {
            // A method's receiver is a variable like any other, written `this` (02 R9).
            if (prefix[0] == 'v' && prefix[1] == '_' && prefix[2] == 0 && number == state->receiver)
            {
                _write(state, "this");
                return;
            }
            _write(state, prefix);
            _write_unsigned(state, number);
        }

        static void _write_indent(_state_t *state)
        {
            state->kept = state->kept && core::append_repeated(&state->out, ' ', 4 * state->indent);
        }

        static uint32_t _here(const _state_t *state)
        {
            return state->out.bytes.count;
        }

        // A twin's text is not the program's, so it has no ranges, and the census counts the program alone.
        static void _record(_state_t *state, uint32_t first, range_kind_t kind, type_t type)
        {
            if (state->twin != _twin_mode_t::none)
            {
                return;
            }
            range_t range = {.file = state->file, .first = first, .end = _here(state), .kind = kind, .type = type};
            state->kept = state->kept && core::push(&state->program->ranges, range);
        }

        static void _count(_state_t *state, construct_t construct)
        {
            if (state->twin != _twin_mode_t::none)
            {
                return;
            }
            state->program->constructs[static_cast<uint32_t>(construct)]++;
        }

        static uint32_t _name(_state_t *state)
        {
            return ++state->next_name;
        }

        // ---- types and literals -------------------------------------------------------------------------------------

        static const char *_type_name(_state_t *state, type_t type)
        {
            switch (type._value)
            {
            case 1:
                return "bool";
            case 2:
                return "int8";
            case 3:
                return "int16";
            case 4:
                return _below(state, 2) == 0 ? "int" : "int32";
            case 5:
                return "int64";
            case 6:
                return "uint8";
            case 7:
                return "uint16";
            case 8:
                return "uint32";
            case 9:
                return "uint64";
            case 10:
                return _below(state, 2) == 0 ? "float" : "float32";
            case 11:
                return "float64";
            default:
                return "none";
            }
        }

        // A type the mask allows; a bool only when asked for and allowed.
        static type_t _type(_state_t *state, bool bools)
        {
            type_t choices[ir::TYPE_COUNT] = {};
            uint32_t count = 0;
            choices[count++] = ir::TYPE_INT32;
            if (_has(state, FEATURE_NARROW_INTEGERS))
            {
                choices[count++] = ir::TYPE_INT8;
                choices[count++] = ir::TYPE_INT16;
                choices[count++] = ir::TYPE_UINT8;
                choices[count++] = ir::TYPE_UINT16;
            }
            if (_has(state, FEATURE_WIDE_INTEGERS))
            {
                choices[count++] = ir::TYPE_INT64;
                choices[count++] = ir::TYPE_UINT32;
                choices[count++] = ir::TYPE_UINT64;
            }
            if (_has(state, FEATURE_FLOATS))
            {
                choices[count++] = ir::TYPE_FLOAT32;
                choices[count++] = ir::TYPE_FLOAT64;
            }
            if (bools && _has(state, FEATURE_BOOLS))
            {
                choices[count++] = ir::TYPE_BOOL;
            }
            return choices[_below(state, count)];
        }

        // A string local's type (005/05): past every struct's, which no draw of a value's type gives, so strings live
        // in their own productions alone.
        constexpr type_t _STRING = {ir::TYPE_COUNT + 255};
        // An array local's type (005/06-1), past the string's likewise: `[]int`, `[]string`, `[][]int`, or `[]s_N`, the
        // last _ARRAY_STRUCTS plus the struct's index.
        constexpr type_t _ARRAY_INT = {ir::TYPE_COUNT + 256};
        constexpr type_t _ARRAY_STRING = {ir::TYPE_COUNT + 257};
        constexpr type_t _ARRAY_GRID = {ir::TYPE_COUNT + 258};
        constexpr uint32_t _ARRAY_STRUCTS = ir::TYPE_COUNT + 512;
        // The holder (005/06-1b, AQ166 to AQ168): `h_N :: struct { a_I []int, a_G [][]int, a_M ?[]int }`, its last
        // field with FEATURE_OPTIONALS, written with FEATURE_ARRAYS and kept out of the structs the other productions
        // walk, so only its own productions write it; and `[]h_N`, an array of it, which the array productions write as
        // any.
        constexpr type_t _HOLDER = {ir::TYPE_COUNT + 254};
        constexpr type_t _ARRAY_HOLDERS = {ir::TYPE_COUNT + 259};

        static bool _is_structure(type_t type)
        {
            return type._value >= ir::TYPE_COUNT && type._value < _HOLDER._value;
        }

        // A map local's type (005/07-1), past the arrays' fixed ones and below the arrays of structs: `[int: int]`,
        // `[string: int]` where strings are, and `[int: []int]`.
        constexpr type_t _MAP_INT = {ir::TYPE_COUNT + 260};
        constexpr type_t _MAP_STRING = {ir::TYPE_COUNT + 261};
        constexpr type_t _MAP_LISTS = {ir::TYPE_COUNT + 262};

        static bool _is_map(type_t type)
        {
            return type._value >= _MAP_INT._value && type._value <= _MAP_LISTS._value;
        }

        static bool _is_array(type_t type)
        {
            return type._value >= _ARRAY_INT._value && !_is_map(type);
        }

        // An array type's element: `int`, a string, `[]int`, the holder, or the struct.
        static type_t _element_of(type_t array)
        {
            return ir::same(array, _ARRAY_INT) ? ir::TYPE_INT32 : ir::same(array, _ARRAY_STRING) ? _STRING : ir::same(array, _ARRAY_GRID) ? _ARRAY_INT : ir::same(array, _ARRAY_HOLDERS) ? _HOLDER : type_t{ir::TYPE_COUNT + (array._value - _ARRAY_STRUCTS)};
        }

        static const _structure_t &_structure_of(const _state_t *state, type_t type)
        {
            return state->structures.data[type._value - ir::TYPE_COUNT];
        }

        static type_t _structure_type(_state_t *state)
        {
            return {ir::TYPE_COUNT + _below(state, state->structures.count)};
        }

        // Whether the root's structs may be drawn where the generator is: in the root's file, outside a twin.
        static bool _structures_here(const _state_t *state)
        {
            return _has(state, FEATURE_STRUCTS) && state->module == 0 && state->structures.count > 0 && state->twin == _twin_mode_t::none;
        }

        // A value's type: one of the root's structs one time in four where they may be drawn, else a scalar as _type
        // draws it. Without FEATURE_STRUCTS it draws as _type does, so a program without the feature is as it was.
        static type_t _value_type(_state_t *state)
        {
            if (_structures_here(state) && _below(state, 4) == 0)
            {
                return _structure_type(state);
            }
            return _type(state, true);
        }

        // Whether the root's distinct types and aliases may be written where the generator is: in the root's file,
        // outside a twin, whose side program has none of them.
        static bool _defined_here(const _state_t *state)
        {
            return _has(state, FEATURE_DISTINCT) && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // One of `defined` over `base`, drawn, or none (UINT32_MAX).
        static uint32_t _over(_state_t *state, const core::array_t<_defined_t> &defined, type_t base)
        {
            uint32_t found = UINT32_MAX;
            uint32_t count = 0;
            for (uint32_t index = 0; index < defined.count; index++)
            {
                if (ir::same(defined.data[index].base, base) && _below(state, ++count) == 0)
                {
                    found = index;
                }
            }
            return found;
        }

        static void _write_type(_state_t *state, type_t type)
        {
            if (ir::same(type, _STRING))
            {
                _write(state, "string");
                return;
            }
            if (ir::same(type, _HOLDER))
            {
                _write_name(state, "h_", state->holder_number);
                return;
            }
            if (_is_map(type))
            {
                _write(state, ir::same(type, _MAP_INT) ? "[int: int]" : ir::same(type, _MAP_STRING) ? "[string: int]" : "[int: []int]");
                return;
            }
            if (_is_array(type))
            {
                _write(state, "[]");
                _write_type(state, _element_of(type));
                return;
            }
            if (_is_structure(type))
            {
                _write_name(state, "s_", _structure_of(state, type).number);
                return;
            }
            // An alias of the type one time in four, where the root's may be written: the same type (16).
            uint32_t alias = _defined_here(state) && _below(state, 4) == 0 ? _over(state, state->aliases, type) : UINT32_MAX;
            if (alias != UINT32_MAX)
            {
                _write_name(state, "t_", state->aliases.data[alias].number);
                _count(state, construct_t::alias_use);
                return;
            }
            _write(state, _type_name(state, type));
        }

        // A value declared, in the census: a scalar by its type, a struct as a struct value.
        static void _count_type(_state_t *state, type_t type)
        {
            if (ir::same(type, _STRING))
            {
                state->program->constructs[static_cast<uint32_t>(construct_t::string_local)]++;
                return;
            }
            if (ir::same(type, _HOLDER))
            {
                state->program->constructs[static_cast<uint32_t>(construct_t::holder_local)]++;
                return;
            }
            if (_is_map(type))
            {
                state->program->constructs[static_cast<uint32_t>(construct_t::map_local)]++;
                return;
            }
            if (_is_array(type))
            {
                state->program->constructs[static_cast<uint32_t>(construct_t::array_local)]++;
                return;
            }
            if (_is_structure(type))
            {
                state->program->constructs[static_cast<uint32_t>(construct_t::structure_value)]++;
                return;
            }
            state->program->types[type._value]++;
        }

        // The smallest and largest values of an integer type, as the literals that spell them.
        static const char *const _SMALLEST[] = {"", "", "-128", "-32768", "-2147483648", "-9223372036854775808", "0", "0", "0", "0"};
        static const char *const _LARGEST[] = {"", "", "127", "32767", "2147483647", "9223372036854775807", "255", "65535", "4294967295", "18446744073709551615"};
        static const char *const _FLOATS[] = {"0.0", "0.5", "1.5", "-2.25", "100.0", "-0.0", "3.0e38", "1.0e-40", "0.1", "12345.678"};

        // A literal of `type`, typed (`int8(5)`), so it never meets an untyped constant's exact arithmetic.
        static void _literal(_state_t *state, type_t type)
        {
            if (_is_structure(type))
            {
                _write_type(state, type);
                _write(state, "{}");
                return;
            }
            if (ir::same(type, ir::TYPE_BOOL))
            {
                _write(state, _below(state, 2) == 0 ? "true" : "false");
                return;
            }
            _write(state, _type_name(state, type));
            _write(state, "(");
            if (ir::is_float(type))
            {
                // float32's largest finite is 3.4e38; 1.0e-40 is a float32 subnormal.
                const char *value = _FLOATS[_below(state, PYCO_SCRIPT_COUNT_OF(_FLOATS))];
                _write(state, ir::same(type, ir::TYPE_FLOAT32) && strcmp(value, "3.0e38") == 0 ? "3.0e30" : value);
            }
            else
            {
                uint32_t pick = _below(state, 10);
                if (pick == 0)
                {
                    _write(state, _SMALLEST[type._value]);
                }
                else if (pick == 1)
                {
                    _write(state, _LARGEST[type._value]);
                }
                else
                {
                    if (ir::is_signed(type) && _below(state, 3) == 0)
                    {
                        _write(state, "-");
                    }
                    _write_unsigned(state, _below(state, 20));
                }
            }
            _write(state, ")");
        }

        // The largest or the smallest value of an integer type, typed: `int8(127)`.
        static void _extreme(_state_t *state, type_t type, bool largest)
        {
            _write(state, _type_name(state, type));
            _write(state, "(");
            _write(state, largest ? _LARGEST[type._value] : _SMALLEST[type._value]);
            _write(state, ")");
        }

        // ---- the scope ----------------------------------------------------------------------------------------------

        static uint32_t _declare(_state_t *state, type_t type, bool assignable)
        {
            uint32_t number = _name(state);
            _variable_t variable = {.number = number, .type = type, .assignable = assignable};
            state->kept = state->kept && core::push(&state->scope, variable);
            _count_type(state, type);
            return number;
        }

        // A local named `v_<number>` already, now in scope.
        static void _declare_as(_state_t *state, uint32_t number, type_t type)
        {
            _variable_t variable = {.number = number, .type = type, .assignable = true};
            state->kept = state->kept && core::push(&state->scope, variable);
            _count_type(state, type);
        }

        // A variable a reference holds (06-3's walk, 07 R7's and R20's), hidden from the draws while the reference is
        // live: its scope entry, below `marked`, given no type and made not assignable, so no draw by type, a swap's
        // among them, can name it (E1101); its type and assignability kept to restore. `index` UINT32_MAX when it is
        // not in scope below `marked`.
        struct _hidden_t
        {
            uint32_t index;
            type_t type;
            bool assignable;
        };

        static _hidden_t _hide(_state_t *state, uint32_t number, uint32_t marked)
        {
            _hidden_t hidden = {.index = UINT32_MAX, .type = ir::TYPE_NONE, .assignable = false};
            for (uint32_t index = 0; index < marked; index++)
            {
                hidden.index = state->scope.data[index].number == number ? index : hidden.index;
            }
            if (hidden.index != UINT32_MAX)
            {
                hidden.type = state->scope.data[hidden.index].type;
                hidden.assignable = state->scope.data[hidden.index].assignable;
                state->scope.data[hidden.index].type = ir::TYPE_NONE;
                state->scope.data[hidden.index].assignable = false;
                if (state->hidden_count < 16)
                {
                    state->hidden_index[state->hidden_count] = hidden.index;
                    state->hidden_type[state->hidden_count] = hidden.type;
                    state->hidden_assignable[state->hidden_count] = hidden.assignable;
                }
                state->hidden_count++;
            }
            return hidden;
        }

        static void _unhide(_state_t *state, _hidden_t hidden)
        {
            if (hidden.index != UINT32_MAX)
            {
                state->hidden_count--;
                state->scope.data[hidden.index].type = hidden.type;
                state->scope.data[hidden.index].assignable = hidden.assignable;
            }
        }

        // Whether a call being written lends variable `number` (`lent`).
        static bool _lent(const _state_t *state, uint32_t number)
        {
            for (uint32_t at = 0; at < state->lent_count; at++)
            {
                if (state->lent[at] == number)
                {
                    return true;
                }
            }
            return false;
        }

        // `number` lent while an argument of a method that writes it is written, so the argument never writes it too
        // (E0511: `v.push(v.pop())`); the count to restore after. Only an argument written past depth 0 reads an array
        // (`_array_value`), so a binding's push onto its bound list lends it (07 R20); an array statement's needs not.
        static uint32_t _lend(_state_t *state, uint32_t number)
        {
            uint32_t before = state->lent_count;
            if (state->lent_count < 256)
            {
                state->lent[state->lent_count++] = number;
            }
            return before;
        }

        // A variable of `type` in scope, assignable when asked and then none a call being written lends, picked at
        // random; false when there is none.
        static bool _pick_variable(_state_t *state, type_t type, bool assignable, _variable_t *picked)
        {
            uint32_t count = 0;
            bool lent = false;
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                count += ir::same(variable.type, type) && (!assignable || (variable.assignable && !_lent(state, variable.number))) ? 1 : 0;
                lent = lent || (assignable && ir::same(variable.type, type) && variable.assignable && _lent(state, variable.number));
            }
            // The draws E0511's and E1101's rules keep from a variable, counted so every run is seen to make them
            // (AQ270: GL1 and RX15 were caught only when a seed drew them).
            bool hidden = false;
            for (uint32_t at = 0; at < state->hidden_count && at < 16; at++)
            {
                hidden = hidden || (ir::same(state->hidden_type[at], type) && (!assignable || state->hidden_assignable[at]));
            }
            if (lent)
            {
                _count(state, construct_t::lent_passed_over);
            }
            if (hidden)
            {
                _count(state, construct_t::hidden_passed_over);
            }
            if (count == 0)
            {
                return false;
            }
            uint32_t chosen = _below(state, count);
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                if (ir::same(variable.type, type) && (!assignable || (variable.assignable && !_lent(state, variable.number))) && chosen-- == 0)
                {
                    *picked = variable;
                    return true;
                }
            }
            return false;
        }

        // The field paths of struct `variable` that end at `type`, or at any scalar for TYPE_NONE, counted; the one
        // numbered `chosen` among them into `path`. A struct nests at most _PATH_MOST deep, so the walk is an explicit
        // stack of that depth, each level the struct reached and its next field (K3).
        static uint32_t _paths_of(const _state_t *state, const _variable_t &variable, type_t type, uint32_t chosen, _path_t *path)
        {
            uint32_t found = 0;
            type_t reached[_PATH_MOST] = {variable.type};
            uint32_t next[_PATH_MOST] = {};
            uint32_t level = 0;
            while (true)
            {
                const _structure_t &structure = _structure_of(state, reached[level]);
                if (next[level] >= structure.field_count)
                {
                    if (level == 0)
                    {
                        return found;
                    }
                    level--;
                    continue;
                }
                type_t field = structure.fields[next[level]++];
                bool matches = ir::same(type, ir::TYPE_NONE) ? !_is_structure(field) : ir::same(field, type);
                if (matches && found++ == chosen)
                {
                    *path = {.root = variable.number, .root_type = variable.type, .count = level + 1, .fields = {}, .type = field};
                    for (uint32_t step = 0; step <= level; step++)
                    {
                        path->fields[step] = next[step] - 1;
                    }
                }
                if (_is_structure(field) && level + 1 < _PATH_MOST)
                {
                    reached[++level] = field;
                    next[level] = 0;
                }
            }
        }

        // How many field paths of `type` (any scalar for TYPE_NONE) the struct variables in scope hold, assignable ones
        // alone when asked. Draws nothing.
        static uint32_t _path_count(const _state_t *state, type_t type, bool assignable)
        {
            _path_t path = {};
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                count += _is_structure(variable.type) && (!assignable || variable.assignable) ? _paths_of(state, variable, type, UINT32_MAX, &path) : 0;
            }
            return count;
        }

        // A field path of `type` (any scalar for TYPE_NONE) from a struct variable in scope, assignable when asked,
        // picked at random among every such path; false when there is none.
        static bool _pick_path(_state_t *state, type_t type, bool assignable, _path_t *path)
        {
            uint32_t count = _path_count(state, type, assignable);
            if (count == 0)
            {
                return false;
            }
            uint32_t chosen = _below(state, count);
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                uint32_t paths = _is_structure(variable.type) && (!assignable || variable.assignable) ? _paths_of(state, variable, type, UINT32_MAX, path) : 0;
                if (chosen < paths)
                {
                    _paths_of(state, variable, type, chosen, path);
                    return true;
                }
                chosen -= paths;
            }
            return false;
        }

        static void _write_path(_state_t *state, const _path_t &path)
        {
            _write_name(state, "v_", path.root);
            type_t type = path.root_type;
            for (uint32_t step = 0; step < path.count; step++)
            {
                const _structure_t &structure = _structure_of(state, type);
                _write_name(state, ".a_", structure.field_numbers[path.fields[step]]);
                type = structure.fields[path.fields[step]];
            }
        }

        // ---- expressions --------------------------------------------------------------------------------------------

        static bool _expression(_state_t *state, type_t type, uint32_t depth);

        // Whether a function may be called in an expression of `type` from where the generator is: one result of the
        // type, no `&mutable` parameter, drawn before the function being written, and the root's or exported.
        static bool _callable_in_expression(const _state_t *state, const _function_t &function, type_t type)
        {
            if (function.result_count != 1 || !ir::same(function.results[0], type))
            {
                return false;
            }
            for (uint32_t parameter = 0; parameter < function.parameter_count; parameter++)
            {
                if (function.modes[parameter] == _mode_t::mutable_reference)
                {
                    return false;
                }
            }
            bool earlier = state->current == UINT32_MAX || function.number < state->functions.data[state->current].number;
            bool visible = function.module == state->module || (state->module == 0 && function.exported);
            return earlier && visible && !function.recursive && (state->mixes || !(function.hosted || function.calls_host));
        }

        // What the function being written calls: one of the host's, or one that does, is no constant's to run.
        static void _note_callee(_state_t *state, const _function_t &function)
        {
            const bool hosts = function.hosted || function.calls_host;
            if (hosts && state->current != UINT32_MAX)
            {
                state->functions.data[state->current].calls_host = true;
            }
        }

        // `f_n` or `m_k.f_n`, as the current file calls it, or the host's `game.f_n`.
        static void _write_callee(_state_t *state, const _function_t &function)
        {
            _note_callee(state, function);
            if (function.hosted)
            {
                _write_name(state, "game.f_", function.host_index);
                _count(state, construct_t::host_call);
                return;
            }
            if (function.module != state->module)
            {
                _write_name(state, "m_", function.module);
                _write(state, ".");
                _count(state, construct_t::module_call);
            }
            _write_name(state, "f_", function.number);
        }

        // A call's `(`, and the argument an instance's type is inferred from, one constant for each function, so a
        // function has one instance.
        static void _open_arguments(_state_t *state, const _function_t &function)
        {
            static const char *const WITNESSES[] = {"0", "true", "\"z\""};
            _write(state, "(");
            if (function.instance)
            {
                _write(state, WITNESSES[function.number % PYCO_SCRIPT_COUNT_OF(WITNESSES)]);
                _write(state, function.parameter_count > 0 ? ", " : "");
            }
        }

        // A recursive function's call: its depth guarded to 0..7, or planted past the recursion limit.
        static bool _recursive_call(_state_t *state, const _function_t &function, uint32_t depth)
        {
            _write_callee(state, function);
            _open_arguments(state, function);
            if (_has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
            {
                _write(state, "int(200)");
                state->program->planted[static_cast<uint32_t>(trap_t::stack_overflow)]++;
            }
            else
            {
                _write(state, "(");
                bool varying = _expression(state, ir::TYPE_INT32, depth);
                _write(state, " & 7)");
                PYCO_SCRIPT_UNUSED(varying);
            }
            _write(state, ", ");
            _expression(state, function.parameters[1], depth);
            _write(state, ")");
            _count(state, construct_t::recursion);
            return true;
        }

        // A call of `function`'s arguments, none `&mutable`.
        static void _arguments(_state_t *state, const _function_t &function, uint32_t depth)
        {
            _open_arguments(state, function);
            for (uint32_t parameter = 0; parameter < function.parameter_count; parameter++)
            {
                _write(state, parameter > 0 ? ", " : "");
                uint32_t first = _here(state);
                _expression(state, function.parameters[parameter], depth);
                PYCO_SCRIPT_UNUSED(first);
                _count(state, construct_t::nested_call);
            }
            _write(state, ")");
        }

        // A method's arguments past its receiver, none `&mutable`.
        static void _method_arguments(_state_t *state, const _function_t &function, uint32_t depth)
        {
            _write(state, "(");
            for (uint32_t parameter = 1; parameter < function.parameter_count; parameter++)
            {
                _write(state, parameter > 1 ? ", " : "");
                _expression(state, function.parameters[parameter], depth);
                _count(state, construct_t::nested_call);
            }
            _write(state, ")");
        }

        // A call of a function drawn before, of one result of `type`, as an expression; false when there is none.
        static bool _call(_state_t *state, type_t type, uint32_t depth)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                count += _callable_in_expression(state, state->functions.data[index], type) ? 1 : 0;
            }
            if (count == 0)
            {
                return false;
            }
            uint32_t chosen = _below(state, count);
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                const _function_t &function = state->functions.data[index];
                if (_callable_in_expression(state, function, type) && chosen-- == 0)
                {
                    if (function.method)
                    {
                        // A plain method's call: its receiver any value of its struct, a temporary too (02 R2).
                        _note_callee(state, function);
                        _write(state, "(");
                        _expression(state, function.parameters[0], depth - 1);
                        _write(state, ").");
                        _write_name(state, "f_", function.number);
                        _method_arguments(state, function, depth - 1);
                        _count(state, construct_t::method_call);
                        _count(state, construct_t::call);
                        return true;
                    }
                    _write_callee(state, function);
                    _arguments(state, function, depth - 1);
                    _count(state, construct_t::call);
                    return true;
                }
            }
            return false;
        }

        // A leaf of `type`: a variable, a literal or a call. True when it may vary at run time, so a planted trap
        // beside it is a run's, not a constant's that the checker reports (E0304, E0306).
        static bool _leaf(_state_t *state, type_t type, uint32_t depth)
        {
            if (state->twin != _twin_mode_t::none)
            {
                // A twin's leaf is a typed literal, never a variable, a call or an untyped constant: untyped constant
                // arithmetic is exact (03, every intermediate below 2^128), so an untyped twin could fold to a value
                // its run overflows on. The opaque copy passes the same literal through `_opaque_T`. The universe's
                // functions are productions, and are drawn in both copies: they are folding the twins check.
                bool opaque = state->twin == _twin_mode_t::opaque;
                if (opaque)
                {
                    core::string_view_t name = ir::type_name(type);
                    _write(state, "_opaque_");
                    state->kept = state->kept && core::append(&state->out, name);
                    _write(state, "(");
                }
                _literal(state, type);
                _write(state, opaque ? ")" : "");
                return false;
            }
            // Under `literal_leaves` the variable and the call are passed over after `pick` is drawn and before
            // anything else is, so with it false every draw is as it was.
            uint32_t pick = _below(state, 10);
            _variable_t variable = {};
            if (pick < 5 && !state->options.literal_leaves && _pick_variable(state, type, false, &variable))
            {
                _write_name(state, "v_", variable.number);
                return true;
            }
            // A struct's field, where the root's structs are drawn: a program without them draws as it did.
            _path_t path = {};
            if (pick < 6 && !state->options.literal_leaves && _structures_here(state) && _pick_path(state, type, false, &path))
            {
                _write_path(state, path);
                _count(state, construct_t::field_read);
                return true;
            }
            if (pick < 7 && depth > 0 && !state->options.literal_leaves && _has(state, FEATURE_CALLS) && _call(state, type, depth))
            {
                return true;
            }
            _literal(state, type);
            return false;
        }

        // An untyped module constant beside a typed operand, when the file has one of the kind; else an expression.
        // 22's numbers from text (005-data 10-2, R8): `(strings.parse_int[T](text) ?? literal)`, or `parse_float`'s,
        // its text a literal near its grammar's edges, refused or not, or one time in three a local's own text form,
        // `"{v}"`, the round trip. In the root's file outside a twin alone, as the other `strings` calls are. True when
        // it reads a local.
        static bool _parsed(_state_t *state, type_t type)
        {
            static const char *const INTEGER_TEXTS[] = {"\"\"", "\"-0\"", "\"+7\"", "\"007\"", "\"-1\"", "\"128\"", "\"256\"", "\" 1\"", "\"1_0\"", "\"0x10\"", "\"99999999999999999999\""};
            static const char *const FLOAT_TEXTS[] = {"\"\"", "\".5\"", "\"5.\"", "\"1e5\"", "\"-0\"", "\"inf\"", "\"-nan\"", "\"Infinity\"", "\"1e-50\"", "\"1e400\"", "\"0x1p3\"", "\"+.5e-3\""};
            _count(state, construct_t::strings_parse);
            bool is_float = ir::is_float(type);
            _write(state, is_float ? "(strings.parse_float[" : "(strings.parse_int[");
            _write(state, _type_name(state, type));
            _write(state, "](");
            _variable_t variable = {};
            bool local = _below(state, 3) == 0 && _pick_variable(state, type, false, &variable);
            if (local)
            {
                _write(state, "\"{");
                _write_name(state, "v_", variable.number);
                _write(state, "}\"");
            }
            else
            {
                _write(state, is_float ? FLOAT_TEXTS[_below(state, PYCO_SCRIPT_COUNT_OF(FLOAT_TEXTS))] : INTEGER_TEXTS[_below(state, PYCO_SCRIPT_COUNT_OF(INTEGER_TEXTS))]);
            }
            _write(state, ") ?? ");
            _literal(state, type);
            _write(state, ")");
            return local;
        }

        static bool _operand(_state_t *state, type_t type, uint32_t depth)
        {
            if (_has(state, FEATURE_STRINGS) && state->module == 0 && state->twin == _twin_mode_t::none && (ir::is_integer(type) || ir::is_float(type)) && _below(state, 64) == 0)
            {
                return _parsed(state, type);
            }
            if (state->twin == _twin_mode_t::none && _has(state, FEATURE_CONSTANTS) && !ir::same(type, ir::TYPE_BOOL) && _below(state, 4) == 0)
            {
                bool is_float = ir::is_float(type);
                for (uint32_t index = 0; index < state->constants.count; index++)
                {
                    const _constant_t &constant = state->constants.data[index];
                    if (constant.module == state->module && constant.is_float == is_float && _below(state, 2) == 0)
                    {
                        _write_name(state, "K_", constant.number);
                        return false;
                    }
                }
            }
            return _expression(state, type, depth);
        }

        // A twin plants one trap at most, 1 guard in 8, whatever the mask, so its side programs meet the folding errors
        // (E0304, E0306, E0307, E0308) and the traps they pair with; and never where a run may not reach it, in a
        // ternary's branch or logic's second operand, where the checker reports what no run meets. Everywhere else a
        // twin's operations that may trap keep their guards, which hold whatever the literals, so its only other errors
        // are E0309's, from float arithmetic, which pair with no trap: an error no run meets cannot arise.
        constexpr uint32_t _TWIN_TRAP_PER_THOUSAND = 125;

        static bool _planted(_state_t *state, const production_t &production)
        {
            if (state->twin != _twin_mode_t::none)
            {
                if (production.planted == trap_t::none || state->twin_planted || state->conditional > 0 || !_chance(state, _TWIN_TRAP_PER_THOUSAND))
                {
                    return false;
                }
                state->twin_planted = true;
                return true;
            }
            if (production.planted == trap_t::none || !_has(state, FEATURE_TRAPS) || !_chance(state, state->options.trap_per_thousand))
            {
                return false;
            }
            state->program->planted[static_cast<uint32_t>(production.planted)]++;
            return true;
        }

        // Whether `production` writes a value of `type`, from operands of its own type.
        static bool _serves(const production_t &production, type_t type)
        {
            switch (production.operand_types)
            {
            case operand_types_t::integers:
                return ir::is_integer(type);
            case operand_types_t::signed_integers:
                return ir::is_signed(type);
            case operand_types_t::floats:
                return ir::is_float(type);
            case operand_types_t::numeric:
                return ir::is_integer(type) || ir::is_float(type);
            case operand_types_t::scalars:
                return true;
            case operand_types_t::bools:
                return ir::same(type, ir::TYPE_BOOL);
            default:
                return false;
            }
        }

        static bool _allowed(const _state_t *state, const production_t &production)
        {
            if (ir::is_math_operation(production.opcode))
            {
                // The root's import is the only one; and never in a folded twin, a constant expression, where a `math`
                // call runs at compile time (18), which is M4b's (V15).
                return _has(state, FEATURE_MATH) && state->module == 0 && state->twin == _twin_mode_t::none;
            }
            switch (production.opcode)
            {
            case opcode_t::bit_and:
            case opcode_t::bit_or:
            case opcode_t::bit_xor:
            case opcode_t::bit_not:
            case opcode_t::shift_left:
            case opcode_t::shift_right:
            case opcode_t::rotate_left:
            case opcode_t::rotate_right:
                return _has(state, FEATURE_BITS);
            case opcode_t::convert:
            case opcode_t::convert_checked:
            case opcode_t::saturating_convert:
            case opcode_t::wrapping_convert:
            case opcode_t::bit_cast:
                return _has(state, FEATURE_CONVERSIONS);
            case opcode_t::absolute:
            case opcode_t::float_absolute:
            case opcode_t::minimum:
            case opcode_t::maximum:
            case opcode_t::clamp:
            case opcode_t::wrapping_add:
            case opcode_t::wrapping_subtract:
            case opcode_t::wrapping_multiply:
            case opcode_t::wrapping_negate:
            case opcode_t::saturating_add:
            case opcode_t::saturating_subtract:
            case opcode_t::saturating_multiply:
            case opcode_t::saturating_negate:
                return _has(state, FEATURE_BUILT_INS);
            default:
                return true;
            }
        }

        // An integer type the mask allows, for a shift's or a rotation's count.
        static type_t _integer_type(_state_t *state)
        {
            type_t type = _type(state, false);
            return ir::is_float(type) ? ir::TYPE_INT32 : type;
        }

        // A conversion's source for `to`: a type `T(x)` or the deliberate conversion converts from.
        static bool _source_for(_state_t *state, const production_t &production, type_t to, type_t *from)
        {
            for (uint32_t attempt = 0; attempt < 8; attempt++)
            {
                type_t candidate = _type(state, true);
                bool converts = production.shape == shape_t::conversion ? conversion_of(candidate, to) == production.opcode : deliberate_of(production.opcode, candidate, to);
                if (converts)
                {
                    *from = candidate;
                    return true;
                }
            }
            return false;
        }

        // `production` of `type`, guarded unless a trap is planted. True when it may vary at run time.
        static bool _production(_state_t *state, const production_t &production, type_t type, uint32_t depth)
        {
            bool planted = false;
            bool varying = false;
            // What varies where a planted trap would be: its operands, or a shift's count alone.
            bool trap_varies = false;
            uint32_t width = ir::bit_width(type);
            uint32_t mark = _here(state);
            uint32_t ranges = state->program->ranges.count;
            switch (production.shape)
            {
            case shape_t::infix:
            {
                // Guarded: each operand masked, or the divisor kept from zero. Planted: an operand masked to zero and
                // the type's extreme beside it, so the operation traps whenever it runs (R2), at a run, never at a
                // constant the checker folds, since `a & 0` is a constant only when `a` is.
                bool guarded = production.guard != guard_t::none;
                planted = guarded && _planted(state, production);
                bool divides = production.guard == guard_t::divisor;
                bool unsigned_difference = production.guard == guard_t::unsigned_minuend && !ir::is_signed(type);
                bool masked = guarded && !planted && !divides;
                bool extreme = planted && !divides;
                _write(state, "(");
                _write(state, masked || extreme ? "((" : "");
                varying = _expression(state, type, depth - 1);
                if (extreme)
                {
                    _write(state, " & 0) | ");
                    _extreme(state, type, production.opcode != opcode_t::subtract);
                }
                else if (masked)
                {
                    _write(state, unsigned_difference ? " | 16)" : " & 15)");
                }
                _write(state, masked || extreme ? ")" : "");
                _write(state, " ");
                _write(state, production.spelling);
                _write(state, " ");
                bool divisor = guarded && !planted && divides;
                if (divisor)
                {
                    _write(state, ir::is_float(type) ? "(abs(" : "((");
                }
                _write(state, extreme ? "((" : masked || (planted && divides) ? "("
                                                                              : "");
                // An untyped constant only where it adapts to the typed operand beside it: never inside a guard, where
                // `abs(K)` alone would take its default type.
                bool second = divisor || planted ? _expression(state, type, depth - 1) : _operand(state, type, depth - 1);
                varying = varying || second;
                if (divisor)
                {
                    _write(state, ir::is_float(type) ? ") + 0.5)" : " & 7) | 1)");
                }
                else if (planted && divides)
                {
                    _write(state, " & 0)");
                }
                else if (extreme)
                {
                    _write(state, production.opcode == opcode_t::multiply ? " & 0) | 2)" : " & 0) | 1)");
                }
                else if (masked)
                {
                    _write(state, production.opcode == opcode_t::multiply ? " & 7)" : " & 15)");
                }
                _write(state, ")");
                // A constant zero divisor is E0306 whatever the dividend, so a planted division needs its divisor to
                // vary.
                trap_varies = divides ? second : varying;
                break;
            }
            case shape_t::prefix:
            {
                planted = production.guard != guard_t::none && _planted(state, production);
                bool masked = production.guard == guard_t::magnitude && !planted;
                _write(state, production.spelling);
                _write(state, masked || planted ? "((" : "(");
                varying = _expression(state, type, depth - 1);
                if (planted)
                {
                    // The smallest value, whose negation does not fit.
                    _write(state, " & 0) | ");
                    _extreme(state, type, false);
                    _write(state, ")");
                }
                else
                {
                    _write(state, masked ? " & 63))" : ")");
                }
                trap_varies = varying;
                break;
            }
            case shape_t::call_one:
            {
                planted = production.guard != guard_t::none && _planted(state, production);
                bool masked = production.guard == guard_t::magnitude && !planted;
                _write(state, production.spelling);
                _write(state, masked || planted ? "((" : "(");
                varying = _expression(state, type, depth - 1);
                if (planted)
                {
                    _write(state, " & 0) | ");
                    _extreme(state, type, false);
                    _write(state, ")");
                }
                else
                {
                    _write(state, masked ? " & 63))" : ")");
                }
                trap_varies = varying;
                break;
            }
            case shape_t::call_two:
            case shape_t::call_three:
            {
                // An integer division of 21's (005/09): its divisor guarded or planted as `/`'s is.
                bool divides = production.guard == guard_t::divisor;
                planted = divides && _planted(state, production);
                _write(state, production.spelling);
                _write(state, "(");
                varying = _expression(state, type, depth - 1);
                _write(state, ", ");
                if (divides)
                {
                    _write(state, planted ? "(" : "((");
                    bool second = _expression(state, type, depth - 1);
                    _write(state, planted ? " & 0)" : " & 7) | 1)");
                    varying = varying || second;
                    trap_varies = second; // a constant zero divisor is E0306, so a planted one must vary
                }
                else
                {
                    varying = _operand(state, type, depth - 1) || varying;
                }
                if (production.shape == shape_t::call_three)
                {
                    _write(state, ", ");
                    varying = _operand(state, type, depth - 1) || varying;
                }
                _write(state, ")");
                break;
            }
            case shape_t::shift:
            case shape_t::rotation:
            {
                type_t count_type = _integer_type(state);
                planted = production.shape == shape_t::shift && _planted(state, production);
                _write(state, production.shape == shape_t::shift ? "(" : production.spelling);
                _write(state, production.shape == shape_t::shift ? "" : "(");
                varying = _expression(state, type, depth - 1);
                _write(state, production.shape == shape_t::shift ? " " : ", ");
                _write(state, production.shape == shape_t::shift ? production.spelling : "");
                _write(state, production.shape != shape_t::shift ? "" : planted ? " (("
                                                                                : " (");
                bool count_varies = _expression(state, count_type, depth - 1);
                if (production.shape == shape_t::shift)
                {
                    // Guarded, a count masked into range; planted, one of the type's width, which is out of it.
                    _write(state, planted ? " & 0) | " : " & ");
                    _write_unsigned(state, planted ? width : width - 1);
                }
                _write(state, production.shape == shape_t::shift ? "))" : ")");
                varying = varying || count_varies;
                // A constant count out of range is E0307, the checker's.
                trap_varies = count_varies;
                break;
            }
            case shape_t::comparison:
            {
                type_t operands = _type(state, production.operand_types == operand_types_t::scalars);
                _write(state, "(");
                varying = _expression(state, operands, depth - 1);
                _write(state, " ");
                _write(state, production.spelling);
                _write(state, " ");
                varying = _expression(state, operands, depth - 1) || varying;
                _write(state, ")");
                break;
            }
            case shape_t::conversion:
            {
                type_t from = {};
                if (!_source_for(state, production, type, &from))
                {
                    return _leaf(state, type, depth);
                }
                planted = production.opcode == opcode_t::convert_checked && _planted(state, production);
                bool guarded = production.opcode == opcode_t::convert_checked && !planted;
                if (guarded && ir::is_float(from))
                {
                    // NaN, an infinity or a large value would trap: compared with itself, NaN is not taken, and
                    // clamped, an infinity or a large value is in every integer type's range.
                    // Under `literal_leaves`, the literal below, with no draw passed over.
                    uint32_t number = 0;
                    _variable_t variable = {};
                    if (!state->options.literal_leaves && _pick_variable(state, from, false, &variable))
                    {
                        number = variable.number;
                    }
                    if (number == 0)
                    {
                        // A twin's literal is a leaf of its own, which the opaque copy passes through `_opaque_T`.
                        if (state->twin != _twin_mode_t::none)
                        {
                            return _leaf(state, type, depth);
                        }
                        _literal(state, type);
                        return false;
                    }
                    _write(state, "(if v_");
                    _write_unsigned(state, number);
                    _write(state, " == v_");
                    _write_unsigned(state, number);
                    _write(state, " then ");
                    _write(state, _type_name(state, type));
                    _write(state, "(clamp(v_");
                    _write_unsigned(state, number);
                    _write(state, ir::is_signed(type) ? ", -50.0, 50.0)) else " : ", 0.0, 50.0)) else ");
                    _literal(state, type);
                    _write(state, ")");
                    varying = true;
                    break;
                }
                _write(state, _type_name(state, type));
                _write(state, guarded || planted ? "((" : "(");
                varying = _expression(state, from, depth - 1);
                if (planted && ir::is_float(from))
                {
                    // Past every integer type's range, and NaN for a NaN or an infinity.
                    _write(state, " * 0.0) + 1.0e20)");
                }
                else if (planted)
                {
                    // The source's extreme the target can't hold: a signed source's smallest for an unsigned target,
                    // else its largest, past a narrower type's or a signed type's of the width.
                    _write(state, " & 0) | ");
                    _extreme(state, from, !(ir::is_signed(from) && !ir::is_signed(type)));
                    _write(state, ")");
                }
                else
                {
                    _write(state, guarded ? " & 63))" : ")");
                }
                trap_varies = varying;
                break;
            }
            case shape_t::deliberate:
            {
                type_t from = {};
                if (!_source_for(state, production, type, &from))
                {
                    return _leaf(state, type, depth);
                }
                _write(state, production.spelling);
                _write(state, "[");
                _write(state, _type_name(state, type));
                _write(state, "](");
                varying = _expression(state, from, depth - 1);
                _write(state, ")");
                break;
            }
            case shape_t::none:
                break;
            }
            // A planted trap is only a run's: beside constants alone it would be the checker's error (E0304, E0306,
            // E0307), so the production is taken back, with the ranges inside it, and a literal written instead. Every
            // float production on constants alone is folded, whatever its shape: arithmetic, a conversion, bit_cast or
            // a universe function. An infinity or a NaN folded from finite operands is E0309 (a float64 past float32's
            // range converted, AQ52), so each is taken back too, by its type and not by its shape. What a float
            // constant then reaches is a literal, finite, so a production of another type over it folds no error: a
            // checked conversion from a float takes a variable or a literal of its own type (above), saturating_convert
            // and bit_cast are total, and a comparison is.
            // A twin is all constants, and is written to meet those errors: none of it is taken back.
            bool float_constant = ir::is_float(type) && !varying;
            if (state->twin == _twin_mode_t::none && ((planted && !trap_varies) || float_constant))
            {
                state->kept = state->kept && core::resize(&state->out.bytes, mark);
                state->program->ranges.count = ranges;
                state->program->planted[static_cast<uint32_t>(production.planted)] -= planted ? 1 : 0;
                state->program->float_constants[static_cast<uint32_t>(production.opcode)] += float_constant ? 1 : 0;
                _literal(state, type);
                return false;
            }
            state->program->operations[static_cast<uint32_t>(production.opcode)] += state->twin == _twin_mode_t::none ? 1 : 0;
            return varying;
        }

        // `&&`, `||` or a ternary, the control flow that has no operation of its own.
        static bool _logic(_state_t *state, uint32_t depth)
        {
            _write(state, "(");
            bool varying = _expression(state, ir::TYPE_BOOL, depth - 1);
            _write(state, _below(state, 2) == 0 ? " && " : " || ");
            state->conditional++;
            varying = _expression(state, ir::TYPE_BOOL, depth - 1) || varying;
            state->conditional--;
            _write(state, ")");
            return varying;
        }

        static bool _ternary(_state_t *state, type_t type, uint32_t depth)
        {
            _write(state, "(if ");
            bool varying = _expression(state, ir::TYPE_BOOL, depth - 1);
            _write(state, " then ");
            state->conditional++;
            varying = _expression(state, type, depth - 1) || varying;
            _write(state, " else ");
            varying = _expression(state, type, depth - 1) || varying;
            state->conditional--;
            _write(state, ")");
            _count(state, construct_t::ternary);
            return varying;
        }

        // Constants that wait for a type (03, AQ685): an `if`'s arms or a constant shifted by one, and operations on
        // them, from 0 to 120, so every type holds them and nothing they meet by `+`, `*`, `min` or a wrapping
        // operation traps. `floating`: for a float's place, which takes no integer's division, shift or bits (AQ686),
        // and whose values are whole quarters, so a side that folds them rounds nothing. Whether they vary.
        static bool _waits(_state_t *state, bool floating, uint32_t depth)
        {
            static const char *const FLOATS[] = {"0.5", "2.5", "4.0", "3"};
            struct form_t
            {
                const char *before;
                const char *after;
            };
            static const form_t INTEGERS[] = {{"(", " + 2)"}, {"(3 + 1 + ", ")"}, {"(", " * 2)"}, {"(9 - ", " % 4)"}, {"(", " / 2)"}, {"(", " & 5)"}, {"(8 | ", ")"}, {"(", " ^ 1)"}, {"(", " >> 1)"}};
            static const form_t NUMBERS[] = {{"(", " + 2)"}, {"(0.5 + ", ")"}, {"(", " * 0.5)"}, {"(2 * ", ")"}, {"(1 + 1 + ", ")"}, {"(60.0 + -", ")"}, {"(", " / 2.0)"}};
            if (depth > 0 && _below(state, 2) == 0)
            {
                const form_t &form = floating ? NUMBERS[_below(state, PYCO_SCRIPT_COUNT_OF(NUMBERS))] : INTEGERS[_below(state, PYCO_SCRIPT_COUNT_OF(INTEGERS))];
                _write(state, form.before);
                bool varying = _waits(state, floating, depth - 1);
                _write(state, form.after);
                return varying;
            }
            bool shifted = !floating && _below(state, 3) == 0;
            _write(state, shifted ? "(1 << (if " : "(if ");
            bool varying = _expression(state, ir::TYPE_BOOL, 1);
            for (uint32_t arm = 0; arm < 2; arm++)
            {
                _write(state, arm == 0 ? " then " : " else ");
                if (floating && _below(state, 2) == 0)
                {
                    _write(state, FLOATS[_below(state, PYCO_SCRIPT_COUNT_OF(FLOATS))]);
                }
                else
                {
                    _write_unsigned(state, _below(state, shifted ? 3 : 8));
                }
            }
            _write(state, shifted ? "))" : ")");
            return varying;
        }

        // What waits given its type by an operand of `type` beside it, on either side, or by a conversion, whose type
        // an operation of the other kind is no part of. Whether it varies.
        static bool _waiting(_state_t *state, type_t type, uint32_t depth)
        {
            bool floating = ir::is_float(type);
            if (_below(state, 3) == 0)
            {
                _write(state, _type_name(state, type));
                _write(state, "(");
                bool varying = _waits(state, _below(state, 2) == 0, 2);
                _write(state, ")");
                _count(state, construct_t::waiting_conversion);
                return varying;
            }
            static const char *const INTEGERS[] = {"wrapping_add(", "wrapping_mul(", "min(", "max("};
            uint32_t form = _below(state, 4);
            bool called = !floating || form > 1;
            bool first = _below(state, 2) == 0;
            _write(state, called ? INTEGERS[form] : "(");
            bool varying = first ? _waits(state, floating, 2) : _expression(state, type, depth - 1);
            _write(state, called ? ", " : form == 0 ? " + " : " * ");
            varying = (first ? _expression(state, type, depth - 1) : _waits(state, floating, 2)) || varying;
            _write(state, ")");
            _count(state, construct_t::waiting_operand);
            return varying;
        }

        // `s_k { .a_m = e, ... }`, each field given one time in two, in its order, or `s_k{}`. True when a field's
        // value may vary.
        static bool _structure_literal(_state_t *state, type_t type, uint32_t depth)
        {
            const _structure_t structure = _structure_of(state, type);
            _write_type(state, type);
            bool varying = false;
            bool given = false;
            for (uint32_t field = 0; field < structure.field_count; field++)
            {
                if (_below(state, 2) != 0)
                {
                    continue;
                }
                _write(state, given ? ", ." : " { .");
                _write_name(state, "a_", structure.field_numbers[field]);
                _write(state, " = ");
                varying = _expression(state, structure.fields[field], depth > 0 ? depth - 1 : 0) || varying;
                given = true;
            }
            _write(state, given ? " }" : "{}");
            return varying;
        }

        // An expression of struct `type` (R13): a variable, a field path of the type, a call, a ternary or a literal.
        // True when it may vary.
        static bool _structure_expression(_state_t *state, type_t type, uint32_t depth)
        {
            uint32_t pick = _below(state, 10);
            _variable_t variable = {};
            if (pick < 3 && !state->options.literal_leaves && _pick_variable(state, type, false, &variable))
            {
                _write_name(state, "v_", variable.number);
                return true;
            }
            _path_t path = {};
            if (pick < 4 && !state->options.literal_leaves && _pick_path(state, type, false, &path))
            {
                _write_path(state, path);
                _count(state, construct_t::field_read);
                return true;
            }
            if (pick < 6 && depth > 0 && !_spent(state) && !state->options.literal_leaves && _has(state, FEATURE_CALLS) && _call(state, type, depth))
            {
                return true;
            }
            if (pick < 7 && depth > 0 && !_spent(state) && _has(state, FEATURE_TERNARY))
            {
                return _ternary(state, type, depth);
            }
            return _structure_literal(state, type, _spent(state) ? 0 : depth);
        }

        // `(a == b)` or `(a != b)` of two values of one of the root's structs, field by field, so a NaN field makes a
        // struct unequal to itself.
        static bool _structure_comparison(_state_t *state, uint32_t depth)
        {
            type_t type = _structure_type(state);
            _write(state, "(");
            bool varying = _structure_expression(state, type, depth - 1);
            _write(state, _below(state, 2) == 0 ? " == " : " != ");
            varying = _structure_expression(state, type, depth - 1) || varying;
            _write(state, ")");
            _count(state, construct_t::structure_comparison);
            return varying;
        }

        // An untyped constant from 0 to 7: a literal, a sum, a difference, a ternary or a shift of two.
        static void _constant_count(_state_t *state)
        {
            struct form_t
            {
                const char *before;
                uint32_t most; // the literal's after it
                const char *after;
            };
            static const form_t FORMS[] = {{"", 7, ""}, {"(3 + ", 4, ")"}, {"(7 - ", 7, ")"}, {"(if 1 < 2 then 3 else ", 7, ")"}, {"(1 << ", 2, ")"}};
            const form_t &form = FORMS[_below(state, PYCO_SCRIPT_COUNT_OF(FORMS))];
            _write(state, form.before);
            _write_unsigned(state, _below(state, form.most + 1));
            _write(state, form.after);
        }

        // A value of the root's distinct type `distinct` (16, 005/02 R4, R4a): a conversion from its base, or its
        // operators and built-in functions on two of it or on one and an untyped constant, a shift's count among them,
        // none of which traps, so a program's guards stay as they are. Whether it varies.
        static bool _distinct_value(_state_t *state, uint32_t distinct, uint32_t depth)
        {
            const _defined_t defined = state->distincts.data[distinct];
            bool integer = ir::is_integer(defined.base);
            uint32_t choice = depth == 0 || _spent(state) ? 0 : _below(state, integer ? 5 : 4);
            bool varying = false;
            switch (choice)
            {
            case 0:
                _write_name(state, "d_", defined.number);
                _write(state, "(");
                varying = _expression(state, defined.base, depth == 0 ? 0 : depth - 1);
                _write(state, ")");
                _count(state, construct_t::distinct_conversion);
                return varying;
            case 1:
                _write(state, integer ? "wrapping_add(" : "(");
                varying = _distinct_value(state, distinct, depth - 1);
                _write(state, integer ? ", " : " + ");
                varying = _distinct_value(state, distinct, depth - 1) || varying;
                _write(state, ")");
                break;
            case 2:
                _write(state, _below(state, 2) == 0 ? "min(" : "max(");
                varying = _distinct_value(state, distinct, depth - 1);
                _write(state, ", ");
                varying = _distinct_value(state, distinct, depth - 1) || varying;
                _write(state, ")");
                break;
            case 4:
            {
                // Shifted or rotated by a constant below the narrowest width, in one of the forms a constant has, none
                // of the distinct type (16): in an instance each is the generic's own (AQ682).
                uint32_t way = _below(state, 3);
                _write(state, way == 2 ? "rotate_left(" : "(");
                varying = _distinct_value(state, distinct, depth - 1);
                _write(state, way == 0 ? " << " : way == 1 ? " >> " : ", ");
                _constant_count(state);
                _write(state, ")");
                _count(state, construct_t::constant_count);
                break;
            }
            default:
                // An untyped constant beside it takes its type.
                _write(state, integer ? "wrapping_mul(" : "(");
                varying = _distinct_value(state, distinct, depth - 1);
                _write(state, integer ? ", 3)" : " * 2.0)");
                break;
            }
            _count(state, construct_t::distinct_operation);
            return varying;
        }

        // ---- enums and matches (plans/005-data 03 R11) --------------------------------------------------------------

        // Whether the root's enums may be written where the generator is: in the root's file, outside a twin, whose
        // side program has none of them.
        static bool _enums_here(const _state_t *state)
        {
            return _has(state, FEATURE_ENUMS) && state->module == 0 && state->twin == _twin_mode_t::none && state->enumerations.count > 0;
        }

        // Whether a match on integers and bools may be written where the generator is: outside a twin, whose side
        // program is one expression of typed literals.
        static bool _matches_here(const _state_t *state)
        {
            return _has(state, FEATURE_MATCH) && state->twin == _twin_mode_t::none;
        }

        // A case, `e.c`, its payload literals when it has one, `e.c(1, true)`: a constant (005/03 R3).
        static void _write_case(_state_t *state, const _enumeration_t &enumeration, uint32_t index)
        {
            _write_name(state, "e_", enumeration.number);
            _write_name(state, ".c_", enumeration.cases[index]);
            for (uint32_t field = 0; field < enumeration.field_counts[index]; field++)
            {
                _write(state, field == 0 ? "(" : ", ");
                _literal(state, enumeration.fields[index][field]);
                _write(state, field + 1 == enumeration.field_counts[index] ? ")" : "");
            }
        }

        // A case's pattern, `.c` or `.c(_, _)`, binding nothing.
        static void _write_pattern(_state_t *state, const _enumeration_t &enumeration, uint32_t index)
        {
            _write(state, ".");
            _write_name(state, "c_", enumeration.cases[index]);
            for (uint32_t field = 0; field < enumeration.field_counts[index]; field++)
            {
                _write(state, field == 0 ? "(_" : ", _");
                _write(state, field + 1 == enumeration.field_counts[index] ? ")" : "");
            }
        }

        // The first `count` of `0 .. count - 1` in a drawn order, into `order`.
        static void _shuffled(_state_t *state, uint32_t *order, uint32_t count)
        {
            for (uint32_t index = 0; index < count; index++)
            {
                order[index] = index;
            }
            for (uint32_t index = count; index > 1; index--)
            {
                uint32_t other = _below(state, index);
                uint32_t held = order[index - 1];
                order[index - 1] = order[other];
                order[other] = held;
            }
        }

        // What a match's arm holds: an expression of `type` at `depth`, or a block.
        struct _arm_t
        {
            bool statement;
            type_t type;
            uint32_t depth;
        };

        static bool _enum_value(_state_t *state, uint32_t enumeration, uint32_t depth);
        static bool _in_place(_state_t *state, type_t type, uint32_t depth);
        static void _block(_state_t *state, uint32_t depth, uint32_t count);

        // One arm on a line of its own, `pattern => ` written by the caller before what it holds. Whether it varies.
        static bool _arm_result(_state_t *state, const _arm_t &arm)
        {
            _write(state, " => ");
            if (arm.statement)
            {
                _block(state, arm.depth + 1, 1 + _below(state, 2));
                return true;
            }
            return _expression(state, arm.type, arm.depth);
        }

        static void _arm_line(_state_t *state)
        {
            _write(state, "\n");
            _write_indent(state);
        }

        // `match (subject) { ... }` (07): over one of the root's enums, every case in a drawn order or some of them
        // then `_`; over a `bool`, both values or one then `_`; over an integer type, a few of its small values and
        // ranges then `_`, or a byte type's whole range by two ranges. An arm holds one to three of its patterns,
        // joined by `|` (005/04 R15), each of values no earlier pattern has. Exhaustive by construction, and no pattern
        // covers another's values, so no program meets E0704 or W0701. Whether it varies: never when its subject does
        // not, since the checker folds a match on a constant to its arm when that arm is constant, whatever the others
        // hold.
        static bool _match(_state_t *state, const _arm_t &arm, uint32_t depth)
        {
            uint32_t kind = _enums_here(state) && _below(state, 3) == 0 ? 0 : 1 + _below(state, 2); // an enum, a bool, an integer
            type_t subject = kind == 2 ? _integer_type(state) : ir::TYPE_BOOL;
            uint32_t enumeration = kind == 0 ? _below(state, state->enumerations.count) : 0;
            _write(state, "match (");
            bool varying = kind == 0 ? _enum_value(state, enumeration, depth) : _expression(state, subject, depth);
            bool subject_varies = varying;
            _write(state, ") {");
            state->indent++;
            if (kind == 0)
            {
                const _enumeration_t enumerated = state->enumerations.data[enumeration];
                uint32_t order[_CASES_MOST] = {};
                _shuffled(state, order, enumerated.case_count);
                uint32_t listed = _below(state, 3) == 0 ? 1 + _below(state, enumerated.case_count - 1) : enumerated.case_count;
                for (uint32_t index = 0; index < listed;)
                {
                    _arm_line(state);
                    uint32_t joined = 1 + _below(state, 3);
                    for (uint32_t alternative = 0; alternative < joined && index < listed; alternative++, index++)
                    {
                        _write(state, alternative == 0 ? "" : " | ");
                        _write_pattern(state, enumerated, order[index]);
                        if (alternative == 1)
                        {
                            _count(state, construct_t::alternatives);
                        }
                    }
                    varying = _arm_result(state, arm) || varying;
                }
                if (listed < enumerated.case_count)
                {
                    _arm_line(state);
                    _write(state, "_");
                    varying = _arm_result(state, arm) || varying;
                }
            }
            else if (kind == 1)
            {
                bool first = _below(state, 2) == 0;
                bool both = _below(state, 2) == 0;
                _arm_line(state);
                _write(state, first ? "true" : "false");
                varying = _arm_result(state, arm) || varying;
                _arm_line(state);
                _write(state, both ? (first ? "false" : "true") : "_");
                varying = _arm_result(state, arm) || varying;
            }
            else if (ir::bit_width(subject) == 8 && _below(state, 3) == 0)
            {
                // The type's whole range by two ranges, with no `_`: the cover's ends exact.
                bool signed_type = ir::is_signed(subject);
                _arm_line(state);
                _write(state, signed_type ? "-128 ..= -1" : "0 ..< 128");
                varying = _arm_result(state, arm) || varying;
                _arm_line(state);
                _write(state, signed_type ? "0 ..= 127" : "128 ..= 255");
                varying = _arm_result(state, arm) || varying;
                _count(state, construct_t::match_whole_range);
                _count(state, construct_t::match_range);
            }
            else
            {
                // A few distinct values of 0 to 15, then perhaps a range above them, or below 0 for a signed type.
                uint32_t order[16] = {};
                _shuffled(state, order, 16);
                uint32_t values = 1 + _below(state, 3);
                for (uint32_t index = 0; index < values;)
                {
                    _arm_line(state);
                    uint32_t joined = 1 + _below(state, 3);
                    for (uint32_t alternative = 0; alternative < joined && index < values; alternative++, index++)
                    {
                        _write(state, alternative == 0 ? "" : " | ");
                        _write_unsigned(state, order[index]);
                        if (alternative == 1)
                        {
                            _count(state, construct_t::alternatives);
                        }
                    }
                    varying = _arm_result(state, arm) || varying;
                }
                uint32_t range = _below(state, 3);
                if (range != 0)
                {
                    _arm_line(state);
                    _write(state, range == 2 && ir::is_signed(subject) ? "-8 ..= -1" : (_below(state, 2) == 0 ? "16 ..= 31" : "16 ..< 64"));
                    varying = _arm_result(state, arm) || varying;
                    _count(state, construct_t::match_range);
                }
                _arm_line(state);
                _write(state, "_");
                varying = _arm_result(state, arm) || varying;
            }
            state->indent--;
            _arm_line(state);
            _write(state, "}");
            return subject_varies && varying;
        }

        // `value is pattern` (07): a case of an enum value, a value or a range of an integer, or a `bool`'s value.
        static bool _is_test(_state_t *state, uint32_t depth)
        {
            bool varying = false;
            _write(state, "(");
            if (_enums_here(state) && _below(state, 2) == 0)
            {
                uint32_t enumeration = _below(state, state->enumerations.count);
                const _enumeration_t enumerated = state->enumerations.data[enumeration];
                varying = _enum_value(state, enumeration, depth);
                _write(state, " is ");
                uint32_t first = _below(state, enumerated.case_count);
                _write_pattern(state, enumerated, first);
                if (_below(state, 3) == 0)
                {
                    // Another case, so the alternative adds a value (005/04 R15).
                    _write(state, " | ");
                    _write_pattern(state, enumerated, (first + 1 + _below(state, enumerated.case_count - 1)) % enumerated.case_count);
                    _count(state, construct_t::alternatives);
                }
            }
            else
            {
                type_t subject = _integer_type(state);
                varying = _expression(state, subject, depth);
                uint32_t form = _below(state, 3);
                _write(state, form == 0 ? " is 3" : (form == 1 ? " is 1 ..= 9" : " is 3 | 10 ..= 12"));
                if (form == 2)
                {
                    _count(state, construct_t::alternatives);
                }
            }
            _write(state, ")");
            _count(state, construct_t::is_test);
            return varying;
        }

        // A value of the root's enum `enumeration` (07): a case; its integer converted back, `e(U(value))`, which the
        // run checks against the cases' values, for one without payloads; a case of one with them built from
        // expressions of its fields' types (005/03 R9), two times in five, a struct's in place (AQ111, AQ112); a match
        // on an integer giving cases; or a ternary of two.
        // Whether it varies.
        static bool _enum_value(_state_t *state, uint32_t enumeration, uint32_t depth)
        {
            const _enumeration_t enumerated = state->enumerations.data[enumeration];
            uint32_t choice = depth == 0 || _spent(state) ? 0 : _below(state, 5);
            bool varying = false;
            if ((choice == 1 || choice == 4) && enumerated.payloads)
            {
                uint32_t index = _below(state, enumerated.case_count);
                _write_name(state, "e_", enumerated.number);
                _write_name(state, ".c_", enumerated.cases[index]);
                for (uint32_t field = 0; field < enumerated.field_counts[index]; field++)
                {
                    _write(state, field == 0 ? "(" : ", ");
                    varying = _in_place(state, enumerated.fields[index][field], depth - 1) || varying;
                    _write(state, field + 1 == enumerated.field_counts[index] ? ")" : "");
                }
                _count(state, construct_t::case_value);
                return varying;
            }
            switch (choice)
            {
            case 1:
                _write_name(state, "e_", enumerated.number);
                _write(state, "(");
                _write(state, _type_name(state, enumerated.underlying));
                _write(state, "(");
                varying = _enum_value(state, enumeration, depth - 1);
                _write(state, "))");
                _count(state, construct_t::enum_conversion);
                return varying;
            case 2:
            {
                // A match of an integer's small values to cases, its `_` the last case.
                type_t subject = _integer_type(state);
                _write(state, "(match (");
                varying = _expression(state, subject, depth - 1);
                _write(state, ") {");
                state->indent++;
                uint32_t arms = 1 + _below(state, enumerated.case_count);
                for (uint32_t index = 0; index + 1 < arms; index++)
                {
                    _arm_line(state);
                    _write_unsigned(state, index);
                    _write(state, " => ");
                    _write_case(state, enumerated, _below(state, enumerated.case_count));
                }
                _arm_line(state);
                _write(state, "_ => ");
                _write_case(state, enumerated, _below(state, enumerated.case_count));
                state->indent--;
                _arm_line(state);
                _write(state, "})");
                _count(state, construct_t::match_expression);
                return varying;
            }
            case 3:
                if (_has(state, FEATURE_TERNARY))
                {
                    _write(state, "(if ");
                    varying = _expression(state, ir::TYPE_BOOL, depth - 1);
                    _write(state, " then ");
                    varying = _enum_value(state, enumeration, depth - 1) || varying;
                    _write(state, " else ");
                    varying = _enum_value(state, enumeration, depth - 1) || varying;
                    _write(state, ")");
                    _count(state, construct_t::ternary);
                    return varying;
                }
                break;
            default:
                break;
            }
            _write_case(state, enumerated, _below(state, enumerated.case_count));
            return false;
        }

        // An expression of `type` made from the root's enums, or a match, where they may be written: an enum's integer,
        // by its conversion or its plain method when `type` is its underlying type; a comparison or an `is` for a
        // `bool`; a match giving `type` from its arms. False when none was written.
        static bool _enum_or_match(_state_t *state, type_t type, uint32_t depth, bool *varying)
        {
            uint32_t first = _here(state);
            bool boolean = ir::same(type, ir::TYPE_BOOL);
            uint32_t enumeration = UINT32_MAX;
            for (uint32_t index = 0; _enums_here(state) && index < state->enumerations.count; index++)
            {
                if (ir::same(state->enumerations.data[index].underlying, type) && _below(state, 2) == 0)
                {
                    enumeration = index;
                }
            }
            if (enumeration != UINT32_MAX && _below(state, 2) == 0)
            {
                bool method = state->enumerations.data[enumeration].payloads || _below(state, 3) == 0;
                if (method)
                {
                    _write(state, "(");
                    *varying = _enum_value(state, enumeration, depth - 1);
                    _write(state, ").weight()");
                    _count(state, construct_t::enum_method_call);
                }
                else
                {
                    _write(state, _type_name(state, type));
                    _write(state, "(");
                    *varying = _enum_value(state, enumeration, depth - 1);
                    _write(state, ")");
                    _count(state, construct_t::enum_conversion);
                }
            }
            else if (boolean && (_enums_here(state) || _matches_here(state)) && _below(state, 2) == 0)
            {
                if (_enums_here(state) && _below(state, 2) == 0)
                {
                    uint32_t compared = _below(state, state->enumerations.count);
                    _write(state, "(");
                    *varying = _enum_value(state, compared, depth - 1);
                    _write(state, _below(state, 2) == 0 ? " == " : " != ");
                    *varying = _enum_value(state, compared, depth - 1) || *varying;
                    _write(state, ")");
                    _count(state, construct_t::enum_comparison);
                }
                else
                {
                    *varying = _is_test(state, depth - 1);
                }
            }
            else if (_matches_here(state) || _enums_here(state))
            {
                _write(state, "(");
                *varying = _match(state, {.statement = false, .type = type, .depth = depth - 1}, depth - 1);
                _write(state, ")");
                _count(state, construct_t::match_expression);
            }
            else
            {
                return false;
            }
            _record(state, first, range_kind_t::expression, type);
            return true;
        }

        // ---- optionals (plans/005-data 04 R10) ----------------------------------------------------------------------

        // Whether optionals may be written where the generator is: anywhere but a twin, whose side program has none.
        static bool _optionals_here(const _state_t *state)
        {
            return _has(state, FEATURE_OPTIONALS) && state->twin == _twin_mode_t::none;
        }

        // `?T`, or `??T`, as written.
        static void _write_optional_type(_state_t *state, type_t type, uint32_t levels)
        {
            for (uint32_t level = 0; level < levels; level++)
            {
                _write(state, "?");
            }
            _write_type(state, type);
        }

        // An expression of `type` built in place, as a case's payload field or a wrapping's value: for a struct, one
        // time in two a call of a function giving one where there is one, so a call's struct result is copied into a
        // field (AQ112), which `_expression` draws too seldom. Whether it varies.
        static bool _in_place(_state_t *state, type_t type, uint32_t depth)
        {
            if (_is_structure(type) && !_spent(state) && !state->options.literal_leaves && _has(state, FEATURE_CALLS) && _below(state, 2) == 0 && _call(state, type, depth > 0 ? depth : 1))
            {
                return true;
            }
            return _expression(state, type, depth);
        }

        // An expression of `?T` (08), T a scalar or one of the root's structs: a `checked_*` of an integer type's
        // values, a `checked_convert[T]` of another numeric type's, a ternary whose other arm is a `T` wrapped, `?T{}`,
        // or, one time in eight, a nested one's value taken back by `??`. Whether it may vary.
        static bool _optional_expression(_state_t *state, type_t type, uint32_t depth)
        {
            uint32_t first = _here(state);
            _count(state, construct_t::optional_value);
            bool integer = ir::is_integer(type) && !_is_structure(type);
            uint32_t pick = depth == 0 || _spent(state) ? 7 : _below(state, 8);
            bool varying = false;
            if (pick < 4 && integer)
            {
                // Never trapping, so no guard is needed: `none` where the operation would trap.
                static const char *const NAMES[] = {"checked_add(", "checked_sub(", "checked_mul(", "checked_neg("};
                _write(state, NAMES[pick]);
                varying = _expression(state, type, depth - 1);
                if (pick < 3)
                {
                    _write(state, ", ");
                    varying = _expression(state, type, depth - 1) || varying;
                }
                _write(state, ")");
            }
            else if (pick == 4 && integer)
            {
                type_t from = _type(state, false);
                _write(state, "checked_convert[");
                _write(state, _type_name(state, type));
                _write(state, "](");
                varying = _expression(state, from, depth - 1);
                _write(state, ")");
            }
            else if (pick == 5 && depth > 1)
            {
                // `??T`'s first arm, so the other wraps into it, then its value taken back.
                _write(state, "((if ");
                varying = _expression(state, ir::TYPE_BOOL, depth - 1);
                _write(state, " then ");
                _write_optional_type(state, type, 2);
                _write(state, "{} else ");
                varying = _optional_expression(state, type, depth - 2) || varying;
                _write(state, ") ?? ");
                _write_optional_type(state, type, 1);
                _write(state, "{})");
                _count(state, construct_t::nested_optional);
            }
            else if (pick < 7)
            {
                // `?T{}` the first optional arm, so the other, a `T`, wraps (R2).
                bool empty_first = _below(state, 2) == 0;
                _write(state, "(if ");
                varying = _expression(state, ir::TYPE_BOOL, depth - 1);
                _write(state, " then ");
                if (empty_first)
                {
                    _write_optional_type(state, type, 1);
                    _write(state, "{} else ");
                    varying = _in_place(state, type, depth - 1) || varying;
                }
                else
                {
                    varying = _in_place(state, type, depth - 1) || varying;
                    _write(state, " else ");
                    _write_optional_type(state, type, 1);
                    _write(state, "{}");
                }
                _write(state, ")");
            }
            else
            {
                _write_optional_type(state, type, 1);
                _write(state, "{}");
            }
            PYCO_SCRIPT_UNUSED(first);
            return varying;
        }

        // A plain method of one of the root's structs drawn before, of one result of `type`, none of its other
        // parameters `&mutable`, for `?.`; or a mutable one, its receiver `&mutable` alone, of no result or one scalar:
        // none when there is no such method (UINT32_MAX).
        static uint32_t _optional_method(_state_t *state, type_t structure, type_t type, bool mutating)
        {
            uint32_t found = UINT32_MAX;
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                const _function_t &function = state->functions.data[index];
                bool earlier = state->current == UINT32_MAX || function.number < state->functions.data[state->current].number;
                if (!function.method || !earlier || function.module != state->module || !ir::same(function.parameters[0], structure))
                {
                    continue;
                }
                bool plain = true;
                for (uint32_t parameter = 1; parameter < function.parameter_count; parameter++)
                {
                    plain = plain && function.modes[parameter] != _mode_t::mutable_reference;
                }
                bool receiver_mutable = function.modes[0] == _mode_t::mutable_reference;
                bool fits = mutating ? receiver_mutable && (function.result_count == 0 || (function.result_count == 1 && !_is_structure(function.results[0])))
                                     : !receiver_mutable && function.result_count == 1 && ir::same(function.results[0], type);
                if (plain && fits && _below(state, ++count) == 0)
                {
                    found = index;
                }
            }
            return found;
        }

        // A field of a struct of the root's of `type`, its first field's index: a struct and a field of it (UINT32_MAX
        // for none).
        static bool _field_of_type(_state_t *state, type_t type, type_t *structure, uint32_t *field)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->structures.count; index++)
            {
                const _structure_t &row = state->structures.data[index];
                for (uint32_t at = 0; at < row.field_count; at++)
                {
                    if (ir::same(row.fields[at], type) && _below(state, ++count) == 0)
                    {
                        *structure = {ir::TYPE_COUNT + index};
                        *field = at;
                    }
                }
            }
            return count > 0;
        }

        // An expression of `type`, a scalar, from an optional (08): `o ?? e` or a chain of them; `must` of one sure to
        // hold a value, a `checked_*` that can't overflow, or planted on `?T{}`; a `?.` of a field or a plain method of
        // a struct's optional, then `??`; an enum's optional by `checked_convert[E]`, its value then its integer; the
        // root's `try` function's call; or, for a `bool`, two optionals compared or one with `none`. Whether it varies:
        // a `??` as its first operand does, since a constant one holding a value folds it whatever its fallback, so a
        // float production over it would be taken back (E0309); a call always does.
        static bool _unwrapped(_state_t *state, type_t type, uint32_t depth)
        {
            uint32_t first = _here(state);
            bool varying = false;
            bool integer = ir::is_integer(type);
            uint32_t pick = _below(state, 8);
            type_t structure = {};
            uint32_t field = 0;
            uint32_t enumeration = UINT32_MAX;
            for (uint32_t index = 0; pick == 5 && _enums_here(state) && index < state->enumerations.count; index++)
            {
                const _enumeration_t &row = state->enumerations.data[index];
                enumeration = !row.payloads && ir::same(row.underlying, type) && _below(state, 2) == 0 ? index : enumeration;
            }
            if (pick == 3 && integer)
            {
                if (_has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
                {
                    _write(state, "must(");
                    _write_optional_type(state, type, 1);
                    _write(state, "{})");
                    state->program->planted[static_cast<uint32_t>(trap_t::none_unwrapped)]++;
                }
                else
                {
                    // `+ 0`, `* 1` and a conversion to its own type never overflow.
                    uint32_t form = _below(state, 3);
                    _write(state, form == 0 ? "must(checked_add(" : (form == 1 ? "must(checked_mul(" : "must(checked_convert["));
                    if (form == 2)
                    {
                        _write(state, _type_name(state, type));
                        _write(state, "](");
                    }
                    varying = _expression(state, type, depth - 1);
                    if (form < 2)
                    {
                        _write(state, ", ");
                        _write(state, _type_name(state, type));
                        _write(state, form == 0 ? "(0)" : "(1)");
                    }
                    _write(state, "))");
                }
                _count(state, construct_t::must_call);
            }
            else if (pick == 4 && _structures_here(state) && _field_of_type(state, type, &structure, &field))
            {
                const _structure_t &row = _structure_of(state, structure);
                uint32_t method = _optional_method(state, structure, type, false);
                _write(state, "((");
                varying = _optional_expression(state, structure, depth - 1);
                _write(state, ")?.");
                if (method != UINT32_MAX && _below(state, 2) == 0)
                {
                    const _function_t function = state->functions.data[method];
                    _note_callee(state, function);
                    _write_name(state, "f_", function.number);
                    _method_arguments(state, function, depth - 1);
                    _count(state, construct_t::method_call);
                }
                else
                {
                    _write_name(state, "a_", row.field_numbers[field]);
                }
                _write(state, " ?? ");
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                _write(state, ")");
                _count(state, construct_t::optional_step);
                _count(state, construct_t::fallback);
            }
            else if (pick == 5 && enumeration != UINT32_MAX)
            {
                const _enumeration_t row = state->enumerations.data[enumeration];
                _write(state, _type_name(state, type));
                _write(state, "(checked_convert[");
                _write_name(state, "e_", row.number);
                _write(state, "](");
                varying = _expression(state, type, depth - 1);
                _write(state, ") ?? ");
                _write_case(state, row, _below(state, row.case_count));
                _write(state, ")");
                _count(state, construct_t::optional_value);
                _count(state, construct_t::fallback);
                _count(state, construct_t::enum_conversion);
            }
            else if (pick == 6 && state->counted_number != 0 && state->module == 0 && ir::same(type, ir::TYPE_INT32) && _below(state, 2) == 0)
            {
                // AQ152's constants, read through their function's int.
                _write(state, "f_");
                _write_unsigned(state, state->counted_number);
                _write(state, "(");
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                _write(state, ")");
                varying = true;
                _count(state, construct_t::counted_constant);
            }
            else if ((pick == 6 || (pick == 7 && !ir::same(type, ir::TYPE_BOOL))) && state->try_number != 0 && state->module == 0 && ir::same(type, state->try_type))
            {
                _write(state, "(");
                _write_name(state, "f_", state->try_number);
                _write(state, "(");
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                _write(state, ", ");
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                _write(state, ") ?? ");
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                varying = true;
                _write(state, ")");
                _count(state, construct_t::try_call);
                _count(state, construct_t::fallback);
            }
            else if (pick == 7 && ir::same(type, ir::TYPE_BOOL))
            {
                type_t compared = _type(state, true);
                _write(state, "(");
                varying = _optional_expression(state, compared, depth - 1);
                _write(state, _below(state, 2) == 0 ? " == " : " != ");
                if (_below(state, 3) == 0)
                {
                    _write(state, "none");
                }
                else
                {
                    varying = _optional_expression(state, compared, depth - 1) || varying;
                }
                _write(state, ")");
                _count(state, construct_t::optional_comparison);
            }
            else
            {
                _write(state, "(");
                uint32_t links = 1 + _below(state, 2);
                for (uint32_t link = 0; link < links; link++)
                {
                    bool link_varies = _optional_expression(state, type, depth - 1);
                    varying = link == 0 ? link_varies : varying;
                    _write(state, " ?? ");
                }
                PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                _write(state, ")");
                _count(state, construct_t::fallback);
            }
            _record(state, first, range_kind_t::expression, type);
            return varying;
        }

        // ---- results (plans/005-data 04 R10) ------------------------------------------------------------------------

        // Whether the root's result functions may be called where the generator is: in the root, outside a twin.
        static bool _results_here(const _state_t *state)
        {
            return _has(state, FEATURE_RESULTS) && state->twin == _twin_mode_t::none && state->module == 0 && state->result_number != 0;
        }

        // A call of the root's function returning `T or E`, or with `pair` its `(T, T) or E`'s, on two expressions.
        static void _result_call(_state_t *state, bool pair, uint32_t depth)
        {
            _write_name(state, "f_", pair ? state->pair_number : state->result_number);
            _write(state, "(");
            PYCO_SCRIPT_UNUSED(_expression(state, state->result_type, depth));
            _write(state, ", ");
            PYCO_SCRIPT_UNUSED(_expression(state, state->result_type, depth));
            _write(state, ")");
        }

        // A call sure to succeed, `f(k, 0)` for a `k` of 0 to 9, or with `failing` one sure to fail, `f(0, 1)`.
        static void _sure_call(_state_t *state, bool pair, bool failing)
        {
            const char *name = _type_name(state, state->result_type);
            _write_name(state, "f_", pair ? state->pair_number : state->result_number);
            _write(state, "(");
            _write(state, name);
            _write(state, "(");
            _write_unsigned(state, failing ? 0 : _below(state, 10));
            _write(state, "), ");
            _write(state, name);
            _write(state, failing ? "(1))" : "(0))");
        }

        // An expression of `type` from the root's result function (08, R3): `f(a, b) ?? c`; `must` of a call sure to
        // succeed, or planted on one sure to fail; a `match` of its cases, the error's matched in turn; or, for a
        // `bool`, `is` of a case, or two calls compared (R6). A call always varies.
        static bool _result_value(_state_t *state, type_t type, uint32_t depth)
        {
            uint32_t first = _here(state);
            if (ir::same(type, ir::TYPE_BOOL))
            {
                _write(state, "(");
                _result_call(state, false, depth - 1);
                if (_below(state, 2) == 0)
                {
                    _write(state, _below(state, 2) == 0 ? " is .failed(_)" : " is .ok(_)");
                    _count(state, construct_t::is_test);
                }
                else
                {
                    _write(state, _below(state, 2) == 0 ? " == " : " != ");
                    _result_call(state, false, depth - 1);
                }
                _write(state, ")");
            }
            else
            {
                uint32_t pick = _below(state, 3);
                if (pick == 0)
                {
                    _write(state, "(");
                    _result_call(state, false, depth - 1);
                    _write(state, " ?? ");
                    PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                    _write(state, ")");
                    _count(state, construct_t::fallback);
                }
                else if (pick == 1)
                {
                    bool planted = _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
                    _write(state, "must(");
                    _sure_call(state, false, planted);
                    _write(state, ")");
                    state->program->planted[static_cast<uint32_t>(trap_t::failure_unwrapped)] += planted ? 1 : 0;
                    _count(state, construct_t::must_call);
                }
                else
                {
                    // Its bindings read in place, as an enum's match's are.
                    uint32_t value = _name(state);
                    uint32_t error = _name(state);
                    uint32_t code = _name(state);
                    _write(state, "(match ");
                    _result_call(state, false, depth - 1);
                    _write(state, " {");
                    state->indent++;
                    _arm_line(state);
                    _write(state, ".ok(");
                    _write_name(state, "b_", value);
                    _write(state, ") => ");
                    _write_name(state, "b_", value);
                    _arm_line(state);
                    _write(state, ".failed(");
                    _write_name(state, "b_", error);
                    _write(state, ") => match ");
                    _write_name(state, "b_", error);
                    _write(state, " {");
                    state->indent++;
                    _arm_line(state);
                    _write(state, ".low => ");
                    PYCO_SCRIPT_UNUSED(_expression(state, type, depth - 1));
                    _arm_line(state);
                    _write(state, ".high(");
                    _write_name(state, "b_", code);
                    _write(state, ") => ");
                    _write_name(state, "b_", code);
                    state->indent--;
                    _arm_line(state);
                    _write(state, "}");
                    state->indent--;
                    _arm_line(state);
                    _write(state, "})");
                    _count(state, construct_t::match_expression);
                    _count(state, construct_t::binding);
                }
            }
            _count(state, construct_t::result_value);
            _record(state, first, range_kind_t::expression, type);
            return true;
        }

        // ---- strings (plans/005-data 05) ---------------------------------------------------------------------------

        // Whether strings may be written where the generator is: anywhere but a twin, whose side programs hold none.
        static bool _strings_here(const _state_t *state)
        {
            return _has(state, FEATURE_STRINGS) && state->twin == _twin_mode_t::none;
        }

        // The literals a string expression draws: empty, ASCII, and characters of two and three bytes.
        static const char *const _TEXTS[] = {"\"\"", "\"a\"", "\"xyz\"", "\"\xc3\xa9\"", "\"a\xe2\x82\xac\x62\"", "\"h\xc3\xa9llo\""};

        static void _string_literal(_state_t *state)
        {
            _write(state, _TEXTS[_below(state, PYCO_SCRIPT_COUNT_OF(_TEXTS))]);
        }

        // An interpolated string (005/05 R7, R25): one or two values between literal pieces, each a local of a scalar
        // or a struct type, or a typed literal of one, which makes the whole a constant the checker folds when every
        // value is one; an integer's or a float's with a specifier of its type's half the time. True when it reads a
        // local.
        static bool _interpolation(_state_t *state)
        {
            static const char *const PIECES[] = {"", "a", "x = ", " ", "h\xc3\xa9"};
            static const char *const INTEGER_SPECIFIERS[] = {":5", ":05", ":x", ":b", ":08x", ":0"};
            static const char *const FLOAT_SPECIFIERS[] = {":.2", ":e", ":8.3", ":.0", ":012.3e", ":3"};
            bool varying = false;
            _write(state, "\"");
            uint32_t parts = 1 + _below(state, 2);
            for (uint32_t part = 0; part < parts; part++)
            {
                _write(state, PIECES[_below(state, PYCO_SCRIPT_COUNT_OF(PIECES))]);
                _write(state, "{");
                type_t type = _structures_here(state) && _below(state, 4) == 0 ? _structure_type(state) : _type(state, true);
                _variable_t variable = {};
                if (_below(state, 3) != 0 && _pick_variable(state, type, false, &variable))
                {
                    _write_name(state, "v_", variable.number);
                    varying = true;
                }
                else
                {
                    _literal(state, type);
                }
                // A specifier its type suits (10's table): none for a bool or a struct.
                if (!_is_structure(type) && !ir::same(type, ir::TYPE_BOOL) && _below(state, 2) == 0)
                {
                    _write(state, ir::is_float(type) ? FLOAT_SPECIFIERS[_below(state, PYCO_SCRIPT_COUNT_OF(FLOAT_SPECIFIERS))] : INTEGER_SPECIFIERS[_below(state, PYCO_SCRIPT_COUNT_OF(INTEGER_SPECIFIERS))]);
                }
                _write(state, "}");
            }
            _write(state, PIECES[_below(state, PYCO_SCRIPT_COUNT_OF(PIECES))]);
            _write(state, "\"");
            _count(state, construct_t::string_interpolation);
            return varying;
        }

        // A call of 22's `strings` (005-data 10 R8): a string from a literal or a local, by one of 10-1's functions,
        // its count, width or fill drawn near its edges; with FEATURE_TRAPS, one time in four, a count below zero or a
        // fill that is no scalar value, so a trap is one of a program's outcomes. `repeat` takes a literal alone, so no
        // loop grows a string but by a literal's length. True when it reads a local.
        static bool _strings_call(_state_t *state)
        {
            static const char *const COUNTS[] = {"0", "1", "2", "3"};
            static const char *const WIDTHS[] = {"-2", "0", "3", "6"};
            static const char *const FILLS[] = {"' '", "'0'", "0x20AC"};
            static const char *const SEPARATORS[] = {"\"\"", "\",\"", "\", \""};
            _count(state, construct_t::strings_call);
            bool traps = _has(state, FEATURE_TRAPS) && _below(state, 4) == 0;
            uint32_t function = _below(state, 7);
            _variable_t variable = {};
            bool local = function != 2 && _pick_variable(state, _STRING, false, &variable) && _below(state, 2) == 0;
            static const char *const OPENINGS[] = {"strings.to_upper(", "strings.to_lower(", "strings.repeat(", "strings.join([", "strings.pad_left(", "strings.pad_right(", "(strings.from_bytes(strings.to_bytes("};
            _write(state, OPENINGS[function]);
            if (local)
            {
                _write_name(state, "v_", variable.number);
            }
            else
            {
                _string_literal(state);
            }
            switch (function)
            {
            case 2:
                _write(state, ", ");
                _write(state, traps ? "-1" : COUNTS[_below(state, PYCO_SCRIPT_COUNT_OF(COUNTS))]);
                _write(state, ")");
                break;
            case 3:
                _write(state, ", \"x\"], ");
                _write(state, SEPARATORS[_below(state, PYCO_SCRIPT_COUNT_OF(SEPARATORS))]);
                _write(state, ")");
                break;
            case 4:
            case 5:
                _write(state, ", ");
                _write(state, WIDTHS[_below(state, PYCO_SCRIPT_COUNT_OF(WIDTHS))]);
                _write(state, ", ");
                _write(state, traps ? "0xD800" : FILLS[_below(state, PYCO_SCRIPT_COUNT_OF(FILLS))]);
                _write(state, ")");
                break;
            case 6:
                _write(state, ")) ?? \"\")");
                break;
            default:
                _write(state, ")");
                break;
            }
            return local;
        }

        // A string: a literal, a string local, one joined with a literal on either side, or a slice of one, its whole
        // or empty at its start, or one time in six an interpolation; true when it reads a local. Never two locals
        // joined, so no string grows but by a literal. One time in sixteen, in the root's file outside a twin, a call
        // of 22's `strings` (its import is the root's alone, and a call in a constant expression is M4b's, V15).
        static bool _string_expression(_state_t *state)
        {
            if (_below(state, 6) == 0)
            {
                return _interpolation(state);
            }
            if (_has(state, FEATURE_STRINGS) && state->module == 0 && state->twin == _twin_mode_t::none && _below(state, 16) == 0)
            {
                return _strings_call(state);
            }
            // A string trimmed (05-2), one time in sixteen: a literal with blanks, or a local.
            if (_below(state, 16) == 0)
            {
                static const char *const BLANKS[] = {"\" a \"", "\"\\t\\n x\\r\"", "\"  \"", "\"b\""};
                _variable_t trimmed = {};
                bool local = _pick_variable(state, _STRING, false, &trimmed) && _below(state, 2) == 0;
                _write(state, "(");
                if (local)
                {
                    _write_name(state, "v_", trimmed.number);
                }
                else
                {
                    _write(state, BLANKS[_below(state, PYCO_SCRIPT_COUNT_OF(BLANKS))]);
                }
                _write(state, ").trim()");
                _count(state, construct_t::string_method);
                return local;
            }
            _variable_t variable = {};
            if (!_pick_variable(state, _STRING, false, &variable) || _below(state, 4) == 0)
            {
                _string_literal(state);
                return false;
            }
            uint32_t pick = _below(state, 4);
            if (pick == 0)
            {
                _write_name(state, "v_", variable.number);
            }
            else if (pick == 1)
            {
                bool first = _below(state, 2) == 0;
                _write(state, "(");
                if (first)
                {
                    _write_name(state, "v_", variable.number);
                    _write(state, " + ");
                    _string_literal(state);
                }
                else
                {
                    _string_literal(state);
                    _write(state, " + ");
                    _write_name(state, "v_", variable.number);
                }
                _write(state, ")");
                _count(state, construct_t::string_join);
            }
            else if (pick == 3 && _below(state, 2) == 0)
            {
                // `v[int(0) ..= int(n) - int(n) - int(1)]` of its length, empty by R24, its -1 made at run time, since
                // a constant bound is folded before the VM's compare: a signed bound read as unsigned traps there
                // (005/06-2a, DB8).
                _write_name(state, "v_", variable.number);
                _write(state, "[int(0) ..= ");
                for (uint32_t part = 0; part < 2; part++)
                {
                    _write(state, "int(");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()) - ");
                }
                _write(state, "int(1)]");
                _count(state, construct_t::string_slice);
                _count(state, construct_t::typed_slice_bounds);
            }
            else
            {
                // `v[0 ..< v.length()]`, or `v[0 ..< 0]`, at offsets every string has.
                _write_name(state, "v_", variable.number);
                _write(state, "[0 ..< ");
                if (pick == 2)
                {
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()");
                }
                else
                {
                    _write(state, "0");
                }
                _write(state, "]");
                _count(state, construct_t::string_slice);
            }
            return true;
        }

        // One to three of the literals, distinct, each an arm's or an alternative's, the first arm two joined by `|`
        // when there are three: what a string `match` or `is` tests (005/05 R23).
        static void _string_patterns(_state_t *state, bool arms, uint32_t *values)
        {
            uint32_t order[PYCO_SCRIPT_COUNT_OF(_TEXTS)] = {};
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_TEXTS); index++)
            {
                uint32_t other = _below(state, index + 1);
                order[index] = order[other];
                order[other] = index;
            }
            uint32_t count = 1 + _below(state, 3);
            for (uint32_t index = 0; index < count; index++)
            {
                bool joined = count == 3 && index == 1;
                if (arms && !joined)
                {
                    if (index > 0)
                    {
                        _write(state, " => ");
                        _write_unsigned(state, (*values)++);
                    }
                    _arm_line(state);
                }
                else if (index > 0)
                {
                    _write(state, " | ");
                }
                _write(state, _TEXTS[order[index]]);
            }
            if (arms)
            {
                _write(state, " => ");
                _write_unsigned(state, (*values)++);
            }
        }

        // An `int` or a `bool` read from strings: a length, a byte guarded by the length, or one planted past it or a
        // slice planted inside a character; or two strings ordered or compared; or a string's `match` giving an `int`
        // or its `is` (R23). True when it reads a local.
        static bool _string_value(_state_t *state, type_t type)
        {
            uint32_t first = _here(state);
            bool varying = false;
            if (ir::same(type, ir::TYPE_BOOL) && _below(state, 3) == 0)
            {
                _write(state, "(");
                varying = _string_expression(state);
                _write(state, " is ");
                _string_patterns(state, false, nullptr);
                _write(state, ")");
                _count(state, construct_t::string_match);
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            if (!ir::same(type, ir::TYPE_BOOL) && _below(state, 4) == 0)
            {
                _write(state, "(match (");
                varying = _string_expression(state);
                _write(state, ") {");
                state->indent++;
                uint32_t values = 0;
                _string_patterns(state, true, &values);
                _arm_line(state);
                // Its last arm typed, so the match is an `int` whatever its context would give untyped arms: a
                // conversion's argument gives them the conversion's type (found at 05-2: E0301 beside an `int`).
                _write(state, "_ => int(");
                _write_unsigned(state, values);
                _write(state, ")");
                state->indent--;
                _arm_line(state);
                _write(state, "})");
                _count(state, construct_t::string_match);
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            // 10's methods (05-2), one time in four: a search's `bool`, or `find`'s offset with -1 for none; one time
            // in three where optionals are, through `?.` on a `?string`, the string or none by two strings' equality,
            // its result then `?? false` or `?? -1` (AQ142).
            if (_below(state, 4) == 0)
            {
                static const char *const SEARCHES[] = {".contains(", ".starts_with(", ".ends_with("};
                bool search = ir::same(type, ir::TYPE_BOOL);
                bool stepped = _optionals_here(state) && _below(state, 3) == 0;
                _write(state, "((");
                if (stepped)
                {
                    _write(state, "(if ");
                    varying = _string_expression(state);
                    _write(state, " == ");
                    varying = _string_expression(state) || varying;
                    _write(state, " then ?string{} else ");
                    varying = _string_expression(state) || varying;
                    _write(state, "))?");
                    _count(state, construct_t::optional_step);
                }
                else
                {
                    varying = _string_expression(state);
                    _write(state, ")");
                }
                _write(state, search ? SEARCHES[_below(state, PYCO_SCRIPT_COUNT_OF(SEARCHES))] : ".find(");
                _string_expression(state);
                _write(state, search ? (stepped ? ") ?? false)" : "))") : ") ?? -1)");
                _count(state, construct_t::string_method);
                _record(state, first, range_kind_t::expression, type);
                // A method's call is no constant in a body, a step's through an empty optional too (18, AQ244).
                return true;
            }
            if (ir::same(type, ir::TYPE_BOOL))
            {
                static const char *const ORDERS[] = {" < ", " <= ", " == ", " != ", " > ", " >= "};
                _write(state, "(");
                varying = _string_expression(state);
                _write(state, ORDERS[_below(state, PYCO_SCRIPT_COUNT_OF(ORDERS))]);
                varying = _string_expression(state) || varying;
                _write(state, ")");
                _count(state, construct_t::string_comparison);
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            _variable_t variable = {};
            bool held = _pick_variable(state, _STRING, false, &variable);
            uint32_t pick = _below(state, 3);
            bool planted = _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
            if (planted && held)
            {
                // Past the string, or ending inside "é"'s two bytes.
                if (_below(state, 2) == 0)
                {
                    _write(state, "int(");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".byte(");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()))");
                    state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
                }
                else
                {
                    _write(state, "(\"\xc3\xa9\")[0 ..< 1].length()");
                    state->program->planted[static_cast<uint32_t>(trap_t::string_boundary)]++;
                }
                varying = true;
            }
            else if (pick < 2 || !held)
            {
                // A method's call, `length()` among them, is no constant in a body (18, AQ244).
                _write(state, "(");
                _string_expression(state);
                _write(state, ").length()");
                varying = true;
            }
            else
            {
                _write(state, "(if ");
                _write_name(state, "v_", variable.number);
                _write(state, ".length() > 0 then int(");
                _write_name(state, "v_", variable.number);
                _write(state, ".byte(0)) else 0)");
                varying = true;
            }
            _count(state, construct_t::string_read);
            _record(state, first, range_kind_t::expression, type);
            return varying;
        }

        static void _loop_body(_state_t *state, uint32_t depth, uint32_t label, uint32_t counter, uint32_t bound);
        static uint32_t _label(_state_t *state);

        // A string's statement: a local declared, a literal appended, a local assigned a string, or, not too deep, its
        // characters walked by `for`, with their offsets at a rate, the body a loop's.
        static void _string_statement(_state_t *state, uint32_t depth)
        {
            _variable_t variable = {};
            bool held = _pick_variable(state, _STRING, true, &variable);
            // With a local held: a walk 3 times in 6, so string loops are met (005/06-2a: at 1 in 4, seeds 103 and
            // 108 wrote 7 in 400 programs), the others 1 each.
            uint32_t pick = held ? _below(state, 6) : 0;
            pick = pick > 3 ? 3 : pick;
            bool deep = depth >= state->options.statement_depth || _spent(state);
            if (pick == 3 && (deep || !_has(state, FEATURE_LOOPS) || state->in_defer))
            {
                pick = 1;
            }
            if (pick == 0)
            {
                // Declared after its value, which may not read it.
                uint32_t number = state->next_name + 1;
                _write_name(state, "v_", number);
                _write(state, " := ");
                state->next_name++;
                _string_expression(state);
                _declare_as(state, number, _STRING);
                return;
            }
            if (pick == 1)
            {
                _write_name(state, "v_", variable.number);
                _write(state, " += ");
                _string_literal(state);
                _count(state, construct_t::string_append);
                return;
            }
            if (pick == 2)
            {
                _write_name(state, "v_", variable.number);
                _write(state, " = ");
                _string_expression(state);
                return;
            }
            _variable_t walked = {};
            PYCO_SCRIPT_UNUSED(_pick_variable(state, _STRING, false, &walked));
            uint32_t label = _label(state);
            uint32_t marked = state->scope.count;
            bool offsets = _below(state, 3) == 0;
            _write(state, "for ");
            if (offsets)
            {
                _write_name(state, "v_", _declare(state, ir::TYPE_INT32, false));
                _write(state, ", ");
            }
            _write_name(state, "v_", _declare(state, ir::TYPE_INT32, false));
            _write(state, " in ");
            _write_name(state, "v_", walked.number);
            _write(state, " ");
            _count(state, construct_t::string_loop);
            _loop_body(state, depth, label, 0, 0);
            state->scope.count = marked;
        }

        // An element's index `at`, wherever the root's result functions are (005/11 R3, from one time in two), a
        // `match` on a result call whose every arm binds a payload and gives `at`, by `at + (b - b)`, which no value
        // overflows: so a path
        // written through, a store's target or a `&mutable` argument's, holds bindings inside its index (AQ245). One
        // in four wrote 4 to 8 in 400 programs, and seed 12707034999430308501 none, failing the census (005/08-1).
        static void _bound_index(_state_t *state, uint32_t at)
        {
            if (!_results_here(state) || _spent(state))
            {
                _write_unsigned(state, at);
                return;
            }
            uint32_t value = _name(state);
            uint32_t error = _name(state);
            uint32_t code = _name(state);
            _write(state, "(match ");
            _result_call(state, false, 1);
            _write(state, " {");
            state->indent++;
            _arm_line(state);
            _write(state, ".ok(");
            _write_name(state, "b_", value);
            _write(state, ") => ");
            _write_unsigned(state, at);
            _write_name(state, " + (b_", value);
            _write_name(state, " - b_", value);
            _write(state, ")");
            _arm_line(state);
            _write(state, ".failed(");
            _write_name(state, "b_", error);
            _write(state, ") => match ");
            _write_name(state, "b_", error);
            _write(state, " {");
            state->indent++;
            _arm_line(state);
            _write(state, ".low => ");
            _write_unsigned(state, at);
            _arm_line(state);
            _write(state, ".high(");
            _write_name(state, "b_", code);
            _write(state, ") => ");
            _write_unsigned(state, at);
            _write_name(state, " + (b_", code);
            _write_name(state, " - b_", code);
            _write(state, ")");
            state->indent--;
            _arm_line(state);
            _write(state, "}");
            state->indent--;
            _arm_line(state);
            _write(state, "})");
            _count(state, construct_t::bound_index);
        }

        // ---- arrays (plans/005-data 06-1) --------------------------------------------------------------------------

        // Whether arrays may be written where the generator is: anywhere but a twin, whose side programs hold none.
        static bool _arrays_here(const _state_t *state)
        {
            return _has(state, FEATURE_ARRAYS) && state->twin == _twin_mode_t::none;
        }

        // Whether the holder may be written where the generator is: where arrays are, in the root's file.
        static bool _holder_here(const _state_t *state)
        {
            return _arrays_here(state) && state->module == 0 && state->holder_number != 0;
        }

        // An array type to write here: `[]int` or `[][]int`, `[]string` where strings are, `[]s_N` where structs are,
        // `[]h_N` where the holder is.
        static type_t _array_type(_state_t *state)
        {
            type_t choices[5] = {_ARRAY_INT, _ARRAY_GRID, {}, {}, {}};
            uint32_t count = 2;
            if (_strings_here(state))
            {
                choices[count++] = _ARRAY_STRING;
            }
            if (_structures_here(state))
            {
                choices[count++] = {_ARRAY_STRUCTS + (_structure_type(state)._value - ir::TYPE_COUNT)};
            }
            if (_holder_here(state))
            {
                choices[count++] = _ARRAY_HOLDERS;
            }
            return choices[_below(state, count)];
        }

        static bool _array_expression(_state_t *state, type_t type);
        static bool _holder_expression(_state_t *state);

        // The array type here whose element is `element`, as `_array_type` may draw it; false when none is.
        static bool _array_holding(_state_t *state, type_t element, type_t *array)
        {
            type_t choices[4] = {_ARRAY_INT, _ARRAY_GRID, _ARRAY_STRING, _ARRAY_HOLDERS};
            bool allowed[4] = {true, true, _strings_here(state), _holder_here(state)};
            for (uint32_t choice = 0; choice < 4; choice++)
            {
                if (allowed[choice] && ir::same(_element_of(choices[choice]), element))
                {
                    *array = choices[choice];
                    return true;
                }
            }
            type_t structures = {_ARRAY_STRUCTS + (element._value - ir::TYPE_COUNT)};
            if (_structures_here(state) && element._value >= ir::TYPE_COUNT && ir::same(_element_of(structures), element) && _is_array(structures))
            {
                *array = structures;
                return true;
            }
            return false;
        }

        // An assignable array local in scope, picked at random; false when there is none.
        static bool _held_array(_state_t *state, _variable_t *picked)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                count += _is_array(state->scope.data[index].type) && state->scope.data[index].assignable ? 1 : 0;
            }
            uint32_t chosen = count > 0 ? _below(state, count) : 0;
            for (uint32_t index = 0; index < state->scope.count && count > 0; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                if (_is_array(variable.type) && variable.assignable && chosen-- == 0)
                {
                    *picked = variable;
                    return true;
                }
            }
            return false;
        }

        // An element's value, as its own productions write one: an `int` leaf, a string, an `[]int`, the holder or a
        // struct.
        static bool _element_expression(_state_t *state, type_t element)
        {
            if (ir::same(element, _STRING))
            {
                return _string_expression(state);
            }
            if (ir::same(element, _HOLDER))
            {
                return _holder_expression(state);
            }
            if (_is_array(element))
            {
                return _array_expression(state, element);
            }
            if (_is_structure(element))
            {
                return _structure_expression(state, element, 0);
            }
            return _expression(state, element, 0);
        }

        // An array of `type`: a literal of one to three elements, `[]T{}`, a local's copy, a slice of a local within
        // its length, or a `[]string` split from a string, by a separator made at run time and empty where traps are
        // planted. True when it reads a local.
        static bool _array_expression(_state_t *state, type_t type)
        {
            _variable_t variable = {};
            bool held = !state->options.literal_leaves && _pick_variable(state, type, false, &variable);
            bool strings = ir::same(type, _ARRAY_STRING);
            uint32_t pick = _below(state, strings ? 6 : 5);
            if (pick == 5)
            {
                static const char *const SEPARATORS[] = {"\",\"", "\"a\"", "\"\xc3\xa9\""};
                _write(state, "(");
                bool varying = _string_expression(state);
                _write(state, ").split(");
                if (_has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
                {
                    _write(state, "\"x\"[0 ..< 0]"); // empty, and no constant, so it traps where it runs
                    state->program->planted[static_cast<uint32_t>(trap_t::empty_separator)]++;
                }
                else
                {
                    _write(state, SEPARATORS[_below(state, PYCO_SCRIPT_COUNT_OF(SEPARATORS))]);
                }
                _write(state, ")");
                _count(state, construct_t::array_split);
                return varying;
            }
            if (pick == 3 && held)
            {
                _write_name(state, "v_", variable.number);
                return true;
            }
            if (pick == 4 && held)
            {
                _write_name(state, "v_", variable.number);
                if (_below(state, 3) != 0)
                {
                    // R24: bounds of a drawn integer type, compared in full in it: empty; the whole; `..=`'s all-ones
                    // last, empty in a signed type and past the end in an unsigned one; in a 64-bit type, a last past
                    // 2^32, past the end however it might be cut; and a first at the length, empty. The two past the
                    // end are traps, planted whenever they are drawn where traps are planted, so the unsigned compare
                    // and the full 64 bits are met (005/06-2a: drawn by the trap's chance as well, the generator's
                    // column caught neither DB3 nor DB4). The empty ones, a signed -1 and a first at the length, are
                    // seen with no trap: a signed bound read as unsigned would trap there. Drawn two times in three
                    // of a held array's slices (005/06-2a: at one in two, the column's 500 programs drew 11).
                    type_t bound = _integer_type(state);
                    const char *name = _type_name(state, bound);
                    uint32_t form = _below(state, 5);
                    bool traps = _has(state, FEATURE_TRAPS);
                    bool sixty_four = ir::bit_width(bound) == 64;
                    // A signed type's 64-bit form, which needs 64 bits, is its -1 instead, so the generator's column
                    // meets the empty slice a signed bound read as unsigned would trap on (005/06-2a, DB8: at one form
                    // in five, 500 programs drew about one).
                    form = form == 3 && !sixty_four && ir::is_signed(bound) ? 2 : form;
                    _write(state, "[");
                    _write(state, name);
                    if (form == 4)
                    {
                        _write(state, "(");
                        _write_name(state, "v_", variable.number);
                        _write(state, ".length()) ..< ");
                        _write(state, name);
                        _write(state, "(");
                        _write_name(state, "v_", variable.number);
                        _write(state, ".length())]");
                        _count(state, construct_t::typed_slice_bounds);
                        _count(state, construct_t::array_slice);
                        return true;
                    }
                    _write(state, "(0) ");
                    if (form == 0)
                    {
                        _write(state, "..< ");
                        _write(state, name);
                        _write(state, "(0)]");
                    }
                    else if (form == 2 && ir::is_signed(bound))
                    {
                        // -1 made at run time, `T(n) - T(n) - T(1)` of the array's length, since a constant bound is
                        // folded before the VM's compare (005/06-2a: as `T(-1)`, the column missed DB8).
                        _write(state, "..= ");
                        for (uint32_t part = 0; part < 2; part++)
                        {
                            _write(state, name);
                            _write(state, "(");
                            _write_name(state, "v_", variable.number);
                            _write(state, ".length()) - ");
                        }
                        _write(state, name);
                        _write(state, "(1)]");
                    }
                    else if (form == 2 && traps)
                    {
                        static const char *const ALL_ONES[] = {"255", "65535", "4294967295", "18446744073709551615"};
                        uint32_t width = ir::bit_width(bound);
                        _write(state, "..= ");
                        _write(state, name);
                        _write(state, "(");
                        _write(state, ALL_ONES[width == 8 ? 0 : width == 16 ? 1 : width == 32 ? 2 : 3]);
                        _write(state, ")]");
                        state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
                    }
                    else if (form == 3 && sixty_four && traps)
                    {
                        _write(state, "..< ");
                        _write(state, name);
                        _write(state, "(4294967296)]");
                        state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
                    }
                    else
                    {
                        _write(state, "..< ");
                        _write(state, name);
                        _write(state, "(");
                        _write_name(state, "v_", variable.number);
                        _write(state, ".length())]");
                    }
                    _count(state, construct_t::typed_slice_bounds);
                }
                else if (_below(state, 2) == 0)
                {
                    _write(state, "[0 ..< 0]");
                }
                else
                {
                    _write(state, "[0 ..< ");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()]");
                }
                _count(state, construct_t::array_slice);
                return true;
            }
            _count(state, construct_t::array_literal);
            if (pick == 2)
            {
                _write_type(state, type);
                _write(state, "{}");
                return false;
            }
            bool varying = false;
            _write(state, "[");
            uint32_t count = 1 + _below(state, 3);
            for (uint32_t index = 0; index < count; index++)
            {
                _write(state, index == 0 ? "" : ", ");
                varying = _element_expression(state, _element_of(type)) || varying;
            }
            _write(state, "]");
            return varying;
        }

        // The holder's fields (005/06-1b): `h_N :: struct { a_I []int, a_G [][]int, a_M ?[]int }`, the first given a
        // constant default one time in three, the last with FEATURE_OPTIONALS alone.
        static void _write_holder(_state_t *state)
        {
            if (!_has(state, FEATURE_ARRAYS))
            {
                return;
            }
            state->holder_number = _name(state);
            state->holder_fields[0] = _name(state);
            state->holder_fields[1] = _name(state);
            state->holder_fields[2] = _has(state, FEATURE_OPTIONALS) ? _name(state) : 0;
            static const char *const TYPES[3] = {" []int", " [][]int", " ?[]int"};
            _write_name(state, "h_", state->holder_number);
            _write(state, " :: struct {");
            for (uint32_t field = 0; field < 3 && state->holder_fields[field] != 0; field++)
            {
                _write(state, field > 0 ? ", " : " ");
                _write_name(state, "a_", state->holder_fields[field]);
                _write(state, TYPES[field]);
                _write(state, field == 0 && _below(state, 3) == 0 ? " = [7, 8]" : "");
            }
            _write(state, " }\n\n");
        }

        // The tree (06 R25), with FEATURE_ARRAYS and FEATURE_STRUCTS: `t_N :: struct { v int, kids []t_N }`, a struct
        // holding an array of itself, kept out of the structs the other productions walk, so only `_tree_statement`
        // writes it; outside the budget, as the wide family is.
        static void _write_tree(_state_t *state)
        {
            state->tree_number = 0;
            if (!_has(state, FEATURE_ARRAYS) || !_has(state, FEATURE_STRUCTS))
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            state->tree_number = _name(state);
            _write_name(state, "t_", state->tree_number);
            _write_name(state, " :: struct { v int, kids []t_", state->tree_number);
            _write(state, " }\n\n");
            state->unbudgeted += state->out.bytes.count - before;
        }

        // The counter (AQ260), with FEATURE_MAPS and FEATURE_STRUCTS: `k_N :: struct { m [int: int] }`, a map in a
        // struct, and its mutable methods, each writing `this.m`: an insert (`put`), a binding's write or the `else`'s
        // insert (`bump`), `contains` and the value read back (`tally`), a reference walk then an insert (`shift`), a
        // removal then an insert (`drop`), and an insert after a `&` binding's block, its read returned (`peek`). Kept
        // out of the structs the other productions walk, so only `_counter_statement` writes it; outside the budget, as
        // the tree is.
        static void _write_counter(_state_t *state)
        {
            state->counter_number = 0;
            if (!_has(state, FEATURE_MAPS) || !_has(state, FEATURE_STRUCTS))
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            state->counter_number = _name(state);
            static const char *const METHODS[] = {
                ".put :: mutable function(key int, value int) {\n    this.m[key] = value\n}\n\n",
                ".bump :: mutable function(key int, value int) {\n    if &mutable held := this.m[key] {\n        held = held ^ value\n    } else {\n"
                "        this.m[key] = value\n    }\n}\n\n",
                ".tally :: mutable function(key int, value int) {\n    if this.m.contains(key) {\n        this.m[key] = (this.m[key] ?? 0) ^ value\n"
                "    } else {\n        this.m[key] = value\n    }\n}\n\n",
                ".shift :: mutable function(key int, value int) {\n    for k, &mutable held in this.m {\n        held = held ^ k\n    }\n"
                "    this.m[key] = value\n}\n\n",
                ".drop :: mutable function(key int, value int) {\n    _ = this.m.remove(key)\n    this.m[key ^ value] = value\n}\n\n",
                ".peek :: mutable function(key int, value int) int {\n    seen := 0\n    if &held := this.m[key] {\n        seen = held\n    }\n"
                "    this.m[key] = (this.m[key] ?? 0) ^ value\n    return seen\n}\n\n",
            };
            _write_name(state, "k_", state->counter_number);
            _write(state, " :: struct { m [int: int] }\n\n");
            for (const char *method : METHODS)
            {
                _write_name(state, "k_", state->counter_number);
                _write(state, method);
            }
            state->unbudgeted += state->out.bytes.count - before;
        }

        // The span family (005/07 R11, R23), with FEATURE_ARRAYS: `p_N` folds a `&` span of ints, its length, its
        // elements and its text's length by `^`; `p_N_fill` writes each element of a `&mutable` one, then its first
        // from its last; `p_N_part` passes a part of its `&mutable` span on to `p_N_fill`, its first element to
        // `p_N_bump` by `&mutable` and its last to `p_N_peek` by `&`, then reads it whole and compares it with itself.
        // Only `_span_statement` calls them; outside the budget, as the counter is.
        static void _write_spans(_state_t *state)
        {
            state->span_number = 0;
            if (!_has(state, FEATURE_ARRAYS))
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            state->span_number = _name(state);
            _write_name(state, "p_", state->span_number);
            _write(state, " :: function(&values span[int]) int {\n    total := values.length()\n    for value in values {\n        total = total ^ value\n    }\n"
                          "    return total ^ \"{values}\".length()\n}\n\n");
            _write_name(state, "p_", state->span_number);
            _write(state, "_fill :: function(&mutable values span[int], seed int) {\n    for &mutable item in values {\n        item = item ^ seed\n    }\n"
                          "    if values.length() > 0 {\n        values[0] = values[values.length() - 1] ^ seed\n    }\n}\n\n");
            // A scalar element passed on by `&mutable` and by `&` (AQ267: each was an array's row over the span).
            _write_name(state, "p_", state->span_number);
            _write(state, "_bump :: function(&mutable item int, seed int) {\n    item = item ^ seed\n}\n\n");
            _write_name(state, "p_", state->span_number);
            _write(state, "_peek :: function(&item int) int {\n    return item\n}\n\n");
            _write_name(state, "p_", state->span_number);
            _write(state, "_part :: function(&mutable values span[int], seed int) int {\n    if values.length() > 1 {\n        ");
            _write_name(state, "p_", state->span_number);
            _write(state, "_fill(&mutable values[1 ..< values.length()], seed)\n    }\n    if values.length() > 0 {\n        ");
            _write_name(state, "p_", state->span_number);
            _write(state, "_bump(&mutable values[0], seed)\n        return ");
            _write_name(state, "p_", state->span_number);
            _write(state, "(values) ^ ");
            _write_name(state, "p_", state->span_number);
            _write(state, "_peek(values[values.length() - 1])\n    }\n    return ");
            _write_name(state, "p_", state->span_number);
            _write(state, "(values) ^ (if values == values then 1 else 0)\n}\n\n");
            state->unbudgeted += state->out.bytes.count - before;
        }

        // The vector family (005/08 Q14), with FEATURE_VECTORS: `g_N` takes two `vecN` and a `float` through every
        // operator and scalar form, `min`, `max`, `abs` and `clamp` (a constant's splat among them, R23), a swizzle
        // read and one written whole and compound, a struct's field in an array and a map's values; `g_N_cells`
        // likewise over `ivecM`, `%` and `/` by its second vector, and a map keyed by vectors (09). Each folds what it
        // made into an `int` by `^`, a float's by its bits, so the engines are compared on bits, never text. Each
        // also clamps `c` by a name and a call that changes `c` (`g_N_bump`, `g_N_lift`), so a vector argument must be
        // read before a later argument's call, by 04's order (AQ281), and writes an element's vector field by a value
        // read from the same array (AQ282). Only `_vector_statement` calls them; outside the budget, as the span
        // family is.
        static void _write_vector_type(_state_t *state, bool integer, uint32_t length)
        {
            _write(state, integer ? "ivec" : "vec");
            _write_unsigned(state, length);
        }

        // The family's quaternions and matrices (08-2), `g_N_turns` over a `quat` pair and a `matK` with its `vecK`, K
        // `matrix_size`, folded into an `int` by bits as the vector functions are; `g_N_spin` a distinct `quat` and
        // `g_N_frame` a struct of both.
        static void _write_turns(_state_t *state)
        {
            const char *matrix = state->matrix_size == 4 ? "mat4" : "mat3";
            const char *other = state->matrix_size == 4 ? "mat3" : "mat4";
            const char *vector = state->matrix_size == 4 ? "vec4" : "vec3";
            _write_name(state, "g_", state->vector_number);
            _write(state, "_spin :: distinct quat\n\n");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_frame :: struct { turn quat, frame ");
            _write(state, matrix);
            _write(state, " }\n\n");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_turns :: function(q quat, r quat, m ");
            _write(state, matrix);
            _write(state, ", v ");
            _write(state, vector);
            _write(state, ", s float) int {\n    t := q + r * s - q / 2.0\n    t = -t + s * r\n    u := q * r\n    p := u * vec3(v.x, v.y, s)\n"
                          "    t.xy = vec2(s, 1.0)\n    t.zw += vec2(s)\n    w := t.wzyx\n    n := m * m + m * s - m / 2.0\n    n = -n + s * m\n    k := n * v\n"
                          "    n.c1 = n * n.c1\n    n.c0.x += s\n    o := n * m\n    back := ");
            _write(state, matrix);
            _write(state, "(");
            _write(state, other);
            _write(state, "(n))\n    spun := ");
            _write_name(state, "g_", state->vector_number);
            // A literal of each by some of its components, their values known only as it runs, the others the
            // identity's (AQ666), and one that reads the place it is written to.
            _write(state, "_spin(t) * s\n    plain := quat{}\n    part := quat { .z = u.x, .x = s }\n    part = quat { .y = part.x, .x = part.z }\n    sides := ");
            _write(state, matrix);
            _write(state, " { .c1 = k }\n    frames := [");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_frame { .turn = t, .frame = n }, ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_frame{}]\n    frames[1].turn = frames[1].turn * u\n    frames[1].frame.c1 += k\n    keyed := [1: t]\n    keyed[2] = u\n"
                          "    return bit_cast[int](t.x) ^ bit_cast[int](u.w) ^ bit_cast[int](p.y) ^ bit_cast[int](w.x) ^ bit_cast[int](k.x) ^ bit_cast[int](n.c1.y) ^ bit_cast[int](back.c0.x) ^ "
                          "bit_cast[int](quat(spun).z) ^ bit_cast[int](frames[1].turn.x) ^ bit_cast[int](frames[1].frame.c1.x) ^ bit_cast[int]((keyed[2] ?? plain).w) ^ "
                          "(if t == u then 1 else 0) ^ (if n != m then 2 else 0) ^ bit_cast[int](frames[0].frame.c2.z) ^ bit_cast[int](o.c2.x) ^ "
                          "bit_cast[int](part.y) ^ bit_cast[int](part.w) ^ bit_cast[int](sides.c1.x) ^ bit_cast[int](sides.c2.z)\n}\n\n");
        }

        static void _write_vectors(_state_t *state)
        {
            state->vector_number = 0;
            if (!_has(state, FEATURE_VECTORS))
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            state->vector_number = _name(state);
            state->vector_length = 2 + _below(state, 3);
            state->cell_length = 2 + _below(state, 3);
            state->matrix_size = state->vector_length == 4 ? 4 : 3;
            static const char *const REVERSED[5] = {"", "", "yx", "zyx", "wzyx"};
            static const char *const WRITTEN[5] = {"", "", "yx", "zx", "wy"};
            uint32_t n = state->vector_length;
            uint32_t m = state->cell_length;
            // A vector held where its layout is a constant's, an optional's or a payload's (005/11 R2): a module
            // constant of each kind of vector, and an enum whose case holds both.
            bool constants = _has(state, FEATURE_CONSTANTS);
            if (constants)
            {
                static const char *const PLACES[5] = {"", "", "(1.5, -2.0)", "(1.5, -2.0, 0.25)", "(1.5, -2.0, 0.25, 3.0)"};
                static const char *const CELLS[5] = {"", "", "(3, -4)", "(3, -4, 5)", "(3, -4, 5, -6)"};
                _write_name(state, "G_", state->vector_number);
                _write(state, "_AT :: ");
                _write_vector_type(state, false, n);
                _write(state, PLACES[n]);
                _write_name(state, "\nG_", state->vector_number);
                _write(state, "_CELL :: ");
                _write_vector_type(state, true, m);
                _write(state, CELLS[m]);
                _write(state, "\n\n");
            }
            if (_has(state, FEATURE_ENUMS))
            {
                _write_name(state, "g_", state->vector_number);
                _write(state, "_held :: enum { nothing, at(place ");
                _write_vector_type(state, false, n);
                _write(state, ", cell ");
                _write_vector_type(state, true, m);
                _write(state, ") }\n\n");
            }
            // The struct both hold vectors in.
            _write_name(state, "g_", state->vector_number);
            _write(state, "_body :: struct { at ");
            _write_vector_type(state, false, n);
            _write(state, ", cell ");
            _write_vector_type(state, true, m);
            _write(state, ", tag int }\n\n");
            // A call that changes its argument's variable, one of each kind (AQ281).
            _write_name(state, "g_", state->vector_number);
            _write(state, "_bump :: function(&mutable value ");
            _write_vector_type(state, false, n);
            _write(state, ") ");
            _write_vector_type(state, false, n);
            _write(state, " {\n    value = value + ");
            _write_vector_type(state, false, n);
            _write(state, "(1.0)\n    return value * 2.0\n}\n\n");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_lift :: function(&mutable value ");
            _write_vector_type(state, true, m);
            _write(state, ") ");
            _write_vector_type(state, true, m);
            _write(state, " {\n    value = value + ");
            _write_vector_type(state, true, m);
            _write(state, "(1)\n    return value * 2\n}\n\n");
            _write_turns(state);
            // A distinct type over each vector, made and read through a selector at once (AQ294).
            _write_name(state, "g_", state->vector_number);
            _write(state, "_way :: distinct ");
            _write_vector_type(state, false, n);
            _write(state, "\n\n");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_spot :: distinct ");
            _write_vector_type(state, true, m);
            _write(state, "\n\n");
            // The float function.
            _write_name(state, "g_", state->vector_number);
            _write(state, " :: function(a ");
            _write_vector_type(state, false, n);
            _write(state, ", b ");
            _write_vector_type(state, false, n);
            _write(state, ", s float) int {\n    c := a + b * s - a / 2.0\n    c = -c + s * b\n    d := abs(min(c, b)) + max(a, 0.5)\n"
                          "    e := clamp(c, 0.0, 1.0)\n    f := clamp(c, min(a, b), max(a, b))\n    h := clamp(c, e, ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_bump(&mutable c))\n    w := c.");
            _write(state, REVERSED[n]);
            _write(state, "\n    c.");
            _write(state, WRITTEN[n]);
            _write(state, " = w.yx + vec2(1.0, 2.0)\n    c.");
            _write(state, WRITTEN[n]);
            _write(state, " += vec2(s)\n    c.x *= 2.0\n    items := [");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_body { .at = c, .tag = 1 }, ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_body { .at = d }]\n    items[1].at += e\n    items[1].at += items[0].at\n    items.push(");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_body { .at = f })\n    places := [1: c]\n    places[2] = w\n    total := items.length()\n"
                          "    for item in items {\n        total = total ^ bit_cast[int](item.at.x) ^ bit_cast[int](item.at.y) ^ item.tag\n    }\n");
            // The operations no other line writes (005/11 R2): `*` and `/` of two vectors and a scalar's `/` by one,
            // each divisor kept from zero; then the result held in an optional, a payload and beside the constant.
            _write(state, "    x := a * b + a / (abs(b) + ");
            _write_vector_type(state, false, n);
            _write(state, "(1.0)) + s / (abs(a) + ");
            _write_vector_type(state, false, n);
            _write(state, "(1.0))\n    total = total ^ bit_cast[int](x.y)\n");
            if (_has(state, FEATURE_OPTIONALS))
            {
                _write(state, "    maybe := ?");
                _write_vector_type(state, false, n);
                _write(state, "{}\n    if s > 1.0 {\n        maybe = x\n    }\n    total = total ^ bit_cast[int]((maybe ?? ");
                if (constants)
                {
                    _write_name(state, "G_", state->vector_number);
                    _write(state, "_AT");
                }
                else
                {
                    _write(state, "a");
                }
                _write(state, ").x)\n");
            }
            if (_has(state, FEATURE_ENUMS))
            {
                _write_name(state, "    held := g_", state->vector_number);
                _write(state, "_held.at(x, ");
                _write_vector_type(state, true, m);
                _write(state, "(1))\n    match held {\n        .at(place, cell) => total = total ^ bit_cast[int](place.y) ^ cell.x\n        .nothing => total = total ^ 1\n    }\n");
            }
            if (constants)
            {
                _write_name(state, "    total = total ^ bit_cast[int]((x + G_", state->vector_number);
                _write(state, "_AT).x)\n");
            }
            // Its quaternions and matrix from its own values (08-2), so the family draws nothing more.
            _write(state, "    q := quat(vec3(a.x, a.y, s), b.x)\n    r := quat(vec3(b.y, s, c.x), d.y)\n");
            // 21's `math` on its vectors and quaternions (005/09 Q15), each shape once: every component-wise function,
            // a scalar standing for a vector where U3 allows it, `cross` of a `vec3`, the three that give a `float`,
            // and a `quat`'s `mix`, `dot` and `normalize`; folded into `total` by their bits.
            if (_has(state, FEATURE_MATH))
            {
                _write(state, "    mv := math.floor(c) + math.ceil(c) + math.trunc(c) + math.round(c) + math.fract(c) + math.sign(c) + math.sqrt(abs(c)) + math.radians(c)\n"
                              "    mv += math.degrees(c) + math.mod(c, b) + math.mod(c, 2.0) + math.step(b, c) + math.step(0.5, c) + math.mix(a, b, c) + math.mix(a, b, s)\n"
                              "    mv += math.smoothstep(a, b, c) + math.smoothstep(0.0, 1.0, c) + math.normalize(c)\n");
                _write(state, n == 3 ? "    mv += math.cross(a, b)\n" : "");
                _write(state, "    mq := math.normalize(math.mix(q, r, s))\n    ms := math.dot(a, b) + math.length(c) + math.distance(a, b) + math.dot(q, r)\n"
                              "    total = total ^ bit_cast[int](mv.x) ^ bit_cast[int](mv.y) ^ bit_cast[int](ms) ^ bit_cast[int](mq.w)\n");
                _count(state, construct_t::vector_call);
            }
            _write(state, state->matrix_size == 4 ? "    v := vec4(a.x, b.y, s, c.y)\n    m := mat4(v, v * 2.0, v + vec4(1.0), -v)\n"
                                                  : "    v := vec3(a.x, b.y, s)\n    m := mat3(v, v * 2.0, v + vec3(1.0))\n");
            // 21's matrices' and quaternions' functions (005/09-4, R26), each once on the family's matrix and
            // quaternions: transpose, determinant and inverse of `m`; rotation of its size; translation, scaling and
            // rotation as a `mat4` and rotation3 as a `mat3` whatever the size; a `quat`'s inverse, conjugate,
            // quat_axis_angle and slerp; folded into `total` by their bits.
            if (_has(state, FEATURE_MATH))
            {
                _write(state, "    mm := math.transpose(m) + math.inverse(m) * math.determinant(m)\n");
                _write(state, state->matrix_size == 4 ? "    mm += math.rotation(q)\n" : "    mm += math.rotation3(q)\n");
                _write(state, "    mt := math.translation(vec3(v.x, v.y, s)) * math.scaling(vec3(s, v.y, 1.0)) + math.rotation(r)\n    m3 := math.rotation3(r)\n"
                              "    mp := math.inverse(q) * math.conjugate(r) + math.quat_axis_angle(vec3(v.x, s, 1.0), s) + math.slerp(q, r, s)\n"
                              "    total = total ^ bit_cast[int](mm.c0.x) ^ bit_cast[int](mt.c3.x) ^ bit_cast[int](m3.c1.y) ^ bit_cast[int](mp.w)\n");
            }
            // Each construction read through a selector before it is held (AQ294): a conversion, a built-in's result,
            // a swizzle of one, a conversion to the integer vector of `e` and the distinct type's. `e` is within 0..1
            // unless `c` holds a NaN, which the drawn magnitudes can make (`b * s` an infinity, then `-inf + inf`), and
            // `clamp` keeps: the conversion then traps with conversion_out_of_range, unplanted, alike in every engine,
            // as the oracle allows (seed 20261027, input 235).
            _write(state, "    read := bit_cast[int](");
            _write_vector_type(state, false, n);
            _write(state, "(c).x) ^ bit_cast[int](min(a, b).y) ^ bit_cast[int](clamp(c, 0.0, 1.0).yx.x) ^ ");
            _write_vector_type(state, true, n);
            _write(state, "(e).y ^ bit_cast[int](");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_way(a).y)\n");
            _write(state, "    return total ^ bit_cast[int]((places[2] ?? e).y) ^ (if c == d then 1 else 0) ^ (if e != f then 2 else 0) ^ bit_cast[int](w.x) ^ bit_cast[int](h.y) ^ read ^ ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_turns(q, r, m, v, s)\n}\n\n");
            // The integer function: its operands small, so nothing overflows; `b` the divisor its caller guards.
            _write_name(state, "g_", state->vector_number);
            _write(state, "_cells :: function(a ");
            _write_vector_type(state, true, m);
            _write(state, ", b ");
            _write_vector_type(state, true, m);
            _write(state, ", s int) int {\n    c := a * b + ");
            _write_vector_type(state, true, m);
            _write(state, "(s) - a % b\n    d := c / b\n    c = -c + s * b\n    c -= abs(min(c, a))\n    e := clamp(c, -5, 5)\n    h := clamp(c, e, ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_lift(&mutable c))\n    w := c.");
            _write(state, REVERSED[m]);
            _write(state, "\n    c.");
            _write(state, WRITTEN[m]);
            _write(state, " = w.yx + ivec2(1, 2)\n    c.");
            _write(state, WRITTEN[m]);
            _write(state, " += ivec2(s)\n    y := c / (s | 1) + (s | 1) / b + c % (s | 1) + (s | 1) % b\n");
            if (constants)
            {
                _write_name(state, "    y += G_", state->vector_number);
                _write(state, "_CELL\n");
            }
            _write(state, "    seen := [");
            _write_vector_type(state, true, m);
            _write(state, ": int]{}\n    seen[c] = 1\n    seen[d] = 2\n    seen[e] = 3\n    _ = seen.remove(w)\n    bodies := [");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_body { .cell = c }]\n    bodies[0].cell += d\n    bodies[0].cell += bodies[0].cell\n    total := seen.length() ^ (seen[c] ?? 7) ^ (if c == d then 1 else 0) ^ y.x\n"
                          "    for key, value in seen {\n        total = total ^ key.x ^ value\n    }\n"
                          "    return total ^ bodies[0].cell.y ^ w.x ^ e.x ^ h.y ^ abs(min(c, a)).x ^ max(c, e).yx.y ^ ");
            // Each construction read through a selector before it is held (AQ294), as the float function's.
            _write_vector_type(state, true, m);
            _write(state, "(s).y ^ bit_cast[int](");
            _write_vector_type(state, false, m);
            _write(state, "(e).x) ^ ");
            _write_name(state, "g_", state->vector_number);
            _write(state, "_spot(d).x\n}\n\n");
            state->unbudgeted += state->out.bytes.count - before;
        }

        // The reach family (005/11 R2): what no other production writes, each part a function of its own that folds
        // what it made into an `int`, written at the root where its features are and called only by
        // `_reach_statement`, outside the budget as the vector family is. Its values come from the call's drawn
        // arguments, so the conversions and the maps' keys are a run's, never constants the optimizer folds.
        // - `r_N_maps(s)`, with FEATURE_MAPS and FEATURE_ARRAYS: a map of maps and an array of maps, a map keyed by
        //   `bool` and one by `r_N_kind`, `keys()` and `values()` walked, and `for k, &mutable list in m` over a map
        //   of arrays (map_value_element_mutable);
        // - `r_N_floats(x, y)`, with FEATURE_FLOATS, FEATURE_OPTIONALS and FEATURE_ARRAYS: `checked_convert` and
        //   `saturating_convert` to every integer width from three `float32` and three `float64` values read from
        //   arrays, each masked to 0..127 before `int(...)`;
        // - `r_N_fixed(s)`, with FEATURE_ARRAYS and FEATURE_STRUCTS: a `[260]int` of one constant (fixed_fill's
        //   scalar source), a `[3]r_N_pair`'s element passed `&mutable` and `&` and a method's receiver, and a scalar
        //   array's `insert` its guard holds for;
        // - `r_N_values(s)`, with FEATURE_STRUCTS and FEATURE_CONSTANTS or FEATURE_METHODS: a module constant of
        //   `r_N_pair` and of `r_N_kind`, a method called on a method call's result, and `this.sum()` calling
        //   `this.grown(...)` and `this.part()`; and the forms R3 found thin on a seed whose programs held few
        //   structs with methods: a field passed `&mutable`, a mutable method called, and through `?.` on an
        //   optional, and a float field made NaN;
        // - `r_N_math(x, y)`, with FEATURE_MATH and FEATURE_FLOATS: 21's every function of floats, once on the
        //   `float32` and once on the `float64` (R3), counted as the program's operations, as a production's are.
        constexpr uint32_t _REACH_MAPS = 1u << 0;
        constexpr uint32_t _REACH_FLOATS = 1u << 1;
        constexpr uint32_t _REACH_FIXED = 1u << 2;
        constexpr uint32_t _REACH_VALUES = 1u << 3;
        constexpr uint32_t _REACH_MATH = 1u << 4;
        constexpr uint32_t _REACH_NARROW = 1u << 5;
        constexpr uint32_t _REACH_TEXT = 1u << 6;
        constexpr uint32_t _REACH_FUNCTIONS = 1u << 7;
        constexpr uint32_t _REACH_INTERFACES = 1u << 8;
        constexpr uint32_t _REACH_GENERICS = 1u << 9;
        // The function values' parts beyond `r_N_through`'s own (006/01 Q11, AQ400), each drawn on its own where its
        // features are, so the family's shapes vary: captures of a string parameter, an array local and, with maps, a
        // map local; a struct local captured and `this` in a method; an inline function inside an inline function,
        // capturing through both; a scalar `&mutable` parameter in a function type, written back through the value;
        // `sort_by` with a string key; and a value that gives a struct, held by a declaration, by an assignment and by
        // a `return` (AQ545).
        constexpr uint32_t _REACH_FN_COUNTED = 1u << 16;
        constexpr uint32_t _REACH_FN_STRUCT = 1u << 17;
        constexpr uint32_t _REACH_FN_NESTED = 1u << 18;
        constexpr uint32_t _REACH_FN_WRITE_BACK = 1u << 19;
        constexpr uint32_t _REACH_FN_STRING_KEY = 1u << 20;
        // Set where `r_N_through` writes a fixed array's `sort_by` (AQ416), so the census counts what was written: the
        // stage's `fixed_sort_by` row, which a `[]T`'s `sort_by` (an array method row) never reaches.
        constexpr uint32_t _REACH_FN_FIXED_KEY = 1u << 21;
        constexpr uint32_t _REACH_FN_RESULT = 1u << 22;
        // `r_N_math(x, y)`'s functions, each once on a `float32` and once on a `float64` (005/11 R3): one of the
        // table's many rows each, they were the census's thinnest drawn as productions, 1 to 4 a seed.
        static const ir::opcode_t _REACH_MATH_OPERATIONS[] = {
            opcode_t::math_floor, opcode_t::math_ceil, opcode_t::math_trunc, opcode_t::math_round, opcode_t::math_sqrt, opcode_t::math_fract,
            opcode_t::math_sign, opcode_t::math_radians, opcode_t::math_degrees, opcode_t::math_sin, opcode_t::math_cos, opcode_t::math_tan,
            opcode_t::math_asin, opcode_t::math_acos, opcode_t::math_atan, opcode_t::math_exp, opcode_t::math_exp2, opcode_t::math_log,
            opcode_t::math_log2, opcode_t::math_log10, opcode_t::math_mod, opcode_t::math_step, opcode_t::math_atan2, opcode_t::math_pow,
            opcode_t::math_mix, opcode_t::math_smoothstep};

        // ---- the generics part (plans/006-abstraction 03 R10) ------------------------------------------------------

        // A kind of generic the part draws: over a constraint (its name after `T: `, `$R` the reach's prefix for an
        // interface's), its parameters, result and body, `$T` the type parameter, `$C`, `$D` and `$E` the part's drawn
        // constants; and the types it admits, each with the arguments a call gives it from `s` and the `int` its result
        // folds to (`$V`). The struct's kind writes its own text (`_write_generic_struct`).
        struct _generic_type_t
        {
            const char *type;
            const char *arguments;
            const char *fold;
        };

        struct _generic_kind_t
        {
            construct_t construct;
            const char *constraint;
            const char *signature;
            const char *body;
            _generic_type_t types[4];
            uint32_t type_count;
        };

        static const _generic_kind_t _GENERIC_KINDS[] = {
            {construct_t::generic_ordered, "ordered", "(first $T, second $T) $T", "    return if first > second then first else second\n",
             {{"int", "s & 63, (s >> 3) & 63", "$V"}, {"int8", "int8(s & 63), int8((s >> 2) & 63)", "int($V)"}, {"float", "float(s & 15) * 0.5, float((s >> 4) & 15)", "int($V)"},
              {"string", "\"{s & 7}\", \"{(s >> 3) & 7}\"", "$V.length()"}},
             4},
            {construct_t::generic_numeric, "numeric", "(first $T, second $T) $T",
             "    held := first\n    held = if first > second then $C else $D\n    return first * $T($C) + second + $T($D) + held\n",
             {{"int", "s & 3, (s >> 2) & 3", "$V"}, {"int8", "int8(s & 3), int8((s >> 2) & 3)", "int($V)"}, {"uint8", "uint8(s & 3), uint8((s >> 2) & 3)", "int($V)"},
              {"float", "float(s & 3), float((s >> 2) & 3)", "int($V)"}},
             4},
            {construct_t::generic_integer, "integer", "(first $T, second $T) $T",
             "    bits := first\n    bits = 1 << (second & 3)\n    held := [first]\n    held.push(if first > second then $C else 1 << 2)\n"
             "    return ((first ^ second) & $T($C)) | (first << 1) | (second % $T($E)) | bits | held[1]\n",
             {{"int", "s & 15, (s >> 4) & 15", "$V"}, {"int8", "int8(s & 15), int8((s >> 4) & 15)", "int($V)"}, {"uint8", "uint8(s & 15), uint8((s >> 4) & 15)", "int($V)"},
              {"uint16", "uint16(s & 15), uint16((s >> 4) & 15)", "int($V)"}},
             4},
            {construct_t::generic_comparable, "comparable", "(&values []$T, wanted $T) int",
             "    count := 0\n    for value in values {\n        if value == wanted {\n            count += 1\n        }\n    }\n    return count\n",
             {{"int", "[s & 3, 1, (s >> 2) & 3], 1", "$V"}, {"string", "[\"{s & 3}\", \"1\"], \"1\"", "$V"}, {"bool", "[(s & 1) == 0, true], true", "$V"}},
             3},
            {construct_t::generic_hashable, "hashable", "(&values []$T) int", "    seen := [$T: bool]{}\n    for value in values {\n        seen[value] = true\n    }\n    return seen.length()\n",
             {{"int", "[s & 3, 1, (s >> 2) & 3]", "$V"}, {"string", "[\"{s & 3}\", \"1\", \"{(s >> 2) & 3}\"]", "$V"}},
             2},
            {construct_t::generic_defaulted, "defaulted", "() $T", "    return $T{}\n",
             {{"int", "", "$V"}, {"string", "", "$V.length()"}, {"bool", "", "(if $V then 1 else 0)"}},
             3},
            {construct_t::generic_printable, "printable", "(value $T) string", "    return \"<{value}>\"\n",
             {{"int", "s & 63", "$V.length()"}, {"float", "float(s & 15) * 0.25", "$V.length()"}, {"string", "\"{s & 7}\"", "$V.length()"}},
             3},
            {construct_t::generic_interface, "$R_gweighted", "(&items []$T) int", "    total := 0\n    for item in items {\n        total += item.weight()\n    }\n    return total\n",
             {{"$R_gcrate", "[$R_gcrate{ .mass = s & 63 }]", "$V"}, {"$R_gsack", "[$R_gsack{ .load = s & 7, .extra = 2 }]", "$V"}},
             2},
            {construct_t::generic_struct, nullptr, nullptr, nullptr, {{"int", "s & 63", ""}, {"string", "\"{s & 7}\"", ""}, {"float", "float(s & 3)", ""}}, 3},
        };

        // `text` written with its marks filled: `$T` as `type` (itself expanded), `$R` as `r_N`, `$K` as `k`, `$V` as
        // `value`, and `$C`, `$D` and `$E` as the drawn constants.
        static void _write_expanded(_state_t *state, const char *text, uint32_t r, const char *type, uint32_t k, const char *value, const uint32_t *drawn)
        {
            for (const char *at = text; *at != 0 && state->kept; at++)
            {
                char one[2] = {*at, 0};
                if (*at != '$' || at[1] == 0)
                {
                    _write(state, one);
                    continue;
                }
                at++;
                switch (*at)
                {
                case 'T':
                    _write_expanded(state, type, r, "", k, value, drawn);
                    break;
                case 'R':
                    _write_name(state, "r_", r);
                    break;
                case 'K':
                    _write_unsigned(state, k);
                    break;
                case 'V':
                    _write(state, value);
                    break;
                case 'C':
                case 'D':
                case 'E':
                    _write_unsigned(state, drawn[*at - 'C']);
                    break;
                default:
                    _write(state, "$");
                    _write(state, one);
                    one[0] = *at;
                    _write(state, one);
                    break;
                }
            }
        }

        // An instance's name and its twin's into the program's pairs, each as `_write_expanded` writes it.
        static void _pair(_state_t *state, const char *instance, const char *twin, uint32_t r, const char *type, uint32_t k, const uint32_t *drawn)
        {
            const char *names[2] = {instance, twin};
            for (uint32_t which = 0; which < 2 && state->kept; which++)
            {
                uint32_t first = state->out.bytes.count;
                _write_expanded(state, names[which], r, type, k, "", drawn);
                for (uint32_t at = first; at < state->out.bytes.count && state->kept; at++)
                {
                    state->kept = core::push(&state->program->generic_pairs, state->out.bytes.data[at]);
                }
                state->kept = state->kept && core::push(&state->program->generic_pairs, '\0');
                state->out.bytes.count = first;
            }
        }

        // The part: one kind drawn, its generic, two or three of its types drawn in a drawn order, the twin of each
        // (`r_N_generic_K`, or `r_N_gbox_K` and its methods) written by hand, its body the generic's with the type for
        // `T`; and `r_N_generics(s)`, which calls each instance, its type arguments written, and its twin with one
        // draw, asserts their values alike and folds them in by `^`.
        static void _write_generics(_state_t *state, uint32_t r)
        {
            uint32_t kind_index = _below(state, PYCO_SCRIPT_COUNT_OF(_GENERIC_KINDS));
            const _generic_kind_t &kind = _GENERIC_KINDS[kind_index];
            state->reach_generic = kind_index;
            uint32_t drawn[3] = {1 + _below(state, 7), _below(state, 4), 1 + _below(state, 7)};
            uint32_t order[4] = {0, 1, 2, 3};
            for (uint32_t at = kind.type_count; at > 1; at--)
            {
                uint32_t other = _below(state, at);
                uint32_t held = order[at - 1];
                order[at - 1] = order[other];
                order[other] = held;
            }
            uint32_t count = kind.type_count < 3 ? kind.type_count : 2 + _below(state, 2);
            bool structure = kind.signature == nullptr;
            if (kind.construct == construct_t::generic_interface)
            {
                _write_expanded(state, "$R_gweighted :: interface {\n    weight :: function() int,\n}\n\n$R_gcrate :: struct { mass int }\n\n"
                                       "$R_gcrate.weight :: function() int {\n    return this.mass ^ $C\n}\n\n$R_gsack :: struct { load int, extra int }\n\n"
                                       "$R_gsack.weight :: function() int {\n    return this.load + this.extra\n}\n\n",
                                r, "", 0, "", drawn);
            }
            static const char STRUCT[] = " :: struct { items []$T, mark int = $C }\n\n";
            static const char PUT[] = ".put :: mutable function(item $T) {\n    this.items.push(item)\n}\n\n";
            static const char COUNT[] = ".count :: function() int {\n    return this.items.length() + this.mark\n}\n\n";
            // The generic.
            if (structure)
            {
                _write_expanded(state, "$R_gbox[T]", r, "", 0, "", drawn);
                _write_expanded(state, STRUCT, r, "T", 0, "", drawn);
                _write_expanded(state, "$R_gbox[T]", r, "", 0, "", drawn);
                _write_expanded(state, PUT, r, "T", 0, "", drawn);
                _write_expanded(state, "$R_gbox[T]", r, "", 0, "", drawn);
                _write_expanded(state, COUNT, r, "T", 0, "", drawn);
            }
            else
            {
                _write_expanded(state, "$R_generic :: function[T: ", r, "", 0, "", drawn);
                _write_expanded(state, kind.constraint, r, "", 0, "", drawn);
                _write(state, "]");
                _write_expanded(state, kind.signature, r, "T", 0, "", drawn);
                _write(state, " {\n");
                _write_expanded(state, kind.body, r, "T", 0, "", drawn);
                _write(state, "}\n\n");
            }
            // The twins.
            for (uint32_t k = 0; k < count && state->kept; k++)
            {
                const _generic_type_t &type = kind.types[order[k]];
                if (structure)
                {
                    _write_expanded(state, "$R_gbox_$K", r, "", k, "", drawn);
                    _write_expanded(state, STRUCT, r, type.type, k, "", drawn);
                    _write_expanded(state, "$R_gbox_$K", r, "", k, "", drawn);
                    _write_expanded(state, PUT, r, type.type, k, "", drawn);
                    _write_expanded(state, "$R_gbox_$K", r, "", k, "", drawn);
                    _write_expanded(state, COUNT, r, type.type, k, "", drawn);
                    _pair(state, "$R_gbox[$T]", "$R_gbox_$K", r, type.type, k, drawn);
                    _pair(state, "$R_gbox[$T].put", "$R_gbox_$K.put", r, type.type, k, drawn);
                    _pair(state, "$R_gbox[$T].count", "$R_gbox_$K.count", r, type.type, k, drawn);
                    continue;
                }
                _write_expanded(state, "$R_generic_$K :: function", r, "", k, "", drawn);
                _write_expanded(state, kind.signature, r, type.type, k, "", drawn);
                _write(state, " {\n");
                _write_expanded(state, kind.body, r, type.type, k, "", drawn);
                _write(state, "}\n\n");
                _pair(state, "$R_generic[$T]", "$R_generic_$K", r, type.type, k, drawn);
            }
            // The calls.
            _write_expanded(state, "$R_generics :: function(s int) int {\n    total := 0\n", r, "", 0, "", drawn);
            for (uint32_t k = 0; k < count && state->kept; k++)
            {
                const _generic_type_t &type = kind.types[order[k]];
                if (structure)
                {
                    _write_expanded(state, "    made_$K := $R_gbox[$T]{}\n    made_$K.put(", r, type.type, k, "", drawn);
                    _write_expanded(state, type.arguments, r, "", k, "", drawn);
                    _write_expanded(state, ")\n    twin_$K := $R_gbox_$K{}\n    twin_$K.put(", r, "", k, "", drawn);
                    _write_expanded(state, type.arguments, r, "", k, "", drawn);
                    _write_expanded(state, ")\n    assert(made_$K.count() == twin_$K.count())\n    total = total ^ made_$K.count()\n", r, "", k, "", drawn);
                    continue;
                }
                char made[16];
                snprintf(made, sizeof made, "made_%u", k);
                _write_expanded(state, "    made_$K := $R_generic[$T](", r, type.type, k, "", drawn);
                _write_expanded(state, type.arguments, r, "", k, "", drawn);
                _write_expanded(state, ")\n    twin_$K := $R_generic_$K(", r, "", k, "", drawn);
                _write_expanded(state, type.arguments, r, "", k, "", drawn);
                // The two values compared as they are, so the assertion opens with no parenthesis: AQ461's case reads
                // every `assert((` as the identity or the planted trap.
                _write_expanded(state, ")\n    assert(made_$K == twin_$K)\n    total = total ^ ", r, "", k, "", drawn);
                _write_expanded(state, type.fold, r, "", k, made, drawn);
                _write(state, "\n");
            }
            _write(state, "    return total\n}\n\n");
        }

        static void _write_reach(_state_t *state)
        {
            state->reach_number = 0;
            state->reach_parts = 0;
            state->reach_generic = 0;
            uint32_t parts = 0;
            parts |= _has(state, FEATURE_MAPS) && _has(state, FEATURE_ARRAYS) ? _REACH_MAPS : 0;
            parts |= _has(state, FEATURE_FLOATS) && _has(state, FEATURE_OPTIONALS) && _has(state, FEATURE_ARRAYS) ? _REACH_FLOATS : 0;
            parts |= _has(state, FEATURE_ARRAYS) && _has(state, FEATURE_STRUCTS) ? _REACH_FIXED : 0;
            parts |= _has(state, FEATURE_STRUCTS) && (_has(state, FEATURE_CONSTANTS) || _has(state, FEATURE_METHODS)) ? _REACH_VALUES : 0;
            parts |= _has(state, FEATURE_MATH) && _has(state, FEATURE_FLOATS) ? _REACH_MATH : 0;
            parts |= _has(state, FEATURE_OPTIONALS) && _has(state, FEATURE_ARRAYS) ? _REACH_NARROW : 0;
            parts |= _has(state, FEATURE_STRINGS) ? _REACH_TEXT : 0;
            parts |= _has(state, FEATURE_FUNCTION_VALUES) ? _REACH_FUNCTIONS : 0;
            parts |= _has(state, FEATURE_INTERFACES) ? _REACH_INTERFACES : 0;
            parts |= _has(state, FEATURE_GENERICS) ? _REACH_GENERICS : 0;
            if (parts == 0)
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            uint32_t r = _name(state);
            if ((parts & _REACH_FUNCTIONS) != 0)
            {
                bool strings = _has(state, FEATURE_STRINGS);
                parts |= strings && _below(state, 2) == 0 ? _REACH_FN_COUNTED : 0;
                parts |= strings && _has(state, FEATURE_STRUCTS) && _has(state, FEATURE_METHODS) && _below(state, 2) == 0 ? _REACH_FN_STRUCT : 0;
                parts |= _below(state, 2) == 0 ? _REACH_FN_NESTED : 0;
                parts |= _below(state, 2) == 0 ? _REACH_FN_WRITE_BACK : 0;
                parts |= strings && _below(state, 2) == 0 ? _REACH_FN_STRING_KEY : 0;
                parts |= _has(state, FEATURE_STRUCTS) && _below(state, 2) == 0 ? _REACH_FN_RESULT : 0;
            }
            state->reach_number = r;
            state->reach_parts = parts;
            bool constants = (parts & _REACH_VALUES) != 0 && _has(state, FEATURE_CONSTANTS);
            bool methods = _has(state, FEATURE_STRUCTS) && _has(state, FEATURE_METHODS);
            if ((parts & _REACH_MAPS) != 0 || constants)
            {
                _write_name(state, "r_", r);
                _write(state, "_kind :: enum { low, mid = 5, high }\n\n");
            }
            bool floats = _has(state, FEATURE_FLOATS);
            if ((parts & (_REACH_FIXED | _REACH_VALUES)) != 0)
            {
                _write_name(state, "r_", r);
                _write(state, floats ? "_pair :: struct { a int = 3, b int32, c float = 1.5 }\n\n" : "_pair :: struct { a int = 3, b int32 }\n\n");
            }
            if (constants)
            {
                _write_name(state, "R_", r);
                _write_name(state, "_PAIR :: r_", r);
                _write(state, "_pair { .a = 9, .b = int32(-2) }\n");
                _write_name(state, "R_", r);
                _write_name(state, "_KIND :: r_", r);
                _write(state, "_kind.mid\n\n");
            }
            if (methods)
            {
                _write_name(state, "r_", r);
                _write_name(state, "_pair.grown :: function(n int) r_", r);
                _write_name(state, "_pair {\n    return r_", r);
                _write(state, "_pair { .a = this.a ^ n, .b = this.b }\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_pair.part :: function() int {\n    return int(this.b)\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_pair.sum :: function() int {\n    return this.grown(2).a ^ this.part()\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_pair.bump :: mutable function(n int) {\n    this.a = this.a ^ n\n}\n\n");
            }
            if ((parts & _REACH_MAPS) != 0)
            {
                _write_name(state, "r_", r);
                // `spare` keeps three entries of forty, so `remove` compacts it and `==` walks past the dead; `few`
                // loses all it held while too small for that, so the insert that finds it full compacts it (AQ670).
                _write(state, "_maps :: function(s int) int {\n    grid := [int: [int: int]]{}\n    grid[1] = [2: s, 3: s ^ 1]\n"
                              "    inner := grid[1] ?? [int: int]{}\n    inner[4] = s ^ 5\n    grid[s & 7] = inner\n"
                              "    layers := [[1: s], [int: int]{}]\n    layers.push([s & 3: 2])\n    layers[1] = [5: 6]\n"
                              "    flags := [true: s, false: 2]\n    flags[s > 3] = 9\n");
                _write_name(state, "    kinds := [r_", r);
                _write_name(state, "_kind.low: 1, r_", r);
                _write_name(state, "_kind.high: s]\n    kinds[r_", r);
                _write(state, "_kind.mid] = 3\n    lists := [1: [s], 2: []int{}]\n    for key, &mutable list in lists {\n        list.push(key)\n    }\n"
                              "    for key, list in lists {\n        inner[key] = list.length()\n    }\n    for key, &list in lists {\n        inner[key ^ 8] = list.length()\n    }\n"
                              "    total := 0\n    for key in grid.keys() {\n        total = total ^ key\n    }\n"
                              "    for inside in grid.values() {\n        total = total ^ inside.length()\n    }\n"
                              "    for key in kinds.keys() {\n        total = total ^ int(key)\n    }\n"
                              "    for value in flags.values() {\n        total = total ^ value\n    }\n"
                              "    for layer in layers {\n        total = total ^ layer.length()\n    }\n"
                              "    spare := [1: s, 2: 3]\n    spare.clear()\n"
                              "    for step in 0 ..< 40 {\n        spare[step] = s\n        _ = spare.remove(step - 3)\n    }\n    total = total ^ (if spare == [37: s, 38: s, 39: s] then 1 else 0)\n"
                              "    few := [int: int]{}\n    for step in 0 ..< 7 {\n        few[step] = s\n    }\n    for step in 0 ..< 7 {\n        _ = few.remove(step)\n    }\n"
                              "    few[7] = s\n    few[8] = s\n    total = total ^ few.length()\n"
                              "    return total ^ (lists[1] ?? []int{}).length() ^ (grid[s & 7] ?? [int: int]{}).length() ^ (kinds[r_");
                _write_unsigned(state, r);
                _write(state, "_kind.mid] ?? 0)\n}\n\n");
            }
            if ((parts & _REACH_FLOATS) != 0)
            {
                static const char *const WIDTHS[8] = {"int8", "uint8", "int16", "uint16", "int32", "uint32", "int64", "uint64"};
                _write_name(state, "r_", r);
                _write(state, "_floats :: function(x float32, y float64) int {\n    singles := [x, x * 300.0, -x - 1.5]\n"
                              "    doubles := [y, y * 70000.0, -y - 1.5]\n    total := 0\n");
                for (uint32_t kind = 0; kind < 2; kind++)
                {
                    _write(state, kind == 0 ? "    for v in singles {\n" : "    for v in doubles {\n");
                    // Each comparison a branch fused with it (R4): `<` and `<=` jump on their true edge under `||`,
                    // `==` and `!=` on either.
                    _write(state, "        if v < 1.0 || total > 4096 {\n            total = total ^ 1\n        }\n"
                                  "        if v <= 2.0 || total > 8192 {\n            total = total ^ 2\n        }\n"
                                  "        if v == 0.5 {\n            total = total ^ 4\n        }\n"
                                  "        if v != 1.5 {\n            total = total ^ 8\n        }\n");
                    // Its bits as the unsigned integer of its width (R4: bit_cast_float32_to_uint32 was 2 of 5,000).
                    _write(state, kind == 0 ? "        total = total ^ int(bit_cast[uint32](v) & uint32(127))\n" : "        total = total ^ int(bit_cast[uint64](v) & uint64(127))\n");
                    for (uint32_t width = 0; width < 8; width++)
                    {
                        _write(state, "        total = total ^ int((checked_convert[");
                        _write(state, WIDTHS[width]);
                        _write(state, "](v) ?? ");
                        _write(state, WIDTHS[width]);
                        _write(state, "(1)) & ");
                        _write(state, WIDTHS[width]);
                        _write(state, "(127)) ^ int(saturating_convert[");
                        _write(state, WIDTHS[width]);
                        _write(state, "](v) & ");
                        _write(state, WIDTHS[width]);
                        _write(state, "(127))\n");
                    }
                    _write(state, "    }\n");
                }
                _write(state, "    return total\n}\n\n");
            }
            if ((parts & _REACH_FIXED) != 0)
            {
                _write_name(state, "r_", r);
                _write(state, "_filled :: function() [260]int {\n    return [7");
                for (uint32_t at = 1; at < 260; at++)
                {
                    _write(state, ", 7");
                }
                _write(state, "]\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_lift :: function(&mutable held r_", r);
                _write(state, "_pair, n int) {\n    held.a = held.a ^ n\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_read :: function(&held r_", r);
                _write(state, "_pair) int {\n    return held.a\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_fixed :: function(s int) int {\n    filled := r_", r);
                _write_name(state, "_filled()\n    rows := [3]r_", r);
                _write_name(state, "_pair{}\n    r_", r);
                _write_name(state, "_lift(&mutable rows[s & 1], s)\n    total := filled[s & 255] ^ r_", r);
                _write(state, "_read(rows[1]) ^ rows[2].a\n");
                _write(state, methods ? "    total = total ^ rows[0].part()\n" : "");
                _write(state, "    values := [s, 2]\n    values.reserve(4)\n    if values.length() >= 2 {\n        values.insert(1, s ^ 9)\n    }\n"
                              "    total = total ^ values.pop()\n    return total ^ values[1] ^ values.length()\n}\n\n");
            }
            if ((parts & _REACH_VALUES) != 0)
            {
                _write_name(state, "r_", r);
                _write(state, "_poke :: function(&mutable value int, n int) {\n    value = value ^ n\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_values :: function(s int) int {\n    held := ");
                if (constants)
                {
                    _write_name(state, "R_", r);
                    _write(state, "_PAIR\n");
                }
                else
                {
                    _write_name(state, "r_", r);
                    _write(state, "_pair { .a = s }\n");
                }
                _write(state, "    total := held.a ^ s\n");
                _write_name(state, "    r_", r);
                _write(state, "_poke(&mutable held.a, s)\n");
                _write(state, methods ? "    total = total ^ held.grown(s).grown(1).a ^ held.sum()\n    held.bump(s)\n" : "");
                if (methods && _has(state, FEATURE_OPTIONALS))
                {
                    _write_name(state, "    maybe := ?r_", r);
                    _write(state, "_pair{}\n    maybe = held\n    maybe?.bump(1)\n    total = total ^ (maybe ?? held).a\n");
                }
                // A float field made NaN, so `==` holds the struct unequal to itself.
                _write(state, floats ? "    held.c = (held.c - held.c) / (held.c - held.c)\n    total = total ^ (if held == held then 1 else 2)\n" : "");
                if (constants)
                {
                    _write_name(state, "    total = total ^ int(R_", r);
                    _write(state, "_KIND)\n");
                }
                _write(state, "    return total\n}\n\n");
            }
            if ((parts & _REACH_NARROW) != 0)
            {
                static const char *const NARROWER[3] = {"uint8", "uint16", "uint32"};
                _write_name(state, "r_", r);
                _write(state, "_narrow :: function(s int) int {\n    wides := [uint64(s & 65535) * 70000, uint64(s & 255), uint64(4000000000)]\n"
                              "    total := 0\n    for w in wides {\n");
                for (uint32_t width = 0; width < 3; width++)
                {
                    _write(state, "        total = total ^ int((checked_convert[");
                    _write(state, NARROWER[width]);
                    _write(state, "](w) ?? ");
                    _write(state, NARROWER[width]);
                    _write(state, "(1)) & ");
                    _write(state, NARROWER[width]);
                    _write(state, "(127)) ^ int(saturating_convert[");
                    _write(state, NARROWER[width]);
                    _write(state, "](w) & ");
                    _write(state, NARROWER[width]);
                    _write(state, "(127))\n");
                }
                _write(state, "    }\n    return total\n}\n\n");
            }
            if ((parts & _REACH_FUNCTIONS) != 0)
            {
                // Function values (plans/006-abstraction 01): `r_N_apply` calls through its parameter, `r_N_pass`
                // passes its own on, `r_N_step` is a module function given as one, and `r_N_through` makes an inline
                // function capturing its locals, sorts by an inline key and by `abs` made a value, each constant drawn.
                uint32_t keys[3] = {_below(state, 256), _below(state, 256), _below(state, 16)};
                char drawn[3][16] = {};
                for (uint32_t at = 0; at < 3; at++)
                {
                    snprintf(drawn[at], sizeof(drawn[at]), "%u", keys[at]);
                }
                _write_name(state, "r_", r);
                _write(state, "_apply :: function(value int, change function(int) int) int {\n    return change(value)\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_pass :: function(value int, change function(int) int) int {\n    return r_", r);
                _write(state, "_apply(value ^ 1, change)\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_step :: function(value int) int {\n    return value ^ ");
                _write(state, drawn[0]);
                _write(state, "\n}\n\n");
                if ((parts & _REACH_FN_COUNTED) != 0)
                {
                    _write_name(state, "r_", r);
                    _write_name(state, "_kinds :: function(text string, s int) int {\n    items := [s & 7, ", r);
                    _write(state, drawn[2]);
                    _write(state, ", 3]\n");
                    bool maps = _has(state, FEATURE_MAPS);
                    _write(state, maps ? "    marks := [string: int]{}\n    marks[text] = s & 31\n" : "");
                    _write_name(state, "    return r_", r);
                    _write(state, maps ? "_apply(s, function(value int) int { return value ^ text.length() ^ items[1] ^ items.length() ^ (marks[text] ?? 0) })\n}\n\n"
                                       : "_apply(s, function(value int) int { return value ^ text.length() ^ items[1] ^ items.length() })\n}\n\n");
                }
                if ((parts & _REACH_FN_STRUCT) != 0)
                {
                    _write_name(state, "r_", r);
                    _write(state, "_box :: struct { label string, step int }\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_box.total :: function(s int) int {\n    return r_", r);
                    _write(state, "_apply(s, function(value int) int { return value ^ this.step ^ this.label.length() })\n}\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_boxed :: function(s int) int {\n    box := r_", r);
                    _write(state, "_box { .label = \"b{s & 7}\", .step = s & ");
                    _write(state, drawn[1]);
                    _write_name(state, " }\n    return r_", r);
                    _write(state, "_apply(s, function(value int) int { return value ^ box.step ^ box.label.length() }) ^ box.total(s)\n}\n\n");
                }
                if ((parts & _REACH_FN_NESTED) != 0)
                {
                    _write_name(state, "r_", r);
                    _write_name(state, "_nested :: function(s int) int {\n    outer := s & 63\n    return r_", r);
                    _write(state, "_apply(s, function(value int) int {\n        inner := value ^ ");
                    _write(state, drawn[0]);
                    _write_name(state, "\n        return r_", r);
                    _write(state, "_apply(inner, function(deep int) int { return deep ^ outer ^ inner })\n    })\n}\n\n");
                }
                if ((parts & _REACH_FN_WRITE_BACK) != 0)
                {
                    _write_name(state, "r_", r);
                    _write(state, "_bump :: function(value int, change function(&mutable int)) int {\n    held := value\n    change(&mutable held)\n    return held\n}\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_bumped :: function(s int) int {\n    step := s & 15\n    return r_", r);
                    _write(state, "_bump(s, function(&mutable slot int) { slot = slot ^ step ^ ");
                    _write(state, drawn[1]);
                    _write(state, " })\n}\n\n");
                }
                if ((parts & _REACH_FN_STRING_KEY) != 0)
                {
                    _write_name(state, "r_", r);
                    _write(state, "_names :: function(s int) int {\n    names := [\"c{s & 7}\", \"a\", \"b");
                    _write(state, drawn[2]);
                    _write(state, "\"]\n    names.sort_by(function(&name string) string { return name })\n    return names[0].length() ^ names[2].length()\n}\n\n");
                }
                if ((parts & _REACH_FN_RESULT) != 0)
                {
                    // `r_N_tile`s made through a value: a declaration's, a `return`'s, passed on, and an assignment's.
                    _write_name(state, "r_", r);
                    _write(state, "_tile :: struct { a int, b int, c int }\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_place :: function(n int) r_", r);
                    _write_name(state, "_tile {\n    return r_", r);
                    _write(state, "_tile{ .a = n & 31, .b = n ^ ");
                    _write(state, drawn[0]);
                    _write(state, ", .c = n >> 2 }\n}\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_again :: function(n int, make function(int) r_", r);
                    _write_name(state, "_tile) r_", r);
                    _write(state, "_tile {\n    return make(n ^ 1)\n}\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_placed :: function(s int, make function(int) r_", r);
                    _write_name(state, "_tile) int {\n    tile := make(s)\n    other := r_", r);
                    _write(state, "_again(tile.b, make)\n    total := tile.a ^ other.b ^ other.c\n    tile = make(other.a)\n    return total ^ tile.b\n}\n\n");
                    _write_name(state, "r_", r);
                    _write_name(state, "_tiles :: function(s int) int {\n    return r_", r);
                    _write_name(state, "_placed(s, r_", r);
                    _write_name(state, "_place) ^ r_", r);
                    _write_name(state, "_placed(s, function(n int) r_", r);
                    _write_name(state, "_tile { return r_", r);
                    _write(state, "_tile{ .a = n ^ s, .b = n & 15, .c = ");
                    _write(state, drawn[2]);
                    _write(state, " } })\n}\n\n");
                }
                _write_name(state, "r_", r);
                _write(state, "_through :: function(s int) int {\n    base := s & 255\n    held := [s & 15, ");
                _write(state, drawn[2]);
                _write_name(state, ", base, 9]\n    total := r_", r);
                _write_name(state, "_apply(s, r_", r);
                _write_name(state, "_step) ^ r_", r);
                _write(state, "_pass(base, function(value int) int { return value ^ base ^ ");
                _write(state, drawn[1]);
                _write(state, " })\n    held.sort_by(function(value int) int { return value ^ base })\n    held.sort_by(abs)\n");
                _write_name(state, "    total = total ^ r_", r);
                _write(state, "_apply(base, abs)\n    for item in held {\n        total = total ^ item\n    }\n");
                // A fixed array's `sort_by` (AQ416): a `[4]int` written at two indexes read at run time, sorted by the
                // inline key reading `base` and by `abs`, its first and last elements folded in, so its order counts.
                _write(state, "    ranks := [4]int{}\n    ranks[s & 3] = base ^ ");
                _write(state, drawn[0]);
                _write(state, "\n    ranks[(s >> 2) & 3] = s & 15\n    ranks.sort_by(function(value int) int { return value ^ base })\n"
                              "    ranks.sort_by(abs)\n    total = total ^ ranks[0] ^ (ranks[3] << 1)\n");
                state->reach_parts |= _REACH_FN_FIXED_KEY;
                // Each part drawn, called once with `s`.
                static const struct
                {
                    uint32_t part;
                    const char *call;
                } CALLS[] = {{_REACH_FN_COUNTED, "_kinds(\"k{s & 15}\", s)"}, {_REACH_FN_STRUCT, "_boxed(s)"}, {_REACH_FN_NESTED, "_nested(s)"}, {_REACH_FN_WRITE_BACK, "_bumped(s)"}, {_REACH_FN_STRING_KEY, "_names(s)"}, {_REACH_FN_RESULT, "_tiles(s)"}};
                for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(CALLS); at++)
                {
                    if ((parts & CALLS[at].part) != 0)
                    {
                        _write_name(state, "    total = total ^ r_", r);
                        _write(state, CALLS[at].call);
                        _write(state, "\n");
                    }
                }
                _write(state, "    return total\n}\n\n");
            }
            if ((parts & _REACH_INTERFACES) != 0)
            {
                // Interface values (plans/006-abstraction 02): `r_N_shape` held by two structs and by `r_N_level`, a
                // distinct scalar through its made functions (R5); `r_N_pick`, `r_N_choose` and `r_N_maybe` convert at
                // a return, an `if`'s and a `match`'s arms and into a `?r_N_shape`; `r_N_shapes` holds them in an
                // array, calls each one's member, a `mutable` one on an element and on a copy that shares its block,
                // and both through `?.`, each constant drawn.
                uint32_t keys[3] = {_below(state, 256), _below(state, 256), _below(state, 16)};
                char drawn[3][16] = {};
                for (uint32_t at = 0; at < 3; at++)
                {
                    snprintf(drawn[at], sizeof(drawn[at]), "%u", keys[at]);
                }
                _write_name(state, "r_", r);
                _write(state, "_shape :: interface {\n    area :: function() int,\n    grow :: mutable function(step int) int,\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_square :: struct { side int, mark int }\n\n");
                _write_name(state, "r_", r);
                _write(state, "_square.area :: function() int {\n    return (this.side * this.side) ^ this.mark\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_square.grow :: mutable function(step int) int {\n    this.side = (this.side ^ step) & 1023\n    return this.side\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_line :: struct { length int }\n\n");
                _write_name(state, "r_", r);
                _write(state, "_line.area :: function() int {\n    return this.length ^ ");
                _write(state, drawn[0]);
                _write(state, "\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_line.grow :: mutable function(step int) int {\n    this.length = (this.length + step) & 1023\n    return this.length\n}\n\n");
                _write_name(state, "r_", r);
                _write(state, "_level :: distinct int\n\n");
                _write_name(state, "r_", r);
                _write(state, "_level.area :: function() int {\n    return int(this) * 3\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_level.grow :: mutable function(step int) int {\n    this = (this ^ r_", r);
                _write(state, "_level(step)) & r_");
                _write_name(state, "", r);
                _write(state, "_level(1023)\n    return int(this)\n}\n\n");
                // `r_N_rank`, a second distinct type of `int` with methods of its own, so two held types of one
                // lowered type are converted to one interface, each asserted below by a value only its own method
                // gives (AQ442: they shared one table, every level wrong alike, which no comparison of levels sees).
                _write_name(state, "r_", r);
                _write(state, "_rank :: distinct int\n\n");
                _write_name(state, "r_", r);
                _write(state, "_rank.area :: function() int {\n    return int(this) * 7 + 3\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_rank.grow :: mutable function(step int) int {\n    this = this + r_", r);
                _write(state, "_rank(step & 7)\n    return int(this)\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_pick :: function(s int) r_", r);
                _write_name(state, "_shape {\n    return if (s & 2) == 0 then r_", r);
                _write(state, "_square { .side = s & 15, .mark = ");
                _write(state, drawn[1]);
                _write_name(state, " } else r_", r);
                _write(state, "_line { .length = s & 63 }\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_choose :: function(s int) r_", r);
                _write(state, "_shape {\n    return match s & 3 {\n");
                _write_name(state, "        0 => r_", r);
                _write(state, "_line { .length = s & 31 }\n");
                _write_name(state, "        1 => r_", r);
                _write(state, "_level(s & 7)\n");
                _write_name(state, "        _ => r_", r);
                _write(state, "_square { .side = 3, .mark = s & 15 }\n    }\n}\n\n");
                _write_name(state, "r_", r);
                _write_name(state, "_maybe :: function(s int) ?r_", r);
                _write_name(state, "_shape {\n    if (s & 4) == 0 {\n        return r_", r);
                _write(state, "_square { .side = s & 7, .mark = 1 }\n    }\n    return none\n}\n\n");
                bool captured = (parts & _REACH_FUNCTIONS) != 0;
                if (captured)
                {
                    // An interface value passed through a function value's call.
                    _write_name(state, "r_", r);
                    _write_name(state, "_measure :: function(item r_", r);
                    _write_name(state, "_shape, read function(r_", r);
                    _write(state, "_shape) int) int {\n    return read(item)\n}\n\n");
                }
                _write_name(state, "r_", r);
                _write_name(state, "_shapes :: function(s int) int {\n    items := [r_", r);
                _write_name(state, "_pick(s), r_", r);
                _write_name(state, "_choose(s), r_", r);
                _write_name(state, "_shape(r_", r);
                _write(state, "_level(s & 31))]\n    total := 0\n    for item in items {\n        total = total ^ item.area()\n    }\n");
                _write(state, "    kept := items[0]\n    total = total ^ items[0].grow(s & 7) ^ kept.area() ^ items[2].grow(");
                _write(state, drawn[2]);
                _write_name(state, ")\n    found := r_", r);
                _write(state, "_maybe(s)\n    total = total ^ (found?.grow(3) ?? 11) ^ (found?.area() ?? 13)\n");
                // The two held types of one lowered type, each held to its own method's value.
                _write_name(state, "    ranked := r_", r);
                _write_name(state, "_shape(r_", r);
                _write_name(state, "_rank(s & 15))\n    levelled := r_", r);
                _write_name(state, "_shape(r_", r);
                _write(state, "_level(s & 15))\n    assert(ranked.area() == (s & 15) * 7 + 3)\n    assert(levelled.area() == (s & 15) * 3)\n");
                _write(state, "    total = total ^ ranked.area() ^ levelled.area()\n");
                if (captured)
                {
                    _write_name(state, "    total = total ^ r_", r);
                    _write(state, "_apply(s, function(value int) int { return value ^ kept.area() })\n");
                    _write_name(state, "    total = total ^ r_", r);
                    _write_name(state, "_measure(items[1], function(item r_", r);
                    _write(state, "_shape) int { return item.area() })\n");
                }
                _write(state, "    return total\n}\n\n");
            }
            if ((parts & _REACH_TEXT) != 0)
            {
                // 22's parsers, each integer type's and each float type's, on a text made at run time.
                static const char *const INTEGERS[8] = {"int8", "uint8", "int16", "uint16", "int32", "uint32", "int64", "uint64"};
                _write_name(state, "r_", r);
                _write(state, "_text :: function(s int) int {\n    total := 0\n");
                for (uint32_t type = 0; type < 8; type++)
                {
                    _write(state, "    total = total ^ int(strings.parse_int[");
                    _write(state, INTEGERS[type]);
                    _write(state, "](\"{s & 63}\") ?? ");
                    _write(state, INTEGERS[type]);
                    _write(state, "(0))\n");
                }
                _write(state, floats ? "    total = total ^ bit_cast[int](strings.parse_float[float32](\"{s & 63}.5\") ?? 0.0)\n"
                                       "    total = total ^ int(bit_cast[int64](strings.parse_float[float64](\"{s & 63}.25e3\") ?? 0.0) >> 32)\n"
                                     : "");
                // The module's other calls and a string's own, each once: 28 to 47 of 5,000 programs drew one
                // elsewhere.
                _write(state, "    text := \"{s & 63},Ab\"\n    total = total ^ (if text.starts_with(\"1\") then 1 else 0) ^ (if text.ends_with(\"b\") then 2 else 0) ^ int(text.byte(0))\n"
                              "    for char in text {\n        total = total ^ int(char)\n    }\n"
                              "    total = total ^ strings.to_upper(text).length() ^ strings.to_lower(text).length() ^ strings.repeat(text, s & 3).length() ^ strings.join([text, \"x\"], \"-\").length()\n"
                              "    total = total ^ strings.pad_left(text, s & 7, '0').length() ^ strings.pad_right(text, 9, '.').length() ^ (strings.from_bytes(strings.to_bytes(text)) ?? \"\").length()\n"
                              "    names := [3]string{}\n    names[0] = text\n    names[1] = \"b\"\n    back := names.reversed()\n    total = total ^ back[2].length() ^ back[1].length()\n");
                _write(state, "    return total\n}\n\n");
            }
            if ((parts & _REACH_MATH) != 0)
            {
                // Each function in _REACH_MATH_OPERATIONS's order, on `x` and then on `y`, summed and folded by bits.
                static const char *const UNARY[20] = {"floor", "ceil", "trunc", "round", "sqrt", "fract", "sign", "radians", "degrees", "sin",
                                                      "cos", "tan", "asin", "acos", "atan", "exp", "exp2", "log", "log2", "log10"};
                _write_name(state, "r_", r);
                _write(state, "_math :: function(x float32, y float64) int {\n");
                for (uint32_t kind = 0; kind < 2; kind++)
                {
                    const char *v = kind == 0 ? "x" : "y";
                    _write(state, kind == 0 ? "    a := " : "    b := ");
                    for (uint32_t at = 0; at < 20; at++)
                    {
                        _write(state, at == 0 ? "math." : " + math.");
                        _write(state, UNARY[at]);
                        _write(state, "(");
                        _write(state, v);
                        _write(state, ")");
                    }
                    _write(state, "\n");
                    _write(state, kind == 0 ? "    a += " : "    b += ");
                    const char *const BINARY[6][2] = {{"mod(", ", 1.5)"}, {"step(0.5, ", ")"}, {"atan2(", ", 1.5)"}, {"pow(abs(", "), 0.5)"}, {"mix(", ", 2.0, 0.25)"}, {"smoothstep(0.0, 1.0, ", ")"}};
                    for (uint32_t at = 0; at < 6; at++)
                    {
                        _write(state, at == 0 ? "math." : " + math.");
                        _write(state, BINARY[at][0]);
                        _write(state, v);
                        _write(state, BINARY[at][1]);
                    }
                    _write(state, "\n");
                }
                _write(state, "    return bit_cast[int](a) ^ int(bit_cast[int64](b) >> 32) ^ int(bit_cast[int64](b) & int64(2147483647))\n}\n\n");
            }
            if ((parts & _REACH_GENERICS) != 0)
            {
                _write_generics(state, r);
            }
            state->unbudgeted += state->out.bytes.count - before;
        }

        // A literal's digits, from 1 to 99: a wide struct's leaves are not zero, so its node holds them.
        static void _write_leaf_value(_state_t *state)
        {
            _write_unsigned(state, 1 + _below(state, 99));
        }

        // The wide family (005/06 R36), with FEATURE_STRUCTS, so the generator's programs run R36's nodes: `w_P` 16
        // ints of drawn defaults (64 bytes), `w_V` 16 of `w_P` and two ints (1,032 bytes, just past
        // CONSTANT_INLINE_BYTES, so `w_E`'s union past its small case, 1,028 bytes, is a zero run), `w_W` two `w_V`s
        // and an int, one value its two fields name (a node of two references); with FEATURE_ENUMS `w_E` with a case of
        // `w_V` beside a small one, `w_H` its plain holder, and `w_F` giving `w_H{}` from a frame of its own; with
        // FEATURE_OPTIONALS `w_O` of a full and an empty `?w_W`; with FEATURE_ARRAYS `w_K` holding a `[]w_W` by default
        // and `W_A` a `::` array of two. Kept out of the structs the other productions walk, so only `_wide_statement`
        // writes them.
        static void _write_wide(_state_t *state)
        {
            for (uint32_t name = 0; name < _WIDE_NAMES; name++)
            {
                state->wide[name] = 0;
            }
            if (!_has(state, FEATURE_STRUCTS))
            {
                return;
            }
            uint32_t *wide = state->wide;
            uint64_t before = state->out.bytes.count;
            wide[_WIDE_PART] = _name(state);
            wide[_WIDE_VALUE] = _name(state);
            wide[_WIDE_WHOLE] = _name(state);
            _write_name(state, "w_", wide[_WIDE_PART]);
            _write(state, " :: struct {");
            for (uint32_t field = 0; field < 16; field++)
            {
                _write(state, field == 0 ? " x" : ", x");
                _write_unsigned(state, field);
                _write(state, " int = ");
                _write_leaf_value(state);
            }
            _write(state, " }\n\n");
            _write_name(state, "w_", wide[_WIDE_VALUE]);
            _write(state, " :: struct {");
            for (uint32_t field = 0; field < 16; field++)
            {
                _write(state, field == 0 ? " y" : ", y");
                _write_unsigned(state, field);
                _write_name(state, " w_", wide[_WIDE_PART]);
            }
            _write(state, ", t int = ");
            _write_leaf_value(state);
            _write(state, ", u int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            _write_name(state, "w_", wide[_WIDE_WHOLE]);
            _write_name(state, " :: struct { a w_", wide[_WIDE_VALUE]);
            _write_name(state, ", b w_", wide[_WIDE_VALUE]);
            _write(state, ", n int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            if (_has(state, FEATURE_ENUMS))
            {
                wide[_WIDE_ENUM] = _name(state);
                wide[_WIDE_HOLDER] = _name(state);
                wide[_WIDE_FRESH] = _name(state);
                _write_name(state, "w_", wide[_WIDE_ENUM]);
                _write_name(state, " :: enum { small(v int), big(inside w_", wide[_WIDE_VALUE]);
                _write(state, ") }\n\n");
                _write_name(state, "w_", wide[_WIDE_HOLDER]);
                _write_name(state, " :: struct { s w_", wide[_WIDE_ENUM]);
                _write_name(state, " = w_", wide[_WIDE_ENUM]);
                _write(state, ".small(");
                _write_leaf_value(state);
                _write(state, "), n int = ");
                _write_leaf_value(state);
                _write(state, " }\n\n");
                _write_name(state, "w_", wide[_WIDE_FRESH]);
                _write_name(state, " :: function() w_", wide[_WIDE_HOLDER]);
                _write_name(state, " {\n    return w_", wide[_WIDE_HOLDER]);
                _write(state, "{}\n}\n\n");
            }
            if (_has(state, FEATURE_OPTIONALS))
            {
                wide[_WIDE_OPTIONALS] = _name(state);
                _write_name(state, "w_", wide[_WIDE_OPTIONALS]);
                _write_name(state, " :: struct { full ?w_", wide[_WIDE_WHOLE]);
                _write_name(state, " = w_", wide[_WIDE_WHOLE]);
                _write_name(state, "{}, empty ?w_", wide[_WIDE_WHOLE]);
                _write(state, ", n int = ");
                _write_leaf_value(state);
                _write(state, " }\n\n");
            }
            if (_has(state, FEATURE_ARRAYS))
            {
                wide[_WIDE_KEEPER] = _name(state);
                wide[_WIDE_ARRAY] = _name(state);
                _write_name(state, "w_", wide[_WIDE_KEEPER]);
                _write_name(state, " :: struct { items []w_", wide[_WIDE_WHOLE]);
                _write_name(state, " = [w_", wide[_WIDE_WHOLE]);
                _write_name(state, "{}, w_", wide[_WIDE_WHOLE]);
                _write(state, "{}], n int = ");
                _write_leaf_value(state);
                _write(state, " }\n\n");
                _write_name(state, "W_", wide[_WIDE_ARRAY]);
                _write_name(state, " :: [w_", wide[_WIDE_WHOLE]);
                _write_name(state, "{}, w_", wide[_WIDE_WHOLE]);
                _write(state, "{}]\n\n");
            }
            // Its text is not the budget's (`_spent`), so a program that holds it draws as many of the other
            // productions as one without it (005/06-2a: counted, try calls' least count fell from 12 to 5).
            state->unbudgeted += state->out.bytes.count - before;
        }

        // The fixed family (005/06-2b), with FEATURE_ARRAYS and FEATURE_STRUCTS: `f_T` two ints of drawn defaults (16
        // bytes); `f_W` holding `[F_N]f_T` and an int, its length `F_N` a constant from 2 to 5 declared after it (R34);
        // `f_G` holding `[512]f_T` (8 KB, a repeated value past CONSTANT_INLINE_BYTES of a default not zero, filled in
        // place) and an int; `f_Z` holding `[512]int` (4 KB, all zero, its constant's zero run) and an int; and `f_L`,
        // a function giving a listed `[4]int` of its two arguments; `f_R` an alias of `[3]f_T` and `f_D` a distinct
        // type over it (005/06-2b-b); `f_E`, an empty struct, and `f_H`, fields of no leaves beside an `int` (AQ191).
        // Only `_fixed_statement` writes them.
        static void _write_fixed(_state_t *state)
        {
            for (uint32_t name = 0; name < _FIXED_NAMES; name++)
            {
                state->fixed[name] = 0;
            }
            if (!_has(state, FEATURE_STRUCTS) || !_has(state, FEATURE_ARRAYS))
            {
                return;
            }
            uint32_t *fixed = state->fixed;
            uint64_t before = state->out.bytes.count;
            for (uint32_t name = 0; name < _FIXED_NAMES; name++)
            {
                fixed[name] = _name(state);
            }
            _write_name(state, "f_", fixed[_FIXED_ELEMENT]);
            _write(state, " :: struct { k int = ");
            _write_leaf_value(state);
            _write(state, ", h int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            _write_name(state, "f_", fixed[_FIXED_HOLDER]);
            _write_name(state, " :: struct { cells [F_", fixed[_FIXED_LENGTH]);
            _write_name(state, "]f_", fixed[_FIXED_ELEMENT]);
            _write(state, ", n int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            _write_name(state, "F_", fixed[_FIXED_LENGTH]);
            _write(state, " :: ");
            _write_unsigned(state, 2 + _below(state, 4));
            _write(state, "\n\n");
            _write_name(state, "f_", fixed[_FIXED_FILLED]);
            _write_name(state, " :: struct { big [512]f_", fixed[_FIXED_ELEMENT]);
            _write(state, ", n int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            _write_name(state, "f_", fixed[_FIXED_ZERO]);
            _write(state, " :: struct { zeros [512]int, n int = ");
            _write_leaf_value(state);
            _write(state, " }\n\n");
            _write_name(state, "f_", fixed[_FIXED_LISTED]);
            _write(state, " :: function(a int, b int) [4]int {\n    return [a, b, b, a]\n}\n\n");
            _write_name(state, "f_", fixed[_FIXED_ROW]);
            _write_name(state, " :: [3]f_", fixed[_FIXED_ELEMENT]);
            _write(state, "\n\n");
            _write_name(state, "f_", fixed[_FIXED_DISTINCT]);
            _write_name(state, " :: distinct f_", fixed[_FIXED_ROW]);
            _write(state, "\n\n");
            _write_name(state, "f_", fixed[_FIXED_EMPTY]);
            _write(state, " :: struct {}\n\n");
            _write_name(state, "f_", fixed[_FIXED_HOLLOW]);
            _write(state, " :: struct { blanks [2000][0]int, n int = ");
            _write_leaf_value(state);
            _write_name(state, ", gaps [10]f_", fixed[_FIXED_EMPTY]);
            _write_name(state, ", tail [3000]f_", fixed[_FIXED_EMPTY]);
            _write(state, " }\n\n");
            state->unbudgeted += state->out.bytes.count - before; // as the wide family's, not the budget's
        }

        // `v_N.a_F` for the holder local `variable` and its field `field`.
        static void _write_holder_field(_state_t *state, const _variable_t &variable, uint32_t field)
        {
            _write_name(state, "v_", variable.number);
            _write_name(state, ".a_", state->holder_fields[field]);
        }

        // A holder's value: a local's copy, `h_N{}`, or a literal of its fields made at run time (AQ167), each field
        // written one time in two and the others at their defaults, the optional's an array wrapped (AQ168) or `none`.
        // True when it reads a local.
        static bool _holder_expression(_state_t *state)
        {
            _variable_t variable = {};
            uint32_t pick = _below(state, 6);
            if (pick == 0 && _pick_variable(state, _HOLDER, false, &variable))
            {
                _write_name(state, "v_", variable.number);
                return true;
            }
            bool written[3] = {};
            bool any = false;
            for (uint32_t field = 0; field < 3; field++)
            {
                written[field] = pick != 1 && state->holder_fields[field] != 0 && _below(state, 2) == 0;
                any = any || written[field];
            }
            _write_name(state, "h_", state->holder_number);
            if (!any)
            {
                _write(state, "{}");
                return false;
            }
            bool varying = false;
            _write(state, " {");
            const char *separator = " .";
            for (uint32_t field = 0; field < 3; field++)
            {
                if (!written[field])
                {
                    continue;
                }
                _write(state, separator);
                separator = ", .";
                _write_name(state, "a_", state->holder_fields[field]);
                _write(state, " = ");
                if (field == 2 && _below(state, 3) == 0)
                {
                    _write(state, "none");
                    continue;
                }
                varying = _array_expression(state, field == 1 ? _ARRAY_GRID : _ARRAY_INT) || varying;
                if (field == 2)
                {
                    _count(state, construct_t::optional_array);
                }
            }
            _write(state, " }");
            _count(state, construct_t::holder_literal);
            return varying;
        }

        // A holder's statement (AQ166 to AQ168): a holder local declared; or, with one held, a `push` onto a field's
        // array, a `pop` of its `[]int` guarded by the length, an element of a field's array stored, guarded by the
        // length, the local assigned, or its optional field given an array, wrapped, or `none`.
        static void _holder_statement(_state_t *state)
        {
            _variable_t variable = {};
            bool held = _pick_variable(state, _HOLDER, true, &variable);
            // With a local held: a store 5 times in 10, as rare as it is (005/06-2a: at 2 in 7, seeds 105 and 117
            // wrote 2 in 400 programs), the others 1 each.
            uint32_t pick = held ? _below(state, 10) : 0;
            pick = pick > 5 ? 3 : pick;
            if (pick == 5 && state->holder_fields[2] == 0)
            {
                pick = 1;
            }
            if (pick == 0)
            {
                uint32_t number = state->next_name + 1;
                _write_name(state, "v_", number);
                _write(state, " := ");
                state->next_name++;
                _holder_expression(state);
                _declare_as(state, number, _HOLDER);
                return;
            }
            if (pick == 1)
            {
                bool grid = _below(state, 3) == 0;
                _write_holder_field(state, variable, grid ? 1 : 0);
                _write(state, ".push(");
                if (grid)
                {
                    _array_expression(state, _ARRAY_INT);
                }
                else
                {
                    _expression(state, ir::TYPE_INT32, 0);
                }
                _write(state, ")");
                _count(state, construct_t::field_array_method);
                return;
            }
            if (pick == 2 || pick == 3)
            {
                bool grid = pick == 3 && _below(state, 3) == 0;
                uint32_t at = pick == 2 ? 0 : _below(state, 2);
                _write(state, "if ");
                _write_holder_field(state, variable, grid ? 1 : 0);
                _write(state, ".length() > ");
                _write_unsigned(state, at);
                _write(state, " {\n");
                state->indent++;
                _write_indent(state);
                if (pick == 2)
                {
                    _write(state, "_ = ");
                    _write_holder_field(state, variable, 0);
                    _write(state, ".pop()");
                    _count(state, construct_t::field_array_method);
                }
                else
                {
                    _write_holder_field(state, variable, grid ? 1 : 0);
                    _write(state, "[");
                    _write_unsigned(state, at);
                    _write(state, "]");
                    uint32_t form = grid ? 0 : _below(state, 3);
                    _write(state, form == 0 ? " = " : form == 1 ? " += " : "++");
                    if (grid)
                    {
                        _array_expression(state, _ARRAY_INT);
                    }
                    else if (form < 2)
                    {
                        _expression(state, ir::TYPE_INT32, 0);
                    }
                    _count(state, construct_t::field_array_store);
                }
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
                return;
            }
            _write_name(state, "v_", variable.number);
            if (pick == 4)
            {
                _write(state, " = ");
                _holder_expression(state);
                return;
            }
            _write_name(state, ".a_", state->holder_fields[2]);
            _write(state, " = ");
            if (_below(state, 3) == 0)
            {
                _write(state, "none");
                return;
            }
            _array_expression(state, _ARRAY_INT);
            _count(state, construct_t::optional_array);
        }

        // An `int` read from a holder (AQ166, AQ168): a field's array's length, its first element guarded by the
        // length, the length of its optional field through `??`, or of a fresh holder's array. True when it reads a
        // local.
        static bool _holder_value(_state_t *state)
        {
            _variable_t variable = {};
            if (!_pick_variable(state, _HOLDER, false, &variable))
            {
                _write(state, "(");
                bool varying = _holder_expression(state);
                _write_name(state, ").a_", state->holder_fields[_below(state, 2)]);
                _write(state, ".length()");
                _count(state, construct_t::field_array_method);
                return varying;
            }
            uint32_t pick = _below(state, state->holder_fields[2] != 0 ? 4 : 3);
            if (pick == 0)
            {
                _write_holder_field(state, variable, _below(state, 2));
                _write(state, ".length()");
                _count(state, construct_t::field_array_method);
                return true;
            }
            if (pick < 3)
            {
                uint32_t field = pick - 1;
                _write(state, "(if ");
                _write_holder_field(state, variable, field);
                _write(state, ".length() > 0 then ");
                _write_holder_field(state, variable, field);
                _write(state, field == 0 ? "[0] else 0)" : "[0].length() else 0)");
                _count(state, construct_t::field_array_method);
                return true;
            }
            _write(state, "(");
            _write_holder_field(state, variable, 2);
            _write(state, " ?? ");
            _array_expression(state, _ARRAY_INT);
            _write(state, ").length()");
            _count(state, construct_t::optional_array);
            return true;
        }

        // An `int` or a `bool` read from arrays: a length, an element guarded by the length or planted past it, a `pop`
        // guarded by the length, or two arrays' equality; or, one time in three where the holder is, an `int` read from
        // it. True when it reads a local.
        static bool _array_value(_state_t *state, type_t type)
        {
            uint32_t first = _here(state);
            if (ir::same(type, ir::TYPE_INT32) && _holder_here(state) && _below(state, 3) == 0)
            {
                bool varying = _holder_value(state);
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            type_t array = _array_type(state);
            bool varying = false;
            _variable_t searched = {};
            if (ir::same(type, ir::TYPE_BOOL) && _below(state, 3) == 0 && _pick_variable(state, array, false, &searched))
            {
                // `contains` (005/06-2c).
                _write_name(state, "v_", searched.number);
                _write(state, ".contains(");
                _element_expression(state, _element_of(array));
                _write(state, ")");
                _count(state, construct_t::array_search);
                _record(state, first, range_kind_t::expression, type);
                return true;
            }
            if (ir::same(type, ir::TYPE_BOOL))
            {
                _write(state, "(");
                varying = _array_expression(state, array);
                _write(state, _below(state, 2) == 0 ? " == " : " != ");
                varying = _array_expression(state, array) || varying;
                _write(state, ")");
                _count(state, construct_t::array_comparison);
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            _variable_t variable = {};
            // An element read is an `int`'s, or the length of a string's or an `[]int`'s; a struct's array gives its
            // length.
            type_t read = ir::same(array, _ARRAY_GRID) || ir::same(array, _ARRAY_STRING) ? array : _ARRAY_INT;
            bool readable = _pick_variable(state, read, false, &variable);
            bool counted = !ir::same(read, _ARRAY_INT);
            uint32_t pick = readable ? _below(state, 5) : 0;
            if (pick == 4)
            {
                // `index_of`, `last` or `reversed` (005/06-2c): an index, an `int` or a length through `??`, or an
                // element's index in the reversed copy; and of an `[]int` `min` or `max` (008/06-4).
                uint32_t form = _below(state, counted ? 3 : 5);
                _write(state, "(");
                _write_name(state, "v_", variable.number);
                if (form == 0)
                {
                    _write(state, ".index_of(");
                    _element_expression(state, _element_of(read));
                    _write(state, ") ?? -1)");
                }
                else if (form != 2)
                {
                    _write(state, form == 1 ? ".last() ?? " : form == 3 ? ".min() ?? " : ".max() ?? ");
                    _element_expression(state, _element_of(read));
                    _write(state, counted ? ").length()" : ")");
                }
                else
                {
                    // Its order read: an element's place in the reversed copy.
                    _write(state, ".reversed().index_of(");
                    _element_expression(state, _element_of(read));
                    _write(state, ") ?? -1)");
                }
                _count(state, construct_t::array_search);
                _record(state, first, range_kind_t::expression, type);
                return true;
            }
            _variable_t popped = {};
            if (pick == 3 && !_pick_variable(state, _ARRAY_INT, true, &popped))
            {
                pick = 0;
            }
            if (pick == 0)
            {
                // A method's call, `length()` among them, is no constant in a body (18, AQ244).
                _write(state, "(");
                _array_expression(state, array);
                _write(state, ").length()");
                varying = true;
            }
            else if (pick < 3 && _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
            {
                // Its element at its length, past its last.
                _write_name(state, "v_", variable.number);
                _write(state, "[");
                _write_name(state, "v_", variable.number);
                _write(state, ".length()]");
                _write(state, counted ? ".length()" : "");
                state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
                varying = true;
            }
            else if (pick < 3)
            {
                uint32_t at = pick - 1;
                _write(state, "(if ");
                _write_name(state, "v_", variable.number);
                _write(state, ".length() > ");
                _write_unsigned(state, at);
                _write(state, " then ");
                _write_name(state, "v_", variable.number);
                _write(state, "[");
                _write_unsigned(state, at);
                _write(state, counted ? "].length() else 0)" : "] else 0)");
                varying = true;
            }
            else
            {
                _write(state, "(if ");
                _write_name(state, "v_", popped.number);
                _write(state, ".length() > 0 then ");
                _write_name(state, "v_", popped.number);
                _write(state, ".pop() else 0)");
                _count(state, construct_t::array_pop);
                varying = true;
            }
            _count(state, construct_t::array_read);
            _record(state, first, range_kind_t::expression, type);
            return varying;
        }

        // An array method's statement on a local (005/06-2c): `insert` of an element at an index the length allows, or
        // at one past it where traps are planted; `remove` or `swap` guarded by the length, or past it; `clear`;
        // `reserve` of a small count, or of a negative one where traps are planted; `fill` with any element, one of an
        // `[]int` twice, the second with what the first left added up; and `sort` of `[]int` or `[]string`.
        static void _array_method_statement(_state_t *state, const _variable_t &variable, type_t type, type_t element)
        {
            bool sortable = ir::same(type, _ARRAY_INT) || ir::same(type, _ARRAY_STRING);
            uint32_t which = _below(state, sortable ? 7 : 6);
            bool planted = which != 3 && which != 5 && _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
            uint32_t at = _below(state, 2);
            if (which == 3)
            {
                _write_name(state, "v_", variable.number);
                _write(state, ".clear()");
                _count(state, construct_t::array_method);
                return;
            }
            if (which == 5)
            {
                // Bounded, so no sum of them passes an `int`: no program holds a million elements.
                bool added = ir::same(type, _ARRAY_INT);
                _write_name(state, "v_", variable.number);
                _write(state, added ? ".fill((" : ".fill(");
                _element_expression(state, element);
                _write(state, added ? ") & 1023)" : ")");
                if (added)
                {
                    _write(state, "\n");
                    _write_indent(state);
                    _write_name(state, "v_", variable.number);
                    _write_name(state, ".fill(v_", variable.number);
                    _write(state, ".sum())");
                }
                _count(state, construct_t::array_method);
                return;
            }
            if (which == 6)
            {
                _write_name(state, "v_", variable.number);
                _write(state, ".sort()");
                _count(state, construct_t::array_method);
                return;
            }
            if (which == 4)
            {
                // A count of any integer type: a `uint8` one time in three.
                _write_name(state, "v_", variable.number);
                if (planted)
                {
                    _write_name(state, ".reserve(-1 - v_", variable.number);
                    _write(state, ".length())");
                    state->program->planted[static_cast<uint32_t>(trap_t::negative_count)]++;
                }
                else
                {
                    bool narrow = _below(state, 3) == 0;
                    _write(state, narrow ? ".reserve(uint8(" : ".reserve(");
                    _write_unsigned(state, _below(state, 9));
                    _write(state, narrow ? "))" : ")");
                }
                _count(state, construct_t::array_method);
                return;
            }
            if (planted)
            {
                state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
            }
            else
            {
                // `insert`'s index may be the length; `remove`'s must be under it, and `swap`'s two of 0 and 1 too.
                _write(state, "if ");
                _write_name(state, "v_", variable.number);
                _write(state, which == 0 ? ".length() >= " : ".length() > ");
                _write_unsigned(state, which == 2 ? 1 : at);
                _write(state, " {\n");
                state->indent++;
                _write_indent(state);
            }
            if (which == 1)
            {
                _write(state, "_ = ");
            }
            _write_name(state, "v_", variable.number);
            _write(state, which == 0 ? ".insert(" : which == 1 ? ".remove(" : ".swap(");
            if (which == 2)
            {
                _write(state, "0, ");
            }
            if (planted)
            {
                _write_name(state, "v_", variable.number);
                _write(state, which == 0 ? ".length() + 1" : ".length()");
            }
            else
            {
                _write_unsigned(state, which == 2 ? 1 : at);
            }
            if (which == 0)
            {
                _write(state, ", ");
                _element_expression(state, element);
            }
            _write(state, ")");
            if (!planted)
            {
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
            }
            _count(state, construct_t::array_method);
        }

        // An array's statement: a local declared, or an empty one popped where traps are planted; a push; a pop guarded
        // by the length; an element stored, guarded by the length or planted past it; the local assigned; a method
        // (005/06-2c); or, not too deep, a by-value walk of it, with positions at a rate, the body a loop's, which may
        // push onto the array it walks; or, one time in three where the holder is, and three in four while a holder
        // local is held, the holder's statement (005/06-2a: at one in four and one in two, field array stores were too
        // rare).
        static bool _element_call(_state_t *state);

        static void _array_statement(_state_t *state, uint32_t depth)
        {
            _variable_t holder = {};
            bool holding = _holder_here(state) && _pick_variable(state, _HOLDER, true, &holder);
            if (_holder_here(state) && (holding ? _below(state, 4) != 0 : _below(state, 3) == 0))
            {
                _holder_statement(state);
                return;
            }
            // A local's type two times in three, where one is held, so its push, store, walk or pop has it to work on.
            _variable_t local = {};
            type_t type = _below(state, 3) != 0 && _held_array(state, &local) ? local.type : _array_type(state);
            type_t element = _element_of(type);
            _variable_t variable = {};
            bool held = _pick_variable(state, type, true, &variable);
            // With a local held, one time in six, a call passing an element of an array in scope where a function
            // takes one (06-3).
            if (held && _below(state, 6) == 0 && _element_call(state))
            {
                return;
            }
            // With a local held: a push and a store 3 times in 16 each, a walk 4 (005/11 R3, from 2, 2 and 3 in
            // 13), a method 2, a declaration 2, an assignment 1 and a pop 1.
            uint32_t draw = held ? _below(state, 16) : 0;
            uint32_t pick = draw < 2 ? 0 : draw < 5 ? 1 : draw < 8 ? 2 : draw < 9 ? 3 : draw < 13 ? 4 : draw < 14 ? 5 : 6;
            if (pick == 6)
            {
                _array_method_statement(state, variable, type, element);
                return;
            }
            if (pick == 5)
            {
                _write(state, "if ");
                _write_name(state, "v_", variable.number);
                _write(state, ".length() > 0 {\n");
                state->indent++;
                _write_indent(state);
                _write(state, "_ = ");
                _write_name(state, "v_", variable.number);
                _write(state, ".pop()\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
                _count(state, construct_t::array_pop);
                return;
            }
            bool deep = depth >= state->options.statement_depth || _spent(state);
            if (pick == 4 && (deep || !_has(state, FEATURE_LOOPS) || state->in_defer))
            {
                pick = 1;
            }
            if (pick == 0)
            {
                uint32_t number = state->next_name + 1;
                _write_name(state, "v_", number);
                _write(state, " := ");
                state->next_name++;
                if (_has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
                {
                    // An empty array popped: `array_empty` (09).
                    _write_type(state, type);
                    _write(state, "{}\n");
                    _write_indent(state);
                    _write(state, "_ = ");
                    _write_name(state, "v_", number);
                    _write(state, ".pop()");
                    _count(state, construct_t::array_pop);
                    state->program->planted[static_cast<uint32_t>(trap_t::array_empty)]++;
                }
                else
                {
                    _array_expression(state, type);
                }
                _declare_as(state, number, type);
                return;
            }
            if (pick == 1)
            {
                _write_name(state, "v_", variable.number);
                _write(state, ".push(");
                _element_expression(state, element);
                _write(state, ")");
                _count(state, construct_t::array_push);
                return;
            }
            if (pick == 2)
            {
                bool planted = _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
                uint32_t at = _below(state, 2);
                if (planted)
                {
                    state->program->planted[static_cast<uint32_t>(trap_t::index_out_of_bounds)]++;
                }
                else
                {
                    _write(state, "if ");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length() > ");
                    _write_unsigned(state, at);
                    _write(state, " {\n");
                    state->indent++;
                    _write_indent(state);
                }
                _write_name(state, "v_", variable.number);
                _write(state, "[");
                if (planted)
                {
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()");
                }
                else
                {
                    _bound_index(state, at);
                }
                _write(state, "]");
                uint32_t form = _below(state, 3);
                if (ir::same(element, ir::TYPE_INT32) && form == 2)
                {
                    _write(state, "++");
                }
                else if (ir::same(element, _STRING) && form != 0)
                {
                    _write(state, " += ");
                    _string_literal(state);
                }
                else if (ir::same(element, ir::TYPE_INT32) && form == 1)
                {
                    _write(state, " += ");
                    _element_expression(state, element);
                }
                else
                {
                    _write(state, " = ");
                    _element_expression(state, element);
                }
                if (!planted)
                {
                    _write(state, "\n");
                    state->indent--;
                    _write_indent(state);
                    _write(state, "}");
                }
                _count(state, construct_t::array_store);
                return;
            }
            if (pick == 3)
            {
                _write_name(state, "v_", variable.number);
                _write(state, " = ");
                _array_expression(state, type);
                return;
            }
            uint32_t label = _label(state);
            uint32_t marked = state->scope.count;
            // A reference walk one time in two (06-3; 005/11 R3, from one in three), `&` or `&mutable` alike, with no
            // positions; its array is out of scope in the body, which E1101 refuses to name it, and a `&mutable` one's
            // variable is assignable.
            uint32_t reference = _below(state, 2) == 0 ? 1 + _below(state, 2) : 0;
            bool positions = reference == 0 && _below(state, 3) == 0;
            _write(state, "for ");
            if (positions)
            {
                _write_name(state, "v_", _declare(state, ir::TYPE_INT32, false));
                _write(state, ", ");
            }
            _write(state, reference == 2 ? "&mutable " : reference == 1 ? "&" : "");
            _write_name(state, "v_", _declare(state, element, reference == 2));
            _write(state, " in ");
            _write_name(state, "v_", variable.number);
            _write(state, " ");
            _count(state, reference != 0 ? construct_t::array_reference_loop : construct_t::array_loop);
            _hidden_t hidden = _hide(state, variable.number, reference != 0 ? marked : 0);
            _loop_body(state, depth, label, 0, 0);
            _unhide(state, hidden);
            state->scope.count = marked;
        }

        static bool _expression(_state_t *state, type_t type, uint32_t depth)
        {
            if (_is_structure(type))
            {
                return _structure_expression(state, type, depth);
            }
            // An enum's value or a match, one time in twelve, where they may be written (005/03 R11): a program without
            // the features draws as before.
            bool varying_match = false;
            if ((_enums_here(state) || _matches_here(state)) && depth > 0 && !_spent(state) && _below(state, 12) == 0 && _enum_or_match(state, type, depth, &varying_match))
            {
                return varying_match;
            }
            // An optional's value taken out, one time in ten, where they may be written (005/04 R10).
            if (_optionals_here(state) && depth > 0 && !_spent(state) && _below(state, 10) == 0)
            {
                return _unwrapped(state, type, depth);
            }
            // A result's, one time in twelve, of its `T` or a `bool` (R10).
            if (_results_here(state) && depth > 0 && !_spent(state) && (ir::same(type, state->result_type) || ir::same(type, ir::TYPE_BOOL)) && _below(state, 12) == 0)
            {
                return _result_value(state, type, depth);
            }
            // A string's `int` or `bool`, one time in ten (005/05).
            if (_strings_here(state) && depth > 0 && !_spent(state) && (ir::same(type, ir::TYPE_INT32) || ir::same(type, ir::TYPE_BOOL)) && _below(state, 10) == 0)
            {
                return _string_value(state, type);
            }
            // An array's `int` or `bool`, one time in ten (005/06-1).
            if (_arrays_here(state) && depth > 0 && !_spent(state) && (ir::same(type, ir::TYPE_INT32) || ir::same(type, ir::TYPE_BOOL)) && _below(state, 10) == 0)
            {
                return _array_value(state, type);
            }
            // A distinct value converted back to its base, one time in ten, or two of one compared for a `bool`, where
            // the root's distinct types may be written (02 R9). The whole is recorded as an expression of `type`, which
            // the reducer may replace; the distinct values in it are not, since no literal of `type` stands for them.
            bool boolean = ir::same(type, ir::TYPE_BOOL);
            uint32_t distinct = _defined_here(state) && depth > 0 && _below(state, 10) == 0 ? (boolean ? (state->distincts.count > 0 ? _below(state, state->distincts.count) : UINT32_MAX) : _over(state, state->distincts, type)) : UINT32_MAX;
            if (distinct != UINT32_MAX)
            {
                uint32_t first = _here(state);
                bool varying = false;
                if (boolean)
                {
                    _write(state, "(");
                    varying = _distinct_value(state, distinct, depth - 1);
                    _write(state, _below(state, 2) == 0 ? " < " : " == ");
                    varying = _distinct_value(state, distinct, depth - 1) || varying;
                    _write(state, ")");
                    _count(state, construct_t::distinct_operation);
                }
                else
                {
                    _write(state, _type_name(state, type));
                    _write(state, "(");
                    varying = _distinct_value(state, distinct, depth - 1);
                    _write(state, ")");
                    _count(state, construct_t::distinct_conversion);
                }
                _record(state, first, range_kind_t::expression, type);
                return varying;
            }
            if (depth == 0 || _spent(state) || _below(state, 4) == 0)
            {
                return _leaf(state, type, depth);
            }
            uint32_t first = _here(state);
            bool varying = false;
            if (_has(state, FEATURE_TERNARY) && _below(state, 12) == 0)
            {
                varying = _ternary(state, type, depth);
            }
            else if (_has(state, FEATURE_TERNARY) && !ir::same(type, ir::TYPE_BOOL) && _below(state, 16) == 0)
            {
                varying = _waiting(state, type, depth);
            }
            else if (ir::same(type, ir::TYPE_BOOL) && _structures_here(state) && _below(state, 6) == 0)
            {
                varying = _structure_comparison(state, depth);
            }
            else if (ir::same(type, ir::TYPE_BOOL) && _below(state, 4) == 0)
            {
                varying = _logic(state, depth);
            }
            else
            {
                const production_t *chosen = nullptr;
                uint32_t count = 0;
                for (const production_t &production : _PRODUCTIONS)
                {
                    bool fits = production.shape == shape_t::comparison ? ir::same(type, ir::TYPE_BOOL) : production.shape == shape_t::conversion || production.shape == shape_t::deliberate ? !ir::same(type, ir::TYPE_BOOL)
                                                                                                                                                                                             : _serves(production, type);
                    // A `math` function weighs six (005/11 R3): one of the table's many rows each, they were the
                    // census's thinnest, 1 to 4 a seed on the reading's six.
                    uint32_t weight = ir::is_math_operation(production.opcode) ? 6 : 1;
                    if (fits && _allowed(state, production))
                    {
                        count += weight;
                        chosen = _below(state, count) < weight ? &production : chosen;
                    }
                }
                if (!chosen)
                {
                    return _leaf(state, type, depth);
                }
                varying = _production(state, *chosen, type, depth);
            }
            _record(state, first, range_kind_t::expression, type);
            return varying;
        }

        // ---- statements ---------------------------------------------------------------------------------------------

        static void _statements(_state_t *state, uint32_t depth, uint32_t count);

        static void _block(_state_t *state, uint32_t depth, uint32_t count)
        {
            uint32_t marked = state->scope.count;
            _write(state, "{\n");
            state->indent++;
            _statements(state, depth, count);
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            state->scope.count = marked;
        }

        // `v := e`: a new local of a type the mask allows. A struct one time in three is a copy of a variable of its
        // type, a field of the copy then assigned, so the copy and its source must differ (R13).
        static void _declaration(_state_t *state, uint32_t depth)
        {
            type_t type = _value_type(state);
            uint32_t mark = _here(state);
            _write(state, "v_");
            uint32_t number = state->next_name + 1;
            _write_unsigned(state, number);
            _write(state, " := ");
            PYCO_SCRIPT_UNUSED(mark);
            // Declared after its value, which may not read it.
            state->next_name++;
            _variable_t source = {};
            bool copied = _is_structure(type) && _below(state, 3) == 0 && !state->options.literal_leaves && _pick_variable(state, type, false, &source);
            if (copied)
            {
                _write_name(state, "v_", source.number);
            }
            else
            {
                _expression(state, type, state->options.expression_depth);
            }
            _variable_t variable = {.number = number, .type = type, .assignable = true};
            state->kept = state->kept && core::push(&state->scope, variable);
            _count_type(state, type);
            _path_t path = {};
            uint32_t fields = copied ? _paths_of(state, variable, ir::TYPE_NONE, UINT32_MAX, &path) : 0;
            if (fields > 0)
            {
                _paths_of(state, variable, ir::TYPE_NONE, _below(state, fields), &path);
                _write(state, "\n");
                _write_indent(state);
                _write_path(state, path);
                _write(state, " = ");
                _expression(state, path.type, 2);
                _count(state, construct_t::copy_changed);
            }
            PYCO_SCRIPT_UNUSED(depth);
        }

        // A struct's assignment (R13): the whole of an assignable struct variable one time in six, or one of its
        // scalar fields, a float field seven times in eight a NaN made from the field itself, a run's value, so no
        // constant folds it. False when there is no such variable.
        static bool _structure_assignment(_state_t *state)
        {
            if (_below(state, 6) == 0)
            {
                type_t type = _structure_type(state);
                _variable_t target = {};
                if (!_pick_variable(state, type, true, &target))
                {
                    return false;
                }
                _write_name(state, "v_", target.number);
                _write(state, " = ");
                _structure_expression(state, type, state->options.expression_depth);
                return true;
            }
            // A float field first seven times in eight, where floats are drawn, so NaN fields are met (005/06-2a: at
            // one in two, seed 113 wrote 1 in 400 programs).
            _path_t path = {};
            type_t wanted = _has(state, FEATURE_FLOATS) && _below(state, 8) != 0 ? (_below(state, 2) == 0 ? ir::TYPE_FLOAT32 : ir::TYPE_FLOAT64) : ir::TYPE_NONE;
            if (!_pick_path(state, wanted, true, &path) && (ir::same(wanted, ir::TYPE_NONE) || !_pick_path(state, ir::TYPE_NONE, true, &path)))
            {
                return false;
            }
            _write_path(state, path);
            _write(state, " = ");
            if (ir::is_float(path.type) && _below(state, 8) != 0)
            {
                // (x - x) / (x - x): 0/0 for a finite x, an infinity's difference for an infinite one: NaN either way.
                const char *const between[] = {"((", " - ", ") / (", " - ", "))"};
                for (uint32_t part = 0; part < 4; part++)
                {
                    _write(state, between[part]);
                    _write_path(state, path);
                }
                _write(state, between[4]);
                _count(state, construct_t::not_a_number);
                return true;
            }
            _expression(state, path.type, state->options.expression_depth);
            _count(state, construct_t::field_write);
            return true;
        }

        static void _assignment(_state_t *state)
        {
            // A struct's two times in three where structs are (005/06-2a: at one in three, NaN fields were too rare).
            if (_structures_here(state) && _below(state, 3) != 0 && _structure_assignment(state))
            {
                return;
            }
            type_t type = _type(state, true);
            _variable_t target = {};
            if (!_pick_variable(state, type, true, &target))
            {
                _declaration(state, 0);
                return;
            }
            _write_name(state, "v_", target.number);
            if (ir::is_integer(type) && _has(state, FEATURE_BITS) && _below(state, 3) == 0)
            {
                // A compound assignment that never traps: a bit operator, or a shift by a masked count.
                uint32_t pick = _below(state, 4);
                const char *const operators[] = {" ^= ", " |= ", " &= ", " <<= "};
                _write(state, operators[pick]);
                if (pick == 3)
                {
                    _write(state, "(");
                    _expression(state, _integer_type(state), 2);
                    _write(state, " & ");
                    _write_unsigned(state, ir::bit_width(type) - 1);
                    _write(state, ")");
                }
                else
                {
                    _expression(state, type, 2);
                }
                _count(state, construct_t::compound_assignment);
                return;
            }
            if (ir::is_float(type) && _below(state, 3) == 0)
            {
                _write(state, _below(state, 2) == 0 ? " += " : " *= ");
                _expression(state, type, 2);
                _count(state, construct_t::compound_assignment);
                return;
            }
            _write(state, " = ");
            _expression(state, type, state->options.expression_depth);
        }

        // `v_a, v_b = v_b, v_a` on two assignable values of one type, the type an assignable variable's.
        static void _swap(_state_t *state)
        {
            _variable_t first = {};
            _variable_t second = {};
            bool found = false;
            for (uint32_t attempt = 0; attempt < 4 && !found; attempt++)
            {
                const _variable_t &drawn = state->scope.data[_below(state, state->scope.count)];
                found = drawn.assignable && _pick_variable(state, drawn.type, true, &second) && second.number != drawn.number;
                first = drawn;
            }
            if (!found)
            {
                _assignment(state);
                return;
            }
            _write_name(state, "v_", first.number);
            _write(state, ", ");
            _write_name(state, "v_", second.number);
            _write(state, " = ");
            _write_name(state, "v_", second.number);
            _write(state, ", ");
            _write_name(state, "v_", first.number);
            _count(state, construct_t::multiple_assignment);
        }

        // Whether a call statement may name `function` here: an earlier function, visible, not recursive.
        static bool _callable(const _state_t *state, const _function_t &function)
        {
            bool earlier = state->current == UINT32_MAX || function.number < state->functions.data[state->current].number;
            bool visible = function.module == state->module || (state->module == 0 && function.exported);
            return earlier && visible && !function.recursive && (state->mixes || !(function.hosted || function.calls_host));
        }

        // Whether one of `function`'s `&mutable` arguments, its receiver aside, can be a field path in scope.
        static bool _takes_a_path(const _state_t *state, const _function_t &function)
        {
            bool found = false;
            for (uint32_t parameter = function.method ? 1 : 0; parameter < function.parameter_count && !found; parameter++)
            {
                found = function.modes[parameter] == _mode_t::mutable_reference && _path_count(state, function.parameters[parameter], true) > 0;
            }
            return found;
        }

        // How many array variables in scope have `element` as their element, assignable ones alone when asked. Draws
        // nothing.
        static uint32_t _element_roots(const _state_t *state, type_t element, bool assignable)
        {
            uint32_t found = 0;
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                found += _is_array(variable.type) && ir::same(_element_of(variable.type), element) && (!assignable || variable.assignable) ? 1 : 0;
            }
            return found;
        }

        // Whether one of `function`'s `&mutable` or `&` arguments can be an element of an array in scope, a mutable
        // method's receiver among them and a plain one's not.
        static bool _takes_an_element(const _state_t *state, const _function_t &function)
        {
            bool found = false;
            for (uint32_t parameter = 0; parameter < function.parameter_count && !found; parameter++)
            {
                bool writable = function.modes[parameter] == _mode_t::mutable_reference;
                bool reference = function.modes[parameter] == _mode_t::reference && !(function.method && parameter == 0);
                found = (writable || reference) && _element_roots(state, function.parameters[parameter], writable) > 0;
            }
            return found;
        }

        // An array variable in scope whose element is `element`, assignable when asked, none of the first `count` of
        // `taken`, picked at random; 0 when there is none.
        static uint32_t _element_root(_state_t *state, type_t element, bool assignable, const uint32_t *taken, uint32_t count)
        {
            uint32_t found = 0;
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                uint32_t chosen = pass == 1 && found > 0 ? _below(state, found) : 0;
                for (uint32_t index = 0; index < state->scope.count; index++)
                {
                    const _variable_t &variable = state->scope.data[index];
                    bool fits = _is_array(variable.type) && ir::same(_element_of(variable.type), element) && (!assignable || variable.assignable);
                    for (uint32_t earlier = 0; earlier < count && fits; earlier++)
                    {
                        fits = taken[earlier] != variable.number;
                    }
                    if (fits && pass == 0)
                    {
                        found++;
                    }
                    else if (fits && chosen-- == 0)
                    {
                        return variable.number;
                    }
                }
                if (found == 0)
                {
                    return 0;
                }
            }
            return 0;
        }

        // A call as a statement: a function of no result, `_ = f(...)`, or `v_a, v_b := f(...)`, with `&mutable`
        // arguments, each a distinct assignable variable, declared first when there is none. Where structs are, among
        // the functions an argument of which can be a field path when there is one, so field references are met
        // (005/06-2a: at the draw among all, seeds 116 and 124 wrote 2 in 400 programs; at one time in two, seed 4).
        static void _write_call(_state_t *state, const _function_t *callee, bool elements);

        static bool _call_statement(_state_t *state)
        {
            // Toward the functions an argument of which can be an element, one time in two where arrays are (06-3),
            // else toward those one of which can be a field path, where structs are.
            uint32_t count = 0;
            uint32_t takers = 0;
            uint32_t element_takers = 0;
            bool pathing = _structures_here(state);
            bool elements = _arrays_here(state) && _below(state, 2) == 0;
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                const _function_t &function = state->functions.data[index];
                bool callable = _callable(state, function);
                count += callable ? 1 : 0;
                takers += callable && pathing && _takes_a_path(state, function) ? 1 : 0;
                element_takers += callable && elements && _takes_an_element(state, function) ? 1 : 0;
            }
            if (count == 0)
            {
                return false;
            }
            // Drawn for elements and no array in scope holds one a callable function takes: a one-element array local
            // of such a parameter's type, on a line of its own, so the draw meets element arguments as it means to.
            // (06-3: at the arrays in scope alone, a run met them once or none, seed 245246136517617380 none in its
            // programs.)
            if (elements && element_takers == 0)
            {
                uint32_t candidates = 0;
                for (uint32_t pass = 0; pass < 2; pass++)
                {
                    uint32_t chosen = pass == 1 ? _below(state, candidates) : 0;
                    for (uint32_t index = 0; index < state->functions.count && (pass == 0 || candidates > 0); index++)
                    {
                        const _function_t &function = state->functions.data[index];
                        for (uint32_t parameter = function.method ? 1 : 0; parameter < function.parameter_count && _callable(state, function); parameter++)
                        {
                            type_t array = {};
                            bool fits = function.modes[parameter] != _mode_t::value && _array_holding(state, function.parameters[parameter], &array);
                            if (fits && pass == 0)
                            {
                                candidates++;
                            }
                            else if (fits && chosen-- == 0)
                            {
                                uint32_t first = _here(state);
                                uint32_t made = _declare(state, array, true);
                                _write_name(state, "v_", made);
                                _write(state, " := [");
                                _element_expression(state, function.parameters[parameter]);
                                _write(state, "]\n");
                                _record(state, first, range_kind_t::statement, {});
                                _write_indent(state);
                                candidates = 0; // done
                                index = state->functions.count;
                                break;
                            }
                        }
                    }
                    if (candidates == 0)
                    {
                        break;
                    }
                }
                for (uint32_t index = 0; index < state->functions.count; index++)
                {
                    const _function_t &function = state->functions.data[index];
                    element_takers += _callable(state, function) && _takes_an_element(state, function) ? 1 : 0;
                }
            }
            elements = element_takers > 0;
            bool toward = !elements && takers > 0;
            uint32_t chosen = _below(state, elements ? element_takers : toward ? takers : count);
            const _function_t *callee = nullptr;
            for (uint32_t index = 0; index < state->functions.count && !callee; index++)
            {
                const _function_t &function = state->functions.data[index];
                bool taken = elements ? _takes_an_element(state, function) : !toward || _takes_a_path(state, function);
                if (_callable(state, function) && taken && chosen-- == 0)
                {
                    callee = &function;
                }
            }
            _write_call(state, callee, elements);
            return true;
        }

        // A call of a function an argument of which can be an element of an array in scope (06-3), written as a
        // statement, where there is one; false when there is none.
        static bool _element_call(_state_t *state)
        {
            uint32_t takers = 0;
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                takers += _callable(state, state->functions.data[index]) && _takes_an_element(state, state->functions.data[index]) ? 1 : 0;
            }
            if (takers == 0)
            {
                return false;
            }
            uint32_t chosen = _below(state, takers);
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                const _function_t &function = state->functions.data[index];
                if (_callable(state, function) && _takes_an_element(state, function) && chosen-- == 0)
                {
                    _write_call(state, &function, true);
                    return true;
                }
            }
            return false;
        }

        // `callee` called as a statement (`_call_statement`), its arguments elements wherever they can be when
        // `elements` says the callee was drawn for them.
        static void _write_call(_state_t *state, const _function_t *callee, bool elements)
        {
            _note_callee(state, *callee);
            // The `&mutable` arguments first, each a distinct assignable variable of its type.
            uint32_t mutable_variables[_PARAMETERS_MOST] = {};
            _path_t paths[_PARAMETERS_MOST] = {};
            bool pathed[_PARAMETERS_MOST] = {};
            bool elemented[_PARAMETERS_MOST] = {}; // an element of the array `mutable_variables` names, `v[0]` (06-3)
            bool mutating = false;
            for (uint32_t parameter = 0; parameter < callee->parameter_count; parameter++)
            {
                if (callee->modes[parameter] != _mode_t::mutable_reference)
                {
                    continue;
                }
                mutating = true;
                uint32_t found = 0;
                // A field path of the parameter's type whenever there is one, its root no other `&mutable` argument's
                // (E0511), so its reference is a field's (R22). (005/06-2a: at one in two, a struct local with a field
                // of the parameter's type being rare beside arrays, seeds 117, 123 and 125 wrote none in 400 programs;
                // at three in four, field references' least count over seeds 13 and 101 to 130 was 6.)
                // An element of an assignable array where one is, always when the callee was drawn for it and else one
                // time in two (06-3), its root no other `&mutable` argument's (E0511); else a field path.
                if (_arrays_here(state) && (elements || _below(state, 2) == 0))
                {
                    found = _element_root(state, callee->parameters[parameter], true, mutable_variables, parameter);
                    elemented[parameter] = found != 0;
                }
                if (found == 0 && _structures_here(state) && _pick_path(state, callee->parameters[parameter], true, &paths[parameter]))
                {
                    bool taken = false;
                    for (uint32_t earlier = 0; earlier < parameter; earlier++)
                    {
                        taken = taken || mutable_variables[earlier] == paths[parameter].root;
                    }
                    found = taken ? 0 : paths[parameter].root;
                    pathed[parameter] = !taken;
                }
                for (uint32_t index = 0; index < state->scope.count && found == 0; index++)
                {
                    const _variable_t &variable = state->scope.data[index];
                    bool taken = false;
                    for (uint32_t earlier = 0; earlier < parameter; earlier++)
                    {
                        taken = taken || mutable_variables[earlier] == variable.number;
                    }
                    found = variable.assignable && ir::same(variable.type, callee->parameters[parameter]) && !taken && _below(state, 2) == 0 ? variable.number : 0;
                }
                if (found == 0)
                {
                    // A new local for it, on a line of its own.
                    uint32_t first = _here(state);
                    found = _declare(state, callee->parameters[parameter], true);
                    _write_name(state, "v_", found);
                    _write(state, " := ");
                    _literal(state, callee->parameters[parameter]);
                    _write(state, "\n");
                    _record(state, first, range_kind_t::statement, {});
                    _write_indent(state);
                }
                mutable_variables[parameter] = found;
            }
            // A `&` argument an element of any array where nothing is passed `&mutable`, always when the callee was
            // drawn for it and else one time in four (06-3); a plain method's receiver stays an expression.
            for (uint32_t parameter = callee->method ? 1 : 0; parameter < callee->parameter_count && !mutating && _arrays_here(state); parameter++)
            {
                if (callee->modes[parameter] == _mode_t::reference && (elements || _below(state, 4) == 0))
                {
                    mutable_variables[parameter] = _element_root(state, callee->parameters[parameter], false, nullptr, 0);
                    elemented[parameter] = mutable_variables[parameter] != 0;
                }
            }
            // Each array an element is taken of guarded by its length, the call inside the guard, so it declares no
            // result.
            bool guarded = false;
            for (uint32_t parameter = 0; parameter < callee->parameter_count; parameter++)
            {
                if (!elemented[parameter])
                {
                    continue;
                }
                _write(state, guarded ? " && " : "if ");
                _write_name(state, "v_", mutable_variables[parameter]);
                _write(state, ".length() > 0");
                guarded = true;
            }
            if (guarded)
            {
                _write(state, " {\n");
                state->indent++;
                _write_indent(state);
                _count(state, construct_t::element_argument);
            }
            // Its results: none, one or several, discarded or declared. A declared one is in scope after the call, so
            // its arguments never read it, and one at least is declared, since `_ := ` is E0404.
            uint32_t declared[_RESULTS_MOST] = {};
            bool declaring = callee->result_count > 1 && _below(state, 2) == 0 && !guarded;
            if (declaring)
            {
                for (uint32_t result = 0; result < callee->result_count; result++)
                {
                    _write(state, result > 0 ? ", " : "");
                    if (_below(state, 4) == 0 && result + 1 < callee->result_count)
                    {
                        _write(state, "_");
                        continue;
                    }
                    declared[result] = _name(state);
                    _write_name(state, "v_", declared[result]);
                }
                _write(state, " := ");
                _count(state, construct_t::several_results);
            }
            else if (callee->result_count > 0)
            {
                _write(state, "_ = ");
                _count(state, construct_t::discard);
            }
            // A method's receiver stands before its name, unmarked: a mutable one its path or variable, a plain one
            // in parentheses, a literal when the call passes anything `&mutable` (02 R2, R3).
            uint32_t first = 0;
            if (callee->method)
            {
                bool mutable_method = callee->modes[0] == _mode_t::mutable_reference;
                if (mutable_method && pathed[0])
                {
                    _write_path(state, paths[0]);
                }
                else if (mutable_method && elemented[0])
                {
                    _write_name(state, "v_", mutable_variables[0]);
                    _write(state, "[0]");
                }
                else if (mutable_method)
                {
                    _write_name(state, "v_", mutable_variables[0]);
                }
                else
                {
                    _write(state, "(");
                    if (mutating)
                    {
                        _literal(state, callee->parameters[0]);
                    }
                    else
                    {
                        _expression(state, callee->parameters[0], 2);
                    }
                    _write(state, ")");
                }
                _write(state, ".");
                _write_name(state, "f_", callee->number);
                _count(state, mutable_method ? construct_t::mutable_method_call : construct_t::method_call);
                first = 1;
            }
            else
            {
                _write_callee(state, *callee);
            }
            // Its `&mutable` roots and element arguments' arrays lent while its arguments are written.
            uint32_t lent_before = state->lent_count;
            for (uint32_t parameter = 0; parameter < callee->parameter_count && state->lent_count < 256; parameter++)
            {
                if (mutable_variables[parameter] != 0)
                {
                    state->lent[state->lent_count++] = mutable_variables[parameter];
                }
            }
            _open_arguments(state, *callee);
            for (uint32_t parameter = first; parameter < callee->parameter_count; parameter++)
            {
                _write(state, parameter > first ? ", " : "");
                if (callee->modes[parameter] == _mode_t::mutable_reference && pathed[parameter])
                {
                    _write(state, "&mutable ");
                    _write_path(state, paths[parameter]);
                    _count(state, construct_t::field_reference);
                }
                else if (elemented[parameter])
                {
                    _write(state, callee->modes[parameter] == _mode_t::mutable_reference ? "&mutable " : ""); // a `&` one bare (E0522)
                    _write_name(state, "v_", mutable_variables[parameter]);
                    _write(state, "[");
                    _bound_index(state, 0);
                    _write(state, "]");
                }
                else if (callee->modes[parameter] == _mode_t::mutable_reference)
                {
                    _write(state, "&mutable ");
                    _write_name(state, "v_", mutable_variables[parameter]);
                }
                else if (mutating && callee->modes[parameter] == _mode_t::reference)
                {
                    // A `&` argument never names a variable passed `&mutable` in the same call (E0511).
                    _literal(state, callee->parameters[parameter]);
                }
                else
                {
                    _expression(state, callee->parameters[parameter], 2);
                }
            }
            _write(state, ")");
            state->lent_count = lent_before;
            if (guarded)
            {
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
            }
            for (uint32_t result = 0; declaring && result < callee->result_count; result++)
            {
                if (declared[result] != 0)
                {
                    _variable_t variable = {.number = declared[result], .type = callee->results[result], .assignable = true};
                    state->kept = state->kept && core::push(&state->scope, variable);
                    _count_type(state, callee->results[result]);
                }
            }
            _count(state, construct_t::call);
        }

        static void _if(_state_t *state, uint32_t depth)
        {
            _write(state, "if ");
            _expression(state, ir::TYPE_BOOL, 3);
            _write(state, " ");
            _block(state, depth + 1, 1 + _below(state, 3));
            _count(state, construct_t::if_statement);
            while (_below(state, 3) == 0)
            {
                _write(state, " else ");
                _count(state, construct_t::else_branch);
                if (_below(state, 2) == 0)
                {
                    _write(state, "if ");
                    _expression(state, ir::TYPE_BOOL, 3);
                    _write(state, " ");
                    _block(state, depth + 1, 1 + _below(state, 3));
                    continue;
                }
                _block(state, depth + 1, 1 + _below(state, 3));
                break;
            }
        }

        // A loop's label, when jumps are drawn and none of its enclosing loops has the same: each label is new.
        static uint32_t _label(_state_t *state)
        {
            if (!_has(state, FEATURE_JUMPS) || _below(state, 3) != 0)
            {
                return 0;
            }
            uint32_t label = _name(state);
            _write_name(state, "l_", label);
            _write(state, ": ");
            _count(state, construct_t::label);
            return label;
        }

        // A loop's body, after its counter's increment when it has one.
        static void _loop_body(_state_t *state, uint32_t depth, uint32_t label, uint32_t counter, uint32_t bound)
        {
            state->kept = state->kept && core::push(&state->labels, label);
            state->loop_depth++;
            uint32_t marked = state->scope.count;
            _write(state, "{\n");
            state->indent++;
            if (counter != 0)
            {
                _write_indent(state);
                _write_name(state, "v_", counter);
                _write(state, " += 1\n");
                if (bound != 0)
                {
                    _write_indent(state);
                    _write(state, "if v_");
                    _write_unsigned(state, counter);
                    _write(state, " > ");
                    _write_unsigned(state, bound);
                    _write(state, " {\n");
                    state->indent++;
                    _write_indent(state);
                    _write(state, "break\n");
                    state->indent--;
                    _write_indent(state);
                    _write(state, "}\n");
                }
            }
            _statements(state, depth + 1, 1 + _below(state, 3));
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            state->scope.count = marked;
            state->loop_depth--;
            state->labels.count--;
        }

        static void _loop(_state_t *state, uint32_t depth)
        {
            uint32_t pick = _below(state, 3);
            uint32_t bound = 1 + _below(state, 5);
            if (pick == 2)
            {
                // `for v in low ..< high`, of literals of one integer type, its variable read-only.
                type_t type = _integer_type(state);
                const char *name = _type_name(state, type);
                uint32_t label = _label(state);
                uint32_t number = _declare(state, type, false);
                // R13: a step, half the time, a constant or a value made at run time (a literal slice's length, which
                // no constant folds), up, or down from the bound of a signed type; a zero made at run time where traps
                // are planted.
                bool stepped = _below(state, 2) == 0;
                bool down = stepped && ir::is_signed(type) && _below(state, 2) == 0;
                uint32_t low = _below(state, 3);
                _write(state, "for ");
                _write_name(state, "v_", number);
                _write(state, " in ");
                _write(state, name);
                _write(state, "(");
                _write_unsigned(state, down ? bound : low);
                _write(state, _below(state, 2) == 0 ? ") ..< " : ") ..= ");
                _write(state, name);
                _write(state, "(");
                _write_unsigned(state, down ? low : bound);
                _write(state, ") ");
                if (stepped)
                {
                    uint32_t size = 1 + _below(state, 3);
                    uint32_t form = _below(state, 2);
                    bool zero = _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
                    _write(state, down ? "by -" : "by ");
                    _write(state, name);
                    _write(state, "(");
                    if (zero)
                    {
                        _write(state, "(\"x\"[0 ..< 0]).length()");
                        state->program->planted[static_cast<uint32_t>(trap_t::invalid_step)]++;
                    }
                    else if (form == 0)
                    {
                        _write_unsigned(state, size);
                    }
                    else
                    {
                        _write(state, "(\"abc\"[0 ..< ");
                        _write_unsigned(state, size);
                        _write(state, "]).length()");
                    }
                    _write(state, ") ");
                    _count(state, construct_t::range_step);
                }
                _count(state, construct_t::for_loop);
                _loop_body(state, depth, label, 0, 0);
                state->scope.count--;
                return;
            }
            // A counter of its own, which nothing else assigns, raised first in the body.
            uint32_t counter = _declare(state, ir::TYPE_INT32, false);
            _write_name(state, "v_", counter);
            _write(state, " := 0\n");
            _write_indent(state);
            uint32_t label = _label(state);
            if (pick == 0)
            {
                _write(state, "while v_");
                _write_unsigned(state, counter);
                _write(state, " < ");
                _write_unsigned(state, bound);
                _write(state, " ");
                _count(state, construct_t::while_loop);
                _loop_body(state, depth, label, counter, 0);
                return;
            }
            _write(state, "while ");
            _count(state, construct_t::endless_loop);
            // Planted, it has no bound, so the step budget ends it (budget_exhausted), and what follows is W0401's.
            bool planted = _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand);
            state->program->planted[static_cast<uint32_t>(trap_t::budget_exhausted)] += planted ? 1 : 0;
            _loop_body(state, depth, label, counter, planted ? 0 : bound);
        }

        // `break` or `continue`, of the innermost loop or of a labelled one around it, in an `if` so it ends its block.
        static void _jump(_state_t *state, uint32_t depth)
        {
            _write(state, "if ");
            _expression(state, ir::TYPE_BOOL, 2);
            _write(state, " {\n");
            state->indent++;
            _write_indent(state);
            bool leaving = _below(state, 2) == 0;
            _write(state, leaving ? "break" : "continue");
            _count(state, leaving ? construct_t::break_statement : construct_t::continue_statement);
            uint32_t labelled = 0;
            for (uint32_t index = 0; index < state->labels.count; index++)
            {
                labelled = state->labels.data[index] != 0 && _below(state, 2) == 0 ? state->labels.data[index] : labelled;
            }
            if (labelled != 0)
            {
                _write_name(state, " l_", labelled);
            }
            _write(state, "\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            PYCO_SCRIPT_UNUSED(depth);
        }

        // The current function's results, as `return` gives them.
        static void _return_values(_state_t *state)
        {
            const type_t *results = state->current == UINT32_MAX ? state->main_results : state->functions.data[state->current].results;
            uint32_t count = state->current == UINT32_MAX ? state->main_result_count : state->functions.data[state->current].result_count;
            _write(state, "return");
            for (uint32_t result = 0; result < count; result++)
            {
                _write(state, result == 0 ? " " : ", ");
                _expression(state, results[result], state->options.expression_depth);
            }
        }

        static void _early_return(_state_t *state)
        {
            _write(state, "if ");
            _expression(state, ir::TYPE_BOOL, 2);
            _write(state, " {\n");
            state->indent++;
            _write_indent(state);
            _return_values(state);
            _write(state, "\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            _count(state, construct_t::early_return);
        }

        // `defer { ... }`: assignments and calls alone, so nothing in it leaves it (E0416).
        static void _defer(_state_t *state)
        {
            _write(state, "defer {\n");
            state->indent++;
            bool deferring = state->in_defer;
            state->in_defer = true;
            uint32_t marked = state->scope.count;
            for (uint32_t index = 0; index < 1 + _below(state, 2); index++)
            {
                _write_indent(state);
                uint32_t first = _here(state);
                if (_below(state, 3) == 0 && _has(state, FEATURE_CALLS) && _call_statement(state))
                {
                    _write(state, "\n");
                }
                else
                {
                    _assignment(state);
                    _write(state, "\n");
                }
                _record(state, first, range_kind_t::statement, {});
            }
            state->scope.count = marked;
            state->in_defer = deferring;
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            _count(state, construct_t::defer);
        }

        static void _assert(_state_t *state)
        {
            _variable_t variable = {};
            if (_has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand) && _pick_variable(state, ir::TYPE_INT32, false, &variable))
            {
                // False whenever it runs, and never a constant: a variable's bits masked to zero are not one.
                _write(state, "assert((v_");
                _write_unsigned(state, variable.number);
                _write(state, " & 0) == 1");
                state->program->planted[static_cast<uint32_t>(trap_t::assertion_failed)]++;
            }
            else
            {
                // What holds for every value: an integer's bits exclusive-or'ed with themselves are zero. The value is
                // a local's, written once, so an expression that changes what it reads (a `pop()`, a mutable method's
                // call) is evaluated once: its text written twice read two values (l0620, seed 2751480363). The local
                // is in no scope, so no later draw changes.
                type_t type = _integer_type(state);
                uint32_t number = state->next_name + 1;
                state->next_name++;
                _write_name(state, "v_", number);
                _write(state, " := ");
                _expression(state, type, 1);
                _write(state, "\n");
                _write_indent(state);
                _write(state, "assert((");
                _write_name(state, "v_", number);
                _write(state, " ^ ");
                _write_name(state, "v_", number);
                _write(state, ") == ");
                _write(state, _type_name(state, type));
                _write(state, "(0)");
            }
            _write(state, ")");
            _count(state, construct_t::assert_statement);
        }

        // One statement on a line of its own, its range recorded.
        // A `match` statement (07, 005/03 R11), each arm a block.
        static void _match_statement(_state_t *state, uint32_t depth)
        {
            PYCO_SCRIPT_UNUSED(_match(state, {.statement = true, .type = ir::TYPE_NONE, .depth = depth}, 2));
            _count(state, construct_t::match_statement);
        }

        // In `main`, a case of a root enum with a struct in its payload, built in place, its struct a call's result
        // where a function gives one (AQ112), else an expression, a literal over variables among them (AQ111); then its
        // weight, as a statement on its own line. Few payloads were built from expressions with a struct in them, and
        // fewer from a call. Nothing where no enum's payload holds a struct.
        static void _payload_local(_state_t *state)
        {
            uint32_t enumeration = UINT32_MAX;
            uint32_t which = 0;
            uint32_t count = 0;
            for (uint32_t index = 0; _enums_here(state) && _structures_here(state) && index < state->enumerations.count; index++)
            {
                const _enumeration_t &row = state->enumerations.data[index];
                for (uint32_t at = 0; row.payloads && at < row.case_count; at++)
                {
                    bool holds = false;
                    for (uint32_t field = 0; field < row.field_counts[at]; field++)
                    {
                        holds = holds || _is_structure(row.fields[at][field]);
                    }
                    if (holds && _below(state, ++count) == 0)
                    {
                        enumeration = index;
                        which = at;
                    }
                }
            }
            if (enumeration == UINT32_MAX)
            {
                return;
            }
            const _enumeration_t enumerated = state->enumerations.data[enumeration];
            _write_indent(state);
            uint32_t first = _here(state);
            uint32_t local = _name(state);
            _write_name(state, "l_", local);
            _write(state, " := ");
            _write_name(state, "e_", enumerated.number);
            _write_name(state, ".c_", enumerated.cases[which]);
            for (uint32_t field = 0; field < enumerated.field_counts[which]; field++)
            {
                type_t type = enumerated.fields[which][field];
                _write(state, field == 0 ? "(" : ", ");
                if (!_is_structure(type) || !_has(state, FEATURE_CALLS) || !_call(state, type, 2))
                {
                    PYCO_SCRIPT_UNUSED(_expression(state, type, 2));
                }
                _write(state, field + 1 == enumerated.field_counts[which] ? ")" : "");
            }
            _write(state, "\n");
            _write_indent(state);
            uint32_t number = _name(state);
            _write_name(state, "v_", number);
            _write(state, " := ");
            _write_name(state, "l_", local);
            _write(state, ".weight()");
            _declare_as(state, number, ir::TYPE_INT32);
            _write(state, "\n");
            _record(state, first, range_kind_t::statement, {});
            _count(state, construct_t::case_value);
            _count(state, construct_t::enum_method_call);
        }

        // An enum's local, changed by its mutable method, then read (005/03 R11): `l := value`, `l.next()`, then a new
        // local of its integer, `v := U(l)`, which the rest of the block may read.
        static void _enum_local(_state_t *state)
        {
            uint32_t enumeration = _below(state, state->enumerations.count);
            const _enumeration_t enumerated = state->enumerations.data[enumeration];
            uint32_t local = _name(state);
            _write_name(state, "l_", local);
            _write(state, " := ");
            PYCO_SCRIPT_UNUSED(_enum_value(state, enumeration, 2));
            _write(state, "\n");
            _write_indent(state);
            _write_name(state, "l_", local);
            _write(state, ".next()\n");
            _write_indent(state);
            uint32_t number = _name(state);
            _write_name(state, "v_", number);
            _write(state, " := ");
            if (enumerated.payloads)
            {
                // No conversion takes an enum with payloads apart (E0310): its weight.
                _write_name(state, "l_", local);
                _write(state, ".weight()");
                _count(state, construct_t::enum_method_call);
            }
            else
            {
                _write(state, _type_name(state, enumerated.underlying));
                _write(state, "(");
                _write_name(state, "l_", local);
                _write(state, ")");
                _count(state, construct_t::enum_conversion);
            }
            _variable_t variable = {.number = number, .type = enumerated.underlying, .assignable = true};
            state->kept = state->kept && core::push(&state->scope, variable);
            _count_type(state, enumerated.underlying);
            _count(state, construct_t::enum_mutable_call);
        }

        // In `main`, an optional of a root enum with payloads (AQ120): `?e{}`, assigned a case one time in two, its
        // value or a fallback case's weight, then its value bound by `if :=` and weighed again, so `none` of such an
        // optional, its wrapping and its reading back are written. Nothing where no enum has payloads.
        static void _optional_enum_local(_state_t *state)
        {
            uint32_t enumeration = UINT32_MAX;
            uint32_t count = 0;
            for (uint32_t index = 0; _enums_here(state) && _optionals_here(state) && index < state->enumerations.count; index++)
            {
                enumeration = state->enumerations.data[index].payloads && _below(state, ++count) == 0 ? index : enumeration;
            }
            if (enumeration == UINT32_MAX)
            {
                return;
            }
            const _enumeration_t enumerated = state->enumerations.data[enumeration];
            _write_indent(state);
            uint32_t first = _here(state);
            uint32_t local = _name(state);
            _write_name(state, "o_", local);
            _write(state, " := ?");
            _write_name(state, "e_", enumerated.number);
            _write(state, "{}");
            if (_below(state, 2) == 0)
            {
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "o_", local);
                _write(state, " = ");
                PYCO_SCRIPT_UNUSED(_enum_value(state, enumeration, 2));
            }
            _write(state, "\n");
            _write_indent(state);
            uint32_t number = _name(state);
            _write_name(state, "v_", number);
            _write(state, " := (");
            _write_name(state, "o_", local);
            _write(state, " ?? ");
            PYCO_SCRIPT_UNUSED(_enum_value(state, enumeration, 2));
            _write(state, ").weight()\n");
            _write_indent(state);
            uint32_t bound = _name(state);
            _write(state, "if ");
            _write_name(state, "w_", bound);
            _write(state, " := ");
            _write_name(state, "o_", local);
            _write(state, " {\n");
            state->indent++;
            _write_indent(state);
            _write_name(state, "v_", number);
            _write(state, " = ");
            _write_name(state, "w_", bound);
            _write(state, ".weight()\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}\n");
            _record(state, first, range_kind_t::statement, {});
            _declare_as(state, number, enumerated.underlying);
            _count(state, construct_t::optional_local);
            _count(state, construct_t::binding_if);
            _count(state, construct_t::enum_method_call);
        }

        // A mutable method of a root struct's that `?.` can call on an optional local (U4), drawn evenly among them,
        // and its receiver's type; UINT32_MAX for none. Such methods are rare (about 18 in 400 programs), so a chain of
        // even chances by struct drew none in a run of 400.
        static uint32_t _mutable_step_method(_state_t *state, type_t *receiver)
        {
            uint32_t method = UINT32_MAX;
            uint32_t methods = 0;
            for (uint32_t index = 0; _structures_here(state) && _has(state, FEATURE_METHODS) && index < state->structures.count; index++)
            {
                uint32_t found = _optional_method(state, {ir::TYPE_COUNT + index}, ir::TYPE_NONE, true);
                if (found != UINT32_MAX && _below(state, ++methods) == 0)
                {
                    method = found;
                    *receiver = {ir::TYPE_COUNT + index};
                }
            }
            return method;
        }

        // A `?T` local, assigned a `T` by its wrapping one time in two, changed through `?.` by `method` when it is one
        // (a mutable method of `type`'s), then its value taken by `??` into a local.
        static void _optional_local(_state_t *state, type_t type, uint32_t method)
        {
            uint32_t local = _name(state);
            _write_name(state, "o_", local);
            _write(state, " := ");
            if (_below(state, 2) == 0)
            {
                _write_optional_type(state, type, 1);
                _write(state, "{}");
            }
            else
            {
                PYCO_SCRIPT_UNUSED(_optional_expression(state, type, 3));
            }
            if (_below(state, 2) == 0)
            {
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "o_", local);
                _write(state, " = ");
                PYCO_SCRIPT_UNUSED(_in_place(state, type, 3));
            }
            if (method != UINT32_MAX)
            {
                // A statement, or for a result its optional's value taken by `??` into a local.
                const _function_t function = state->functions.data[method];
                _note_callee(state, function);
                _write(state, "\n");
                _write_indent(state);
                uint32_t result = function.result_count == 1 ? _name(state) : 0;
                if (result != 0)
                {
                    _write_name(state, "v_", result);
                    _write(state, " := ");
                }
                _write_name(state, "o_", local);
                _write(state, "?.");
                _write_name(state, "f_", function.number);
                _method_arguments(state, function, 2);
                if (result != 0)
                {
                    _write(state, " ?? ");
                    _expression(state, function.results[0], 2);
                    _declare_as(state, result, function.results[0]);
                    _count(state, construct_t::fallback);
                }
                _count(state, construct_t::mutable_step);
                _count(state, construct_t::mutable_method_call);
            }
            _write(state, "\n");
            _write_indent(state);
            uint32_t number = _name(state);
            _write_name(state, "v_", number);
            _write(state, " := ");
            _write_name(state, "o_", local);
            _write(state, " ?? ");
            _expression(state, type, 3);
            _declare_as(state, number, type);
            _count(state, construct_t::optional_local);
            _count(state, construct_t::fallback);
        }

        // A statement of optionals (005/04 R10): `if value := maybe`, an `else if` and an `else` at a rate, each
        // binding in its block's scope; the `else` guard, its block leaving by `break` or `continue` in a loop and by
        // `return` anywhere, its name in scope after it; or an optional local (`_optional_local`).
        static void _optional_statement(_state_t *state, uint32_t depth)
        {
            uint32_t pick = _below(state, 3);
            type_t type = _value_type(state);
            if (pick == 0 && depth < state->options.statement_depth)
            {
                for (bool chained = false; !chained || _below(state, 3) == 0; chained = true)
                {
                    uint32_t number = _name(state);
                    // In parentheses, since a struct literal in a header needs them (E0612).
                    _write(state, chained ? " else if " : "if ");
                    _write_name(state, "v_", number);
                    _write(state, " := (");
                    PYCO_SCRIPT_UNUSED(_optional_expression(state, type, 3));
                    _write(state, ") ");
                    uint32_t marked = state->scope.count;
                    _declare_as(state, number, type);
                    _block(state, depth + 1, 1 + _below(state, 3));
                    state->scope.count = marked;
                    _count(state, construct_t::binding_if);
                    type = _value_type(state);
                }
                if (_below(state, 2) == 0)
                {
                    _write(state, " else ");
                    _block(state, depth + 1, 1 + _below(state, 3));
                    _count(state, construct_t::else_branch);
                }
                return;
            }
            if (pick == 1 && !state->in_defer)
            {
                uint32_t number = _name(state);
                _write_name(state, "v_", number);
                _write(state, " := ");
                PYCO_SCRIPT_UNUSED(_optional_expression(state, type, 3));
                _write(state, " else {\n");
                state->indent++;
                uint32_t marked = state->scope.count;
                if (_below(state, 2) == 0 && depth < state->options.statement_depth)
                {
                    _statements(state, depth + 1, 1);
                }
                state->scope.count = marked;
                _write_indent(state);
                if (state->loop_depth > 0 && _below(state, 2) == 0)
                {
                    bool leaving = _below(state, 2) == 0;
                    _write(state, leaving ? "break" : "continue");
                    _count(state, leaving ? construct_t::break_statement : construct_t::continue_statement);
                }
                else
                {
                    _return_values(state);
                }
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
                _declare_as(state, number, type);
                _count(state, construct_t::guard);
                return;
            }
            // Three times in four, where the root's structs have a mutable method `?.` can call, its receiver's type.
            type_t receiver = {};
            uint32_t method = _mutable_step_method(state, &receiver);
            method = method != UINT32_MAX && _below(state, 4) != 0 ? method : UINT32_MAX;
            _optional_local(state, method != UINT32_MAX ? receiver : type, method);
        }

        // A statement taking a result's two success values out (08, R3): `if p, q := f(a, b)`, its `else` at a rate;
        // the `else` guard, its block leaving as an optional's does, its names in scope after it; or `must` of a call
        // sure to succeed.
        static void _result_statement(_state_t *state, uint32_t depth)
        {
            uint32_t pick = _below(state, 3);
            type_t type = state->result_type;
            uint32_t first = _name(state);
            uint32_t second = _name(state);
            if (pick == 0 && depth < state->options.statement_depth)
            {
                _write(state, "if ");
                _write_name(state, "v_", first);
                _write(state, ", ");
                _write_name(state, "v_", second);
                _write(state, " := ");
                _result_call(state, true, 3);
                _write(state, " ");
                uint32_t marked = state->scope.count;
                _declare_as(state, first, type);
                _declare_as(state, second, type);
                _block(state, depth + 1, 1 + _below(state, 3));
                state->scope.count = marked;
                if (_below(state, 2) == 0)
                {
                    _write(state, " else ");
                    _block(state, depth + 1, 1 + _below(state, 3));
                    _count(state, construct_t::else_branch);
                }
                _count(state, construct_t::binding_if);
                _count(state, construct_t::result_binding);
                return;
            }
            _write_name(state, "v_", first);
            _write(state, ", ");
            _write_name(state, "v_", second);
            _write(state, " := ");
            if (pick == 1 && !state->in_defer)
            {
                _result_call(state, true, 3);
                _write(state, " else {\n");
                state->indent++;
                _write_indent(state);
                if (state->loop_depth > 0 && _below(state, 2) == 0)
                {
                    bool leaving = _below(state, 2) == 0;
                    _write(state, leaving ? "break" : "continue");
                    _count(state, leaving ? construct_t::break_statement : construct_t::continue_statement);
                }
                else
                {
                    _return_values(state);
                }
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
                _count(state, construct_t::guard);
            }
            else
            {
                _write(state, "must(");
                _sure_call(state, true, false);
                _write(state, ")");
                _count(state, construct_t::must_call);
            }
            _declare_as(state, first, type);
            _declare_as(state, second, type);
            _count(state, construct_t::result_binding);
        }

        // Whether the wide family may be written where the generator is: in the root's file, outside a twin.
        static bool _wide_here(const _state_t *state)
        {
            return state->wide[_WIDE_WHOLE] != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // `.a.yI.xJ` or `.b.yI.xJ`: a leaf of a `w_W` drawn, through its value's node and a part's field.
        static void _write_wide_leaf(_state_t *state)
        {
            _write(state, _below(state, 2) == 0 ? ".a.y" : ".b.y");
            _write_unsigned(state, _below(state, 16));
            _write(state, ".x");
            _write_unsigned(state, _below(state, 16));
        }

        // `v_N := ` of a fresh local the generator's other productions don't know.
        static uint32_t _wide_local(_state_t *state)
        {
            uint32_t number = _name(state);
            _write_indent(state);
            _write_name(state, "v_", number);
            _write(state, " := ");
            return number;
        }

        // Whether the fixed family may be written where the generator is: in the root's file, outside a twin.
        static bool _fixed_here(const _state_t *state)
        {
            return state->fixed[_FIXED_ELEMENT] != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // `[(<int expression>) & mask]`: an index made at run time, inside an array of `mask + 1` elements.
        static void _fixed_index(_state_t *state, uint32_t mask)
        {
            _write(state, "[(");
            _expression(state, ir::TYPE_INT32, 0);
            _write(state, ") & ");
            _write_unsigned(state, mask);
            _write(state, "]");
        }

        // `v_S = v_S ^ (` to fold a read into the sink.
        static void _fold_into(_state_t *state, uint32_t sink)
        {
            _write_indent(state);
            _write_name(state, "v_", sink);
            _write_name(state, " = v_", sink);
            _write(state, " ^ (");
        }

        // Four elements, each a small constant or an `int` of the program's: no type but a `[]int` by itself.
        static void _fixed_literal(_state_t *state)
        {
            for (uint32_t element = 0; element < 4; element++)
            {
                _write(state, element == 0 ? "[" : ", ");
                if (_below(state, 3) == 0)
                {
                    _write_unsigned(state, _below(state, 9));
                }
                else
                {
                    _expression(state, ir::TYPE_INT32, 0);
                }
            }
            _write(state, "]");
        }

        // A fixed statement (005/06-2b): a block of its own whose locals no other production sees, its reads folded
        // into an assignable `int` local by `^`, so a run that reads an element wrong returns another value. One of:
        // - a `[4]int` written at run-time indexes, an element read back, measured, looped, and as text where strings
        //   are;
        // - a listed `[4]int` from `f_L`, copied, the copy's element written, the two compared;
        // - an `f_W`, an element of its field written whole and one read through, its field's length its constant's;
        // - an `f_G`, filled, an element written and one read, compared with a copy, and an `f_Z`, a zero run, read;
        // - an `f_R{}` (an alias's literal, AQ186), an element written, sliced from a run-time first bound (AQ184),
        //   converted to `f_D` and back, its loop over records through the conversion (AQ185, R39), `==` of two `f_D`s,
        //   and where strings are, a `[3]string` with a string made at run time sliced and looped;
        // - an `f_H` of fields of no leaves past and under the inline bytes beside an `int` (AQ190, AQ191), copied, the
        //   copy's `int` written, the two compared, and their lengths read.
        // - a `[4]int`'s and an `f_R`'s methods: `reversed`, `swap`, `index_of`, `contains` and the int array's `sort`
        //   (005/06-2c);
        // - a listed `[4]int` from `f_L` beside a literal, compared, as an element and as an arm, the literal a
        //   `[4]int` by that alone (AQ691).
        // False when there is no `int` local to fold into.
        static bool _fixed_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            const uint32_t *fixed = state->fixed;
            uint32_t form = _below(state, 8);
            _write(state, "{\n");
            state->indent++;
            if (form == 0)
            {
                uint32_t array = _wide_local(state);
                _write(state, "[4]int{}\n");
                _write_indent(state);
                _write_name(state, "v_", array);
                _fixed_index(state, 3);
                _write(state, " = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, "\n");
                _write_indent(state);
                uint32_t each = _name(state);
                _write_name(state, "for v_", each);
                _write_name(state, " in v_", array);
                _write(state, " {\n");
                state->indent++;
                _fold_into(state, sink.number);
                _write_name(state, "v_", each);
                _write(state, ")\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", array);
                _fixed_index(state, 3);
                _write_name(state, " ^ v_", array);
                _write(state, ".length()");
                if (_strings_here(state))
                {
                    _write_name(state, " ^ (\"{v_", array);
                    _write(state, "}\").length()");
                }
                _write(state, ")\n");
                _count(state, construct_t::fixed_local);
            }
            else if (form == 1)
            {
                uint32_t first = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_LISTED]);
                _write(state, "(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ", ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ")\n");
                uint32_t copy = _wide_local(state);
                _write_name(state, "v_", first);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", copy);
                _fixed_index(state, 3);
                _write(state, " = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, "\n");
                _fold_into(state, sink.number);
                _write_name(state, "if v_", first);
                _write_name(state, " == v_", copy);
                _write_name(state, " then v_", first);
                _write_name(state, "[1] else v_", copy);
                _write_name(state, "[2] ^ v_", first);
                _write(state, "[3])\n");
                _count(state, construct_t::fixed_comparison);
            }
            else if (form == 2)
            {
                uint32_t holder = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_HOLDER]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", holder);
                _write(state, ".cells");
                _fixed_index(state, 1); // F_N is 2 at least
                _write_name(state, " = f_", fixed[_FIXED_ELEMENT]);
                _write(state, " { .k = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", holder);
                _write(state, ".cells");
                _fixed_index(state, 1);
                _write_name(state, ".k ^ v_", holder);
                _write_name(state, ".cells.length() ^ v_", holder);
                _write(state, ".n)\n");
                _count(state, construct_t::fixed_field);
            }
            else if (form == 5)
            {
                uint32_t hollow = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_HOLLOW]);
                _write(state, "{}\n");
                uint32_t copy = _wide_local(state);
                _write_name(state, "v_", hollow);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", copy);
                _write(state, ".n = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, "\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", hollow);
                _write_name(state, ".n ^ v_", copy);
                _write_name(state, ".blanks.length() ^ v_", hollow);
                _write_name(state, ".tail.length() ^ v_", copy);
                _write_name(state, ".gaps.length() ^ (if v_", hollow);
                _write_name(state, " == v_", copy);
                _write(state, " then 1 else 2))\n");
                _count(state, construct_t::fixed_empty);
            }
            else if (form == 6)
            {
                // A fixed array's five (005/06-2c): of a `[4]int` written at run-time indexes, and of an `f_R`'s
                // records, each read folded in, the reversed copy's and the sorted array's order among them.
                uint32_t array = _wide_local(state);
                _write(state, "[4]int{}\n");
                for (uint32_t written = 0; written < 2; written++)
                {
                    _write_indent(state);
                    _write_name(state, "v_", array);
                    _fixed_index(state, 3);
                    _write(state, " = ");
                    _expression(state, ir::TYPE_INT32, 0);
                    _write(state, "\n");
                }
                uint32_t reversed = _wide_local(state);
                _write_name(state, "v_", array);
                _write(state, ".reversed()\n");
                _write_indent(state);
                _write_name(state, "v_", array);
                _write(state, ".swap((");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") & 3, (");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") & 3)\n");
                _fold_into(state, sink.number);
                _write(state, "(");
                _write_name(state, "v_", array);
                _write(state, ".index_of(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") ?? -1) ^ (if ");
                _write_name(state, "v_", array);
                _write(state, ".contains(");
                _expression(state, ir::TYPE_INT32, 0);
                _write_name(state, ") then 4 else 8) ^ v_", reversed);
                _write(state, "[1])\n");
                _write_indent(state);
                _write_name(state, "v_", array);
                _write(state, ".sort()\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", array);
                _write_name(state, "[0] ^ v_", array);
                _write_name(state, "[3] ^ (v_", array);
                _write_name(state, ".max() ?? 0) ^ (v_", array);
                _write(state, ".min() ?? 0))\n");
                _write_indent(state);
                _write_name(state, "v_", array);
                _write(state, ".fill((");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") & 1023)\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", array);
                _write(state, ".sum())\n");
                uint32_t row = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_ROW]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", row);
                _fixed_index(state, 1);
                _write_name(state, " = f_", fixed[_FIXED_ELEMENT]);
                _write(state, " { .k = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }\n");
                uint32_t flipped = _wide_local(state);
                _write_name(state, "v_", row);
                _write(state, ".reversed()\n");
                _write_indent(state);
                _write_name(state, "v_", row);
                _write(state, ".swap(0, 2)\n");
                _fold_into(state, sink.number);
                _write(state, "(");
                _write_name(state, "v_", flipped);
                _write_name(state, ".index_of(f_", fixed[_FIXED_ELEMENT]);
                _write(state, " { .k = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }) ?? -1) ^ (if ");
                _write_name(state, "v_", row);
                _write_name(state, ".contains(v_", flipped);
                _write(state, "[0]) then 1 else 2))\n");
                _write_indent(state);
                _write_name(state, "v_", row);
                _write_name(state, ".fill(v_", flipped);
                _write(state, "[1])\n");
                _fold_into(state, sink.number);
                _write(state, "(");
                _write_name(state, "v_", row);
                _write_name(state, ".index_of(v_", flipped);
                _write(state, "[1]) ?? -1))\n");
                _count(state, construct_t::fixed_method);
            }
            else if (form == 7)
            {
                uint32_t array = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_LISTED]);
                _write(state, "(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ", ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ")\n");
                _fold_into(state, sink.number);
                _write_name(state, "(if v_", array);
                _write(state, " == ");
                _fixed_literal(state);
                _write_name(state, " then 1 else 2) ^ [v_", array);
                _write(state, ", ");
                _fixed_literal(state);
                _write(state, "][1]");
                _fixed_index(state, 3);
                _write(state, " ^ (if ");
                _expression(state, ir::TYPE_BOOL, 0);
                _write(state, " then ");
                _fixed_literal(state);
                _write_name(state, " else v_", array);
                _write(state, ")");
                _fixed_index(state, 3);
                _write(state, ")\n");
                _count(state, construct_t::fixed_literal);
            }
            else if (form == 4)
            {
                uint32_t row = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_ROW]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", row);
                _fixed_index(state, 1);
                _write_name(state, " = f_", fixed[_FIXED_ELEMENT]);
                _write(state, " { .k = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }\n");
                uint32_t sliced = _wide_local(state);
                _write_name(state, "v_", row);
                _write(state, "[(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") & 1 ..< 3]\n");
                uint32_t named = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_DISTINCT]);
                _write_name(state, "(v_", row);
                _write(state, ")\n");
                _write_indent(state);
                uint32_t each = _name(state);
                _write_name(state, "for v_", each);
                _write_name(state, " in f_", fixed[_FIXED_ROW]);
                _write_name(state, "(v_", named);
                _write(state, ") {\n");
                state->indent++;
                _fold_into(state, sink.number);
                _write_name(state, "v_", each);
                _write_name(state, ".k ^ v_", each);
                _write(state, ".h)\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}\n");
                if (_strings_here(state))
                {
                    uint32_t texts = _wide_local(state);
                    _write(state, "[3]string{}\n");
                    _write_indent(state);
                    _write_name(state, "v_", texts);
                    _fixed_index(state, 1);
                    _write(state, " = \"{");
                    _expression(state, ir::TYPE_INT32, 0);
                    _write(state, "}\"\n");
                    _write_indent(state);
                    uint32_t text = _name(state);
                    _write_name(state, "for v_", text);
                    _write_name(state, " in v_", texts);
                    _write(state, "[0 ..= (");
                    _expression(state, ir::TYPE_INT32, 0);
                    _write(state, ") & 1] {\n");
                    state->indent++;
                    _fold_into(state, sink.number);
                    _write_name(state, "v_", text);
                    _write(state, ".length())\n");
                    state->indent--;
                    _write_indent(state);
                    _write(state, "}\n");
                }
                _fold_into(state, sink.number);
                _write_name(state, "v_", sliced);
                _write_name(state, ".length() ^ v_", sliced);
                _write_name(state, "[0].k ^ (if v_", named);
                _write_name(state, " == f_", fixed[_FIXED_DISTINCT]);
                _write_name(state, "(v_", row);
                _write(state, ") then 1 else 2))\n");
                _count(state, construct_t::fixed_slice);
            }
            else
            {
                uint32_t filled = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_FILLED]);
                _write(state, "{}\n");
                uint32_t copy = _wide_local(state);
                _write_name(state, "v_", filled);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", filled);
                _write(state, ".big");
                _fixed_index(state, 511);
                _write_name(state, " = f_", fixed[_FIXED_ELEMENT]);
                _write(state, " { .h = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }\n");
                uint32_t zeros = _wide_local(state);
                _write_name(state, "f_", fixed[_FIXED_ZERO]);
                _write(state, "{}\n");
                _fold_into(state, sink.number);
                _write_name(state, "v_", filled);
                _write(state, ".big");
                _fixed_index(state, 511);
                _write_name(state, ".h ^ v_", copy);
                _write(state, ".big");
                _fixed_index(state, 511);
                _write_name(state, ".k ^ v_", zeros);
                _write(state, ".zeros");
                _fixed_index(state, 511);
                _write_name(state, " ^ v_", zeros);
                _write_name(state, ".n ^ (if v_", filled);
                _write_name(state, " == v_", copy);
                _write(state, " then 1 else 2))\n");
                _count(state, construct_t::fixed_fill);
            }
            state->indent--;
            _write_indent(state);
            _write(state, "}\n");
            return true;
        }

        // A wide statement (005/06 R36): a block of its own whose locals no other production sees, its reads folded
        // into an assignable `int` local by `^`, so a run that copies a node wrong returns another value. One of:
        // - a `w_W` declared, copied, a leaf of the copy written, the two compared, and a leaf read;
        // - a `w_H` given the large case, then its default, the small case over the old value's bytes, compared by
        //   bytes with `w_F()`'s, made in a frame of its own;
        // - a `w_O`, its full optional read through `??` and its empty one compared with `none`, then the two swapped;
        // - a literal `[]w_W`, the `::` array twice with one copy's element written, and `w_K{}`'s array read.
        // False when there is no `int` local to fold into.
        static bool _wide_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            const uint32_t *wide = state->wide;
            uint64_t before = state->out.bytes.count;
            uint32_t forms[4] = {0};
            uint32_t count = 1;
            forms[count] = 1;
            count += wide[_WIDE_HOLDER] != 0 ? 1 : 0;
            forms[count] = 2;
            count += wide[_WIDE_OPTIONALS] != 0 ? 1 : 0;
            forms[count] = 3;
            count += wide[_WIDE_ARRAY] != 0 ? 1 : 0;
            uint32_t form = forms[_below(state, count)];
            _write(state, "{\n");
            state->indent++;
            if (form == 0)
            {
                uint32_t first = _wide_local(state);
                _write_name(state, "w_", wide[_WIDE_WHOLE]);
                _write(state, "{}\n");
                uint32_t copy = _wide_local(state);
                _write_name(state, "v_", first);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", copy);
                _write_wide_leaf(state);
                _write(state, " = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ (if v_", copy);
                _write_name(state, " == v_", first);
                _write_name(state, " then v_", copy);
                _write_wide_leaf(state);
                _write_name(state, " else v_", copy);
                _write_wide_leaf(state);
                _write_name(state, " ^ v_", first);
                _write(state, ".n)\n");
                _count(state, construct_t::wide_struct);
            }
            else if (form == 1)
            {
                uint32_t held = _wide_local(state);
                _write_name(state, "w_", wide[_WIDE_HOLDER]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", held);
                _write_name(state, " = w_", wide[_WIDE_HOLDER]);
                _write_name(state, " { .s = w_", wide[_WIDE_ENUM]);
                _write_name(state, ".big(w_", wide[_WIDE_VALUE]);
                _write(state, "{}), .n = ");
                _write_leaf_value(state); // a constant, so it and `w_H{}` are copied through the same temporary
                _write(state, " }\n");
                _write_indent(state);
                _write_name(state, "v_", held);
                _write_name(state, " = w_", wide[_WIDE_HOLDER]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ (if v_", held);
                _write_name(state, " == w_", wide[_WIDE_FRESH]);
                _write_name(state, "() then v_", held);
                _write(state, ".n else 0)\n");
                _count(state, construct_t::wide_enum);
            }
            else if (form == 2)
            {
                uint32_t held = _wide_local(state);
                _write_name(state, "w_", wide[_WIDE_OPTIONALS]);
                _write(state, "{}\n");
                for (uint32_t turn = 0; turn < 2; turn++)
                {
                    const char *read = turn == 0 ? ".full" : ".empty";
                    const char *compared = turn == 0 ? ".empty" : ".full";
                    _write_indent(state);
                    _write_name(state, "v_", sink.number);
                    _write_name(state, " = v_", sink.number);
                    _write_name(state, " ^ ((v_", held);
                    _write(state, read);
                    _write_name(state, " ?? w_", wide[_WIDE_WHOLE]);
                    _write(state, "{})");
                    _write_wide_leaf(state);
                    _write_name(state, " ^ (if v_", held);
                    _write(state, compared);
                    _write(state, " == none then 1 else 2))\n");
                    if (turn == 0)
                    {
                        _write_indent(state);
                        _write_name(state, "v_", held);
                        _write_name(state, ".empty = v_", held);
                        _write(state, ".full\n");
                        _write_indent(state);
                        _write_name(state, "v_", held);
                        _write(state, ".full = none\n");
                    }
                }
                _count(state, construct_t::wide_optional);
            }
            else
            {
                uint32_t literal = _wide_local(state);
                _write_name(state, "[w_", wide[_WIDE_WHOLE]);
                _write_name(state, "{}, w_", wide[_WIDE_WHOLE]);
                _write(state, "{}]\n");
                uint32_t kept = _wide_local(state);
                _write_name(state, "W_", wide[_WIDE_ARRAY]);
                _write(state, "\n");
                uint32_t written = _wide_local(state);
                _write_name(state, "W_", wide[_WIDE_ARRAY]);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", written);
                _write_name(state, "[0] = w_", wide[_WIDE_WHOLE]);
                _write(state, " { .n = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, " }\n");
                // A compound write through the element whose value reads the array written (AQ282), by bits alone so
                // it never traps.
                _write_indent(state);
                _write_name(state, "v_", written);
                _write_name(state, "[0].n ^= (v_", written);
                _write_name(state, "[0].n >> 1) ^ v_", written);
                _write(state, ".length()\n");
                uint32_t keeper = _wide_local(state);
                _write_name(state, "w_", wide[_WIDE_KEEPER]);
                _write(state, "{}\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ (v_", literal);
                _write_name(state, "[1].n ^ v_", kept);
                _write_name(state, "[0].n ^ v_", written);
                _write_name(state, "[0].n ^ v_", keeper);
                _write(state, ".items[1]");
                _write_wide_leaf(state);
                _write_name(state, " ^ v_", written);
                _write(state, ".length())\n");
                _count(state, construct_t::wide_array);
            }
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as its declarations are
            return true;
        }

        // Whether the tree may be written where the generator is: in the root's file, outside a twin.
        static bool _tree_here(const _state_t *state)
        {
            return state->tree_number != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // `t_N{ .v = x }` of an `int` expression drawn.
        static void _write_tree_value(_state_t *state)
        {
            _write_name(state, "t_", state->tree_number);
            _write(state, "{ .v = ");
            _expression(state, ir::TYPE_INT32, 0);
            _write(state, " }");
        }

        // Whether the counter may be written where the generator is: in the root's file, outside a twin.
        static bool _counter_here(const _state_t *state)
        {
            return state->counter_number != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // The counter's statement (AQ260), in a block of its own: a counter local, then a loop of 1 to 40 steps, each
        // calling two of its methods, drawn, the key the step modulo 2 to 9, so keys repeat, and the value an `int`
        // expression drawn; then its length, a lookup, `peek` and its text's length folded into an `int` local.
        // False when there is no `int` local to fold into.
        static bool _counter_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            static const char *const CALLS[] = {".put(", ".bump(", ".tally(", ".shift(", ".drop(", ".peek("};
            uint64_t before = state->out.bytes.count;
            _write(state, "{\n");
            state->indent++;
            uint32_t counter = _wide_local(state);
            _write_name(state, "k_", state->counter_number);
            _write(state, "{}\n");
            uint32_t index = _name(state);
            _write_indent(state);
            _write_name(state, "for v_", index);
            _write(state, " in 0 ..< ");
            _write_unsigned(state, 1 + _below(state, 40));
            _write(state, " {\n");
            state->indent++;
            uint32_t modulo = 2 + _below(state, 8);
            for (uint32_t call = 0; call < 2; call++)
            {
                uint32_t method = _below(state, 6);
                _write_indent(state);
                _write_name(state, method == 5 ? "_ = v_" : "v_", counter);
                _write(state, CALLS[method]);
                _write_name(state, "v_", index);
                _write(state, " % ");
                _write_unsigned(state, modulo);
                _write(state, ", ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ")\n");
            }
            state->indent--;
            _write_indent(state);
            _write(state, "}\n");
            _write_indent(state);
            _write_name(state, "v_", sink.number);
            _write_name(state, " = v_", sink.number);
            _write_name(state, " ^ v_", counter);
            _write_name(state, ".m.length() ^ (v_", counter);
            _write(state, ".m[");
            _write_unsigned(state, _below(state, modulo));
            _write_name(state, "] ?? 0) ^ v_", counter);
            _write(state, ".peek(");
            _write_unsigned(state, _below(state, modulo));
            _write(state, ", ");
            _expression(state, ir::TYPE_INT32, 0);
            _write_name(state, ") ^ \"{v_", counter);
            _write(state, "}\".length()\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            _count(state, construct_t::map_this_write);
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as its declaration is
            return true;
        }

        // Whether the span family may be called where the generator is: in the root's file, outside a twin.
        static bool _spans_here(const _state_t *state)
        {
            return state->span_number != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // Whether the vector family may be called where the generator is: in the root's file, outside a twin.
        static bool _vectors_here(const _state_t *state)
        {
            return state->vector_number != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // Whether the reach family (005/11 R2) may be called where the generator is: in the root's file, outside a
        // twin.
        static bool _reach_here(const _state_t *state)
        {
            return state->reach_number != 0 && state->module == 0 && state->twin == _twin_mode_t::none;
        }

        // A vector's arguments: `count` components of `float` expressions (literals without FEATURE_FLOATS), or of
        // `int` ones masked to 0..15; a divisor's kept from zero by `| 1`, or one of them planted zero where traps are,
        // by an expression that varies, so the trap is a run's and never a constant the checker folds.
        static void _vector_argument(_state_t *state, bool integer, uint32_t count, bool divisor)
        {
            _write_vector_type(state, integer, count);
            uint32_t planted = UINT32_MAX;
            if (divisor && _has(state, FEATURE_TRAPS) && _chance(state, state->options.trap_per_thousand))
            {
                planted = _below(state, count);
            }
            for (uint32_t component = 0; component < count; component++)
            {
                _write(state, component == 0 ? "(" : ", ");
                if (!integer)
                {
                    if (_has(state, FEATURE_FLOATS))
                    {
                        _expression(state, ir::TYPE_FLOAT32, 0);
                    }
                    else
                    {
                        _write_unsigned(state, _below(state, 10));
                        _write(state, ".5");
                    }
                    continue;
                }
                if (component == planted)
                {
                    uint32_t mark = _here(state);
                    uint32_t ranges = state->program->ranges.count;
                    _write(state, "(");
                    bool varying = _expression(state, ir::TYPE_INT32, 0);
                    _write(state, " & 0)");
                    if (varying)
                    {
                        state->program->planted[static_cast<uint32_t>(trap_t::division_by_zero)]++;
                        continue;
                    }
                    state->kept = state->kept && core::resize(&state->out.bytes, mark);
                    state->program->ranges.count = ranges;
                    _write(state, "1");
                    continue;
                }
                _write(state, divisor ? "((" : "(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, divisor ? " & 7) | 1)" : " & 15)");
            }
            _write(state, ")");
        }

        // A vector statement (005/08 Q14), in a block of its own: the family's two functions called with vectors of
        // the root's expressions, folded into an `int` local by `^`. False when there is no `int` local to fold into.
        static bool _vector_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            uint64_t before = state->out.bytes.count;
            _write(state, "{\n");
            state->indent++;
            _write_indent(state);
            _write_name(state, "v_", sink.number);
            _write_name(state, " = v_", sink.number);
            _write_name(state, " ^ g_", state->vector_number);
            _write(state, "(");
            // One time in three after a chain's constants, or after them and what waits, which take its component's
            // type (AQ687, AQ685).
            uint32_t chained = _below(state, 6);
            _write(state, chained == 0 ? "2 * 0.5 * " : chained == 1 ? "0.5 * 2 * " : "");
            if (chained == 1 && _has(state, FEATURE_TERNARY))
            {
                _waits(state, true, 1);
                _write(state, " * ");
            }
            if (chained < 2)
            {
                _count(state, construct_t::vector_prefix);
            }
            _vector_argument(state, false, state->vector_length, false);
            _write(state, ", ");
            _vector_argument(state, false, state->vector_length, false);
            _write(state, ", ");
            if (_has(state, FEATURE_FLOATS))
            {
                _expression(state, ir::TYPE_FLOAT32, 0);
            }
            else
            {
                _write(state, "1.5");
            }
            _write_name(state, ") ^ g_", state->vector_number);
            _write(state, "_cells(");
            _vector_argument(state, true, state->cell_length, false);
            _write(state, ", ");
            _vector_argument(state, true, state->cell_length, true);
            _write(state, ", (");
            _expression(state, ir::TYPE_INT32, 0);
            _write(state, " & 15))\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            _count(state, construct_t::vector_call);
            _count(state, construct_t::integer_vector_call);
            // Each length the call's vectors take, float and integer, so a run is held to reach each type (Q14).
            static const construct_t LENGTHS[5] = {construct_t::count, construct_t::count, construct_t::vectors_of_two, construct_t::vectors_of_three, construct_t::vectors_of_four};
            _count(state, LENGTHS[state->vector_length]);
            if (state->cell_length != state->vector_length)
            {
                _count(state, LENGTHS[state->cell_length]);
            }
            _count(state, construct_t::quaternion_call);
            _count(state, state->matrix_size == 4 ? construct_t::matrices_of_four : construct_t::matrices_of_three);
            _count(state, construct_t::vector_operations);
            if (_has(state, FEATURE_CONSTANTS) || _has(state, FEATURE_OPTIONALS) || _has(state, FEATURE_ENUMS))
            {
                _count(state, construct_t::vector_held);
            }
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as the family is
            return true;
        }

        // The reach family's statement (005/11 R2), in a block of its own: each part it has called with drawn
        // arguments, folded into an `int` local by `^`. False when there is no `int` local to fold into.
        static bool _reach_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            uint64_t before = state->out.bytes.count;
            uint32_t parts = state->reach_parts;
            static const char *const NAMES[10] = {"_maps(", "_floats(", "_fixed(", "_values(", "_math(", "_narrow(", "_text(", "_through(", "_shapes(", "_generics("};
            _write(state, "{\n");
            state->indent++;
            // A store through a bound index where the root's result functions are (AQ245; 005/11 R3: 3 to 4 a seed).
            if (_results_here(state) && _has(state, FEATURE_ARRAYS))
            {
                uint32_t bounds = _name(state);
                _write_indent(state);
                _write_name(state, "v_", bounds);
                _write(state, " := [0, 1]\n");
                _write_indent(state);
                _write_name(state, "v_", bounds);
                _write(state, "[");
                _bound_index(state, 1);
                _write(state, "] = 5\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ v_", bounds);
                _write(state, "[1]\n");
            }
            for (uint32_t part = 0; part < 10; part++)
            {
                if ((parts & (1u << part)) == 0)
                {
                    continue;
                }
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ r_", state->reach_number);
                _write(state, NAMES[part]);
                if (part == 1 || part == 4)
                {
                    _expression(state, ir::TYPE_FLOAT32, 0);
                    _write(state, ", ");
                    _expression(state, ir::TYPE_FLOAT64, 0);
                }
                else
                {
                    _expression(state, ir::TYPE_INT32, 0);
                }
                _write(state, ")\n");
            }
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            if ((parts & _REACH_MAPS) != 0)
            {
                _count(state, construct_t::map_nested);
                _count(state, construct_t::map_keyed);
                _count(state, construct_t::map_listed);
                _count(state, construct_t::map_value_reference);
            }
            if ((parts & _REACH_FLOATS) != 0)
            {
                _count(state, construct_t::float_conversion);
                _count(state, construct_t::float_branch);
            }
            if ((parts & _REACH_NARROW) != 0)
            {
                _count(state, construct_t::integer_narrowing);
            }
            if ((parts & _REACH_TEXT) != 0)
            {
                _count(state, construct_t::strings_parse);
            }
            if ((parts & _REACH_FUNCTIONS) != 0)
            {
                _count(state, construct_t::function_through);
                _count(state, construct_t::inline_capture);
                _count(state, construct_t::sort_key);
                _count(state, construct_t::built_in_value);
                static const struct
                {
                    uint32_t part;
                    construct_t construct;
                } COUNTED[] = {{_REACH_FN_COUNTED, construct_t::capture_counted}, {_REACH_FN_STRUCT, construct_t::capture_struct}, {_REACH_FN_NESTED, construct_t::inline_nested},
                               {_REACH_FN_WRITE_BACK, construct_t::function_write_back}, {_REACH_FN_STRING_KEY, construct_t::sort_string_key},
                               {_REACH_FN_FIXED_KEY, construct_t::fixed_sort_key}, {_REACH_FN_RESULT, construct_t::function_struct}};
                for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(COUNTED); at++)
                {
                    if ((parts & COUNTED[at].part) != 0)
                    {
                        _count(state, COUNTED[at].construct);
                    }
                }
            }
            if ((parts & _REACH_GENERICS) != 0)
            {
                _count(state, _GENERIC_KINDS[state->reach_generic].construct);
            }
            if ((parts & _REACH_INTERFACES) != 0)
            {
                _count(state, construct_t::interface_conversion);
                _count(state, construct_t::interface_member);
                _count(state, construct_t::interface_mutable);
                _count(state, construct_t::interface_optional);
                _count(state, construct_t::interface_scalar);
                _count(state, construct_t::interface_same_lowered);
                if ((parts & _REACH_FUNCTIONS) != 0)
                {
                    _count(state, construct_t::interface_captured);
                }
            }
            if ((parts & _REACH_FIXED) != 0)
            {
                _count(state, construct_t::fixed_reference);
                _count(state, construct_t::fixed_scalar_fill);
                _count(state, construct_t::scalar_insert);
            }
            if ((parts & _REACH_VALUES) != 0 && _has(state, FEATURE_CONSTANTS))
            {
                _count(state, construct_t::struct_constant);
                _count(state, construct_t::enum_constant);
            }
            if ((parts & _REACH_VALUES) != 0 && _has(state, FEATURE_METHODS))
            {
                _count(state, construct_t::method_chain);
                _count(state, construct_t::this_call);
                _count(state, construct_t::method_call);
                _count(state, construct_t::mutable_method_call);
                if (_has(state, FEATURE_OPTIONALS))
                {
                    _count(state, construct_t::mutable_step);
                }
            }
            if ((parts & _REACH_VALUES) != 0)
            {
                _count(state, construct_t::field_reference);
                if (_has(state, FEATURE_FLOATS))
                {
                    _count(state, construct_t::not_a_number);
                }
            }
            for (uint32_t at = 0; (parts & _REACH_MATH) != 0 && at < PYCO_SCRIPT_COUNT_OF(_REACH_MATH_OPERATIONS); at++)
            {
                state->program->operations[static_cast<uint32_t>(_REACH_MATH_OPERATIONS[at])] += 2;
            }
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as the family is
            return true;
        }

        // A span's statement (005/07 R23, R27), in a block of its own: an array of 0 to 4 `int` expressions and a
        // `[3]int`, the fixed array written whole through `p_N_fill`; each passed to `p_N` whole and in part, the
        // parts' bounds literals within the array's length, `..<` and `..=`; a part of the array written through
        // `p_N_fill`, and the array passed to `p_N_part`, which passes a part of its span on; all folded into an `int`
        // local by `^`. False when there is no `int` local to fold into.
        static bool _span_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            uint64_t before = state->out.bytes.count;
            _write(state, "{\n");
            state->indent++;
            uint32_t length = _below(state, 5);
            uint32_t array = _wide_local(state);
            if (length == 0)
            {
                _write(state, "[]int{}");
            }
            for (uint32_t element = 0; element < length; element++)
            {
                _write(state, element == 0 ? "[" : ", ");
                _expression(state, ir::TYPE_INT32, 0);
            }
            _write(state, length > 0 ? "]\n" : "\n");
            uint32_t fixed = _wide_local(state);
            _write(state, "[3]int{}\n");
            _write_indent(state);
            _write_name(state, "p_", state->span_number);
            _write_name(state, "_fill(&mutable v_", fixed);
            _write(state, ", ");
            _expression(state, ir::TYPE_INT32, 0);
            _write(state, ")\n");
            uint32_t first = _below(state, length + 1);
            uint32_t last = first + _below(state, length - first + 1);
            _write_indent(state);
            _write_name(state, "v_", sink.number);
            _write_name(state, " = v_", sink.number);
            _write_name(state, " ^ p_", state->span_number);
            _write_name(state, "(v_", array);
            _write_name(state, ") ^ p_", state->span_number);
            _write_name(state, "(v_", array);
            _write(state, "[");
            _write_unsigned(state, first);
            _write(state, " ..< ");
            _write_unsigned(state, last);
            _write_name(state, "]) ^ p_", state->span_number);
            _write_name(state, "(v_", fixed);
            _write(state, "[1 ..= 2])\n");
            _write_indent(state);
            _write_name(state, "p_", state->span_number);
            _write_name(state, "_fill(&mutable v_", array);
            _write(state, "[");
            _write_unsigned(state, first);
            _write(state, " ..< ");
            _write_unsigned(state, last);
            _write(state, "], ");
            _expression(state, ir::TYPE_INT32, 0);
            _write(state, ")\n");
            _write_indent(state);
            _write_name(state, "v_", sink.number);
            _write_name(state, " = v_", sink.number);
            _write_name(state, " ^ p_", state->span_number);
            _write_name(state, "_part(&mutable v_", array);
            _write(state, ", ");
            _expression(state, ir::TYPE_INT32, 0);
            _write_name(state, ") ^ p_", state->span_number);
            _write_name(state, "(v_", fixed);
            _write_name(state, ") ^ v_", array);
            _write(state, ".length()\n");
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            _count(state, construct_t::span_call);
            _count(state, construct_t::span_write);
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as the family is
            return true;
        }

        // A tree's statement (06 R25), in a block of its own, folded into an `int` local:
        // - built: a tree given a child, pushed into that child's children and the child inserted before itself (each
        //   source meeting its destination, so copied first: AQ227), copied, a leaf three deep written in the copy, the
        //   two compared, the first's children searched for the copy's, and its text measured;
        // - walked: a chain 1 to 40 deep built by pushing each tree into a new one, then walked down to its leaf by
        //   `kids[0]`, `pop()`, `remove(0)` or `last() ?? t_N{}` (R29's order: the storage held across the slot's
        //   release), the chain's start, kept, compared with the leaf and its text measured.
        // False when there is no `int` local to fold into.
        static bool _tree_statement(_state_t *state)
        {
            _variable_t sink = {};
            if (!_pick_variable(state, ir::TYPE_INT32, true, &sink))
            {
                return false;
            }
            uint64_t before = state->out.bytes.count;
            _write(state, "{\n");
            state->indent++;
            if (_below(state, 2) == 0)
            {
                uint32_t tree = _wide_local(state);
                _write_tree_value(state);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", tree);
                _write(state, ".kids.push(");
                _write_tree_value(state);
                _write(state, ")\n");
                _write_indent(state);
                _write_name(state, "v_", tree);
                _write_name(state, ".kids[0].kids.push(v_", tree);
                _write(state, ")\n");
                _write_indent(state);
                _write_name(state, "v_", tree);
                _write_name(state, ".kids.insert(0, v_", tree);
                _write(state, ".kids[0])\n");
                uint32_t copy = _wide_local(state);
                _write_name(state, "v_", tree);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", copy);
                _write(state, ".kids[1].kids[0].kids[0].v = ");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ (if v_", tree);
                _write_name(state, " == v_", copy);
                _write_name(state, " then 1 else 0) ^ v_", tree);
                _write_name(state, ".kids[1].kids[0].kids[0].v ^ (v_", tree);
                _write_name(state, ".kids.index_of(v_", copy);
                _write_name(state, ".kids[1]) ?? -1) ^ \"{v_", tree);
                _write(state, "}\".length()\n");
                _count(state, construct_t::tree_built);
            }
            else
            {
                uint32_t chain = _wide_local(state);
                _write_tree_value(state);
                _write(state, "\n");
                uint32_t index = _name(state);
                _write_indent(state);
                _write_name(state, "for v_", index);
                _write(state, " in 0 ..< ");
                _write_unsigned(state, 1 + _below(state, 40));
                _write(state, " {\n");
                state->indent++;
                uint32_t outer = _wide_local(state);
                _write_name(state, "t_", state->tree_number);
                _write_name(state, "{ .v = v_", index);
                _write(state, " }\n");
                _write_indent(state);
                _write_name(state, "v_", outer);
                _write_name(state, ".kids.push(v_", chain);
                _write(state, ")\n");
                _write_indent(state);
                _write_name(state, "v_", chain);
                _write_name(state, " = v_", outer);
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}\n");
                uint32_t start = _wide_local(state);
                _write_name(state, "v_", chain);
                _write(state, "\n");
                _write_indent(state);
                _write_name(state, "while v_", chain);
                _write(state, ".kids.length() > 0 {\n");
                state->indent++;
                _write_indent(state);
                _write_name(state, "v_", chain);
                _write_name(state, " = v_", chain);
                static const char *const STEPS[] = {".kids[0]", ".kids.pop()", ".kids.remove(0)", ".kids.last() ?? t_"};
                uint32_t step = _below(state, 4);
                _write(state, STEPS[step]);
                if (step == 3)
                {
                    _write_unsigned(state, state->tree_number);
                    _write(state, "{}");
                }
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}\n");
                _write_indent(state);
                _write_name(state, "v_", sink.number);
                _write_name(state, " = v_", sink.number);
                _write_name(state, " ^ v_", chain);
                _write_name(state, ".v ^ (if v_", start);
                _write_name(state, " == v_", chain);
                _write_name(state, " then 1 else 0) ^ \"{v_", start);
                _write(state, "}\".length()\n");
                _count(state, construct_t::tree_walked);
            }
            state->indent--;
            _write_indent(state);
            _write(state, "}");
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as its declaration is
            return true;
        }

        // ---- maps (plans/005-data 07-1) ----------------------------------------------------------------------------
        //
        // With FEATURE_MAPS, statements declare locals of `[int: int]`, `[string: int]` where strings are and `[int:
        // []int]` where arrays are, from literals of distinct literal keys, `[K: V]{}` and copies; insert a key or
        // replace its value, in loops too; remove a key present or not, or clear; walk them by value, the body free to
        // write the walked map, which walks it as it began (R6); and fold their length, a lookup with its fallback,
        // `contains`, `==` and their text's length into an `int` local by `^`, which no value overflows. Nothing of a
        // map traps but `out_of_memory`, which no generated map reaches, so no trap is planted here.

        // Whether maps may be written where the generator is: anywhere but a twin, whose side programs hold none.
        static bool _maps_here(const _state_t *state)
        {
            return _has(state, FEATURE_MAPS) && state->twin == _twin_mode_t::none;
        }

        static type_t _map_type(_state_t *state)
        {
            type_t choices[3] = {_MAP_INT, {}, {}};
            uint32_t count = 1;
            if (_strings_here(state))
            {
                choices[count++] = _MAP_STRING;
            }
            if (_arrays_here(state))
            {
                choices[count++] = _MAP_LISTS;
            }
            return choices[_below(state, count)];
        }

        // A key of `map`'s: a string expression, or an `int` one, which may read a local.
        static void _map_key(_state_t *state, type_t map)
        {
            if (ir::same(map, _MAP_STRING))
            {
                PYCO_SCRIPT_UNUSED(_string_expression(state));
                return;
            }
            PYCO_SCRIPT_UNUSED(_expression(state, ir::TYPE_INT32, 1));
        }

        // A value of `map`'s: an `int` expression, or an `[]int`.
        static void _map_value(_state_t *state, type_t map)
        {
            if (ir::same(map, _MAP_LISTS))
            {
                PYCO_SCRIPT_UNUSED(_array_expression(state, _ARRAY_INT));
                return;
            }
            PYCO_SCRIPT_UNUSED(_expression(state, ir::TYPE_INT32, 1));
        }

        // A map of `type`: a literal of one to three entries whose keys are distinct literals, so no two constant keys
        // are equal (09's E0906), `[K: V]{}`, or a local's copy, shared until one side writes it (R8).
        static void _map_expression(_state_t *state, type_t type)
        {
            _variable_t copied = {};
            uint32_t pick = _below(state, 4);
            if (pick == 3 && _pick_variable(state, type, false, &copied))
            {
                _write_name(state, "v_", copied.number);
                return;
            }
            if (pick == 2)
            {
                _write_type(state, type);
                _write(state, "{}");
                _count(state, construct_t::map_literal);
                return;
            }
            static const char *const NAMES[] = {"\"a\"", "\"bc\"", "\"\xc3\xa9t\xc3\xa9\""};
            uint32_t entries = 1 + _below(state, 3);
            uint32_t base = _below(state, 10);
            _write(state, "[");
            for (uint32_t entry = 0; entry < entries; entry++)
            {
                _write(state, entry == 0 ? "" : ", ");
                if (ir::same(type, _MAP_STRING))
                {
                    _write(state, NAMES[entry]);
                }
                else
                {
                    char key[16];
                    snprintf(key, sizeof(key), "%u", base + 10 * entry);
                    _write(state, key);
                }
                _write(state, ": ");
                _map_value(state, type);
            }
            _write(state, "]");
            _count(state, construct_t::map_literal);
        }

        // Whether any map local is in scope, of any type.
        static bool _holds_map(const _state_t *state)
        {
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                if (_is_map(state->scope.data[index].type))
                {
                    return true;
                }
            }
            return false;
        }

        // An assignable map local in scope, of any of the three types and none a call being written lends, picked at
        // random; false when there is none.
        static bool _pick_map(_state_t *state, _variable_t *picked)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->scope.count; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                count += _is_map(variable.type) && variable.assignable && !_lent(state, variable.number) ? 1 : 0;
            }
            uint32_t chosen = count == 0 ? 0 : _below(state, count);
            for (uint32_t index = 0; index < state->scope.count && count != 0; index++)
            {
                const _variable_t &variable = state->scope.data[index];
                if (_is_map(variable.type) && variable.assignable && !_lent(state, variable.number) && chosen-- == 0)
                {
                    *picked = variable;
                    return true;
                }
            }
            return false;
        }

        static void _map_statement(_state_t *state, uint32_t depth)
        {
            // With a local held, of any map type: an insert 4 times in 12, a read 3, a removal 2, a walk 2, and a
            // declaration 1, of a type drawn anew. (Drawing the type first, then seeking a local of it, found one in 57
            // of 963 map statements in 005/07-1's census, so the operations were nearly never written.)
            _variable_t variable = {};
            bool held = _pick_map(state, &variable);
            uint32_t draw = held ? _below(state, 12) : 11;
            uint32_t pick = draw < 4 ? 0 : draw < 7 ? 1 : draw < 9 ? 2 : draw < 11 ? 3 : 4;
            type_t type = pick == 4 ? _map_type(state) : variable.type;
            bool deep = depth >= state->options.statement_depth || _spent(state);
            if (pick == 3 && (deep || !_has(state, FEATURE_LOOPS) || state->in_defer))
            {
                pick = 0;
            }
            if (pick == 4)
            {
                // Declared after its value, which may not read it.
                uint32_t number = state->next_name + 1;
                _write_name(state, "v_", number);
                _write(state, " := ");
                state->next_name++;
                _map_expression(state, type);
                _declare_as(state, number, type);
                return;
            }
            if (pick == 0 && !deep && _below(state, 2) == 0)
            {
                // One insert in two through a binding (07 R20): `if &mutable v := m[k]`, the value written where the
                // map holds it, an `int` by `^` and a list pushed to, the map hidden in the block as a reference walk
                // hides its collection (E1101); the key absent, inserted by the `else`, which holds nothing.
                bool lists = ir::same(type, _MAP_LISTS);
                uint32_t marked = state->scope.count;
                uint32_t bound = state->next_name + 1;
                _write_name(state, "if &mutable v_", bound);
                state->next_name++;
                _write_name(state, " := v_", variable.number);
                _write(state, "[");
                _map_key(state, type);
                _write(state, "] {\n");
                _declare_as(state, bound, lists ? _ARRAY_INT : ir::TYPE_INT32);
                _hidden_t hidden = _hide(state, variable.number, marked);
                state->indent++;
                _write_indent(state);
                _write_name(state, "v_", bound);
                _write(state, lists ? ".push(" : " = ");
                if (!lists)
                {
                    _write_name(state, "v_", bound);
                    _write(state, " ^ ");
                }
                uint32_t lent = _lend(state, bound);
                // A list's push takes another list's pop (AQ270; 005/11 R3, from one time in two): a draw that passes
                // the bound list over, lent while its push's argument is written (E0511: `v.push(v.pop())`, GL1's).
                _variable_t popped = {};
                if (lists && _pick_variable(state, _ARRAY_INT, true, &popped))
                {
                    _write(state, "if v_");
                    _write_unsigned(state, popped.number);
                    _write(state, ".length() > 0 then v_");
                    _write_unsigned(state, popped.number);
                    _write(state, ".pop() else 0");
                    _count(state, construct_t::array_pop);
                }
                else
                {
                    PYCO_SCRIPT_UNUSED(_expression(state, ir::TYPE_INT32, 1));
                }
                state->lent_count = lent;
                _write(state, lists ? ")\n" : "\n");
                // Another map of the type read, a draw that passes the hidden one over (AQ270: E1101, RX15's).
                _variable_t other = {};
                if (_pick_variable(state, type, false, &other))
                {
                    _write_indent(state);
                    _write(state, "_ = v_");
                    _write_unsigned(state, other.number);
                    _write(state, ".length()\n");
                    _count(state, construct_t::map_read);
                }
                state->indent--;
                _unhide(state, hidden);
                state->scope.count = marked;
                _write_indent(state);
                _write(state, "} else {\n");
                state->indent++;
                _write_indent(state);
                _write_name(state, "v_", variable.number);
                _write(state, "[");
                _map_key(state, type);
                _write(state, "] = ");
                _map_value(state, type);
                _write(state, "\n");
                state->indent--;
                _write_indent(state);
                _write(state, "}");
                _count(state, construct_t::map_binding);
                return;
            }
            if (pick == 0)
            {
                _write_name(state, "v_", variable.number);
                _write(state, "[");
                _map_key(state, type);
                _write(state, "] = ");
                _map_value(state, type);
                _count(state, construct_t::map_insert);
                return;
            }
            if (pick == 2)
            {
                if (_below(state, 6) == 0)
                {
                    _write_name(state, "v_", variable.number);
                    _write(state, ".clear()");
                }
                else
                {
                    _write_name(state, "_ = v_", variable.number);
                    _write(state, ".remove(");
                    _map_key(state, type);
                    _write(state, ")");
                }
                _count(state, construct_t::map_remove);
                return;
            }
            if (pick == 1)
            {
                // A read folded into an `int` local by `^`, or declaring one where none is held: its length, a lookup
                // with its fallback, `contains`, `==` with another of its type, or its text's length.
                _variable_t sink = {};
                uint32_t declared = 0;
                if (_pick_variable(state, ir::TYPE_INT32, true, &sink))
                {
                    _write_name(state, "v_", sink.number);
                    _write_name(state, " = v_", sink.number);
                    _write(state, " ^ ");
                }
                else
                {
                    declared = state->next_name + 1;
                    _write_name(state, "v_", declared);
                    _write(state, " := ");
                    state->next_name++;
                }
                uint32_t read = _below(state, 5);
                _variable_t other = {};
                if (read == 3 && !_pick_variable(state, type, false, &other))
                {
                    read = 0;
                }
                if (read == 0)
                {
                    _write_name(state, "v_", variable.number);
                    _write(state, ".length()");
                }
                else if (read == 1)
                {
                    _write(state, "(");
                    _write_name(state, "v_", variable.number);
                    _write(state, "[");
                    _map_key(state, type);
                    _write(state, ir::same(type, _MAP_LISTS) ? "] ?? []int{}).length()" : "] ?? 0)");
                }
                else if (read == 2)
                {
                    _write(state, "(if ");
                    _write_name(state, "v_", variable.number);
                    _write(state, ".contains(");
                    _map_key(state, type);
                    _write(state, ") then 1 else 0)");
                }
                else if (read == 3)
                {
                    _write(state, "(if ");
                    _write_name(state, "v_", variable.number);
                    _write_name(state, " == v_", other.number);
                    _write(state, " then 1 else 0)");
                }
                else
                {
                    _write_name(state, "\"{v_", variable.number);
                    _write(state, "}\".length()");
                }
                if (declared != 0)
                {
                    _declare_as(state, declared, ir::TYPE_INT32);
                }
                _count(state, construct_t::map_read);
                return;
            }
            // A walk by value, its key and value locals of the loop, its body free to write the walked map; or one
            // time in two (005/11 R3, from one in three) a reference walk (07 R7), `&` or `&mutable` alike, its key
            // by value, its map out of scope in the body, which E1101 refuses to name it, and a `&mutable` one's
            // value assignable.
            uint32_t label = _label(state);
            uint32_t marked = state->scope.count;
            uint32_t reference = _below(state, 2) == 0 ? 1 + _below(state, 2) : 0;
            _write(state, "for ");
            _write_name(state, "v_", _declare(state, ir::same(type, _MAP_STRING) ? _STRING : ir::TYPE_INT32, false));
            _write(state, reference == 2 ? ", &mutable " : reference == 1 ? ", &" : ", ");
            _write_name(state, "v_", _declare(state, ir::same(type, _MAP_LISTS) ? _ARRAY_INT : ir::TYPE_INT32, reference == 2));
            _write(state, " in ");
            _write_name(state, "v_", variable.number);
            _write(state, " ");
            _count(state, reference != 0 ? construct_t::map_reference_loop : construct_t::map_loop);
            _hidden_t hidden = _hide(state, variable.number, reference != 0 ? marked : 0);
            _loop_body(state, depth, label, 0, 0);
            _unhide(state, hidden);
            state->scope.count = marked;
        }

        // An event emitted, or a handle's property read, written and changed; each a statement of the host's own.
        static void _host_statement(_state_t *state)
        {
            const drawn_module::table_t *table = state->program->module.data;
            _note_callee(state, {.hosted = true});
            if (_below(state, 2) == 0)
            {
                const drawn_module::function_t &event = table->functions[state->mixed.event];
                _write_name(state, "emit game.f_", state->mixed.event);
                _write(state, "(");
                for (uint32_t at = 0; at < event.parameter_count; at++)
                {
                    _write(state, at > 0 ? ", " : "");
                    PYCO_SCRIPT_UNUSED(_expression(state, _KIND_TYPES[static_cast<uint32_t>(table->types[event.parameters[at].type].kind)], 2));
                }
                _write(state, ")");
                _count(state, construct_t::host_event);
                return;
            }
            uint32_t maker = 0;
            while (table->functions[maker].role != drawn_module::role_t::maker)
            {
                maker++;
            }
            const uint32_t number = _name(state);
            _write_name(state, "v_", number);
            _write_name(state, " := game.f_", maker);
            _write(state, "(");
            PYCO_SCRIPT_UNUSED(_expression(state, ir::TYPE_INT32, 1));
            _write(state, ")\n");
            for (uint32_t time = 0; time < 2; time++)
            {
                // Each write sees the read before it, and `^=` is a get and a set with the value between them.
                _write_indent(state);
                _write_name(state, "v_", number);
                _write_name(state, ".p_", state->mixed.property);
                _write(state, time == 0 && _below(state, 2) == 0 ? " = " : " ^= ");
                PYCO_SCRIPT_UNUSED(_expression(state, ir::TYPE_INT32, 2));
                _write(state, time == 0 ? "\n" : "");
            }
            _count(state, construct_t::host_property);
        }

        static void _statement(_state_t *state, uint32_t depth)
        {
            _write_indent(state);
            uint32_t first = _here(state);
            // The host's own one time in twelve, where the program has one; a draw made only then.
            if (state->mixes && _below(state, 12) == 0)
            {
                _host_statement(state);
                _write(state, "\n");
                _record(state, first, range_kind_t::statement, {});
                return;
            }
            // A string's statement one time in eight (005/11 R3, from twelve), where they may be written (005/05): a
            // draw of its own, made only then, so a program without the feature draws as before.
            bool strings = _strings_here(state) && _below(state, 8) == 0;
            // An array's one time in four (005/06-1; 005/11 R3, from six: its loops were 1 a seed).
            bool arrays = !strings && _arrays_here(state) && _below(state, 4) == 0;
            // A wide statement one time in six, where the wide family is (005/06 R36; 005/11 R3, from twelve).
            bool wide = !strings && !arrays && _wide_here(state) && _below(state, 6) == 0;
            // A fixed statement one time in four, where the fixed family is (005/06-2b; R3, from twelve: its seven
            // forms were 0 to 3 a seed).
            bool fixed = !strings && !arrays && !wide && _fixed_here(state) && _below(state, 4) == 0;
            // A tree's likewise, where the tree is (06 R25).
            bool tree = !strings && !arrays && !wide && !fixed && _tree_here(state) && _below(state, 12) == 0;
            // A map's one time in four, where they may be written (005/07-1), and one in two while a map local is
            // held (005/11 R3, from six and three), so a map once declared is worked on; drawn last, so a program
            // without the feature draws as before.
            bool maps = !strings && !arrays && !wide && !fixed && !tree && _maps_here(state) && _below(state, _holds_map(state) ? 2 : 4) == 0;
            // The counter's one time in twelve, where it is (AQ260); drawn last, so a program without it draws as
            // before.
            bool counter = !strings && !arrays && !wide && !fixed && !tree && !maps && _counter_here(state) && _below(state, 12) == 0;
            // The span family's one time in twelve, where it is (005/07 R23); drawn last, so a program without it draws
            // as before.
            bool spans = !strings && !arrays && !wide && !fixed && !tree && !maps && !counter && _spans_here(state) && _below(state, 12) == 0;
            // The vector family's one time in twelve, where it is (005/08 Q14); drawn last, so a program without it
            // draws as before.
            bool vectors = !strings && !arrays && !wide && !fixed && !tree && !maps && !counter && !spans && _vectors_here(state) && _below(state, 12) == 0;
            // The reach family's one time in twelve, where it is (005/11 R2); drawn last, so a program without it
            // draws as before.
            bool reach = !strings && !arrays && !wide && !fixed && !tree && !maps && !counter && !spans && !vectors && _reach_here(state) && _below(state, 12) == 0;
            uint32_t pick = strings || arrays || wide || fixed || tree || maps || counter || spans || vectors || reach ? 0 : _below(state, 20);
            bool deep = depth >= state->options.statement_depth || _spent(state);
            if (strings)
            {
                _string_statement(state, depth);
            }
            else if (arrays)
            {
                _array_statement(state, depth);
            }
            else if (wide && _wide_statement(state))
            {
            }
            else if (fixed && _fixed_statement(state))
            {
            }
            else if (tree && _tree_statement(state))
            {
            }
            else if (counter && _counter_statement(state))
            {
            }
            else if (spans && _span_statement(state))
            {
            }
            else if (vectors && _vector_statement(state))
            {
            }
            else if (reach && _reach_statement(state))
            {
            }
            else if (wide || fixed || tree || counter || spans || vectors || reach)
            {
                _declaration(state, depth);
            }
            else if (maps)
            {
                _map_statement(state, depth);
            }
            else if (pick < 4 || state->scope.count == 0)
            {
                _declaration(state, depth);
            }
            else if (pick == 4 && _has(state, FEATURE_CALLS) && _call_statement(state))
            {
                // A call one twentieth more (005/11 R3, from a declaration's): methods, field references and
                // element arguments were 2 to 3 a seed.
            }
            else if (pick < 5)
            {
                _declaration(state, depth);
            }
            else if (pick < 9)
            {
                _assignment(state);
            }
            else if (pick == 9 && _structures_here(state) && _has(state, FEATURE_CALLS) && _call_statement(state))
            {
                // A call in a swap's place where structs are, so field references are met (005/06-2a; 005/11 R3,
                // from one swap in two).
            }
            else if (pick < 10)
            {
                _swap(state);
            }
            else if (pick < 12 && _has(state, FEATURE_CALLS) && _call_statement(state))
            {
            }
            else if (pick < 13 && !deep && (_matches_here(state) || _enums_here(state)) && _below(state, 2) == 0)
            {
                _match_statement(state, depth);
            }
            else if (pick < 13 && _enums_here(state) && _below(state, 2) == 0)
            {
                _enum_local(state);
            }
            else if (pick < 13 && _optionals_here(state) && _below(state, 2) == 0)
            {
                _optional_statement(state, depth);
            }
            else if (pick < 13 && _results_here(state))
            {
                _result_statement(state, depth);
            }
            else if (pick < 14 && !deep && _has(state, FEATURE_BRANCHES))
            {
                _if(state, depth);
            }
            else if (pick < 16 && !deep && _has(state, FEATURE_LOOPS) && !state->in_defer)
            {
                _loop(state, depth);
            }
            else if (pick < 17 && state->loop_depth > 0 && _has(state, FEATURE_JUMPS) && !state->in_defer)
            {
                _jump(state, depth);
            }
            else if (pick < 18 && _has(state, FEATURE_JUMPS) && !state->in_defer)
            {
                _early_return(state);
            }
            else if (pick < 19 && _has(state, FEATURE_DEFER) && !state->in_defer && !deep)
            {
                _defer(state);
            }
            else if (pick < 20)
            {
                _assert(state);
            }
            else
            {
                _assignment(state);
            }
            _write(state, "\n");
            _record(state, first, range_kind_t::statement, {});
        }

        static void _statements(_state_t *state, uint32_t depth, uint32_t count)
        {
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                _statement(state, depth);
            }
        }

        // ---- functions and files ------------------------------------------------------------------------------------

        static void _write_signature(_state_t *state, const _function_t &function)
        {
            _write(state, function.exported ? "export " : "");
            uint32_t first = 0;
            if (function.method)
            {
                // `s_n.f_m :: [mutable] function(...)`: its receiver is `this`, assignable in a mutable method.
                bool mutable_method = function.modes[0] == _mode_t::mutable_reference;
                _write_name(state, "s_", _structure_of(state, function.parameters[0]).number);
                _write(state, ".");
                _write_name(state, "f_", function.number);
                _write(state, mutable_method ? " :: mutable function(" : " :: function(");
                state->receiver = _declare(state, function.parameters[0], mutable_method);
                first = 1;
            }
            else
            {
                _write_name(state, "f_", function.number);
                _write(state, function.instance ? " :: function[Z](_z Z" : " :: function(");
                _write(state, function.instance && function.parameter_count > 0 ? ", " : "");
                if (function.instance)
                {
                    _count(state, construct_t::generic_whole);
                }
            }
            for (uint32_t parameter = first; parameter < function.parameter_count; parameter++)
            {
                _write(state, parameter > first ? ", " : "");
                _write(state, function.modes[parameter] == _mode_t::mutable_reference ? "&mutable " : function.modes[parameter] == _mode_t::reference ? "&"
                                                                                                                                                      : "");
                uint32_t number = _declare(state, function.parameters[parameter], function.modes[parameter] == _mode_t::mutable_reference);
                _write_name(state, "v_", number);
                _write(state, " ");
                _write_type(state, function.parameters[parameter]);
            }
            _write(state, ")");
            if (function.result_count == 1)
            {
                _write(state, " ");
                _write_type(state, function.results[0]);
            }
            else if (function.result_count > 1)
            {
                _write(state, " (");
                for (uint32_t result = 0; result < function.result_count; result++)
                {
                    _write(state, result > 0 ? ", " : "");
                    _write_type(state, function.results[result]);
                }
                _write(state, ")");
            }
        }

        static void _draw_function(_state_t *state, uint32_t module, _function_t *function)
        {
            *function = {.number = _name(state), .module = module, .exported = module != 0 && _below(state, 4) != 0, .recursive = false, .parameter_count = _below(state, _PARAMETERS_MOST + 1), .parameters = {}, .modes = {}, .result_count = _below(state, _RESULTS_MOST + 1), .results = {}};
            for (uint32_t parameter = 0; parameter < function->parameter_count; parameter++)
            {
                function->parameters[parameter] = _value_type(state);
                uint32_t mode = _has(state, FEATURE_MODES) ? _below(state, 4) : 0;
                function->modes[parameter] = mode == 1 ? _mode_t::reference : mode == 2 ? _mode_t::mutable_reference
                                                                                        : _mode_t::value;
                // A `&mutable` parameter of a root struct's field's type one time in two, so a call may pass it that
                // field (R22).
                if (function->modes[parameter] == _mode_t::mutable_reference && _structures_here(state) && _below(state, 2) == 0)
                {
                    const _structure_t &structure = _structure_of(state, _structure_type(state));
                    function->parameters[parameter] = structure.field_count > 0 ? structure.fields[_below(state, structure.field_count)] : function->parameters[parameter];
                }
                _count(state, function->modes[parameter] == _mode_t::mutable_reference ? construct_t::mutable_parameter : function->modes[parameter] == _mode_t::reference ? construct_t::reference_parameter
                                                                                                                                                                           : construct_t::by_value_parameter);
            }
            for (uint32_t result = 0; result < function->result_count; result++)
            {
                function->results[result] = _value_type(state);
                if (_is_structure(function->results[result]))
                {
                    _count(state, construct_t::structure_result);
                }
            }
            // A method one time in three, with FEATURE_METHODS (02 R9): a root struct's receiver its first parameter,
            // `&` for a plain method and `&mutable` for a mutable one. Without the feature nothing more is drawn.
            if (_has(state, FEATURE_METHODS) && module == 0 && _structures_here(state) && _below(state, 3) == 0)
            {
                uint32_t count = function->parameter_count < _PARAMETERS_MOST ? function->parameter_count + 1 : _PARAMETERS_MOST;
                for (uint32_t parameter = count - 1; parameter > 0; parameter--)
                {
                    function->parameters[parameter] = function->parameters[parameter - 1];
                    function->modes[parameter] = function->modes[parameter - 1];
                }
                function->parameter_count = count;
                function->parameters[0] = _structure_type(state);
                function->modes[0] = _below(state, 2) == 0 ? _mode_t::mutable_reference : _mode_t::reference;
                function->method = true;
                _count(state, function->modes[0] == _mode_t::mutable_reference ? construct_t::mutable_method : construct_t::method);
            }
            function->instance = _has(state, FEATURE_GENERICS) && !function->method && _below(state, 2) == 0;
            _count(state, construct_t::function);
        }

        // A function: its signature, a body of statements, and its return when it has results.
        static void _write_function(_state_t *state, uint32_t index)
        {
            const _function_t function = state->functions.data[index];
            uint32_t first = _here(state);
            state->current = index;
            uint32_t marked = state->scope.count;
            _write_signature(state, function);
            _write(state, " {\n");
            state->indent = 1;
            _statements(state, 0, 1 + _below(state, 5));
            if (function.result_count > 0)
            {
                _write_indent(state);
                uint32_t statement = _here(state);
                _return_values(state);
                _write(state, "\n");
                _record(state, statement, range_kind_t::statement, {});
            }
            state->indent = 0;
            _write(state, "}\n\n");
            _record(state, first, range_kind_t::function, {});
            state->scope.count = marked;
            state->receiver = UINT32_MAX;
        }

        // `f_r(v_d int, v_x T) T`: itself to the depth its first argument gives, so bounded.
        static void _write_recursive(_state_t *state, uint32_t index)
        {
            const _function_t function = state->functions.data[index];
            uint32_t first = _here(state);
            state->current = index;
            uint32_t marked = state->scope.count;
            _write_signature(state, function);
            uint32_t depth = state->scope.data[marked].number;
            uint32_t value = state->scope.data[marked + 1].number;
            _write(state, " {\n    if v_");
            _write_unsigned(state, depth);
            _write(state, " <= 0 {\n        return v_");
            _write_unsigned(state, value);
            _write(state, "\n    }\n    return ");
            _write_name(state, "f_", function.number);
            _write(state, function.instance ? "(_z, v_" : "(v_");
            _write_unsigned(state, depth);
            _write(state, " - 1, ");
            state->indent = 1;
            _expression(state, function.parameters[1], 2);
            state->indent = 0;
            _write(state, ")\n}\n\n");
            _record(state, first, range_kind_t::function, {});
            state->scope.count = marked;
        }

        // The most values a pressure function's frame holds across its call: 255 registers, one of them the call's.
        constexpr uint32_t _PRESSURE_HELD_MOST = 254;
        // How often it keeps 129 to 254, past r127 and inside its frame, in 100.
        constexpr uint32_t _PRESSURE_HIGH_PER_HUNDRED = 70;

        // How many values a pressure function keeps live: past its frame, to `pressure_most`, as the options say; 129
        // to 254 most often; else 1 to 128. Never past `pressure_most`.
        static uint32_t _pressure_count(_state_t *state)
        {
            const options_t &options = state->options;
            uint32_t pick = _below(state, 100);
            uint32_t count = 1 + _below(state, 128);
            if (pick < options.pressure_past_per_hundred && options.pressure_most > _PRESSURE_HELD_MOST)
            {
                count = _PRESSURE_HELD_MOST + 1 + _below(state, options.pressure_most - _PRESSURE_HELD_MOST);
            }
            else if (pick < options.pressure_past_per_hundred + _PRESSURE_HIGH_PER_HUNDRED)
            {
                count = 129 + _below(state, _PRESSURE_HELD_MOST - 128);
            }
            return count < options.pressure_most ? count : options.pressure_most;
        }

        // A pressure function's read of its value `number`, a range the reducer may replace by its type's zero.
        static void _pressure_read(_state_t *state, uint32_t number)
        {
            uint32_t first = _here(state);
            _write_name(state, "_v_", number);
            _record(state, first, range_kind_t::expression, ir::TYPE_INT32);
        }

        // `f_p(v_a int) int`: `count` values live across a call of the drawn function at `helper`, then read. From 4
        // values on, the registers past r127 are met as a full frame meets them (AQ25): the first values are folded
        // into one, read last there, so the low registers they held are free; then a value carried round a loop starts
        // from a value still live after it, and a value converted for free to int64 is read and dies, each hinted to a
        // register a live value holds. Its values are named `_v_<n>`, which no unused rule meets, and each statement
        // and each read is a range, so the reducer takes a read to zero and then its declaration away (R4, AQ26).
        static void _write_pressure(_state_t *state, uint32_t index, uint32_t helper, uint32_t count)
        {
            const _function_t function = state->functions.data[index];
            const _function_t called = state->functions.data[helper]; // as it is written, so with what it calls (AQ781)
            uint32_t first = _here(state);
            state->current = index;
            uint32_t marked = state->scope.count;
            _write_signature(state, function);
            uint32_t argument = state->scope.data[marked].number;
            _write(state, " {\n");
            uint32_t base = state->next_name + 1;
            for (uint32_t value = 0; value < count; value++)
            {
                uint32_t statement = _here(state);
                _write(state, "    _v_");
                _write_unsigned(state, _declare(state, ir::TYPE_INT32, true));
                _write(state, " := wrapping_add(v_");
                _write_unsigned(state, argument);
                _write(state, ", ");
                _write_unsigned(state, value);
                _write(state, ")\n");
                _record(state, statement, range_kind_t::statement, {});
            }
            _write(state, "    _ = ");
            _write_callee(state, called);
            _write(state, "(1)\n");
            uint32_t folded = count >= 4 ? 2 + _below(state, count / 2) : 0;
            uint32_t sum = 0;
            uint32_t carried = 0;
            uint32_t narrowed = 0;
            if (folded > 0)
            {
                uint32_t statement = _here(state);
                sum = _declare(state, ir::TYPE_INT32, false);
                _write_name(state, "    _v_", sum);
                _write(state, " := ");
                _pressure_read(state, base);
                for (uint32_t value = 1; value < folded; value++)
                {
                    _write(state, " ^ ");
                    _pressure_read(state, base + value);
                }
                _write(state, "\n");
                _record(state, statement, range_kind_t::statement, {});
                // The rest, live to the return: one carried from, one added in the loop, one converted.
                uint32_t live = count - folded;
                statement = _here(state);
                carried = _declare(state, ir::TYPE_INT32, true);
                _write_name(state, "    _v_", carried);
                _write(state, " := ");
                _pressure_read(state, base + folded + _below(state, live));
                _write(state, "\n");
                _record(state, statement, range_kind_t::statement, {});
                statement = _here(state);
                _write(state, "    for _k_");
                _write_unsigned(state, _name(state));
                _write(state, " in 0 ..< 2 {\n");
                _write_name(state, "        _v_", carried);
                _write(state, " = wrapping_add(");
                _write_name(state, "_v_", carried);
                _write(state, ", ");
                _pressure_read(state, base + folded + _below(state, live));
                _write(state, ")\n    }\n");
                _record(state, statement, range_kind_t::statement, {});
                statement = _here(state);
                uint32_t widened = _declare(state, ir::TYPE_INT64, false);
                _write_name(state, "    _v_", widened);
                _write(state, " := int64(");
                _pressure_read(state, base + folded + _below(state, live));
                _write(state, ")\n");
                _record(state, statement, range_kind_t::statement, {});
                statement = _here(state);
                narrowed = _declare(state, ir::TYPE_INT32, false);
                _write_name(state, "    _v_", narrowed);
                _write_name(state, " := int32(_v_", widened);
                _write(state, " & int64(65535))\n");
                _record(state, statement, range_kind_t::statement, {});
            }
            _write(state, "    return ");
            _pressure_read(state, folded > 0 ? sum : base);
            for (uint32_t value = folded > 0 ? folded : 1; value < count; value++)
            {
                _write(state, " ^ ");
                _pressure_read(state, base + value);
            }
            if (folded > 0)
            {
                _write(state, " ^ ");
                _pressure_read(state, carried);
                _write(state, " ^ ");
                _pressure_read(state, narrowed);
            }
            _write(state, "\n}\n\n");
            _record(state, first, range_kind_t::function, {});
            state->scope.count = marked;
            // Its name, for E9909.
            char name[32];
            int length = snprintf(name, sizeof(name), "f_%u", function.number);
            for (int at = 0; at <= length && state->kept; at++)
            {
                state->kept = core::push(&state->program->pressure, name[at]);
            }
            state->program->most_live = count > state->program->most_live ? count : state->program->most_live;
            _count(state, construct_t::pressure);
        }

        static void _add_function(_state_t *state, const _function_t &function)
        {
            state->kept = state->kept && core::push(&state->functions, function);
        }

        // The file being written, added to the program under `path`.
        static void _finish_file(_state_t *state, const char *path)
        {
            program_t *program = state->program;
            file_t file = {.path_first = program->bytes.count, .path_length = static_cast<uint32_t>(strlen(path)), .text_first = 0, .text_length = state->out.bytes.count};
            for (uint32_t at = 0; at < file.path_length && state->kept; at++)
            {
                state->kept = core::push(&program->bytes, path[at]);
            }
            file.text_first = program->bytes.count;
            for (uint32_t at = 0; at < state->out.bytes.count && state->kept; at++)
            {
                state->kept = core::push(&program->bytes, state->out.bytes.data[at]);
            }
            state->kept = state->kept && core::push(&program->files, file);
            state->written += state->out.bytes.count;
            core::clear(&state->out);
        }

        static void _write_constants(_state_t *state, uint32_t module)
        {
            if (!_has(state, FEATURE_CONSTANTS))
            {
                return;
            }
            for (uint32_t index = 0; index < 1 + _below(state, 3); index++)
            {
                _constant_t constant = {.number = _name(state), .module = module, .is_float = _has(state, FEATURE_FLOATS) && _below(state, 3) == 0};
                state->kept = state->kept && core::push(&state->constants, constant);
                _write_name(state, "K_", constant.number);
                _write(state, " :: ");
                if (constant.is_float)
                {
                    _write(state, _below(state, 2) == 0 ? "2.5" : "0.125");
                }
                else
                {
                    _write_unsigned(state, _below(state, 101));
                }
                _write(state, "\n");
                _count(state, construct_t::constant);
            }
            _write(state, "\n");
        }

        // A module's file, `m_<k>.pyco`: its constants and functions, some exported.
        static void _write_module(_state_t *state, uint32_t module, uint32_t file_index)
        {
            state->module = module;
            state->file = file_index;
            _write_constants(state, module);
            uint32_t count = 1 + _below(state, 2);
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                _function_t function = {};
                _draw_function(state, module, &function);
                _add_function(state, function);
                _write_function(state, state->functions.count - 1);
            }
            char path[32];
            snprintf(path, sizeof(path), "m_%u.pyco", module);
            _finish_file(state, path);
            _count(state, construct_t::module);
        }

        // The root's structs (R13), before anything names them: one to three, each of none to four fields, a field a
        // scalar, some with a default, or one time in three an earlier struct, so they nest.
        // The root's distinct types over its numeric types and aliases of its scalar types, with FEATURE_DISTINCT (02
        // R9): `d_N :: distinct T` and `t_N :: T`, before its structs, whose fields may name an alias.
        static void _write_type_definitions(_state_t *state)
        {
            if (!_has(state, FEATURE_DISTINCT))
            {
                return;
            }
            uint32_t distincts = 1 + _below(state, 3);
            for (uint32_t index = 0; index < distincts && state->kept; index++)
            {
                _defined_t defined = {.number = _name(state), .base = _type(state, false)};
                _write_name(state, "d_", defined.number);
                _write(state, " :: distinct ");
                _write(state, _type_name(state, defined.base));
                _write(state, "\n");
                state->kept = state->kept && core::push(&state->distincts, defined);
                _count(state, construct_t::distinct_type);
            }
            uint32_t aliases = 1 + _below(state, 2);
            for (uint32_t index = 0; index < aliases && state->kept; index++)
            {
                _defined_t defined = {.number = _name(state), .base = _type(state, true)};
                _write_name(state, "t_", defined.number);
                _write(state, " :: ");
                _write(state, _type_name(state, defined.base));
                _write(state, "\n");
                state->kept = state->kept && core::push(&state->aliases, defined);
                _count(state, construct_t::alias);
            }
            _write(state, "\n");
        }

        // The root's enums, with FEATURE_ENUMS (005/03 R11): one to three, each of two to six cases. One without
        // payloads is over an integer type the mask allows, `int`'s unwritten one time in two, a case's value its
        // position or, one time in three, a value above every position, so no two have one. One time in two an enum has
        // payloads instead (R9): its first case of one to three scalar fields, each other of none to three, a root
        // struct among them one time in three. Then its plain method, `weight`, a match of `this` giving each case a
        // small integer, or a payload's first `int` field by its binding, and its mutable one, `next`, which moves
        // `this` to the next case, the last to the first, a payload's literals with it.
        static void _write_enumerations(_state_t *state)
        {
            if (!_has(state, FEATURE_ENUMS))
            {
                return;
            }
            uint32_t count = 1 + _below(state, 3);
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                bool payloads = _below(state, 2) == 0;
                _enumeration_t enumerated = {.number = _name(state), .underlying = payloads ? ir::TYPE_INT32 : _integer_type(state), .case_count = 2 + _below(state, _CASES_MOST - 1), .payloads = payloads};
                _write_name(state, "e_", enumerated.number);
                _write(state, " :: enum");
                if (!payloads && (!ir::same(enumerated.underlying, ir::TYPE_INT32) || _below(state, 2) == 0))
                {
                    _write(state, " ");
                    _write(state, _type_name(state, enumerated.underlying));
                }
                _write(state, " { ");
                for (uint32_t at = 0; at < enumerated.case_count; at++)
                {
                    enumerated.cases[at] = _name(state);
                    enumerated.values[at] = at;
                    if (payloads)
                    {
                        _write(state, at == 0 ? "" : ", ");
                        _write_name(state, "c_", enumerated.cases[at]);
                        enumerated.field_counts[at] = at == 0 ? 1 + _below(state, _PAYLOAD_FIELDS_MOST) : _below(state, _PAYLOAD_FIELDS_MOST + 1);
                        for (uint32_t field = 0; field < enumerated.field_counts[at]; field++)
                        {
                            // A root struct one time in three past the first case, so a payload is built from a
                            // struct literal, a call or a ternary in place (AQ111, AQ112).
                            enumerated.fields[at][field] = at > 0 && _structures_here(state) && _below(state, 3) == 0 ? _structure_type(state) : _type(state, true);
                            state->payload_structure = _is_structure(enumerated.fields[at][field]) ? enumerated.fields[at][field] : state->payload_structure;
                            _write(state, field == 0 ? "(" : ", ");
                            _write_name(state, "a_", _name(state));
                            _write(state, " ");
                            _write_type(state, enumerated.fields[at][field]);
                            _write(state, field + 1 == enumerated.field_counts[at] ? ")" : "");
                        }
                        continue;
                    }
                    if (_below(state, 3) == 0)
                    {
                        uint64_t value = enumerated.case_count + _below(state, 90);
                        bool taken = false;
                        for (uint32_t other = 0; other < at; other++)
                        {
                            taken = taken || enumerated.values[other] == value;
                        }
                        enumerated.values[at] = taken ? at : value;
                    }
                    _write(state, at == 0 ? "" : ", ");
                    _write_name(state, "c_", enumerated.cases[at]);
                    if (enumerated.values[at] != at)
                    {
                        _write(state, " = ");
                        _write_unsigned(state, enumerated.values[at]);
                    }
                }
                _write(state, " }\n\n");
                const char *underlying = _type_name(state, enumerated.underlying);
                _write_name(state, "e_", enumerated.number);
                _write(state, ".weight :: function() ");
                _write(state, underlying);
                _write(state, " {\n    return match this {\n");
                for (uint32_t at = 0; at < enumerated.case_count; at++)
                {
                    // A payload's first `int` field bound and given, its others `_` (005/03 R5).
                    uint32_t bound = UINT32_MAX;
                    for (uint32_t field = 0; field < enumerated.field_counts[at] && bound == UINT32_MAX; field++)
                    {
                        bound = ir::same(enumerated.fields[at][field], ir::TYPE_INT32) ? field : UINT32_MAX;
                    }
                    uint32_t binding = bound == UINT32_MAX ? 0 : _name(state);
                    _write(state, "        .");
                    _write_name(state, "c_", enumerated.cases[at]);
                    for (uint32_t field = 0; field < enumerated.field_counts[at]; field++)
                    {
                        _write(state, field == 0 ? "(" : ", ");
                        if (field == bound)
                        {
                            _write_name(state, "b_", binding);
                        }
                        else
                        {
                            _write(state, "_");
                        }
                        _write(state, field + 1 == enumerated.field_counts[at] ? ")" : "");
                    }
                    _write(state, " => ");
                    if (bound != UINT32_MAX)
                    {
                        _write_name(state, "b_", binding);
                        _count(state, construct_t::binding);
                    }
                    else
                    {
                        _write_unsigned(state, 3 * at + 1);
                    }
                    _write(state, "\n");
                }
                _write(state, "    }\n}\n\n");
                _write_name(state, "e_", enumerated.number);
                _write(state, ".next :: mutable function() {\n    this = match this {\n");
                for (uint32_t at = 0; at < enumerated.case_count; at++)
                {
                    _write(state, "        ");
                    _write_pattern(state, enumerated, at);
                    _write(state, " => ");
                    _write_case(state, enumerated, (at + 1) % enumerated.case_count);
                    _write(state, "\n");
                }
                _write(state, "    }\n}\n\n");
                state->kept = state->kept && core::push(&state->enumerations, enumerated);
                _count(state, payloads ? construct_t::payload_enumeration : construct_t::enumeration);
                _count(state, construct_t::method);
                _count(state, construct_t::mutable_method);
                _count(state, construct_t::match_expression);
            }
        }

        static void _write_structures(_state_t *state)
        {
            if (!_has(state, FEATURE_STRUCTS))
            {
                return;
            }
            uint32_t count = 1 + _below(state, _STRUCTURES_MOST);
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                _structure_t structure = {.number = _name(state), .field_count = _below(state, _FIELDS_MOST + 1), .fields = {}, .field_numbers = {}};
                _write_name(state, "s_", structure.number);
                _write(state, " :: struct {");
                for (uint32_t field = 0; field < structure.field_count; field++)
                {
                    bool nested = state->structures.count > 0 && _below(state, 3) == 0;
                    structure.fields[field] = nested ? _structure_type(state) : _type(state, true);
                    structure.field_numbers[field] = _name(state);
                    _write(state, field > 0 ? ", " : " ");
                    _write_name(state, "a_", structure.field_numbers[field]);
                    _write(state, " ");
                    _write_type(state, structure.fields[field]);
                    if (!nested && _below(state, 4) == 0)
                    {
                        _write(state, " = ");
                        _literal(state, structure.fields[field]);
                    }
                }
                _write(state, structure.field_count > 0 ? " }\n" : "}\n");
                state->kept = state->kept && core::push(&state->structures, structure);
                _count(state, construct_t::structure);
            }
            _write(state, "\n");
        }

        // The root's constants holding an empty optional of a counted type (AQ152), each as built and optimized: a
        // struct with a `?string` field, as a module constant and a local, empty one time in two; `some(none)` of a
        // `??string` returned; and, with FEATURE_ENUMS, an enum's payload of a `?string`. A function folds them into
        // an `int` of their lengths and counts, so each is read where a run can tell: `f_N(v)`.
        static void _write_counted_function(_state_t *state)
        {
            uint32_t number = _name(state);
            state->counted_number = number;
            bool enums = _has(state, FEATURE_ENUMS);
            const char *name = _below(state, 2) == 0 ? "?string{}" : "\"ab\"";
            char line[256];
            snprintf(line, sizeof(line), "w_%u :: struct { name ?string, count int }\nW_%u :: w_%u { .name = %s, .count = 3 }\n", number, number, number, name);
            _write(state, line);
            snprintf(line, sizeof(line), "g_%u :: function() ??string {\n    return ?string{}\n}\n", number);
            _write(state, line);
            if (enums)
            {
                snprintf(line, sizeof(line), "u_%u :: enum { empty, named(name ?string) }\n", number);
                _write(state, line);
            }
            snprintf(line, sizeof(line), "\nf_%u :: function(v_%u int) int {\n    v_%ua := W_%u\n    v_%ub := w_%u { .name = ?string{}, .count = 4 }\n", number, number, number, number, number, number);
            _write(state, line);
            snprintf(line, sizeof(line), "    v_%uc := (g_%u() ?? ?string{}) ?? \"pq\"\n", number, number);
            _write(state, line);
            if (enums)
            {
                snprintf(line, sizeof(line), "    v_%ud := if v_%u > 0 then u_%u.named(?string{}) else u_%u.empty\n", number, number, number, number);
                _write(state, line);
                snprintf(line, sizeof(line), "    v_%ue := match v_%ud {\n        .named(n) => (n ?? \"abcd\").length()\n        .empty => 1\n    }\n", number, number);
                _write(state, line);
            }
            snprintf(line, sizeof(line), "    return v_%ua.count + v_%ub.count + (v_%ua.name ?? \"xyz\").length() + (v_%ub.name ?? \"x\").length() + v_%uc.length()", number, number, number, number, number);
            _write(state, line);
            if (enums)
            {
                snprintf(line, sizeof(line), " + v_%ue", number);
                _write(state, line);
            }
            _write(state, "\n}\n\n");
            _count(state, construct_t::counted_constant);
            _count(state, construct_t::function);
        }

        // The root's function returning `?T` by `try` (005/04 R10): `none` passed up from a `checked_*` that overflows,
        // through a deferred block one time in two, its result a `checked_*` too.
        static void _write_try_function(_state_t *state)
        {
            type_t type = _integer_type(state);
            state->try_number = _name(state);
            state->try_type = type;
            uint32_t first = _name(state);
            uint32_t second = _name(state);
            uint32_t sum = _name(state);
            uint32_t product = _name(state);
            _write_name(state, "f_", state->try_number);
            _write(state, " :: function(");
            _write_name(state, "v_", first);
            _write(state, " ");
            _write(state, _type_name(state, type));
            _write(state, ", ");
            _write_name(state, "v_", second);
            _write(state, " ");
            _write(state, _type_name(state, type));
            _write(state, ") ?");
            _write(state, _type_name(state, type));
            _write(state, " {\n");
            if (_below(state, 2) == 0)
            {
                _write(state, "    defer {\n        assert(");
                _write_name(state, "v_", first);
                _write(state, " == ");
                _write_name(state, "v_", first);
                _write(state, ")\n    }\n");
                _count(state, construct_t::defer);
            }
            _write(state, "    ");
            _write_name(state, "v_", sum);
            _write(state, " := try checked_add(");
            _write_name(state, "v_", first);
            _write(state, ", ");
            _write_name(state, "v_", second);
            _write(state, ")\n    ");
            _write_name(state, "v_", product);
            _write(state, " := try checked_mul(");
            _write_name(state, "v_", sum);
            _write(state, ", ");
            _write_name(state, "v_", second);
            _write(state, ")\n    return checked_sub(");
            _write_name(state, "v_", product);
            _write(state, ", ");
            _write_name(state, "v_", first);
            _write(state, ")\n}\n\n");
            _count(state, construct_t::try_function);
            _count(state, construct_t::function);
        }

        // The root's error enum and its two functions returning results (005/04 R10): `f(a, b)`, `low` when `a < b` by
        // `fail`, `high(a)` when `a - b` overflows, from an `else` guard on `checked_sub`, else the difference, through
        // a deferred block one time in two; and `g(a, b)`, its value by `try`, then `b`, a success of two values.
        static void _write_result_functions(_state_t *state)
        {
            type_t type = _integer_type(state);
            const char *name = _type_name(state, type);
            state->result_type = type;
            state->fault_number = _name(state);
            state->result_number = _name(state);
            state->pair_number = _name(state);
            uint32_t field = _name(state);
            uint32_t first = _name(state);
            uint32_t second = _name(state);
            uint32_t difference = _name(state);
            _write_name(state, "e_", state->fault_number);
            _write(state, " :: enum { low, high(");
            _write_name(state, "a_", field);
            _write(state, " ");
            _write(state, name);
            _write(state, ") }\n\n");
            for (uint32_t pair = 0; pair < 2; pair++)
            {
                _write_name(state, "f_", pair == 0 ? state->result_number : state->pair_number);
                _write(state, " :: function(");
                _write_name(state, "v_", first);
                _write(state, " ");
                _write(state, name);
                _write(state, ", ");
                _write_name(state, "v_", second);
                _write(state, " ");
                _write(state, name);
                _write(state, pair == 0 ? ") " : ") (");
                _write(state, name);
                if (pair == 1)
                {
                    _write(state, ", ");
                    _write(state, name);
                    _write(state, ")");
                }
                _write(state, " or ");
                _write_name(state, "e_", state->fault_number);
                _write(state, " {\n");
                if (_below(state, 2) == 0)
                {
                    _write(state, "    defer {\n        assert(");
                    _write_name(state, "v_", first);
                    _write(state, " == ");
                    _write_name(state, "v_", first);
                    _write(state, ")\n    }\n");
                    _count(state, construct_t::defer);
                }
                if (pair == 1)
                {
                    _write(state, "    ");
                    _write_name(state, "v_", difference);
                    _write(state, " := try ");
                    _write_name(state, "f_", state->result_number);
                    _write(state, "(");
                    _write_name(state, "v_", first);
                    _write(state, ", ");
                    _write_name(state, "v_", second);
                    _write(state, ")\n    return ");
                    _write_name(state, "v_", difference);
                    _write(state, ", ");
                    _write_name(state, "v_", second);
                    _write(state, "\n}\n\n");
                    _count(state, construct_t::result_function);
                    _count(state, construct_t::function);
                    continue;
                }
                _write(state, "    if ");
                _write_name(state, "v_", first);
                _write(state, " < ");
                _write_name(state, "v_", second);
                _write(state, " {\n        fail ");
                _write_name(state, "e_", state->fault_number);
                _write(state, ".low\n    }\n    ");
                _write_name(state, "v_", difference);
                _write(state, " := checked_sub(");
                _write_name(state, "v_", first);
                _write(state, ", ");
                _write_name(state, "v_", second);
                _write(state, ") else {\n        fail ");
                _write_name(state, "e_", state->fault_number);
                _write(state, ".high(");
                _write_name(state, "v_", first);
                _write(state, ")\n    }\n    return ");
                _write_name(state, "v_", difference);
                _write(state, "\n}\n\n");
                _count(state, construct_t::result_function);
                _count(state, construct_t::function);
            }
        }

        // ---- constants of every kind a constant holds (plans/006-abstraction 05 R4) ---------------------------------

        // The kinds 18 lets a constant hold, each drawn where the mask has its feature.
        enum class _held_kind_t : uint8_t
        {
            scalar,
            vector, // a quaternion and a matrix too
            string,
            enumeration,
            optional,
            structure,
            fixed,
            array,
            map,
            result, // held in another's value: a constant is no result itself (04 U4, AQ530)
        };
        constexpr uint32_t _HELD_KINDS = static_cast<uint32_t>(_held_kind_t::result) + 1;

        // Where a drawn type stands, which some kinds may not: the constant's own, a part of another's, a map's key, or
        // a result's success, which is no result, since a function gives none of a result in its signature.
        enum class _held_place_t : uint8_t
        {
            whole,
            part,
            key,
            success,
        };

        // A scalar or a vector a held value is made of. Its `make` is a scalar's value, or a vector's component's, from
        // `seed`, no value past its type for the seeds drawn: over fifteen seeds together a float's gives a NaN, both
        // infinities and -0.0.
        struct _held_leaf_t
        {
            const char *name;
            const char *bits;    // the type a float's bits are read as, null for one `==` compares exactly
            const char *column;  // a matrix's column's type, null for any other
            uint32_t columns;    // a matrix's, 1 for any other
            uint32_t components; // a vector's or a matrix's column's, 0 for a scalar
            uint64_t feature;    // what a mask needs to draw it, 0 for nothing
            const char *make;
        };

#define PYCO_SCRIPT_HELD_FLOAT "(float(seed % 5) - 2.0) * 0.37 / (float(seed % 3) - 1.0)"
        static const _held_leaf_t _HELD_SCALARS[] = {
            {"int", nullptr, nullptr, 1, 0, 0, "seed * 37 - 90"},
            {"bool", nullptr, nullptr, 1, 0, FEATURE_BOOLS, "seed % 2 == 0"},
            {"int8", nullptr, nullptr, 1, 0, FEATURE_NARROW_INTEGERS, "wrapping_convert[int8](seed * 37)"},
            {"int16", nullptr, nullptr, 1, 0, FEATURE_NARROW_INTEGERS, "wrapping_convert[int16](seed * 4099)"},
            {"uint8", nullptr, nullptr, 1, 0, FEATURE_NARROW_INTEGERS, "wrapping_convert[uint8](seed * -37)"},
            {"uint16", nullptr, nullptr, 1, 0, FEATURE_NARROW_INTEGERS, "wrapping_convert[uint16](seed * -91)"},
            {"uint32", nullptr, nullptr, 1, 0, FEATURE_WIDE_INTEGERS, "wrapping_convert[uint32](seed * -1048583)"},
            {"int64", nullptr, nullptr, 1, 0, FEATURE_WIDE_INTEGERS, "int64(seed) * -4294967311"},
            {"uint64", nullptr, nullptr, 1, 0, FEATURE_WIDE_INTEGERS, "uint64(seed) * 1099511628211"},
            {"float", "uint32", nullptr, 1, 0, FEATURE_FLOATS, PYCO_SCRIPT_HELD_FLOAT},
            {"float64", "uint64", nullptr, 1, 0, FEATURE_FLOATS, "(float64(seed % 5) - 2.0) * 0.37 / (float64(seed % 3) - 1.0)"},
        };
        static const _held_leaf_t _HELD_VECTORS[] = {
            {"vec2", "uint32", nullptr, 1, 2, 0, PYCO_SCRIPT_HELD_FLOAT},
            {"vec3", "uint32", nullptr, 1, 3, 0, PYCO_SCRIPT_HELD_FLOAT},
            {"vec4", "uint32", nullptr, 1, 4, 0, PYCO_SCRIPT_HELD_FLOAT},
            {"ivec2", nullptr, nullptr, 1, 2, 0, "seed * 37 - 90"},
            {"ivec3", nullptr, nullptr, 1, 3, 0, "seed * 37 - 90"},
            {"ivec4", nullptr, nullptr, 1, 4, 0, "seed * 37 - 90"},
            {"quat", "uint32", nullptr, 1, 4, 0, PYCO_SCRIPT_HELD_FLOAT},
            {"mat3", "uint32", "vec3", 3, 3, 0, PYCO_SCRIPT_HELD_FLOAT},
            {"mat4", "uint32", "vec4", 4, 4, 0, PYCO_SCRIPT_HELD_FLOAT},
        };
#undef PYCO_SCRIPT_HELD_FLOAT

        // A type a held value is made of. Those it is made of come before it, so each one's functions are written once.
        struct _held_type_t
        {
            _held_kind_t kind;
            const _held_leaf_t *leaf; // a scalar's or a vector's
            uint32_t number;          // its functions' `make_<n>` and `same_<n>`, and a declared type's, `h_<n>`
            uint32_t length;          // a fixed array's; the most an array, a map or a string holds, its seed's to choose
            uint32_t parts[2];
            uint32_t part_count;
            bool generic;    // a declared type's: `h_<n>[T]`, `T` standing for its first part's type
            bool empty_last; // an enum's case with no payload, its last and not its first (AQ519: tag 0 hid a wrong one)
        };
        // Three deep with two parts each: a type, its parts and theirs, and the leaves.
        constexpr uint32_t _HELD_DEPTH = 3;
        constexpr uint32_t _HELD_MOST = 15;

        // Draws a type and those it is made of, at most `depth` deep, into `types`; its index. At a map's key, a type a
        // map takes for one: an `int`, or a string where the mask has them.
        static uint32_t _draw_held(_state_t *state, _held_type_t *types, uint32_t *count, uint32_t depth, _held_place_t place)
        {
            static const uint64_t FEATURES[] = {0, FEATURE_VECTORS, FEATURE_STRINGS, FEATURE_ENUMS, FEATURE_OPTIONALS, FEATURE_STRUCTS, FEATURE_ARRAYS, FEATURE_ARRAYS, FEATURE_MAPS, FEATURE_RESULTS};
            bool key = place == _held_place_t::key;
            static_assert(PYCO_SCRIPT_COUNT_OF(FEATURES) == _HELD_KINDS, "a feature for each kind");
            _held_kind_t kinds[_HELD_KINDS] = {};
            uint32_t kind_count = 0;
            for (uint32_t kind = 0; kind < _HELD_KINDS; kind++)
            {
                bool leaf = kind <= static_cast<uint32_t>(_held_kind_t::string);
                bool fits = key ? kind == static_cast<uint32_t>(_held_kind_t::scalar) || kind == static_cast<uint32_t>(_held_kind_t::string) : leaf || depth > 0;
                fits = fits && (kind != static_cast<uint32_t>(_held_kind_t::result) || place == _held_place_t::part);
                if (fits && (state->program->features & FEATURES[kind]) == FEATURES[kind])
                {
                    kinds[kind_count++] = static_cast<_held_kind_t>(kind);
                }
            }
            // The whole value one of the kinds made of others wherever the mask has one, or most would be leaves.
            uint32_t first = 0;
            while (depth == _HELD_DEPTH && first < kind_count && kinds[first] <= _held_kind_t::string)
            {
                first++;
            }
            first = first == kind_count || _below(state, 4) == 0 ? 0 : first;
            _held_type_t type = {.kind = kinds[first + _below(state, kind_count - first)], .leaf = nullptr, .number = 0, .length = 1 + _below(state, 3), .parts = {}, .part_count = 0, .generic = false, .empty_last = false};
            switch (type.kind)
            {
                case _held_kind_t::scalar:
                    type.leaf = &_HELD_SCALARS[key ? 0 : _below(state, PYCO_SCRIPT_COUNT_OF(_HELD_SCALARS))];
                    type.leaf = _has(state, type.leaf->feature) || type.leaf->feature == 0 ? type.leaf : &_HELD_SCALARS[0];
                    break;
                case _held_kind_t::vector: type.leaf = &_HELD_VECTORS[_below(state, PYCO_SCRIPT_COUNT_OF(_HELD_VECTORS))]; break;
                case _held_kind_t::string: break;
                case _held_kind_t::map:
                    type.parts[type.part_count++] = _draw_held(state, types, count, 0, _held_place_t::key);
                    type.parts[type.part_count++] = _draw_held(state, types, count, depth - 1, _held_place_t::part);
                    break;
                case _held_kind_t::enumeration:
                case _held_kind_t::structure:
                    type.parts[type.part_count++] = _draw_held(state, types, count, depth - 1, _held_place_t::part);
                    type.parts[type.part_count++] = _draw_held(state, types, count, depth - 1, _held_place_t::part);
                    type.generic = _has(state, FEATURE_GENERICS) && _below(state, 2) == 0;
                    type.empty_last = _below(state, 2) == 0;
                    break;
                case _held_kind_t::optional:
                case _held_kind_t::fixed:
                case _held_kind_t::array: type.parts[type.part_count++] = _draw_held(state, types, count, depth - 1, _held_place_t::part); break;
                case _held_kind_t::result: type.parts[type.part_count++] = _draw_held(state, types, count, depth - 1, _held_place_t::success); break;
            }
            type.number = _name(state);
            PYCO_SCRIPT_ASSERT(*count < _HELD_MOST, "a held type and those it is made of");
            types[*count] = type;
            return (*count)++;
        }

        static void _write_held_type(_state_t *state, const _held_type_t *types, uint32_t index);

        // The type after a `?`, a `[]` or a `[N]`, which bind tighter than `or` (08): a result in parentheses.
        static void _write_held_operand(_state_t *state, const _held_type_t *types, uint32_t index)
        {
            bool grouped = types[index].kind == _held_kind_t::result;
            _write(state, grouped ? "(" : "");
            _write_held_type(state, types, index);
            _write(state, grouped ? ")" : "");
        }

        static void _write_held_type(_state_t *state, const _held_type_t *types, uint32_t index)
        {
            const _held_type_t &type = types[index];
            switch (type.kind)
            {
                case _held_kind_t::scalar:
                case _held_kind_t::vector: _write(state, type.leaf->name); break;
                case _held_kind_t::string: _write(state, "string"); break;
                case _held_kind_t::enumeration:
                case _held_kind_t::structure:
                    _write_name(state, "h_", type.number);
                    if (type.generic)
                    {
                        _write(state, "[");
                        _write_held_type(state, types, type.parts[0]);
                        _write(state, "]");
                    }
                    break;
                case _held_kind_t::optional:
                    _write(state, "?");
                    _write_held_operand(state, types, type.parts[0]);
                    break;
                case _held_kind_t::fixed:
                    _write_name(state, "[", type.length);
                    _write(state, "]");
                    _write_held_operand(state, types, type.parts[0]);
                    break;
                case _held_kind_t::array:
                    _write(state, "[]");
                    _write_held_operand(state, types, type.parts[0]);
                    break;
                case _held_kind_t::map:
                    _write(state, "[");
                    _write_held_type(state, types, type.parts[0]);
                    _write(state, ": ");
                    _write_held_type(state, types, type.parts[1]);
                    _write(state, "]");
                    break;
                case _held_kind_t::result:
                    _write_held_type(state, types, type.parts[0]);
                    _write_name(state, " or fault_", type.number);
                    break;
            }
        }

        // `make_<n>(<seed>)`, the seed's text `seed`, or `seed + <more>`.
        static void _write_held_made(_state_t *state, const _held_type_t &type, const char *seed, uint32_t more)
        {
            _write_name(state, "make_", type.number);
            _write(state, "(");
            _write(state, seed);
            if (more > 0)
            {
                _write_name(state, " + ", more);
            }
            _write(state, ")");
        }

        // `same_<n>(<a>, <b>)`.
        static void _write_held_same(_state_t *state, const _held_type_t &type, const char *a, const char *b)
        {
            _write_name(state, "same_", type.number);
            _write(state, "(");
            _write(state, a);
            _write(state, ", ");
            _write(state, b);
            _write(state, ")");
        }

        // A vector's body of `make_<n>`: each component `part_<n>`'s, a matrix's by its columns.
        static void _write_held_vector(_state_t *state, const _held_type_t &type)
        {
            const _held_leaf_t &leaf = *type.leaf;
            _write(state, "    return ");
            _write(state, leaf.name);
            _write(state, "(");
            for (uint32_t column = 0; column < leaf.columns; column++)
            {
                _write(state, column > 0 ? ", " : "");
                _write(state, leaf.column != nullptr ? leaf.column : "");
                _write(state, leaf.column != nullptr ? "(" : "");
                for (uint32_t component = 0; component < leaf.components; component++)
                {
                    _write(state, component > 0 ? ", " : "");
                    _write_name(state, "part_", type.number);
                    _write_name(state, "(seed + ", column * leaf.components + component);
                    _write(state, ")");
                }
                _write(state, leaf.column != nullptr ? ")" : "");
            }
            _write(state, ")\n");
        }

        // The body of `make_<n>(seed)`, a value of the type from `seed` alone.
        static void _write_held_make(_state_t *state, const _held_type_t *types, uint32_t index)
        {
            const _held_type_t &type = types[index];
            const _held_type_t &first = types[type.parts[0]];
            const _held_type_t &second = types[type.parts[type.part_count > 1 ? 1 : 0]];
            switch (type.kind)
            {
                case _held_kind_t::scalar:
                    _write(state, "    return ");
                    _write(state, type.leaf->make);
                    _write(state, "\n");
                    break;
                case _held_kind_t::vector: _write_held_vector(state, type); break;
                case _held_kind_t::string: _write(state, "    out := \"\"\n    for index in 0 ..< seed % 6 {\n        out += \"{index * seed}|\"\n    }\n    return out\n"); break;
                case _held_kind_t::enumeration:
                    _write(state, "    if seed % 3 == 0 {\n        return ");
                    _write_held_type(state, types, index);
                    _write(state, ".empty\n    }\n    if seed % 3 == 1 {\n        return ");
                    _write_held_type(state, types, index);
                    _write(state, ".one(");
                    _write_held_made(state, first, "seed", 1);
                    _write(state, ")\n    }\n    return ");
                    _write_held_type(state, types, index);
                    _write(state, ".two(");
                    _write_held_made(state, first, "seed", 2);
                    _write(state, ", ");
                    _write_held_made(state, second, "seed", 3);
                    _write(state, ")\n");
                    break;
                case _held_kind_t::optional:
                    _write(state, "    if seed % 3 == 0 {\n        return none\n    }\n    return ");
                    _write_held_made(state, first, "seed", 1);
                    _write(state, "\n");
                    break;
                case _held_kind_t::structure:
                    _write(state, "    return ");
                    _write_held_type(state, types, index);
                    _write(state, " { .x = ");
                    _write_held_made(state, first, "seed", 1);
                    _write(state, ", .y = ");
                    _write_held_made(state, second, "seed", 2);
                    _write(state, " }\n");
                    break;
                case _held_kind_t::fixed:
                case _held_kind_t::array:
                case _held_kind_t::map:
                    _write(state, "    out := ");
                    _write_held_type(state, types, index);
                    _write_name(state, type.kind == _held_kind_t::fixed ? "{}\n    for index in 0 ..< " : "{}\n    for index in 0 ..< seed % ", type.length + (type.kind == _held_kind_t::fixed ? 0 : 1));
                    _write(state, " {\n        out");
                    _write(state, type.kind == _held_kind_t::array ? ".push(" : type.kind == _held_kind_t::fixed ? "[index] = " : "[");
                    _write_held_made(state, first, "seed + index", 0);
                    if (type.kind == _held_kind_t::map)
                    {
                        _write(state, "] = ");
                        _write_held_made(state, second, "seed + index", 1);
                    }
                    _write(state, type.kind == _held_kind_t::array ? ")\n    }\n    return out\n" : "\n    }\n    return out\n");
                    break;
                case _held_kind_t::result:
                    _write_name(state, "    if seed % 3 == 0 {\n        fail fault_", type.number);
                    _write_name(state, ".worse\n    }\n    if seed % 3 == 1 {\n        fail fault_", type.number);
                    _write(state, ".bad(seed)\n    }\n    return ");
                    _write_held_made(state, first, "seed", 1);
                    _write(state, "\n");
                    break;
            }
        }

        // The body of `same_<n>(a, b)`, whether the two are one value bit for bit: a float by its bits, a map by its
        // entries in their order, which 09 lets a program see (R12).
        static void _write_held_compared(_state_t *state, const _held_type_t *types, uint32_t index)
        {
            static const char *const COMPONENTS[4] = {"x", "y", "z", "w"};
            const _held_type_t &type = types[index];
            const _held_type_t &first = types[type.parts[0]];
            const _held_type_t &second = types[type.parts[type.part_count > 1 ? 1 : 0]];
            char line[160];
            switch (type.kind)
            {
                case _held_kind_t::scalar:
                case _held_kind_t::vector:
                    _write(state, "    return ");
                    for (uint32_t at = 0; at < type.leaf->columns * (type.leaf->components > 0 ? type.leaf->components : 1); at++)
                    {
                        char path[16] = "";
                        if (type.leaf->column != nullptr)
                        {
                            snprintf(path, sizeof(path), ".c%u.%s", at / type.leaf->components, COMPONENTS[at % type.leaf->components]);
                        }
                        else if (type.leaf->components > 0)
                        {
                            snprintf(path, sizeof(path), ".%s", COMPONENTS[at]);
                        }
                        const char *bits = type.leaf->bits;
                        snprintf(line, sizeof(line), bits != nullptr ? "%sbit_cast[%s](a%s) == bit_cast[%s](b%s)" : "%s%sa%s == %sb%s", at > 0 ? " && " : "", bits != nullptr ? bits : "", path, bits != nullptr ? bits : "", path);
                        _write(state, line);
                    }
                    _write(state, "\n");
                    break;
                case _held_kind_t::string: _write(state, "    return a == b\n"); break;
                case _held_kind_t::enumeration:
                    _write(state, "    return match a {\n        .empty => b is .empty\n        .one(x) => match b {\n            .one(y) => ");
                    _write_held_same(state, first, "x", "y");
                    _write(state, "\n            _ => false\n        }\n        .two(x, y) => match b {\n            .two(z, w) => ");
                    _write_held_same(state, first, "x", "z");
                    _write(state, " && ");
                    _write_held_same(state, second, "y", "w");
                    _write(state, "\n            _ => false\n        }\n    }\n");
                    break;
                case _held_kind_t::optional:
                    _write(state, "    if x := a {\n        if y := b {\n            return ");
                    _write_held_same(state, first, "x", "y");
                    _write(state, "\n        }\n        return false\n    }\n    if _ := b {\n        return false\n    }\n    return true\n");
                    break;
                case _held_kind_t::structure:
                    _write(state, "    return ");
                    _write_held_same(state, first, "a.x", "b.x");
                    _write(state, " && ");
                    _write_held_same(state, second, "a.y", "b.y");
                    _write(state, " && a.z == b.z && a.z[1] == ");
                    _write_name(state, "", type.number);
                    _write(state, "\n");
                    break;
                case _held_kind_t::fixed:
                case _held_kind_t::array:
                    _write(state, "    if a.length() != b.length() {\n        return false\n    }\n    for index in 0 ..< a.length() {\n        if !");
                    _write_held_same(state, first, "a[index]", "b[index]");
                    _write(state, " {\n            return false\n        }\n    }\n    return true\n");
                    break;
                case _held_kind_t::map:
                    _write(state, "    if a.length() != b.length() {\n        return false\n    }\n    keys_a := a.keys()\n    keys_b := b.keys()\n    values_a := a.values()\n    values_b := b.values()\n"
                                  "    for index in 0 ..< a.length() {\n        if !");
                    _write_held_same(state, first, "keys_a[index]", "keys_b[index]");
                    _write(state, " || !");
                    _write_held_same(state, second, "values_a[index]", "values_b[index]");
                    _write(state, " {\n            return false\n        }\n    }\n    return true\n");
                    break;
                case _held_kind_t::result:
                    _write(state, "    return match a {\n        .ok(x) => match b {\n            .ok(y) => ");
                    _write_held_same(state, first, "x", "y");
                    _write(state, "\n            _ => false\n        }\n        .failed(x) => match b {\n            .failed(y) => x == y\n            _ => false\n        }\n    }\n");
                    break;
            }
        }

        // One type's text: its declaration where it has one, a vector's component, and its two functions.
        static void _write_held_functions(_state_t *state, const _held_type_t *types, uint32_t index)
        {
            const _held_type_t &type = types[index];
            if (type.kind == _held_kind_t::enumeration || type.kind == _held_kind_t::structure)
            {
                bool enumeration = type.kind == _held_kind_t::enumeration;
                _write_name(state, "h_", type.number);
                _write(state, type.generic ? "[T]" : "");
                _write(state, enumeration ? " :: enum { " : " :: struct { x ");
                _write(state, enumeration && !type.empty_last ? "empty, " : "");
                for (uint32_t written = 0; written < (enumeration ? 2u : 1u); written++)
                {
                    _write(state, !enumeration ? "" : written == 0 ? "one(x " : "), two(x ");
                    if (type.generic)
                    {
                        _write(state, "T");
                    }
                    else
                    {
                        _write_held_type(state, types, type.parts[0]);
                    }
                }
                _write(state, ", y ");
                _write_held_type(state, types, type.parts[1]);
                _write(state, !enumeration ? "" : type.empty_last ? "), empty" : ")");
                if (!enumeration)
                {
                    // Left to its default by `make`, which an instance takes from its generic's own.
                    _write_name(state, ", z [2]int = [3, ", type.number);
                    _write(state, "]");
                }
                _write(state, " }\n\n");
            }
            if (type.kind == _held_kind_t::result)
            {
                _write_name(state, "fault_", type.number);
                _write(state, " :: enum { worse, bad(code int) }\n\n");
            }
            if (type.kind == _held_kind_t::vector)
            {
                _write_name(state, "part_", type.number);
                _write(state, type.leaf->bits != nullptr ? " :: function(seed int) float {\n    return " : " :: function(seed int) int {\n    return ");
                _write(state, type.leaf->make);
                _write(state, "\n}\n\n");
            }
            _write_name(state, "make_", type.number);
            _write(state, " :: function(seed int) ");
            _write_held_type(state, types, index);
            _write(state, " {\n");
            _write_held_make(state, types, index);
            _write_name(state, "}\n\nsame_", type.number);
            _write(state, " :: function(a ");
            _write_held_type(state, types, index);
            _write(state, ", b ");
            _write_held_type(state, types, index);
            _write(state, ") bool {\n");
            _write_held_compared(state, types, index);
            _write(state, "}\n\n");
        }

        // Exchanges the text being written for `held`, whose text comes after `main`, and back.
        static void _exchange_held(_state_t *state, core::string_builder_t *held)
        {
            core::string_builder_t written = state->out;
            state->out = *held;
            *held = written;
        }

        // `assert(<open>R_<n><between><call><close>)` in `main`, and the constant's line `R_<n> :: <call>` in `held`:
        // the call run at compile time and at run time, the two held one value.
        static void _write_held_assertion(_state_t *state, core::string_builder_t *held, const char *open, const char *between, const char *close, const char *call)
        {
            uint32_t number = _name(state);
            _write_indent(state);
            uint32_t first = _here(state);
            _write(state, "assert(");
            _write(state, open);
            _write_name(state, "R_", number);
            _write(state, between);
            _write(state, call);
            _write(state, close);
            _write(state, ")\n");
            _record(state, first, range_kind_t::statement, {});
            _exchange_held(state, held);
            _write_name(state, "R_", number);
            _write(state, " :: ");
            _write(state, call);
            _write(state, "\n\n");
            _exchange_held(state, held);
        }

        // R4: a constant of a type drawn over every kind a constant holds, made by functions of its own from a seed.
        static void _write_held_constant(_state_t *state, core::string_builder_t *held)
        {
            static const construct_t CONSTRUCTS[_HELD_KINDS] = {construct_t::constant_scalar, construct_t::constant_vector, construct_t::constant_string, construct_t::constant_enum,  construct_t::constant_optional,
                                                                construct_t::constant_struct, construct_t::constant_fixed,  construct_t::constant_array,  construct_t::constant_map,     construct_t::constant_result};
            uint32_t before = state->out.bytes.count;
            _held_type_t types[_HELD_MOST] = {};
            uint32_t count = 0;
            uint32_t whole = _draw_held(state, types, &count, _HELD_DEPTH, _held_place_t::whole);
            _exchange_held(state, held);
            for (uint32_t index = 0; index < count; index++)
            {
                _write_held_functions(state, types, index);
                _count(state, CONSTRUCTS[static_cast<uint32_t>(types[index].kind)]);
                if (types[index].generic)
                {
                    _count(state, construct_t::constant_generic);
                }
                if (types[index].kind == _held_kind_t::enumeration && types[index].empty_last)
                {
                    _count(state, construct_t::constant_empty_last);
                }
            }
            _exchange_held(state, held);
            char open[32];
            char call[32];
            snprintf(open, sizeof(open), "same_%u(", types[whole].number);
            snprintf(call, sizeof(call), "make_%u(%u)", types[whole].number, _below(state, 30));
            _write_held_assertion(state, held, open, ", ", ")", call);
            state->unbudgeted += state->out.bytes.count - before;
        }

        // R4: a constant that does charged work (04 R24), a function `w_<n>` drawn from six shapes, each sized by
        // construction far under the tests' step limit, so a constant past it is the generator's fault: a string of at
        // most _WORK_PIECES pieces built and searched; a map of as many entries filled, read and one removed; at most
        // _WORK_ELEMENTS elements sorted, by themselves or by a key; and at most _WORK_TEXTS floats written at a
        // precision, or texts parsed; and at most _WORK_PIECES writes of an optional's value through `?.`.
        // the_drawn_work_ends_far_under_the_limit holds each at its bound.
        constexpr uint32_t _WORK_PIECES = 32;
        constexpr uint32_t _WORK_ELEMENTS = 64;
        constexpr uint32_t _WORK_TEXTS = 16;
        constexpr uint32_t _WORK_SEEDS = 8;

        // A shape as drawn, or at its bound.
        struct _work_t
        {
            work_shape_t shape;
            bool other;     // a sort by a key, not of the elements; a parse of floats, not of integers; an array's own method, not a struct's
            uint32_t count; // the pieces, the entries, the elements, the texts or the writes
            uint32_t by;    // what an element, a key, a number or the piece looked for is stepped by
            uint32_t digits; // a text form's precision, or the key's modulus
        };

        static _work_t _drawn_work(_state_t *state, work_shape_t shape)
        {
            _work_t work = {.shape = shape, .other = false, .count = 0, .by = 0, .digits = 0};
            switch (shape)
            {
                case work_shape_t::search:
                    work.count = 1 + _below(state, _WORK_PIECES);
                    work.by = _below(state, _WORK_PIECES + 4);
                    break;
                case work_shape_t::map:
                    work.count = 1 + _below(state, _WORK_PIECES);
                    work.by = 1 + _below(state, 8);
                    break;
                case work_shape_t::sort:
                    work.other = _has(state, FEATURE_FUNCTION_VALUES) && _below(state, 2) == 0;
                    work.count = 1 + _below(state, _WORK_ELEMENTS);
                    work.by = 1 + _below(state, 60);
                    work.digits = 2 + _below(state, 9);
                    break;
                case work_shape_t::text:
                    work.count = 1 + _below(state, _WORK_TEXTS);
                    work.by = 1 + _below(state, 100000);
                    work.digits = _below(state, 10);
                    break;
                case work_shape_t::parse:
                    work.other = _has(state, FEATURE_FLOATS) && _below(state, 2) == 0;
                    work.count = 1 + _below(state, _WORK_TEXTS);
                    work.by = 1 + _below(state, 100000);
                    break;
                case work_shape_t::step:
                    work.other = _below(state, 2) == 0;
                    work.count = 1 + _below(state, _WORK_PIECES);
                    work.by = 1 + _below(state, 100);
                    break;
            }
            return work;
        }

        // The shape at the most its draw gives, its text searched for a piece it does not hold.
        static _work_t _most_work(work_shape_t shape, bool other)
        {
            switch (shape)
            {
                case work_shape_t::search: return {.shape = shape, .other = other, .count = _WORK_PIECES, .by = _WORK_PIECES + 3, .digits = 0};
                case work_shape_t::map: return {.shape = shape, .other = other, .count = _WORK_PIECES, .by = 8, .digits = 0};
                case work_shape_t::sort: return {.shape = shape, .other = other, .count = _WORK_ELEMENTS, .by = 60, .digits = 10};
                case work_shape_t::text: return {.shape = shape, .other = other, .count = _WORK_TEXTS, .by = 100000, .digits = 9};
                case work_shape_t::parse: return {.shape = shape, .other = other, .count = _WORK_TEXTS, .by = 100000, .digits = 0};
                case work_shape_t::step: return {.shape = shape, .other = other, .count = _WORK_PIECES, .by = 100, .digits = 0};
            }
            PYCO_SCRIPT_ASSERT(false, "a shape of a constant's work");
            return {};
        }

        // `w_<number>` of `work`, a key function `w_<key>` before a sort by one.
        static bool _work_text(const _work_t &work, uint32_t number, uint32_t key, core::string_builder_t *out)
        {
            char text[1024];
            int written = 0;
            switch (work.shape)
            {
                case work_shape_t::search:
                    written = snprintf(text, sizeof(text),
                                       "w_%u :: function(seed int) int {\n    out := \"\"\n    for index in 0 ..< %u {\n        out += \"{index * seed},\"\n    }\n    found := out.find(\"{seed * %u},\") ?? -1\n    pieces := out.split(\",\")\n"
                                       "    return out.length() * 1000 + found * 100 + pieces.length() + (if out.contains(\"9,1\") then 1 else 0)\n}\n\n",
                                       number, work.count, work.by);
                    break;
                case work_shape_t::map:
                    written = snprintf(text, sizeof(text),
                                       "w_%u :: function(seed int) int {\n    table := [int: int]{}\n    for index in 0 ..< %u {\n        table[index * %u + seed] = index * seed\n    }\n    total := 0\n    for index in 0 ..< %u {\n"
                                       "        total += table[index + seed] ?? -1\n    }\n    removed := table.remove(seed) ?? -7\n    return total * 100 + table.length() + removed\n}\n\n",
                                       number, work.count, work.by, work.count);
                    break;
                case work_shape_t::sort:
                {
                    int before = work.other ? snprintf(text, sizeof(text), "w_%u :: function(x int) int {\n    return x %% %u\n}\n\n", key, work.digits) : 0;
                    char sorted[48];
                    snprintf(sorted, sizeof(sorted), work.other ? "sort_by(w_%u)" : "sort()", key);
                    written = before + snprintf(text + before, sizeof(text) - static_cast<size_t>(before),
                                                "w_%u :: function(seed int) []int {\n    items := []int{}\n    for index in 0 ..< %u {\n        items.push((index * %u + seed) %% 61 - 30)\n    }\n    items.%s\n    return items\n}\n\n", number,
                                                work.count, work.by, sorted);
                    break;
                }
                case work_shape_t::text:
                    written = snprintf(text, sizeof(text), "w_%u :: function(seed int) string {\n    out := \"\"\n    for index in 0 ..< %u {\n        out += \"{float64(index * %u + seed) / 7.0:.%u} \"\n    }\n    return out\n}\n\n", number,
                                       work.count, work.by, work.digits);
                    break;
                case work_shape_t::parse:
                    written = snprintf(text, sizeof(text),
                                       work.other ? "w_%u :: function(seed int) float64 {\n    total := float64(0.0)\n    for index in 0 ..< %u {\n        total += strings.parse_float[float64](\"{index * %u + seed}.{index}\") ?? 0.5\n    }\n    return total\n}\n\n"
                                                  : "w_%u :: function(seed int) int {\n    total := 0\n    for index in 0 ..< %u {\n        total += strings.parse_int[int](\"{index * %u + seed}\") ?? -1\n    }\n    return total\n}\n\n",
                                       number, work.count, work.by);
                    break;
                case work_shape_t::step:
                    written = work.other ? snprintf(text, sizeof(text),
                                                    "w_%u_some :: function(seed int) ?[]int {\n    return if seed >= 0 then [seed] else none\n}\n\nw_%u :: function(seed int) int {\n    held := w_%u_some(seed)\n    before := held\n"
                                                    "    for index in 0 ..< %u {\n        held?.push(index * %u + seed)\n    }\n    return (held?.last() ?? -9) * 1000 + (held?.length() ?? -9) * 10 + (before?.length() ?? -9)\n}\n\n",
                                                    number, number, number, work.count, work.by)
                                         : snprintf(text, sizeof(text),
                                                    "w_%u_bag :: struct { items []int = [1], total int = 0 }\n\nw_%u_bag.add :: mutable function(x int) int {\n    this.items.push(x)\n    this.total += x\n    return this.items.length()\n}\n\n"
                                                    "w_%u_some :: function(seed int) ?w_%u_bag {\n    return if seed >= 0 then w_%u_bag{} else none\n}\n\nw_%u :: function(seed int) int {\n    held := w_%u_some(seed)\n    before := held\n    got := 0\n"
                                                    "    for index in 0 ..< %u {\n        got += held?.add(index * %u + seed) ?? -9\n    }\n    return got * 1000 + (held?.total ?? -9) * 10 + (before?.items?.length() ?? -9)\n}\n\n",
                                                    number, number, number, number, number, number, number, work.count, work.by);
                    break;
            }
            PYCO_SCRIPT_ASSERT(written > 0 && static_cast<size_t>(written) < sizeof(text), "a shape's text within its buffer");
            return core::append(out, core::text(text));
        }

        bool work_at_its_bound(work_shape_t shape, bool other, core::string_builder_t *out)
        {
            char line[80];
            snprintf(line, sizeof(line), "R_3 :: w_1(%u)\n\nmain :: function() int {\n    return 0\n}\n", _WORK_SEEDS - 1);
            return core::append(out, core::text(shape == work_shape_t::parse ? "import strings\n\n" : "")) && _work_text(_most_work(shape, other), 1, 2, out) && core::append(out, core::text(line));
        }

        static void _write_constant_work(_state_t *state, core::string_builder_t *held)
        {
            static const uint64_t FEATURES[WORK_SHAPES] = {FEATURE_STRINGS, FEATURE_MAPS, FEATURE_ARRAYS, FEATURE_STRINGS | FEATURE_FLOATS, FEATURE_STRINGS, FEATURE_OPTIONALS};
            static const construct_t CONSTRUCTS[WORK_SHAPES] = {construct_t::constant_work_search, construct_t::constant_work_map, construct_t::constant_work_sort, construct_t::constant_work_text, construct_t::constant_work_parse, construct_t::constant_work_step};
            work_shape_t shapes[WORK_SHAPES] = {};
            uint32_t shape_count = 0;
            for (uint32_t shape = 0; shape < WORK_SHAPES; shape++)
            {
                if ((state->program->features & FEATURES[shape]) == FEATURES[shape])
                {
                    shapes[shape_count++] = static_cast<work_shape_t>(shape);
                }
            }
            if (shape_count == 0)
            {
                return;
            }
            uint32_t before = state->out.bytes.count;
            _work_t work = _drawn_work(state, shapes[_below(state, shape_count)]);
            uint32_t number = _name(state);
            uint32_t key = work.shape == work_shape_t::sort && work.other ? _name(state) : 0;
            _exchange_held(state, held);
            state->kept = state->kept && _work_text(work, number, key, &state->out);
            _exchange_held(state, held);
            char call[32];
            snprintf(call, sizeof(call), "w_%u(%u)", number, _below(state, _WORK_SEEDS));
            bool floats = work.shape == work_shape_t::parse && work.other;
            _write_held_assertion(state, held, floats ? "bit_cast[uint64](" : "", floats ? ") == bit_cast[uint64](" : " == ", floats ? ")" : "", call);
            _count(state, CONSTRUCTS[static_cast<uint32_t>(work.shape)]);
            state->unbudgeted += state->out.bytes.count - before;
        }

        // ---- a constant's table of rows (plans/006-abstraction 05, AQ589 and R16) -----------------------------------

        // Where a table's rows stand.
        enum class _table_shape_t : uint32_t
        {
            fixed,    // `[N]row`
            inside,   // a struct's field between two others
            array,    // `[]row`
            map,      // `[int: row]`
            optional, // `?row`
            count,
        };

        // A row's leaf: its type, its value made from `seed`, and the feature it needs. None holds a NaN.
        struct _table_leaf_t
        {
            const char *type;
            const char *make;
            uint64_t feature;
        };
        static const _table_leaf_t _TABLE_LEAVES[] = {
            {"int", "seed * 3 - 40", 0},
            {"uint8", "uint8(seed)", 0},
            {"bool", "seed % 2 == 0", 0},
            {"int64", "int64(seed) * 10000000000", 0},
            {"float64", "float64(seed) * 0.5", 0},
            {"string", "\"{seed}-\"", FEATURE_STRINGS},
            {"[]int", "[seed, seed + 1]", 0},
        };

        // The type of table `n` by its shape, of `count` rows where its type says how many.
        static void _write_table_type(char (&out)[32], _table_shape_t shape, const char *n, const char *count)
        {
            switch (shape)
            {
            case _table_shape_t::fixed: snprintf(out, sizeof(out), "[%s]t_%s_row", count, n); break;
            case _table_shape_t::inside: snprintf(out, sizeof(out), "t_%s_table", n); break;
            case _table_shape_t::array: snprintf(out, sizeof(out), "[]t_%s_row", n); break;
            case _table_shape_t::map: snprintf(out, sizeof(out), "[int: t_%s_row]", n); break;
            case _table_shape_t::optional: snprintf(out, sizeof(out), "?t_%s_row", n); break;
            case _table_shape_t::count: PYCO_SCRIPT_UNREACHABLE();
            }
        }

        // The row at `at` of `table`, table `n`'s constant or the one made as it runs, by its shape.
        static void _write_table_place(char (&out)[48], _table_shape_t shape, const char *table, const char *n)
        {
            switch (shape)
            {
            case _table_shape_t::fixed:
            case _table_shape_t::array: snprintf(out, sizeof(out), "%s[at]", table); break;
            case _table_shape_t::inside: snprintf(out, sizeof(out), "%s.rows[at]", table); break;
            case _table_shape_t::map: snprintf(out, sizeof(out), "(%s[at * 7] ?? t_%s_row{})", table, n); break;
            case _table_shape_t::optional: snprintf(out, sizeof(out), "(%s ?? t_%s_row{})", table, n); break;
            case _table_shape_t::count: PYCO_SCRIPT_UNREACHABLE();
            }
        }

        // `text`, each `$` and the letter after it the letter's part of `parts`.
        static void _write_parts(_state_t *state, const char *text, const char *const (&parts)[26])
        {
            for (const char *at = text; *at != 0;)
            {
                uint32_t length = static_cast<uint32_t>(strcspn(at, "$"));
                state->kept = state->kept && core::append(&state->out, core::string_view_t{.data = at, .length = length});
                at += length;
                if (*at == '$')
                {
                    PYCO_SCRIPT_ASSERT(at[1] >= 'a' && at[1] <= 'z' && parts[at[1] - 'a'] != nullptr, "a part of a table's text for each letter in it");
                    _write(state, parts[at[1] - 'a']);
                    at += 2;
                }
            }
        }

        // A constant that is a table of rows, `T_<n>`, and `t_<n>_alike(seed)`, which `main` asserts: each read of the
        // constant held to the same read of the table made as it runs. A row is a leaf, a `pad` whose length puts it
        // far under the inline bytes, on either side of them or past them, and a leaf, so its elements are leaves of
        // the table's constant, or nodes of their own; a drawn mask of the rows is filled, never the first alone, and
        // the rest left zero, so a row's place in the table is seen (AQ589). Or every row is the row's default, which
        // is not zero, `[N]row{}`: one value repeated, which the program holds by one element. The index is the run's,
        // so nothing folds; the reads are a leaf, an element of `pad`, a row whole, compared and passed by `&`, a
        // method's receiver, a span over `pad`, and a row copied and changed, which leaves the constant as it was. The
        // whole runs twice, in `main` and as a constant's run. Every value is far from its type's edge, so nothing
        // traps.
        static void _write_table_constant(_state_t *state, core::string_builder_t *held)
        {
            if (!_has(state, FEATURE_STRUCTS) || !_has(state, FEATURE_ARRAYS))
            {
                return;
            }
            uint32_t before = state->out.bytes.count;
            bool repeated = _below(state, 4) == 0;
            _table_shape_t shape = static_cast<_table_shape_t>(_below(state, repeated ? static_cast<uint32_t>(_table_shape_t::array) : static_cast<uint32_t>(_table_shape_t::count)));
            shape = (shape == _table_shape_t::map && !_has(state, FEATURE_MAPS)) || (shape == _table_shape_t::optional && !_has(state, FEATURE_OPTIONALS)) ? _table_shape_t::array : shape;
            uint32_t sizes = _below(state, 6);
            uint32_t pad = sizes == 0 ? 0 : sizes == 1 ? 3 : sizes == 2 ? 300 : 250 + _below(state, 13);
            uint32_t rows = shape == _table_shape_t::optional ? 1 : repeated && pad <= 3 ? 300 : 2 + _below(state, 4);
            uint32_t mask = rows == 1 || repeated ? 1 : 1 + _below(state, (1u << rows) - 1);
            mask = mask == 1 && rows > 1 ? 2 : mask;
            _table_leaf_t leaves[2] = {};
            for (_table_leaf_t &leaf : leaves)
            {
                do
                {
                    leaf = _TABLE_LEAVES[_below(state, PYCO_SCRIPT_COUNT_OF(_TABLE_LEAVES))];
                } while (leaf.feature != 0 && !_has(state, leaf.feature));
                leaf = repeated ? _TABLE_LEAVES[0] : leaf;
            }
            static const char *const PADS[] = {"index * seed - 7", "seed + 1", "if index == 1 then seed + 1 else 0"};
            char numbers[4][16];
            snprintf(numbers[0], sizeof(numbers[0]), "%u", _name(state));
            snprintf(numbers[1], sizeof(numbers[1]), "%u", pad);
            snprintf(numbers[2], sizeof(numbers[2]), "%u", rows);
            snprintf(numbers[3], sizeof(numbers[3]), "%u", 1 + _below(state, 30));
            const char *n = numbers[0];
            char constant[24];
            char place[48];
            char other[48];
            char type[32];
            snprintf(constant, sizeof(constant), "T_%s", n);
            _write_table_place(place, shape, constant, n);
            _write_table_place(other, shape, "made", n);
            _write_table_type(type, shape, n, numbers[2]);
            const char *parts[26] = {};
            parts['n' - 'a'] = n;
            parts['p' - 'a'] = numbers[1];
            parts['c' - 'a'] = numbers[2];
            parts['s' - 'a'] = numbers[3];
            parts['x' - 'a'] = leaves[0].type;
            parts['y' - 'a'] = leaves[1].type;
            parts['f' - 'a'] = repeated ? "5 + seed * 0" : leaves[0].make;
            parts['g' - 'a'] = repeated ? "9" : leaves[1].make;
            parts['a' - 'a'] = PADS[_below(state, PYCO_SCRIPT_COUNT_OF(PADS))];
            parts['d' - 'a'] = repeated ? " = 5" : "";
            parts['e' - 'a'] = repeated ? " = 9" : "";
            parts['t' - 'a'] = type;
            parts['r' - 'a'] = place;
            parts['m' - 'a'] = other;
            _exchange_held(state, held);
            _write_parts(state, "t_$n_row :: struct { x $x$d, pad [$p]int, y $y$e }\n\nt_$n_row.sum :: function(start int) int {\n    total := start\n    for one in this.pad {\n        total += one\n    }\n    return total\n}\n\n", parts);
            _write_parts(state, repeated || pad == 0 ? "t_$n_fill :: function(seed int) t_$n_row {\n    return t_$n_row { .x = $f, .y = $g }\n}\n\n"
                                                     : "t_$n_fill :: function(seed int) t_$n_row {\n    row := t_$n_row { .x = $f, .y = $g }\n    for index in 0 ..< $p {\n        row.pad[index] = $a\n    }\n    return row\n}\n\n", parts);
            if (shape == _table_shape_t::inside)
            {
                _write_parts(state, "t_$n_table :: struct { first int = 3, rows [$c]t_$n_row, last bool = true }\n\n", parts);
            }
            // The table made from a seed: its rows filled, by the mask, or every one, in a loop, when it is repeated.
            _write_parts(state, "t_$n_make :: function(seed int) $t {\n", parts);
            if (shape == _table_shape_t::optional)
            {
                _write_parts(state, "    return t_$n_fill(seed)\n", parts);
            }
            else
            {
                _write_parts(state, shape == _table_shape_t::map ? "    rows := [int: t_$n_row]{}\n" : shape == _table_shape_t::array ? "    rows := []t_$n_row{}\n    for index in 0 ..< $c {\n        rows.push(t_$n_row{})\n    }\n" : "    rows := [$c]t_$n_row{}\n", parts);
                if (repeated)
                {
                    _write_parts(state, "    for index in 0 ..< $c {\n        rows[index] = t_$n_fill(seed)\n    }\n", parts);
                }
                for (uint32_t row = 0; row < rows && !repeated; row++)
                {
                    char line[96];
                    bool filled = (mask & (1u << row)) != 0;
                    uint32_t key = shape == _table_shape_t::map ? row * 7 : row;
                    if (filled || shape == _table_shape_t::map)
                    {
                        snprintf(line, sizeof(line), filled ? "    rows[%u] = t_%s_fill(seed + %u)\n" : "    rows[%u] = t_%s_row{}\n", key, n, row);
                        _write(state, line);
                    }
                }
                _write_parts(state, shape == _table_shape_t::inside ? "    return t_$n_table { .rows = rows }\n" : "    return rows\n", parts);
            }
            _write_parts(state, repeated ? "}\n\nT_$n :: $t{}\n\n" : "}\n\nT_$n :: t_$n_make($s)\n\n", parts);
            // The reads, five rows from the first to the last.
            _write_parts(state, pad > 0 ? "t_$n_of :: function(&row t_$n_row, at int) int {\n    return row.pad[at % $p] + row.pad.length()\n}\n\nt_$n_over :: function(&values span[int], at int) int {\n    return values[at % $p] + values.length()\n}\n\n"
                                        : "t_$n_of :: function(&row t_$n_row, at int) int {\n    return row.pad.length() + at\n}\n\n", parts);
            _write_parts(state, "t_$n_alike :: function(seed int) bool {\n    made := t_$n_make(seed)\n    for step in 0 ..< 5 {\n        at := step * ($c - 1) / 4\n        if $r.x != $m.x || $r.y != $m.y || $r != $m {\n            return false\n        }\n"
                                "        if t_$n_of($r, seed + at) != t_$n_of($m, seed + at) || $r.sum(at) != $m.sum(at) {\n            return false\n        }\n", parts);
            if (pad > 0)
            {
                _write_parts(state, "        if t_$n_over($r.pad, seed * at) != t_$n_over($m.pad, seed * at) || $r.pad[seed % $p] != $m.pad[seed % $p] {\n            return false\n        }\n"
                                    "        kept := $r\n        kept.pad[at % $p] += 1\n        if kept == $r || $r != $m {\n            return false\n        }\n", parts);
            }
            // The same reads in a constant's run, which reads the table where the compile-time program holds it.
            _write_parts(state, "    }\n    return T_$n == made\n}\n\nALIKE_$n :: t_$n_alike($s)\n\n", parts);
            _exchange_held(state, held);
            static const char *const READS[] = {"assert(t_$n_alike($s))\n", "assert(ALIKE_$n)\n"};
            for (const char *read : READS)
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write_parts(state, read, parts);
                _record(state, first, range_kind_t::statement, {});
            }
            _count(state, construct_t::constant_table);
            uint32_t filled = 0;
            for (uint32_t row = 0; row < rows && !repeated; row++)
            {
                filled += (mask & (1u << row)) != 0 ? 1 : 0;
            }
            if (pad >= 256)
            {
                _count(state, construct_t::constant_table_wide);
            }
            if (filled > 1)
            {
                _count(state, construct_t::constant_table_filled);
            }
            if (repeated)
            {
                _count(state, construct_t::constant_table_repeated);
            }
            state->unbudgeted += state->out.bytes.count - before;
        }

        // ---- constants run at compile time (plans/006-abstraction 04 Q11) -------------------------------------------

        // Whether `==` holds two values of `type` equal exactly when their bits are: a scalar but a float, or one of
        // the root's structs whose every field is so. A float is compared by its bits instead, and a struct with a
        // float field, which may hold a NaN, unequal to itself, field by field (006/05 R4, `_write_structures_same`).
        static bool _compares_exactly(const _state_t *state, type_t type)
        {
            if (_is_structure(type))
            {
                const _structure_t &structure = _structure_of(state, type);
                for (uint32_t field = 0; field < structure.field_count; field++)
                {
                    if (!_compares_exactly(state, structure.fields[field]))
                    {
                        return false;
                    }
                }
                return true;
            }
            return type._value < ir::TYPE_COUNT && !ir::same(type, ir::TYPE_FLOAT32) && !ir::same(type, ir::TYPE_FLOAT64);
        }

        static bool _is_float(type_t type)
        {
            return ir::same(type, ir::TYPE_FLOAT32) || ir::same(type, ir::TYPE_FLOAT64);
        }

        // Whether two values of `type` are held alike by the root's `same_<n>`: a struct with a float in it.
        static bool _compares_by_fields(const _state_t *state, type_t type)
        {
            return _is_structure(type) && !_compares_exactly(state, type);
        }

        // `same_<n>(a, b)` for each of the root's structs that `==` does not compare exactly, `s_<n>`: every field
        // held, a float by its bits, a struct of an earlier one's by its own function where it has one.
        static void _write_structures_same(_state_t *state)
        {
            for (uint32_t index = 0; index < state->structures.count; index++)
            {
                const _structure_t &structure = state->structures.data[index];
                bool exact = true;
                for (uint32_t field = 0; field < structure.field_count; field++)
                {
                    exact = exact && _compares_exactly(state, structure.fields[field]);
                }
                if (exact)
                {
                    continue;
                }
                char line[192];
                snprintf(line, sizeof(line), "same_%u :: function(a s_%u, b s_%u) bool {\n    return ", structure.number, structure.number, structure.number);
                _write(state, line);
                for (uint32_t field = 0; field < structure.field_count; field++)
                {
                    type_t type = structure.fields[field];
                    uint32_t name = structure.field_numbers[field];
                    const char *bits = ir::same(type, ir::TYPE_FLOAT32) ? "uint32" : "uint64";
                    const char *join = field > 0 ? " && " : "";
                    if (_is_float(type))
                    {
                        snprintf(line, sizeof(line), "%sbit_cast[%s](a.a_%u) == bit_cast[%s](b.a_%u)", join, bits, name, bits, name);
                    }
                    else if (_compares_exactly(state, type))
                    {
                        snprintf(line, sizeof(line), "%sa.a_%u == b.a_%u", join, name, name);
                    }
                    else
                    {
                        snprintf(line, sizeof(line), "%ssame_%u(a.a_%u, b.a_%u)", join, _structure_of(state, type).number, name, name);
                    }
                    _write(state, line);
                }
                _write(state, "\n}\n\n");
            }
        }

        // Whether a call of `function` may be run as a constant beside its run-time twin: callable from `main` in an
        // expression (one result, no `&mutable` parameter, not the recursive one), not a method (its receiver a
        // value of the root's), not the pressure function (whose E9909 is its own), its result a scalar or a struct.
        static bool _runs_as_constant(const _state_t *state, const _function_t &function)
        {
            type_t result = function.results[0];
            bool kind = !function.method && (state->pressure_number == 0 || function.number != state->pressure_number);
            return kind && !function.hosted && !function.calls_host && _callable_in_expression(state, function, result) && (_is_structure(result) || _compares_exactly(state, result) || _is_float(result));
        }

        // A constant whose struct holds a float, made by a function of its own, `q_<n>`, whose one expression reads the
        // constants and the functions above `main`: few of a program's own functions give such a struct, so those drawn
        // alone left a census of 500 programs with none. False where no struct of the root's is one.
        static bool _write_fields_constant(_state_t *state, core::string_builder_t *held)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < state->structures.count; index++)
            {
                count += _compares_by_fields(state, {ir::TYPE_COUNT + index}) ? 1 : 0;
            }
            if (count == 0)
            {
                return false;
            }
            uint32_t chosen = _below(state, count);
            type_t type = {ir::TYPE_COUNT};
            while (!_compares_by_fields(state, type) || chosen-- > 0)
            {
                type._value++;
            }
            uint32_t before = state->out.bytes.count;
            uint32_t number = _name(state);
            // Its text goes after `main`, so its parts have no place in the file yet: no ranges, as its kin have none.
            uint32_t ranges = state->program->ranges.count;
            _exchange_held(state, held);
            _write_name(state, "q_", number);
            _write(state, " :: function() ");
            _write_type(state, type);
            _write(state, " {\n    return ");
            PYCO_SCRIPT_UNUSED(_expression(state, type, 2));
            _write(state, "\n}\n\n");
            _exchange_held(state, held);
            state->program->ranges.count = ranges;
            char open[32];
            char call[32];
            snprintf(open, sizeof(open), "same_%u(", _structure_of(state, type).number);
            snprintf(call, sizeof(call), "q_%u()", number);
            _write_held_assertion(state, held, open, ", ", ")", call);
            _count(state, construct_t::constant_run);
            _count(state, construct_t::constant_fields);
            state->unbudgeted += state->out.bytes.count - before;
            return true;
        }

        // Q11: a call drawn once and written twice, as a constant `R_n :: <call>`, which the compile runs, and in
        // `main`, which the run computes, held the same by an assertion the oracle holds (`holds`): a float by its bits
        // (`bit_cast`, a NaN's canonical), and a struct holding one by its fields, so the two are one value bit for
        // bit, at O0 and optimized alike. After them, a constant of a type drawn over every kind a constant holds, and
        // one that does charged work (006/05 R4), each made by a function written for it, and a table of rows, read by
        // the run's index (006/05 R16, `_write_table_constant`). Written in `main` before any
        // local, so the call's arguments read constants and calls alone; each constant's line is kept in `held`,
        // written after `main`. Only where no trap is planted, whose kinds the census counts. A call may still trap
        // unplanted, as a run may (a value at its type's edge stepped past it, a NaN converted): the constant is then
        // E1802, and the oracle holds it to its call's run, which must trap with the same kind
        // (`_judge_constants_trapped`, oracle.cpp).
        static void _run_constants(_state_t *state, core::string_builder_t *held)
        {
            if (!_has(state, FEATURE_CALLS) || _has(state, FEATURE_TRAPS))
            {
                return;
            }
            uint32_t count = 0;
            uint32_t structure_count = 0; // those whose result is compared by its fields, few of a program's
            for (uint32_t index = 0; index < state->functions.count; index++)
            {
                const _function_t &function = state->functions.data[index];
                bool runs = _runs_as_constant(state, function);
                count += runs ? 1 : 0;
                structure_count += runs && _compares_by_fields(state, function.results[0]) ? 1 : 0;
            }
            bool fields = false; // a struct compared by its fields, whose functions are owed
            for (uint32_t time = 0; time < 2 && count > 0 && state->kept && !_spent(state); time++)
            {
                bool structures = structure_count > 0 && _below(state, 2) == 0;
                uint32_t chosen = _below(state, structures ? structure_count : count);
                uint32_t found = 0;
                for (uint32_t index = 0; index < state->functions.count; index++)
                {
                    const _function_t &candidate = state->functions.data[index];
                    if (_runs_as_constant(state, candidate) && (!structures || _compares_by_fields(state, candidate.results[0])) && chosen-- == 0)
                    {
                        found = index;
                        break;
                    }
                }
                const _function_t function = state->functions.data[found];
                type_t result = function.results[0];
                const char *bits = ir::same(result, ir::TYPE_FLOAT32) ? "bit_cast[uint32](" : ir::same(result, ir::TYPE_FLOAT64) ? "bit_cast[uint64](" : "";
                bool by_fields = _compares_by_fields(state, result);
                fields = fields || by_fields;
                uint32_t number = _name(state);
                _write_indent(state);
                uint32_t first = _here(state);
                _write(state, "assert(");
                _write(state, bits);
                if (by_fields)
                {
                    _write_name(state, "same_", _structure_of(state, result).number);
                    _write(state, "(");
                }
                _write_name(state, "R_", number);
                _write(state, by_fields ? ", " : bits[0] != 0 ? ") == " : " == ");
                _write(state, bits);
                uint32_t call = _here(state);
                _write_callee(state, function);
                _arguments(state, function, 1 + _below(state, 2));
                uint32_t end = _here(state);
                _write(state, by_fields || bits[0] != 0 ? "))\n" : ")\n");
                _record(state, first, range_kind_t::statement, {});
                state->kept = state->kept && core::append(held, core::text("R_")) && core::append_unsigned(held, number) && core::append(held, core::text(" :: ")) &&
                              core::append(held, core::string_view_t{.data = state->out.bytes.data + call, .length = end - call}) && core::append_byte(held, '\n');
                _count(state, construct_t::constant_run);
                if (by_fields)
                {
                    _count(state, construct_t::constant_fields);
                }
            }
            if (state->kept)
            {
                state->kept = held->bytes.count == 0 || core::append_byte(held, '\n');
                fields = _write_fields_constant(state, held) || fields;
            }
            if (fields)
            {
                _exchange_held(state, held);
                _write_structures_same(state);
                _exchange_held(state, held);
            }
            // Their functions compute from a parameter, so where every leaf is a literal there are none.
            if (state->kept && !state->options.literal_leaves)
            {
                _write_held_constant(state, held);
                _write_constant_work(state, held);
                _write_table_constant(state, held);
            }
        }

        // ---- work run at compile time (plans/006-abstraction 05 R1, AQ670) ------------------------------------------
        //
        // The charging VM runs a program's constants alone, so what those compute is all it meets of the program.
        // Two functions, each called by a constant and by the run and held one value, do there what a run does
        // elsewhere:
        // - `o_<n>`, every operation on operands of one drawn scalar type, its operators, its comparisons as values and
        //   as branches, and its conversions to every other, so each typed row is met by one program in a few hundred;
        // - `x_<n>`, the statements of the program's own families, which the root's declarations are already written
        //   for.
        // Each is of a size fixed by construction, its loops the families' own, far under the tests' step limit
        // (the_drawn_work_ends_far_under_the_limit). Only where no trap is planted, as every constant's call.

        // A scalar type `o_<n>` is written for, by the name it writes, which draws no alias.
        struct _worked_t
        {
            const char *name;
            type_t type;
        };

        static const _worked_t _WORKED[] = {{"int8", ir::TYPE_INT8},     {"uint8", ir::TYPE_UINT8},   {"int16", ir::TYPE_INT16},     {"uint16", ir::TYPE_UINT16},   {"int", ir::TYPE_INT32},   {"uint32", ir::TYPE_UINT32},
                                            {"int64", ir::TYPE_INT64},   {"uint64", ir::TYPE_UINT64}, {"float32", ir::TYPE_FLOAT32}, {"float64", ir::TYPE_FLOAT64}, {"bool", ir::TYPE_BOOL}};
        constexpr uint32_t _WORKED_COUNT = PYCO_SCRIPT_COUNT_OF(_WORKED);

        // A line of `o_<n>` that folds the value `text` gives, of the type `given`, into its `int`: an integer wrapped,
        // a float by its bits, a bool as 0 or 1. `$T` in the text is the operands' type and `$U` the value's.
        static void _write_folded(_state_t *state, const char *text, const _worked_t &operands, const _worked_t &given)
        {
            bool truth = ir::same(given.type, ir::TYPE_BOOL);
            bool wide = ir::same(given.type, ir::TYPE_FLOAT64);
            _write(state, "    total = rotate_left(total, 5) ^ ");
            _write(state, truth ? "(if " : wide ? "int(bit_cast[int64](" : ir::is_float(given.type) ? "bit_cast[int](" : ir::same(given.type, ir::TYPE_INT32) ? "(" : "wrapping_convert[int](");
            for (const char *at = text; *at != 0; at++)
            {
                if (at[0] == '$')
                {
                    at++;
                    _write(state, *at == 'T' ? operands.name : given.name);
                    continue;
                }
                state->kept = state->kept && core::append_byte(&state->out, *at);
            }
            _write(state, truth ? " then 1 else 0)\n" : wide ? ") >> 32)\n" : ")\n");
        }

        // `o_<number>` over `worked`: each operation on `a` and `b` guarded as its production is, so none traps
        // whatever they hold; a count is `n`'s.
        static void _write_operations(_state_t *state, uint32_t number, const _worked_t &worked)
        {
            static const char *const INTEGER[] = {"(a & 15) + (b & 15)", "(a & 15) * (b & 7)", "(a | 16) - (b & 15)", "a / ((b & 7) | 1)", "a % ((b & 7) | 1)", "(a & 63) + 3", "(a | 16) - 3", "a & b", "a | b", "a ^ b", "~a",
                                                  "a << (n & 7)", "a >> (n & 7)", "rotate_left(a, n)", "rotate_right(b, n)", "wrapping_add(a, b)", "wrapping_sub(a, b)", "wrapping_mul(a, b)", "wrapping_neg(a)",
                                                  "saturating_add(a, b)", "saturating_sub(a, b)", "saturating_mul(a, b)", "saturating_neg(a)"};
            static const char *const SIGNED[] = {"-(a & 63)", "abs(-(b & 63))"};
            static const char *const FLOATS[] = {"a + b", "a - b", "a * b", "a / (abs(b) + 0.5)", "a % (abs(b) + 0.5)", "-a", "abs(a)"};
            static const char *const NUMERIC[] = {"min(a, b)", "max(a, b)", "clamp(a, min(b, $T(9)), max(b, $T(9)))"};
            static const char *const TRUTHS[] = {"!a", "a && b", "a || b", "a == b", "a != b"};
            static const char *const COMPARISONS[6] = {"==", "!=", "<", "<=", ">", ">="};
            const _worked_t &truth = _WORKED[_WORKED_COUNT - 1];
            bool integer = ir::is_integer(worked.type);
            bool numeric = integer || ir::is_float(worked.type);
            _write_name(state, "o_", number);
            _write(state, " :: function(a ");
            _write(state, worked.name);
            _write(state, ", b ");
            _write(state, worked.name);
            _write(state, ", n int) int {\n    total := n\n");
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(INTEGER) && integer; at++)
            {
                _write_folded(state, INTEGER[at], worked, worked);
            }
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(SIGNED) && ir::is_signed(worked.type); at++)
            {
                _write_folded(state, SIGNED[at], worked, worked);
            }
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(FLOATS) && ir::is_float(worked.type); at++)
            {
                _write_folded(state, FLOATS[at], worked, worked);
            }
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(NUMERIC) && numeric; at++)
            {
                _write_folded(state, NUMERIC[at], worked, worked);
            }
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(TRUTHS) && !numeric; at++)
            {
                _write_folded(state, TRUTHS[at], worked, truth);
            }
            // Each comparison as a value, as a branch, and as one jumped on by its true edge under `||`, by its false
            // one under `&&`.
            for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(COMPARISONS) && numeric; at++)
            {
                char text[192];
                snprintf(text, sizeof(text), "a %s b", COMPARISONS[at]);
                _write_folded(state, text, worked, truth);
                // And against a constant, which the instruction holds.
                snprintf(text, sizeof(text), "    if a %s %s(9) {\n        total = total ^ %u\n    }\n    if b %s %s(9) || n > 100 {\n        total = total ^ %u\n    }\n", COMPARISONS[at], worked.name, 5 + at, COMPARISONS[at], worked.name, 32 << at);
                _write(state, text);
                snprintf(text, sizeof(text), "    if a %s b {\n        total = total ^ %u\n    }\n    if a %s b || n > 100 {\n        total = total ^ %u\n    }\n    if n < 100 && b %s a {\n        total = total ^ %u\n    }\n", COMPARISONS[at], 3 + at,
                         COMPARISONS[at], 64 << at, COMPARISONS[at], 1024 << at);
                _write(state, text);
            }
            // To each other type, by each conversion there is, one that may trap from what fits any type.
            for (uint32_t at = 0; at < _WORKED_COUNT; at++)
            {
                const _worked_t &to = _WORKED[at];
                opcode_t plain = conversion_of(worked.type, to.type);
                if (plain == opcode_t::convert)
                {
                    _write_folded(state, "$U(a)", worked, to);
                }
                if (plain == opcode_t::convert_checked)
                {
                    _write_folded(state, integer ? "$U(a & 63)" : "$U(clamp(a, 0.0, 63.0))", worked, to);
                    _write_folded(state, "checked_convert[$U](a) ?? $U(1)", worked, to);
                }
                if (deliberate_of(opcode_t::saturating_convert, worked.type, to.type))
                {
                    _write_folded(state, "saturating_convert[$U](a)", worked, to);
                }
                if (deliberate_of(opcode_t::wrapping_convert, worked.type, to.type))
                {
                    _write_folded(state, "wrapping_convert[$U](a)", worked, to);
                }
                if (deliberate_of(opcode_t::bit_cast, worked.type, to.type))
                {
                    _write_folded(state, "bit_cast[$U](a)", worked, to);
                }
            }
            _write(state, "    return total\n}\n\n");
        }

        // `o_<n>` over a drawn type, its call's operands literals of it, at its type's edges one time in five.
        static void _write_operations_constant(_state_t *state, core::string_builder_t *held)
        {
            uint32_t before = state->out.bytes.count;
            const _worked_t &worked = _WORKED[_below(state, _WORKED_COUNT)];
            uint32_t number = _name(state);
            _exchange_held(state, held);
            _write_operations(state, number, worked);
            _exchange_held(state, held);
            // The call written once, then taken back, so the constant and the run are given the same text.
            uint32_t mark = _here(state);
            _write_name(state, "o_", number);
            _write(state, "(");
            _literal(state, worked.type);
            _write(state, ", ");
            _literal(state, worked.type);
            _write(state, ", ");
            _write_unsigned(state, _below(state, 64));
            _write(state, ")");
            char call[128] = {};
            uint32_t length = _here(state) - mark;
            PYCO_SCRIPT_ASSERT(!state->kept || length < sizeof(call), "a call of two literals within its buffer");
            if (state->kept)
            {
                memcpy(call, state->out.bytes.data + mark, length);
                state->kept = core::resize(&state->out.bytes, mark);
            }
            _write_held_assertion(state, held, "", " == ", "", call);
            _count(state, construct_t::constant_operations);
            state->unbudgeted += state->out.bytes.count - before;
        }

        static_assert(_WORKED_COUNT == OPERATION_TYPES, "a function of every operation for each scalar type");

        const char *operation_type_name(uint32_t which)
        {
            return which < _WORKED_COUNT ? _WORKED[which].name : "?";
        }

        bool operations_at_the_edges(uint32_t which, uint32_t pair, core::string_builder_t *out)
        {
            const _worked_t &worked = _WORKED[which];
            bool numeric = !ir::same(worked.type, ir::TYPE_BOOL);
            bool integer = ir::is_integer(worked.type);
            const char *least = !numeric ? "false" : integer ? _SMALLEST[worked.type._value] : "-3.0e30";
            const char *most = !numeric ? "true" : integer ? _LARGEST[worked.type._value] : "1.0e-40";
            const char *a = (pair & 1) != 0 ? most : least;
            const char *b = (pair & 2) != 0 ? most : least;
            uint32_t n = (pair & 1) != 0 ? 63 : 5;
            char call[128];
            snprintf(call, sizeof(call), "o_1(%s(%s), %s(%s), %u)", worked.name, a, worked.name, b, n);
            if (!numeric)
            {
                snprintf(call, sizeof(call), "o_1(%s, %s, %u)", a, b, n);
            }
            _state_t state = {};
            state.kept = true;
            state.receiver = UINT32_MAX;
            state.out = *out;
            _write_operations(&state, 1, worked);
            _write(&state, "R_2 :: ");
            _write(&state, call);
            _write(&state, "\n\nmain :: function() bool {\n    return R_2 == ");
            _write(&state, call);
            _write(&state, "\n}\n");
            *out = state.out;
            return state.kept;
        }

        // `x_<n>`: the statements of each of the root's families in `drawn`, a bit each, over an `int` parameter and an
        // `int` local, the local returned.
        typedef bool (*_family_statement_t)(_state_t *);
        static const _family_statement_t _FAMILY_STATEMENTS[CONSTANT_FAMILIES] = {_fixed_statement, _tree_statement, _wide_statement, _counter_statement, _span_statement, _vector_statement, _reach_statement};

        const char *constant_family_name(uint32_t which)
        {
            static const char *const NAMES[CONSTANT_FAMILIES] = {"fixed", "tree", "wide", "counter", "span", "vector", "reach"};
            return which < CONSTANT_FAMILIES ? NAMES[which] : "?";
        }

        static void _write_families_constant(_state_t *state, core::string_builder_t *held)
        {
            const bool here[CONSTANT_FAMILIES] = {_fixed_here(state), _tree_here(state), _wide_here(state), _counter_here(state), _spans_here(state), _vectors_here(state), _reach_here(state)};
            uint32_t drawn = 0;
            uint32_t asked = state->options.constant_families;
            for (uint32_t family = 0; family < CONSTANT_FAMILIES; family++)
            {
                bool taken = asked != 0 ? (asked & (1u << family)) != 0 : _below(state, 2) == 0;
                drawn |= here[family] && taken ? 1u << family : 0;
            }
            if (drawn == 0)
            {
                return;
            }
            uint32_t before = state->out.bytes.count;
            uint32_t number = _name(state);
            // Its text goes after `main`: no ranges, as its kin have none, and none of it the budget's.
            uint32_t ranges = state->program->ranges.count;
            uint64_t unbudgeted = state->unbudgeted;
            uint32_t marked = state->scope.count;
            _exchange_held(state, held);
            _write_name(state, "x_", number);
            _write_name(state, " :: function(v_", _declare(state, ir::TYPE_INT32, false));
            _write_name(state, " int) int {\n    v_", _declare(state, ir::TYPE_INT32, true));
            _write_name(state, " := v_", state->scope.data[marked].number);
            _write(state, "\n");
            for (uint32_t family = 0; family < CONSTANT_FAMILIES && state->kept; family++)
            {
                if ((drawn & (1u << family)) != 0)
                {
                    _write_indent(state);
                    PYCO_SCRIPT_UNUSED(_FAMILY_STATEMENTS[family](state));
                    _write(state, "\n");
                }
            }
            _write_name(state, "    return v_", state->kept ? state->scope.data[marked + 1].number : 0);
            _write(state, "\n}\n\n");
            _exchange_held(state, held);
            state->scope.count = marked;
            state->unbudgeted = unbudgeted;
            state->program->ranges.count = ranges;
            char call[32];
            snprintf(call, sizeof(call), "x_%u(%u)", number, _below(state, 200));
            _write_held_assertion(state, held, "", " == ", "", call);
            _count(state, construct_t::constant_families);
            state->unbudgeted += state->out.bytes.count - before;
        }

        // Each of the two, one time in two, where no trap is planted and a leaf may be other than a literal; in `main`
        // before any local, as every constant's call.
        static void _run_work(_state_t *state, core::string_builder_t *held)
        {
            if (_has(state, FEATURE_TRAPS) || state->options.literal_leaves)
            {
                return;
            }
            if (state->kept && _below(state, 2) == 0)
            {
                _write_operations_constant(state, held);
            }
            if (state->kept && _below(state, 2) == 0)
            {
                _write_families_constant(state, held);
            }
        }

        // Each declaration written since `first`, a blank line after it, a range of its own: a range is within one
        // declaration, so the reducer deletes them one by one and `_order_declarations` moves them so.
        static void _record_declarations(_state_t *state, uint32_t first)
        {
            uint32_t start = first;
            for (uint32_t at = first; at + 1 < state->out.bytes.count && state->kept; at++)
            {
                if (state->out.bytes.data[at] == '\n' && state->out.bytes.data[at + 1] == '\n')
                {
                    state->kept = core::push(&state->program->ranges, range_t{.file = state->file, .first = start, .end = at + 1, .kind = range_kind_t::function, .type = {}});
                    start = at + 2;
                }
            }
        }

        // The places family (generator/places.h), with FEATURE_PLACES: one to _USES_MOST functions `u_N`, each a use of
        // a place, every pair the language takes drawn alike, or one time in eight the text of a type that holds
        // itself. `main` calls each once under an assertion (_call_uses).
        static void _write_uses(_state_t *state)
        {
            state->uses_count = 0;
            if (!_has(state, FEATURE_PLACES))
            {
                return;
            }
            uint64_t before = state->out.bytes.count;
            uint32_t count = 1 + _below(state, _USES_MOST);
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                uint32_t number = _name(state);
                uint32_t first = _here(state);
                if (_below(state, 8) == 0)
                {
                    cycle_t cycle = {};
                    while (!is_cycle(cycle))
                    {
                        cycle = {.steps = {}, .count = 1 + _below(state, CYCLE_STEPS_MOST), .at = 0, .enumeration = false, .constant = false};
                        for (uint32_t step = 0; step < cycle.count; step++)
                        {
                            cycle.steps[step] = static_cast<cycle_step_t>(_below(state, static_cast<uint32_t>(cycle_step_t::holder)));
                        }
                        cycle.at = _below(state, cycle.count + 1);
                    }
                    cycle.enumeration = _below(state, 2) == 0;
                    cycle.constant = _below(state, 2) == 0;
                    state->kept = state->kept && write_cycle(&state->out, number, cycle);
                    _count(state, construct_t::cycle_text);
                    state->program->cycles[static_cast<uint32_t>(written_step(cycle))][cycle.enumeration ? 1 : 0][cycle.constant ? 1 : 0]++;
                }
                else
                {
                    uint32_t place = _below(state, PLACE_COUNT);
                    uint32_t use = _below(state, USE_COUNT);
                    while (!pair_exists(place, use))
                    {
                        place = _below(state, PLACE_COUNT);
                        use = _below(state, USE_COUNT);
                    }
                    // One of the kind's rows the place takes, each alike.
                    uint32_t chosen = 0;
                    uint32_t fitting = 0;
                    for (uint32_t row = 0; row < use_rows(); row++)
                    {
                        if (use_of(row) == static_cast<use_t>(use) && use_fits(row, place) && _below(state, ++fitting) == 0)
                        {
                            chosen = row;
                        }
                    }
                    state->kept = state->kept && write_pair(&state->out, number, place, chosen);
                    _count(state, construct_t::place_use);
                    state->program->pairs[place][use]++;
                }
                _record_declarations(state, first);
                state->uses[state->uses_count++] = number;
            }
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as the reach family is
        }

        // The scalar types the program's features draw, as the module's table names them; and back.
        static uint32_t _mixed_kinds(_state_t *state, drawn_module::kind_t *kinds)
        {
            uint32_t count = 0;
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_KIND_TYPES); index++)
            {
                const type_t type = _KIND_TYPES[index];
                const bool narrow = ir::same(type, ir::TYPE_INT8) || ir::same(type, ir::TYPE_INT16) || ir::same(type, ir::TYPE_UINT8) || ir::same(type, ir::TYPE_UINT16);
                const bool drawn = ir::same(type, ir::TYPE_INT32) || _has(state, ir::same(type, ir::TYPE_BOOL) ? FEATURE_BOOLS : ir::is_float(type) ? FEATURE_FLOATS : narrow ? FEATURE_NARROW_INTEGERS : FEATURE_WIDE_INTEGERS);
                kinds[count] = static_cast<drawn_module::kind_t>(index);
                count += drawn ? 1 : 0;
            }
            return count;
        }

        // The module's functions for the rest of the program, among those that what is written from here on may call,
        // but for what a constant runs.
        static void _offer_mixed(_state_t *state)
        {
            const drawn_module::table_t *table = _has(state, FEATURE_HOST) && state->kept ? state->program->module.data : nullptr;
            for (uint32_t index = 0; table != nullptr && index < state->mixed.count; index++)
            {
                const drawn_module::function_t &row = table->functions[state->mixed.functions[index]];
                _function_t function = {.number = _name(state), .module = 0, .hosted = true, .host_index = state->mixed.functions[index], .parameter_count = row.parameter_count, .result_count = 1, .results = {_KIND_TYPES[static_cast<uint32_t>(table->types[row.results[0]].kind)]}};
                for (uint32_t at = 0; at < row.parameter_count; at++)
                {
                    function.parameters[at] = _KIND_TYPES[static_cast<uint32_t>(table->types[row.parameters[at].type].kind)];
                    function.modes[at] = row.parameters[at].mode == parameter_mode_t::value ? _mode_t::value : row.parameters[at].mode == parameter_mode_t::reference ? _mode_t::reference : _mode_t::mutable_reference;
                }
                _add_function(state, function);
            }
            state->mixes = table != nullptr;
        }

        // The host family (generator/host_module.h), with FEATURE_HOST: the module drawn, its functions' twins, and one
        // to _HOST_PAIRS_MOST functions `h_N`, each a call of one of them in a form beside its twin's, every function
        // and every form that fits it drawn alike. With FEATURE_TRAPS the last may raise the module's trap.
        static void _write_host(_state_t *state)
        {
            state->host_pair_count = 0;
            if (!_has(state, FEATURE_HOST) || !state->kept)
            {
                return;
            }
            core::array_t<drawn_module::table_t> *module = &state->program->module;
            state->kept = core::resize(module, 1);
            if (!state->kept)
            {
                return;
            }
            drawn_module::table_t *table = module->data;
            const uint32_t functions = 1 + _below(state, _HOST_FUNCTIONS_MOST);
            drawn_module::kind_t kinds[ir::TYPE_COUNT] = {};
            const uint32_t kind_count = _mixed_kinds(state, kinds);
            while (!draw_module(state->random, functions, table) || !add_mixed(state->random, kinds, kind_count, table, &state->mixed))
            {
            }
            uint64_t before = state->out.bytes.count;
            uint32_t first = _here(state);
            module_text_t text = {.table = table, .needed = {}, .sums = false};
            state->kept = write_twins(&state->out, &text);
            const uint32_t count = 1 + _below(state, _HOST_PAIRS_MOST);
            for (uint32_t index = 0; index < count && state->kept && !state->program->host_raises; index++)
            {
                uint32_t function = _below(state, table->function_count);
                uint32_t form = _below(state, HOST_FORM_COUNT);
                for (uint32_t turn = 0; turn < 200 && !form_fits(table, function, form); turn++)
                {
                    function = _below(state, table->function_count);
                    form = _below(state, HOST_FORM_COUNT);
                }
                if (!form_fits(table, function, form))
                {
                    break; // few are, and a module whose every function is a setter's or an event's has other forms
                }
                const bool raises = _has(state, FEATURE_TRAPS) && table->functions[function].raises && _below(state, 2) == 0;
                const uint32_t number = _name(state);
                state->kept = write_host_pair(&state->out, state->random, &text, table, number, function, form, raises);
                state->program->host_raises = raises;
                state->program->host_pairs[static_cast<uint32_t>(table->functions[function].role)][form]++;
                _count(state, construct_t::host_pair);
                state->host_pairs[state->host_pair_count++] = number;
            }
            state->kept = state->kept && write_helpers(&state->out, &text);
            _record_declarations(state, first);
            state->unbudgeted += state->out.bytes.count - before; // outside the budget, as the reach family is
        }

        // Each of the host family's functions called by `main` with an `int`, 0 its right answer, and again with
        // another, which may take another way through the module's function; one that raises, where `raising`, as
        // `main`'s last call.
        static void _call_host(_state_t *state, bool raising)
        {
            uint64_t before = state->out.bytes.count;
            if (!raising && state->host_pair_count > 0)
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write(state, "assert(own_constants() == 0)\n");
                _record(state, first, range_kind_t::statement, {});
            }
            for (uint32_t index = 0; index < state->host_pair_count && state->kept; index++)
            {
                if (raising != (state->program->host_raises && index + 1 == state->host_pair_count))
                {
                    continue;
                }
                for (uint32_t call = 0; call < (raising ? 1u : 2u) && state->kept; call++)
                {
                    _write_indent(state);
                    uint32_t first = _here(state);
                    _write_name(state, "assert(h_", state->host_pairs[index]);
                    _write(state, "(");
                    _expression(state, ir::TYPE_INT32, 0);
                    _write(state, ") == 0)\n");
                    _record(state, first, range_kind_t::statement, {});
                }
            }
            state->unbudgeted += state->out.bytes.count - before;
        }

        // Each of the family's functions called by `main` with an `int` of its own, 0 its right answer, and one time in
        // four run as a constant too, held to 0 as well.
        static void _call_uses(_state_t *state, core::string_builder_t *held)
        {
            uint64_t before = state->out.bytes.count;
            for (uint32_t index = 0; index < state->uses_count && state->kept; index++)
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write_name(state, "assert(u_", state->uses[index]);
                _write(state, "(");
                _expression(state, ir::TYPE_INT32, 0);
                _write(state, ") == 0)\n");
                _record(state, first, range_kind_t::statement, {});
                if (_below(state, 4) == 0)
                {
                    char call[32];
                    snprintf(call, sizeof(call), "u_%u(%u)", state->uses[index], _below(state, 8));
                    _write_held_assertion(state, held, "0 == ", " + ", "", call);
                    _count(state, construct_t::place_constant);
                }
            }
            state->unbudgeted += state->out.bytes.count - before;
        }

        static void _write_root(_state_t *state, uint32_t modules, uint32_t file_index)
        {
            state->module = 0;
            state->file = file_index;
            for (uint32_t module = 1; module <= modules; module++)
            {
                _write_name(state, "import m_", module);
                _write(state, "\n");
            }
            // 21's `math` (005/09 Q15) and 22's `strings` (005-data 10 R8): imported by the root alone, and used by
            // `main` at least once, so W1701 never.
            _write(state, _has(state, FEATURE_MATH) ? "import math\n" : "");
            _write(state, _has(state, FEATURE_STRINGS) ? "import strings\n" : "");
            _write(state, _has(state, FEATURE_HOST) ? "import game\n" : "");
            _write(state, modules > 0 || _has(state, FEATURE_MATH) || _has(state, FEATURE_STRINGS) || _has(state, FEATURE_HOST) ? "\n" : "");
            _write_constants(state, 0);
            _write_type_definitions(state);
            // The structs first, so a payload may hold one.
            _write_structures(state);
            _write_holder(state);
            _write_wide(state);
            _write_fixed(state);
            _write_tree(state);
            _write_counter(state);
            _write_spans(state);
            _write_vectors(state);
            _write_reach(state);
            _write_uses(state);
            _write_host(state);
            _write_enumerations(state);
            if (_has(state, FEATURE_OPTIONALS))
            {
                _write_try_function(state);
            }
            if (_has(state, FEATURE_OPTIONALS) && _has(state, FEATURE_STRINGS) && _has(state, FEATURE_STRUCTS))
            {
                _write_counted_function(state);
            }
            if (_has(state, FEATURE_RESULTS))
            {
                _write_result_functions(state);
            }
            _offer_mixed(state);
            uint32_t count = _has(state, FEATURE_CALLS) ? _below(state, state->options.function_most + 1) : 0;
            for (uint32_t index = 0; index < count && state->kept && !_spent(state); index++)
            {
                _function_t function = {};
                _draw_function(state, 0, &function);
                // The first one time in two gives one of the root's structs, a payload's where one has a struct, so
                // a call's struct result is built into a payload's field or a wrapping (AQ112): drawn as any other,
                // about 11 in 400 programs gave one.
                if (index == 0 && _structures_here(state) && !function.method && _below(state, 2) == 0)
                {
                    function.result_count = 1;
                    function.results[0] = ir::same(state->payload_structure, ir::TYPE_NONE) ? _structure_type(state) : state->payload_structure;
                    _count(state, construct_t::structure_result);
                }
                _add_function(state, function);
                _write_function(state, state->functions.count - 1);
            }
            if (_has(state, FEATURE_RECURSION))
            {
                type_t type = _type(state, true);
                _function_t function = {.number = _name(state), .module = 0, .exported = false, .recursive = true, .parameter_count = 2, .parameters = {ir::TYPE_INT32, type}, .modes = {}, .result_count = 1, .results = {type}};
                function.instance = _has(state, FEATURE_GENERICS) && _below(state, 2) == 0;
                _add_function(state, function);
                _write_recursive(state, state->functions.count - 1);
            }
            if (_has(state, FEATURE_PRESSURE))
            {
                _function_t helper = {.number = _name(state), .module = 0, .exported = false, .recursive = false, .parameter_count = 1, .parameters = {ir::TYPE_INT32}, .modes = {}, .result_count = 1, .results = {ir::TYPE_INT32}};
                _add_function(state, helper);
                _write_function(state, state->functions.count - 1);
                _function_t pressure = {.number = _name(state), .module = 0, .exported = false, .recursive = false, .parameter_count = 1, .parameters = {ir::TYPE_INT32}, .modes = {}, .result_count = 1, .results = {ir::TYPE_INT32}};
                _add_function(state, pressure);
                state->pressure_number = pressure.number;
                _write_pressure(state, state->functions.count - 1, state->functions.count - 2, _pressure_count(state));
            }
            // `main`, its results one to three, calling what came before.
            state->current = UINT32_MAX;
            state->main_result_count = 1 + _below(state, _RESULTS_MOST);
            for (uint32_t result = 0; result < state->main_result_count; result++)
            {
                state->main_results[result] = _type(state, true);
                state->program->main_results[result] = state->main_results[result];
            }
            state->program->main_result_count = state->main_result_count;
            _write(state, "main :: function() ");
            _write(state, state->main_result_count > 1 ? "(" : "");
            for (uint32_t result = 0; result < state->main_result_count; result++)
            {
                _write(state, result > 0 ? ", " : "");
                _write(state, _type_name(state, state->main_results[result]));
            }
            _write(state, state->main_result_count > 1 ? ") {\n" : " {\n");
            state->indent = 1;
            if (_has(state, FEATURE_MATH))
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write(state, "_ = math.floor(0.5)\n");
                _record(state, first, range_kind_t::statement, {});
            }
            if (_has(state, FEATURE_STRINGS))
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write(state, "_ = strings.to_upper(\"a\")\n");
                _record(state, first, range_kind_t::statement, {});
            }
            // Calls run as constants (04 Q11), before any local.
            core::string_builder_t held = {.bytes = {.allocator = state->out.bytes.allocator}};
            const bool mixes = state->mixes;
            state->mixes = false;
            _run_constants(state, &held);
            _run_work(state, &held);
            state->mixes = mixes;
            // The recursive function, by its guarded call, and the pressure function, whose values are all read.
            for (uint32_t index = 0; index < state->functions.count && state->kept; index++)
            {
                const _function_t &function = state->functions.data[index];
                if (function.recursive || (function.number == state->pressure_number && state->pressure_number != 0))
                {
                    _write_indent(state);
                    uint32_t first = _here(state);
                    _write(state, "_ = ");
                    if (function.recursive)
                    {
                        _recursive_call(state, function, 2);
                    }
                    else
                    {
                        _write_name(state, "f_", function.number);
                        _write(state, "(3)");
                    }
                    _write(state, "\n");
                    _record(state, first, range_kind_t::statement, {});
                }
            }
            // An optional local changed by a mutable method's `?.`, where the root has a method that fits: few
            // optional statements are drawn in the root after one, so a run of 400 drew none (005/04 R10).
            // Three times (005/11 R3, from once: mutable optional steps were 0 to 5 a seed).
            for (uint32_t time = 0; time < 3; time++)
            {
                type_t receiver = {};
                uint32_t method = _optionals_here(state) && state->kept ? _mutable_step_method(state, &receiver) : UINT32_MAX;
                if (method != UINT32_MAX)
                {
                    _write_indent(state);
                    uint32_t first = _here(state);
                    _optional_local(state, receiver, method);
                    _write(state, "\n");
                    _record(state, first, range_kind_t::statement, {});
                }
            }
            // Each family's statement once, on an `int` local of their own, where the program holds the family
            // (005/11 R3): drawn at one statement in four to twelve, the fixed family's forms and the trees were 0
            // to 3 a seed of 500 programs, and a family never called reaches none of its rows.
            if (state->kept && (_fixed_here(state) || _tree_here(state) || _wide_here(state) || _reach_here(state)))
            {
                _write_indent(state);
                uint32_t first = _here(state);
                _write_name(state, "v_", _declare(state, ir::TYPE_INT32, true));
                _write(state, " := 0\n");
                _record(state, first, range_kind_t::statement, {});
                typedef bool (*family_statement_t)(_state_t *);
                const family_statement_t STATEMENTS[4] = {_fixed_statement, _tree_statement, _wide_statement, _reach_statement};
                const bool here[4] = {_fixed_here(state), _tree_here(state), _wide_here(state), _reach_here(state)};
                for (uint32_t family = 0; family < 4 && state->kept; family++)
                {
                    if (!here[family])
                    {
                        continue;
                    }
                    _write_indent(state);
                    first = _here(state);
                    PYCO_SCRIPT_UNUSED(STATEMENTS[family](state));
                    _write(state, "\n");
                    _record(state, first, range_kind_t::statement, {});
                }
            }
            _call_uses(state, &held);
            _call_host(state, false);
            if (state->kept)
            {
                _payload_local(state);
            }
            if (state->kept && _below(state, 2) == 0)
            {
                _optional_enum_local(state);
            }
            _statements(state, 0, 2 + _below(state, 6));
            _call_host(state, true);
            _write_indent(state);
            uint32_t statement = _here(state);
            _return_values(state);
            _write(state, "\n");
            _record(state, statement, range_kind_t::statement, {});
            state->indent = 0;
            _write(state, "}\n");
            // Each constant run, after `main` (04 Q11).
            if (held.bytes.count > 0)
            {
                _write(state, "\n");
                state->kept = state->kept && core::append(&state->out, core::view(&held));
            }
            core::destroy(&held.bytes);
            _finish_file(state, "main.pyco");
        }

        // ---- the twins (R15) ----------------------------------------------------------------------------------------

        // The twins' share: 1 to 5 a program with FEATURE_TWINS, about 3, each at depth 1 to 4.
        constexpr uint32_t _TWINS_MOST = 5;
        constexpr uint32_t _TWIN_DEPTH_MOST = 4;

        // One copy of the twin whose draws start at `drawn`, appended to the program's twin bytes; its first byte.
        static uint32_t _twin_copy(_state_t *state, _twin_mode_t mode, test::random_t drawn, type_t type, uint32_t depth)
        {
            *state->random = drawn;
            state->twin = mode;
            state->conditional = 0;
            state->twin_planted = false;
            core::clear(&state->out.bytes);
            PYCO_SCRIPT_UNUSED(_expression(state, type, depth));
            uint32_t first = state->program->twin_bytes.count;
            for (uint32_t at = 0; at < state->out.bytes.count && state->kept; at++)
            {
                state->kept = core::push(&state->program->twin_bytes, state->out.bytes.data[at]);
            }
            return first;
        }

        // A twin: its type and depth drawn, then its expression written twice from the same draws, so both copies have
        // one shape and one set of literals. Nothing of the program is in scope: the twin's leaves are its own.
        static void _twin(_state_t *state)
        {
            type_t type = _type(state, true);
            uint32_t depth = 1 + _below(state, _TWIN_DEPTH_MOST);
            test::random_t drawn = *state->random;
            uint32_t literal_first = _twin_copy(state, _twin_mode_t::literal, drawn, type, depth);
            uint32_t literal_length = state->program->twin_bytes.count - literal_first;
            test::random_t after = *state->random;
            uint32_t opaque_first = _twin_copy(state, _twin_mode_t::opaque, drawn, type, depth);
            uint32_t opaque_length = state->program->twin_bytes.count - opaque_first;
            // The two copies drew alike, so the sequence goes on from where both left it.
            PYCO_SCRIPT_ASSERT(state->random->state == after.state, "a twin's two copies draw alike");
            state->twin = _twin_mode_t::none;
            twin_t twin = {.type = type, .literal_first = literal_first, .literal_length = literal_length, .opaque_first = opaque_first, .opaque_length = opaque_length};
            state->kept = state->kept && core::push(&state->program->twins, twin);
        }

        static void _twins(_state_t *state)
        {
            uint32_t scope = state->scope.count;
            state->scope.count = 0;
            core::string_builder_t held = state->out;
            state->out = {.bytes = {.allocator = state->program->allocator}};
            uint32_t count = 1 + _below(state, _TWINS_MOST);
            for (uint32_t index = 0; index < count && state->kept; index++)
            {
                _twin(state);
            }
            core::destroy(&state->out.bytes);
            state->out = held;
            state->scope.count = scope;
        }

        core::string_view_t twin_literal(const program_t *program, uint32_t twin)
        {
            const twin_t &chosen = program->twins.data[twin];
            return {.data = program->twin_bytes.data + chosen.literal_first, .length = chosen.literal_length};
        }

        core::string_view_t twin_opaque(const program_t *program, uint32_t twin)
        {
            const twin_t &chosen = program->twins.data[twin];
            return {.data = program->twin_bytes.data + chosen.opaque_first, .length = chosen.opaque_length};
        }

        static const char _TWIN_MARK[] = "# twins: ";
        static const char _TWIN_CONSTANT[] = "X :: ";
        static const char _TWIN_LOCAL[] = "    folded := ";
        static const char _TWIN_COMPUTED[] = "    computed := ";

        static bool _append(core::string_builder_t *out, const char *text)
        {
            return core::append(out, core::text(text));
        }

        bool write_twin_program(type_t type, core::string_view_t literal, core::string_view_t opaque, bool folded, program_t *side, twin_spans_t *spans)
        {
            const allocator_t *allocator = side->allocator;
            *side = {.allocator = allocator, .bytes = {.allocator = allocator}, .files = {.allocator = allocator}, .ranges = {.allocator = allocator}, .pressure = {.allocator = allocator}, .features = 0, .constructs = {}, .operations = {}, .types = {}, .planted = {}, .float_constants = {}, .most_live = 0, .main_results = {}, .main_result_count = 0, .twins = {.allocator = allocator}, .twin_bytes = {.allocator = allocator}, .generic_pairs = {.allocator = allocator}};
            core::string_view_t name = ir::type_name(type);
            core::string_builder_t out = {.bytes = {.allocator = allocator}};
            *spans = {.constant_first = 0, .local_first = 0, .length = literal.length};
            bool kept = _append(&out, "main.pyco") && _append(&out, _TWIN_MARK) && core::append(&out, name) && _append(&out, "\n");
            uint32_t text_first = static_cast<uint32_t>(strlen("main.pyco"));
            if (folded)
            {
                kept = kept && _append(&out, _TWIN_CONSTANT);
                spans->constant_first = out.bytes.count - text_first;
                kept = kept && core::append(&out, literal) && _append(&out, "\n\nmain :: function() (") && core::append(&out, name) && _append(&out, ", ") && core::append(&out, name) && _append(&out, ", ") && core::append(&out, name) && _append(&out, ") {\n") && _append(&out, _TWIN_LOCAL);
                spans->local_first = out.bytes.count - text_first;
                kept = kept && core::append(&out, literal) && _append(&out, "\n");
            }
            else
            {
                kept = kept && _append(&out, "\nmain :: function() ") && core::append(&out, name) && _append(&out, " {\n");
            }
            kept = kept && _append(&out, _TWIN_COMPUTED) && core::append(&out, opaque) && _append(&out, folded ? "\n    return X, folded, computed\n}\n" : "\n    return computed\n}\n");
            // One `_opaque_T` for each type the opaque twin passes a leaf through. M3 has no inlining and its SCCP is
            // intraprocedural, so no pass folds through the call at -O, and the runs compute the twin. Once an inliner
            // comes (M6), the optimized runs may fold it too, but the O0 run always computes it: the twins never become
            // vacuous, and the inliner's plan is to keep that so.
            for (uint32_t index = 1; index < ir::TYPE_COUNT && kept; index++)
            {
                core::string_view_t passed = ir::type_name({index});
                char call[32];
                snprintf(call, sizeof(call), "_opaque_%.*s(", static_cast<int>(passed.length), passed.data);
                bool used = false;
                for (uint32_t at = 0; at + strlen(call) <= opaque.length && !used; at++)
                {
                    used = memcmp(opaque.data + at, call, strlen(call)) == 0;
                }
                if (used)
                {
                    kept = _append(&out, "\n_opaque_") && core::append(&out, passed) && _append(&out, " :: function(value ") && core::append(&out, passed) && _append(&out, ") ") && core::append(&out, passed) && _append(&out, " {\n    return value\n}\n");
                }
            }
            file_t file = {.path_first = 0, .path_length = text_first, .text_first = text_first, .text_length = out.bytes.count - text_first};
            kept = kept && core::push(&side->files, file);
            for (uint32_t at = 0; at < out.bytes.count && kept; at++)
            {
                kept = core::push(&side->bytes, out.bytes.data[at]);
            }
            side->main_result_count = folded ? 3 : 1;
            for (uint32_t result = 0; result < side->main_result_count; result++)
            {
                side->main_results[result] = type;
            }
            core::destroy(&out.bytes);
            if (!kept)
            {
                destroy(side);
            }
            return kept;
        }

        // The rest of the line that opens with `prefix` at a line's start in `text`; false when no line does.
        static bool _line_after(core::string_view_t text, const char *prefix, core::string_view_t *rest)
        {
            uint32_t length = static_cast<uint32_t>(strlen(prefix));
            for (uint32_t at = 0; at + length <= text.length; at++)
            {
                if ((at == 0 || text.data[at - 1] == '\n') && memcmp(text.data + at, prefix, length) == 0)
                {
                    uint32_t end = at + length;
                    while (end < text.length && text.data[end] != '\n')
                    {
                        end++;
                    }
                    *rest = {.data = text.data + at + length, .length = end - at - length};
                    return true;
                }
            }
            return false;
        }

        bool twin_of_text(core::string_view_t text, type_t *type, core::string_view_t *literal, core::string_view_t *opaque)
        {
            core::string_view_t name = {};
            if (!_line_after(text, _TWIN_MARK, &name) || !_line_after(text, _TWIN_CONSTANT, literal) || !_line_after(text, _TWIN_COMPUTED, opaque))
            {
                return false;
            }
            for (uint32_t index = 1; index < ir::TYPE_COUNT; index++)
            {
                if (core::equal(ir::type_name({index}), name))
                {
                    *type = {index};
                    return true;
                }
            }
            return false;
        }

        // The file `file`'s declarations written again in a drawn order, reversed or shuffled, the imports before them
        // (17). A declaration is a line that opens with a name at the first column, and what follows to the next such
        // line. Its ranges move with it, so the reducer deletes and replaces what they named.
        static void _order_file(_state_t *state, uint32_t file, bool reversed)
        {
            program_t *program = state->program;
            const file_t &chosen = program->files.data[file];
            char *text = program->bytes.data + chosen.text_first;
            core::array_t<uint32_t> starts = {.allocator = program->allocator};
            core::array_t<uint32_t> order = {.allocator = program->allocator};
            core::array_t<uint32_t> placed = {.allocator = program->allocator};
            core::array_t<char> written = {.allocator = program->allocator};
            for (uint32_t at = 0; at < chosen.text_length && state->kept; at++)
            {
                char byte = text[at];
                bool opens = (at == 0 || text[at - 1] == '\n') && ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_');
                if (opens && (chosen.text_length - at < 7 || memcmp(text + at, "import ", 7) != 0))
                {
                    state->kept = core::push(&starts, at);
                }
            }
            uint32_t count = starts.count;
            state->kept = state->kept && core::resize(&order, count) && core::resize(&placed, count) && core::reserve(&written, chosen.text_length);
            if (state->kept && count > 1)
            {
                PYCO_SCRIPT_ASSERT(text[chosen.text_length - 1] == '\n', "a file's last declaration ends its line");
                if (!reversed)
                {
                    _shuffled(state, order.data, count);
                }
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t moved = reversed ? count - 1 - index : order.data[index];
                    uint32_t first = starts.data[moved];
                    uint32_t end = moved + 1 < count ? starts.data[moved + 1] : chosen.text_length;
                    placed.data[moved] = starts.data[0] + written.count;
                    for (uint32_t at = first; at < end; at++)
                    {
                        PYCO_SCRIPT_UNUSED(core::push(&written, text[at])); // within its reserve
                    }
                }
                PYCO_SCRIPT_ASSERT(written.count == chosen.text_length - starts.data[0], "every declaration is written once");
                memcpy(text + starts.data[0], written.data, written.count);
                for (uint32_t index = 0; index < program->ranges.count; index++)
                {
                    range_t &range = program->ranges.data[index];
                    if (range.file != file)
                    {
                        continue;
                    }
                    // The last declaration that starts at or before it.
                    uint32_t low = 0;
                    uint32_t high = count;
                    while (high - low > 1)
                    {
                        uint32_t middle = low + (high - low) / 2;
                        if (starts.data[middle] <= range.first)
                        {
                            low = middle;
                        }
                        else
                        {
                            high = middle;
                        }
                    }
                    PYCO_SCRIPT_ASSERT(range.first >= starts.data[low] && range.end <= (low + 1 < count ? starts.data[low + 1] : chosen.text_length), "a range is within one declaration");
                    range.end = placed.data[low] + (range.end - starts.data[low]);
                    range.first = placed.data[low] + (range.first - starts.data[low]);
                }
            }
            core::destroy(&starts);
            core::destroy(&order);
            core::destroy(&placed);
            core::destroy(&written);
        }

        // The order of a program's declarations, which never matters (02): as they are written one time in four, each
        // file's reversed one time in four, and shuffled otherwise. Every definition is written above its uses, but for
        // the constants' runs, so in that one order a checker that reads a definition before its turn is never met
        // (AQ528: an enum's case read before anything made it, below its use).
        static void _order_declarations(_state_t *state)
        {
            uint32_t drawn = _below(state, 4);
            for (uint32_t file = 0; file < state->program->files.count && drawn > 0 && state->kept; file++)
            {
                _order_file(state, file, drawn == 1);
            }
            if (drawn > 0)
            {
                _count(state, drawn == 1 ? construct_t::reversed_declarations : construct_t::shuffled_declarations);
            }
        }

        bool generate(test::random_t *random, const options_t &options, program_t *program)
        {
            const allocator_t *allocator = program->allocator;
            *program = {.allocator = allocator, .bytes = {.allocator = allocator}, .files = {.allocator = allocator}, .ranges = {.allocator = allocator}, .pressure = {.allocator = allocator}, .features = options.features, .constructs = {}, .operations = {}, .types = {}, .planted = {}, .float_constants = {}, .most_live = 0, .main_results = {}, .main_result_count = 0, .twins = {.allocator = allocator}, .twin_bytes = {.allocator = allocator}, .generic_pairs = {.allocator = allocator}, .module = {.allocator = allocator}};
            if (program->features == 0)
            {
                program->features = test::next(random) & FEATURE_ALL;
            }
            program->features = options.hosted ? program->features : program->features & ~FEATURE_HOST;
            _state_t state = {.random = random,
                              .options = options,
                              .program = program,
                              .out = {.bytes = {.allocator = allocator}},
                              .module = 0,
                              .file = 0,
                              .indent = 0,
                              .written = 0,
                              .scope = {.allocator = allocator},
                              .functions = {.allocator = allocator},
                              .constants = {.allocator = allocator},
                              .structures = {.allocator = allocator},
                              .distincts = {.allocator = allocator},
                              .aliases = {.allocator = allocator},
                              .enumerations = {.allocator = allocator},
                              .labels = {.allocator = allocator},
                              .next_name = 0,
                              .loop_depth = 0,
                              .in_defer = false,
                              .current = UINT32_MAX,
                              .lent = {},
                              .lent_count = 0,
                              .hidden_index = {},
                              .hidden_type = {},
                              .hidden_assignable = {},
                              .hidden_count = 0,
                              .main_results = {},
                              .main_result_count = 0,
                              .pressure_number = 0,
                              .receiver = UINT32_MAX,
                              .twin = _twin_mode_t::none,
                              .conditional = 0,
                              .twin_planted = false,
                              .try_number = 0,
                              .counted_number = 0,
                              .try_type = {},
                              .result_number = 0,
                              .pair_number = 0,
                              .uses = {},
                              .uses_count = 0,
                              .host_pairs = {},
                              .host_pair_count = 0,
                              .mixed = {},
                              .mixes = false,
                              .fault_number = 0,
                              .result_type = {},
                              .payload_structure = ir::TYPE_NONE,
                              .kept = true};
            // The modules first, so the root's main.pyco is written last but listed first: its file index is 0, and
            // the modules' are 1 up.
            uint32_t modules = _has(&state, FEATURE_MODULES) ? 1 + _below(&state, options.module_most) : 0;
            for (uint32_t module = 1; module <= modules && state.kept; module++)
            {
                _write_module(&state, module, module);
            }
            _write_root(&state, modules, modules + 1);
            // main.pyco was added last: move its record first, and renumber the ranges' files to match.
            if (state.kept && program->files.count > 1)
            {
                file_t root = program->files.data[program->files.count - 1];
                for (uint32_t index = program->files.count - 1; index > 0; index--)
                {
                    program->files.data[index] = program->files.data[index - 1];
                }
                program->files.data[0] = root;
                for (uint32_t index = 0; index < program->ranges.count; index++)
                {
                    range_t &range = program->ranges.data[index];
                    range.file = range.file == modules + 1 ? 0 : range.file;
                }
            }
            else if (state.kept)
            {
                for (uint32_t index = 0; index < program->ranges.count; index++)
                {
                    program->ranges.data[index].file = 0;
                }
            }
            if (state.kept)
            {
                _order_declarations(&state);
            }
            // The twins last, so a program draws the same text whether its mask holds FEATURE_TWINS or not.
            if (state.kept && _has(&state, FEATURE_TWINS))
            {
                _twins(&state);
            }
            core::destroy(&state.out.bytes);
            core::destroy(&state.scope);
            core::destroy(&state.functions);
            core::destroy(&state.constants);
            core::destroy(&state.structures);
            core::destroy(&state.distincts);
            core::destroy(&state.aliases);
            core::destroy(&state.enumerations);
            core::destroy(&state.labels);
            return state.kept;
        }

        void destroy(program_t *program)
        {
            core::destroy(&program->bytes);
            core::destroy(&program->files);
            core::destroy(&program->ranges);
            core::destroy(&program->pressure);
            core::destroy(&program->twins);
            core::destroy(&program->twin_bytes);
            core::destroy(&program->generic_pairs);
            core::destroy(&program->module);
        }

        core::string_view_t path(const program_t *program, uint32_t file)
        {
            const file_t &chosen = program->files.data[file];
            return {.data = program->bytes.data + chosen.path_first, .length = chosen.path_length};
        }

        core::string_view_t text(const program_t *program, uint32_t file)
        {
            const file_t &chosen = program->files.data[file];
            return {.data = program->bytes.data + chosen.text_first, .length = chosen.text_length};
        }

        bool is_pressure_function(const program_t *program, core::string_view_t name)
        {
            uint32_t start = 0;
            for (uint32_t at = 0; at < program->pressure.count; at++)
            {
                if (program->pressure.data[at] == '\0')
                {
                    core::string_view_t candidate = {.data = program->pressure.data + start, .length = at - start};
                    if (core::equal(candidate, name))
                    {
                        return true;
                    }
                    start = at + 1;
                }
            }
            return false;
        }
    } // namespace generator
} // namespace pyco_script
