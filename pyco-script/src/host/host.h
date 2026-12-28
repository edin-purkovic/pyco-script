#pragma once
// host/host.h - what a host declares to scripts (20, plans/007-boundary 01), as plain rows: its modules, and in each
// its constants, its enums, its handles and its value types, by their names with their module's path. registry.h fills
// them for the API and refuses what 20 refuses, the checker reads them, and `held_against` holds a program, compiled
// here or loaded, to the host it is given to. Below the checker and above bytecode, so a library that only runs
// programs holds it too (D18).

#include "../bytecode/bytecode.h"

namespace pyco_script
{
    namespace host
    {
        // ---- the declarations ---------------------------------------------------------------------------------------

        // The types a host and a script share (20 "The boundary's types").
        enum class type_kind_t : uint32_t
        {
            scalar = 0,  // `scalar`
            string,      // a word, whose block the run owns
            vector,      // 15's by its name: `vec2` to `ivec4`, `quat`, `mat3` and `mat4`
            optional,    // of `element`
            fixed,       // `length` of `element`
            array,       // of `element`, a word, whose block the run owns
            map,         // from `element` to `value`, likewise
            enumeration, // cases of the integer type `scalar`, a run of `count` from `first`
            handle,      // 64 bits a script copies and compares and never reads
            structure,   // fields, a run of `count` from `first`, `size` bytes at `alignment`
            span,        // of `element`: a parameter's alone, as the two below are a function's (02)
            result,      // `element or value`
            function,    // a function's type, a parameter's alone, whose function may call script (04): `count` parameters
                         // from `first` among the given ones, and `length` results from `element`
        };

        // No module, for a type that is no declaration of the host's: `int`, `?test.level`.
        constexpr uint32_t NO_MODULE = UINT32_MAX;

        struct type_t
        {
            type_kind_t kind;
            core::string_view_t name; // as a script in another module writes it: `int`, `?test.level`, `test.particle`
            bytecode::type_t scalar;
            uint32_t element; // types made before this one, as every type a type names is
            uint32_t value;
            uint32_t length;
            uint32_t first;
            uint32_t count;
            uint32_t size;
            uint32_t alignment;
            uint32_t module; // the one that declares it, or NO_MODULE
            uint32_t depth;  // how deep its record nests (bytecode::layout_t), 0 a scalar
            bool hashable;   // a map's key may be of it (09)
            bool of_handles; // a handle, or a type that holds one, of which no constant is
            bool counted;    // a string, an array or a map, or a type that holds one, whose counts a script keeps
        };

        // A struct's field, in the order of the offsets, each at or past the end of the one before it (H11).
        struct field_t
        {
            core::string_view_t name;
            uint32_t type;
            uint32_t offset;
        };

        // An enum's case, in the order the host lists them, whose first is a script's default (07).
        struct case_t
        {
            core::string_view_t name;
            uint64_t value; // canonical for the enum's integer
        };

        // A constant: a scalar's canonical bits or an enum's case's value in `bits`, a string's bytes in `text`, and
        // any other's whole value in `bytes`, its record's size, zero where no field stands.
        struct constant_t
        {
            core::string_view_t name; // with its module's path, `test.LIMIT`
            uint32_t type;
            uint64_t bits;
            core::string_view_t text;
            core::view_t<const uint8_t> bytes;
            uint32_t module; // the one that declares it
        };

        // A trap of the host's own, and a function (20 "Host functions"), its parameters, its results and the traps it
        // may raise each a run of the lists below.
        struct trap_t
        {
            core::string_view_t name; // its own
            uint32_t module;
        };

        struct parameter_t
        {
            core::string_view_t name; // empty where the host gave none
            uint32_t type;
            bytecode::parameter_mode_t mode;
        };

        // No type, for a function that is its module's own.
        constexpr uint32_t NO_TYPE = UINT32_MAX;
        // No function, for a property nothing writes.
        constexpr uint32_t NO_FUNCTION = UINT32_MAX;

        struct function_t
        {
            core::string_view_t name; // its own; a property's getter's the property's, and its setter's that and `=`
            uint32_t module;
            uint32_t type; // the handle or value type it is a member of, or NO_TYPE
            uint32_t first_parameter;
            uint32_t parameter_count;
            uint32_t first_result; // in `results`, a type each
            uint32_t result_count;
            bytecode::host_effect_t effect; // `event` for one that a script reaches by `emit` alone
            uint32_t first_trap;            // in `raised`, indexes of `traps`, rising
            uint32_t trap_count;
            bool of_property;    // a property's getter or setter, which a script names by the property alone
            void (*called)(host_call_t *call, void *function_data);
            void *function_data;
        };

        // Field syntax on a handle, over a function that gets it and one that sets it.
        struct property_t
        {
            core::string_view_t name;
            uint32_t type;  // the handle's
            uint32_t value; // the property's own type
            uint32_t get;
            uint32_t set; // or NO_FUNCTION
        };

        // A name the host declares and this version can't yet use, each found as any other is, whose use ends the
        // compile `unsupported`: what coroutines wait for until M7. Only the tests' host has any, and no public call
        // makes one.
        enum class later_kind_t : uint32_t
        {
            coroutine = 0,
        };

        struct later_t
        {
            core::string_view_t name; // its own, without its module's or its type's
            uint32_t module;
            uint32_t type; // the handle or value type it is a member of, UINT32_MAX for a module's own name
            later_kind_t kind;
        };

        struct module_t
        {
            core::string_view_t path; // dotted: `scene`, `physics.queries`
        };

        // A module whose declarations are made of another's types, so a script that imports the first alone meets them;
        // or NO_MODULE, for what the annotations are made of, which a program with one meets.
        struct need_t
        {
            uint32_t module;
            uint32_t needed;
        };

        // A type a function may make values of, and the hash it is asked for by: its name's (bytecode::name_hash), or
        // that of what its own language calls it, which its row gave. Two files may each have a type of one name of
        // their own, and an array of either is then called the same: the second such type is `other`, and whoever makes
        // one of them says which.
        struct asked_t
        {
            uint64_t hash;
            uint32_t type;
            uint32_t other; // UINT32_MAX for none
            bool asked;     // for a value to make; or a declared type's by what its own language calls it alone
        };

        using names_t = core::hash_map_t<core::string_view_t, uint32_t>;

        // What a host declares, in the order it did, so a type stands after every type it is made of. A null map holds
        // no name.
        // An entry point the host expects of a root module (20 "Entry points", plans/007-boundary 03 T14).
        struct expected_t
        {
            // `update`, `mover.update`; or an annotation's, for each function that carries it.
            core::string_view_t name;
            core::string_view_t signature; // as a script writes it, its parameters named
            core::string_view_t shown;     // the same for a reader: without the names its host gave none of
            bool any_results;              // whatever it gives is right, and `signature` names no result
            bool required;
            bool annotated; // by an annotation's name
        };

        // An annotation the host registers (19, plans/007-boundary 05-2): a struct of the host's own that no script can
        // name, `@range`, whose fields hold a use's arguments, and its parameters in the order a script gives them.
        constexpr uint32_t NO_DEFAULT = UINT32_MAX;
        // What one may stand on, the header's ON_* by their numbers.
        constexpr uint32_t TARGET_FUNCTION = 1;
        constexpr uint32_t TARGET_METHOD = 2;
        constexpr uint32_t TARGET_CONSTANT = 4;
        constexpr uint32_t TARGET_STRUCT = 8;
        constexpr uint32_t TARGET_ENUM = 16;
        constexpr uint32_t TARGET_CASE = 32;
        constexpr uint32_t TARGET_INTERFACE = 64;
        constexpr uint32_t TARGET_MEMBER = 128;
        constexpr uint32_t TARGET_TYPE = 256;
        constexpr uint32_t TARGET_FIELD = 512;
        constexpr uint32_t TARGET_PARAMETER = 1024;
        struct annotation_parameter_t
        {
            uint32_t field;     // of the struct's, its name and its type
            uint32_t left_out;  // what it holds where a use leaves it out, in `left_out`, or NO_DEFAULT
        };
        struct annotation_t
        {
            core::string_view_t name; // without its `@`
            uint32_t type;
            uint32_t first_parameter;
            uint32_t parameter_count;
            uint32_t targets; // TARGET_*, one at least
            bool repeatable;
        };

        struct declarations_t
        {
            core::view_t<const module_t> modules;
            core::view_t<const need_t> needs;
            core::view_t<const type_t> types;
            core::view_t<const field_t> fields;
            core::view_t<const case_t> cases;
            core::view_t<const constant_t> constants;
            core::view_t<const trap_t> traps;
            core::view_t<const function_t> functions;
            core::view_t<const parameter_t> parameters;
            core::view_t<const uint32_t> results;
            core::view_t<const parameter_t> given_parameters; // the function types' (`type_kind_t::function`)
            core::view_t<const uint32_t> given_results;
            core::view_t<const uint32_t> raised;
            core::view_t<const property_t> properties;
            core::view_t<const later_t> later;
            const names_t *module_paths;   // each module by its path
            const names_t *type_names;     // each type by its name, the host's own and those made of them alike
            const names_t *constant_names; // each constant by its name with its module's path
            const names_t *function_names; // each module's own function, by its name with the module's path
            const names_t *member_names;   // each type's method, getter and setter, by the type's name and its own
            const names_t *trap_names;     // each trap by its name with its module's path
            core::view_t<const asked_t> asked; // no hash twice
            core::view_t<const expected_t> expected; // no name twice, among those by a name and those by an annotation
            core::view_t<const annotation_t> annotations;
            core::view_t<const annotation_parameter_t> annotation_parameters;
            core::view_t<const constant_t> left_out;
            const names_t *annotation_names;
        };

        // The module of a dotted path, the host's own type or the constant that `name` names; UINT32_MAX for none.
        uint32_t find_module(const declarations_t *declarations, core::string_view_t path);
        uint32_t find_type(const declarations_t *declarations, core::string_view_t name);
        uint32_t find_constant(const declarations_t *declarations, core::string_view_t name);
        uint32_t find_annotation(const declarations_t *declarations, core::string_view_t name); // without its `@`

        // The function `name` of `scope`, a module's path, or a type's name for a member of it; UINT32_MAX for none,
        // and when `scratch` refuses, `*refused` then set.
        uint32_t find_function(const declarations_t *declarations, core::string_view_t scope, bool member, core::string_view_t name, const allocator_t *scratch, bool *refused);
        // A function's signature as a sentence writes it: `function(count int, &mutable near scene.node) (int, bool)`.
        [[nodiscard]] bool append_signature(core::string_builder_t *out, const declarations_t *declarations, uint32_t function);

        // A declaration's name without its module's path: `level` of `test.level`.
        core::string_view_t own_name(const declarations_t *declarations, core::string_view_t name, uint32_t module);

        // A scalar's canonical bits, read from its bytes in memory as a type of its width lies there.
        uint64_t scalar_in(const uint8_t *bytes, bytecode::type_t type);

        // ---- a program against a host -------------------------------------------------------------------------------

        enum class held_t : uint32_t
        {
            alike = 0, // each declaration the program uses is what the host declares
            different, // the first that is not said in `difference`
            refused,   // an allocator refused
        };

        // Whether `declarations` hold every type, constant and function the program uses of its host as it was compiled
        // against them (Y3, D18; 02 B1): a function's signature, its effect, which says what the optimizer may have
        // dropped, and the traps it may raise; a constant's type and value; an enum's integer and its cases, their
        // values and their order, since a script's default is the first and its matches name them all; a handle still
        // one; a value type's size, its alignment and its fields, their order, their types and their offsets. What the
        // host declares besides, the program never saw. The first difference is said in one sentence, its declaration's
        // name first: `test.particle: velocity stands at 12, and at 16 in this host`. The scratch, `scratch`'s, is
        // given back.
        held_t held_against(const bytecode::verified_program_t *program, const declarations_t *declarations, const allocator_t *scratch, core::string_builder_t *difference);

        // Each function of the host's a program calls given its address and its `function_data`, which the program
        // keeps, so the host may be destroyed (P1), and `keep_types`, with the types a host asked for. The program is
        // held to the host already, or was compiled with it; or with none, `declarations` then null, and it has its own
        // types alone. False when `scratch` refuses.
        [[nodiscard]] bool give_functions(bytecode::verified_program_t *program, const declarations_t *declarations, const allocator_t *scratch);

        // ---- a signature's text (entries.cpp, plans/007-boundary 03) ------------------------------------------------

        // The types a signature is held to, a program's by their forms or the checker's own: what each is, its parts,
        // and whether a name is its. A result's parts are its success values, then its error. A type no text names, a
        // function's, is a `payload`.
        struct signed_types_t
        {
            const void *of;
            bytecode::text_kind_t (*kind)(const void *of, uint32_t type);
            uint32_t (*part_count)(const void *of, uint32_t type);
            uint32_t (*part)(const void *of, uint32_t type, uint32_t part);
            uint64_t (*length)(const void *of, uint32_t type); // a fixed array's
            bool (*is_named)(const void *of, uint32_t type, core::string_view_t name);
        };

        struct signed_t
        {
            signed_types_t types;
            core::view_t<const uint32_t> parameters;
            core::view_t<const bytecode::parameter_mode_t> modes;
            core::view_t<const uint32_t> results;
        };

        enum class signed_as_t : uint32_t
        {
            none = 0, // the text is no signature
            another,
            same,
        };

        // Whether `text`, `function(count int, &near scene.node) int`, is the signature of `function`: what a program's
        // function is found by and what a script's is checked for are one question. With `any_results` the function may
        // give what it does, and a text that names a result is another's.
        signed_as_t held_to_signature(const signed_t &function, core::string_view_t text, bool any_results);
        bool names_results(core::string_view_t signature); // whether a text that is one says what the function gives

        // ---- a program's functions, asked for by a host (entries.cpp, plans/007-boundary 03-2) ----------------------

        // The function a host can call by `name` and `signature`, written as a function's of its own is
        // (`function(&mutable this main.mover, dt float) int`), and its place among them; false with the reason, one
        // sentence, in `reason`'s `*reason_length` bytes, which then are how many it took, cut at a whole character. A
        // null `reason` asks for none. It allocates nothing and writes nothing else, so any number of threads may ask
        // at once. With `any_results` the function may give what it does.
        bool find_entry(const bytecode::program_t *program, core::string_view_t name, core::string_view_t signature, core::string_view_t shown, bool any_results, char *reason, uint32_t *reason_length, uint32_t *index);
        // Each type of a value that the functions a program calls of its host's, and those a host can call of its own,
        // take or give, and each type one of those holds, kept by its name's hash (`bytecode::host_type_form`), whole
        // and as the root module writes it, `[]main.mover` and `[]mover`: of what a host makes a value of, for either,
        // a host's own types and a script's alike. False when `scratch` refuses.
        [[nodiscard]] bool keep_types(bytecode::verified_program_t *program, const allocator_t *scratch);
        // Whether `name` is how a script of the root module, whose path is `root`, writes a type of its own name `own`:
        // whole, or one of the root module's with that path before it.
        bool is_type_name(core::string_view_t own, core::string_view_t root, core::string_view_t name);

        // Who says a declared type of a host's row, by what its own language calls it or by where it was declared:
        // its name put at the end of `out`; false, and why in `said`.
        struct declared_types_t
        {
            const void *of;
            bool (*say)(const void *of, const shared_type_t &type, core::clipped_t *out, core::clipped_t *said);
        };

        // A type a host writes by its text or its parts, at the end of `out` as the library names it, in parentheses
        // where it is a result and an `operand` stands; false, and why in `said`, for what is no type.
        bool spell_type(core::clipped_t *out, const declared_types_t &declared, const shared_type_t &type, bool operand, core::clipped_t *said);
        // The signature of an entry's rows as a script writes it, in no more than SIGNATURE_MOST bytes, a parameter
        // its host gave no name by one of ours, or `shown` to a reader with none; false, and why.
        constexpr uint32_t SIGNATURE_MOST = 4096;
        bool write_signature(core::clipped_t *out, const declared_types_t &declared, const entry_row_t &entry, bool shown, core::clipped_t *said);
        // The declared types of a program's host, by what their own language calls them.
        declared_types_t kept_types(const bytecode::verified_program_t *program);
        // The same as `keep_types` names it, a declared one's by what its own language calls it.
        bool spell_type(core::clipped_t *out, const bytecode::verified_program_t *program, const shared_type_t &type, core::clipped_t *said);
        // The form of the type of a whole name, and the name's hash in `*hash`; NO_TYPE_FORM, and why in `said`, for
        // one the program has none of, or two.
        uint32_t find_form(const bytecode::verified_program_t *program, const core::clipped_t &name, core::clipped_t *said, uint64_t *hash);
        // The type of a form as the root module writes it, `[]mover`, at the end of `out`.
        void append_type(core::clipped_t *out, const bytecode::program_t *program, uint32_t form);
        // A callable function's declared parameters, its struct results' addresses left out.
        uint32_t parameter_count(const bytecode::program_t *program, const bytecode::callable_t &entry);
    } // namespace host
} // namespace pyco_script
