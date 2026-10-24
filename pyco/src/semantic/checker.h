#pragma once
// semantic/checker.h - the seams between the checker's files, which no other module sees: the checker's state, and the
// functions each file gives the others.
//
//   declarations.cpp  check(): the module-level pass, its collection of definitions and of each file's imports, names,
//                     the shadowing ban, qualified names, module-level statements (E0213), signatures and the entry
//                     point (E2006, E2007)
//   constants.cpp     constants resolved in dependency order on the resolution's own stack, E0210's cycles, typed
//                     definitions (E0211), and untyped float constants nothing uses
//   expressions.cpp   the expression checker: every form a constant can hold, typed by 03's rules and folded
//   calls.cpp         the postfix forms: conversions, limits, built-in functions and deliberate conversions
//   folding.cpp       values: making them, and 03's operations on them through core/scalars.h
//   universe.cpp      the universe scope
//   types.cpp         the type table
//   program.cpp       programs, models and the feature list
//   dump.cpp          the model as text
//
// resolver.cpp, which finds a program from its root file, is public API of its own and needs none of these seams.

#include "semantic.h"

namespace pyco
{
    namespace semantic
    {
        // An untyped float's error in one float type (04 C4, AI1). A computation's error (E0306, E0307, E0309, E9902)
        // stands at its operation, and an operand's that does not fit the type (E0304) at that operand: each is a
        // record, reported once however many types and uses give it. A fit error of the value itself (E0304) stands at
        // the use that takes the type.
        struct _float_error_t
        {
            diagnostics::code_t code; // none: the value is good in this type
            uint32_t computation;     // the record plus 1; 0 for a fit error of the value itself
        };

        struct _computation_t
        {
            diagnostics::code_t code;
            uint32_t file;
            source::range_t range;
            bool reported;
        };

        // What the checker keeps of each value beyond the model's constant_t, for untyped floats.
        struct _float_detail_t
        {
            _float_error_t errors[2]; // in float32, then float64
            // The exact decimal of a float literal, a constant naming one, or their negation, which a conversion to an
            // integer type truncates exactly (04 C1); 0 for any other value.
            const core::decimal_number_t *decimal;
            bool negated;
        };

        enum class _definition_class_t : uint32_t
        {
            unknown = 0,
            classifying, // on the path being followed
            constant,
            alias,
        };

        enum class _resolution_state_t : uint32_t
        {
            unresolved = 0,
            visiting, // on the resolution's stack
            resolved,
        };

        // What the checker keeps of each symbol while it works.
        struct _declared_t
        {
            _definition_class_t definition_class; // a `NAME :: right` definition's, once its right side is classified
            _resolution_state_t state;            // a constant's
            uint32_t index;                       // Tarjan's: the order of visit, from 1
            uint32_t lowlink;
            uint32_t first_dependency; // into the checker's `dependencies`
            uint32_t dependency_count;
            bool on_stack;
            bool self_dependent;
        };

        struct _module_scope_t
        {
            core::hash_map_t<core::name_t, symbol_t> names;
            core::hash_map_t<core::name_t, bool> undefined; // names whose E0202 the module level has reported (V3)
        };

        // A file's imports (17): between its module's scope and its functions', one file's never reaching another's.
        struct _file_scope_t
        {
            core::hash_map_t<core::name_t, symbol_t> names; // a module name or an imported name
        };

        // One frame of the resolution's stack: a constant, and the next of its dependencies to visit.
        struct _resolution_frame_t
        {
            symbol_t symbol;
            uint32_t next;
        };

        struct _checker_t
        {
            const program_t *program;
            const source::registry_t *registry;
            core::interner_t *interner;
            diagnostics::list_t *diagnostics;
            model_t *model;
            const check_options_t *options;
            const allocator_t *allocator;
            bool refused; // an allocation was refused, so the model is incomplete
            core::hash_map_t<core::name_t, symbol_t> universe;
            core::array_t<_module_scope_t> scopes;    // per module
            core::array_t<_file_scope_t> file_scopes; // per file
            uint32_t next_import;                     // collection's place in the program's imports
            core::array_t<uint32_t> file_modules;     // each file's module
            core::array_t<_declared_t> declared;      // per symbol
            core::array_t<symbol_t> dependencies;
            core::array_t<_resolution_frame_t> frames;
            core::array_t<symbol_t> components; // Tarjan's stack
            uint32_t visits;
            core::array_t<_float_detail_t> floats; // per value
            core::array_t<_computation_t> computations;
            core::string_builder_t text; // scratch for diagnostics' arguments, notes and fixes
        };

        // Where an expression is checked: its file, with its tree and side arrays, and whether a constant expression
        // is required there (18's five places; at the module level, every expression).
        struct _context_t
        {
            uint32_t file;
            uint32_t module;
            const syntax::tree_t *tree;
            file_model_t *side;
            bool requires_constant;
        };

        // What checking an expression gives: its type where it stands, and its value when it is constant.
        struct _operand_t
        {
            type_t type;
            value_t value; // 0 when it is not constant
        };

        constexpr _operand_t ERROR_OPERAND = {.type = TYPE_ERROR, .value = {0}};

        // ---- declarations.cpp ---------------------------------------------------------------------------------------

        _context_t _context(_checker_t *checker, uint32_t file);
        source::range_t _range(const _context_t &context, uint32_t node);
        source::range_t _token_range(const _context_t &context, uint32_t token);
        source::range_t _span(source::range_t first, source::range_t last); // from one's start to the other's end
        core::string_view_t _text(const _checker_t *checker, source::range_t range);
        core::name_t _name(const _context_t &context, uint32_t name_node);
        const syntax::node_t &_node(const _context_t &context, uint32_t node);
        syntax::node_kind_t _kind(const _context_t &context, uint32_t node);
        // The symbol a scope holds for a name where the module level of `context`'s file sees it: the file's imports,
        // the module's scope, then the universe.
        symbol_t _lookup(_checker_t *checker, const _context_t &context, core::name_t name);
        // What a symbol a scope holds means: an imported name the definition it names; anything else, an imported name
        // in error among them, itself.
        symbol_t _meaning(const _checker_t *checker, symbol_t symbol);
        // The export a qualified name reaches, `shapes.area`: `postfix`'s operand is a name of the module name
        // `module`, and its first suffix a `.` selector. 0 when the module has no such export, which is E1713 at the
        // use when `report`, or when the module name is in error, quietly.
        symbol_t _export(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t module, bool report);
        // Whether `postfix` is a qualified name: a name of a module name, then a `.` selector.
        bool _is_qualified(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t *module);
        // E1715: a module's name where a value or a type goes.
        void _module_used(_checker_t *checker, const _context_t &context, uint32_t name_node);
        symbol_t _add_symbol(_checker_t *checker, const symbol_row_t &row);
        symbol_row_t &_row(_checker_t *checker, symbol_t symbol);
        void _record(const _context_t &context, uint32_t node, type_t type, value_t value);
        void _record_symbol(const _context_t &context, uint32_t node, symbol_t symbol);
        void _record_resolution(const _context_t &context, uint32_t node, resolution_t resolution);
        // The first construct beyond M3's subset decides the status; checking goes on past every one (R5).
        void _unsupported(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range);
        // E0202 at a name nothing declares, once per name at the module level (V3).
        void _undefined(_checker_t *checker, const _context_t &context, uint32_t name_node);
        void _refused(_checker_t *checker);
        // The scratch text, cleared, for building one argument.
        core::string_builder_t *_scratch(_checker_t *checker);

        // ---- universe.cpp -------------------------------------------------------------------------------------------

        bool _build_universe(_checker_t *checker);

        // ---- constants.cpp ------------------------------------------------------------------------------------------

        // Resolves a constant and, first, every constant it depends on, as one walk on the resolution's own stack (K3).
        void _resolve_constant(_checker_t *checker, symbol_t constant);
        // Gives every untyped float constant that nothing uses its default type, which stands in for a use (C4).
        void _finish_untyped_floats(_checker_t *checker);

        // ---- expressions.cpp ----------------------------------------------------------------------------------------

        // Checks an expression and folds it when its operands are constant. `expected` is the type its context gives
        // an untyped constant (03's five rules), or TYPE_NONE; the caller adapts the result.
        _operand_t _expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);
        // What a use of `symbol` at `node` gives as a value, `symbol` being what the name or qualified name means: a
        // constant's value, resolved first if it is not yet, or the error type, reported where the symbol is no value.
        _operand_t _symbol_operand(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t symbol);

        enum class _adapted_t : uint32_t
        {
            adapted = 0, // the operand has the target type
            mismatch,    // an untyped constant that can't take it, such as an integer for a `bool`: the caller's code
            failed,      // reported, and the operand is the error
        };

        // Gives an untyped operand the type `target` where it is used, recording the type and value at `node` (0 for
        // a chain's prefix, which has none), with any error at `range`. A typed operand is left as it is.
        _adapted_t _adapt(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target);
        // A type written in a type's place: a name of a scalar type, E0315 for one that is not, and `unsupported` for
        // the types beyond M3's subset.
        type_t _resolve_type(_checker_t *checker, const _context_t &context, uint32_t node);

        // ---- calls.cpp ----------------------------------------------------------------------------------------------

        _operand_t _postfix(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);
        // `T(x)` of an operand already checked (03 "Conversions"), each error at `call`: E0310 for a number to `bool`,
        // E0304 where a constant's conversion would trap, E0309 for a float64 constant beyond float32 (C2).
        _operand_t _convert(_checker_t *checker, type_t target, _operand_t operand, source::range_t argument, source::range_t call);

        // ---- folding.cpp --------------------------------------------------------------------------------------------

        enum class _operator_t : uint32_t
        {
            none = 0,
            add,
            subtract,
            multiply,
            divide,
            remainder,
            bit_and,
            bit_or,
            bit_xor,
            shift_left,
            shift_right,
            logic_and,
            logic_or,
            equal,
            not_equal,
            less,
            less_equal,
            greater,
            greater_equal,
        };

        _operator_t _operator_of(syntax::token_kind_t kind);

        value_t _typed_value(_checker_t *checker, type_t type, uint64_t bits);
        value_t _integer_value(_checker_t *checker, const core::exact_integer_t &integer);
        value_t _float_value(_checker_t *checker, float32_t as_float32, float64_t as_float64, const _float_detail_t &detail);
        const constant_t &_constant(const _checker_t *checker, value_t value);
        const _float_detail_t &_float_detail(const _checker_t *checker, value_t value);
        // A record of an untyped float's error, for both float types when both give it at one place.
        uint32_t _computation(_checker_t *checker, diagnostics::code_t code, uint32_t file, source::range_t range);
        // An untyped float's value in a float type, or false, its error reported: a record's at its place, once, and a
        // fit error of the value itself at `use`. An operand's E0304 is labelled at `use` with the type when `given`,
        // a use having given it (AI1); a constant nothing uses takes its default type, which no use gives.
        bool _take_float(_checker_t *checker, value_t value, type_t type, source::range_t use, bool given, uint64_t *bits);

        // 03's typed operations on constant bits, through core/scalars.h. Each gives core's trap, or none.
        core::scalar_trap_t _fold_binary(type_t type, _operator_t operation, uint64_t left, uint64_t right, uint64_t *result);
        core::scalar_trap_t _fold_shift(type_t type, _operator_t operation, uint64_t value, type_t count_type, uint64_t count, uint64_t *result);
        bool _fold_comparison(type_t type, _operator_t operation, uint64_t left, uint64_t right);
        core::scalar_trap_t _fold_negate(type_t type, uint64_t value, uint64_t *result);
        uint64_t _fold_bit_not(type_t type, uint64_t value);
        core::scalar_trap_t _fold_convert(type_t to, type_t from, uint64_t value, uint64_t *result);
        bool _is_finite(type_t type, uint64_t bits); // for a float type; any other value is finite

        // The built-in functions on constant bits of one type.
        core::scalar_trap_t _fold_built_in(built_in_t built_in, type_t type, core::view_t<const uint64_t> arguments, type_t second_type, uint64_t *result);
        uint64_t _fold_saturating_convert(type_t to, type_t from, uint64_t value);
        uint64_t _fold_wrapping_convert(type_t to, type_t from, uint64_t value);
        uint64_t _fold_bit_cast(type_t to, type_t from, uint64_t value);
    } // namespace semantic
} // namespace pyco
