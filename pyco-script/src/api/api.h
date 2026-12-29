#pragma once
// api/api.h - the public API's own types (pyco-script/pyco_script.h, plans/003 09 R6), which the header names and does
// not define: the host, the compiler context, the program and the execution context, which host_calls.cpp, compiler.cpp
// and api_calls.cpp share, with the conversions between the header's types and the library's. This module is the top of
// the layers: it uses every one below it, and none uses it.

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/codegen/codegen.h>
#include <pyco-script/src/host/registry.h>
#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    // What a host offers its scripts: its registry, which a compile closes and then only reads.
    struct host_t
    {
        host::registry_t registry;
    };

    // A compiler context: the last compile's sources, model, IR and diagnostics, kept until the next compile, so its
    // diagnostics stay readable. The host's paths and texts are copied into `files`, so the host's need last only the
    // call that gives them.
    struct compiler_t
    {
        const allocator_t *allocator;
        core::arena_t files;
        source::registry_t registry;
        core::interner_t interner;
        diagnostics::list_t diagnostics;
        semantic::program_t program;
        semantic::model_t model;
        ir::program_t ir;
        core::string_builder_t text; // diagnostics_text's
        core::string_builder_t json; // diagnostics_json's
        core::string_builder_t fault;
        core::string_view_t unsupported;
        bool refused; // a copy of a host's path or text was refused
        // The tests' options of the compile-time program (plans/006-abstraction 04 R19), set by `api::grow_tested`
        // alone, which the public header does not declare: none for a host.
        codegen::grown_options_t growth;
        // The last compile's constants' steps, summed (compile_time::state_t::steps_run): the API's suite holds them
        // alike under every compile option (plans/006-abstraction 04 R30).
        uint64_t constant_steps;
    };

    // A program: its verified block (bytecode::verified_program_t, the proof the VM takes), whose debug info holds the
    // positions and paths a trap renders with (plans/003 09 R15). A host's handle is a function's place among those it
    // can call, so a call checks it in O(1) and compares no name (plans/003 11 AQ22, D10).
    struct program_t
    {
        bytecode::holds_t holds; // first, so its place is the program's (compiler.cpp)
        const allocator_t *allocator;
        bytecode::verified_program_t verified;
        core::array_t<uint8_t> defaults; // of each of its types, by its form: api::HAS_DEFAULT and api::ZERO_DEFAULT
    };

    // An execution context: the VM's, and the program its last call ran, whose names and positions its trap reads.
    struct context_t
    {
        const allocator_t *allocator;
        vm::context_t machine;
        const bytecode::verified_program_t *program; // the last entry's, one that a script gave its host among them
        core::string_builder_t rendered; // render_trap's
        void *user_data;                 // the host's own (context_options_t)
        // Why the last call ran nothing, one sentence, for a `mismatched` one (007-boundary 03-2), or which budget
        // ended it (06 B6): no allocator is asked for either.
        char refusal[256];
        uint32_t refusal_length;
        // The work budget of the next entries that the host itself starts, 0 for none, and the work of the last that
        // has ended, if it was counted (06 B4, B6).
        uint64_t work_budget;
        uint64_t work;
        bool work_counted;
        vm::far_pages_t *far; // the table of the entries whose work is counted, null until one reads a large block
    };

    namespace api
    {
        // A program made from a verified block, which it takes over: the one way a program is made, by a compile now
        // and by a loader of a block later (D18). Null when an allocation is refused, the block then destroyed.
        [[nodiscard]] program_t *make_program(const allocator_t *allocator, bytecode::verified_program_t *verified);
        // The tests' options of the compiler's compile-time programs (04 R19): its later compiles' runs under them.
        void grow_tested(compiler_t *compiler, const codegen::grown_options_t &options);
        // The tests' hosts' alone (host::later_t): a name of `module`, or of its type `type` when that isn't null, that
        // this version can't use yet. False when the type isn't the module's, or the allocator refuses.
        bool add_later(module_t module, const char *type, const char *name, host::later_kind_t kind);

        // The message of an entry that ended by a function of its host's that broke its promise (api_calls.cpp).
        void say_breach(context_t *context);

        // Words for a reason its caller may ask for: written in its memory, and their length once they are whole.
        constexpr const char *NO_MEMORY = "the allocator gave no memory for it";

        inline core::clipped_t room_for(reason_t *why)
        {
            // The last byte is the NUL's, which a host that prints the text by `%s` reads to.
            return {.bytes = why != nullptr ? why->text : nullptr, .capacity = why != nullptr ? static_cast<uint32_t>(sizeof(why->text)) - 1 : 0, .length = 0, .cut = false};
        }

        inline void end_reason(reason_t *why, core::clipped_t *said)
        {
            if (why != nullptr)
            {
                why->length = core::finish(said);
                why->text[why->length] = '\0';
            }
        }

        // Why a type given by its name is none of the program's, or two of them (api_calls.cpp).
        void say_no_type(core::clipped_t *said, const bytecode::verified_program_t *program, host_type_t type);
        // A type of a value of the host's own: its form, a scalar's type or RECORD_BASE plus a record, and its layout
        // (own_values.cpp). Each says why not: a type the program hasn't, or of another size; a value with a byte its
        // type hasn't; one of a type with no default; and a context whose running entry has an allocator of its own.
        struct own_type_t
        {
            uint32_t form;
            uint32_t type;
            bytecode::layout_t layout;
        };
        bool own_type(const program_t *program, host_type_t type, uint32_t size, own_type_t *own, core::clipped_t *said);
        bool own_holds(const program_t *program, const own_type_t &own, const void *at, const char *what, core::clipped_t *said);
        bool has_own_default(const program_t *program, const own_type_t &own, core::clipped_t *said);
        bool is_together(const vm::context_t &machine, core::clipped_t *said);
        // Whether the running entry's values come of the context's own allocator, or no entry runs: where its work is
        // counted the counter's allocator stands in front of the one it has (06 B4).
        inline bool is_of_context(const vm::context_t &machine)
        {
            return machine.entry == nullptr || (machine.counter != nullptr ? machine.counter->inner : machine.run_allocator) == machine.allocator;
        }
        // A type's default over memory that is zero.
        void write_default(const bytecode::verified_program_t *program, uint32_t form, uint8_t *at);
        // Whether a type, a form of the program's, has a default, and whether that is all zero bytes: worked out for
        // every type as the program is made, each from those it holds by value (own_values.cpp). Asked anew, a struct
        // of two of the one before it would cost twice as much with each level (AQ761).
        constexpr uint8_t HAS_DEFAULT = 1;
        constexpr uint8_t ZERO_DEFAULT = 2;
        [[nodiscard]] bool read_defaults(const allocator_t *allocator, const bytecode::program_t *block, core::array_t<uint8_t> *defaults);

        inline bool has_default(const program_t *program, uint32_t form)
        {
            return (program->defaults.data[form] & HAS_DEFAULT) != 0;
        }

        inline bool is_zero_default(const program_t *program, uint32_t form)
        {
            return (program->defaults.data[form] & ZERO_DEFAULT) != 0;
        }
        // A place of the program's debug info as the header gives it, all zero for none.
        position_t shown_position(const bytecode::program_t *block, const bytecode::debug_position_t &at);
        // Whether a string can be made of the text, or why not.
        bool is_string(text_t text, core::clipped_t *said);

        // Memory lent to an entry, or to a host's function by a script (lent.cpp): empty for what is given by value,
        // of which an entry has a copy of its own, and for a span its elements. A batch's elements stand `stride` bytes
        // apart, `size` of them each; 0 and all of it for one place.
        struct range_t
        {
            const uint8_t *from;
            const uint8_t *to;
            bool writes;
            uint32_t stride;
            uint64_t size;
        };
        bool is_span(const bytecode::verified_program_t *program, const bytecode::host_place_t &place);
        range_t range_of(const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const void *address, uint64_t size);
        // The same of `count` elements, each `size` bytes and `stride` after the last: those given by value too.
        range_t range_of_elements(const bytecode::host_place_t &place, const void *address, uint64_t size, uint32_t stride, uint32_t count);
        // Whether a byte of one is a byte of the other. An empty one overlaps nothing, wherever it stands (11
        // "Exclusivity"). Elements of one stride, or elements and one place, are held to their own bytes, those between
        // them being nobody's; elements of two strides to their whole ranges (plans/007-boundary 04 T3).
        bool overlaps(const range_t &one, const range_t &other);

        // How a range stands to what the context's entries were lent (T6).
        enum class lent_t : uint32_t
        {
            none = 0,
            on,   // the script lent it to the host's function in progress, for writing where the range writes
            read, // it lent it so by `&` or by value, and the range writes
            past, // the range reaches past what it lent
            held, // an entry that still runs was lent it, `holder`, by `&mutable` where `writes`
        };
        struct standing_t
        {
            lent_t how;
            core::string_view_t holder;
            bool writes;
        };
        // With `reached`, what stands in the arrays, maps and interface values of what was lent is held too, which a
        // walk of all of them finds.
        standing_t standing_of(const vm::context_t &machine, const range_t &range, bool reached);

        inline core::string_view_t view(text_t text)
        {
            return {.data = text.data, .length = text.length};
        }

        inline text_t text(core::string_view_t view)
        {
            return {.data = view.data, .length = view.length};
        }

        // The header's value types are the bytecode's types, one place on, past `none`.
        static_assert(static_cast<uint32_t>(value_type_t::boolean) == static_cast<uint32_t>(bytecode::type_t::boolean) + 1 && static_cast<uint32_t>(value_type_t::float64) == static_cast<uint32_t>(bytecode::type_t::float64) + 1 &&
                          static_cast<uint32_t>(value_type_t::float64) == bytecode::TYPE_COUNT,
                      "the header's value types in the bytecode's order");
        static_assert(static_cast<uint32_t>(parameter_mode_t::mutable_reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference) &&
                          static_cast<uint32_t>(parameter_mode_t::reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::reference),
                      "the header's modes numbered as the block's");
        static_assert(static_cast<uint32_t>(trap_kind_t::empty_interface) == static_cast<uint32_t>(bytecode::trap_t::empty_interface) && static_cast<uint32_t>(trap_kind_t::host_trap) == static_cast<uint32_t>(bytecode::trap_t::host_trap) &&
                          static_cast<uint32_t>(trap_kind_t::broken_promise) == static_cast<uint32_t>(bytecode::trap_t::host_breach) && static_cast<uint32_t>(bytecode::trap_t::no_host) + 1 == bytecode::TRAP_COUNT,
                      "the header's trap kinds numbered as the bytecode's, whose last is a constant's run's alone");

        inline value_type_t value_type(bytecode::type_t type)
        {
            return static_cast<value_type_t>(static_cast<uint32_t>(type) + 1);
        }
    } // namespace api
} // namespace pyco_script
