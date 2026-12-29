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
            core::array_t<trap_t> traps;
            core::array_t<function_t> functions;
            core::array_t<parameter_t> parameters;
            core::array_t<uint32_t> results;
            core::array_t<parameter_t> given_parameters; // the function types', each a run (`type_t::first`)
            core::array_t<uint32_t> given_results;
            core::array_t<uint32_t> raised;
            core::array_t<property_t> properties;
            core::array_t<later_t> later;
            core::array_t<expected_t> expected; // the entry points
            core::array_t<annotation_t> annotations;
            core::array_t<annotation_parameter_t> annotation_parameters;
            core::array_t<constant_t> left_out; // the annotations' defaults, with no name and no module
            core::array_t<asked_t> asked;                      // what a function may make values of
            core::hash_map_t<uint64_t, uint32_t> asked_places; // where in it each hash is
            names_t module_paths;
            names_t type_names;
            names_t constant_names;
            names_t function_names; // a module's own, by its name with the module's path
            names_t member_names;   // a type's methods and properties, by the type's name and theirs
            names_t trap_names;     // by its name with its module's path
            names_t annotation_names;
            core::hash_map_t<uint64_t, uint32_t> type_hashes; // each type and each trap by its name's hash, no two alike
            core::hash_map_t<uint64_t, uint32_t> trap_hashes;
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
        bool expect_entry(registry_t *registry, const entry_row_t *entry, const char *annotation = nullptr); // each function that carries it
        bool add_annotation(registry_t *registry, const annotation_row_t *annotation);
        bool add_enum(registry_t *registry, uint32_t module, const enum_row_t *enumeration);
        bool add_handle(registry_t *registry, uint32_t module, const handle_row_t *handle);
        bool add_constant(registry_t *registry, uint32_t module, const constant_row_t *constant);
        bool add_function(registry_t *registry, uint32_t module, const function_row_t *function);
        bool add_event(registry_t *registry, uint32_t module, const event_row_t *event);
        bool add_method(registry_t *registry, uint32_t module, const function_row_t *method);
        bool add_property(registry_t *registry, uint32_t module, const property_row_t *property);
        // A trap, and a type its functions make values of, the host's own or one made of others, each by its name's
        // hash (bytecode::name_hash); 0 for one refused.
        uint64_t add_trap(registry_t *registry, uint32_t module, const char *name);
        uint64_t type_of(registry_t *registry, const shared_type_t *type);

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
        // `reason` for one it isn't. `*refused` is set when an allocator refuses. With `in_signature`, where a
        // parameter or a result of a function's stands, the three that a signature alone has are types too: a span, a
        // function's type and `T or E`, which of them its place takes being the caller's to say (AQ765).
        uint32_t read_type(registry_t *registry, core::string_view_t text, bool in_signature, core::string_builder_t *reason, bool *refused);

        // A function's signature as text, `function(target scene.node, &mutable near span[scene.node]) (int, bool)`:
        // its parameters, each with its name, and its results' types, added to the lists. False with the reason for a
        // text that is none, or with `*refused` when an allocator refuses. The names' texts are the registry's.
        bool read_signature(registry_t *registry, core::string_view_t text, core::array_t<parameter_t> *parameters, core::array_t<uint32_t> *results, core::string_builder_t *reason, bool *refused);

        // Whether a type stands in a function's signature alone, never in memory: a span, a `T or E` or a function's
        // type (20 "Host layouts").
        bool in_signatures_alone(type_kind_t kind);

        // The type of the functions that take and give these, once in the registry whatever its text was
        // (`type_kind_t::function`); UINT32_MAX with the reason for one that can't be.
        uint32_t function_type(registry_t *registry, core::view_t<const parameter_t> parameters, core::view_t<const uint32_t> results, core::string_builder_t *reason, bool *refused);

        // The type of these parts, once in the registry: an optional, a fixed array of `length`, an array, a map, a
        // span or a `T or E` of types it holds; UINT32_MAX with the reason for one that can't be. `value` is a map's
        // and a `T or E`'s alone.
        uint32_t made_type(registry_t *registry, type_kind_t kind, uint32_t element, uint32_t value, uint32_t length, core::string_builder_t *reason, bool *refused);
    } // namespace host
} // namespace pyco_script
