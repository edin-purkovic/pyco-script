#pragma once
// generator/host_module.h - a host's module drawn with a program (plans/007-boundary 07-4, D1 to D6): its table
// (drawn_module/drawn_module.h), the script's twin of each of its functions, and the functions `h_<n>` that call both
// with the same values and hold what they give and write to be the same. The twins are written here from the table, and
// what the module's functions do is worked out there from it, by code that shares nothing.

#include "drawn_module/drawn_module.h"
#include "test/test.h"

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace generator
    {
        // How a function of the module's is called by the family.
        enum class host_form_t : uint32_t
        {
            locals = 0,  // its arguments locals, the call a statement's value
            temporaries, // what it only reads written where the call stands
            fields,      // each argument a field of one local
            elements,    // each an element of an array of its own
            looped,      // three calls in a loop, each on what the one before left
            deferred,    // in a function's `defer`, on what that function was lent
            lent_on,     // in a function, on the parameters that function was given
            inlined,     // in an inline function given to another
            valued,      // through a parameter that it was given to by its name
            generic,     // in an instance of a generic
            method,      // in a script's mutable method, on the fields of `this`
            interface,   // a method of the handle's, through an interface that has it
            count,
        };

        constexpr uint32_t HOST_FORM_COUNT = static_cast<uint32_t>(host_form_t::count);
        constexpr uint32_t HOST_ROLE_COUNT = static_cast<uint32_t>(drawn_module::role_t::reader) + 1;
        const char *host_form_name(uint32_t form);
        const char *host_role_name(uint32_t role);

        // The table of a module, `functions` of its own drawn besides the three each has: what raises its trap, what
        // makes a handle and what reads one. False when it wouldn't fit, and then the caller draws another.
        [[nodiscard]] bool draw_module(test::random_t *random, uint32_t functions, drawn_module::table_t *table);

        // What a program's text has of the table's so far, whether it needs each type's helper `own_t<n>`: a function
        // that gives back what it is given, so a literal in it is read as that type.
        struct module_text_t
        {
            const drawn_module::table_t *table;
            bool needed[drawn_module::TYPES_MOST];
            bool sums; // and `own_sum`
        };

        // What a module has for the rest of a program (D6), over the scalar kinds given alone and with no twin, since
        // what some of them give is how often the module was written so far: functions, each `pure`, reading or
        // writing, one property of the handle's, an int read and written, and one event. The runs are held to each
        // other by what they give and by what the module was told.
        constexpr uint32_t MIXED_MOST = 4;
        struct mixed_t
        {
            uint32_t functions[MIXED_MOST];
            uint32_t count;
            uint32_t property; // the getter; its setter stands after it
            uint32_t event;
        };
        [[nodiscard]] bool add_mixed(test::random_t *random, const drawn_module::kind_t *kinds, uint32_t kind_count, drawn_module::table_t *table, mixed_t *mixed);

        // The twins of the table's functions, `own_<n>`, and `own_constants`, which gives 0 where each constant is what
        // the table says, each followed by a blank line. False when the allocator refused.
        [[nodiscard]] bool write_twins(core::string_builder_t *out, module_text_t *text);

        // Whether a function of the table can be called in a form.
        bool form_fits(const drawn_module::table_t *table, uint32_t function, uint32_t form);

        // The function `h_<number>` of an int, which calls the table's `function` and its twin in a form and gives 0
        // where they did the same, and what it needs, as write_twins's. With `raises`, one of the two is called so that
        // it raises the module's trap. The table is as it was afterwards.
        [[nodiscard]] bool write_host_pair(core::string_builder_t *out, test::random_t *random, module_text_t *text, drawn_module::table_t *table, uint32_t number, uint32_t function, uint32_t form, bool raises);

        // The helpers that everything written so far needs, once, after the last of them.
        [[nodiscard]] bool write_helpers(core::string_builder_t *out, const module_text_t *text);

        // The table, and whether the program raises its trap, as numbers on one line, each followed by a space, so a
        // failing program's entry in the corpus holds its host. Read back, false when the text is no such line.
        [[nodiscard]] bool write_module(core::string_builder_t *out, const drawn_module::table_t *table, bool raises);
        [[nodiscard]] bool read_module(core::string_view_t text, drawn_module::table_t *table, bool *raises);
    } // namespace generator
} // namespace pyco_script
