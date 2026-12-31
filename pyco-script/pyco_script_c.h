#ifndef PYCO_SCRIPT_C_H
#define PYCO_SCRIPT_C_H
// pyco_script_c.h - Pyco Script's public API for C, and for every language that can call C.
//
// Everything a C++ host does by pyco_script.h's plain functions, by the same library: a host offers its scripts
// modules of types, functions, constants, events and annotations, compiles a program with its diagnostics, reads what
// the program declares, calls its functions, one at a time or over the host's own arrays, and reads a trap back. Each
// function here is one call of the C++ function of the same words, and each struct is that one's, member by member, so
// a host written in both languages may hand what one half made to the other.
//
// It is C99, which a C++ compiler takes too, and includes nothing of Pyco Script's. What holds for all of it:
//
//   - A name is C++'s after `pyco_script_`, and a constant's after `PYCO_SCRIPT_`. C has one function of a name, so
//     where C++ has several, each says here what it is of: `pyco_script_destroy_host`, `pyco_script_destroy_context`.
//   - An enum's value is a `uint32_t`, with its names beside it. In these words a constant goes by its last ones, where
//     it is clear whose they are: `mismatched` is PYCO_SCRIPT_CALL_STATUS_MISMATCHED.
//   - A `bool` is one byte wherever it stands, in a struct, as an argument and as a result.
//   - A struct is filled in from zero, `pyco_script_call_options_t options = {0};` in C and `= {}` in C++: a member
//     left at zero is that member's default.
//   - What may be null: a function's options, for every default; `why`, for no reason; a row, which is refused as a
//     wrong one is; a declaration or a member, which is then none; and what is given to the functions that destroy a
//     host, a compiler, a program or a context, which then do nothing. Any other pointer points at something, unless
//     its own words say more.
//   - A struct of 16 bytes or fewer is taken and given by value, a larger one by a pointer to where it stands.
//   - A member whose name begins with `_` is the library's own, copied with its struct and never written. A function, a
//     module, a type or a trap of the host's whose members are all zero is none, and that is all a host reads in one:
//     `if (update._of == NULL)`.
//   - A result that says how a call ended, a status, a found function, a pointer or a `bool`, is there to be looked at:
//     dropping one is a mistake in the host.
//
// **Nothing leaves a function of the host's that a script called but its return.** A `longjmp` past it, a C++ exception
// or another language's own way out would leave the script's entry begun for ever. A binding catches what its language
// throws, and raises a trap (`pyco_script_raise`) for it.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Raised whenever a struct, a constant or a function of this header changes. A host that finds the library by name
// holds it to what `pyco_script_c_version` gives, since nothing else tells it that the two are of one version.
#define PYCO_SCRIPT_C_VERSION 1

// The library reads and writes these structs by types of its own, which lie the same in memory. A compiler that
// optimizes the host and the library as one program has to be told so, or it may keep an old value of a member; MSVC
// takes nothing from a pointer's type, and needs no telling.
#if defined(__GNUC__) || defined(__clang__)
#define PYCO_SCRIPT_MAY_ALIAS __attribute__((__may_alias__))
#else
#define PYCO_SCRIPT_MAY_ALIAS
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    // The version of the library's own copy of this header: `PYCO_SCRIPT_C_VERSION` where the two agree.
    uint32_t pyco_script_c_version(void);

    // What the library makes and a host holds by a pointer alone.
    typedef struct pyco_script_host_t pyco_script_host_t;           // what a host offers its scripts
    typedef struct pyco_script_compiler_t pyco_script_compiler_t;   // a compiler context, one thread's at a time
    typedef struct pyco_script_program_t pyco_script_program_t;     // a compiled program, never written, shared by any number of threads
    typedef struct pyco_script_context_t pyco_script_context_t;     // an execution context, one thread's
    typedef struct pyco_script_host_call_t pyco_script_host_call_t; // a call in progress, good until the function it called returns

    // ---- allocation ---------------------------------------------------------------------------------------------

    // How Pyco Script gets memory: a host passes one of these wherever an allocator is asked for, and Pyco Script
    // never allocates any other way. A null pointer to one is the heap allocator below.
    //
    // What Pyco Script keeps to: `size` is never 0; `alignment` is a power of two of at most 4096; `reallocate` and
    // `free` are given a block's size and alignment as it was allocated, or last reallocated; no null and no block
    // twice goes to `free`; and an allocator is called from one thread at a time unless the host makes it safe for
    // more. What an allocator keeps to: a block at a multiple of `alignment`, or null when it can't give one, and
    // Pyco Script then fails the operation and changes nothing. `allocate` and `free` are required; with `reallocate`
    // null, a block is allocated anew, copied and freed.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_allocator_t
    {
        void *(*allocate)(void *user_data, size_t size, size_t alignment);
        void *(*reallocate)(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment);
        void (*free)(void *user_data, void *pointer, size_t size, size_t alignment);
        void *user_data;
    } pyco_script_allocator_t;

    // The C library's heap, at every alignment: what a null pointer means.
    const pyco_script_allocator_t *pyco_script_heap_allocator(void);

    // An allocator over a buffer of the host's, made for the values of one call (`run_allocator`): each block is taken
    // from the buffer's unused end, and refused once the buffer can't hold it, so the buffer's size is the most a
    // call's values take, and a run past it traps with out_of_memory. A free gives nothing back; the last block taken
    // grows in place. `pyco_script_reset_arena` frees every block at once, when nothing made from the arena is in use:
    // once the call it served has returned or trapped. The arena stays where it is while its allocator is in use, and
    // is one thread's at a time.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_arena_t
    {
        pyco_script_allocator_t allocator;
        uint8_t *buffer;
        size_t capacity; // the buffer's size in bytes
        size_t used;     // the bytes taken since the last reset, what aligning them took among them
        size_t last;     // where the last block taken begins; SIZE_MAX for none
    } pyco_script_arena_t;

    // An arena over `capacity` bytes at `buffer`, which the host keeps, and doesn't write, while the arena is used.
    void pyco_script_initialize_arena(pyco_script_arena_t *arena, void *buffer, size_t capacity);
    // The allocator to give to a call, or wherever one is taken; good while the arena stays where it is.
    const pyco_script_allocator_t *pyco_script_allocator_of(pyco_script_arena_t *arena);
    void pyco_script_reset_arena(pyco_script_arena_t *arena);

    // ---- text and values ----------------------------------------------------------------------------------------

    // Bytes held by whoever gives them, UTF-8 for a script's text, with no zero after them: a path, a file's text, a
    // name.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_text_t
    {
        const char *data;
        uint32_t length;
    } pyco_script_text_t;

// A text of a string literal, `pyco_script_text_t root = PYCO_SCRIPT_TEXT("main.pyco");`, and as an argument in C
// `(pyco_script_text_t)PYCO_SCRIPT_TEXT("main.pyco")`. Anything but a literal doesn't compile.
#define PYCO_SCRIPT_TEXT(literal) {"" literal "", sizeof("" literal "") - 1}

    // A type of a number or a `bool`: docs/language/03's scalars, 0 none.
    typedef uint32_t pyco_script_value_type_t;
    enum
    {
        PYCO_SCRIPT_VALUE_TYPE_NONE = 0,
        PYCO_SCRIPT_VALUE_TYPE_BOOLEAN,
        PYCO_SCRIPT_VALUE_TYPE_INT8,
        PYCO_SCRIPT_VALUE_TYPE_INT16,
        PYCO_SCRIPT_VALUE_TYPE_INT32,
        PYCO_SCRIPT_VALUE_TYPE_INT64,
        PYCO_SCRIPT_VALUE_TYPE_UINT8,
        PYCO_SCRIPT_VALUE_TYPE_UINT16,
        PYCO_SCRIPT_VALUE_TYPE_UINT32,
        PYCO_SCRIPT_VALUE_TYPE_UINT64,
        PYCO_SCRIPT_VALUE_TYPE_FLOAT32,
        PYCO_SCRIPT_VALUE_TYPE_FLOAT64
    };

    // A number, a `bool`, an enum's integer or a handle's 64 bits, each by its own member. The widest is the first, so
    // one made from `{0}` is 0 in every byte.
    typedef union PYCO_SCRIPT_MAY_ALIAS pyco_script_scalar_t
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
        float float32;
        double float64;
    } pyco_script_scalar_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_value_t
    {
        pyco_script_value_type_t type;
        pyco_script_scalar_t as;
    } pyco_script_value_t;

    // How a parameter is passed (docs/language/05, "Parameters").
    typedef uint32_t pyco_script_parameter_mode_t;
    enum
    {
        PYCO_SCRIPT_PARAMETER_MODE_VALUE = 0,
        PYCO_SCRIPT_PARAMETER_MODE_REFERENCE,        // `&`
        PYCO_SCRIPT_PARAMETER_MODE_MUTABLE_REFERENCE // `&mutable`
    };

    // A place in a program's source: its file's path, and its start's and end's line and column, from 1, a column
    // counted in characters. All zero for none.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_position_t
    {
        pyco_script_text_t file;
        uint32_t line;
        uint32_t column;
        uint32_t end_line;
        uint32_t end_column;
    } pyco_script_position_t;

    // ---- types a script and its host share --------------------------------------------------------------------------
    //
    // How a value of a script's type lies in memory ("Host layouts" in docs/language/20-the-host.md), and what a C
    // host writes for it:
    //
    //   int8 to uint64, int     int8_t to uint64_t, int32_t
    //   float, float64          float, double
    //   bool                    bool, 0 or 1
    //   vec2 to mat4            the structs below
    //   a struct                a struct of its fields in their order
    //   an enum                 its integer, int32_t unless it names another
    //   an enum with payloads   struct { uint32_t tag; union { struct { ... } first; struct { ... } second; } as; }
    //   [4]T                    T[4]
    //   [0]T, an empty struct   uint8_t, since C has no type of no size
    //   ?T                      struct { T held; bool present; }
    //   T or E                  struct { uint32_t tag; union { T held; E failed; } as; }, the tag 0 for `held`
    //   a handle                uint64_t
    //   a string                pyco_script_string_t
    //   []T, [K: V]             void *, read and made by the functions below alone
    //   an interface's value    void *[2], never read or made by a host
    //
    // Two are met at a call alone:
    //
    //   span[T]                 struct { T *first; uint32_t count; uint32_t stride; }, `stride` the size of a T
    //   several results         one after another, each a value of its own
    //
    // All zero bytes are a script's default of a number, a vector, a string, an array, a map, an optional and a handle,
    // and an interface's value that holds nothing.
    // A quaternion's and a matrix's is the identity, an enum's its first case, and a struct's what its fields say:
    // `pyco_script_initialize_value` writes any.

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_vector2_t // vec2
    {
        float x, y;
    } pyco_script_vector2_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_vector3_t // vec3
    {
        float x, y, z;
    } pyco_script_vector3_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_vector4_t // vec4
    {
        float x, y, z, w;
    } pyco_script_vector4_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_integer_vector2_t // ivec2
    {
        int32_t x, y;
    } pyco_script_integer_vector2_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_integer_vector3_t // ivec3
    {
        int32_t x, y, z;
    } pyco_script_integer_vector3_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_integer_vector4_t // ivec4
    {
        int32_t x, y, z, w;
    } pyco_script_integer_vector4_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_quaternion_t // quat
    {
        float x, y, z, w;
    } pyco_script_quaternion_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_matrix3_t // mat3, its columns
    {
        pyco_script_vector3_t columns[3];
    } pyco_script_matrix3_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_matrix4_t // mat4, its columns
    {
        pyco_script_vector4_t columns[4];
    } pyco_script_matrix4_t;

    // A script's `string`: one opaque value, all zero for the empty one. It is not copied by its bytes and kept, since
    // each holds a count: a host keeps one of its own by `pyco_script_copy` and `pyco_script_assign_text`.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_string_t
    {
        void *_block;
    } pyco_script_string_t;

    // ---- offering things to scripts ---------------------------------------------------------------------------------

    // Everything a host offers its scripts ("Host modules" in docs/language/20-the-host.md) is registered once and then
    // only read: the functions below that begin `pyco_script_add_` and `pyco_script_expect_`, by one thread at a time,
    // and then any number of compiles by any number of threads. A program keeps what it needs of its host, so a host
    // may be destroyed at any time but during a compile that was given it.

    // A module of a host's, which a script imports by its path. The zero module is none, and nothing can be added to
    // it.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_module_t
    {
        pyco_script_host_t *_host;
        uint32_t _index;
    } pyco_script_module_t;

    // A host with no module yet; null when the allocator refused. What is added to it, names, rows and values, is
    // copied, so it need last only the call.
    pyco_script_host_t *pyco_script_create_host(const pyco_script_allocator_t *allocator);
    void pyco_script_destroy_host(pyco_script_host_t *host);
    // Whether everything was taken. False for a null host, once anything was refused, and once something was added
    // after a program was compiled with the host. A compile given a host that isn't valid ends `bad_host`.
    bool pyco_script_is_valid(const pyco_script_host_t *host);
    // What was refused, a line for each, with its declaration and the reason; empty when nothing was. The host's, good
    // until the next thing added to it.
    pyco_script_text_t pyco_script_host_errors(const pyco_script_host_t *host);

    // Each function that adds something answers whether it was taken. A host may ignore the answer, since
    // `pyco_script_is_valid` and `pyco_script_host_errors` tell it all at the end; what was refused declares nothing.

    // The module `path`, `scene` or `physics.queries`. A refused one gives the zero module, and what is added to that
    // is refused without another word.
    pyco_script_module_t pyco_script_add_module(pyco_script_host_t *host, const char *path);

    // A type a script and its host share, said in one of two ways. As text, the way a script writes it:
    // `{.text = "vec3"}`, `{.text = "?scene.level"}`, `{.text = "[4]scene.node"}`, with every other member zero. **One
    // of the host's own is named by its module's whole path:** `physics.shapes.layer`, where a script that imported
    // `physics.shapes` writes `shapes.layer`. Or by its parts, for a binding that makes rows by itself: `form` with its
    // element, or the identity its own row was given. **A text is read as a signature reads what stands at its place:**
    // `span[int]`, `function(int) bool` and `int or scene.fault` are a parameter's or a result's alone.
    typedef uint32_t pyco_script_shared_form_t;
    enum
    {
        PYCO_SCRIPT_SHARED_FORM_WRITTEN = 0, // `text`
        PYCO_SCRIPT_SHARED_FORM_DECLARED,    // the type `identity` was given for; `text` is how the host's language writes it, for a reason
        PYCO_SCRIPT_SHARED_FORM_OPTIONAL,    // of `element`
        PYCO_SCRIPT_SHARED_FORM_FIXED,       // `length` of `element`
        PYCO_SCRIPT_SHARED_FORM_ARRAY,       // of `element`; a `text` the host's language calls it by, or null, is what `pyco_script_type_spelled` finds it by
        PYCO_SCRIPT_SHARED_FORM_MAP,         // from `element` to `value`, and the same
        PYCO_SCRIPT_SHARED_FORM_SPAN,        // of `element`: a parameter's alone, by `&` or `&mutable`
        PYCO_SCRIPT_SHARED_FORM_RESULT,      // `element or value`, what a success gives and what a failure does: a function's one result alone
        PYCO_SCRIPT_SHARED_FORM_FUNCTION     // a function's type, whose parts `identity` points at, a `pyco_script_function_type_t`: a parameter's alone, by value
    };

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_shared_type_t
    {
        const char *text;
        pyco_script_shared_form_t form;
        uint32_t length;
        const void *identity;
        const struct pyco_script_shared_type_t *element;
        const struct pyco_script_shared_type_t *value;
    } pyco_script_shared_type_t;

    // A field: its name, its type and the bytes from its struct's start, `offsetof`'s. A `size` that isn't 0,
    // `sizeof`'s, is held to its type's, so a field declared as one type over another of a different size is refused.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_field_row_t
    {
        const char *name;
        pyco_script_shared_type_t type;
        uint32_t offset;
        uint32_t size;
    } pyco_script_field_row_t;

    // A struct the host declares field by field; bytes no field names stay the host's own. `identity` is any address
    // that is this type's alone, by which `PYCO_SCRIPT_SHARED_FORM_DECLARED` finds it, and `spelling` how the host's
    // language writes the type, for a refusal's reason; each may be null, here and in the rows below.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_type_row_t
    {
        const char *name;
        uint32_t size;
        uint32_t alignment;
        const pyco_script_field_row_t *fields; // in any order
        uint32_t field_count;
        const void *identity;
        const char *spelling;
    } pyco_script_type_row_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_case_row_t
    {
        const char *name;
        uint64_t value; // its bits, a negative one's sign-extended
    } pyco_script_case_row_t;

    // An enum without payloads over an integer type. Its first case is a script's default.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_enum_row_t
    {
        const char *name;
        pyco_script_value_type_t integer;
        const pyco_script_case_row_t *cases;
        uint32_t case_count;
        const void *identity;
        const char *spelling;
    } pyco_script_enum_row_t;

    // A handle: 64 bits that name something of the host's, which a script copies, compares and keeps and never reads.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_handle_row_t
    {
        const char *name;
        const void *identity;
        const char *spelling;
    } pyco_script_handle_row_t;

    // A constant: its `value` as its type lies in memory, `size` bytes of it, and for a string its UTF-8 bytes.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_constant_row_t
    {
        const char *name;
        pyco_script_shared_type_t type;
        const void *value;
        uint64_t size;
    } pyco_script_constant_row_t;

    bool pyco_script_add_type(pyco_script_module_t module, const pyco_script_type_row_t *type);
    bool pyco_script_add_enum(pyco_script_module_t module, const pyco_script_enum_row_t *enumeration);
    bool pyco_script_add_handle(pyco_script_module_t module, const pyco_script_handle_row_t *handle);
    bool pyco_script_add_constant(pyco_script_module_t module, const pyco_script_constant_row_t *constant);

    // ---- functions ----

    // What a function of the host's may do to it ("Effects" in docs/language/20-the-host.md), which is the host's word:
    // one that says less than the function does makes a program's result depend on how it was optimized.
    typedef uint32_t pyco_script_effect_t;
    enum
    {
        PYCO_SCRIPT_EFFECT_WRITES = 0,     // may change the host: every call happens, in order
        PYCO_SCRIPT_EFFECT_READS,          // only looks at it: a call whose result nobody uses may be dropped
        PYCO_SCRIPT_EFFECT_PURE,           // depends on its arguments alone: equal calls may be made once
        PYCO_SCRIPT_EFFECT_MAY_CALL_SCRIPT // may run script code before it returns
    };

    // A trap of the host's own, `scene.no_parent`, which its functions may raise: each names those it does. The zero
    // trap is none. It is known by its name alone, whole, so one made for a host serves every host that declares that
    // name.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_host_trap_t
    {
        uint64_t _name;
    } pyco_script_host_trap_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_parameter_row_t
    {
        const char *name; // for a diagnostic, or null
        pyco_script_shared_type_t type;
        pyco_script_parameter_mode_t mode;
        bool in_place; // the function writes what it is lent where it stands, so none that holds a string, an array or a map
    } pyco_script_parameter_row_t;

    // A function's type by its parts, a `pyco_script_shared_type_t`'s of the form `function`: its parameters, whose
    // names say nothing, and its results.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_function_type_t
    {
        const pyco_script_parameter_row_t *parameters;
        uint32_t parameter_count;
        const pyco_script_shared_type_t *results;
        uint32_t result_count;
    } pyco_script_function_type_t;

    // A function of the host's. Its signature is a text, a function's type as a script writes it with its parameters
    // named, `function(target scene.node, &mutable near span[scene.node]) (int, bool)`; or, where `signature` is null,
    // its parameters' and results' rows. `called` gets `function_data` as it stands here, and reads its arguments and
    // gives its results by the functions under "inside a function a script called".
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_function_row_t
    {
        const char *name;
        const char *signature;
        const pyco_script_parameter_row_t *parameters;
        uint32_t parameter_count;
        const pyco_script_shared_type_t *results;
        uint32_t result_count;
        void (*called)(pyco_script_host_call_t *call, void *function_data);
        void *function_data;
        pyco_script_effect_t effect;
        const pyco_script_host_trap_t *traps; // those it may raise, and no other
        uint32_t trap_count;
    } pyco_script_function_row_t;

    // What a script tells the host by `emit scene.left(node)` ("Events and emit" in docs/language/20-the-host.md): its
    // signature as a function's row has it, but each parameter by value, none a span or a function, and no result.
    // `received` is called at each `emit`, in the order the script emits them, and reads its arguments while it runs,
    // as any function of the host's does. It starts no entry and raises no trap. Null for a host that doesn't listen:
    // the script works out the arguments all the same.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_event_row_t
    {
        const char *name;
        const char *signature;
        const pyco_script_parameter_row_t *parameters;
        uint32_t parameter_count;
        void (*received)(pyco_script_host_call_t *call, void *function_data);
        void *function_data;
    } pyco_script_event_row_t;

    // Field syntax over two functions, on a handle: `get` takes the handle and gives the property's type, and `set`
    // takes both. Their own names are not read. A `set` that is all zero is none, and the property read-only.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_property_row_t
    {
        const char *name;
        pyco_script_function_row_t get;
        pyco_script_function_row_t set;
    } pyco_script_property_row_t;

    bool pyco_script_add_function(pyco_script_module_t module, const pyco_script_function_row_t *function);
    // A method of its first parameter's type: a handle, taken by value, or a struct the host declared.
    bool pyco_script_add_method(pyco_script_module_t module, const pyco_script_function_row_t *method);
    bool pyco_script_add_property(pyco_script_module_t module, const pyco_script_property_row_t *property);
    bool pyco_script_add_event(pyco_script_module_t module, const pyco_script_event_row_t *event);
    pyco_script_host_trap_t pyco_script_add_trap(pyco_script_module_t module, const char *name);

    // ---- entry points ----

    // A function the host will call: `update`, or a method, `mover.update`, its type the script's own. Its signature is
    // a text, `function(&mutable this main.mover, dt float) int`, or its parameters' and results' rows; a type the
    // script declares goes by its name, with the root module's path or without. With `any_results` it may give what it
    // does, and the signature names no result.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_entry_row_t
    {
        const char *name;
        const char *signature;
        const pyco_script_parameter_row_t *parameters;
        uint32_t parameter_count;
        const pyco_script_shared_type_t *results;
        uint32_t result_count;
        bool any_results;
        bool optional; // a program without it is right too
    } pyco_script_entry_row_t;

    // An entry point the host expects of each program compiled with it: one that is missing is an error of the
    // script's, E2006, and one of another signature E2007, which says the one expected. What it holds a script to is
    // what `pyco_script_find_row` finds a function by.
    bool pyco_script_expect_entry(pyco_script_host_t *host, const pyco_script_entry_row_t *entry);

    // ---- annotations ----

    // What an annotation may stand on (docs/language/19), as many as are named together.
    enum
    {
        PYCO_SCRIPT_ON_FUNCTION = 1,
        PYCO_SCRIPT_ON_METHOD = 2,
        PYCO_SCRIPT_ON_CONSTANT = 4,
        PYCO_SCRIPT_ON_STRUCT = 8,
        PYCO_SCRIPT_ON_ENUM = 16,
        PYCO_SCRIPT_ON_CASE = 32, // an enum's
        PYCO_SCRIPT_ON_INTERFACE = 64,
        PYCO_SCRIPT_ON_MEMBER = 128, // an interface's
        PYCO_SCRIPT_ON_TYPE = 256,   // another name of a type, or a distinct one
        PYCO_SCRIPT_ON_FIELD = 512,  // a struct's, or a case's payload's
        PYCO_SCRIPT_ON_PARAMETER = 1024
    };

    // A parameter of an annotation, as a field of the host's struct that holds one use's arguments. `left_out` is what
    // it holds where a script leaves it out, a value as a constant's is, a string's its text; null for one that a
    // script must give.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_annotation_parameter_row_t
    {
        const char *name;
        pyco_script_shared_type_t type;
        uint32_t offset;
        uint32_t size;
        const void *left_out;
        uint64_t left_out_size;
    } pyco_script_annotation_parameter_row_t;

    // An annotation, `@range(0.0, 20.0)`: its name without the `@`, which may be a word of the language, and its
    // parameters in the order a script gives them. Its types are the host's and the language's, each one a constant can
    // hold, with no map among them. `targets` are PYCO_SCRIPT_ON_*, 0 for all. The compiler holds every use to it.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_annotation_row_t
    {
        const char *name;
        uint32_t size; // the struct's, whose bytes no parameter names are the host's own
        uint32_t alignment;
        const pyco_script_annotation_parameter_row_t *parameters;
        uint32_t parameter_count;
        uint32_t targets;
        bool repeatable;
    } pyco_script_annotation_row_t;

    bool pyco_script_add_annotation(pyco_script_host_t *host, const pyco_script_annotation_row_t *annotation);
    // Every function of the root module that carries the annotation is an entry point of this signature: one that isn't
    // is an error of the script's, E2007. `entry` has no name of its own, and is never missing.
    bool pyco_script_expect_annotated(pyco_script_host_t *host, const char *annotation, const pyco_script_entry_row_t *entry);

    // ---- a type to make values of ----

    // A type by which an array, a map or a value of the host's own is made, asked for once and kept. It is known by its
    // name alone, `[]scene.node`, so it serves every host that declares that name, with this one gone too. The zero
    // type is none, a refused one's.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_host_type_t
    {
        uint64_t _name;
    } pyco_script_host_type_t;

    // A type of the host's, its own or one made of others; a script's own is `pyco_script_type_of_program`'s.
    pyco_script_host_type_t pyco_script_type_of_host(pyco_script_host_t *host, const pyco_script_shared_type_t *type);
    // One by its name, as a script writes it whole: `[]scene.node`, `[string: main.mover]`, the root module's path
    // before a type of its own or not; or what a row gave as its `text`. It asks nobody whether there is such a type:
    // what is given it finds out. Where two types are called so, as an array of each of two files' own `spot` is, the
    // two functions that ask for a type tell them apart, and this one can't.
    pyco_script_host_type_t pyco_script_type_spelled(const char *spelling);

    // ---- compiling ----------------------------------------------------------------------------------------------

    // Where a program's files come from, so Pyco Script assumes no file system: the host lists a directory and reads a
    // file, each path from the program's root with `/` between its names. What they give stays unchanged until the
    // compile returns; a program keeps its own copy of what it needs.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_source_files_t
    {
        void *user_data;
        // Calls `found(list, path)` for each `.pyco` file directly in `directory`, `gfx` or empty for the root, in any
        // order, and stops when it returns false, which it does when Pyco Script's allocator refused. A directory that
        // does not exist has none. False when `found` was refused.
        bool (*list)(void *user_data, pyco_script_text_t directory, void *list, bool (*found)(void *list, pyco_script_text_t path));
        // A listed file's text; false when it can't be read.
        bool (*read)(void *user_data, pyco_script_text_t path, pyco_script_text_t *text);
    } pyco_script_source_files_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_compiler_options_t
    {
        const pyco_script_allocator_t *allocator; // null: the heap
    } pyco_script_compiler_options_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_compile_options_t
    {
        pyco_script_text_t root; // the root module's file, `main.pyco`
        pyco_script_source_files_t files;
        bool unoptimized;        // a test's: the passes left out
        bool without_debug_info; // no source positions, so a trap gives its function and its offset alone
        // Nothing of what the program declares, which is a sixth to a third of a program: every count of
        // "what a program declares" is 0, and a value can't be carried to it or from it (`pyco_script_copy_across`).
        bool without_declarations;
        // What each part of the program's code costs kept beside it, up to a fifth more memory, so its entries may have
        // a work budget (`pyco_script_call_options_t`): without it one that has is `mismatched`.
        bool work_budgets;
        bool warnings_as_errors; // a warning keeps its code and becomes an error
        // A test's: the steps a constant may take at compile time, 0 for the language's (docs/language/18).
        uint64_t compile_time_steps;
        // What the program may import beside its own modules; null for nothing. The first compile given a host closes
        // it: anything added to it after that is refused, and makes it one that isn't valid.
        pyco_script_host_t *host;
    } pyco_script_compile_options_t;

    typedef uint32_t pyco_script_compiled_t;
    enum
    {
        PYCO_SCRIPT_COMPILED_NONE = 0,
        PYCO_SCRIPT_COMPILED_COMPILED,    // `*program` holds the program, which the host destroys
        PYCO_SCRIPT_COMPILED_FAILED,      // the diagnostics hold an error
        PYCO_SCRIPT_COMPILED_UNSUPPORTED, // the program uses what this version hasn't yet, which `pyco_script_unsupported_feature` names
        PYCO_SCRIPT_COMPILED_REFUSED,     // the allocator refused, which is no fault of the source; it lists no diagnostics
        PYCO_SCRIPT_COMPILED_FAULTED,     // Pyco Script broke one of its own rules, which `pyco_script_fault` says: a bug to report
        PYCO_SCRIPT_COMPILED_BAD_HOST     // `options.host` isn't valid: `pyco_script_host_errors` says why, and no source was read
    };

    typedef uint32_t pyco_script_severity_t;
    enum
    {
        PYCO_SCRIPT_SEVERITY_NONE = 0,
        PYCO_SCRIPT_SEVERITY_ERROR,
        PYCO_SCRIPT_SEVERITY_WARNING
    };

    // One diagnostic of the last compile; its texts are the compiler's until its next.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_diagnostic_t
    {
        pyco_script_text_t code; // `E0201`
        pyco_script_severity_t severity;
        pyco_script_position_t position;
        pyco_script_text_t message;
    } pyco_script_diagnostic_t;

    // A compiler; null when its allocator refused. The programs it compiled outlive it.
    pyco_script_compiler_t *pyco_script_create_compiler(const pyco_script_compiler_options_t *options);
    void pyco_script_destroy_compiler(pyco_script_compiler_t *compiler);

    // Compiles the program whose root module is `options->root`. Its diagnostics are the compiler's until its next
    // compile; `*program` is set only when it compiled.
    pyco_script_compiled_t pyco_script_compile(pyco_script_compiler_t *compiler, const pyco_script_compile_options_t *options, pyco_script_program_t **program);
    // The same of a program that is one text in memory: its one file is named `options->root`, or `main.pyco` when that
    // is empty, and `options->files` is unused, so an import of any other module is E1702. The text stays unchanged
    // until it returns.
    pyco_script_compiled_t pyco_script_compile_text(pyco_script_compiler_t *compiler, pyco_script_text_t text, const pyco_script_compile_options_t *options, pyco_script_program_t **program);

    // The last compile's diagnostics; none when it was refused, whatever it had reported by then.
    uint32_t pyco_script_diagnostic_count(const pyco_script_compiler_t *compiler);
    // The diagnostic at `index`, in the list's order; all zero at an index past the last.
    void pyco_script_diagnostic(const pyco_script_compiler_t *compiler, uint32_t index, pyco_script_diagnostic_t *diagnostic);
    // The same for people, with their source lines, labels, notes and fixes; or as JSON, in the shape
    // docs/language/README gives. The compiler's until its next compile; empty when the allocator refused.
    pyco_script_text_t pyco_script_diagnostics_text(pyco_script_compiler_t *compiler);
    pyco_script_text_t pyco_script_diagnostics_json(pyco_script_compiler_t *compiler);
    // What the last compile found unsupported, or broke of its own rules; empty for none.
    pyco_script_text_t pyco_script_unsupported_feature(const pyco_script_compiler_t *compiler);
    pyco_script_text_t pyco_script_fault(const pyco_script_compiler_t *compiler);

    // Destroys a program no context is running. What a context still holds of it stays good, the results of its last
    // entry and its trap's report, so the program's allocator gets its memory back when the last of those is gone,
    // maybe later than this and on that context's thread; `pyco_script_release_results` lets go of them now.
    void pyco_script_destroy_program(pyco_script_program_t *program);

    // ---- calling ------------------------------------------------------------------------------------------------

    // A function of a program, found once by its name and called as often as a host likes while the program lives; or
    // one that a script gave a function of the host's (`pyco_script_argument_function`), good until that has returned,
    // on its context alone. None where `_of` is null.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_function_t
    {
        const void *_of;
        uint32_t _index;
        uint32_t _call;
    } pyco_script_function_t;

    // Why a function wasn't found, or a value not made, in its caller's memory: one sentence, cut at a whole character
    // where it is longer. Its text is `length` bytes, 507 at most, and a zero after them; `length` is 0 where nothing
    // went wrong.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_reason_t
    {
        uint32_t length;
        char text[508];
    } pyco_script_reason_t;

    // The function `name` a host can call, any function of the root module's and any method of its types, exported or
    // not, when `signature` is its own: a text as a script writes it, each parameter's name before its type,
    // `function(&mutable this main.mover, dt float) int`. A type of a script's is written with its module's path; the
    // root module's own with it or without. None for any other, with the reason in `*why`, so a call is never made with
    // the wrong types. No generic function is found, no async one, and none that takes a function value. Any number of
    // threads may ask at once.
    pyco_script_function_t pyco_script_find(const pyco_script_program_t *program, const char *name, const char *signature, pyco_script_reason_t *why);
    // The same by the row a host expects it by (`pyco_script_expect_entry`).
    pyco_script_function_t pyco_script_find_row(const pyco_script_program_t *program, const pyco_script_entry_row_t *entry, pyco_script_reason_t *why);

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_context_options_t
    {
        const pyco_script_allocator_t *allocator; // null: the heap
        uint32_t recursion_limit;                 // how deeply calls nest, the entry one level: 0 is 1024, unless the library was built with another
        uint64_t step_budget;                     // 0 for none: an entry runs until it returns, traps or is interrupted
        uint64_t work_budget;                     // 0 for none: an entry's work isn't counted; one of the call's options for the others
        uint32_t register_capacity;               // the registers it begins with, which grow as they are needed: 0 is 4096, unless the library was built with another
        void *user_data;                          // the host's own, which `pyco_script_user_data` gives each of its functions a script calls
        // What the maps of the context's entries place their keys under. Nothing a script sees turns on it but the work
        // a lookup takes: a program that knows it can choose keys that all fall on one place. So a host that runs
        // scripts it doesn't trust sets a random one.
        uint64_t hash_seed;
    } pyco_script_context_options_t;

    // An execution context; null when its allocator refused.
    pyco_script_context_t *pyco_script_create_context(const pyco_script_context_options_t *options);
    void pyco_script_destroy_context(pyco_script_context_t *context);
    // The limits of the context's next entries, 0 their defaults as in the options: asked for by a function of the
    // host's while an entry runs, the next the host itself starts, never the one that runs nor one inside it.
    void pyco_script_set_limits(pyco_script_context_t *context, uint32_t recursion_limit, uint64_t step_budget, uint64_t work_budget);
    // The one function a context takes from another thread: its running entry, and each it stands inside, or its next
    // traps with budget_exhausted at its next step or call.
    void pyco_script_interrupt(pyco_script_context_t *context);

    typedef uint32_t pyco_script_call_status_t;
    enum
    {
        PYCO_SCRIPT_CALL_STATUS_NONE = 0,
        PYCO_SCRIPT_CALL_STATUS_RETURNED,       // each result stands at its address
        PYCO_SCRIPT_CALL_STATUS_TRAPPED,        // `pyco_script_trap` says which and where, with the call stack
        PYCO_SCRIPT_CALL_STATUS_MISMATCHED,     // the function, or a value isn't what it takes, and `pyco_script_trap_message` says why: nothing ran, or of a batch the elements before the one that holds it
        PYCO_SCRIPT_CALL_STATUS_BROKEN_PROMISE, // a function of the host's did what its row doesn't allow: `pyco_script_trap` says where, `pyco_script_trap_message` what
        PYCO_SCRIPT_CALL_STATUS_BUSY            // a function of the host's that isn't `may_call_script` called this while an entry of the context ran: nothing ran, and that entry ends `broken_promise`
    };

    // What an entry takes and gives, by its address: one for each of its parameters and then one for each of its
    // results, in the order its signature has them. An address is at its type's alignment; a `&mutable` parameter's and
    // a result's is where the entry writes.
    typedef uint32_t pyco_script_argument_kind_t;
    enum
    {
        PYCO_SCRIPT_ARGUMENT_KIND_VALUE = 0, // as its type lies in memory; for a span, its three members
        PYCO_SCRIPT_ARGUMENT_KIND_TEXT,      // a `pyco_script_text_t`, where the parameter is a string by value or by `&`: the entry makes its own copy
        PYCO_SCRIPT_ARGUMENT_KIND_OWNED      // a value of the host's own that holds its strings, arrays and maps itself, a state or an array it copied: what an entry is lent by `&mutable` it then writes where it stands
    };

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_argument_t
    {
        const void *address;
        uint32_t size; // the value's, or a `pyco_script_text_t`'s: held to the signature's, so a call never reads past what it was given
        pyco_script_argument_kind_t kind;
    } pyco_script_argument_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_call_options_t
    {
        // Gives every value the call makes, its strings, arrays, maps and interface values, and the scratch of its
        // sorts, comparisons and text forms; null for the context's, or the other's for an entry inside another. It
        // gets each back by the time the call returns or traps, so a host may reset an arena after each call instead.
        // So an entry that leaves its host a string, an array or a map, as a result or in what it is lent by
        // `&mutable`, takes none and is `mismatched`. The context's stacks and a trap's message stay the context's
        // allocator's.
        const pyco_script_allocator_t *run_allocator;
        // This entry's own, 0 the context's. An entry inside another given one is bounded by it alone, its steps not
        // counted in the other's; given none, it counts on in the other's and has what that one has left.
        uint64_t step_budget;
        // The same of its work, which bounds its time where steps bound its turns and its calls: each instruction a
        // unit, about the time of a plain one, and what a longer operation costs as many more. Its program is one
        // compiled with `work_budgets`. An entry inside one whose work is counted is counted too, whatever it is given,
        // so its program is such a one as well; and an entry that has no work budget, nor stands in one that has, pays
        // nothing for it.
        uint64_t work_budget;
    } pyco_script_call_options_t;

    // Calls `function` with `values`, `count` of them: one for each of its parameters and then one for each of its
    // results.
    //
    // Nothing runs where a value isn't what the signature has: of another size, at no address or one of no multiple of
    // its type's alignment, holding a byte its type has no value for, a text that is no UTF-8; or where something the
    // entry writes lies over anything else it is given but by value: of that the entry has a copy of its own.
    // The call answers `mismatched`, and `pyco_script_trap_message` says which value and why.
    //
    // **A value that holds a string, an array, a map or an interface's value is its program's,** whose constants it may
    // name and whose types its blocks do: the program outlives it, but for what a context holds, which holds the
    // program too. An entry of another program is given a string as a text and the rest made anew.
    //
    // A struct, an array, a map or a string by value or by `&` stays the host's. By value the entry reads a copy of
    // its own; a large struct is given by `&`, which copies nothing. What is lent by `&` or `&mutable` stays as it is
    // until the entry has ended. **A result that holds a string, an array or a map is the host's to read until the next
    // entry on the context has ended,** for an entry inside another until the host's function that started it returns;
    // so it may be the next call's argument, and a host that keeps one longer copies it (`pyco_script_copy`). The
    // context gives it back, and the host nothing.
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
    // A function of the host's that is `may_call_script` may call this for the context that runs it
    // (`pyco_script_context_of`), and the entry stands inside the one that called it: on the same stack, so under the
    // same recursion limit, and at most 16 deep unless the library was built with another limit, past which it traps
    // with stack_overflow and nothing ran. It may be lent what the script lent that function, and nothing else the
    // entries outside it hold for writing. Its trap is that function's to read, to handle or to raise as one of its
    // own; what was read is gone once the function returns, or starts another entry.
    pyco_script_call_status_t pyco_script_call(pyco_script_context_t *context, pyco_script_function_t function, const pyco_script_argument_t *values, uint32_t count, const pyco_script_call_options_t *options);

    // ---- one function over many elements ---------------------------------------------------------------------------
    //
    // `pyco_script_run_batch` runs a function once for each of `count` elements of the host's own memory, in one entry:
    // exactly a loop of calls, element after element, at a fraction of their cost ("Batches" in
    // docs/language/20-the-host.md). A value is one of `pyco_script_call`'s with a stride: 0 for one that is the same
    // for every element, and else the distance in bytes from one element's to the next's, at least its type's size and
    // a multiple of its alignment, so a field of an array of the host's own structs is given by its address in the
    // first and the struct's size. A result has a place for each.
    //
    // **Nothing the function writes meets a byte of anything else it is lent, in any two elements.** One given by value
    // from element to element counts as one by `&` there, though each element has a copy of its own, since a later
    // version runs several elements at once. A `&mutable` that is the same for every element is a sum: each finds what
    // the one before it left; where it holds a string, an array or a map it is lent as `owned`.
    //
    // A trap, or an element that holds a byte its type has no value for, ends the batch at that element: those before
    // it are done, and `pyco_script_elements_done` says how many, so a host may go on after it.
    //
    // A value from element to element may hold a string, an array, a map or an interface's value: a `&mutable` one is
    // lent as `owned`, and a result's are the host's to read until the next entry on the context has ended, as a call's
    // are. A parameter that is a `span` is the same for every element.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_batch_value_t
    {
        pyco_script_argument_t value; // of the first element
        uint32_t stride;
    } pyco_script_batch_value_t;

    pyco_script_call_status_t pyco_script_run_batch(pyco_script_context_t *context, pyco_script_function_t function, uint32_t count, const pyco_script_batch_value_t *values, uint32_t value_count, const pyco_script_call_options_t *options);

// The same for values that each say how many elements they have, this for one that every element shares: a batch of
// that many where they agree, `mismatched` where two don't.
#define PYCO_SCRIPT_SAME_FOR_ALL UINT32_MAX

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_counted_value_t
    {
        pyco_script_batch_value_t value;
        uint32_t count;
    } pyco_script_counted_value_t;

    pyco_script_call_status_t pyco_script_run_counted(pyco_script_context_t *context, pyco_script_function_t function, const pyco_script_counted_value_t *values, uint32_t value_count, const pyco_script_call_options_t *options);
    // How many elements of the last batch are done, however it ended; 0 after a call.
    uint32_t pyco_script_elements_done(const pyco_script_context_t *context);

    // What the last entry that the host itself started has cost, entries inside it with it but for one that had a
    // budget of its own; after a trap what it had cost by then. Asked by a function of the host's while an entry runs:
    // what that one has cost so far, in the counts it is held to. A host that sets a budget measures here what its
    // scripts need, and leaves room: a later version of Pyco Script may count work otherwise, and so may a program
    // compiled otherwise. What ended an entry is counted with it: the step that its budget refused, so that `steps`
    // reads one past the budget, or all of a refused `sort`'s, which are counted together.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_spent_t
    {
        uint64_t steps;
        uint64_t work;     // 0 where it wasn't counted
        bool work_counted; // the entry had a work budget, or stood in one that had
    } pyco_script_spent_t;
    void pyco_script_spent(const pyco_script_context_t *context, pyco_script_spent_t *spent);

    // Gives back now what the last entry's results and what the host made since hold, and its trap's report, for a host
    // that destroys a program with its allocator and keeps the context; the next entry does it otherwise.
    void pyco_script_release_results(pyco_script_context_t *context);

    // ---- values made for an entry ----
    //
    // A string, an array or a map made for an entry of `program`, an argument or a part of one. **What is made between
    // entries is for the next one alone, and gone once that one has ended:** a host that passes a value twice makes it
    // twice, or copies it into memory of its own. What a function of the host's makes so, for an entry it starts, is
    // that call's. A type is one that the program's entry points or the functions it calls of its host's take, give or
    // hold: a host's, or a script's own.
    //
    // Each answers false, leaves what it was to write as it was and says the reason in `*why`, for any other type,
    // where the context's allocator refuses, where the value is past the most a script's may hold, where a text is no
    // UTF-8, and where an element, a key or a value is one its type doesn't have, as a `bool` of 2 is.
    bool pyco_script_make_text(pyco_script_context_t *context, pyco_script_text_t text, pyco_script_string_t *string, pyco_script_reason_t *why);
    // `array` points at the array's one opaque value, `type` is its own, `[]scene.node`, and `elements` its elements
    // side by side, `element_size` bytes each.
    bool pyco_script_make_array(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array, pyco_script_reason_t *why);
    // An entry put into the map at `map`, of `type`, over the one of its key: all zero is the empty map one begins
    // from. A script's own map stays as it is, and `map` is then another.
    bool pyco_script_insert_entry(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map, pyco_script_reason_t *why);

    // ---- values of the host's own -----------------------------------------------------------------------------------
    //
    // A value of a script's type that the host keeps from entry to entry, in memory of its own: a state, `mover`, or
    // an array it was given and means to keep. Its strings, arrays and maps are its own, and an entry that writes it is
    // lent it as `owned`. All its bytes zero are a value too, the empty one. A type is a script's by its name, with the
    // root module's path or without, or a host's: one that an entry point of the program, or a function it calls of its
    // host's, takes, gives or holds.
    //
    // **The program outlives them,** since a text a script wrote stands in it; and the contexts that share one have one
    // allocator, since a string goes back to the allocator of the context that lets go of it last. One value is one
    // thread's at a time. What a call with an allocator of its own made goes when that allocator does, so inside such
    // an entry `pyco_script_assign_value`, `pyco_script_assign_text` and `pyco_script_destroy_value` refuse a value
    // that holds a string, an array or a map, and the host writes its own once the entry has returned.
    //
    // **What an entry was lent by `&` or `&mutable` stays as it is until it has returned.** So where a script calls a
    // function of the host's, `despawn`, on the very state it runs on, those three refuse there, and the host lets the
    // state go once the entry has ended. What the script lent to that function by `&mutable` is written by its
    // argument. `pyco_script_initialize_value`, `pyco_script_take` and `pyco_script_copy` don't ask what stands where
    // they write, so there the host sees to it itself.
    //
    // Each answers false, with the reason in `*why`, where the program has no such type, where `size` isn't its size,
    // or where a value holds a byte its type has no value for; nothing is written then. Nor does one take a value of
    // another program's: the makers above make it again as this program's, and what they gave is kept here.

    // A type as the program has it, by a text or by its parts, kept by a host that asks often. The zero type for one
    // the program hasn't, with the reason.
    pyco_script_host_type_t pyco_script_type_of_program(const pyco_script_program_t *program, const pyco_script_shared_type_t *type, pyco_script_reason_t *why);
    // Whether two names are of one type the program has, as `mover` and `main.mover` are; false where it hasn't one.
    bool pyco_script_is_one_type(const pyco_script_program_t *program, pyco_script_host_type_t one, pyco_script_host_type_t other);

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_layout_t
    {
        uint32_t size;
        uint32_t alignment;
    } pyco_script_layout_t;

    // What a value of the type takes, C's own layout of its fields; zero for a type the program hasn't.
    pyco_script_layout_t pyco_script_layout_of(const pyco_script_program_t *program, pyco_script_host_type_t type);
    // The type's default, over whatever bytes stood there: what a script writes `mover{}`.
    bool pyco_script_initialize_value(const pyco_script_program_t *program, pyco_script_host_type_t type, void *value, uint32_t size, pyco_script_reason_t *why);
    // A value of the host's own beside another, **for memory that holds nothing yet:** what a result or a value made
    // for an entry gives is kept by it, past the entry that ends their time. No string or array in it is made again:
    // the two share each until one is written. In a function that a script calls, an array, a map or an interface's
    // value that the script may be writing in just then is made anew, so what is kept of a state that runs stays as it
    // is; `context` is the one it runs on. False as well where that context's allocator refuses.
    bool pyco_script_copy(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, const void *from, uint32_t size, pyco_script_reason_t *why);
    // The same over a value of the host's own, whose strings, arrays and maps go back; right too where `from` is `to`
    // or stands in what it holds. False as well where the context's allocator refuses.
    bool pyco_script_assign_value(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, const void *from, uint32_t size, pyco_script_reason_t *why);
    // A string of the host's own written over by a text, which is copied.
    bool pyco_script_assign_text(pyco_script_context_t *context, pyco_script_string_t *to, pyco_script_text_t text, pyco_script_reason_t *why);
    // What the value holds given back, to the context's allocator, for which alone it takes one; and its bytes zero.
    bool pyco_script_destroy_value(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *value, uint32_t size, pyco_script_reason_t *why);
    // The bytes of one value of the host's own moved to another place, that holds nothing, and the first left zero, as
    // a host moves its last mover into a gap.
    void pyco_script_take(void *to, void *from, uint32_t size);
    // A value of one program's made anew as another's, **for memory that holds nothing yet:** what a reload does to a
    // state. The old value and its program stay as they are, and may go once this returns.
    //
    // The new value begins as `pyco_script_initialize_value` makes it, and every part that has one to come from is
    // written over it:
    //
    //   - **a struct by its fields' names, an enum by its case's,** whatever the types themselves are called;
    //   - a number, a text, a vector or a handle to its own type alone, and nothing is converted;
    //   - an array, a map, an optional, a payload and a `T or E` one value at a time, as many as the old one has; a
    //     fixed array as many as both have. A map goes where each part of its old key has a place in the new one, so no
    //     two keys fall together.
    //
    // A field that is new, that changed its type or whose case is gone keeps what the new program gives it. What the
    // old value had there and the new one hasn't is **told, and is no failure:** the answer is true, and `*why` says
    // the first by its path, `items[].owner`, in the order that the old value's parts stand, and how many more there
    // are. False, with `to` as it was, where a type isn't its program's or its size, where the old value holds a byte
    // its type has no value for, where the new type has no default, or where the allocator refuses.
    bool pyco_script_copy_across(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, uint32_t size, const pyco_script_program_t *old_program, pyco_script_host_type_t old_type, const void *from, uint32_t old_size, pyco_script_reason_t *why);

    // Whether the host's own struct lies in memory as the script's of the row's name, `main.mover`, does, asked once a
    // program: each of the script's fields named, of its type and at its place, in any order, and no other. The first
    // difference is in `*why`. The struct's memory is then a state's, whose plain fields C reads and writes, and whose
    // strings, arrays and maps the functions above do.
    bool pyco_script_has_layout(const pyco_script_program_t *program, const pyco_script_type_row_t *type, pyco_script_reason_t *why);

    // ---- what a string, an array and a map hold ---------------------------------------------------------------------
    //
    // To read: good as long as the value is, and inside a function a script called no longer than the call. `array` and
    // `map` point at the one opaque value.

    pyco_script_text_t pyco_script_text_of(pyco_script_string_t string);
    // The elements side by side, `*count` of them; null for none.
    const void *pyco_script_elements_of(const void *array, uint32_t *count);
    uint32_t pyco_script_entry_count(const void *map);
    // The entry at or after `*position`, 0 at first, in the order the keys were put in, and `*position` past it; false
    // once there is none.
    bool pyco_script_next_entry(const void *map, uint64_t *position, const void **key, const void **value);

    // ---- inside a function a script called --------------------------------------------------------------------------
    //
    // Each takes the call its function was given, and is used only until that function returns. A value is counted from
    // 0, the arguments as the signature lists its parameters and the results as it lists them. What a function does
    // that its row doesn't allow ends the script's entry once it has returned, `pyco_script_call` then answers
    // `broken_promise`, and the trap's message says what it was: a value read or given as another type than its own, a
    // result never given, a trap raised that it doesn't name.

    // A number, a `bool`, an enum's value or a handle: an argument, of `type`, 0 where it is of another; and a result.
    // For a language whose calls take no union, `pyco_script_copy_argument` and `pyco_script_give_bytes` do the same.
    pyco_script_scalar_t pyco_script_argument(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_type_t type);
    void pyco_script_give(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_t result);
    // A function of the script's own: an inline one with what it captured, a named one, a built-in, or another of the
    // host's. It is called by `pyco_script_call` and `pyco_script_run_batch` on `pyco_script_context_of(call)`, an
    // entry inside the one that gave it; a function that takes one is `may_call_script`. **Good until this function
    // returns,** and a call by it after that is `mismatched`.
    pyco_script_function_t pyco_script_argument_function(pyco_script_host_call_t *call, uint32_t index);
    // Any other value by its bytes, `size` of them, as its type lies in memory; for a span, its three members. Null
    // where it takes another size, or is a number's, a `bool`'s, an enum's or a handle's. Good until the function
    // returns. **A span whose elements hold a string, an array or a map is read there, and written by
    // `pyco_script_write_element` alone:** the script counts what each holds, and bytes put over one are counted by
    // nobody.
    const void *pyco_script_argument_bytes(pyco_script_host_call_t *call, uint32_t index, uint32_t size);
    // Any argument, a number, an enum's value and a handle too, copied: false, `to` as it was, for another size. It
    // holds the size alone, so a `float` read as an `int` is that `int`'s bits; `pyco_script_argument` holds the type.
    bool pyco_script_copy_argument(pyco_script_host_call_t *call, uint32_t index, void *to, uint32_t size);
    // The same, for a copy that stays where it is until the function returns: the function's own meanwhile, on which
    // `pyco_script_assign_value`, `pyco_script_assign_text` and `pyco_script_destroy_value` do what they say though the
    // counts in it are the script's, and which `pyco_script_write_bytes` gives back. A copy that
    // `pyco_script_copy_argument` made is neither written over nor let go by them.
    bool pyco_script_hold_argument(pyco_script_host_call_t *call, uint32_t index, void *to, uint32_t size);
    void pyco_script_give_bytes(pyco_script_host_call_t *call, uint32_t index, const void *result, uint32_t size);
    // A `string` result from its text, copied: with no memory for it the entry ends `out_of_memory`, and a text that is
    // no UTF-8 is a value its type doesn't have.
    void pyco_script_give_text(pyco_script_host_call_t *call, uint32_t index, pyco_script_text_t text);
    // What a script lent by `&mutable`, written over: a scalar, any value by its bytes, or in place, where nothing in
    // its type holds a string, an array or a map, whose counts the script keeps. A number, a `bool`, an enum's value
    // and a handle stand in no bytes of the script's: `pyco_script_write` or `pyco_script_write_bytes` writes them, and
    // `pyco_script_lent_bytes` breaks the function's promise. Once a function has raised a trap, those two and
    // `pyco_script_write_element` write nothing.
    void pyco_script_write(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_t value);
    void pyco_script_write_bytes(pyco_script_host_call_t *call, uint32_t index, const void *value, uint32_t size);
    void *pyco_script_lent_bytes(pyco_script_host_call_t *call, uint32_t index, uint32_t size);
    // The elements of an array a script lent by `&mutable`, to write in place, `*count` of them, each of
    // `element_size` bytes: where an element is a number, a vector or a struct of those. Any other array is written
    // whole. Null, with a count of 0, for an empty array too.
    void *pyco_script_lent_elements(pyco_script_host_call_t *call, uint32_t index, uint32_t element_size, uint32_t *count);
    // One element, from 0, of a span, an array or a fixed array a script lent by `&mutable`, written over by the `size`
    // bytes of a value of its type, whatever that holds.
    void pyco_script_write_element(pyco_script_host_call_t *call, uint32_t index, uint32_t element, const void *value, uint32_t size);

    // A string, an array or a map made here is the call's: it lasts until the function returns, and what the function
    // gives, writes or puts into another holds it from then on. Each answers false where the makers above do, with what
    // it was to write as it was. A type that the program doesn't have, the zero type among them, or parts of another
    // size are the function's mistake: they end the entry `broken_promise`, whose message names the type.
    bool pyco_script_call_make_text(pyco_script_host_call_t *call, pyco_script_text_t text, pyco_script_string_t *string);
    bool pyco_script_call_make_array(pyco_script_host_call_t *call, pyco_script_host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array);
    bool pyco_script_call_insert_entry(pyco_script_host_call_t *call, pyco_script_host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map);

    // The script's entry stops with `trap` once the function returns, whatever it gave. Of two, the first.
    void pyco_script_raise(pyco_script_host_call_t *call, pyco_script_host_trap_t trap);
    // The same with the language's own `out_of_memory`, for a function that can't do without a value its maker had no
    // memory for.
    void pyco_script_raise_out_of_memory(pyco_script_host_call_t *call);
    pyco_script_context_t *pyco_script_context_of(pyco_script_host_call_t *call);
    void *pyco_script_user_data(pyco_script_host_call_t *call); // its context's
    // Where the script calls it.
    void pyco_script_called_from(pyco_script_host_call_t *call, pyco_script_position_t *position);

    // ---- traps ------------------------------------------------------------------------------------------------------

    typedef uint32_t pyco_script_trap_kind_t;
    enum
    {
        PYCO_SCRIPT_TRAP_KIND_NONE = 0,
        PYCO_SCRIPT_TRAP_KIND_INTEGER_OVERFLOW,
        PYCO_SCRIPT_TRAP_KIND_DIVISION_BY_ZERO,
        PYCO_SCRIPT_TRAP_KIND_SHIFT_OUT_OF_RANGE,
        PYCO_SCRIPT_TRAP_KIND_CONVERSION_OUT_OF_RANGE,
        PYCO_SCRIPT_TRAP_KIND_ASSERTION_FAILED,
        PYCO_SCRIPT_TRAP_KIND_BUDGET_EXHAUSTED,
        PYCO_SCRIPT_TRAP_KIND_STACK_OVERFLOW,
        PYCO_SCRIPT_TRAP_KIND_OUT_OF_MEMORY,
        PYCO_SCRIPT_TRAP_KIND_NONE_UNWRAPPED,      // `must` of an empty optional
        PYCO_SCRIPT_TRAP_KIND_FAILURE_UNWRAPPED,   // `must` of a failed result
        PYCO_SCRIPT_TRAP_KIND_INDEX_OUT_OF_BOUNDS, // an index or a slice outside what it is of
        PYCO_SCRIPT_TRAP_KIND_STRING_BOUNDARY,     // a string's slice whose end falls inside a character's bytes
        PYCO_SCRIPT_TRAP_KIND_ARRAY_EMPTY,         // `pop()` of an empty array
        PYCO_SCRIPT_TRAP_KIND_EMPTY_SEPARATOR,     // `split("")`
        PYCO_SCRIPT_TRAP_KIND_INVALID_STEP,        // a `for` whose `by` step is zero when the loop starts
        PYCO_SCRIPT_TRAP_KIND_NEGATIVE_COUNT,      // `reserve(count)` below 0
        PYCO_SCRIPT_TRAP_KIND_EMPTY_INTERFACE,     // a member called on an interface value that holds nothing, which only a host's memory makes
        PYCO_SCRIPT_TRAP_KIND_HOST_TRAP,           // one of the host's own, by its name
        PYCO_SCRIPT_TRAP_KIND_BROKEN_PROMISE       // no trap of the script's: a function of the host's broke its row
    };

    // A trap, or one frame of its call stack: the function, the offset of its instruction that trapped or of its call
    // that the next frame is, and that instruction's position; no position without debug info. A frame of a function
    // with no source of its own, a built-in passed as a function value, has its name alone. Its texts are the
    // program's, good while it is.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_trap_t
    {
        pyco_script_trap_kind_t kind;
        pyco_script_text_t name;     // `division_by_zero`
        pyco_script_text_t function; // the function's name
        uint32_t offset;             // in words of the code it stands in, the function's or, inlined, its caller's
        pyco_script_position_t position;
        bool has_source;  // false for a frame of a function with no source of its own
        bool has_element; // the frame is a batch's function, and `element` the one it ran for, from 0
        uint32_t element;
    } pyco_script_trap_t;

    // The first three read the program the last call ran, so a host calls them only while that program lives. What
    // `pyco_script_render_trap` gives is the context's, so a host that keeps a trap past its program renders it first.
    //
    // The last call's trap, at the innermost frame that has a source: of the kind none when it did not trap, or was
    // mismatched.
    void pyco_script_trap(const pyco_script_context_t *context, pyco_script_trap_t *trap);
    // The call stack the last trap left: frame 0 the innermost, the trap's own, and the last the entry. The kind and
    // the name are the trap's on every frame. All zero at an index past the last.
    uint32_t pyco_script_trap_frame_count(const pyco_script_context_t *context);
    void pyco_script_trap_frame(const pyco_script_context_t *context, uint32_t index, pyco_script_trap_t *frame);
    // The last trap's message: what its `assert` or `must` made, copied into the context's allocator before the call
    // returned; good until the context's next call or its destruction. Empty when the trap carries none, and when its
    // copy was refused, which `pyco_script_trap_message_lost` then says.
    pyco_script_text_t pyco_script_trap_message(const pyco_script_context_t *context);
    bool pyco_script_trap_message_lost(const pyco_script_context_t *context);
    // The last trap as text, a line for it and one for each frame it was called from, `division_by_zero in inner at
    // main.pyco:3:13` and `  called from main at main.pyco:7:12`, the first ending in `: ` and its message when it
    // carries one. The context's until its next call; empty when it did not trap, or when the allocator refused.
    pyco_script_text_t pyco_script_render_trap(pyco_script_context_t *context);

    // ---- what a program declares ------------------------------------------------------------------------------------
    //
    // Everything the modules of a compiled program declare, exported or not, for an editor, a loader or a tool to read
    // ("Reflection" in docs/language/20-the-host.md): each module's in the order they are written, the root's first,
    // and after a module's last the instances of its generics that another declaration holds, `box[int]`. It is the
    // program's own memory, read by any number of threads and never written; a text or a value lives as long as the
    // program. A question about nothing, an index past the last, a declaration of none, gives nothing: all zero.
    //
    // A program compiled `without_declarations` has none of this, and every count is 0: its code, its entries by their
    // names, and `pyco_script_type_info` of what a host gives them and is given stay as they are.

    typedef uint32_t pyco_script_declared_t;
    enum
    {
        PYCO_SCRIPT_DECLARED_NONE = 0,
        PYCO_SCRIPT_DECLARED_FUNCTION,
        PYCO_SCRIPT_DECLARED_METHOD,
        PYCO_SCRIPT_DECLARED_CONSTANT,
        PYCO_SCRIPT_DECLARED_STRUCTURE,
        PYCO_SCRIPT_DECLARED_ENUMERATION,
        PYCO_SCRIPT_DECLARED_INTERFACE,
        PYCO_SCRIPT_DECLARED_TYPE // a distinct type, or another name of one
    };

    typedef uint32_t pyco_script_member_kind_t;
    enum
    {
        PYCO_SCRIPT_MEMBER_KIND_NONE = 0,
        PYCO_SCRIPT_MEMBER_KIND_FIELD,
        PYCO_SCRIPT_MEMBER_KIND_ENUM_CASE,
        PYCO_SCRIPT_MEMBER_KIND_PAYLOAD_FIELD, // a case's own
        PYCO_SCRIPT_MEMBER_KIND_PARAMETER,     // a function's, or an interface's member's; a method's first is its receiver, `this`
        PYCO_SCRIPT_MEMBER_KIND_RESULT,        // which has no name
        PYCO_SCRIPT_MEMBER_KIND_MEMBER,        // an interface's
        PYCO_SCRIPT_MEMBER_KIND_TYPE_PARAMETER
    };

    typedef uint32_t pyco_script_type_kind_t;
    enum
    {
        PYCO_SCRIPT_TYPE_KIND_NONE = 0,
        PYCO_SCRIPT_TYPE_KIND_SCALAR, // `scalar` says which
        PYCO_SCRIPT_TYPE_KIND_STRING,
        PYCO_SCRIPT_TYPE_KIND_STRUCTURE,
        PYCO_SCRIPT_TYPE_KIND_ENUMERATION, // `scalar` its integer; none where a case has a payload
        PYCO_SCRIPT_TYPE_KIND_ARRAY,       // of `parts[0]`
        PYCO_SCRIPT_TYPE_KIND_FIXED_ARRAY, // `length` of `parts[0]`
        PYCO_SCRIPT_TYPE_KIND_MAP,         // from `parts[0]` to `parts[1]`
        PYCO_SCRIPT_TYPE_KIND_OPTIONAL,    // of `parts[0]`
        PYCO_SCRIPT_TYPE_KIND_RESULT,      // `parts[0]`, none for none or several, `or parts[1]`
        PYCO_SCRIPT_TYPE_KIND_VECTOR,      // `length` of `scalar`; a matrix, `length` columns, each a `parts[0]`
        PYCO_SCRIPT_TYPE_KIND_HANDLE,
        PYCO_SCRIPT_TYPE_KIND_INTERFACE,
        PYCO_SCRIPT_TYPE_KIND_FUNCTION, // never in memory, so of no size
        PYCO_SCRIPT_TYPE_KIND_DISTINCT, // over `parts[0]`
        PYCO_SCRIPT_TYPE_KIND_SPAN      // of `parts[0]`
    };

    // A declaration. A method's name is what `pyco_script_find` takes, `mover.update`. A generic has no type, and its
    // members none: they say what their author wrote. An instance is a generic with its types filled in, and its
    // documentation and its annotations are its generic's, its members' too.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_declaration_t
    {
        pyco_script_text_t name;
        pyco_script_text_t module;        // its module's path, `physics.queries`
        pyco_script_text_t documentation; // the comment lines above it, without their `#`s, each ended by the next one's start
        pyco_script_declared_t kind;
        bool exported;
        bool entry; // `pyco_script_find` finds it: a function or a method of the root module's, and no generic
        bool generic;
        bool instance;
        pyco_script_host_type_t type; // a type's own, a constant's; none for a function's
        uint32_t member_count;
        uint32_t _index;
    } pyco_script_declaration_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_member_t
    {
        pyco_script_text_t name;
        pyco_script_text_t written; // its type as its author wrote it; a type parameter's its constraints; an instance's its type's name
        pyco_script_text_t documentation;
        pyco_script_member_kind_t kind;
        pyco_script_host_type_t type;      // none in a generic, and for a case, an interface's member and a type parameter
        uint32_t offset;                   // a field's from its struct's start, a payload's from its enum's value's
        uint64_t value;                    // a case's: its integer's bits, or its place, its tag, where a case has a payload; 0 in a generic
        pyco_script_parameter_mode_t mode; // a parameter's
        uint32_t member_count;
        uint32_t _index;
        uint32_t _noted;
    } pyco_script_member_t;

    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_type_info_t
    {
        pyco_script_text_t name; // as a signature has it, `[]int`; a type of another module's than the root with its module's path
        pyco_script_type_kind_t kind;
        pyco_script_value_type_t scalar;
        uint32_t length;
        pyco_script_host_type_t parts[2];
        uint32_t size;
        uint32_t alignment;
        bool has_default;     // false for an interface, a function and what holds one
        bool zero_is_default; // the default is all zero bytes, so clearing memory makes it
    } pyco_script_type_info_t;

    // An annotation. Its values lie as the host's own struct does that it was registered with: read as that where
    // `size` is that struct's. Null for one with no parameters.
    typedef struct PYCO_SCRIPT_MAY_ALIAS pyco_script_annotation_t
    {
        pyco_script_text_t name; // `range`
        const void *values;
        uint32_t size;
    } pyco_script_annotation_t;

    uint32_t pyco_script_declaration_count(const pyco_script_program_t *program);
    void pyco_script_declaration_at(const pyco_script_program_t *program, uint32_t index, pyco_script_declaration_t *declaration);
    // What made a type: none for a number, an array or a type of the host's.
    void pyco_script_declaration_of(const pyco_script_program_t *program, pyco_script_host_type_t type, pyco_script_declaration_t *declaration);
    // Where its name stands, all zero in a program with no debug information.
    void pyco_script_declared_at(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, pyco_script_position_t *position);
    void pyco_script_type_info(const pyco_script_program_t *program, pyco_script_host_type_t type, pyco_script_type_info_t *information);
    // The value of a constant that carries an annotation, as memory of its type; null for any other, and for one larger
    // than a program holds whole.
    const void *pyco_script_value_of(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration);

    // A field, a case, a parameter or a result; a case's payload and an interface's member's parameters and results.
    // `member` may point at the struct of the member it is of, so a host walks down in one.
    void pyco_script_member_at_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, uint32_t index, pyco_script_member_t *member);
    void pyco_script_member_at_of_member(const pyco_script_program_t *program, const pyco_script_member_t *of, uint32_t index, pyco_script_member_t *member);

    // The annotations of a declaration or a member, in the order they are written; and the `which`-th of one name, from
    // 0, or none: its name's length is then 0.
    uint32_t pyco_script_annotation_count_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration);
    uint32_t pyco_script_annotation_count_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member);
    void pyco_script_annotation_at_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, uint32_t index, pyco_script_annotation_t *annotation);
    void pyco_script_annotation_at_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member, uint32_t index, pyco_script_annotation_t *annotation);
    void pyco_script_annotation_named_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const char *name, uint32_t which, pyco_script_annotation_t *annotation);
    void pyco_script_annotation_named_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member, const char *name, uint32_t which, pyco_script_annotation_t *annotation);

    // An entry by its declaration, as `pyco_script_find` and `pyco_script_find_row` give one by its name, which the row
    // needn't have.
    pyco_script_function_t pyco_script_find_declared(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const char *signature, pyco_script_reason_t *why);
    pyco_script_function_t pyco_script_find_declared_row(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const pyco_script_entry_row_t *entry, pyco_script_reason_t *why);

#ifdef __cplusplus
}
#endif

#endif // PYCO_SCRIPT_C_H
