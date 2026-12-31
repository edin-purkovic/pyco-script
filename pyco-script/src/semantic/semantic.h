#pragma once
// semantic/semantic.h - the checker (plans/003 04 and 05): it turns a program's syntax trees into one resolved, typed
// model (V2, D4), so the IR builder never reads a name or a type's spelling again. It builds on syntax/ (V1).
//
// A program is modules of files, the root module first (17). The resolver (resolver.cpp) finds them from the root's
// imports by 17's standard rules, through a source the host gives, and the checker reads them through program_t and
// reports into a diagnostics list. What it learns is the model_t: the type table, the symbols, the folded constants,
// and side arrays per file indexed by node (02 R2), since the tree itself is finished and flat. Stage 04 checks the
// module level of each module: its imports, its definitions and their names, the shadowing ban, functions'
// signatures, every constant, folded, and the required entry point. Stage 05 walks every function body (bodies.cpp):
// its blocks and locals, its statements and its calls, each typed by the same expression checker, and its flow. Once
// every body is checked, what needs every use follows (uses.cpp): the warnings, and the renames.
//
// A construct beyond M3's subset (001/01) ends the compilation `unsupported`, naming the earliest such construct's
// feature in program order (features.inc, 05 R9), and checking goes on past it with the construct in error, so every
// other error is still found (04 R5); a compilation that ends so reports no warning.

#include "../bytecode/bytecode.h"
#include "../host/host.h"
#include "../syntax/syntax.h"

namespace pyco_script
{
    namespace semantic
    {
        // ---- features beyond M3's subset (features.inc) -------------------------------------------------------------

        enum class feature_t : uint32_t
        {
            none = 0,
#define PYCO_SCRIPT_FEATURE(name, chapter, milestone) name,
#include "features.inc"
#undef PYCO_SCRIPT_FEATURE
        };

        // Every feature but `none`, in the list's order.
        uint32_t feature_count();
        feature_t feature_at(uint32_t index);
        core::string_view_t feature_name(feature_t feature);      // "arrays"
        uint32_t feature_chapter(feature_t feature);              // docs/language's chapter
        core::string_view_t feature_milestone(feature_t feature); // the roadmap's milestone that builds it: "M4a"
        // The feature a name such as "arrays" names; false when none does.
        bool feature_from_name(core::string_view_t name, feature_t *feature);

        // ---- types (types.cpp) --------------------------------------------------------------------------------------

        // A type: a handle into the compilation's type table, where each type is interned once (04 R1). Two types are
        // the same exactly when their handles are equal; nothing compares spellings.
        struct type_t
        {
            uint32_t _value;
        };

        inline bool same(type_t first, type_t second)
        {
            return first._value == second._value;
        }

        enum class type_kind_t : uint32_t
        {
            none = 0, // no type: what a statement has
            error,    // a construct in error, accepted wherever any type is, so nothing depends on it twice (V3)
            boolean,  // bool
            int8,     // int8 to int64, two's complement
            int16,
            int32, // also written `int`, and written `int` in diagnostics
            int64,
            uint8, // uint8 to uint64
            uint16,
            uint32,
            uint64,
            float32, // also written `float`, and written `float` in diagnostics
            float64,
            untyped_integer, // an untyped integer constant (03), which takes its type where it is used
            untyped_float,   // an untyped float constant
            string,          // `string` (10, 005/05 R1): counted, its bytes valid UTF-8
            signature,       // a function's: each parameter's type and mode, then the result
            results,         // several results, or none at all: the type of a call that has no single value (E0514)
            structure,       // a struct (06): its one operand is its definition's symbol, so two structs are two types
            distinct,        // a distinct type (16): its definition's symbol, then its base, so two are two types (005/02 R4)
            enumeration,     // an enum (07): its definition's symbol, then its underlying integer type (005/03 R1)
            optional,        // `?T` (08): its one operand, its value's type, so two spellings are one type (005/04 R1)
            result,          // `T or E` (08): its success, a `results` type for several values, then its error (005/04 R1)
            array,           // `[]T` (09): its one operand, its element's type, structural, as an optional is (005/06 R1)
            fixed,           // `[N]T` (09): its element's type, then its length, structural (005/06 R2)
            map,             // `[K: V]` (09): its key's type, then its value's, structural (005/07 R1)
            span,            // `span[T]` (11): its element's type, structural, a parameter's alone (005/07 R11)
            vector,          // `vec2` to `ivec4` (15): its component's type (`float` or `int`), then its count (005/08 R2)
            quaternion,      // `quat` (15): four `float` components, `x y z w`, no operands (005/08 R2)
            matrix,          // `mat3`, `mat4` (15): its count of columns, each a `vec` of that count (005/08 R2)
            interface,       // an interface (13, 006/02): its definition's symbol, so two interfaces are two types
            parameter,       // a generic's type parameter (14, 006/03 R2): its symbol, so two parameters are two types
            handle,          // a host's handle (20): its definition's symbol, so two handles are two types; below the checker a `uint64`
        };

        // The built-in types have fixed handles, in type_kind_t's order, so a handle's kind is its value for them.
        constexpr type_t TYPE_NONE = {0};
        constexpr type_t TYPE_ERROR = {1};
        constexpr type_t TYPE_BOOL = {2};
        constexpr type_t TYPE_INT8 = {3};
        constexpr type_t TYPE_INT16 = {4};
        constexpr type_t TYPE_INT32 = {5};
        constexpr type_t TYPE_INT64 = {6};
        constexpr type_t TYPE_UINT8 = {7};
        constexpr type_t TYPE_UINT16 = {8};
        constexpr type_t TYPE_UINT32 = {9};
        constexpr type_t TYPE_UINT64 = {10};
        constexpr type_t TYPE_FLOAT32 = {11};
        constexpr type_t TYPE_FLOAT64 = {12};
        constexpr type_t TYPE_UNTYPED_INTEGER = {13};
        constexpr type_t TYPE_UNTYPED_FLOAT = {14};
        constexpr type_t TYPE_STRING = {15};
        constexpr uint32_t BUILT_IN_TYPE_COUNT = TYPE_STRING._value + 1;
        // The vectors of 15 (005/08 R2): interned right after the built-ins, in this order, so each has a fixed handle
        // the universe names; a vector's kind is `vector`, its operands its component and its count.
        constexpr type_t TYPE_VEC2 = {16};
        constexpr type_t TYPE_VEC3 = {17};
        constexpr type_t TYPE_VEC4 = {18};
        constexpr type_t TYPE_IVEC2 = {19};
        constexpr type_t TYPE_IVEC3 = {20};
        constexpr type_t TYPE_IVEC4 = {21};
        // `quat`, `mat3` and `mat4` (15, 005/08-2), interned right after the vectors at fixed handles too.
        constexpr type_t TYPE_QUAT = {22};
        constexpr type_t TYPE_MAT3 = {23};
        constexpr type_t TYPE_MAT4 = {24};

        // How a parameter is passed (05 "Parameters"), part of its function's signature.
        enum class parameter_mode_t : uint32_t
        {
            value = 0,
            reference,         // `&`
            mutable_reference, // `&mutable`
        };

        // A type: its kind, and its operands from `first` on in the table's `operands`. A signature's operands are each
        // parameter's type and mode in turn, then its result: one type, or a `results` type for none or several. A
        // `results` type's operands are its types. A struct's one operand is its definition's symbol, which makes it
        // nominal (005/01 R1): its fields are the model's, after its symbol. A distinct type's operands are its
        // definition's symbol and its base, nominal by the symbol (005/02 R4). An enum's are its definition's symbol
        // and its underlying integer type, nominal by the symbol (005/03 R1). An optional's is its value's type,
        // structural (005/04 R1). An array's is its element's type, and a second, a 0, where it is a literal's whose
        // length waits (AQ691). M4 adds kinds, interned by their operands, not a redesign.
        struct type_row_t
        {
            type_kind_t kind;
            uint32_t first;
            uint32_t count;
            bool mentions;  // a parameter, or a type mentioning one, among its operands (03 R2): set when interned
            bool untyped;   // a literal's that waits (AQ685, AQ691): a part of it untyped, or an array's length
            uint8_t levels; // the least it nests, as E9918 counts it, a record in it counted as none; 255 for more
        };

        // One compilation's types. `type_table_t types = {}` is empty; the checker fills in the built-ins first.
        struct type_table_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<type_row_t> rows;
            core::array_t<uint32_t> operands;
            core::hash_map_t<uint64_t, uint32_t> _by_hash; // a row's structural hash to the last row with it
            core::array_t<uint32_t> _same_hash;            // each row's previous row with its hash, 0 for none
            core::array_t<core::string_view_t> names;      // a struct's, a distinct type's or an enum's name, by its row, as a diagnostic writes it
        };

        // Puts the built-in types at their handles. False when the allocator refuses.
        [[nodiscard]] bool add_built_in_types(type_table_t *table);
        // The signature of these parameters and this result, interned. False when the allocator refuses.
        [[nodiscard]] bool intern_signature(type_table_t *table, core::view_t<const type_t> parameters, core::view_t<const parameter_mode_t> modes, type_t result, type_t *signature);
        // The type of `types` as several results; 0 types is a call that returns nothing.
        [[nodiscard]] bool intern_results(type_table_t *table, core::view_t<const type_t> types, type_t *results);
        // The struct `symbol` defines, named `name` (the interner's), interned: one type for each definition.
        [[nodiscard]] bool intern_structure(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *structure);
        uint32_t structure_symbol(const type_table_t *table, type_t structure); // the symbol a struct type's definition has
        // A generic struct's or enum's instance (plans/006-abstraction 03 R8): one type for each instance's symbol,
        // which the checker makes, its type arguments kept beside it so an instance in its generic's own code, its
        // arguments mentioning a parameter, mentions one too.
        [[nodiscard]] bool intern_structure_instance(type_table_t *table, uint32_t symbol, core::view_t<const type_t> arguments, core::string_view_t name, type_t *structure);
        [[nodiscard]] bool intern_enumeration_instance(type_table_t *table, uint32_t symbol, type_t underlying, core::view_t<const type_t> arguments, core::string_view_t name, type_t *enumeration);
        // The distinct type `symbol` defines over `base`, named `name`, interned: one type for each definition.
        [[nodiscard]] bool intern_distinct(type_table_t *table, uint32_t symbol, type_t base, core::string_view_t name, type_t *distinct);
        // An interface's type (13, plans/006-abstraction 02): its definition's symbol, its members the symbols after
        // it.
        [[nodiscard]] bool intern_interface(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *interface_type);
        uint32_t interface_symbol(const type_table_t *table, type_t interface_type);
        bool is_interface(const type_table_t *table, type_t type);
        // A generic's type parameter (14, plans/006-abstraction 03 R2): its symbol, which holds its constraints, named
        // as written. No predicate of a kind of value answers true for it; the constraints say what it allows.
        [[nodiscard]] bool intern_parameter(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *parameter);
        uint32_t parameter_symbol(const type_table_t *table, type_t parameter);
        bool is_parameter(const type_table_t *table, type_t type);
        // Whether a type is a parameter or holds one anywhere in its operands: an optional's value, an array's element,
        // a signature's parameter (03 R2: the constraint table is asked wherever an operand's type mentions one).
        bool mentions_parameter(const type_table_t *table, type_t type);
        // The least levels a type nests, as E9918 counts them, a struct or an enum in it counted as none: known with no
        // record laid out. 255 stands for that many and more.
        uint32_t levels_of(const type_table_t *table, type_t type);
        bool is_distinct(const type_table_t *table, type_t type);
        uint32_t distinct_symbol(const type_table_t *table, type_t distinct); // its definition's symbol
        type_t distinct_base(const type_table_t *table, type_t distinct);     // the type it was defined over: a distinct type's own base
        // A type's representation (005/02 R4, R6): a distinct type followed down its bases to a scalar or a struct, any
        // other type itself. The one routine that follows a distinct type to its base: every rule that treats a
        // distinct value as its representation asks it, and `lowered` asks it first.
        type_t representation(const type_table_t *table, type_t type);
        // The enum `symbol` defines over the integer type `underlying`, named `name`, interned: one type for each
        // definition (005/03 R1).
        [[nodiscard]] bool intern_enumeration(type_table_t *table, uint32_t symbol, type_t underlying, core::string_view_t name, type_t *enumeration);
        bool is_enumeration(const type_table_t *table, type_t type);
        uint32_t enumeration_symbol(const type_table_t *table, type_t enumeration);   // its definition's symbol
        type_t enumeration_underlying(const type_table_t *table, type_t enumeration); // its cases' integer type, `int` unless it names one; TYPE_NONE for an enum with payloads
        bool has_payloads(const type_table_t *table, type_t enumeration);             // a record below the checker (005/03 R9)
        // A host's handle (20 "Handles") by its symbol and its name.
        [[nodiscard]] bool intern_handle(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *handle);
        bool is_handle(const type_table_t *table, type_t type);
        uint32_t handle_symbol(const type_table_t *table, type_t handle);
        // `?T` of `value`, interned: one type however it is spelled (005/04 R1).
        [[nodiscard]] bool intern_optional(type_table_t *table, type_t value, type_t *optional);
        bool is_optional(const type_table_t *table, type_t type);
        // Whether a `?.` step's result of `type` is the step's own optional, "not nested further" (08): an optional. A
        // distinct type over one is a type of its own (16), wrapped as any other is: `?d`. The checker's and the IR
        // builder's one answer (AQ638: the builder asked it of the lowered type, where a distinct type is its base).
        bool is_step_optional(const type_table_t *table, type_t type);
        type_t optional_value(const type_table_t *table, type_t optional); // its value's type, itself an optional for `??T`
        // A result (005/04 R1): its success, one type or a `results` type of several values, and its error, interned by
        // both, so two spellings are one type; its cases, `ok` and `failed`, are its kind's, with no symbol.
        [[nodiscard]] bool intern_result(type_table_t *table, type_t success, type_t error, type_t *result);
        bool is_result(const type_table_t *table, type_t type);
        constexpr uint64_t RESULT_OK = 0;     // a result's cases' tags, as an enum's positions (005/04 R5): `ok`
        constexpr uint64_t RESULT_FAILED = 1; // and `failed`
        // A vector of `count` (2 to 4) components of `component` (`float` or `int`), one of the six at TYPE_VEC2 on
        // (005/08 R2).
        type_t vector_of(type_t component, uint32_t count);
        bool is_vector(const type_table_t *table, type_t type);
        type_t vector_component(const type_table_t *table, type_t vector); // `float` or `int`
        // A selector's component letters (15): each letter's index, 0 to 3, in `indices`, and its count, both sets'
        // letters alike; 0 when a letter is of neither set, more than four are written, or the sets are mixed (`mixed`
        // then true). The checker reports which; the IR builder reads a resolved selector by it.
        uint32_t vector_letters(core::string_view_t name, uint32_t indices[4], bool *mixed);
        // A resolved component's index (a field's step, 005/08 R2): a vector's or a `quat`'s one letter, or a
        // matrix's column `c0` to `c3`; false for any other name.
        bool component_index(core::string_view_t name, uint32_t *index);
        uint32_t vector_count(const type_table_t *table, type_t vector);   // 2 to 4
        bool is_quaternion(const type_table_t *table, type_t type);
        bool is_matrix(const type_table_t *table, type_t type);
        uint32_t matrix_count(const type_table_t *table, type_t matrix); // its columns, 3 or 4, each that many components
        type_t matrix_column(const type_table_t *table, type_t matrix);  // `vec3` or `vec4`
        // Whether `type` is one of 15's (a vector, `quat`, a matrix), and its scalar components: their type in
        // `component`, and their count (a matrix's every column's, in order), which a component-wise operation takes.
        bool is_math_type(const type_table_t *table, type_t type);
        uint32_t math_components(const type_table_t *table, type_t type, type_t *component);
        // A value of 15's types' members, as the model holds it: a vector's components, a `quat`'s four, a matrix's
        // columns (each a `vec` value).
        uint32_t math_members(const type_table_t *table, type_t type);
        // `[]T` of `element`, interned: one type however it is spelled (005/06 R1).
        [[nodiscard]] bool intern_array(type_table_t *table, type_t element, type_t *array);
        // An array literal's type while its length waits (AQ691): an array of `element` to every question here, and a
        // type of its own, which `mentions_untyped`.
        [[nodiscard]] bool intern_literal(type_table_t *table, type_t element, type_t *literal);
        // `?value`, when the checker interned it (an array method's result, 005/06-2c); false otherwise.
        bool find_optional(const type_table_t *table, type_t value, type_t *optional);
        // `[]element`, when the checker interned it (a fixed array's slice's, 09); false otherwise.
        bool find_array(const type_table_t *table, type_t element, type_t *array);
        bool is_array(const type_table_t *table, type_t type);
        type_t array_element(const type_table_t *table, type_t array);
        // `[N]T` of `element` and `length`, interned: one type however it is spelled, a length of 0 to 2^31 - 1
        // (005/06 R2).
        [[nodiscard]] bool intern_fixed(type_table_t *table, type_t element, uint32_t length, type_t *fixed);
        bool is_fixed(const type_table_t *table, type_t type);
        type_t fixed_element(const type_table_t *table, type_t fixed);
        uint32_t fixed_length(const type_table_t *table, type_t fixed);
        // `[K: V]` of `key` and `value`, interned: one type however it is spelled (005/07 R1).
        [[nodiscard]] bool intern_map(type_table_t *table, type_t key, type_t value, type_t *map);
        // `[key: value]`, when the checker interned it; false otherwise.
        bool find_map(const type_table_t *table, type_t key, type_t value, type_t *map);
        bool is_map(const type_table_t *table, type_t type);
        type_t map_key(const type_table_t *table, type_t map);
        type_t map_value(const type_table_t *table, type_t map);
        // `span[T]` of `element`, interned: one type however it is spelled, a `&` or `&mutable` parameter's alone
        // (005/07 R11).
        [[nodiscard]] bool intern_span(type_table_t *table, type_t element, type_t *span);
        bool is_span(const type_table_t *table, type_t type);
        // A function type's (12, plans/006-abstraction 01): a signature, which a function value is of.
        bool is_signature(const type_table_t *table, type_t type);
        type_t span_element(const type_table_t *table, type_t span);
        type_t result_success(const type_table_t *table, type_t result);
        type_t result_error(const type_table_t *table, type_t result);
        // The type a value is below the checker (005/02 R6, 005/03 R1): its representation, and an enum's
        // representation its underlying integer, or the enum itself when it has payloads, a record (R9). The IR's
        // builder and the API ask it of every type they lower; no checker rule does, since an enum has no integer's
        // operations.
        type_t lowered(const type_table_t *table, type_t type);
        // The type a number's or a `bool`'s rules ask about: a type's representation, and TYPE_NONE for an enum, which
        // has none of their operations (005/03 R1), so the predicates below say no to it as to a struct.
        type_t operand_representation(const type_table_t *table, type_t type);

        type_kind_t kind_of(const type_table_t *table, type_t type);
        uint32_t parameter_count(const type_table_t *table, type_t signature);
        type_t parameter_type(const type_table_t *table, type_t signature, uint32_t index);
        parameter_mode_t parameter_mode(const type_table_t *table, type_t signature, uint32_t index);
        type_t result_type(const type_table_t *table, type_t signature);
        uint32_t result_count(const type_table_t *table, type_t results);
        type_t result_at(const type_table_t *table, type_t results, uint32_t index);

        // What 03's rules ask of a type. Only the built-ins have these. Each takes the table and, but `is_untyped`,
        // asserts it is never given a distinct type (005/02 R4) or an enum (005/03 R1): a site that treats a distinct
        // value as its base asks `representation` first, an enum's integer is asked for by `enumeration_underlying`
        // alone, and a site that forgets fails on debug and in the fuzzers, never giving a wrong type. Any other type
        // that is no built-in has none of them.
        bool is_integer(const type_table_t *table, type_t type);    // int8 to uint64
        bool is_signed(const type_table_t *table, type_t type);     // the signed integers
        bool is_float(const type_table_t *table, type_t type);      // float32 and float64
        bool is_numeric(const type_table_t *table, type_t type);    // integer or float
        bool is_scalar(const type_table_t *table, type_t type);     // numeric or bool
        bool is_string(const type_table_t *table, type_t type);     // `string`, or a distinct type over it
        bool is_untyped(const type_table_t *table, type_t type);    // an untyped integer or float constant
        // Whether a type is an untyped constant's, or a literal's that waits for its own: a part of it untyped (AQ685),
        // or an array's length not known yet (AQ691).
        // No node, symbol or constant of a program that compiled has one but a constant's own node.
        bool mentions_untyped(const type_table_t *table, type_t type);
        uint32_t bit_width(const type_table_t *table, type_t type); // a scalar's bits; bool's 8

        // A type as diagnostics and the dump write it: `int`, `float`, `untyped integer`,
        // `function(int, &mutable float) (int, int)`. One longer than TYPE_NAME_BYTES is cut (AQ562): it is written by
        // its own form, `[K: V]`, `T or E`, each part that no longer fits as `...`, a list of parameters, results or
        // an instance's arguments ending at its first such part, so what is written passes the bound by that form's
        // own marks alone. A part's text is never cut inside.
        [[nodiscard]] bool append_type_name(core::string_builder_t *out, const type_table_t *table, type_t type);
        // The same where an operand of `?`, `[]`, `[N]` or `or` goes (grammar.md `type_operand`): a result in its
        // parentheses, since `?int or fault` is another type than `?(int or fault)`.
        [[nodiscard]] bool append_operand_name(core::string_builder_t *out, const type_table_t *table, type_t type);

        // Whether append_type_name writes `type` whole, in `*fits`: a fix that writes a type is given only then. False
        // when the allocator refuses.
        [[nodiscard]] bool type_name_fits(const type_table_t *table, type_t type, bool *fits);
        constexpr uint32_t TYPE_NAME_BYTES = 1024;

        // ---- symbols ------------------------------------------------------------------------------------------------

        // A symbol: an index into the model's symbols, 0 for none. Ids follow the universe's order, then collection
        // order: modules as the program gives them, their files in path order, items in source order (Q9).
        struct symbol_t
        {
            uint32_t _value;
        };

        enum class symbol_kind_t : uint32_t
        {
            none = 0,
            constant,               // a module-level constant: `NAME :: value`, or E0211's `NAME :: T = value`
            function,               // a module-level function
            parameter,              // a function's parameter
            module_declaration,     // a `:=` at the module level (E0213), declared so its uses are quiet (02)
            unreadable_definition,  // a definition the parser could not read, `NAME :: ...`, declared so its uses are quiet
            unsupported_definition, // an enum with a payload (005/03 R14), an interface or a generic struct: M4's, its uses quiet
            structure,              // a struct (06): `type` its type, `field_count` its fields, the symbols after it
            field,                  // a struct's field: `type` its type, `value` its default, `target` its struct
            method,                 // a type's method (06): `type` its signature, the receiver first; `target` its type's symbol
            // A property of a host's handle (20): `type` its value's, `target` the handle's symbol. Its getter and,
            // when `field_count` is 2, its setter are the methods from `first_field`, right after it, which no name
            // reaches.
            property,
            alias,                  // another name of a type (16): `type` its target's, the same handle (005/02 R5)
            distinct_type,          // a distinct type (16): `type` its own, over its base (005/02 R4)
            enumeration,            // an enum (07): `type` its type, `field_count` its cases, the symbols after it (005/03 R1)
            enum_case,              // an enum's case: `type` its enum's, `value` its integer, of the underlying type; `target` its enum
            built_in_type,          // the universe's scalar types
            built_in_function,      // the universe's functions, `built_in` says which
            unsupported_built_in,   // a universe name beyond M3's subset, `feature` says which; its use ends unsupported
            span_type,              // the universe's `span`, a type of one type argument, a parameter's alone (11, 005/07 R11)
            optional_type,          // the universe's `optional`: `optional[T]` is `?T`, written out (08, 14, 03 R13)
            module_name,            // a qualified import's name in its file (17): `target_module` is what it reaches
            imported_name,          // a selectively imported name in its file: `target` is what it names
            local,                  // a `:=` local of a function body (02)
            local_constant,         // a constant defined in a function body, visible from its definition on
            loop_variable,          // a `for` loop's variable, read-only (04)
            binding,                // a pattern's binding: a read-only copy of its payload field, taken when its arm begins; `target` its field (005/03 R5)
            label,                  // a loop's label (04), in a namespace of its own: `node` is its loop
            constraint,             // a built-in constraint (14, plans/006-abstraction 03 R6): `constraints` its bits
            // A generic struct or enum (14, 03 R8), as its node's kind says: no type itself, its type parameters
            // `field_count` symbols from `first_field`, right after it; its instances are structs and enums the checker
            // makes, its own one, at its own parameters, right after them.
            generic_type,
            type_parameter,         // a generic's type parameter (03 R2): `type` its parameter type, `constraints` the built-in
                                    // ones' bits, `first_field` and `field_count` its interface constraints in the
                                    // model's run
            // An inline function's capture (12, plans/006-abstraction 01 R6, R9): a read-only copy of the variable
            // `target` of the body around it, taken when the inline function is made; `node` is its first use, and
            // every write to it is E1201.
            capture,
            // An interface (13, plans/006-abstraction 02 R9): `type` its type, `field_count` its members, the symbols
            // after it.
            interface_type,
            // An interface's member (13): `type` its signature without a receiver, `SYMBOL_MUTABLE` where it is
            // `mutable`; `target` its interface.
            member,
            // A fixed array's length that holds a call (18, plans/006-abstraction 04-2): a value node of the
            // constants' walk, one a (file, node), made where a type first reads it. `node` and `name_node` are its
            // expression, `type` its integer type, `value` its run's or fold's, `target` the definition it is written
            // in; it has no name.
            length,
            // An argument of an annotation's use (19, plans/007-boundary 05-2), a value node as a length is, made once
            // everything it may name is checked: `type` its parameter's, or none where nothing is asked of it.
            annotation_argument,
        };

        // A constant with no name, whose node is its expression.
        inline bool is_nameless(symbol_kind_t kind)
        {
            return kind == symbol_kind_t::length || kind == symbol_kind_t::annotation_argument;
        }

        // The universe's functions (02 "The universe scope"), those M3 supports.
        enum class built_in_t : uint32_t
        {
            none = 0,
            min,
            max,
            clamp,
            abs,
            wrapping_add,
            wrapping_sub,
            wrapping_mul,
            wrapping_neg,
            checked_add, // the checked forms, giving `?T` (03, 08; 005/04 R7)
            checked_sub,
            checked_mul,
            checked_neg,
            saturating_add,
            saturating_sub,
            saturating_mul,
            saturating_neg,
            rotate_left,
            rotate_right,
            checked_convert, // the deliberate conversions, which take a type argument
            saturating_convert,
            wrapping_convert,
            bit_cast,
            assertion, // `assert` (04)
            must,      // `must` (08), an optional's value or a trap
            // 21's `math` module, reached through an `import math` alone (semantic/math.inc, plans/005-data 09 Q1).
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) math_##name,
#define PYCO_SCRIPT_MATH_CONSTANT(name, float32_bits, float64_bits)
#include "math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
            // 22's `strings` module, reached through an `import strings` alone (semantic/strings.inc, 10 R3).
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) strings_##name,
#include "strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
        };

        // A built-in function's name as written, without its module's: `abs`, `sqrt`, `join` (006/01 R22).
        core::string_view_t built_in_name(built_in_t built_in);

        // Whether a built-in is one of `math`'s functions, which are in math.inc's order after `must`.
        constexpr bool is_math_function(built_in_t built_in)
        {
            return built_in > built_in_t::must && built_in < built_in_t::strings_parse_int;
        }

        // Whether a built-in is one of `strings`' functions, which are in strings.inc's order after `math`'s.
        constexpr bool is_strings_function(built_in_t built_in)
        {
            return built_in >= built_in_t::strings_parse_int;
        }

        // A struct's limits (005/01 R12): its fields (E9914), and its size, below 2^31 bytes as 06 lays it out (E9915);
        // and its nesting, bytecode::RECORD_DEPTH_MAXIMUM deep (R21, E9918).
        constexpr uint32_t STRUCT_FIELDS_MAXIMUM = 65535;
        constexpr uint64_t STRUCT_BYTES_MAXIMUM = (1ull << 31) - 1;
        // An enum's cases (005/03 R13, E9919).
        constexpr uint32_t ENUM_CASES_MAXIMUM = 65535;

        constexpr uint32_t SYMBOL_EXPORTED = 1u << 0;  // written after `export` (17)
        constexpr uint32_t SYMBOL_ERRONEOUS = 1u << 1; // in error: its type is the error type, and its uses are quiet
        constexpr uint32_t SYMBOL_TYPE = 1u << 2;      // it names a type, supported or not, so `name :: it` is an alias
        constexpr uint32_t SYMBOL_MUTABLE = 1u << 3;   // a `mutable function` method, which may change `this` (06)
        constexpr uint32_t SYMBOL_RECEIVER = 1u << 4;  // a method's `this`: the parameter right after its method's symbol
        constexpr uint32_t SYMBOL_ELEMENT = 1u << 5;   // a `&mutable` loop's element, whose writes change its collection (09)
        // An inline function (12, 006/01): a function symbol whose `node` is its inline_function node, its `target` the
        // function it is written in, its captures `field_count` of the model's `captures` from `first_field`, in the
        // order of their first use (R6).
        constexpr uint32_t SYMBOL_INLINE = 1u << 6;
        // A generic function (14, plans/006-abstraction 03): its type parameters `field_count` symbols from
        // `first_field`. Checked once; no function is built of it, only of its instances.
        constexpr uint32_t SYMBOL_GENERIC = 1u << 7;
        // A generic function's instance (03 R3): `target` its generic, `first_field` its table's index past the files
        // (the accessors' `file`), its signature the generic's with its arguments bound. Built as a function is.
        constexpr uint32_t SYMBOL_INSTANCE = 1u << 8;
        // A symbol made while an instance is checked, its parameter or local: no warning comes of it (03 R3), since
        // its generic's own gave them once.
        constexpr uint32_t SYMBOL_IN_INSTANCE = 1u << 9;
        // A binding of a `match` in a constant expression (plans/006-abstraction 04 R23): a typed constant of its arm,
        // no local, its `value` the part of the match's value it names where that is constant and its arm the one
        // taken, else none.
        constexpr uint32_t SYMBOL_CONSTANT_BINDING = 1u << 10;
        // A field in error by its default alone, beside SYMBOL_ERRONEOUS: its type is sound, so what reads no default
        // of it, `none` of its struct or a run that gives it a value, is no error's.
        constexpr uint32_t SYMBOL_DEFAULT_ERRONEOUS = 1u << 11;
        // A capture whose variable is declared outside the constant's expression the capture is made in (18): no
        // constant there, as the variable is not, so each use of it is E0209 (AQ601).
        constexpr uint32_t SYMBOL_OUTSIDE_CONSTANT = 1u << 12;
        // A host's type or constant the program uses: a name of its source reaches it, or what one reaches is made of
        // it (20, plans/007-boundary 01 Q6). A program records these alone (D18).
        constexpr uint32_t SYMBOL_HOST_USED = 1u << 13;
        // An entry point the host expects: used, whoever else uses it (20 "Entry points", W0203).
        constexpr uint32_t SYMBOL_ENTRY = 1u << 14;
        // A field whose declaration gives its default, and not its type's written out (06): what a host's own value
        // begins with (20, plans/007-boundary 03-3).
        constexpr uint32_t SYMBOL_OWN_DEFAULT = 1u << 15;
        // A function of the host's that is an event (20, "Events and emit"): called after `emit`, and no value.
        constexpr uint32_t SYMBOL_EVENT = 1u << 16;
        // R12's two limits: how deep one instance may ask for another (E9923), and the source bytes a program's
        // instances are charged together, past a floor, for each byte of its source (E9924).
        constexpr uint32_t INSTANCE_DEPTH_MAXIMUM = 64;
        constexpr uint64_t INSTANCE_BYTES_FLOOR = 1048576;
        constexpr uint64_t INSTANCE_BYTES_PER_SOURCE_BYTE = 256;

        // A value: an index into the model's constants, 0 for none.
        struct value_t
        {
            uint32_t _value;
        };

        // Where a file declares a symbol.
        struct place_t
        {
            uint32_t file;      // the program's
            uint32_t node;      // the declaring node: a definition, a parameter, a module-level declaration
            uint32_t name_node; // its name's node, where diagnostics point
        };

        // The place of a symbol no file declares: the universe's, a built-in module's, a host's (20).
        constexpr place_t NO_PLACE = {.file = UINT32_MAX, .node = 0, .name_node = 0};

        struct symbol_row_t
        {
            symbol_kind_t kind;
            core::name_t name;
            uint32_t module; // the program's module, of a declared symbol; 0 for the universe's
            place_t _place;  // read through `has_place` and `place_of` alone
            type_t type;
            value_t value;          // a constant's; a field's default; a struct's default value, `T{}`
            built_in_t built_in;    // a built-in function's
            feature_t feature;      // what an unsupported symbol is, or the module an unsupported import names
            uint32_t flags;         // SYMBOL_*
            parameter_mode_t mode;  // a parameter's, as its function's signature has it
            uint32_t uses;          // how many names read it, so far: as a value, a callee, or a `&mutable` argument
            uint32_t writes;        // how many targets of `=`, `op=`, `++` and `--` name it, which are not uses (05)
            symbol_t target;        // an imported name's: the definition it names, 0 when its import is in error; a field's: its struct, or its case for a payload's; a case's: its enum
            uint32_t target_module; // a module name's: the program's module it reaches
            uint32_t field_count;   // a struct's: its fields, whose symbols follow its own in declaration order; an enum's: its cases, likewise; a case's: its payload's fields
            uint32_t first_field;   // a case's: its payload's first field, every case's fields after all the cases, in order (005/03 R1); an enum's: its first case's; a host's function's: its place among the host's (007-boundary 02)
            uint32_t constraints;   // a constraint's bits, or a type parameter's built-in constraints' (CONSTRAINT_*, 03 R6)
            uint32_t declared;      // a struct's whose layout is given to it (plans/007-boundary 01 H5): 1 plus its first word in the model's `layout_words`, 0 for one laid out by its fields' types
        };

        // Whether a file declares a symbol. The universe's, `math`'s and `strings`', and a host's have no place.
        constexpr bool has_place(const symbol_row_t &row)
        {
            return row._place.file != NO_PLACE.file;
        }

        // Where a symbol is declared, of one a file declares: what reads a place asks first, or knows its symbol to be
        // a script's.
        inline const place_t &place_of(const symbol_row_t &row)
        {
            PYCO_SCRIPT_ASSERT(has_place(row), "a symbol no file declares");
            return row._place;
        }

        // The built-in constraints (14, plans/006-abstraction 03 R6, R7, R15), each a bit, each with the ones it
        // includes: `ordered` is comparable too, `numeric` ordered, `integer` numeric, `hashable` comparable.
        constexpr uint32_t CONSTRAINT_COMPARABLE = 1u << 0;
        constexpr uint32_t CONSTRAINT_ORDERED = 1u << 1;
        constexpr uint32_t CONSTRAINT_NUMERIC = 1u << 2;
        constexpr uint32_t CONSTRAINT_INTEGER = 1u << 3;
        constexpr uint32_t CONSTRAINT_HASHABLE = 1u << 4;
        constexpr uint32_t CONSTRAINT_DEFAULTED = 1u << 5;
        constexpr uint32_t CONSTRAINT_PRINTABLE = 1u << 6;
        constexpr uint32_t CONSTRAINT_COUNT = 7;
        static_assert(CONSTRAINT_PRINTABLE == 1u << (CONSTRAINT_COUNT - 1), "the count is the last constraint's bit and one");
        // What a constraint written by its bit gives, the ones it includes with it.
        constexpr uint32_t constraint_closure(uint32_t bit)
        {
            return bit == CONSTRAINT_ORDERED    ? (CONSTRAINT_ORDERED | CONSTRAINT_COMPARABLE)
                   : bit == CONSTRAINT_NUMERIC  ? (CONSTRAINT_NUMERIC | CONSTRAINT_ORDERED | CONSTRAINT_COMPARABLE)
                   : bit == CONSTRAINT_INTEGER  ? (CONSTRAINT_INTEGER | CONSTRAINT_NUMERIC | CONSTRAINT_ORDERED | CONSTRAINT_COMPARABLE)
                   : bit == CONSTRAINT_HASHABLE ? (CONSTRAINT_HASHABLE | CONSTRAINT_COMPARABLE)
                                                : bit;
        }

        // ---- constants ----------------------------------------------------------------------------------------------

        // A folded value (03 "Constant expressions"). A typed value is a scalar type's bits; an untyped integer is
        // exact (V11); an untyped float is held in each float type, since it is computed in each type it is used at
        // (02, 04 C4). A struct's value is held by field (005/01 R2): `bits` is the first of its fields' values in the
        // model's `members`, one for each field in declaration order, a struct field's a struct value of its own.
        struct constant_t
        {
            type_t type;                   // a scalar type, TYPE_UNTYPED_INTEGER or TYPE_UNTYPED_FLOAT
            uint64_t bits;                 // a typed value: an integer's two's complement sign-extended, a float's bits, a bool's 0 or 1; a struct's first member
            core::exact_integer_t integer; // an untyped integer
            float32_t as_float32;          // an untyped float, in each float type
            float64_t as_float64;
        };

        // What a postfix's suffix means, once the checker has resolved it (V2): the IR builder reads this, never the
        // name the suffix follows.
        enum class resolution_t : uint32_t
        {
            none = 0,
            conversion,    // the arguments of `T(x)`
            vector_make,   // the arguments of a vector's constructor (15, 005/08 R3): its components, a splat, or a vector converted
            vector_component, // the selector of a vector's component, `v.x` or `v.r`, a path as a field's (005/08 R2, R5)
            vector_swizzle,   // the selector of a swizzle, `v.zyx`, a value read, or an assignment's target (R5)
            built_in_call, // the arguments of a call of a built-in function
            type_argument, // the bracket of a deliberate conversion, `saturating_convert[uint8]`
            limit,         // the selector of `T.MAXIMUM` and the other limits
            export_name,   // the selector of `shapes.area`, a module's export reached through its name (17)
            call,          // the arguments of a call of a script function, whose symbol its callee's name records (05)
            call_through,  // the arguments of a call through a function value, the parameter its name records (12)
            method_call,   // the arguments of a method's call, whose symbol the selector before them records (06)
            case_value,    // the arguments of a case's payload, `shape.circle(2.0)`, whose case the selector before them records (07)
            string_length, // the arguments of a string's `length()` (10, 005/05)
            string_byte,   // the arguments of a string's `byte(i)`
            string_find,        // the arguments of a string's `find(text)`, a `?int` (10, 005/05-2)
            string_contains,    // `contains(text)`, `starts_with(text)` and `ends_with(text)`, each a `bool`
            string_starts_with,
            string_ends_with,
            string_trim, // `trim()`, a string
            string_split, // `split(separator)`, a `[]string` (10, 005/05 R8, 005/06-1)
            array_length, // the arguments of an array's `length()`, an `int` (09, 005/06)
            array_push,   // `push(value)`, its receiver a `&mutable` argument (R14), no value
            array_pop,    // `pop()`, its receiver likewise, the element taken
            // 09's other methods (005/06-2c): `last()` a `?T`; `insert(index, value)`, `clear()`, `reserve(count)`,
            // `sort()` and `swap(i, j)` writing their receiver, no value; `remove(index)` writing it, the element;
            // `contains(value)` a `bool`, `index_of(value)` a `?int`, `reversed()` the receiver's type. Over a whole
            // array, fixed array or span (plans/008-speed 06 V7): `sum()` an element, `min()` and `max()` a `?T`;
            // `fill(value)` writing its receiver, no value.
            array_last,
            array_insert,
            array_remove,
            array_clear,
            array_reserve,
            array_contains,
            array_index_of,
            array_sort,
            array_sort_by, // its key's calls, then the elements sorted by the keys (plans/006-abstraction 01 R13)
            array_reversed,
            array_sum,
            array_least,
            array_greatest,
            array_fill,
            array_swap,
            // A by-value `for` over a fixed array whose body writes nothing in place from its subject's variable, on
            // the `for`: the loop walks the array where it is, with no copy (005/06 R6, AQ188).
            fixed_walk_in_place,
            // An index of a reference loop's or a reference binding's path, on its bracket: the block writes another
            // part of this array's element, so the held path binds the element for writing too, and its storage is the
            // array's own before anything is held in it (11 "Exclusivity", plans/006-abstraction 05, AQ630).
            held_beside_write,
            // A map's methods (09, 005/07 R5), on the arguments: `length()` an `int`, `contains(key)` a `bool`,
            // `remove(key)` writing its receiver, a `?V`; `clear()` writing it, no value; `keys()` a `[]K` and
            // `values()` a `[]V`, in insertion order.
            map_length,
            map_contains,
            map_remove,
            map_clear,
            map_keys,
            map_values,
        };

        // A string's own methods (10), by their calls' resolutions, from the first to the last above. A new one goes
        // between them, and each table of them asserts their number (AQ615).
        constexpr uint32_t STRING_METHOD_COUNT = static_cast<uint32_t>(resolution_t::string_split) - static_cast<uint32_t>(resolution_t::string_length) + 1;
        constexpr bool is_string_method(resolution_t resolution)
        {
            return resolution >= resolution_t::string_length && resolution <= resolution_t::string_split;
        }

        // An array's, a fixed array's and a span's own methods, and a map's (09).
        constexpr bool is_array_method(resolution_t resolution)
        {
            return resolution >= resolution_t::array_length && resolution <= resolution_t::array_swap;
        }

        constexpr bool is_map_method(resolution_t resolution)
        {
            return resolution >= resolution_t::map_length && resolution <= resolution_t::map_values;
        }

        // Whether an array's or a map's method writes its receiver, then a `&mutable` argument (09).
        constexpr bool writes_receiver(resolution_t resolution)
        {
            switch (resolution)
            {
            case resolution_t::array_push:
            case resolution_t::array_pop:
            case resolution_t::array_insert:
            case resolution_t::array_remove:
            case resolution_t::array_clear:
            case resolution_t::array_reserve:
            case resolution_t::array_sort:
            case resolution_t::array_sort_by:
            case resolution_t::array_fill:
            case resolution_t::array_swap:
            case resolution_t::map_remove:
            case resolution_t::map_clear:
                return true;
            default:
                return false;
            }
        }

        // A converted node's value before its conversion (plans/006-abstraction 02 R19): its type, and its constant
        // value, 0 when it has none.
        struct converted_t
        {
            type_t type;
            value_t value;
            type_t interface; // the interface it converts to, whose pair with `type` names the conversion's table
        };

        // What the checker learns of one file, indexed by node (02 R2). A node it never reached keeps zeros.
        // A file's checked nodes, or an instance's (plans/006-abstraction 03 R3, X6): the same entries for the nodes of
        // its generic's definition alone, `first_node` the first of them, its file's tree the one they are in. A node
        // outside an instance's is its file's.
        struct file_model_t
        {
            uint32_t first_node; // 0 for a file's own
            uint32_t file;       // the file whose tree the nodes are in
            core::array_t<symbol_t> symbols; // what a name or a declaration resolves to
            core::array_t<type_t> types;     // an expression's type where it is used, after any adaptation (R7)
            core::array_t<value_t> values;   // a constant expression's value, in that type
            core::array_t<resolution_t> resolutions;
            // A chain's leading untyped constants, two or more, which fold to one untyped value that the chain's first
            // typed operand then gives its type (03): that value in that type, by the chain's node. No node holds the
            // folded operands, so the IR builder reads them here (plans/003 06, found while building).
            core::hash_map_t<uint32_t, value_t> prefixes;
            // A node whose `T` is wrapped into the `?T` its type records, where a `?T` is expected (08, 005/04 R2): the
            // value's own type, `T`, by the node. A constant one records the wrapped constant as its value too.
            core::hash_map_t<uint32_t, type_t> wraps;
            // A node whose value converts to an interface where one is expected (13, plans/006-abstraction 02 R19):
            // the value's own type and, when it is constant, its value, by the node; the node's own value is the
            // interface value's, which no constant is (E1803). The interface is the node's type, or the optional's or
            // the result's value when the node is wrapped too, the conversion first.
            core::hash_map_t<uint32_t, converted_t> conversions;
            // A node whose number is converted to the type it records (03, AQ685): its own type, by the node. An arm
            // that is an operation on constants, under a conversion of another kind:
            // `int(if c then (1 << n) * 2.5 else 3)`.
            core::hash_map_t<uint32_t, type_t> casts;
            // An instance's table's (plans/006-abstraction 03 AQ453): the call or type that asked for the instance,
            // where a limit its function passes is reported, and its name as a diagnostic writes it, `largest[int]`,
            // `name_length` bytes at `name_first` in the model's `instance_names`. Empty in a file's.
            source::range_t asked;
            uint32_t name_first;
            uint32_t name_length;
        };

        // How a compilation ended. **Unsupported is not a catalogue code** (02 R1): the compiler stopped short of a
        // construct M3 does not have, so what it reported is held to the tags as far as it went (03 R2, 04 R5).
        enum class status_t : uint32_t
        {
            compiled = 0,
            failed,      // errors
            unsupported, // `feature` names the earliest construct beyond M3's subset, at `feature_range`
            faulted,     // no error reported, yet the model holds the error type: the checker broke V3, a bug (AQ271), so
                         // nothing is built from it
        };

        // ---- the program --------------------------------------------------------------------------------------------

        // Whose names a module holds.
        enum class module_kind_t : uint32_t
        {
            script = 0, // its files' definitions
            math,       // the language's own `math` (21), math.inc's
            strings,    // the language's own `strings` (22), strings.inc's
            host,       // what the host declares in it (20 "Host modules")
        };

        // A module: its path, as the resolver named it, and its files, which follow one another in the program's list;
        // none for one that is no script's, a row after every script's.
        struct module_t
        {
            core::string_view_t path; // dotted: "physics.queries"; the root's is its file's, "main"
            uint32_t first_file;
            uint32_t file_count;
            uint32_t siblings; // a file module's directory with files the program does not read: 1 + its index in sibling_directories; 0 for none
            module_kind_t kind;
            uint32_t declared; // a host's: its index in the host's modules
        };

        // What an import names, as the resolver found it (17, 20).
        enum class import_kind_t : uint32_t
        {
            none = 0, // nothing it can use: the resolver reported why (E1702, E1703, E1704, E1712)
            module,   // a module of the program, `module` says which
        };

        // One import of one file.
        struct import_t
        {
            uint32_t file; // the importing file, in the program's list
            uint32_t node; // its import node
            import_kind_t kind;
            uint32_t module; // its index in the program's list
        };

        // A directory that holds a module of one file, `gfx/` beside `gfx.mesh`, and its other `.pyco` files that the
        // program does not read, whose definitions E0202's note names (17, 05 R11). The resolver lists them and reads
        // none; the checker reads them only at the first E0202 in one of the directory's modules, once per compilation
        // (003-05-2's AL1).
        struct sibling_directory_t
        {
            core::string_view_t path; // "gfx"
            uint32_t first_file;      // in the program's sibling_files, in path order
            uint32_t file_count;
        };

        // Where a program's files come from: the host's storage, read through three calls, so Pyco Script never assumes
        // a file system (17 "Modules and files"). The example runner gives an example's files, and pycoc (M8) a
        // directory. Paths are from the program's root directory, joined by `/`.
        struct resolver_source_t
        {
            void *user_data;
            // Appends each `.pyco` file directly in `directory` ("gfx", or "" for the root directory) to `paths`, as a
            // path ("gfx/mesh.pyco"), in any order: the resolver sorts them (V13). A directory that does not exist
            // lists nothing. Each path must stay unchanged until the compilation's registry is destroyed, since the
            // registry keeps it. False only when `paths` can't grow.
            bool (*list)(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths);
            // A listed file's text, which must stay unchanged as long as its path; false when it can't be read.
            bool (*read)(void *user_data, core::string_view_t path, core::string_view_t *text);
            // What the host declares (20 "Host modules"), which the checker reads too, so it stays unchanged until
            // `check` returns; null for a host that declares nothing.
            const host::declarations_t *host;
        };

        // What the checker reads: the modules, the root first and the rest in path order, each with its files' trees in
        // path order, and every file's imports in the files' order and then source order. A program the resolver made
        // owns its trees, in `trees`; one built by hand points at the caller's, which stay unchanged while the program
        // and its model are read. A file's place in the program's list is not its registry file, which its tree names.
        struct program_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<module_t> modules;
            core::array_t<const syntax::tree_t *> files;
            bool annotated;                                         // whether a file has an annotation, and so the program what its host's are made of
            core::array_t<import_t> imports;
            core::array_t<syntax::tree_t> trees; // the resolver's, which `files` points into
            // The resolver's source, through which the checker reads sibling files for E0202's note. Its `user_data`
            // must stay valid until `check` returns, and nothing reads through it after that. A program built by hand
            // has none, and so no note.
            resolver_source_t source;
            core::array_t<sibling_directory_t> sibling_directories; // the resolver's, in the order their first modules come
            core::array_t<core::string_view_t> sibling_files;       // their files, each directory's in path order
            core::arena_t _paths;                                   // the modules' dotted paths and the directories', the resolver's
        };

        // Adds a module, which takes the files added after it until the next. False when the allocator refuses.
        [[nodiscard]] bool add_module(program_t *program, core::string_view_t path, uint32_t *module);
        [[nodiscard]] bool add_file(program_t *program, const syntax::tree_t *tree);
        void destroy(program_t *program);

        // ---- the resolver (resolver.cpp) ----------------------------------------------------------------------------

        // Resolves the program whose root module is the file `root` ("main.pyco") by 17's standard rules:
        // - `a.b` is the file `a/b.pyco`, or else every `.pyco` file directly in `a/b/`; both is E1703, neither E1702;
        // - a file that a directory module the program imports holds is not a module of its own as well (E1704);
        // - `math`, `strings` and the host's modules are not script modules, and a script module of such a path is
        // E1712.
        //   Each one imported, and each of the host's whose types one of those is made of, is a row of its own after
        //   the script modules, with no file;
        // - an import cycle is E1711, once per strongly connected component of the import graph.
        // Each file read is added to `registry` and parsed into the program's trees, with its diagnostics into
        // `diagnostics`. Every file's module in the registry is then its module's index in the program, so diagnostics'
        // rules about a module go by the program's modules. Last, beside each module that is one file of a directory,
        // the directory's other files are listed, not read, into the program's sibling directories. `resolve` keeps
        // `source` in the program for the checker, which reads them only for E0202's note, so `source.user_data` must
        // stay valid until `check` returns. False when an allocator refuses, or the root can't be read.
        // The resolution's options: the seed of every map it makes (V13, plans/003 10 R8), 0 by default.
        struct resolve_options_t
        {
            uint64_t map_seed;
        };

        [[nodiscard]] bool resolve(const resolver_source_t &source, core::string_view_t root, source::registry_t *registry, core::interner_t *interner, diagnostics::list_t *diagnostics, program_t *program, const resolve_options_t &options = {});

        // ---- the model ----------------------------------------------------------------------------------------------

        // A built-in function made a function value (plans/006-abstraction 01 R18, R22): its symbol, and the form the
        // expected function type chose, that type.
        struct built_in_value_t
        {
            symbol_t symbol;
            type_t form;
        };

        // A member's method in a conversion's table: a script's method's symbol, or for a built-in type's method (R16,
        // U1) none and the method's resolution, the made function behind the entry lowering it as its call does.
        struct conversion_method_t
        {
            symbol_t method;
            resolution_t built_in;
        };

        // A type whose values convert to an interface (13, plans/006-abstraction 02 R3): the pair once, and each
        // member's method in the interface's order, a run of the model's `conversion_methods` from `first_method`.
        struct conversion_t
        {
            type_t held;
            type_t interface;
            uint32_t first_method;
        };

        // A use of an annotation, held to its registration (19, plans/007-boundary 05-2).
        struct annotation_use_t
        {
            uint32_t annotation;  // its place among the host's
            uint32_t file;        // the program's
            uint32_t node;        // its own
            uint32_t declaration; // the node it stands on: a definition, a field, a case, a payload's field, a member or a parameter
            value_t value;        // its arguments, a constant of its struct
        };

        struct model_t
        {
            const allocator_t *allocator; // 0 = the heap
            type_table_t types;
            // The check's, which `symbols`' names are of, and which must stay as long as they are read: what comes
            // after the checker takes a name's text from it, never from the source, which may not be UTF-8 (AQ696).
            const core::interner_t *interner;
            core::array_t<symbol_row_t> symbols; // [0] is none; the universe's come first
            // Every right use of an annotation (19), by its file, its declaration and its place on it; and the struct
            // each of the host's annotations holds its arguments in, as a type here.
            core::array_t<annotation_use_t> annotations;
            core::array_t<type_t> annotation_types;
            uint32_t first_declared;             // the first symbol a program declares
            uint32_t first_host;                 // the first the host's modules do, before those (20): between, all are
            core::array_t<constant_t> constants; // [0] is none
            core::array_t<value_t> members;      // the struct values' fields, a run for each
            core::array_t<symbol_t> captures;    // each inline function's capture symbols, a run for each (006/01 R6)
            // Each built-in and form made a function value, once, in the order the checker first meets them (R22).
            core::array_t<built_in_value_t> built_in_values;
            // Each pair of a held type and an interface converted, once, in the order the checker first meets them, and
            // the methods that satisfy each member (02 R3, R8).
            core::array_t<conversion_t> conversions;
            core::array_t<conversion_method_t> conversion_methods;
            // The type parameters' interface constraints, a run for each (03 R2), as `first_field` and `field_count` of
            // its row name.
            core::array_t<type_t> constraint_interfaces;
            // Each instance's checked nodes (03 R3), named by `files.count` and on: an accessor's `file` past the files
            // is an instance's table. Filled at the check's end; `instance_table` reads them.
            core::array_t<file_model_t> instance_tables;
            // While a constant's run reads the model (006/04 R18), the checker's own tables, each boxed where it never
            // moves, read through `instance_table` in place: lent once a run, never copied (a copy of every table at
            // every run made n runs over n instances quadratic). Null otherwise.
            const core::array_t<file_model_t *> *instance_boxes;
            core::array_t<char> instance_names; // each instance's name, a run for each (AQ453)
            core::array_t<uint8_t> string_bytes; // the string constants' bytes, a run for each (005/05 R1)
            // The layouts structs are given (plans/007-boundary 01 H5), a run for each: its size, its alignment and its
            // fields' offsets, as bytecode's declared layouts hold them.
            core::array_t<uint32_t> layout_words;
            core::array_t<file_model_t> files;   // the program's files, in its order
            status_t status;
            // A constant's run broke on a fault of ours: the check is `faulted`, whatever else was reported or met
            // (AQ577: an error hid the fault; AQ648: a construct beyond the subset did).
            bool run_faulted;
            symbol_t entry;    // the first of the entry points expected (20 "Entry points") that is there and can run, or 0
            feature_t feature; // when unsupported
            uint32_t feature_file;
            source::range_t feature_range;
        };

        // ---- a constant's run (plans/006-abstraction 04 R4, R18) ---------------------------------------------------

        // A run's value as the run gives it back, in a form the checker and the run share: a tree of nodes, each node's
        // children a run of `nodes` after it is written, a string's bytes a run of `bytes`. The checker holds the tree
        // to the type it expects (kind, count, presence) as it makes the model's value from it, and a mismatch is a
        // fault of ours (R18 (1)).
        enum class run_kind_t : uint8_t
        {
            scalar,   // `bits`, the type's canonical bits
            string,   // `count` bytes from `first` in `bytes`
            record,   // a struct's fields, `count` nodes from `first`, in field order
            array,    // a dynamic or fixed array's elements, `count` nodes from `first`
            map,      // a map's entries in its order, each its key then its value, 2 * `count` nodes from `first` (R4)
            optional, // present when `count` is 1, its value the node at `first`
            variant,  // an enum's case, `bits` its tag (the case's index), its payload's fields `count` nodes from `first`;
                      // and a result's, RESULT_OK or RESULT_FAILED, its success values or its error
            interface, // an interface value, which no constant holds: its place alone, what it holds left out (E1803)
        };

        struct run_value_t
        {
            run_kind_t kind;
            uint64_t bits;
            uint32_t first;
            uint32_t count;
        };

        struct run_values_t
        {
            core::array_t<run_value_t> nodes; // [0] the value
            core::array_t<uint8_t> bytes;
        };

        // How a run ended (R4, R5): its value made; a trap, the run's E1802; a call of a host's function, its E1801
        // (20, plans/007-boundary 02 B8); a limit of the language's, E9903 (its
        // `limit` named); the compile's allocator refusing (the compile `refused`); a fault of ours (`faulted`); or the
        // constant in error quietly (`erroneous`): a builder's or codegen's limit the run reported beneath it, or the
        // checker's own end for a closure that holds an error (R1).
        enum class run_end_t : uint8_t
        {
            ran,
            trapped,
            called_host,
            limited,
            refused,
            faulted,
            erroneous,
        };

        // What a run is asked: the constant, its made function's signature (`function() T`, the checker's), what its
        // closure adds to the compile's compile-time program (R3 (b), R19), and the compile's memory so far in 18's
        // terms, every constant's held (U1: memory is what is alive at once), which the run's count starts from. What
        // it adds is what no earlier run of the compile sent, so each function is sent once and the checker's part of
        // a run does not grow with the program: the functions its closure reaches (the walk's body nodes from it, R14,
        // and the inline functions each holds), each checked; the structs, enums and interfaces their types name, each
        // typed whole, by its definition's symbol; the types the closure meets, ascending, so each one's operands come
        // before it; and the conversions and built-in values its new functions make, by their index in the model's
        // `conversions` and `built_in_values`.
        // A function sent before was sent with its closure, which is whole. The runner keeps what a run adds when the
        // run ends `ran`, `trapped` or `limited`; the checker then counts it sent.
        // A limit of the builder's or codegen's met beneath the run (E9908 to E9913, E9916, E9917) is the one the
        // program's own build would meet, reported into `diagnostics` at its own place as that build reports it, at
        // the walk's time; the compile then has its error, and that build never runs, so it is reported once (R3,
        // R18's one reporter).
        struct run_request_t
        {
            symbol_t constant;
            type_t signature;
            core::view_t<const symbol_t> functions;
            core::view_t<const symbol_t> records;
            core::view_t<const type_t> types;
            core::view_t<const uint32_t> conversions;
            core::view_t<const uint32_t> built_ins;
            uint64_t memory;
            diagnostics::list_t *diagnostics;
        };

        // 18's limits a run can pass (R7, R18): its steps, its calls' depth, the compile's memory, and its value's
        // nesting on the way back.
        enum class run_limit_t : uint8_t
        {
            steps,
            depth,
            memory,
            nesting,
        };

        // What a run tells besides its value: a trap's code and its place (R8), or the limit it passed; and the
        // compile's memory once its value is held, the run's own storage given back.
        // A label of a trap's stack (R8, said exactly): one a function's frame that has a source, from the innermost
        // out, the innermost at the operation that trapped and every other at the call it made toward the trap; the
        // expression's own frame has none. A frame with no source has none of its own: the call through the value
        // that reached it is its caller's label, which names it (`through`).
        struct run_label_t
        {
            source::range_t range;
            core::string_view_t function; // its frame's function, by its name in bytecode
            core::string_view_t through;  // the function with no source its call reached, or empty
            bool trapped;                 // at the operation that trapped, not at a call
        };

        // The labels a trap's report holds (R8): up to sixteen, each; past that, the eight innermost and the eight
        // outermost, in the same order, and the count left out.
        constexpr uint32_t RUN_LABELS_MOST = 16;

        struct run_report_t
        {
            uint32_t trap;         // a trap's `trap_t`, as the run's VM gives it
            run_limit_t limit;     // when it ended `limited`
            source::range_t at;    // a trap's place
            uint64_t memory;       // when it ran
            run_label_t labels[RUN_LABELS_MOST]; // a trap's, innermost first
            uint32_t label_count;
            uint32_t labels_left_out;    // between the eighth and the ninth
            core::string_view_t message; // a trap's own (`assert`'s, `must`'s), empty when it has none; the runner's
                                         // until its next run, as the labels' names are
            // The host's function it would have called: its module's path, or its type's, and its own name.
            core::string_view_t host_scope;
            core::string_view_t host_name;
        };

        // The run, which the check asks for each constant owed one (R18): a module above every compiler module
        // (`compile_time`) makes it, and it only reads the model. Null `run`: no run at all.
        struct runner_t
        {
            void *user_data;
            run_end_t (*run)(void *user_data, const model_t *model, const run_request_t &request, run_values_t *value, run_report_t *report);
        };

        // A test's door to a declared layout (plans/007-boundary 01), which otherwise a host's struct alone has: asked
        // for a script's struct as it is laid out, with its fields' layouts, `give` pushes the struct's size, its
        // alignment and each field's offset, or nothing for the one its fields' types give. What it gives keeps the
        // rule of a host's (rising, aligned, inside, none over another) and is asked for once; a struct it gave
        // nothing may be asked about again, and gets nothing again. False when an allocator refuses.
        struct layout_giver_t
        {
            void *user_data;
            bool (*give)(void *user_data, const model_t *model, symbol_t record, core::view_t<const bytecode::layout_t> fields, core::array_t<uint32_t> *words);
        };

        // What the host asks of a compilation.
        struct check_options_t
        {
            core::view_t<const host::expected_t> expected; // the entry points the host expects (20), no name twice
            uint64_t map_seed;                  // every map the check makes, the model's included (V13, plans/003 10 R8)
            // A test's plant (plans/006-abstraction 03 R3): the first instance's check reports once, as no instance of
            // a generic checked once may, so the compile must end `faulted` with nothing shown. Never set but by a
            // test.
            bool plant_instance_report;
            // A constant's run (plans/006-abstraction 04 R18): every driver of `check` passes one.
            runner_t runner;
            layout_giver_t layouts; // a test's; null `give`: every struct by its fields' types
            // The program leaves out what it declares, its annotations with it, which are checked all the same (05-3).
            bool unlisted;
        };

        // Checks `program`, whose trees' names are in `interner`, into `model`, reporting into `diagnostics`. It reads
        // through the program's source only for E0202's note, and never after it returns. False when an allocator
        // refuses, with the model incomplete.
        [[nodiscard]] bool check(const program_t *program, const source::registry_t *registry, core::interner_t *interner, diagnostics::list_t *diagnostics, model_t *model, const check_options_t &options = {});

        void destroy(model_t *model);

        // A file's side arrays, read for a node; zeros where the checker learned nothing.
        symbol_t symbol_of(const model_t *model, uint32_t file, uint32_t node);
        type_t type_of(const model_t *model, uint32_t file, uint32_t node);
        value_t value_of(const model_t *model, uint32_t file, uint32_t node);
        resolution_t resolution_of(const model_t *model, uint32_t file, uint32_t node);
        // The name a path starts at (11 "Exclusivity"): `node` when it is a name or `this`, or postfix `node`'s first
        // part when each suffix before `end` is a plain selector, `.x`, or an index; 0 for anything else, which is a
        // value: a call's, a conversion's, a `?.` step's, a slice's, and a path whose whole, root or middle stands in
        // parentheses (AQ632). The one answer to what may be passed where it stands: the checker holds a path by it,
        // and the IR's builder takes a reference by it.
        uint32_t path_name(const syntax::tree_t *tree, uint32_t node, uint32_t end);
        // A chain node's folded untyped prefix, in the chain's type; 0 when it has none.
        value_t prefix_of(const model_t *model, uint32_t file, uint32_t node);
        // The type a wrapped node's value has before its wrapping into the optional `type_of` gives; TYPE_NONE for a
        // node that is not wrapped.
        type_t wrapped_of(const model_t *model, uint32_t file, uint32_t node);
        // A converted node's value before its conversion to an interface (02 R19): its type, TYPE_NONE for a node that
        // is not converted, and its constant value or 0.
        converted_t converted_of(const model_t *model, uint32_t file, uint32_t node);
        // The type a node's number is computed in before it is converted to the node's own; TYPE_NONE when it is not.
        type_t cast_of(const model_t *model, uint32_t file, uint32_t node);
        // The expression a compile-time run of `constant` computes (18, plans/006-abstraction 04 R4): a length's own
        // node; a constant's, a field's default's and a case's value, its definition's last child.
        uint32_t run_expression(const syntax::tree_t *tree, const symbol_row_t &constant);
        // A built-in type's method's name as 09 and 10 write it, `push`, `length`, by its resolution
        // (plans/006-abstraction 02 R16); "" for a resolution no method has.
        core::string_view_t built_in_method_name(resolution_t resolution);
        const symbol_row_t &symbol(const model_t *model, symbol_t symbol);
        // An instance's table by its index (03 R3), its accessor's `file` less `files.count`: the checker's box while
        // a run reads it, the model's own after the check. An index whose instance holds no table reads an empty one.
        const file_model_t &instance_table(const model_t *model, uint32_t index);
        const constant_t &constant(const model_t *model, value_t value);
        // A string constant's bytes (005/05 R1): its bits are the run's first byte in the model's `string_bytes`, in
        // their high 32 bits, and its length, in their low 32.
        core::string_view_t string_constant(const model_t *model, value_t value);
        // Whether two strings of these lengths join below 2^31 bytes (E9920, 005/05 R17): summed in 64 bits before any
        // byte is built, so reaching the limit never allocates.
        bool joined_string_fits(uint64_t first, uint64_t second);
        // A struct value's field at `index`, a value of its own.
        value_t member(const model_t *model, value_t value, uint32_t index);
        // An array constant's length (005/06): its elements are its members 0 to the length.
        uint32_t array_length(const model_t *model, value_t value);
        // Whether a type is a struct's, and a symbol's field index in its struct.
        bool is_structure(const type_table_t *table, type_t type);
        uint32_t field_index(const model_t *model, symbol_t field);

        // ---- what a program declares (listing.cpp) ------------------------------------------------------------------

        // Every declaration of a compiled program's own modules, for its host to read (20 "Reflection", 19): a type is
        // the checker's by its handle's number, a function's `held` its symbol, an annotated constant's its value's,
        // and an annotation the host's by its place, its element its value's. False when the allocator refuses.
        [[nodiscard]] bool list_declarations(const model_t *model, const program_t *program, const source::registry_t *registry, const allocator_t *allocator, bytecode::listing_t *listing);

        // ---- the text form (text_forms.cpp) -------------------------------------------------------------------------

        enum class text_form_t : uint32_t
        {
            written = 0,
            too_long, // past the limit, with the builder as it was
            refused,  // the allocator refused, with the builder as it was
        };

        // A constant's text form (10 "The text form of a value"), appended: the checker's writer, which folds a
        // constant interpolation, one of the three 005/05 R25 compares with one another. `type` is the value's type
        // where it stands, which tells what its constant can't: a distinct type's name, a payload-less enum's. A string
        // written directly is its text, and inside another value, an optional's included, its quoted literal.
        // `specifier`, held to the type already (E1003), applies to an integer or a float written directly; 0 for none.
        // The text is written piece by piece, a field's name, a scalar or 64 KiB of a string, and after each the
        // builder is held to `limit` bytes, so it never passes the limit by more than one piece (R26). Names come from
        // `interner`, and a type of a module other than the root module is written with its module's path from
        // `program`.
        text_form_t append_text_form(core::string_builder_t *out, const model_t *model, const program_t *program, const core::interner_t *interner, type_t type, value_t value,
                                     const core::format_specifier_t *specifier, uint64_t limit);

        // A type as a text form writes it, the empty array's `[]gfx.point{}` among them (10, 005/06 R12): as
        // append_type_name writes it, but a struct, an enum, an interface or a distinct type of a module other than the
        // root module after that module's path, as the text form writes a value of one, those paths counted against the
        // bound too. Every writer of an empty array's type takes it: the checker's, the IR's text names, and the test
        // suites' outcomes.
        [[nodiscard]] bool append_written_type(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type);
        // The same where an operand of `?`, `[]`, `[N]` or `or` goes (grammar.md `type_operand`): a result in
        // parentheses, since `[]int or fault` is another type than `[](int or fault)`.
        [[nodiscard]] bool append_written_operand(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type);

        // A function's types as the reader of a signature's text asks of them (host.h `signed_types_t`), each by its
        // handle: what a host expects of a script's function is what it finds a program's by.
        struct signed_by_t
        {
            const model_t *model;
            const program_t *program;
        };
        host::signed_types_t signed_types(const signed_by_t *by);

        // An instance's name, `largest[int]`, `box[geometry.point]` (14), its arguments as a text form writes them:
        // `whole` for the name it keeps, which its charge paid for (E9924), else held to the bound as any type a
        // diagnostic writes.
        [[nodiscard]] bool append_instance_name(core::string_builder_t *out, const model_t *model, const program_t *program, core::string_view_t generic, core::view_t<const type_t> arguments, bool whole);
        // The bytes of that whole name, or UINT64_MAX when it is longer than `most`, which its walk never passes. False
        // when the allocator refuses.
        [[nodiscard]] bool instance_name_bytes(const model_t *model, const program_t *program, core::string_view_t generic, core::view_t<const type_t> arguments, uint64_t most, uint64_t *bytes);

        // ---- the dump (semantic_dump.cpp) ---------------------------------------------------------------------------

        // The model as text, for golden tests (K6): the declared symbols in id order, each with its kind, name, place,
        // type and value; each file's tree as syntax::dump writes it, each node's line followed by what the checker
        // learned of it; then the status. The format is stable: tests compare it byte for byte.
        [[nodiscard]] bool dump(const model_t *model, const program_t *program, const source::registry_t *registry, const core::interner_t *interner, core::string_builder_t *out);
        // A constant's value as the dump writes it: `21`, `-2.5`, `true`, `0.33333334 | 0.3333333333333333`, `"ana"`.
        [[nodiscard]] bool append_constant(core::string_builder_t *out, const model_t *model, value_t value);
    } // namespace semantic
} // namespace pyco_script
