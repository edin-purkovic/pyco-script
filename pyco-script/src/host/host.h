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

        // A name the host declares and this version can't yet use, each found as any other is, whose use ends the
        // compile `unsupported`: a function or a handle's member until stage 02 builds them, an event until 05, and
        // what coroutines wait for until M7. Only the tests' host has any, and no public call makes one.
        enum class later_kind_t : uint32_t
        {
            function = 0,
            event,
            coroutine,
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

        // A module whose declarations are made of another's types, so a script that imports the first alone meets them.
        struct need_t
        {
            uint32_t module;
            uint32_t needed;
        };

        using names_t = core::hash_map_t<core::string_view_t, uint32_t>;

        // What a host declares, in the order it did, so a type stands after every type it is made of. A null map holds
        // no name.
        struct declarations_t
        {
            core::view_t<const module_t> modules;
            core::view_t<const need_t> needs;
            core::view_t<const type_t> types;
            core::view_t<const field_t> fields;
            core::view_t<const case_t> cases;
            core::view_t<const constant_t> constants;
            core::view_t<const later_t> later;
            const names_t *module_paths;   // each module by its path
            const names_t *type_names;     // each type by its name, the host's own and those made of them alike
            const names_t *constant_names; // each constant by its name with its module's path
        };

        // The module of a dotted path, the host's own type or the constant that `name` names; UINT32_MAX for none.
        uint32_t find_module(const declarations_t *declarations, core::string_view_t path);
        uint32_t find_type(const declarations_t *declarations, core::string_view_t name);
        uint32_t find_constant(const declarations_t *declarations, core::string_view_t name);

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

        // Whether `declarations` hold every type and constant the program uses of its host as it was compiled against
        // them (Y3, D18): a constant's type and value; an enum's integer and its cases, their values and their order,
        // since a script's default is the first and its matches name them all; a handle still one; a value type's size,
        // its alignment and its fields, their order, their types and their offsets. What the host declares besides, the
        // program never saw. The first difference is said in one sentence, its declaration's name first:
        // `test.particle: velocity stands at 12, and at 16 in this host`. The scratch, `scratch`'s, is given back.
        held_t held_against(const bytecode::verified_program_t *program, const declarations_t *declarations, const allocator_t *scratch, core::string_builder_t *difference);
    } // namespace host
} // namespace pyco_script
