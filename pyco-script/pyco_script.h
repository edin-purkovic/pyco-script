#pragma once
// pyco_script.h - Pyco Script's public API: the one header a program that embeds Pyco Script includes. A program in C,
// or in a language that calls C, includes pyco_script_c.h, which has every plain function here under a C name.
//
// It holds the allocator interface through which every byte Pyco Script uses is allocated; what a host offers its
// scripts, modules of types, functions, constants, events and annotations; a compiler context that compiles a program
// from the host's files, with its diagnostics; the program, immutable and shared across threads, and what it declares;
// and an execution context, one thread's, that calls a program's functions, one at a time or over a host's arrays, and
// reads a trap back. Plain tables are under all of it, and typed lines of C++ over them (plans/007-boundary Y11).
// Everything else in the library is internal (pyco-script/src/internal.h), and nothing here depends on how the library
// was built: the public header holds no asserts and no build-dependent definitions, and no global or static mutable
// state stands behind it. A result that says how a call ended, a status, a found handle or an owned pointer, is
// [[nodiscard]]: dropping one is a bug in the host, which writes `(void)` where it means to.

#include <stdint.h>
#include <stddef.h>
#include <float.h>
#include <pyco_script_config.h> // by name, never by relative path: PYCO_SCRIPT_CONFIG_DIRECTORY decides which copy this is

namespace pyco_script
{
    using float32_t = float;
    using float64_t = double;

    // Pyco Script's float and float64 are IEEE 754 binary32 and binary64 (docs/language/03), and the VM computes them
    // with the host compiler's float and double. A compiler whose float types are anything else can't give the results
    // the specification promises, so it doesn't build Pyco Script.
    static_assert(FLT_RADIX == 2, "Pyco Script needs binary floating point");
    static_assert(FLT_MANT_DIG == 24 && sizeof(float32_t) == 4, "Pyco Script needs float to be IEEE 754 binary32");
    static_assert(DBL_MANT_DIG == 53 && sizeof(float64_t) == 8, "Pyco Script needs double to be IEEE 754 binary64");

    // ---- allocation ---------------------------------------------------------------------------------------------

    // How Pyco Script gets memory: a host passes one of these wherever Pyco Script asks for an allocator, and Pyco
    // Script never allocates any other way. A null `const allocator_t *` is the heap allocator below.
    //
    // The contract Pyco Script keeps: `size` is never 0; `alignment` is a power of two no larger than
    // MAXIMUM_ALIGNMENT; `reallocate` and `free` receive a block's size and alignment exactly as it was allocated (or
    // last reallocated); Pyco Script never frees 0 or frees a block twice; and an allocator is called from one thread
    // at a time unless the host makes it thread-safe. The contract an allocator keeps: a block aligned to at least
    // `alignment`, which a build with asserts on checks of every block, or 0 when it can't give one (Pyco Script then
    // fails the operation, changing nothing). `allocate` and `free` are required.
    struct allocator_t
    {
        void *(*allocate)(void *user_data, size_t size, size_t alignment);
        void *(*reallocate)(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment); // 0 = allocate, copy, free
        void (*free)(void *user_data, void *pointer, size_t size, size_t alignment);
        void *user_data;
    };

    // The C library's heap, honouring every alignment up to MAXIMUM_ALIGNMENT: the allocator a null pointer means.
    const allocator_t *heap_allocator();

    // A bump allocator over a host's buffer (W6), made for a call's run allocator: each block is taken from the
    // buffer's unused end, aligned as asked, and refused once the buffer can't hold it, so the buffer's size caps what
    // a call's values take (its strings, arrays, maps and interface values, and the scratch of its sorts, equality
    // walks and text forms), and a run past it traps with out_of_memory. A free gives nothing back; a reallocation of
    // the last block taken grows it in place while the buffer holds it. reset() frees every block at once, once
    // nothing made from the arena is in use: after the call it served has returned or trapped, since a call releases
    // every value it made, and copies a trap's message into the context's allocator. The arena is the host's to keep
    // in place while its allocator is in use, since the allocator points at it; one thread at a time, as any.
    struct arena_t
    {
        allocator_t allocator;
        uint8_t *buffer;
        size_t capacity; // the cap: the buffer's size in bytes
        size_t used;     // the bytes taken since the last reset, alignment's padding included
        size_t last;     // the offset of the last block taken, which a reallocation grows in place; SIZE_MAX none
    };

    // An arena over `capacity` bytes at `buffer`, which the host keeps alive and unchanged while the arena is used.
    void initialize(arena_t *arena, void *buffer, size_t capacity);
    // The allocator to pass to `call` (or any other place that takes one), valid while the arena stays in place.
    const allocator_t *allocator_of(arena_t *arena);
    void reset(arena_t *arena);

    // ---- text and values ----------------------------------------------------------------------------------------

    // Bytes held by whoever gives them, Pyco Script's text in UTF-8, with no terminator needed: a path, a file's text,
    // a name.
    struct text_t
    {
        const char *data;
        uint32_t length;
    };

    // The types of the values that cross the boundary: docs/language/03's scalars, 0 none.
    enum class value_type_t : uint32_t
    {
        none = 0,
        boolean,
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
    };

    // A value's own member of its type. The widest is the first, so one made from `{}` is 0 in every byte.
    union scalar_t
    {
        uint64_t uint64;
        bool boolean;
        int8_t int8;
        int16_t int16;
        int32_t int32;
        int64_t int64;
        uint8_t uint8;
        uint16_t uint16;
        uint32_t uint32;
        float32_t float32;
        float64_t float64;
    };

    // A value and its type, as `{.type = value_type_t::int32, .as = {.int32 = 5}}`.
    struct value_t
    {
        value_type_t type;
        scalar_t as;
    };

    // How a parameter is passed (docs/language/05, "Parameters"): by value, `&`, or `&mutable`.
    enum class parameter_mode_t : uint32_t
    {
        value = 0,
        reference,
        mutable_reference,
    };

    // A place in a program's source: its file's path, and the start's and the end's line and column, from 1, columns
    // counted in code points as diagnostics count them. All zero for none.
    struct position_t
    {
        text_t file;
        uint32_t line;
        uint32_t column;
        uint32_t end_line;
        uint32_t end_column;
    };

    // ---- types a script and its host share --------------------------------------------------------------------------

    // A script's int8 to uint64, float, float64 and bool are C++'s own. These are the others, each laid out as
    // docs/language/20's "Host layouts" says. C++'s `{}` is all zeros, and so is a script's default of each but the
    // quaternion and the matrices, whose default is the identity.
    struct vector2_t // vec2
    {
        float32_t x, y;
    };
    struct vector3_t // vec3
    {
        float32_t x, y, z;
    };
    struct vector4_t // vec4
    {
        float32_t x, y, z, w;
    };
    struct integer_vector2_t // ivec2
    {
        int32_t x, y;
    };
    struct integer_vector3_t // ivec3
    {
        int32_t x, y, z;
    };
    struct integer_vector4_t // ivec4
    {
        int32_t x, y, z, w;
    };
    struct quaternion_t // quat
    {
        float32_t x, y, z, w;
    };
    struct matrix3_t // mat3, its columns
    {
        vector3_t columns[3];
    };
    struct matrix4_t // mat4, its columns
    {
        vector4_t columns[4];
    };

    // `?T`: its value, and whether there is one. Where there is none, a script leaves `held` all zero. What a host
    // leaves there says nothing, but no string, array, map or interface's value may stand in it, or the value is
    // refused: `destroy` given `held` lets go of it.
    template <typename value> struct optional_t
    {
        value held;
        bool present;
    };

    // A `string`, a `[]T` and a `[K: V]` inside a struct: one opaque value each, which a host never makes or reads by
    // its bits. All zero bits, `{}`, are the empty one.
    struct string_t
    {
        void *_block;
    };
    template <typename element> struct array_t
    {
        void *_block;
    };
    template <typename key, typename value> struct map_t
    {
        void *_block;
    };

    // A string, an array, a map, or what else holds one, as a member of the host's own struct for a script's
    // (`has_layout`, below). The member holds its own, so it is written by `assign` and `copy` alone and given back by
    // `destroy`, or its whole struct is; it is read as the value it is. A struct that has one is not copied, moved or
    // assigned by C++, and is written with its fields' names all the same. All zero, `{}`, it is empty.
    template <typename type> class owned_t
    {
    public:
        owned_t() = default;
        owned_t(const owned_t &) = delete;
        owned_t &operator=(const owned_t &) = delete;
        // Its own, so that no struct with one passes for its bytes. It gives nothing back: C++ has no context to ask.
        ~owned_t()
        {
        }

        const type &value() const
        {
            return _value;
        }
        operator const type &() const
        {
            return _value;
        }

    private:
        type _value = {};
    };

    // `span[T]`, elements side by side that a function was lent for as long as a call: the first, how many, and the
    // bytes from one to the next, which are its size. It is a parameter's alone, never a field's.
    template <typename element> struct span_t
    {
        element *first;
        uint32_t count;
        uint32_t stride;
    };

    // `T or E`, one value: what a function that can fail gives, by what each is. It is a function's one result alone.
    template <typename value, typename failure> struct result_t
    {
        uint32_t tag; // 0 for `held`, 1 for `failed`
        union
        {
            value held;
            failure failed;
        };
    };

    // The several results of a C++ function, `return {.first = near, .second = count};`, two to four.
    template <typename... results> struct values_t;
    template <typename one, typename two> struct values_t<one, two>
    {
        one first;
        two second;
    };
    template <typename one, typename two, typename three> struct values_t<one, two, three>
    {
        one first;
        two second;
        three third;
    };
    template <typename one, typename two, typename three, typename four> struct values_t<one, two, three, four>
    {
        one first;
        two second;
        three third;
        four fourth;
    };

    // A host's own type that stands for one of the above, of the same size, alignment and layout:
    // `template <> struct pyco_script::stands_for<my_vector> { using type = pyco_script::vector3_t; };`
    template <typename own> struct stands_for;

    // A host's own struct for one a script declares, said once beside it: the script's name for it, and its fields. The
    // name leaves out its module's path, and is then the `mover` of whichever script is compiled, or has it, for one of
    // a module it imports: `shapes.box`.
    //
    //     template <> struct pyco_script::script_type<mover_t>
    //     {
    //         static constexpr const char *NAME = "mover";
    //         static bool has_layout(const layout_check_t &check)
    //         {
    //             return has_fields(check, {field("speed", &mover_t::speed), field("name", &mover_t::name)});
    //         }
    //     };
    //
    // It then stands in a signature, by itself or in what holds one, and `find_entry` holds its layout to the script's.
    template <typename own> struct script_type;

    struct program_t;
    struct reason_t;
    namespace typed
    {
        struct asked_t // the structs held to a program so far, each asked once; past the room for them, once more
        {
            const void *types[16];
            uint32_t count;
        };
    } // namespace typed
    // A program whose types a host's structs are held to, and who asked it of the struct in hand.
    struct layout_check_t
    {
        const program_t *program;
        reason_t *why;
        const void *_type;
        const layout_check_t *_outer;
        typed::asked_t *_asked;
    };

    // ---- offering things to scripts ---------------------------------------------------------------------------------

    // Everything a host offers its scripts (docs/language/20, "Host modules"), registered once and then only read: the
    // `add_*` functions below, one thread at a time, and then any number of compiles by any number of threads. A
    // program keeps what it needs of its host, so a host may be destroyed at any time but during a compile that was
    // given it.
    struct host_t;

    // A module of a host's, which a script imports by its path. The zero module is none, and nothing can be added to
    // it.
    struct module_t
    {
        host_t *_host;
        uint32_t _index; // 1 more than its place in the host's
    };

    // A host with no module yet; null when the allocator refused. What each `add_*` is given, names, rows and values,
    // is copied, so it need last only the call.
    [[nodiscard]] host_t *create_host(const allocator_t *allocator = nullptr);
    void destroy(host_t *host);
    // Whether everything was taken. False for a null host, once anything was refused, and once something was added
    // after a program was compiled with the host. A compile given a host that isn't valid ends `bad_host`.
    bool is_valid(const host_t *host);
    // What was refused, a line for each, with its declaration and the reason; empty when nothing was. The host's, valid
    // until its next `add_*`.
    text_t host_errors(const host_t *host);

    // Each `add_*` answers whether it was taken, so a host can stop at the first mistake. It may ignore the answer,
    // since `is_valid` and `host_errors` tell it all at the end; what was refused declares nothing.

    // The module `path`, `scene` or `physics.queries`. A refused one gives the zero module, whose own `add_*` calls
    // then say nothing more.
    module_t add_module(host_t *host, const char *path);

    // ---- the plain forms: rows any language can fill in ----

    // A type a script and its host share, in one of two ways. As text, the way a script writes it: `{.text = "vec3"}`,
    // `{.text = "?scene.level"}`, `{.text = "[4]scene.node"}`, with every other member zero. **One of the host's own is
    // named by its module's whole path:** `physics.shapes.layer`, where a script that imported `physics.shapes` writes
    // `shapes.layer`. Or by its parts, as the typed forms below give it: `form` with its element, or the identity its
    // own `add_*` was given. **A text is read as a signature reads what stands at its place:** `span[int]`,
    // `function(int) bool` and `int or scene.fault` are a parameter's or a result's row alone, as they are a
    // signature's.
    enum class shared_form_t : uint32_t
    {
        written = 0, // `text`
        declared,    // the type `identity` was given for; `text` is how its own language writes it, for a reason
        optional,    // of `element`
        fixed,       // `length` of `element`
        array,       // of `element`; a `text` its own language calls it by, or null, is what `type_spelled` finds it by
        map,         // from `element` to `value`, and the same
        span,        // of `element`: a parameter's alone, by `&` or `&mutable`
        result,      // `element or value`, what a success gives and what a failure does: a function's one result alone
        function,    // a function's type, whose parts `identity` names, a `function_type_t`: a parameter's alone, by value
    };

    struct shared_type_t
    {
        const char *text;
        shared_form_t form;
        uint32_t length;
        const void *identity;
        const shared_type_t *element;
        const shared_type_t *value;
    };

    // A field: its name, its type and the bytes from its struct's start. A `size` that isn't 0 is held to its type's,
    // so a field declared as one type over another of a different size is refused.
    struct field_row_t
    {
        const char *name;
        shared_type_t type;
        uint32_t offset;
        uint32_t size;
    };

    // A struct the host declares field by field; bytes no field names stay the host's own. `identity` is any address
    // that is this type's alone, by which `shared_form_t::declared` finds it, and `spelling` how its own language
    // writes the type, for a refusal's reason; each may be null, here and in the rows below.
    struct type_row_t
    {
        const char *name;
        uint32_t size;
        uint32_t alignment;
        const field_row_t *fields; // in any order
        uint32_t field_count;
        const void *identity;
        const char *spelling;
    };

    struct case_row_t
    {
        const char *name;
        uint64_t value; // its bits, a negative one's sign-extended
    };

    // An enum without payloads over an integer type. Its first case is a script's default.
    struct enum_row_t
    {
        const char *name;
        value_type_t integer;
        const case_row_t *cases;
        uint32_t case_count;
        const void *identity;
        const char *spelling;
    };

    // A handle: 64 bits that name something of the host's, which a script copies, compares and keeps and never reads.
    struct handle_row_t
    {
        const char *name;
        const void *identity;
        const char *spelling;
    };

    // A constant: its `value` as its type lies in memory, `size` bytes of it, and for a string its UTF-8 bytes.
    struct constant_row_t
    {
        const char *name;
        shared_type_t type;
        const void *value;
        uint64_t size;
    };

    bool add_type(module_t module, const type_row_t *type);
    bool add_enum(module_t module, const enum_row_t *enumeration);
    bool add_handle(module_t module, const handle_row_t *handle);
    bool add_constant(module_t module, const constant_row_t *constant);

    // ---- functions ----

    // What a function of the host's may do to it (20, "Effects"), which is the host's word: one that says less than
    // the function does makes a program's result depend on how it was optimized.
    enum class effect_t : uint32_t
    {
        writes = 0,      // may change the host: every call happens, in order
        reads,           // only looks at it: a call whose result nobody uses may be dropped
        pure,            // depends on its arguments alone: equal calls may be made once
        may_call_script, // may run script code before it returns
    };

    // A trap of the host's own, `scene.no_parent`, which its functions may raise: each names those it does. The zero
    // trap is none. It is known by its name alone, whole, so one made for a host serves every host that declares that
    // name, as one made anew for a reloaded script does.
    struct host_trap_t
    {
        uint64_t _name; // its hash
    };

    // The call in progress, for the function a script called: good until that function returns.
    struct host_call_t;

    struct parameter_row_t
    {
        const char *name; // for a diagnostic, or null
        shared_type_t type;
        parameter_mode_t mode;
        bool in_place; // the function writes what it is lent where it stands, so none that holds a string, an array or a map
    };

    // A function's type by its parts, a `shared_type_t`'s of the form `function`: its parameters, whose names say
    // nothing, and its results.
    struct function_type_t
    {
        const parameter_row_t *parameters;
        uint32_t parameter_count;
        const shared_type_t *results;
        uint32_t result_count;
    };

    // A function of the host's. Its signature is a text, a function's type as a script writes it with its parameters
    // named, `function(target scene.node, &mutable near span[scene.node]) (int, bool)`; or, where `signature` is null,
    // its parameters' and results' rows. `called` gets `function_data` as it stands here.
    struct function_row_t
    {
        const char *name;
        const char *signature;
        const parameter_row_t *parameters;
        uint32_t parameter_count;
        const shared_type_t *results;
        uint32_t result_count;
        void (*called)(host_call_t *call, void *function_data);
        void *function_data;
        effect_t effect;
        const host_trap_t *traps; // those it may raise, and no other
        uint32_t trap_count;
    };

    // What a script tells the host by `emit scene.left(node)` (20, "Events and emit"): its signature as a function's
    // row has it, but each parameter by value, none a span or a function, and no result. `received` is called at each
    // `emit`, in the order the script emits them, and reads its arguments while it runs, as any function of the host's
    // does: what it keeps of a string or an array it copies. It starts no entry and raises no trap. Null for a host
    // that doesn't listen: the script works out the arguments all the same.
    struct event_row_t
    {
        const char *name;
        const char *signature;
        const parameter_row_t *parameters;
        uint32_t parameter_count;
        void (*received)(host_call_t *call, void *function_data);
        void *function_data;
    };

    // Field syntax over two functions, on a handle: `get` takes the handle and gives the property's type, and `set`
    // takes both. Their own names are not read. A `set` that is all zero is none, and the property read-only.
    struct property_row_t
    {
        const char *name;
        function_row_t get;
        function_row_t set;
    };

    // A function the host will call: `update`, or a method, `mover.update`, its type the script's own. Its signature is
    // a text, `function(&mutable this main.mover, dt float) int`, or its parameters' and results' rows; a type the
    // script declares goes by its name, with the root module's path or without. With `any_results` it may give what it
    // does, and the signature names no result.
    struct entry_row_t
    {
        const char *name;
        const char *signature;
        const parameter_row_t *parameters;
        uint32_t parameter_count;
        const shared_type_t *results;
        uint32_t result_count;
        bool any_results;
        bool optional; // a program without it is right too
    };

    // An entry point the host expects of each program compiled with it (docs/language/20-the-host.md, "Entry points"):
    // one that is missing is an error of the script's, E2006, and one of another signature E2007, which says the one
    // expected. What it holds a script to is what `find` finds a function by. Refused as an `add_*` is.
    bool expect_entry(host_t *host, const entry_row_t *entry);

    // ---- annotations ----

    // What an annotation may stand on (19), as many as are named together.
    constexpr uint32_t ON_FUNCTION = 1;
    constexpr uint32_t ON_METHOD = 2;
    constexpr uint32_t ON_CONSTANT = 4;
    constexpr uint32_t ON_STRUCT = 8;
    constexpr uint32_t ON_ENUM = 16;
    constexpr uint32_t ON_CASE = 32;       // an enum's
    constexpr uint32_t ON_INTERFACE = 64;
    constexpr uint32_t ON_MEMBER = 128;    // an interface's
    constexpr uint32_t ON_TYPE = 256;      // another name of a type, or a distinct one
    constexpr uint32_t ON_FIELD = 512;     // a struct's, or a case's payload's
    constexpr uint32_t ON_PARAMETER = 1024;

    // A parameter of an annotation, as a field of the host's struct that holds one use's arguments. `left_out` is what
    // it holds where a script leaves it out, a value as a constant's is, a string's its text; null for one that a
    // script must give.
    struct annotation_parameter_row_t
    {
        const char *name;
        shared_type_t type;
        uint32_t offset;
        uint32_t size;
        const void *left_out;
        uint64_t left_out_size;
    };

    // An annotation, `@range(0.0, 20.0)`: its name without the `@`, which may be a word of the language, and its
    // parameters in the order a script gives them. Its types are the host's and the language's, each one a constant can
    // hold, with no map among them. `targets` are ON_*, 0 for all. The compiler holds every use to it.
    struct annotation_row_t
    {
        const char *name;
        uint32_t size; // the struct's, whose bytes no parameter names are the host's own
        uint32_t alignment;
        const annotation_parameter_row_t *parameters;
        uint32_t parameter_count;
        uint32_t targets;
        bool repeatable;
    };
    bool add_annotation(host_t *host, const annotation_row_t *annotation);

    // Every function of the root module that carries the annotation is an entry point of this signature (20): one that
    // isn't is an error of the script's, E2007. `entry` has no name of its own, and is never missing.
    bool expect_annotated(host_t *host, const char *annotation, const entry_row_t *entry);

    // ---- a module's functions ----

    bool add_function(module_t module, const function_row_t *function);
    // A method of its first parameter's type: a handle, taken by value, or a struct the host declared.
    bool add_method(module_t module, const function_row_t *method);
    bool add_property(module_t module, const property_row_t *property);
    bool add_event(module_t module, const event_row_t *event);
    host_trap_t add_trap(module_t module, const char *name);

    // A type of the host's, its own or one made of others, by which a function makes an array or a map while a script
    // calls it: asked for once, here. It too is known by its name alone, `[]scene.node`, so it serves every host that
    // declares that name, with this one gone too. The zero type is none, a refused one's.
    struct host_type_t
    {
        uint64_t _name; // its hash
    };
    host_type_t type_of(host_t *host, const shared_type_t *type);

    // ---- the same, from C++'s own types ----

    // Each of these fills in a plain row above from a C++ type and gives it to the plain form, so nothing gets past its
    // rules. A type is known again by its own `add_type`, `add_enum` or `add_handle`: a field or a constant of it is of
    // that type for a script. These need no declaration: `bool`, C++'s integers and floats, each by its size, the types
    // above that a script shares, a C array, and a type that stands for one of them.

    // How the typed forms read a C++ type. No host names anything here.
    namespace typed
    {
        template <typename type> constexpr const char *decorated()
        {
#if defined(_MSC_VER) && !defined(__clang__)
            return __FUNCSIG__;
#else
            return __PRETTY_FUNCTION__;
#endif
        }

        constexpr uint32_t length_of(const char *text)
        {
            uint32_t length = 0;
            while (text[length] != 0)
            {
                length++;
            }
            return length;
        }

        // Where `double` stands in its own decorated name, as every type does in its.
        constexpr uint32_t name_start()
        {
            const char *text = decorated<double>();
            const char *name = "double";
            uint32_t start = 0;
            for (uint32_t at = 0; text[at] != 0; at++)
            {
                uint32_t same = 0;
                while (same < 6 && text[at + same] == name[same])
                {
                    same++;
                }
                start = same == 6 ? at : start;
            }
            return start;
        }

        constexpr uint32_t NAME_START = name_start();
        constexpr uint32_t NAME_AROUND = length_of(decorated<double>()) - 6;

        // A type's name as the compiler writes it, at an address that is the type's alone in one library: what it is
        // known by, and what a refusal calls it. (A script's name for it would not do for the first, nor would the
        // compiler's: two files may each have a type of their own of one name.)
        template <typename type> struct spelling_t
        {
            char text[length_of(decorated<type>()) - NAME_AROUND + 1];

            constexpr spelling_t() : text{}
            {
                const char *whole = decorated<type>();
                for (uint32_t at = 0; at + 1 < sizeof(text); at++)
                {
                    text[at] = whole[NAME_START + at];
                }
            }
        };
        template <typename type> inline constexpr spelling_t<type> SPELLING = {};

        template <typename own> concept stands = requires { typename stands_for<own>::type; };
        template <typename own> concept scripted = requires { script_type<own>::NAME; };

        // A C++ type as the plain forms name it: one an `add_*` declared, unless it is one of those below.
        template <typename type> struct shared_t
        {
            static constexpr shared_type_t TYPE = {.text = SPELLING<type>.text, .form = shared_form_t::declared, .length = 0, .identity = &SPELLING<type>, .element = nullptr, .value = nullptr};
        };
        template <typename type> struct shared_t<const type> : shared_t<type>
        {
        };
        template <stands own> struct shared_t<own> : shared_t<typename stands_for<own>::type>
        {
            using type = typename stands_for<own>::type;
            static_assert(sizeof(own) == sizeof(type) && alignof(own) == alignof(type), "a type that stands for one of Pyco Script's has its size and its alignment");
            static_assert(__is_trivially_copyable(own), "a type that stands for one of Pyco Script's is copied by its bytes");
        };

        constexpr shared_type_t written(const char *text)
        {
            return {.text = text, .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
        }

        template <scripted own> struct shared_t<own>
        {
            static constexpr shared_type_t TYPE = written(script_type<own>::NAME);
        };

        // An integer of C++'s, by its size and its sign, whichever it is.
        template <typename type> constexpr value_type_t integer()
        {
            constexpr bool SIGNED = static_cast<type>(-1) < static_cast<type>(1);
            return sizeof(type) == 1   ? (SIGNED ? value_type_t::int8 : value_type_t::uint8)
                   : sizeof(type) == 2 ? (SIGNED ? value_type_t::int16 : value_type_t::uint16)
                   : sizeof(type) == 4 ? (SIGNED ? value_type_t::int32 : value_type_t::uint32)
                                       : (SIGNED ? value_type_t::int64 : value_type_t::uint64);
        }
        template <typename type> constexpr shared_type_t written_integer()
        {
            constexpr value_type_t KIND = integer<type>();
            return written(KIND == value_type_t::int8     ? "int8"
                           : KIND == value_type_t::int16  ? "int16"
                           : KIND == value_type_t::int32  ? "int"
                           : KIND == value_type_t::int64  ? "int64"
                           : KIND == value_type_t::uint8  ? "uint8"
                           : KIND == value_type_t::uint16 ? "uint16"
                           : KIND == value_type_t::uint32 ? "uint32"
                                                          : "uint64");
        }
        template <> struct shared_t<bool>
        {
            static constexpr shared_type_t TYPE = written("bool");
        };
        template <> struct shared_t<signed char>
        {
            static constexpr shared_type_t TYPE = written_integer<signed char>();
        };
        template <> struct shared_t<short>
        {
            static constexpr shared_type_t TYPE = written_integer<short>();
        };
        template <> struct shared_t<int>
        {
            static constexpr shared_type_t TYPE = written_integer<int>();
        };
        template <> struct shared_t<long>
        {
            static constexpr shared_type_t TYPE = written_integer<long>();
        };
        template <> struct shared_t<long long>
        {
            static constexpr shared_type_t TYPE = written_integer<long long>();
        };
        template <> struct shared_t<unsigned char>
        {
            static constexpr shared_type_t TYPE = written_integer<unsigned char>();
        };
        template <> struct shared_t<unsigned short>
        {
            static constexpr shared_type_t TYPE = written_integer<unsigned short>();
        };
        template <> struct shared_t<unsigned int>
        {
            static constexpr shared_type_t TYPE = written_integer<unsigned int>();
        };
        template <> struct shared_t<unsigned long>
        {
            static constexpr shared_type_t TYPE = written_integer<unsigned long>();
        };
        template <> struct shared_t<unsigned long long>
        {
            static constexpr shared_type_t TYPE = written_integer<unsigned long long>();
        };
        template <> struct shared_t<float32_t>
        {
            static constexpr shared_type_t TYPE = written("float");
        };
        template <> struct shared_t<float64_t>
        {
            static constexpr shared_type_t TYPE = written("float64");
        };
        template <> struct shared_t<string_t>
        {
            static constexpr shared_type_t TYPE = written("string");
        };
        template <> struct shared_t<vector2_t>
        {
            static constexpr shared_type_t TYPE = written("vec2");
        };
        template <> struct shared_t<vector3_t>
        {
            static constexpr shared_type_t TYPE = written("vec3");
        };
        template <> struct shared_t<vector4_t>
        {
            static constexpr shared_type_t TYPE = written("vec4");
        };
        template <> struct shared_t<integer_vector2_t>
        {
            static constexpr shared_type_t TYPE = written("ivec2");
        };
        template <> struct shared_t<integer_vector3_t>
        {
            static constexpr shared_type_t TYPE = written("ivec3");
        };
        template <> struct shared_t<integer_vector4_t>
        {
            static constexpr shared_type_t TYPE = written("ivec4");
        };
        template <> struct shared_t<quaternion_t>
        {
            static constexpr shared_type_t TYPE = written("quat");
        };
        template <> struct shared_t<matrix3_t>
        {
            static constexpr shared_type_t TYPE = written("mat3");
        };
        template <> struct shared_t<matrix4_t>
        {
            static constexpr shared_type_t TYPE = written("mat4");
        };
        template <typename type> struct shared_t<owned_t<type>> : shared_t<type>
        {
        };
        template <typename value> struct shared_t<optional_t<value>>
        {
            static constexpr shared_type_t TYPE = {.text = nullptr, .form = shared_form_t::optional, .length = 0, .identity = nullptr, .element = &shared_t<value>::TYPE, .value = nullptr};
        };
        template <typename element, size_t count> struct shared_t<element[count]>
        {
            static_assert(count <= UINT32_MAX, "an array shorter than 2^32");
            static constexpr shared_type_t TYPE = {.text = nullptr, .form = shared_form_t::fixed, .length = static_cast<uint32_t>(count), .identity = nullptr, .element = &shared_t<element>::TYPE, .value = nullptr};
        };
        template <typename element, size_t count> struct shared_t<const element[count]> : shared_t<element[count]>
        {
        };
        template <typename element> struct shared_t<array_t<element>>
        {
            static constexpr shared_type_t TYPE = {.text = SPELLING<array_t<element>>.text, .form = shared_form_t::array, .length = 0, .identity = nullptr, .element = &shared_t<element>::TYPE, .value = nullptr};
        };
        template <typename key, typename value> struct shared_t<map_t<key, value>>
        {
            static constexpr shared_type_t TYPE = {.text = SPELLING<map_t<key, value>>.text, .form = shared_form_t::map, .length = 0, .identity = nullptr, .element = &shared_t<key>::TYPE, .value = &shared_t<value>::TYPE};
        };
        template <typename value, typename failure> struct shared_t<result_t<value, failure>>
        {
            static constexpr shared_type_t TYPE = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &shared_t<value>::TYPE, .value = &shared_t<failure>::TYPE};
        };

        template <typename first, typename second> struct same_t
        {
            static constexpr bool SAME = false;
        };
        template <typename first> struct same_t<first, first>
        {
            static constexpr bool SAME = true;
        };

        // Whether each struct a type has in it that stands for a script's lies as the script's does, one inside itself
        // asked once.
        template <typename type> struct parts_t
        {
            static bool held(const layout_check_t &)
            {
                return true;
            }
        };
        template <typename type> struct parts_t<const type> : parts_t<type>
        {
        };
        template <scripted own> struct parts_t<own>
        {
            static bool held(const layout_check_t &check)
            {
                bool asked = false;
                for (const layout_check_t *outer = &check; outer != nullptr && !asked; outer = outer->_outer)
                {
                    asked = outer->_type == &SPELLING<own>;
                }
                for (uint32_t index = 0; index < check._asked->count && !asked; index++)
                {
                    asked = check._asked->types[index] == &SPELLING<own>;
                }
                if (!asked && check._asked->count < sizeof(check._asked->types) / sizeof(check._asked->types[0]))
                {
                    check._asked->types[check._asked->count++] = &SPELLING<own>;
                }
                return asked || script_type<own>::has_layout({.program = check.program, .why = check.why, ._type = &SPELLING<own>, ._outer = &check, ._asked = check._asked});
            }
        };
        template <typename first, typename second> struct both_t
        {
            static bool held(const layout_check_t &check)
            {
                return parts_t<first>::held(check) && parts_t<second>::held(check);
            }
        };
        template <typename type> struct parts_t<owned_t<type>> : parts_t<type>
        {
        };
        template <typename value> struct parts_t<optional_t<value>> : parts_t<value>
        {
        };
        template <typename element, size_t count> struct parts_t<element[count]> : parts_t<element>
        {
        };
        template <typename element, size_t count> struct parts_t<const element[count]> : parts_t<element>
        {
        };
        template <typename element> struct parts_t<array_t<element>> : parts_t<element>
        {
        };
        template <typename element> struct parts_t<span_t<element>> : parts_t<element>
        {
        };
        template <typename key, typename value> struct parts_t<map_t<key, value>> : both_t<key, value>
        {
        };
        template <typename value, typename failure> struct parts_t<result_t<value, failure>> : both_t<value, failure>
        {
        };

        // What a type stands for, itself where nothing says so.
        template <typename type> struct stood_for_t
        {
            using plain = type;
        };
        template <stands own> struct stood_for_t<own>
        {
            using plain = typename stands_for<own>::type;
        };

        // Zero bytes to work out a member's place over: no object is made, since a type may have no default
        // constructor, and nothing is read or written.
        template <typename type> struct room_t
        {
            alignas(type) unsigned char bytes[sizeof(type)];
        };
        template <typename type> inline constexpr room_t<type> ROOM = {};

        template <typename type> uint32_t place_in(const void *member)
        {
            return static_cast<uint32_t>(static_cast<const unsigned char *>(member) - ROOM<type>.bytes);
        }
    } // namespace typed

    // A field of `type`, as `field` below makes one.
    template <typename type> struct field_t
    {
        const char *name;
        uint32_t offset;
        uint32_t size;
        const shared_type_t *_type;
        bool (*_held)(const layout_check_t &check); // whether what it has of a script's lies as the script's

        // A base's field is one of every struct that inherits it.
        template <typename derived> operator field_t<derived>() const
        {
            const type *base = reinterpret_cast<const derived *>(typed::ROOM<derived>.bytes);
            return {.name = name, .offset = offset + typed::place_in<derived>(base), .size = size, ._type = _type, ._held = _held};
        }
    };

    // `field("velocity", &particle_t::velocity)`: a field by the name scripts will use, its type and its place its
    // member's.
    template <typename type, typename member> field_t<type> field(const char *name, member type::*place)
    {
        const type *in = reinterpret_cast<const type *>(typed::ROOM<type>.bytes);
        return {.name = name, .offset = typed::place_in<type>(__builtin_addressof(in->*place)), .size = static_cast<uint32_t>(sizeof(member)), ._type = &typed::shared_t<member>::TYPE, ._held = typed::parts_t<member>::held};
    }

    template <typename type> struct case_t
    {
        const char *name;
        type value;
    };

    // A struct of the host's, by the fields it lets scripts see:
    // `add_type(scene, "particle", {field("position", &particle_t::position), field("velocity",
    // &particle_t::velocity)});` One that lists a base's fields names itself, `add_type<derived_t>(...)`.
    template <typename type, uint32_t count> bool add_type(module_t module, const char *name, const field_t<type> (&fields)[count])
    {
        static_assert(__is_trivially_copyable(type), "a script copies a host's struct by its bytes, so its copy constructor, its assignment and its destructor are the compiler's: write them `= default`, or leave them out");
        static_assert(sizeof(type) <= UINT32_MAX, "a struct below 2^32 bytes");
        field_row_t rows[count];
        for (uint32_t index = 0; index < count; index++)
        {
            rows[index] = {.name = fields[index].name, .type = *fields[index]._type, .offset = fields[index].offset, .size = fields[index].size};
        }
        const type_row_t row = {.name = name, .size = static_cast<uint32_t>(sizeof(type)), .alignment = static_cast<uint32_t>(alignof(type)), .fields = rows, .field_count = count, .identity = &typed::SPELLING<type>, .spelling = typed::SPELLING<type>.text};
        return add_type(module, &row);
    }

    // ---- annotations, by a struct of the host's ----

    // A parameter of an annotation: a field that a script must give, or one that it may leave out.
    template <typename type> struct annotation_parameter_t
    {
        field_t<type> place;
        bool optional;
        const char *text; // what a string holds then

        template <typename base> annotation_parameter_t(const field_t<base> &field) : place(field), optional(false), text(nullptr)
        {
        }
        annotation_parameter_t(const field_t<type> &field, bool, const char *left_out) : place(field), optional(true), text(left_out)
        {
        }
    };

    // `optional_field("high", &range_t::high)`: one that a script may leave out. It then holds what a `range_t{}` does,
    // and a string what is given here, `optional_field("text", &note_t::text, "none")`, or nothing.
    template <typename type, typename member> annotation_parameter_t<type> optional_field(const char *name, member type::*place)
    {
        return {field(name, place), true, nullptr};
    }
    template <typename type> annotation_parameter_t<type> optional_field(const char *name, string_t type::*place, const char *text)
    {
        return {field(name, place), true, text};
    }

    struct annotation_options_t
    {
        uint32_t targets; // ON_*, 0 for all
        bool repeatable;
    };

    // `add_annotation<range_t>(host, "range", {field("low", &range_t::low), optional_field("high", &range_t::high)},
    // {.targets = ON_FIELD | ON_PARAMETER, .repeatable = false});`, its parameters in the order a script gives them.
    template <typename type, uint32_t count> bool add_annotation(host_t *host, const char *name, const annotation_parameter_t<type> (&parameters)[count], const annotation_options_t &options = {})
    {
        static_assert(__is_trivially_copyable(type), "a script's values are copied by their bytes, so this type's copy constructor, its assignment and its destructor are the compiler's");
        const type made{};
        annotation_parameter_row_t rows[count];
        for (uint32_t index = 0; index < count; index++)
        {
            const annotation_parameter_t<type> &given = parameters[index];
            const bool string = given.place._type == &typed::shared_t<string_t>::TYPE;
            const char *const text = given.text != nullptr ? given.text : "";
            const void *const held = reinterpret_cast<const unsigned char *>(__builtin_addressof(made)) + given.place.offset;
            rows[index] = {.name = given.place.name,
                           .type = *given.place._type,
                           .offset = given.place.offset,
                           .size = given.place.size,
                           .left_out = !given.optional ? nullptr : string ? text : held,
                           .left_out_size = !given.optional ? 0 : string ? __builtin_strlen(text) : given.place.size};
        }
        const annotation_row_t row = {.name = name, .size = static_cast<uint32_t>(sizeof(type)), .alignment = static_cast<uint32_t>(alignof(type)), .parameters = rows, .parameter_count = count, .targets = options.targets, .repeatable = options.repeatable};
        return add_annotation(host, &row);
    }
    // One with no parameter, a mark: `add_annotation(host, "on_hit", {.targets = ON_FUNCTION, .repeatable = false});`
    inline bool add_annotation(host_t *host, const char *name, const annotation_options_t &options = {})
    {
        const annotation_row_t row = {.name = name, .size = 0, .alignment = 0, .parameters = nullptr, .parameter_count = 0, .targets = options.targets, .repeatable = options.repeatable};
        return add_annotation(host, &row);
    }

    // An enum of the host's: `add_enum<level_t>(scene, "level", {{"low", level_t::low}, {"high", level_t::high}});`
    template <typename type, uint32_t count> bool add_enum(module_t module, const char *name, const case_t<type> (&cases)[count])
    {
        static_assert(__is_enum(type), "add_enum takes an `enum` or an `enum class`");
        using integer = __underlying_type(type);
        case_row_t rows[count];
        for (uint32_t index = 0; index < count; index++)
        {
            rows[index] = {.name = cases[index].name, .value = static_cast<uint64_t>(static_cast<integer>(cases[index].value))};
        }
        constexpr value_type_t KIND = typed::same_t<integer, bool>::SAME ? value_type_t::boolean : typed::integer<integer>();
        const enum_row_t row = {.name = name, .integer = KIND, .cases = rows, .case_count = count, .identity = &typed::SPELLING<type>, .spelling = typed::SPELLING<type>.text};
        return add_enum(module, &row);
    }

    // A handle, by the type the host passes it as, a struct that holds one `uint64_t`:
    // `add_handle<node_t>(scene, "node");`
    template <typename type> bool add_handle(module_t module, const char *name)
    {
        static_assert(sizeof(type) == 8 && alignof(type) == 8 && __is_trivially_copyable(type) && (__is_class(type) || __is_enum(type)), "a handle is a type of its own that holds one uint64_t: `struct node_t { uint64_t id; };`");
        const handle_row_t row = {.name = name, .identity = &typed::SPELLING<type>, .spelling = typed::SPELLING<type>.text};
        return add_handle(module, &row);
    }

    // A constant, of its value's type: `add_constant(scene, "GRAVITY", -9.81f);`. A string is a `const char *` that
    // ends at its zero byte, or a text_t of any bytes.
    inline bool add_constant(module_t module, const char *name, const text_t &text)
    {
        const constant_row_t row = {.name = name, .type = typed::shared_t<string_t>::TYPE, .value = text.data, .size = text.length};
        return add_constant(module, &row);
    }
    template <typename value> bool add_constant(module_t module, const char *name, const value &constant)
    {
        if constexpr (typed::same_t<value, const char *>::SAME || typed::same_t<value, char *>::SAME)
        {
            const constant_row_t row = {.name = name, .type = typed::shared_t<string_t>::TYPE, .value = constant, .size = constant != nullptr ? __builtin_strlen(constant) : 1};
            return add_constant(module, &row);
        }
        else
        {
            static_assert(!typed::same_t<typename typed::stood_for_t<value>::plain, string_t>::SAME, "a constant that is a string is given as text, a `const char *` or a text_t");
            const constant_row_t row = {.name = name, .type = typed::shared_t<value>::TYPE, .value = __builtin_addressof(constant), .size = sizeof(value)};
            return add_constant(module, &row);
        }
    }
    // A string in quotes, or an array of characters, which ends at its first zero byte, or with the array when it has
    // none.
    template <uint32_t count> bool add_constant(module_t module, const char *name, const char (&text)[count])
    {
        uint32_t length = 0;
        while (length < count && text[length] != 0)
        {
            length++;
        }
        return add_constant(module, name, text_t{.data = text, .length = length});
    }

    // ---- compiling ----------------------------------------------------------------------------------------------

    // Where a program's files come from, so Pyco Script assumes no file system (docs/language/17): the host lists a
    // directory and reads a file, each path from the program's root with `/` between its names. What they give must
    // stay unchanged until the compile returns; a program keeps its own copy of what it needs. The callbacks run in
    // Pyco Script's float environment, as the whole compile does (docs/language/20, "The float environment").
    struct source_files_t
    {
        void *user_data;
        // Calls `found(list, path)` for each `.pyco` file directly in `directory` ("gfx", or empty for the root), in
        // any order, and stops when it returns false, which it does when Pyco Script's allocator refused. A directory
        // that does not exist has none. False when `found` was refused.
        bool (*list)(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path));
        // A listed file's text; false when it can't be read.
        bool (*read)(void *user_data, text_t path, text_t *text);
    };

    struct compiler_options_t
    {
        const allocator_t *allocator; // 0 = the heap
    };

    struct compile_options_t
    {
        text_t root; // the root module's file, as "main.pyco"
        source_files_t files;
        bool unoptimized;        // the passes left out: Pyco Script compiles to optimized bytecode unless a test asks
        bool without_debug_info; // no source positions, so a trap gives its function and offset alone
        // Nothing of what the program declares ("what a program declares", below), which is a sixth to a third of a
        // program: every count is 0, and a value can't be carried to it or from it (`copy_across`).
        bool without_declarations;
        // What each part of the program's code costs kept beside it, up to a fifth more memory, so its entries may have
        // a work budget (`call_options_t`): without it one that has is `mismatched`.
        bool work_budgets;
        bool warnings_as_errors; // a warning keeps its code and becomes an error
        // A test mode, as `unoptimized` is: compile-time evaluation's step limit, 0 for the language's (18). A host
        // that sets it compiles outside the language; the tests lower it so a case that passes the limit stays quick.
        uint64_t compile_time_steps;
        // What the program may import beside its own modules; null for nothing. The first compile given a host closes
        // it: anything added to it after that is refused, and makes it one that isn't valid.
        host_t *host;
    };

    enum class compiled_t : uint32_t
    {
        none = 0,
        compiled,    // `*program` holds the program, which the host destroys
        failed,      // the diagnostics hold an error
        unsupported, // the program uses a construct beyond this version's subset, which unsupported_feature names
        refused,     // the allocator refused, which is no fault of the source; it lists no diagnostics
        faulted,     // Pyco Script broke one of its own rules, which fault() says: a bug to report
        bad_host,    // `options.host` isn't valid: host_errors says why, and no source was read
    };

    enum class severity_t : uint32_t
    {
        none = 0,
        error,
        warning,
    };

    // One diagnostic of the last compile; its texts are the compiler's until its next compile.
    struct diagnostic_t
    {
        text_t code; // "E0201"
        severity_t severity;
        position_t position;
        text_t message;
    };

    struct compiler_t; // a compiler context, one thread's at a time (D8)
    struct program_t;  // a compiled program, immutable, shared by any number of threads and contexts

    // A compiler context from `options`' allocator; null when it refused. [[nodiscard]], as every result that says how
    // a call ended.
    [[nodiscard]] compiler_t *create_compiler(const compiler_options_t &options = {});
    // Destroys the compiler; the programs it compiled live on.
    void destroy(compiler_t *compiler);

    // Compiles the program whose root module is `options.root`, in Pyco Script's float environment whatever the
    // thread's (docs/language/20, "The float environment"), so its folding is bit-identical to a run. Its diagnostics
    // are the compiler's until its next compile; `*program` is set only when it compiled. [[nodiscard]]: a refusal, a
    // failure, a fault or an unsupported construct is seen only here.
    [[nodiscard]] compiled_t compile(compiler_t *compiler, const compile_options_t &options, program_t **program);
    // `compile` of a program that is one text in memory (plans/003 09 R16): its one file is named `options.root`, or
    // "main.pyco" when that is empty, and `options.files` is unused, so an import of any other module is E1702. The
    // text stays unchanged until it returns; the program keeps its own copy of what it needs. [[nodiscard]], as
    // compile.
    [[nodiscard]] compiled_t compile_text(compiler_t *compiler, text_t text, const compile_options_t &options, program_t **program);

    // The last compile's diagnostics; none when it was refused, whatever it had reported by then.
    uint32_t diagnostic_count(const compiler_t *compiler);
    // The diagnostic at `index`, in the list's order; all zero at an index past diagnostic_count.
    diagnostic_t diagnostic(const compiler_t *compiler, uint32_t index);
    // The last compile's diagnostics for people, with their source lines, labels, notes and fixes, or as JSON in
    // docs/language/README's shape. The compiler's until its next compile; empty when the allocator refused.
    text_t diagnostics_text(compiler_t *compiler);
    text_t diagnostics_json(compiler_t *compiler);
    // What the last compile found unsupported, or broke of its own rules; empty for none.
    text_t unsupported_feature(const compiler_t *compiler);
    text_t fault(const compiler_t *compiler);

    // Destroys a program no context is running. What a context still holds of it stays good: the results of its last
    // entry, and its trap's report. So the program's allocator gets its memory back when the last of those is gone,
    // maybe later than this and on that context's thread; `release_results` lets go of them now.
    void destroy(program_t *program);

    // ---- calling ------------------------------------------------------------------------------------------------

    // A function of a program, found once by name and called as often as a host likes while the program lives; or one
    // that a script gave a function of the host's (`argument_function`), good until that has returned, on its context
    // alone. A zero handle is none.
    struct function_t
    {
        const void *_of; // the program it was found in, or the context whose call gave it
        uint32_t _index; // among those a host can call; or the parameter that it is, and the call's number past 32 bits
        uint32_t _call;  // 0 for one that was found; else the call's number
    };

    // Why a function wasn't found, or a value not made, in its caller's memory: one sentence, cut at a whole character
    // where it is longer. Its text is `length` bytes, 507 at most, and a NUL after them; `length` is 0 where nothing
    // went wrong.
    struct reason_t
    {
        uint32_t length;
        char text[508];
    };

    // The function `name` a host can call, any function of the root module's and any method of its types, exported or
    // not (docs/language/20, "Entry points"), when `signature` is its own: a text as a script writes it, each
    // parameter's name before its type, `function(&mutable this main.mover, dt float) int`. A type of a script's is
    // written with its module's path; the root module's own with it or without. A zero handle for any other, with the
    // reason in `*why`, so a call is never made with the wrong types. No generic function's instance is found, no async
    // one, and none that takes a function value. It reads the program and writes `*why` alone, so any number of threads
    // may ask at once. [[nodiscard]]: the handle is the only answer.
    [[nodiscard]] function_t find(const program_t *program, const char *name, const char *signature, reason_t *why = nullptr);
    // The same by the row a host expects it by (`expect_entry`), a declared type by what its own language calls it.
    [[nodiscard]] function_t find(const program_t *program, const entry_row_t *entry, reason_t *why = nullptr);

    struct context_options_t
    {
        const allocator_t *allocator; // 0 = the heap
        uint32_t recursion_limit;     // how deeply calls nest, the entry one level: 0 = pyco_script_config.h's VM_RECURSION_LIMIT
        uint64_t step_budget;         // 0 = none: an entry runs until it returns, traps or is interrupted
        uint64_t work_budget;         // 0 = none: an entry's work isn't counted; one of `call_options_t`'s for the others
        uint32_t register_capacity;   // the first registers: 0 = VM_REGISTER_CAPACITY; one that holds all the limit lets a run use never grows
        void *user_data;              // the host's own, which `user_data` gives each of its functions a script calls
        // What the maps of the context's entries place their keys under. Nothing a script sees turns on it but the work
        // a lookup takes: a program that knows it can choose keys that all fall on one place. So a host that runs
        // scripts it doesn't trust sets a random one. A map keeps the seed it was made under, in any context, and a
        // constant's was made under 0.
        uint64_t hash_seed;
    };

    struct context_t; // an execution context, one thread's (D8)

    // An execution context; null when its allocator refused. [[nodiscard]], as create_compiler.
    [[nodiscard]] context_t *create_context(const context_options_t &options = {});
    void destroy(context_t *context);
    // The limits of the context's next entries, 0 their defaults as in context_options_t: asked for by a function of
    // the host's while an entry runs, the next the host itself starts, never the one that runs nor one inside it.
    void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget, uint64_t work_budget);
    // The one function a context takes from another thread: its running entry, and each it stands inside, or its next
    // traps with budget_exhausted at its next step or call (docs/language/05, "Limits the host sets").
    void interrupt(context_t *context);

    enum class call_status_t : uint32_t
    {
        none = 0,
        returned,   // each result stands at its address
        trapped,    // trap() says which and where, with the call stack
        mismatched, // the handle, or a value isn't what the function takes: nothing ran, or of a batch the elements before
                    // the one that holds it (`elements_done`), and trap_message() says why
        broken_promise, // a function of the host's did what its declaration doesn't allow: trap() says where, trap_message() what
        busy,           // a function of the host's that isn't `may_call_script` called this while an entry of the context
                        // ran: nothing ran, and that entry ends `broken_promise`
    };

    // What an entry takes and gives, by its address: one for each of its parameters and then one for each of its
    // results, in the order its signature has them. An address is at its type's alignment; a `&mutable` parameter's and
    // a result's is where the entry writes.
    enum class argument_kind_t : uint32_t
    {
        value = 0, // as its type lies in memory: a `float32_t`, a `vector3_t`, a struct; for a span, its `span_t`
        text,      // a `text_t`, where the parameter is a string by value or by `&`: the entry's own copy
        owned,     // a value of the host's own that holds its strings, arrays and maps itself, a state or an array it copied:
                   // what an entry is lent by `&mutable` it then writes where it stands (`call`)
    };

    struct argument_t
    {
        const void *address;
        uint32_t size; // the value's, or a `text_t`'s: held to the signature's, so a call never reads past what it was given
        argument_kind_t kind;
    };

    struct call_options_t
    {
        // Gives every value the call makes (W6), 0 the context's, or the other's for an entry inside another: its
        // strings, arrays, maps and interface values, and the scratch of its sorts, equality walks and text forms. It
        // gets each back by the time the call returns or traps, so a host may reset an arena (arena_t) after each call
        // instead. So an entry that leaves its host a string, an array or a map, as a result or in what it is lent by
        // `&mutable`, takes none and is `mismatched`. The context's stacks and its frames' memory stay the context's
        // allocator's, as does a trap's message.
        const allocator_t *run_allocator;
        // This entry's own, 0 the context's. An entry inside another given one is bounded by it alone, its steps not
        // counted in the other's; given none, it counts on in the other's and has what that one has left.
        uint64_t step_budget;
        // The same of its work, which bounds its time where steps bound its turns and its calls (docs/language/20, "How
        // much a script may do"): each instruction a unit, about the time of a plain one, and what a longer operation
        // costs as many more. Its program is one compiled with `work_budgets`. An entry inside one whose work is
        // counted is counted too, whatever it is given, so its program is such a one as well; and an entry that has no
        // work budget, nor stands in one that has, pays nothing for it.
        uint64_t work_budget;
    };

    // Calls `function` with `values`, `count` of them: one for each of its parameters and then one for each of its
    // results. The entry runs in Pyco Script's float environment whatever the thread's, which is the host's again when
    // it returns or traps, and counts one level and one step. [[nodiscard]]: a trap, among them budget_exhausted and
    // out_of_memory, or a mismatch is seen only here.
    //
    // Nothing runs where a value isn't what the signature has: of another size, at no address or one of no multiple of
    // its type's alignment, holding a byte its type has no value for, a text that is no UTF-8; or where something the
    // entry writes lies over anything else it is given but by value: of that the entry has a copy of its own.
    // The call answers `mismatched`, and trap_message() says which value and why.
    //
    // **A value that holds a string, an array, a map or an interface's value is its program's,** whose constants it may
    // name and whose types its blocks do: the program outlives it, but for what a context holds, which holds the
    // program too. An entry of another program is given a string as a `text` and the rest made anew. A string, an array
    // or a map that is itself an argument is refused there wherever it can be told; one that stands in another value,
    // by a build of the library with asserts alone.
    //
    // A struct, an array, a map or a string by value or by `&` stays the host's. By value the entry reads a copy of
    // its own, with a count of its own for each string, array and map in it, so the host may write its value over or
    // let it go while the entry runs; a large struct is given by `&`, which copies nothing. What is lent by `&` or
    // `&mutable` stays as it is until the entry has ended. **A result that holds a string, an array or a map is the
    // host's to read until the next entry on the context has ended,** for an entry inside another until the host's
    // function that started it returns; so it may be the next call's argument, and a host that keeps one longer copies
    // it. The context gives it back, and the host nothing.
    //
    // A `&mutable` value is written where it stands; after a trap it holds a value of its type and nothing more is
    // promised of it. One that holds a string, an array or a map, or a span of such elements, is one of two kinds:
    //
    //   - `value`, what a maker or an earlier entry gave, or was read out of it: the entry writes a copy the context
    //     keeps, and as it returns the host's bytes become that copy's. So what the script leaves there stands as a
    //     result does, and after a trap the host's bytes are as they were. The context's own hold is a second one, so
    //     a script that writes into a lent array, a string or a map copies it whole, once a call. An outermost entry
    //     refuses one the context doesn't hold.
    //   - `owned`, the host's own: written where it stands, and the host gives it back. What a script changes every
    //     frame is lent so. One that the context alone holds is refused. An element read out of an array or a map is
    //     the array's or the map's, and never the host's own until it is copied: one lent as the host's own all the
    //     same would be freed twice, and is refused by a build of the library with asserts alone.
    //
    // What the script lent by `&mutable` to the host's function that starts an entry is written where it stands, of
    // either kind. An entry inside another can't tell a `value` of the host's own from one the script gave it.
    //
    // A function of the host's that is `may_call_script` may call this for the context that runs it (`context_of`),
    // and the entry stands inside the one that called it (docs/language/20, "Nested entries"): on the same stack, so
    // under the same recursion limit, and at most VM_NESTED_ENTRIES deep, past which it traps with stack_overflow and
    // nothing ran. It may be lent what the script lent that function, and nothing else the entries outside it hold for
    // writing. Its trap is that function's to read with trap(), to handle or to raise as one of its own; what was read
    // is gone once the function returns, or starts another entry.
    [[nodiscard]] call_status_t call(context_t *context, function_t function, const argument_t *values, uint32_t count, const call_options_t &options = {});

    // ---- one function over many elements ---------------------------------------------------------------------------
    //
    // `run_batch` runs a function once for each of `count` elements of the host's own memory, in one entry: exactly a
    // loop of calls, element after element, at a fraction of their cost (docs/language/20, "Batches"). A value is one
    // of `call`'s with a stride: 0 for one that is the same for every element, and else the distance in bytes from one
    // element's to the next's, at least its type's size and a multiple of its alignment, so a field of an array of the
    // host's own structs is given by its address in the first and the struct's size. A result has a place for each.
    //
    // **Nothing the function writes meets a byte of anything else it is lent, in any two elements.** One given by value
    // from element to element counts as one by `&` there, though each element has a copy of its own, since a later
    // version runs several elements at once. A `&mutable` that is the same for every element is a sum: each finds what
    // the one before it left; where it holds a string, an array or a map it is lent as `owned`.
    //
    // A trap, or an element that holds a byte its type has no value for, ends the batch at that element: those before
    // it are done, and `elements_done` says how many, so a host may go on after it.
    //
    // A value from element to element may hold a string, an array, a map or an interface's value: a `&mutable` one is
    // lent as `owned`, and a result's are the host's to read until the next entry on the context has ended, as a call's
    // are. A parameter that is a `span` is the same for every element.
    struct batch_value_t
    {
        argument_t value; // of the first element
        uint32_t stride;
    };
    [[nodiscard]] call_status_t run_batch(context_t *context, function_t function, uint32_t count, const batch_value_t *values, uint32_t value_count, const call_options_t &options = {});
    // The same for values that each say how many elements they have, `SAME_FOR_ALL` for one that every element shares:
    // a batch of that many where they agree, `mismatched` where two don't. The typed `run_batch` below is made of it.
    constexpr uint32_t SAME_FOR_ALL = UINT32_MAX;
    struct counted_value_t
    {
        batch_value_t value;
        uint32_t count;
    };
    [[nodiscard]] call_status_t run_counted(context_t *context, function_t function, const counted_value_t *values, uint32_t value_count, const call_options_t &options = {});
    // How many elements of the last batch are done, however it ended; 0 after a `call`.
    uint32_t elements_done(const context_t *context);

    // What the last entry that the host itself started has cost, entries inside it with it but for one that had a
    // budget of its own; after a trap what it had cost by then. Asked by a function of the host's while an entry runs:
    // what that one has cost so far, in the counts it is held to. A host that sets a budget measures here what its
    // scripts need, and leaves room: a later version of Pyco Script may count work otherwise, and so may a program
    // compiled otherwise. What ended an entry is counted with it: the step that its budget refused, so that `steps`
    // reads one past the budget, or all of a refused `sort`'s, which are counted together.
    struct spent_t
    {
        uint64_t steps;
        uint64_t work;     // 0 where it wasn't counted
        bool work_counted; // the entry had a work budget, or stood in one that had
    };
    spent_t spent(const context_t *context);

    // Gives back now what the last entry's results and what the host made since hold, and its trap's report, for a host
    // that destroys a program with its allocator and keeps the context; the next entry does it otherwise.
    void release_results(context_t *context);

    // A string, an array or a map made for an entry of `program`, an argument or a part of one, by the makers that a
    // function a script called has for its own ("inside a function a script called", below), whose words on `type`,
    // `array` and `map` stand here. **What is made between entries is for the next one alone, and gone once that one
    // has ended:** a host that passes a value twice makes it twice, or copies it into memory of its own. What a
    // function of the host's makes so, for an entry it starts, is that call's as all it makes is. A type is one that
    // the program's entry points or the functions it calls of its host's take, give or hold: a host's, which `type_of`
    // gave, or a script's own, `type_spelled("[]main.mover")`. Each answers false, and leaves what it was to write as
    // it was, for any other, and where the makers below do, with the reason in `*why`.
    [[nodiscard]] bool make_text(context_t *context, text_t text, string_t *string, reason_t *why = nullptr);
    [[nodiscard]] bool make_array(context_t *context, const program_t *program, host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array, reason_t *why = nullptr);
    [[nodiscard]] bool insert_entry(context_t *context, const program_t *program, host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map, reason_t *why = nullptr);

    // ---- values of the host's own -----------------------------------------------------------------------------------
    //
    // A value of a script's type that the host keeps from entry to entry, in memory of its own: a state, `mover`, or
    // an array it was given and means to keep. Its strings, arrays and maps are its own, and an entry that writes it is
    // lent it as `owned`. All its bytes zero are a value too, the empty one. A type is a script's by its name, with the
    // root module's path or without, `type_spelled("main.mover")`, or a host's: one that an entry point of the program,
    // or a function it calls of its host's, takes, gives or holds.
    //
    // **The program outlives them,** since a text a script wrote stands in it; and the contexts that share one have one
    // allocator, since a string goes back to the allocator of the context that lets go of it last. One value is one
    // thread's at a time. What a call with an allocator of its own made goes when that allocator does, so inside such
    // an entry `assign` and `destroy` refuse a value that holds a string, an array or a map, and the host writes its
    // own once the entry has returned.
    //
    // **What an entry was lent by `&` or `&mutable` stays as it is until it has returned.** So where a script calls a
    // function of the host's, `despawn`, on the very state it runs on, `destroy` and `assign` refuse there, and the
    // host lets the state go once the entry has ended. What the script lent to that function by `&mutable` is written
    // by its argument. `initialize`, `take` and `copy` don't ask what stands where they write, so there the host sees
    // to it itself.
    //
    // Each answers false, with the reason in `*why`, where the program has no such type, where `size` isn't its size,
    // or where a value holds a byte its type has no value for; nothing is written then. Nor does one take a value of
    // another program's, a text its script wrote or an array of its types: the makers above make it again as this
    // program's, and what they gave is kept here.

    // A type as the program has it, by a row's text or its parts (`shared_type_t`): for the functions here and the
    // makers above, kept by a host that asks often. The zero type for one the program hasn't, with the reason.
    host_type_t type_of(const program_t *program, const shared_type_t *type, reason_t *why = nullptr);

    // Whether two names are of one type the program has, as `mover` and `main.mover` are; false where it hasn't one.
    bool is_one_type(const program_t *program, host_type_t one, host_type_t other);

    struct layout_t
    {
        uint32_t size;
        uint32_t alignment;
    };
    // What a value of the type takes, C's own layout of its fields; zero for a type the program hasn't.
    layout_t layout_of(const program_t *program, host_type_t type);
    // The type's default, over whatever bytes stood there: what a script writes `mover{}`.
    [[nodiscard]] bool initialize(const program_t *program, host_type_t type, void *value, uint32_t size, reason_t *why = nullptr);
    // A value of the host's own beside another, **for memory that holds nothing yet:** what a result or a value made
    // for an entry gives is kept by it, past the entry that ends their time. No string or array in it is made again:
    // the two share each until one is written. In a function that a script calls, an array, a map or an interface's
    // value that the script may be writing in just then is made anew, so what is kept of a state that runs stays as it
    // is; `context` is the one it runs on. False as well where that context's allocator refuses.
    [[nodiscard]] bool copy(context_t *context, const program_t *program, host_type_t type, void *to, const void *from, uint32_t size, reason_t *why = nullptr);
    // The same over a value of the host's own, whose strings, arrays and maps go back; right too where `from` is `to`
    // or stands in what it holds. False as well where the context's allocator refuses.
    [[nodiscard]] bool assign(context_t *context, const program_t *program, host_type_t type, void *to, const void *from, uint32_t size, reason_t *why = nullptr);
    // A string of the host's own written over by a text, which is copied.
    [[nodiscard]] bool assign(context_t *context, string_t *to, text_t text, reason_t *why = nullptr);
    // What the value holds given back, to the context's allocator, for which alone it takes one; and its bytes zero.
    bool destroy(context_t *context, const program_t *program, host_type_t type, void *value, uint32_t size, reason_t *why = nullptr);
    // The bytes of one value of the host's own moved to another place, that holds nothing, and the first left zero, as
    // a host moves its last mover into a gap. Nothing is counted, so it asks for no program.
    void take(void *to, void *from, uint32_t size);
    // A value of one program's made anew as another's, **for memory that holds nothing yet:** what a reload does to a
    // state. The old value and its program stay as they are, and may go once this returns: each string, array and map
    // is made again, by the context's allocator.
    //
    // The new value begins as `initialize` makes it, and every part that has one to come from is written over it:
    // - **a struct by its fields' names, an enum by its case's,** whatever the types themselves are called, so a
    //   distinct type goes as what it is made over;
    // - a number, a text, a vector or a handle to its own type alone, and nothing is converted;
    // - an array, a map, an optional, a payload and a `T or E` one value at a time, as many as the old one has; a fixed
    //   array as many as both have. A map goes where each part of its old key has a place in the new one, so no two
    //   keys fall together.
    //
    // A field that is new, that changed its type or whose case is gone keeps what the new program gives it. What the
    // old value had there and the new one hasn't is **told, and is no failure:** the answer is true, and `*why` says
    // the first by its path, `items[].owner`, in the order that the old value's parts stand, and how many more there
    // are. False, with `to` as it was, where a type isn't its program's or its size, where the old value holds a byte
    // its type has no value for, where the new type has no default, or where the allocator refuses.
    [[nodiscard]] bool copy_across(context_t *context, const program_t *program, host_type_t type, void *to, uint32_t size, const program_t *old_program, host_type_t old_type, const void *from, uint32_t old_size, reason_t *why = nullptr);

    // Whether the host's own struct lies in memory as the script's of the row's name, `main.mover`, does, asked once a
    // program: each of the script's fields named, of its type and at its place, in any order, and no other. The first
    // difference is in `*why`. The struct's memory is then a state's, whose plain fields C++ reads and writes.
    [[nodiscard]] bool has_layout(const program_t *program, const type_row_t *type, reason_t *why = nullptr);

    // ---- the same, from C++'s own types ----
    //
    // `struct mover_t { float32_t speed; owned_t<string_t> name; owned_t<array_t<int32_t>> targets; };`, held to the
    // script's by `has_layout(program, "main.mover", {field("speed", &mover_t::speed), field("name", &mover_t::name),
    // field("targets", &mover_t::targets)}, &why)`.

    template <typename type, uint32_t count> [[nodiscard]] bool has_layout(const program_t *program, const char *name, const field_t<type> (&fields)[count], reason_t *why = nullptr)
    {
        field_row_t rows[count];
        for (uint32_t index = 0; index < count; index++)
        {
            rows[index] = {.name = fields[index].name, .type = *fields[index]._type, .offset = fields[index].offset, .size = fields[index].size};
        }
        const type_row_t row = {.name = name, .size = static_cast<uint32_t>(sizeof(type)), .alignment = static_cast<uint32_t>(alignof(type)), .fields = rows, .field_count = count, .identity = nullptr, .spelling = typed::SPELLING<type>.text};
        return has_layout(program, &row, why);
    }
    // The same of a struct that `script_type` says, and of what its own fields have of a script's.
    template <typename type, uint32_t count> [[nodiscard]] bool has_fields(const layout_check_t &check, const field_t<type> (&fields)[count])
    {
        bool held = has_layout(check.program, script_type<type>::NAME, fields, check.why);
        for (uint32_t index = 0; index < count && held; index++)
        {
            held = fields[index]._held(check);
        }
        return held;
    }
    template <typename type> host_type_t type_of(const program_t *program, reason_t *why = nullptr)
    {
        return type_of(program, &typed::shared_t<type>::TYPE, why);
    }
    // A member copied into, written over, given back and moved: `assign(context, program, &mover.targets, items)`.
    template <typename type> [[nodiscard]] bool copy(context_t *context, const program_t *program, owned_t<type> *to, const type &from, reason_t *why = nullptr)
    {
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && copy(context, program, own, to, __builtin_addressof(from), static_cast<uint32_t>(sizeof(type)), why);
    }
    template <typename type> [[nodiscard]] bool assign(context_t *context, const program_t *program, owned_t<type> *to, const type &from, reason_t *why = nullptr)
    {
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && assign(context, program, own, to, __builtin_addressof(from), static_cast<uint32_t>(sizeof(type)), why);
    }
    [[nodiscard]] inline bool assign(context_t *context, owned_t<string_t> *to, text_t text, reason_t *why = nullptr)
    {
        return assign(context, reinterpret_cast<string_t *>(to), text, why);
    }
    template <typename type> bool destroy(context_t *context, const program_t *program, owned_t<type> *value, reason_t *why = nullptr)
    {
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && destroy(context, program, own, value, static_cast<uint32_t>(sizeof(type)), why);
    }
    // The same of a struct of the host's own that stands for a script's (`script_type`), and of a plain one beside it:
    // a result taken as `mover_t` is kept in an `own_mover_t`. Its type is asked by its name each time; a host with
    // thousands asks once, by `type_of`, and gives it to the plain forms.
    template <typed::scripted type> [[nodiscard]] bool initialize(const program_t *program, type *value, reason_t *why = nullptr)
    {
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && initialize(program, own, value, static_cast<uint32_t>(sizeof(type)), why);
    }
    template <typed::scripted type, typed::scripted given> [[nodiscard]] bool copy(context_t *context, const program_t *program, type *to, const given &from, reason_t *why = nullptr)
    {
        static_assert(sizeof(type) == sizeof(given), "the two stand for one struct of the script's");
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && is_one_type(program, own, type_of<given>(program, why)) && copy(context, program, own, to, __builtin_addressof(from), static_cast<uint32_t>(sizeof(type)), why);
    }
    template <typed::scripted type, typed::scripted given> [[nodiscard]] bool assign(context_t *context, const program_t *program, type *to, const given &from, reason_t *why = nullptr)
    {
        static_assert(sizeof(type) == sizeof(given), "the two stand for one struct of the script's");
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && is_one_type(program, own, type_of<given>(program, why)) && assign(context, program, own, to, __builtin_addressof(from), static_cast<uint32_t>(sizeof(type)), why);
    }
    template <typed::scripted type> bool destroy(context_t *context, const program_t *program, type *value, reason_t *why = nullptr)
    {
        const host_type_t own = type_of<type>(program, why);
        return own._name != 0 && destroy(context, program, own, value, static_cast<uint32_t>(sizeof(type)), why);
    }
    template <typename type> void take(type *to, type *from)
    {
        take(static_cast<void *>(to), static_cast<void *>(from), static_cast<uint32_t>(sizeof(type)));
    }

    // ---- inside a function a script called --------------------------------------------------------------------------
    //
    // Each takes the call its function was given, and is used only until that function returns. A value is counted from
    // 0, the arguments as the signature lists its parameters and the results as it lists them. What a function does
    // that its declaration doesn't allow ends the script's entry once it has returned, `call` then answers
    // `broken_promise`, and the trap's message says what it was: a value read or given as another type than its own, a
    // result never given, a trap raised that it doesn't name.

    // A number, a `bool`, an enum's value or a handle: an argument, of `type`, 0 where it is of another; and a result.
    scalar_t argument(host_call_t *call, uint32_t index, value_type_t type);
    void give(host_call_t *call, uint32_t index, const value_t &result);
    // A function of the script's own: an inline one with what it captured, a named one, a built-in, or another of the
    // host's. It is called by `call` and `run_batch` on `context_of(call)`, an entry inside the one that gave it, by
    // the values its type takes; a function that takes one is `may_call_script`. **Good until this function returns,**
    // and a call by it after that is `mismatched`. A handle isn't kept past its context, as one that was found isn't
    // past its program.
    function_t argument_function(host_call_t *call, uint32_t index);
    // Any other value by its bytes, `size` of them, as its type lies in memory: a `vec3`, a `test.particle`, a
    // `string_t`, an `optional_t`; for a span, its `span_t`. Null where it takes another size, or is a scalar's. Good
    // until the function returns. **A span whose elements hold a string, an array or a map is read there, and written
    // by `write_element` alone:** the script counts what each holds, and bytes put over one are counted by nobody.
    const void *argument_bytes(host_call_t *call, uint32_t index, uint32_t size);
    // Any argument, a number, an enum's value and a handle too, copied: false, `to` as it was, for another size. It
    // holds the size alone, so a `float` read as an `int` is that `int`'s bits; `argument` holds the type.
    bool copy_argument(host_call_t *call, uint32_t index, void *to, uint32_t size);
    // The same, for a copy that stays where it is until the function returns: the function's own meanwhile, on which
    // `assign` and `destroy` do what they say though the counts in it are the script's, and which `write_bytes` gives
    // back. A `T &` below is taken so. A copy that `copy_argument` made is neither written over nor let go by them, nor
    // is a parameter by value: what it holds is the script's.
    bool hold_argument(host_call_t *call, uint32_t index, void *to, uint32_t size);
    void give_bytes(host_call_t *call, uint32_t index, const void *result, uint32_t size);
    // A `string` result from its text, copied: with no memory for it the entry ends `out_of_memory`, and a text that is
    // no UTF-8 is a value its type doesn't have.
    void give_text(host_call_t *call, uint32_t index, text_t text);
    // What a script lent by `&mutable`, written over: a scalar, any value by its bytes, or in place, where nothing in
    // its type holds a string, an array or a map, whose counts the script keeps. A number, a `bool`, an enum's value
    // and a handle stand in no bytes of the script's: `write` or `write_bytes` writes them, and `lent_bytes` breaks the
    // function's promise. Once a function has raised a trap, the first two and `write_element` write nothing.
    void write(host_call_t *call, uint32_t index, const value_t &value);
    void write_bytes(host_call_t *call, uint32_t index, const void *value, uint32_t size);
    void *lent_bytes(host_call_t *call, uint32_t index, uint32_t size);
    // The elements of an array a script lent by `&mutable`, to write in place, `*count` of them, each of
    // `element_size` bytes: where an element is a number, a vector or a struct of those. Any other array is written
    // whole. Null, with a count of 0, for an empty array too.
    void *lent_elements(host_call_t *call, uint32_t index, uint32_t element_size, uint32_t *count);
    // One element, from 0, of a span, an array or a fixed array a script lent by `&mutable`, written over by the `size`
    // bytes of a value of its type, whatever that holds.
    void write_element(host_call_t *call, uint32_t index, uint32_t element, const void *value, uint32_t size);

    // A string, an array or a map made here is the call's: it lasts until the function returns, and what the function
    // gives, writes or puts into another holds it from then on. Each answers false, and leaves what it was to write as
    // it was, where the context's allocator refuses, where the value is past the most a script's may hold, where a text
    // is no UTF-8, and where an element, a key or a value is one its type doesn't have, as a `bool` of 2 is. A type
    // that neither a function the program calls of its host's nor one a host can call takes, gives or holds, the zero
    // type among them, or parts of another size are the function's mistake: they end the entry `broken_promise`, whose
    // message names the type.
    [[nodiscard]] bool make_text(host_call_t *call, text_t text, string_t *string);
    // `array` an `array_t`, `type` its own, `[]scene.node`, and `elements` its elements side by side, `element_size`
    // bytes each.
    [[nodiscard]] bool make_array(host_call_t *call, host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array);
    // An entry put into `map`, a `map_t` of `type`, over the one of its key: `{}` is the empty map one begins from. A
    // script's own map stays as it is, and `map` is then another.
    [[nodiscard]] bool insert_entry(host_call_t *call, host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map);

    // The type of an array or a map by its name, for the makers: as a script writes it whole, `[]scene.node`, with the
    // root module's path before a type of its own or without, `[string: main.mover]`; or what one of the host's rows
    // gave as its `text`, what its own language calls it, where a function kept no `host_type_t`. Where two types are
    // called so, as an array of each of two files' own `spot_t` is, a maker given it ends the entry `broken_promise`,
    // and `type_of` tells them apart.
    host_type_t type_spelled(const char *spelling);

    // What a string, an `array_t` or a `map_t` holds, to read: good as long as it is, and no longer than the call. A
    // string's text has no zero byte after it.
    text_t text_of(const string_t &string);
    const void *elements_of(const void *array, uint32_t *count);
    uint32_t entry_count(const void *map);
    // The entry at or after `*position`, 0 at first, in the order the keys were put in, and `*position` past it; false
    // once there is none.
    [[nodiscard]] bool next_entry(const void *map, uint64_t *position, const void **key, const void **value);

    // The script's entry stops with `trap` once the function returns, whatever it gave. Of two, the first.
    void raise(host_call_t *call, host_trap_t trap);
    // The same with the language's own `out_of_memory`, as an entry ends that finds no memory for a string it makes:
    // for a function that can't do without a value its maker had no memory for.
    void raise_out_of_memory(host_call_t *call);
    context_t *context_of(host_call_t *call);
    void *user_data(host_call_t *call); // its context's
    position_t called_from(host_call_t *call); // where the script calls it

    // ---- functions, from C++'s own types ----
    //
    // `add_function(scene, "square", square, {.effect = effect_t::pure});` offers an ordinary C++ function, and its own
    // type says the rest. Each parameter is one of a script's:
    //
    //   - `T` is passed by value, `const T &` by `&` and `T &` by `&mutable`, a `T` that is a number, an enum, a
    //     handle, a struct of the host's or one of the types above.
    //   - What `T &` names is the function's own until it returns, and then takes the place of the script's variable:
    //     `make_text`, `assign` and `destroy` write it, and `=`. Where the function raised a trap, the variable stays
    //     as it was. That is a copy in and one back, 5 ns a call for a `mat4` past the 8 that one lent by `lent_bytes`
    //     takes (Apple M4 Pro), so a large struct that a function changes often is lent better so, for which it takes
    //     the call, or as one element of a span.
    //   - `text_t` is a `string`, its text to read until the function returns.
    //   - `span_t<const T>` is a `span[T]` by `&` and `span_t<T>` by `&mutable`, its elements where they stand, so what
    //     is written to one is written. One whose `T` holds a string, an array or a map is written by `write_element`.
    //   - `entry_t<int32_t(int32_t)>` is a `function(int) int`, a function of the script's, to `call` on
    //     `context_of(call)` until this one returns: it takes the `host_call_t *`, and is `may_call_script`.
    //   - `host_call_t *`, the first, is no parameter of the script's: it is the call, for the functions above.
    //
    // The result is one value; a `text_t`, of which a `string` is made; a `result_t`, a script's `T or E`; or several,
    // a `values_t`. A function throws nothing out of itself.
    struct function_options_t
    {
        effect_t effect;
        span_t<const host_trap_t> traps; // those it may raise, and no other
    };

    template <typename signature> struct entry_t; // a script's function by a C++ function's type, below

    namespace typed
    {
        template <typename signature> struct entry_line_t;

        // Numbers from 0 that count a function's parameters.
        template <uint32_t... at> struct counted_t
        {
        };
        template <uint32_t count, uint32_t... at> struct count_t : count_t<count - 1, count - 1, at...>
        {
        };
        template <uint32_t... at> struct count_t<0, at...>
        {
            using all = counted_t<at...>;
        };

        template <typename type> inline constexpr bool NEVER = false;
        // A string, an array or a map, as far as C++ sees: what a struct of the host's holds, only its host knows.
        template <typename type> inline constexpr bool COUNTED = false;
        template <> inline constexpr bool COUNTED<string_t> = true;
        template <typename element> inline constexpr bool COUNTED<array_t<element>> = true;
        template <typename key, typename value> inline constexpr bool COUNTED<map_t<key, value>> = true;
        template <typename type> inline constexpr bool COUNTED<owned_t<type>> = true;
        template <typename type> inline constexpr bool ARRAY = false;
        template <typename element, size_t count> inline constexpr bool ARRAY<element[count]> = true;

        // The kind of a C++ number, a `bool` or an enum; none for any other type, a handle's too, which only its host
        // tells from a struct.
        template <typename type> constexpr value_type_t number()
        {
            if constexpr (__is_class(type) || __is_union(type) || ARRAY<type>)
            {
                return value_type_t::none;
            }
            else if constexpr (__is_enum(type))
            {
                return number<__underlying_type(type)>();
            }
            else if constexpr (same_t<type, bool>::SAME)
            {
                return value_type_t::boolean;
            }
            else if constexpr (static_cast<type>(0.5) != static_cast<type>(0))
            {
                return sizeof(type) == 4 ? value_type_t::float32 : value_type_t::float64;
            }
            else
            {
                return integer<type>();
            }
        }

        // Whether a type of the host's is held to its size by nobody but the call: one that a `script_type` names, by
        // itself or in what holds one. Every other is of the size that its row was made with.
        template <typename type> inline constexpr bool NAMED = scripted<type>;
        template <stands own> inline constexpr bool NAMED<own> = NAMED<typename stands_for<own>::type>;
        template <typename type> inline constexpr bool NAMED<owned_t<type>> = NAMED<type>;
        template <typename value> inline constexpr bool NAMED<optional_t<value>> = NAMED<value>;
        template <typename element, size_t count> inline constexpr bool NAMED<element[count]> = NAMED<element>;

        // How a C++ function's line reads what a call holds (plans/008-speed 04 U8). The function's row and the line
        // are made of one C++ type here, and a program is compiled to that row. So a line asks once where a call's
        // values lie, and nothing more of each but of one that a name alone says. A build of the library with asserts
        // holds each to its row still.
        //
        // What a register holds is said here alone: a number's bytes, or a `bool`'s, are its lowest, and it is widened
        // by its sign, or by zeros where it has none; a handle is itself; and any other value's register is its
        // address.
        struct sized_t
        {
            value_type_t kind; // a number's; none for any other
            uint32_t size;     // 0 for one that the line asks for by itself
        };
        struct arguments_t
        {
            const uint64_t *words; // one for each parameter, good until the function calls anything
            uint64_t scalars;      // a bit for each of the first 64 whose word is its value, and not its address
        };
        arguments_t arguments_of(host_call_t *call, const sized_t *passed, uint32_t count);
        // Where the results of a function go whose every one is a number: a word each, all of them given from here on.
        uint64_t *results_of(host_call_t *call, const sized_t *passed, uint32_t count);

        template <typename type> uint64_t word_of(const type &value)
        {
            constexpr value_type_t KIND = number<type>();
            uint64_t word = 0;
            if constexpr (KIND == value_type_t::int8 || KIND == value_type_t::int16 || KIND == value_type_t::int32)
            {
                word = static_cast<uint64_t>(static_cast<int64_t>(value));
            }
            else
            {
                // A `bool` of 2, which only its bytes can make, stays one, so it is found once the function returns.
                __builtin_memcpy(&word, __builtin_addressof(value), sizeof(type));
            }
            return word;
        }

        // A value's bytes, of a type that may have no default constructor.
        template <typename type> struct held_t
        {
            static_assert(__is_trivially_copyable(type), "a script's values are copied by their bytes, so this type's copy constructor, its assignment and its destructor are the compiler's");
            alignas(type) unsigned char bytes[sizeof(type)];

            static constexpr sized_t PASSED = {.kind = number<type>(), .size = NAMED<type> ? 0 : static_cast<uint32_t>(sizeof(type))};

            held_t(host_call_t *call, const arguments_t &given, uint32_t index)
            {
                if constexpr (NAMED<type>)
                {
                    _asked(copy_argument(call, index, bytes, sizeof(type)));
                }
                else if constexpr (number<type>() != value_type_t::none)
                {
                    __builtin_memcpy(bytes, given.words + index, sizeof(type));
                }
                else if constexpr (sizeof(type) > sizeof(uint64_t))
                {
                    __builtin_memcpy(bytes, reinterpret_cast<const void *>(given.words[index]), sizeof(type));
                }
                else if (index < 64)
                {
                    // A handle or a struct, which its host alone tells apart.
                    const bool itself = (given.scalars >> index & 1) != 0;
                    __builtin_memcpy(bytes, itself ? static_cast<const void *>(given.words + index) : reinterpret_cast<const void *>(given.words[index]), sizeof(type));
                }
                else
                {
                    _asked(copy_argument(call, index, bytes, sizeof(type)));
                }
            }
            // A copy that the function may write over, given back after it.
            held_t(host_call_t *call, uint32_t index)
            {
                _asked(hold_argument(call, index, bytes, sizeof(type)));
            }

            // A value of another size than its name's is none, and its bytes zero.
            void _asked(bool copied)
            {
                if (!copied)
                {
                    __builtin_memset(bytes, 0, sizeof(type));
                }
            }

            type &value()
            {
                return *reinterpret_cast<type *>(bytes);
            }
        };

        // A parameter of a C++ function: its row, its value for one call, and what is written of it after.
        template <typename type> struct taken_t : held_t<type>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::value, .in_place = false};
            using held_t<type>::held_t;

            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <typename type> struct taken_t<type &> : held_t<type>
        {
            static_assert(!same_t<type, text_t>::SAME, "a string a function writes is a `string_t &`, and `make_text` makes its next one");
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::mutable_reference, .in_place = false};

            taken_t(host_call_t *call, const arguments_t &, uint32_t index) : held_t<type>(call, index)
            {
            }
            void written(host_call_t *call, uint32_t index)
            {
                write_bytes(call, index, this->bytes, sizeof(type));
            }
        };
        // By `&`: the bytes where they stand, but for a number and for what may be a handle, whose bits are passed.
        template <typename type> struct taken_t<const type &>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::reference, .in_place = false};
            static constexpr sized_t PASSED = {.kind = value_type_t::none, .size = NAMED<type> ? 0 : static_cast<uint32_t>(sizeof(type))};
            const type *at;

            taken_t(host_call_t *call, const arguments_t &given, uint32_t index) : at(reinterpret_cast<const type *>(given.words[index]))
            {
                if constexpr (NAMED<type>)
                {
                    const void *asked = argument_bytes(call, index, sizeof(type));
                    at = static_cast<const type *>(asked != nullptr ? asked : ROOM<type>.bytes); // zero bytes, for one of another size
                }
                else
                {
                    static_cast<void>(call);
                }
            }
            const type &value()
            {
                return *at;
            }
            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <typename type>
            requires(number<type>() != value_type_t::none || (!ARRAY<type> && sizeof(type) == 8))
        struct taken_t<const type &> : held_t<type>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::reference, .in_place = false};
            using held_t<type>::held_t;

            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <> struct taken_t<text_t>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<string_t>::TYPE, .mode = parameter_mode_t::value, .in_place = false};
            static constexpr sized_t PASSED = {.kind = value_type_t::none, .size = sizeof(string_t)};
            text_t text;

            taken_t(host_call_t *, const arguments_t &given, uint32_t index) : text(text_of(*reinterpret_cast<const string_t *>(given.words[index])))
            {
            }
            text_t &value()
            {
                return text;
            }
            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <> struct taken_t<const text_t &> : taken_t<text_t>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<string_t>::TYPE, .mode = parameter_mode_t::reference, .in_place = false};
            using taken_t<text_t>::taken_t;
        };
        template <typename element> struct taken_t<span_t<element>>
        {
            static constexpr bool WRITES = !same_t<element, const element>::SAME;
            static_assert(!WRITES || !COUNTED<typename stood_for_t<element>::plain>, "a span of strings, arrays or maps is only read by its own type, `span_t<const T>`: a function that writes one is offered by a row, takes the call and writes each element by `write_element`");
            static constexpr shared_type_t SPAN = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &shared_t<element>::TYPE, .value = nullptr};
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = SPAN, .mode = WRITES ? parameter_mode_t::mutable_reference : parameter_mode_t::reference, .in_place = WRITES};
            static constexpr sized_t PASSED = {.kind = value_type_t::none, .size = sizeof(span_t<element>)};
            span_t<element> span;

            taken_t(host_call_t *, const arguments_t &given, uint32_t index) : span(*reinterpret_cast<const span_t<element> *>(given.words[index]))
            {
            }
            span_t<element> &value()
            {
                return span;
            }
            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <typename element> struct taken_t<const span_t<element> &> : taken_t<span_t<element>>
        {
            using taken_t<span_t<element>>::taken_t;
        };
        // A function of the script's, good until the host's has returned.
        template <typename signature> struct shared_t<entry_t<signature>>
        {
            static_assert(NEVER<signature>, "a script's function is a parameter by itself, an `entry_t<...>` by value: none is written, given back, kept in another value or taken by a function that is itself given");
        };
        template <typename type> inline constexpr bool IS_GIVEN = false;
        template <typename signature> inline constexpr bool IS_GIVEN<entry_t<signature>> = true;
        template <typename signature> inline constexpr bool IS_GIVEN<const entry_t<signature> &> = true;
        template <typename signature> struct taken_t<entry_t<signature>>
        {
            static constexpr function_type_t TYPE = {.parameters = entry_line_t<signature>::PARAMETERS, .parameter_count = entry_line_t<signature>::PARAMETER_COUNT, .results = entry_line_t<signature>::RESULTS, .result_count = entry_line_t<signature>::RESULT_COUNT};
            static constexpr shared_type_t FUNCTION = {.text = nullptr, .form = shared_form_t::function, .length = 0, .identity = &TYPE, .element = nullptr, .value = nullptr};
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = FUNCTION, .mode = parameter_mode_t::value, .in_place = false};
            static constexpr sized_t PASSED = {.kind = value_type_t::none, .size = 0};
            entry_t<signature> entry;

            taken_t(host_call_t *call, const arguments_t &, uint32_t index) : entry{.function = argument_function(call, index)}
            {
            }
            entry_t<signature> &value()
            {
                return entry;
            }
            void written(host_call_t *, uint32_t)
            {
            }
        };
        template <typename signature> struct taken_t<const entry_t<signature> &> : taken_t<entry_t<signature>>
        {
            using taken_t<entry_t<signature>>::taken_t;
        };
        template <typename type> struct taken_t<type *>
        {
            static_assert(NEVER<type>, "a script has no pointers: take a `const T &`, a `T &` or a `span_t<T>`, and a text as a `text_t`; a `host_call_t *` comes first");
        };
        template <typename type> struct taken_t<type &&>
        {
            static_assert(NEVER<type>, "a script's value is passed as a `T`, a `const T &` or a `T &`");
        };

        // One result: its type's row, and its value given.
        template <typename type> struct result_row_t
        {
            static constexpr shared_type_t TYPE = shared_t<type>::TYPE;
        };
        template <> struct result_row_t<text_t>
        {
            static constexpr shared_type_t TYPE = shared_t<string_t>::TYPE;
        };
        template <typename type> void give_one(host_call_t *call, uint32_t index, const type &value)
        {
            static_assert(__is_trivially_copyable(type), "a script's values are copied by their bytes, so this type's copy constructor, its assignment and its destructor are the compiler's");
            constexpr value_type_t KIND = number<type>();
            if constexpr (same_t<type, text_t>::SAME)
            {
                give_text(call, index, value);
            }
            else if constexpr (KIND != value_type_t::none)
            {
                value_t given = {.type = KIND, .as = {}};
                __builtin_memcpy(&given.as, &value, sizeof(type));
                give(call, index, given);
            }
            else
            {
                give_bytes(call, index, __builtin_addressof(value), sizeof(type));
            }
        }

        template <typename type> inline constexpr bool IS_NUMBER = number<type>() != value_type_t::none && !NAMED<type>;

        // All that a C++ function gives.
        template <typename type> struct given_t
        {
            static constexpr uint32_t COUNT = 1;
            static constexpr shared_type_t ROWS[] = {result_row_t<type>::TYPE};
            static constexpr sized_t GIVEN[] = {{.kind = number<type>(), .size = sizeof(type)}};

            static void give_all(host_call_t *call, const type &value)
            {
                if constexpr (IS_NUMBER<type>)
                {
                    *results_of(call, GIVEN, COUNT) = word_of(value);
                }
                else
                {
                    give_one(call, 0, value);
                }
            }
        };
        template <> struct given_t<void>
        {
            static constexpr uint32_t COUNT = 0;
            static constexpr shared_type_t ROWS[1] = {};
        };
        template <typename... results> struct given_t<values_t<results...>>
        {
            static constexpr uint32_t COUNT = sizeof...(results);
            static constexpr shared_type_t ROWS[] = {result_row_t<results>::TYPE...};
            static constexpr sized_t GIVEN[] = {{.kind = number<results>(), .size = sizeof(results)}...};

            static void give_all(host_call_t *call, const values_t<results...> &value)
            {
                uint64_t *words = nullptr;
                if constexpr ((IS_NUMBER<results> && ...))
                {
                    words = results_of(call, GIVEN, COUNT);
                }
                _give(call, words, 0, value.first);
                _give(call, words, 1, value.second);
                if constexpr (COUNT > 2)
                {
                    _give(call, words, 2, value.third);
                }
                if constexpr (COUNT > 3)
                {
                    _give(call, words, 3, value.fourth);
                }
            }
            template <typename type> static void _give(host_call_t *call, uint64_t *words, uint32_t index, const type &value)
            {
                if constexpr ((IS_NUMBER<results> && ...))
                {
                    static_cast<void>(call);
                    words[index] = word_of(value);
                }
                else
                {
                    static_cast<void>(words);
                    give_one(call, index, value);
                }
            }
        };
        template <typename type> struct given_t<type *>
        {
            static_assert(NEVER<type>, "a script has no pointers: give the value, a `text_t` for a string");
        };
        template <typename type> struct given_t<type &>
        {
            static_assert(NEVER<type>, "a function gives its result by value");
        };

        // What stands between a script's call and a C++ function of one type, whose address is its `function_data`.
        template <bool takes_call, typename function, typename result, typename... taken> struct between_t
        {
            using gives = given_t<result>;
            static_assert(takes_call || !(IS_GIVEN<taken> || ...), "a function that is given one of the script's takes the `host_call_t *` first, to call it on `context_of(call)`");
            static constexpr uint32_t PARAMETER_COUNT = sizeof...(taken);
            static constexpr parameter_row_t PARAMETERS[PARAMETER_COUNT + 1] = {taken_t<taken>::ROW..., {}};
            static constexpr sized_t PASSED[PARAMETER_COUNT + 1] = {taken_t<taken>::PASSED..., {}};

            static void called(host_call_t *call, void *function_data) noexcept
            {
                _run(call, reinterpret_cast<function *>(function_data), typename count_t<PARAMETER_COUNT>::all{});
            }

            template <uint32_t... at> static void _run(host_call_t *call, function *own, counted_t<at...> places)
            {
                if constexpr (PARAMETER_COUNT == 0)
                {
                    _finish(call, own, places);
                }
                else
                {
                    const arguments_t given = arguments_of(call, PASSED, PARAMETER_COUNT);
                    _finish(call, own, places, taken_t<taken>(call, given, at)...);
                }
            }

            template <uint32_t... at> static void _finish(host_call_t *call, function *own, counted_t<at...>, taken_t<taken> &&...each)
            {
                if constexpr (gives::COUNT == 0)
                {
                    _own(call, own, each...);
                }
                else
                {
                    gives::give_all(call, _own(call, own, each...));
                }
                (each.written(call, at), ...);
            }

            static result _own(host_call_t *call, function *own, taken_t<taken> &...each)
            {
                if constexpr (takes_call)
                {
                    return own(call, each.value()...);
                }
                else
                {
                    static_cast<void>(call);
                    return own(each.value()...);
                }
            }
        };
        template <typename function> struct line_t
        {
            static_assert(NEVER<function>, "a function of a script's is a C++ function: a lambda that captures nothing is one with a `+` before it");
        };
        template <typename result, typename... taken> struct line_t<result(taken...)> : between_t<false, result(taken...), result, taken...>
        {
        };
        template <typename result, typename... taken> struct line_t<result(host_call_t *, taken...)> : between_t<true, result(host_call_t *, taken...), result, taken...>
        {
        };
        template <typename result, typename... taken> struct line_t<result(taken...) noexcept> : line_t<result(taken...)>
        {
        };

        template <typename function> function_row_t row(const char *name, function *called, const function_options_t &options)
        {
            using line = line_t<function>;
            // The row lists its traps side by side; a list that isn't so has none it can be, which is refused.
            bool beside = options.traps.stride == 0 || options.traps.stride == sizeof(host_trap_t);
            return {.name = name,
                    .signature = nullptr,
                    .parameters = line::PARAMETERS,
                    .parameter_count = line::PARAMETER_COUNT,
                    .results = line::gives::ROWS,
                    .result_count = line::gives::COUNT,
                    .called = called != nullptr ? line::called : nullptr,
                    .function_data = reinterpret_cast<void *>(called),
                    .effect = options.effect,
                    .traps = beside ? options.traps.first : nullptr,
                    .trap_count = options.traps.count};
        }

        // Whether a C++ function takes each of its parameters by value, no span and no function among them.
        template <typename line> constexpr bool takes_values()
        {
            bool held = true;
            for (uint32_t index = 0; index < line::PARAMETER_COUNT; index++)
            {
                const parameter_row_t &row = line::PARAMETERS[index];
                held = held && row.mode == parameter_mode_t::value && row.type.form != shared_form_t::span && row.type.form != shared_form_t::function;
            }
            return held;
        }
    } // namespace typed

    template <typename function> bool add_function(module_t module, const char *name, function *called, const function_options_t &options = {})
    {
        const function_row_t row = typed::row(name, called, options);
        return add_function(module, &row);
    }
    // A method of its first parameter's type: `add_method(scene, "child", child, {.effect = effect_t::reads});`
    template <typename function> bool add_method(module_t module, const char *name, function *called, const function_options_t &options = {})
    {
        const function_row_t row = typed::row(name, called, options);
        return add_method(module, &row);
    }
    struct property_options_t
    {
        span_t<const host_trap_t> traps; // those that its getter or its setter may raise, and no other
    };
    // A property of a handle: `add_property(scene, "position", position_of, set_position);`, or without its setter, one
    // a script only reads. Its getter reads, `effect_t::reads`, and neither raises a trap but those they are given:
    // `add_property(scene, "position", position_of, set_position, {.traps = traps});`
    template <typename getter> bool add_property(module_t module, const char *name, getter *get, const property_options_t &options = {})
    {
        const property_row_t row = {.name = name, .get = typed::row(name, get, {.effect = effect_t::reads, .traps = options.traps}), .set = {}};
        return add_property(module, &row);
    }
    template <typename getter, typename setter> bool add_property(module_t module, const char *name, getter *get, setter *set, const property_options_t &options = {})
    {
        const property_row_t row = {.name = name, .get = typed::row(name, get, {.effect = effect_t::reads, .traps = options.traps}), .set = typed::row(name, set, {.effect = {}, .traps = options.traps})};
        return add_property(module, &row);
    }
    // An event, and what is called at each `emit` of it: `add_event(scene, "left", on_left);`. For a host that doesn't
    // listen, its type alone: `add_event<void(node_t)>(scene, "left");`.
    template <typename function> bool add_event(module_t module, const char *name, function *received)
    {
        using line = typed::line_t<function>;
        static_assert(line::gives::COUNT == 0, "an event gives nothing back: nothing is there to take it");
        static_assert(typed::takes_values<line>(), "an event takes each of its parameters by value, and none that is a span or a function");
        const event_row_t row = {.name = name,
                                 .signature = nullptr,
                                 .parameters = line::PARAMETERS,
                                 .parameter_count = line::PARAMETER_COUNT,
                                 .received = received != nullptr ? line::called : nullptr,
                                 .function_data = reinterpret_cast<void *>(received)};
        return add_event(module, &row);
    }
    template <typename function> bool add_event(module_t module, const char *name)
    {
        return add_event(module, name, static_cast<function *>(nullptr));
    }

    // The makers and the readers above, of a C++ type's own parts.
    template <typename element> [[nodiscard]] bool make_array(host_call_t *call, const element *elements, uint32_t count, array_t<element> *array)
    {
        return make_array(call, type_spelled(typed::SPELLING<array_t<element>>.text), elements, count, sizeof(element), array);
    }
    template <typename key, typename value> [[nodiscard]] bool insert_entry(host_call_t *call, map_t<key, value> *map, const key &entry, const value &held)
    {
        return insert_entry(call, type_spelled(typed::SPELLING<map_t<key, value>>.text), __builtin_addressof(entry), sizeof(key), __builtin_addressof(held), sizeof(value), map);
    }
    template <typename element> span_t<const element> elements_of(const array_t<element> &array)
    {
        uint32_t count = 0;
        const void *first = elements_of(static_cast<const void *>(&array), &count);
        return {.first = static_cast<const element *>(first), .count = count, .stride = sizeof(element)};
    }

    // ---- a script's functions, from C++'s own types ----
    //
    //     using update_t = void(mover_t &, float32_t);
    //     expect_entry<update_t>(host, "mover.update");                    // before the first compile
    //     const entry_t<update_t> update = find_entry<update_t>(program, "mover.update", &why);
    //     call_status_t status = call(context, update, mover, 0.016f);
    //
    //     const entry_t<int32_t(text_t, const array_t<int32_t> &)> total = ...;
    //     int32_t given = 0;
    //     status = call(context, total, &given, "a name", numbers);
    //
    // A C++ function's type says the signature: a `T` by value, which the entry copies, a `const T &` by `&`, which it
    // reads where it stands, a `T &` by `&mutable`, a string
    // as a `text_t`, or as a `string_t` that a maker or an entry gave, a `span_t<const T>` and a `span_t<T>`; and one
    // result, a `result_t`, or a `values_t` of two to four. **An argument is of its parameter's own type,** with no
    // conversion C++ would make in silence: `0.5f` for a `float32_t`.
    //
    // A `T &` is lent by its type's kind (`argument_kind_t`): a struct that has an `owned_t` is the host's own, and any
    // other `value`, what the context holds. `owned(mover)` says that a plain struct is the host's own, one that
    // `initialize` or `copy` made in memory C++ copies by its bytes, or a span of them; and an `owned_t<T>` is taken
    // where a `T &` is.

    template <typename signature> struct entry_t
    {
        function_t function;

        explicit operator bool() const // whether it was found
        {
            return function._of != nullptr;
        }
    };

    namespace typed
    {
        template <typename type> struct own_t
        {
            type *_at;
        };
        template <typename element> struct own_span_t
        {
            span_t<element> _span;
        };
    } // namespace typed

    template <typename type> typed::own_t<type> owned(type &value)
    {
        return {._at = __builtin_addressof(value)};
    }
    template <typename element> typed::own_span_t<element> owned(span_t<element> values)
    {
        return {._span = values};
    }

    namespace typed
    {
        template <typename type> inline constexpr argument_kind_t KIND = __is_trivially_copyable(type) ? argument_kind_t::value : argument_kind_t::owned;

        // `value` as its parameter's type, which it is, or a C++ integer of its size and sign.
        template <typename type, typename given> const type *exactly(const given &value)
        {
            constexpr bool NUMBERS = number<type>() != value_type_t::none && number<type>() == number<given>() && !__is_enum(type) && !__is_enum(given);
            static_assert(same_t<type, given>::SAME || same_t<owned_t<type>, given>::SAME || NUMBERS,
                          "an argument is of its parameter's own type, as the entry's signature has it: `0.5f` for a `float32_t`; write the conversion where one is meant");
            return reinterpret_cast<const type *>(__builtin_addressof(value));
        }

        // A parameter of a script's function as C++ passes it: its row, and the argument a value of the host's is.
        template <typename type> struct passed_t
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::value, .in_place = false};
            const type *at;

            template <typename given> passed_t(const given &value) : at(exactly<type>(value))
            {
            }
            argument_t argument() const
            {
                return {.address = at, .size = static_cast<uint32_t>(sizeof(type)), .kind = argument_kind_t::value};
            }
        };
        template <typename type> struct passed_t<const type &> : passed_t<type>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::reference, .in_place = false};
            using passed_t<type>::passed_t;
        };
        template <typename type> struct passed_t<type &>
        {
            static_assert(!same_t<type, text_t>::SAME, "a string an entry writes is a `string_t &`, one that `make_text` made or an entry gave, or an `owned_t<string_t> &` of the host's own");
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<type>::TYPE, .mode = parameter_mode_t::mutable_reference, .in_place = false};
            type *at;
            argument_kind_t kind;

            passed_t(type &value) : at(__builtin_addressof(value)), kind(KIND<type>)
            {
            }
            passed_t(owned_t<type> &value) : at(reinterpret_cast<type *>(__builtin_addressof(value))), kind(argument_kind_t::owned)
            {
            }
            passed_t(own_t<type> value) : at(value._at), kind(argument_kind_t::owned)
            {
            }
            template <typename given> passed_t(const given &)
            {
                static_assert(NEVER<given>, "an entry writes this parameter, a `T &`: give it a variable of that very type, or `owned(...)` of one");
            }
            argument_t argument() const
            {
                return {.address = at, .size = static_cast<uint32_t>(sizeof(type)), .kind = kind};
            }
        };
        template <> struct passed_t<text_t>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<string_t>::TYPE, .mode = parameter_mode_t::value, .in_place = false};
            text_t text;

            passed_t(const text_t &given) : text(given)
            {
            }
            // A literal, without the zero it ends with.
            template <size_t size> passed_t(const char (&literal)[size]) : text{.data = literal, .length = static_cast<uint32_t>(size - 1)}
            {
            }
            template <size_t size> passed_t(char (&)[size]) = delete; // how much of it is the text, only the host knows
            argument_t argument() const
            {
                return {.address = &text, .size = static_cast<uint32_t>(sizeof(text)), .kind = argument_kind_t::text};
            }
        };
        template <> struct passed_t<const text_t &> : passed_t<text_t>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = shared_t<string_t>::TYPE, .mode = parameter_mode_t::reference, .in_place = false};
            using passed_t<text_t>::passed_t;
        };
        template <typename element> struct passed_t<span_t<element>>
        {
            static constexpr shared_type_t SPAN = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &shared_t<element>::TYPE, .value = nullptr};
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = SPAN, .mode = parameter_mode_t::mutable_reference, .in_place = false};
            span_t<element> span;
            argument_kind_t kind;

            passed_t(const span_t<element> &given) : span(given), kind(KIND<element>)
            {
            }
            passed_t(const own_span_t<element> &given) : span(given._span), kind(argument_kind_t::owned)
            {
            }
            argument_t argument() const
            {
                return {.address = &span, .size = static_cast<uint32_t>(sizeof(span)), .kind = kind};
            }
        };
        template <typename element> struct passed_t<span_t<const element>>
        {
            static constexpr parameter_row_t ROW = {.name = nullptr, .type = passed_t<span_t<element>>::SPAN, .mode = parameter_mode_t::reference, .in_place = false};
            span_t<const element> span;

            passed_t(const span_t<const element> &given) : span(given)
            {
            }
            passed_t(const span_t<element> &given) : span{.first = given.first, .count = given.count, .stride = given.stride}
            {
            }
            argument_t argument() const
            {
                return {.address = &span, .size = static_cast<uint32_t>(sizeof(span)), .kind = argument_kind_t::value};
            }
        };
        template <typename element> struct passed_t<const span_t<element> &> : passed_t<span_t<element>>
        {
            using passed_t<span_t<element>>::passed_t;
        };
        template <typename type> struct passed_t<type *>
        {
            static_assert(NEVER<type>, "a script has no pointers: an entry is lent a `const T &`, a `T &` or a `span_t<T>`, and a text as a `text_t`");
        };
        template <typename type> struct passed_t<type &&>
        {
            static_assert(NEVER<type>, "a script's value is passed as a `T`, a `const T &` or a `T &`");
        };

        // Where what an entry gives is put.
        template <typename type> argument_t received(type *at)
        {
            static_assert(!same_t<type, text_t>::SAME, "a string an entry gives is a `string_t`, which `text_of` reads");
            static_assert(__is_trivially_copyable(type), "what an entry gives stands until the next one has ended, so no struct with an `owned_t` receives it: take it as the plain type, and keep it by `copy(program, &own, given)`");
            return {.address = at, .size = static_cast<uint32_t>(sizeof(type)), .kind = argument_kind_t::value};
        }
        template <typename type> struct received_t
        {
            static constexpr uint32_t COUNT = 1;
            static constexpr shared_type_t ROWS[] = {shared_t<type>::TYPE};

            static void put(type *results, argument_t *values)
            {
                values[0] = received(results);
            }
            static bool held(const layout_check_t &check)
            {
                return parts_t<type>::held(check);
            }
        };
        template <> struct received_t<void>
        {
            static constexpr uint32_t COUNT = 0;
            static constexpr shared_type_t ROWS[1] = {};

            static void put(void *, argument_t *)
            {
            }
            static bool held(const layout_check_t &)
            {
                return true;
            }
        };
        template <typename... results> struct received_t<values_t<results...>>
        {
            static constexpr uint32_t COUNT = sizeof...(results);
            static constexpr shared_type_t ROWS[] = {shared_t<results>::TYPE...};

            static void put(values_t<results...> *given, argument_t *values)
            {
                values[0] = received(&given->first);
                values[1] = received(&given->second);
                if constexpr (COUNT > 2)
                {
                    values[2] = received(&given->third);
                }
                if constexpr (COUNT > 3)
                {
                    values[3] = received(&given->fourth);
                }
            }
            static bool held(const layout_check_t &check)
            {
                return (parts_t<results>::held(check) && ...);
            }
        };
        template <typename type> struct received_t<type *>
        {
            static_assert(NEVER<type>, "a script has no pointers: it gives the value, a `string_t` for a string");
        };
        template <typename type> struct received_t<type &>
        {
            static_assert(NEVER<type>, "a script's function gives its result by value");
        };

        template <typename type> struct referred_t
        {
            using plain = type;
        };
        template <typename type> struct referred_t<type &>
        {
            using plain = type;
        };

        template <typename signature> struct entry_line_t
        {
            static_assert(NEVER<signature>, "an entry's signature is a C++ function's type: `find_entry<void(mover_t &, float32_t)>(program, \"mover.update\")`");
        };
        template <typename result, typename... taken> struct entry_line_t<result(taken...)>
        {
            static constexpr uint32_t PARAMETER_COUNT = sizeof...(taken);
            static constexpr parameter_row_t PARAMETERS[PARAMETER_COUNT + 1] = {passed_t<taken>::ROW..., {}};
            static constexpr uint32_t RESULT_COUNT = received_t<result>::COUNT;
            static constexpr const shared_type_t *RESULTS = received_t<result>::ROWS;

            static entry_row_t row(const char *name, bool required)
            {
                return {.name = name, .signature = nullptr, .parameters = PARAMETERS, .parameter_count = PARAMETER_COUNT, .results = received_t<result>::ROWS, .result_count = received_t<result>::COUNT, .any_results = false, .optional = !required};
            }
            static bool held(const layout_check_t &check)
            {
                return (parts_t<typename referred_t<taken>::plain>::held(check) && ...) && received_t<result>::held(check);
            }
            static call_status_t run(context_t *context, const call_options_t &options, function_t function, result *results, const passed_t<taken> &...each)
            {
                argument_t values[PARAMETER_COUNT + received_t<result>::COUNT + 1] = {each.argument()..., {}};
                received_t<result>::put(results, values + PARAMETER_COUNT);
                return call(context, function, values, PARAMETER_COUNT + received_t<result>::COUNT, options);
            }
        };
    } // namespace typed

    template <typename signature> bool expect_annotated(host_t *host, const char *annotation)
    {
        const entry_row_t row = typed::entry_line_t<signature>::row(nullptr, false);
        return expect_annotated(host, annotation, &row);
    }
    template <typename signature> bool expect_entry(host_t *host, const char *name, bool required = true)
    {
        const entry_row_t row = typed::entry_line_t<signature>::row(name, required);
        return expect_entry(host, &row);
    }

    // `find`, and each struct of the signature that stands for a script's held to the program's layout of it. None is
    // found where one differs, and `*why` says how.
    template <typename signature> [[nodiscard]] entry_t<signature> find_entry(const program_t *program, const char *name, reason_t *why = nullptr)
    {
        using line = typed::entry_line_t<signature>;
        const entry_row_t row = line::row(name, true);
        const function_t found = find(program, &row, why);
        typed::asked_t asked = {};
        const layout_check_t check = {.program = program, .why = why, ._type = nullptr, ._outer = nullptr, ._asked = &asked};
        return {.function = found._of != nullptr && line::held(check) ? found : function_t{}};
    }

    template <typename result, typename... taken, typename... given>
        requires(!typed::same_t<result, void>::SAME)
    [[nodiscard]] call_status_t call(context_t *context, const call_options_t &options, const entry_t<result(taken...)> &entry, result *results, given &&...values)
    {
        static_assert(sizeof...(given) == sizeof...(taken), "an entry is given a value for each parameter of its signature, after where its results go");
        if constexpr (sizeof...(given) == sizeof...(taken))
        {
            return typed::entry_line_t<result(taken...)>::run(context, options, entry.function, results, typed::passed_t<taken>(static_cast<given &&>(values))...);
        }
    }
    template <typename... taken, typename... given> [[nodiscard]] call_status_t call(context_t *context, const call_options_t &options, const entry_t<void(taken...)> &entry, given &&...values)
    {
        static_assert(sizeof...(given) == sizeof...(taken), "an entry is given a value for each parameter of its signature");
        if constexpr (sizeof...(given) == sizeof...(taken))
        {
            return typed::entry_line_t<void(taken...)>::run(context, options, entry.function, nullptr, typed::passed_t<taken>(static_cast<given &&>(values))...);
        }
    }
    template <typename signature, typename... given> [[nodiscard]] call_status_t call(context_t *context, const entry_t<signature> &entry, given &&...values)
    {
        return call(context, call_options_t{}, entry, static_cast<given &&>(values)...);
    }

    // The same over many elements: an `each` where every element has a value of its own, and the value itself where one
    // is the same for all. A member of an array of the host's own structs is an `each` by its address in the first and
    // the struct's size.
    //
    //     const entry_t<void(vec3_t &, const vec3_t &, float32_t)> step = ...;
    //     status = run_batch(context, step, each(&bodies[0].position, count, sizeof(body_t)), each(velocities, count),
    //     0.016f);
    //
    // Where the entry gives a result, an `each` of them comes first. A `T &` takes an `each` of `T`, or of
    // `owned_t<T>`, and `owned(each(states, count))` says that plain structs are the host's own; a text an `each` of
    // `text_t`. Two of different counts are `mismatched`, and nothing runs.
    template <typename type> struct each_t
    {
        type *first;
        uint32_t count;
        uint32_t stride; // from one to the next, in bytes
    };
    template <typename type> each_t<type> each(type *first, uint32_t count, uint32_t stride = static_cast<uint32_t>(sizeof(type)))
    {
        return {.first = first, .count = count, .stride = stride};
    }
    template <typename type, size_t size> each_t<type> each(type (&values)[size])
    {
        return {.first = values, .count = static_cast<uint32_t>(size), .stride = static_cast<uint32_t>(sizeof(type))};
    }
    template <typename type> each_t<type> each(const span_t<type> &values)
    {
        return {.first = values.first, .count = values.count, .stride = values.stride};
    }

    namespace typed
    {
        template <typename type> struct own_each_t
        {
            each_t<type> _each;
        };

        template <typename given> struct each_of_t
        {
            static constexpr bool EACH = false;
        };
        template <typename type> struct each_of_t<each_t<type>>
        {
            static constexpr bool EACH = true;
        };
        template <typename type> struct each_of_t<own_each_t<type>>
        {
            static constexpr bool EACH = true;
        };
        template <typename given> inline constexpr bool EACH = each_of_t<given>::EACH;
        template <typename given> inline constexpr bool EACH<given &> = EACH<given>;
        template <typename given> inline constexpr bool EACH<const given> = EACH<given>;

        // What a parameter is of, and whether the script writes it.
        template <typename taken> struct element_t
        {
            using plain = taken;
            static constexpr bool WRITTEN = false;
            static constexpr bool SPAN = false;
        };
        template <typename taken> struct element_t<const taken &> : element_t<taken>
        {
        };
        template <typename taken> struct element_t<taken &>
        {
            using plain = taken;
            static constexpr bool WRITTEN = true;
            static constexpr bool SPAN = false;
        };
        template <typename taken> struct element_t<span_t<taken>>
        {
            using plain = span_t<taken>;
            static constexpr bool WRITTEN = false;
            static constexpr bool SPAN = true;
        };
        template <typename type> struct unwritten_t
        {
            using plain = type;
            static constexpr bool CONSTANT = false;
        };
        template <typename type> struct unwritten_t<const type>
        {
            using plain = type;
            static constexpr bool CONSTANT = true;
        };

        template <typename taken, typename given> counted_value_t of_each(const each_t<given> &each, bool owned)
        {
            using plain = typename element_t<taken>::plain;
            using held = typename unwritten_t<given>::plain;
            constexpr bool WRITTEN = element_t<taken>::WRITTEN;
            constexpr bool TEXT = same_t<plain, text_t>::SAME;
            constexpr bool OWNED = same_t<owned_t<plain>, held>::SAME;
            constexpr bool NUMBERS = number<plain>() != value_type_t::none && number<plain>() == number<held>() && !__is_enum(plain) && !__is_enum(held);
            static_assert(!element_t<taken>::SPAN, "a batch has no span for each element: give one that is the same for all, or an entry over spans to `call`");
            static_assert(element_t<taken>::SPAN || same_t<plain, held>::SAME || OWNED || (NUMBERS && !WRITTEN), "an `each` is of its parameter's own type, as the entry's signature has it");
            static_assert(!WRITTEN || !unwritten_t<given>::CONSTANT, "an entry writes this parameter, a `T &`: give it an `each` of values that aren't `const`");
            argument_kind_t kind = TEXT ? argument_kind_t::text : WRITTEN && (owned || OWNED) ? argument_kind_t::owned : argument_kind_t::value;
            if constexpr (WRITTEN)
            {
                kind = KIND<plain> == argument_kind_t::owned ? argument_kind_t::owned : kind;
            }
            return {.value = {.value = {.address = each.first, .size = static_cast<uint32_t>(sizeof(given)), .kind = kind}, .stride = each.stride}, .count = each.count};
        }

        // What a batch is given for a parameter, `each` or not; `passed`, a text's or a span's, lives until it has run.
        template <typename taken, typename given, bool EACH_ELEMENT = EACH<given>> struct batched_t
        {
            passed_t<taken> passed;

            batched_t(given &&value) : passed(static_cast<given &&>(value))
            {
            }
            counted_value_t value() const
            {
                return {.value = {.value = passed.argument(), .stride = 0}, .count = SAME_FOR_ALL};
            }
        };
        template <typename taken, typename given> struct batched_t<taken, given, true>
        {
            counted_value_t made;

            template <typename type> batched_t(const each_t<type> &each) : made(of_each<taken>(each, false))
            {
            }
            template <typename type> batched_t(const own_each_t<type> &each) : made(of_each<taken>(each._each, true))
            {
                static_assert(element_t<taken>::WRITTEN, "`owned` lends what an entry writes, a `T &`: give this parameter the `each` itself");
            }
            counted_value_t value() const
            {
                return made;
            }
        };

        // `values` a batch of an entry's signature, its parameters' and then its results'.
        template <typename signature> struct batch_line_t;
        template <typename result, typename... taken> struct batch_line_t<result(taken...)>
        {
            static constexpr uint32_t PARAMETER_COUNT = sizeof...(taken);
            static constexpr uint32_t RESULT_COUNT = received_t<result>::COUNT;

            static void put(const each_t<result> &results, counted_value_t *values)
            {
                if constexpr (RESULT_COUNT > 0)
                {
                    // An `each` of none may have no address; where one has no address and a count, `run_batch` says so.
                    alignas(result) uint8_t none[sizeof(result)];
                    argument_t places[RESULT_COUNT] = {};
                    received_t<result>::put(results.first != nullptr ? results.first : reinterpret_cast<result *>(none), places);
                    for (uint32_t index = 0; index < RESULT_COUNT; index++)
                    {
                        places[index].address = results.first != nullptr ? places[index].address : nullptr;
                        values[index] = {.value = {.value = places[index], .stride = results.stride}, .count = results.count};
                    }
                }
            }
            template <typename... given> static call_status_t run(context_t *context, const call_options_t &options, function_t function, const each_t<result> &results, const batched_t<taken, given> &...each)
            {
                counted_value_t values[PARAMETER_COUNT + RESULT_COUNT + 1] = {each.value()..., {}};
                put(results, values + PARAMETER_COUNT);
                return run_counted(context, function, values, PARAMETER_COUNT + RESULT_COUNT, options);
            }
        };
    } // namespace typed

    template <typename type> typed::own_each_t<type> owned(const each_t<type> &values)
    {
        return {._each = values};
    }

    template <typename result, typename... taken, typename results_t, typename... given>
        requires(!typed::same_t<result, void>::SAME)
    [[nodiscard]] call_status_t run_batch(context_t *context, const call_options_t &options, const entry_t<result(taken...)> &entry, const results_t &results, given &&...values)
    {
        static_assert(typed::same_t<results_t, each_t<result>>::SAME, "a batch gives a result for each element: an `each` of the entry's result type comes first");
        static_assert(sizeof...(given) == sizeof...(taken), "a batch is given a value or an `each` for each parameter of its entry's signature, after where its results go");
        if constexpr (sizeof...(given) == sizeof...(taken) && typed::same_t<results_t, each_t<result>>::SAME)
        {
            return typed::batch_line_t<result(taken...)>::template run<given...>(context, options, entry.function, results, typed::batched_t<taken, given>(static_cast<given &&>(values))...);
        }
    }
    template <typename... taken, typename... given> [[nodiscard]] call_status_t run_batch(context_t *context, const call_options_t &options, const entry_t<void(taken...)> &entry, given &&...values)
    {
        static_assert(sizeof...(given) == sizeof...(taken), "a batch is given a value or an `each` for each parameter of its entry's signature");
        static_assert((typed::EACH<given> || ...), "a batch runs over an `each(...)`: with none it is a `call`");
        if constexpr (sizeof...(given) == sizeof...(taken))
        {
            return typed::batch_line_t<void(taken...)>::template run<given...>(context, options, entry.function, {}, typed::batched_t<taken, given>(static_cast<given &&>(values))...);
        }
    }
    template <typename signature, typename... given> [[nodiscard]] call_status_t run_batch(context_t *context, const entry_t<signature> &entry, given &&...values)
    {
        return run_batch(context, call_options_t{}, entry, static_cast<given &&>(values)...);
    }

    enum class trap_kind_t : uint32_t
    {
        none = 0,
        integer_overflow,
        division_by_zero,
        shift_out_of_range,
        conversion_out_of_range,
        assertion_failed,
        budget_exhausted,
        stack_overflow,
        out_of_memory, // a call's frame, or an entry's, that the context's allocator gave no room for
        none_unwrapped,    // `must` of an empty optional
        failure_unwrapped, // `must` of a failed result
        index_out_of_bounds, // a string's byte or slice outside it
        string_boundary,     // a string's slice whose end falls inside a character's bytes
        array_empty,         // `pop()` of an empty array
        empty_separator,     // `split("")`
        invalid_step,        // a `for` whose `by` step is zero when the loop starts
        negative_count,      // `reserve(count)` below 0
        empty_interface,     // a member called on an interface value that holds nothing, which only a host's memory makes
        host_trap,           // one of the host's own, by its name
        broken_promise,      // no trap of the script's: a function of the host's broke its declaration
    };

    // A trap, or one frame of its call stack: the function, the offset of its instruction that trapped or of its call
    // that the next frame is, and that instruction's position; no position without debug info. A frame of a function
    // with no source of its own, a built-in passed as a function value, has none: `has_source` false, its offset 0 and
    // no position, named alone. A frame that has a source still has a position only with debug info. Its texts are the
    // program's, valid while it is.
    struct trap_t
    {
        trap_kind_t kind;
        text_t name;     // "division_by_zero"
        text_t function; // the function's name
        uint32_t offset; // in words of the code it stands in: the function's own, or its caller's, where that holds it inlined
        position_t position;
        bool has_source; // false for a frame of a function with no source of its own
        bool has_element; // the frame is a batch's function, and `element` the one it ran for, from 0
        uint32_t element;
    };

    // The readers of the last trap, trap(), trap_frame() and render_trap(), read the program the last call ran, so a
    // host calls them only while that program lives, as it uses a function_t only while its program does.
    // render_trap's text is the context's, so a host that keeps a trap past its program renders it first.
    //
    // The last call's trap, at the innermost frame that has a source: kind none when it did not trap, or was
    // mismatched.
    trap_t trap(const context_t *context);
    // The call stack the last trap left: frame 0 the innermost, the trap's own, and the last the entry. The kind and
    // name are the trap's on every frame.
    uint32_t trap_frame_count(const context_t *context);
    trap_t trap_frame(const context_t *context, uint32_t index); // all zero at an index past trap_frame_count
    // The last trap's message (docs/language/04 `assert`, 08 `must`): the bytes its `assert` or `must` made, copied
    // into the context's allocator before the call returned, so a reset of the call's allocator leaves it whole; valid
    // until the context's next call or its destruction. Of `budget_exhausted` it says which budget ran out, or that the
    // entry was interrupted. Empty when the trap carries none, and when its copy was refused, which trap_message_lost
    // then says; the trap is the same either way.
    text_t trap_message(const context_t *context);
    bool trap_message_lost(const context_t *context);
    // The last trap as text, a line for it and one for each frame it was called from, as "division_by_zero in inner at
    // main.pyco:3:13" and "  called from main at main.pyco:7:12", a frame with no source by its name alone
    // ("integer_overflow in abs"), the first line ending in ": " and its message when it carries one. The context's
    // until its next call; empty when it did not trap, or when the allocator refused.
    text_t render_trap(context_t *context);

    // ---- what a program declares ------------------------------------------------------------------------------------
    //
    // Everything the modules of a compiled program declare, exported or not, for an editor, a loader or a tool to read
    // ("Reflection" in docs/language/20-the-host.md): each module's in the order they are written, the root's first,
    // and after a module's last the instances of its generics that another declaration holds, `box[int]`. It is the
    // program's own memory, read by any number of threads and never written; a text or a value lives as long as the
    // program. A question about nothing, an index past the last, a declaration of none, gives nothing: all zero.
    //
    //     for (uint32_t index = 0; index < declaration_count(program); index++)
    //     {
    //         const declaration_t declared = declaration_at(program, index);
    //         if (has_annotation(program, declared, "on_hit"))
    //         {
    //             const entry_t<void(int32_t)> hit = find_entry<void(int32_t)>(program, declared);
    //         }
    //     }
    //
    // A program compiled `without_declarations` has none of this, and every count is 0: its code, its entries by their
    // names, and `type_info` of what a host gives them and is given stay as they are.

    enum class declared_t : uint32_t
    {
        none = 0,
        function,
        method,
        constant,
        structure,
        enumeration,
        interface,
        type, // a distinct type, or another name of one
    };

    enum class member_kind_t : uint32_t
    {
        none = 0,
        field,
        enum_case,
        payload_field, // a case's own
        parameter,     // a function's, or an interface's member's; a method's first is its receiver, `this`
        result,        // which has no name
        member,        // an interface's
        type_parameter,
    };

    enum class type_kind_t : uint32_t
    {
        none = 0,
        scalar, // `scalar` says which
        string,
        structure,
        enumeration, // `scalar` its integer; none where a case has a payload
        array,       // of `parts[0]`
        fixed_array, // `length` of `parts[0]`
        map,         // from `parts[0]` to `parts[1]`
        optional,    // of `parts[0]`
        result,      // `parts[0]`, none for none or several, `or parts[1]`
        vector,      // `length` of `scalar`; a matrix, `length` columns, each a `parts[0]`
        handle,
        interface,
        function, // never in memory, so of no size
        distinct, // over `parts[0]`
        span,     // of `parts[0]`
    };

    // A declaration. A method's name is what `find` takes, `mover.update`. A generic has no type, and its members none:
    // they say what their author wrote. An instance is a generic with its types filled in, and its documentation and
    // its annotations are its generic's, its members' too.
    struct declaration_t
    {
        text_t name;
        text_t module;        // its module's path, `physics.queries`
        text_t documentation; // the comment lines above it, without their `#`s, each ended by the next one's start
        declared_t kind;
        bool exported;
        bool entry; // `find` finds it: a function or a method of the root module's, and no generic
        bool generic;
        bool instance;
        host_type_t type; // a type's own, a constant's; none for a function's
        uint32_t member_count;
        uint32_t _index; // 1 plus its place
    };

    struct member_t
    {
        text_t name;
        text_t written; // its type as its author wrote it; a type parameter's its constraints; an instance's its type's name
        text_t documentation;
        member_kind_t kind;
        host_type_t type;      // none in a generic, and for a case, an interface's member and a type parameter
        uint32_t offset;       // a field's from its struct's start, a payload's from its enum's value's
        uint64_t value;        // a case's: its integer's bits, or its place, its tag, where a case has a payload; 0 in a generic
        parameter_mode_t mode; // a parameter's
        uint32_t member_count;
        uint32_t _index; // 1 plus its place
        uint32_t _noted; // the same of the one its documentation and annotations are of
    };

    struct type_info_t
    {
        text_t name; // as a signature has it, `[]int`; a type of another module's than the root with its module's path
        type_kind_t kind;
        value_type_t scalar;
        uint32_t length;
        host_type_t parts[2];
        uint32_t size;
        uint32_t alignment;
        bool has_default; // false for an interface, a function and what holds one
        bool zero_is_default; // the default is all zero bytes, so clearing memory makes it
    };

    // An annotation. Its values lie as the host's own struct does, and are read by it alone (`find_annotation`), null
    // for one with no parameters.
    struct annotation_t
    {
        text_t name; // `range`
        const void *values;
        uint32_t size;
    };

    uint32_t declaration_count(const program_t *program);
    declaration_t declaration_at(const program_t *program, uint32_t index);
    // What made a type: none for a number, an array or a type of the host's.
    declaration_t declaration_of(const program_t *program, host_type_t type);
    // Where its name stands, all zero in a program with no debug information.
    position_t declared_at(const program_t *program, const declaration_t &declaration);
    type_info_t type_info(const program_t *program, host_type_t type);
    // The value of a constant that carries an annotation, as memory of its type; null for any other, and for one larger
    // than a program holds whole.
    const void *value_of(const program_t *program, const declaration_t &declaration);

    // A field, a case, a parameter or a result; a case's payload and an interface's member's parameters and results.
    member_t member_at(const program_t *program, const declaration_t &declaration, uint32_t index);
    member_t member_at(const program_t *program, const member_t &member, uint32_t index);

    // The annotations of a declaration or a member, in the order they are written; and the `which`-th of one name, from
    // 0, or none.
    uint32_t annotation_count(const program_t *program, const declaration_t &declaration);
    uint32_t annotation_count(const program_t *program, const member_t &member);
    annotation_t annotation_at(const program_t *program, const declaration_t &declaration, uint32_t index);
    annotation_t annotation_at(const program_t *program, const member_t &member, uint32_t index);
    annotation_t annotation_named(const program_t *program, const declaration_t &declaration, const char *name, uint32_t which = 0);
    annotation_t annotation_named(const program_t *program, const member_t &member, const char *name, uint32_t which = 0);
    // Whether one of that name stands there: the way to ask for one with no parameters.
    template <typename declared> bool has_annotation(const program_t *program, const declared &on, const char *name)
    {
        return annotation_named(program, on, name).name.length > 0;
    }
    // Its values by the struct the host registered it with; null when there is none, or it is another's size.
    template <typename annotation, typename declared> const annotation *find_annotation(const program_t *program, const declared &on, const char *name, uint32_t which = 0)
    {
        const annotation_t found = annotation_named(program, on, name, which);
        return found.size == sizeof(annotation) ? static_cast<const annotation *>(found.values) : nullptr;
    }

    // An entry by its declaration, as `find` and `find_entry` give one by its name.
    [[nodiscard]] function_t find(const program_t *program, const declaration_t &declaration, const char *signature, reason_t *why = nullptr);
    [[nodiscard]] function_t find(const program_t *program, const declaration_t &declaration, const entry_row_t *entry, reason_t *why = nullptr); // whose name it doesn't read
    template <typename signature> [[nodiscard]] entry_t<signature> find_entry(const program_t *program, const declaration_t &declaration, reason_t *why = nullptr)
    {
        using line = typed::entry_line_t<signature>;
        const entry_row_t row = line::row(nullptr, true);
        const function_t found = find(program, declaration, &row, why);
        typed::asked_t asked = {};
        const layout_check_t check = {.program = program, .why = why, ._type = nullptr, ._outer = nullptr, ._asked = &asked};
        return {.function = found._of != nullptr && line::held(check) ? found : function_t{}};
    }
} // namespace pyco_script
