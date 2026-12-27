#pragma once
// pyco_script.h - Pyco Script's public API: the one header a program that embeds Pyco Script includes.
//
// It holds the allocator interface through which every byte Pyco Script uses is allocated, and the minimal API a host
// embeds Pyco Script with (plans/003 09, V8): a compiler context that compiles a program from the host's files, with
// its diagnostics; the program, immutable and shared across threads; and an execution context, one thread's, that calls
// a program's functions by handle with scalar values and reads a trap back. M5 grows it without breaking it. Everything
// else in the library is internal (pyco-script/src/internal.h), and nothing here depends on how the library was built:
// the public header holds no asserts and no build-dependent definitions, and no global or static mutable state stands
// behind it. A result that says how a call ended, a status, a found handle or an owned pointer, is [[nodiscard]]:
// dropping one is a bug in the host, which writes `(void)` where it means to.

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

    // A value's own member of its type.
    union scalar_t
    {
        bool boolean;
        int8_t int8;
        int16_t int16;
        int32_t int32;
        int64_t int64;
        uint8_t uint8;
        uint16_t uint16;
        uint32_t uint32;
        uint64_t uint64;
        float32_t float32;
        float64_t float64;
    };

    // A value and its type, as `{.type = value_type_t::int32, .as = {.int32 = 5}}`.
    struct value_t
    {
        value_type_t type;
        scalar_t as;
    };

    // How a parameter is passed (docs/language/05, "Parameters"): by value, `&`, or `&mutable`, whose value a call
    // writes back after the function's results.
    enum class parameter_mode_t : uint32_t
    {
        value = 0,
        reference,
        mutable_reference,
    };

    struct parameter_t
    {
        value_type_t type;
        parameter_mode_t mode;
    };

    // A function's signature as a host expects it: its parameters with their modes, and its declared results.
    struct signature_t
    {
        const parameter_t *parameters;
        uint32_t parameter_count;
        const value_type_t *results;
        uint32_t result_count;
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
        text_t required_entry;   // a function the root module must have (E2006), as the example runner's `main`; empty for none
        bool unoptimized;        // the passes left out: Pyco Script compiles to optimized bytecode unless a test asks
        bool without_debug_info; // no source positions, so a trap gives its function and offset alone
        bool warnings_as_errors; // a warning keeps its code and becomes an error
        // A test mode, as `unoptimized` is: compile-time evaluation's step limit, 0 for the language's (18). A host
        // that sets it compiles outside the language; the tests lower it so a case that passes the limit stays quick.
        uint64_t compile_time_steps;
    };

    enum class compiled_t : uint32_t
    {
        none = 0,
        compiled,    // `*program` holds the program, which the host destroys
        failed,      // the diagnostics hold an error
        unsupported, // the program uses a construct beyond this version's subset, which unsupported_feature names
        refused,     // the allocator refused, which is no fault of the source; it lists no diagnostics
        faulted,     // Pyco Script broke one of its own rules, which fault() says: a bug to report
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

    // Destroys a program no context is running. The trap of a call that ran it is then no longer read: trap(),
    // trap_frame() and render_trap() read the program the last call ran.
    void destroy(program_t *program);

    // ---- calling ------------------------------------------------------------------------------------------------

    // A function of a program, found once by name and called as often as a host likes: its program and its index.
    // A zero handle is none.
    struct function_t
    {
        const program_t *_program;
        uint32_t _index;
    };

    // The function `name` a host can call, a root module's module-level function (docs/language/20, "Entry points"),
    // when its signature is `signature`, each parameter's mode included; a zero handle for any other name or signature,
    // so a call is never made with the wrong types. A function whose signature holds a struct or an enum is no host's
    // to call until M5 gives hosts structs' layouts and enums' checks (docs/language/20): find gives it the zero handle
    // under every signature.
    // [[nodiscard]]: the handle is the only answer.
    [[nodiscard]] function_t find(const program_t *program, text_t name, const signature_t &signature);

    struct context_options_t
    {
        const allocator_t *allocator; // 0 = the heap
        uint32_t recursion_limit;     // how deeply calls nest, the entry one level: 0 = pyco_script_config.h's VM_RECURSION_LIMIT
        uint64_t step_budget;         // 0 = none: an entry runs until it returns, traps or is interrupted
        uint32_t register_capacity;   // the first registers: 0 = VM_REGISTER_CAPACITY; one that holds all the limit lets a run use never grows
    };

    struct context_t; // an execution context, one thread's (D8)

    // An execution context; null when its allocator refused. [[nodiscard]], as create_compiler.
    [[nodiscard]] context_t *create_context(const context_options_t &options = {});
    void destroy(context_t *context);
    // The limits of the context's next entries, 0 their defaults as in context_options_t.
    void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget);
    // The one function a context takes from another thread: its running entry, or its next, traps with
    // budget_exhausted at its next step or call (docs/language/05, "Limits the host sets").
    void interrupt(context_t *context);

    enum class call_status_t : uint32_t
    {
        none = 0,
        returned,   // `results` holds the function's results, then a write-back for each `&mutable` parameter
        trapped,    // trap() says which and where, with the call stack
        mismatched, // the handle, a count or an argument's type is not the function's, or a bool is neither 0 nor 1: nothing ran
    };

    // Calls `function` with `arguments`, one for each parameter, writing its results and then its write-backs to
    // `results`, in Pyco Script's float environment whatever the thread's, which is the host's again when it returns or
    // traps. The entry counts one level and one step. [[nodiscard]]: a trap, among them budget_exhausted and
    // out_of_memory, or a mismatch is seen only here.
    //
    // `run_allocator` (W6), 0 the context's, gives every value the call makes (its strings, arrays, maps and interface
    // values, and the scratch of its sorts, equality walks and text forms), and gets each back by the time the call
    // returns or traps, so a host may reset an arena (arena_t) after each call instead. The context's stacks and its
    // frames' memory stay the context's allocator's, as does a trap's message.
    [[nodiscard]] call_status_t call(context_t *context, function_t function, const value_t *arguments, uint32_t argument_count, value_t *results, uint32_t result_count, const allocator_t *run_allocator = nullptr);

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
        uint32_t offset; // in words of the function's code
        position_t position;
        bool has_source; // false for a frame of a function with no source of its own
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
    // until the context's next call or its destruction. Empty when the trap carries none, and when its copy was
    // refused, which trap_message_lost then says; the trap is the same either way.
    text_t trap_message(const context_t *context);
    bool trap_message_lost(const context_t *context);
    // The last trap as text, a line for it and one for each frame it was called from, as "division_by_zero in inner at
    // main.pyco:3:13" and "  called from main at main.pyco:7:12", a frame with no source by its name alone
    // ("integer_overflow in abs"), the first line ending in ": " and its message when it carries one. The context's
    // until its next call; empty when it did not trap, or when the allocator refused.
    text_t render_trap(context_t *context);
} // namespace pyco_script
