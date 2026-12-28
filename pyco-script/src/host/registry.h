#pragma once
// host/registry.h - what a host offers, as it registers it (20 "Host modules", plans/007-boundary 01): the public
// header's plain rows checked, each refusal kept with its reason, and what was taken kept as host.h's declarations. The
// typed C++ forms are written over the plain ones in the header, so no declaration gets past this file.
//
// **Everything is made while it is registered** (01 Q2): once a compile has closed a registry, any number of threads
// read it and none writes but `close`, whose one word is atomic.

#include "host.h"

#include <pyco-script/pyco_script.h>

namespace pyco_script
{
    namespace host
    {
        struct registry_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::arena_t texts;          // the names, the paths and the constants' bytes
            core::array_t<module_t> modules;
            core::array_t<need_t> needs;
            core::array_t<type_t> types;
            core::array_t<field_t> fields;
            core::array_t<case_t> cases;
            core::array_t<constant_t> constants;
            core::array_t<later_t> later;
            names_t module_paths;
            names_t type_names;
            names_t constant_names;
            core::hash_map_t<uint64_t, uint32_t> identities; // a declared type by the address its row gave
            names_t spellings;                               // and by how its own language writes it
            core::string_builder_t errors;                   // a line for each refusal
            uint32_t refused;                                // whether anything was: read and written atomically
            uint32_t closed;                                 // whether a program was compiled with it: likewise
            bool out_of_memory;                              // a refusal of the allocator's, which has no line
        };

        // A registry with the types every host has. False when the allocator refuses.
        [[nodiscard]] bool create(const allocator_t *allocator, registry_t *registry);
        void destroy(registry_t *registry);

        // Each answers whether it was taken; what is refused changes nothing but the list of refusals. `module` is
        // UINT32_MAX for one that was refused itself, whose declarations then are, without another word.
        uint32_t add_module(registry_t *registry, const char *path);
        bool add_type(registry_t *registry, uint32_t module, const type_row_t *type);
        bool add_enum(registry_t *registry, uint32_t module, const enum_row_t *enumeration);
        bool add_handle(registry_t *registry, uint32_t module, const handle_row_t *handle);
        bool add_constant(registry_t *registry, uint32_t module, const constant_row_t *constant);

        // A name whose use ends a compile `unsupported` (later_t): the tests' hosts' alone. `type` is the type it is a
        // member of, UINT32_MAX for the module's own.
        bool add_later(registry_t *registry, uint32_t module, uint32_t type, const char *name, later_kind_t kind);

        // The registry read by a compile: from then on nothing can be added to it. Any number of threads at once.
        void close(registry_t *registry);
        bool is_valid(const registry_t *registry);
        // Each refusal, a line for each; never empty for a registry that isn't valid.
        core::string_view_t errors(const registry_t *registry);

        // What was taken, as the checker and `held_against` read it: views of the registry, which nothing may be added
        // to while they are read.
        declarations_t declarations(const registry_t *registry);

        // The most bytes a reason shows of a name or a text the host gave.
        constexpr uint32_t SHOWN_MOST = 96;
        // A text the host gave, as a reason shows it: cut past `most` bytes, and each byte that is no part of valid
        // UTF-8, and each control byte, spelled `\xFF`, so a refusal is one line whatever the host wrote (AQ696,
        // AQ704).
        [[nodiscard]] bool append_given(core::string_builder_t *out, core::string_view_t text, uint32_t most = SHOWN_MOST);

        // ---- a type as text (type_text.cpp) -------------------------------------------------------------------------

        // The type `text` names, as a script writes it, one of the host's own with its module's whole path, read
        // through the script's own lexer and made of the registry's types; UINT32_MAX with the reason appended to
        // `reason` for one it isn't. `*refused` is set when an allocator refuses.
        uint32_t read_type(registry_t *registry, core::string_view_t text, core::string_builder_t *reason, bool *refused);

        // The type of these parts, once in the registry: an optional, a fixed array of `length`, an array or a map of
        // types it holds; UINT32_MAX with the reason for one that can't be. `value` is a map's alone.
        uint32_t made_type(registry_t *registry, type_kind_t kind, uint32_t element, uint32_t value, uint32_t length, core::string_builder_t *reason, bool *refused);
    } // namespace host
} // namespace pyco_script
