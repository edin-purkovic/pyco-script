#pragma once
// host/host.h - what a host declares to scripts (20, plans/007-boundary 01), as plain rows: its constants, its enums,
// its handles and its value types, each by its name with its module's path. The API's `add_*` fill them and refuse what
// 20 refuses, the checker reads them, and `held_against` holds a program, compiled here or loaded, to the host it is
// given to. Below the checker and above bytecode, so a library that only runs programs holds it too (D18).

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
        };

        // What a host declares. The types of its own (enumerations, handles, structures) are found by their names
        // through `named`, their indexes in their names' order; the constants stand in theirs.
        struct declarations_t
        {
            core::view_t<const type_t> types;
            core::view_t<const uint32_t> named;
            core::view_t<const field_t> fields;
            core::view_t<const case_t> cases;
            core::view_t<const constant_t> constants;
        };

        // The type of the host's own, or the constant, that `name` names; UINT32_MAX for none.
        uint32_t find_type(const declarations_t *declarations, core::string_view_t name);
        uint32_t find_constant(const declarations_t *declarations, core::string_view_t name);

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
