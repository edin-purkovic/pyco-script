#pragma once
// drawn_module/drawn_module.h - a host's module that is drawn with a program (plans/007-boundary 07-4, N1). A table
// says what the module declares and what each of its functions does. Two sides read it, and share nothing else:
// - **the generator** draws it and writes, beside each function `game.f_3`, the script's twin of it, `own_3`
//   (tests/generator/host_module.cpp);
// - **this library** offers it to a program as a game offers its own, and does what each function says when a script
//   calls it. It is written from docs/language, over pyco_script.h alone, and the build holds it to that
//   (cmake/pyco_script_benchmark_check.cmake): what the library works out it never asks the library.
//
// So where a call of `game.f_3` and one of `own_3` differ, one of three is wrong: the call across, the script's
// function, or a side of this that misreads the specification.

#include <pyco-script/pyco_script.h>

#include <stddef.h>

namespace pyco_script
{
    namespace drawn_module
    {
        constexpr uint32_t NONE = UINT32_MAX;

        // ---- types --------------------------------------------------------------------------------------------------

        enum class kind_t : uint32_t
        {
            boolean = 0,
            int8,
            int16,
            int32,
            int64,
            uint8,
            uint16,
            uint32,
            uint64,
            float32,
            float64,
            vector,         // `length` floats, 2 to 4
            integer_vector, // `length` ints
            quaternion,     // `length` floats, 4, the last 1 in its default
            matrix,         // `length` columns, 3 or 4, each of `element`, a vector of as many; its default the identity
            text,           // `string`
            structure,      // the table's struct `index`, `game.s_<index>`
            enumeration,    // its enum `index`, `game.e_<index>`
            handle,         // `game.thing`
            optional,       // of `element`
            fixed,          // `length` of `element`
            array,          // of `element`
            map,            // from `key` to `element`
            function,       // of the script's, given to a host's function: from `length` of `key` to `element`, 1 or 2 of them
            result,         // `element or key`, what a function that can fail gives: its one result
        };
        constexpr uint32_t KIND_COUNT = static_cast<uint32_t>(kind_t::result) + 1;

        struct type_t
        {
            kind_t kind;
            uint32_t index;
            uint32_t length;
            uint32_t element; // a type of the table before this one
            uint32_t key;
        };

        // A field `a_<n>` of a struct, and one of a case's, by its type.
        struct structure_t
        {
            uint32_t first; // in `fields`
            uint32_t count;
            uint32_t gap;    // bytes no field names, past the first field
            uint32_t spare;  // and past the last
        };

        struct enumeration_t
        {
            kind_t integer;
            uint32_t first; // in `cases`, the values of `c_<n>`
            uint32_t count;
        };

        // ---- what a function does -----------------------------------------------------------------------------------

        // An expression, by its operation. What each gives is docs/language's word, and none traps: the chapters are
        // 03 for numbers, 08 for optionals, 09 for arrays and maps, 10 for strings and 15 for vectors.
        enum class node_t : uint32_t
        {
            literal = 0,  // a number, a bool, an enum's case by its place, a handle, or a text of the table's (`bits`)
            parameter,    // the parameter `bits`, whole
            field,        // field `bits` of the struct [0]
            part,         // part `bits` of the vector, the quaternion, the matrix or the fixed array [0]
            length,       // of the string, the array, the span, the fixed array or the map [0], an int
            element_or,   // the element [1] of the array, the span or the fixed array [0], or [2] where it has none
            entry_or,     // what the map [0] has for the key [1], or [2]
            value_or,     // what the optional [0] holds, or [1]
            sum,          // each of the ints of the array, the span or the fixed array [0] added to [1], wrapping
            opposite,     // `!`
            inverted,     // `~`
            add,          // of two floats, or of two float vectors; of two quaternions, as `subtract` is
            subtract,
            multiply,
            wrapping_add, // of two integers of one type
            wrapping_subtract,
            wrapping_multiply,
            bit_and,
            bit_or,
            bit_xor,
            least,        // `min`, of two integers
            most,         // `max`
            equal,        // `==`, of two values of any type
            less,         // `<`, of two integers or two floats
            both,         // `&&`
            either,       // `||`
            converted,    // the number [0] as `type`, which holds each value it may have
            joined,       // two strings
            chosen,       // `if [0] then [1] else [2]`
            made,         // a value of `type` by its parts: a struct's fields, a vector's or a fixed array's or an array's
                          // elements, a map's keys and values in turn, or what an optional holds
            standing,     // the type's default, and an optional with nothing in it
            handled,      // the handle that the int [0] numbers, which a script gets by the module's `maker` alone
            numbered,     // the int that numbers the handle [0], by its `reader`
            counted,      // how many calls and events of the module have written the host so far, an int (20, "Effects")
            called,       // what the script's function given as the parameter `bits` gives for [0], or for [0] and [1]
            settled,      // of a `T or E`: the failure [2] where [0] holds, else the value [1]; what a function gives alone
        };

        // The most parts one names; an array or a map has at most as many elements as fit.
        constexpr uint32_t PARTS_MOST = 6;

        struct expression_t
        {
            node_t node;
            uint32_t type;
            uint32_t count;
            uint32_t parts[PARTS_MOST]; // expressions before this one
            uint64_t bits;
        };

        enum class step_t : uint32_t
        {
            write = 0,     // `path` of the parameter written by `value`: the whole of it, or a field's or a part's
            write_element, // its element `at` written, where it has one: an array's, a span's, a fixed array's
            push,          // `value` put after an array's last
            insert,        // a map's entry of the key `at` written by `value`
            remove,        // a map's entry of the key `at` taken out, if it is there
            raise,         // the module's trap, where `value` holds
        };

        constexpr uint32_t PATH_MOST = 3;

        struct statement_t
        {
            step_t step;
            uint32_t parameter;
            uint32_t path[PATH_MOST]; // fields and parts, from the parameter in
            uint32_t path_count;
            uint32_t at;
            uint32_t value;
        };

        // How a parameter's type reaches the host's rows.
        enum class spelled_t : uint32_t
        {
            signature = 0, // the function's whole signature as text
            texts,         // a row for each, its type as text
            parts,         // a row for each, its type by its parts and the identities its module's types were given
        };

        // How what a function was lent by `&mutable` is written.
        enum class writing_t : uint32_t
        {
            whole = 0,  // `write` or `write_bytes`, all of it once the function has worked it out
            in_place,   // where it stands, for a type that holds no string, array or map; else whole
            by_element, // each element that changed, by `write_element`, for what has elements and as many as before
        };
        constexpr uint32_t WRITING_COUNT = static_cast<uint32_t>(writing_t::by_element) + 1;

        // What a run's calls wrote into what they were lent, by the way it was written and by its type's kind, a span
        // as its array: of an array or a fixed array the elements that came to be others, of anything else one a
        // write. A number can only be written whole.
        struct writings_t
        {
            uint32_t count[WRITING_COUNT][KIND_COUNT];
        };

        struct parameter_t
        {
            uint32_t type;
            parameter_mode_t mode;
            bool span; // of an array's elements: `type` is the array's, and the script lends one, or a fixed array
            writing_t writing;
            bool held; // read by `hold_argument`, or by the call that suits its type
        };

        constexpr uint32_t PARAMETERS_MOST = 5;
        constexpr uint32_t RESULTS_MOST = 3;

        // What a function of the table is to its module.
        enum class role_t : uint32_t
        {
            function = 0, // `game.f_<n>`
            method,       // of its first parameter's type, a handle by value or a struct by reference: `x.f_<n>()`
            getter,       // of the property `p_<n>`, the handle to its type
            setter,       // of the property that the function before it reads
            event,        // `emit game.f_<n>(...)`, which gives nothing and does nothing but be told
            raiser,       // `game.f_<n>()`, which raises the module's trap and does nothing else
            maker,        // `game.f_<n>(number)`, a handle by its number
            reader,       // `game.f_<n>(thing)`, its number again
        };

        struct function_t
        {
            role_t role;
            effect_t effect;
            bool raises; // it names the module's trap
            bool named;  // by the program: one that isn't is offered all the same, or left out (`offer`)
            bool apart;  // it has an effect of its own to see, how often the module was written, and so no twin
            spelled_t spelled;
            uint32_t parameter_count;
            parameter_t parameters[PARAMETERS_MOST];
            uint32_t result_count;
            uint32_t results[RESULTS_MOST]; // types
            uint32_t gives[RESULTS_MOST];   // expressions, read after the last statement
            uint32_t first;                 // in `statements`
            uint32_t count;
        };

        // A constant `C_<n>`, a value a constant may hold: no handle, and no array or map but the empty one.
        struct constant_t
        {
            uint32_t type;
            uint32_t value; // an expression with no parameter in it
            bool named;
        };

        // ---- the table ----------------------------------------------------------------------------------------------

        constexpr uint32_t TYPES_MOST = 96;
        constexpr uint32_t STRUCTURES_MOST = 4;
        constexpr uint32_t ENUMERATIONS_MOST = 3;
        constexpr uint32_t FIELDS_MOST = 20;
        constexpr uint32_t CASES_MOST = 15;
        constexpr uint32_t FUNCTIONS_MOST = 24;
        constexpr uint32_t CONSTANTS_MOST = 5;
        constexpr uint32_t EXPRESSIONS_MOST = 1024;
        constexpr uint32_t STATEMENTS_MOST = 96;
        constexpr uint32_t TEXTS_MOST = 24;
        constexpr uint32_t TEXT_MOST = 24; // a text's bytes, and a NUL after them

        struct table_t
        {
            uint32_t type_count;
            type_t types[TYPES_MOST];
            uint32_t structure_count;
            structure_t structures[STRUCTURES_MOST];
            bool structure_named[STRUCTURES_MOST];
            uint32_t enumeration_count;
            enumeration_t enumerations[ENUMERATIONS_MOST];
            uint32_t field_count;
            uint32_t fields[FIELDS_MOST];
            uint32_t case_count;
            int64_t cases[CASES_MOST];
            uint32_t function_count;
            function_t functions[FUNCTIONS_MOST];
            uint32_t constant_count;
            constant_t constants[CONSTANTS_MOST];
            uint32_t expression_count;
            expression_t expressions[EXPRESSIONS_MOST];
            uint32_t statement_count;
            statement_t statements[STATEMENTS_MOST];
            uint32_t text_count;
            char texts[TEXTS_MOST][TEXT_MOST];
            uint64_t order; // what the order of its rows is drawn by
        };

        // ---- offered ------------------------------------------------------------------------------------------------

        struct offered_t;

        // What a function of an offered module needs, its `function_data`.
        struct serving_t
        {
            const offered_t *offered;
            uint32_t function;
        };

        // A host with the table's module, and what its functions stand on. It stays where it is until it is destroyed.
        struct offered_t
        {
            const table_t *table;
            host_t *host;
            host_trap_t trap; // `game.stopped`
            host_type_t arrays[TYPES_MOST]; // of each array's and map's type, what its makers are given
            serving_t serving[FUNCTIONS_MOST];
        };

        // The table's module on a host of its own, its rows in the order `table->order` draws; without what the program
        // doesn't name, where `named_alone`. False when the host refused a row, whose words `host_errors` gives.
        [[nodiscard]] bool offer(const table_t *table, const allocator_t *allocator, bool named_alone, offered_t *offered);
        void destroy(offered_t *offered);

        // Every function of the module's, as its rows have it: `data` is its `serving_t` (serve.cpp).
        void serve(host_call_t *call, void *data);
        // A constant's value where a row reads it, a string's its text alone; how many bytes, 0 where it didn't fit.
        uint64_t constant_bytes(const table_t *table, const constant_t &constant, void *bytes, uint64_t room);

        constexpr uint32_t CONSTANT_BYTES_MOST = 1024;

        // What a type takes in the host's memory, as a C++ struct of its fields does.
        layout_t layout_of_type(const table_t *table, uint32_t type);
        uint32_t field_offset(const table_t *table, uint32_t structure, uint32_t field);
        // The parts a value of a type always has: a struct's fields, a fixed array's elements, a vector's and a
        // quaternion's components and a matrix's columns; 0 for any other.
        uint32_t part_count(const table_t *table, uint32_t type);
        uint32_t result_offset(const table_t *table, uint32_t type); // where what a `T or E` holds begins
        // Whether nothing in a type is a string, an array or a map, so its bytes are the whole of it.
        bool is_plain(const table_t *table, uint32_t type);
        // Whether it is numbers alone, a vector or a struct of those, whose elements a function may write where an
        // array has them.
        bool is_numbers(const table_t *table, uint32_t type);
        // A type as a script writes it, into `text` of `room` bytes, whole as the host's rows name it.
        constexpr uint32_t SPELLED_MOST = 160;
        void spell(const table_t *table, uint32_t type, char *text, uint32_t room);

        // ---- one run of a program -----------------------------------------------------------------------------------

        // The `user_data` of a run's context: how often a script wrote its host, and what it was told, each call that
        // happens exactly as written and each event with its arguments, in their order.
        struct run_t
        {
            const allocator_t *allocator;
            uint32_t written;
            char *told;
            uint32_t told_length;
            uint32_t told_room;
            bool refused; // the allocator had no room for more
            writings_t wrote;
        };

        void begin(run_t *run, const allocator_t *allocator); // with nothing written or told, whatever it held
        void destroy(run_t *run);
        bool same(const run_t *one, const run_t *other);
    } // namespace drawn_module
} // namespace pyco_script
