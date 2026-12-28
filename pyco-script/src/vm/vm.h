#pragma once
// vm/vm.h - the VM (plans/003 09): runs a function of a program `bytecode::verify` accepted, and nothing else, since
// its entry takes only the proof a verified program is (R6). It is on the runtime's side of the boundary (V1, D18's
// runtime-only library), on core, source/ and bytecode/ alone.
//
// It assumes 08's R1 list and nothing more, each handler citing the item it relies on where a check would have been
// (vm.cpp). What it still checks is what R1 leaves it: at a call, the depth, the step and the room for the callee's
// frame, the room growing the register stack (R2); at a `step`, the budget; each operation's own traps; and an
// interrupt another thread sent (R9). The host's arguments are the API's to check at the boundary (V8), and debug
// builds assert them.
//
// Registers are 64-bit slots of canonical bits with no tags (07 R1), in one stack of the context's, a frame a window of
// it from its base: a call's window is the callee's base (07 R2, R13), and no register of a callee's frame is zeroed
// (R3). A call pushes a frame record on the context's own array, so the C++ stack a run uses does not grow with the
// script's depth (K3). A trap is a value the context holds, with the frame records as they stood, until its next
// entry, and nothing is allocated at the trap (R5).
//
// A frame's memory, which holds its struct slots (plans/005-data 01 R4), is a stack of its own: chunks from the
// context's allocator, kept once made, a frame's memory contiguous in one and never moved, so a slot's address is
// valid for the frame's life and every call it makes. In `relocate_at_every_call` every call takes a chunk of its own
// and frees it at its return, so a reference kept past its frame is a use after free `sanitize` reports.

#include <pyco-script/src/bytecode/bytecode.h>

namespace pyco_script
{
    namespace vm
    {
        // What a build with asserts writes into a new frame past its arguments (R3), where no register is zeroed: no
        // type narrower than 64 bits has these bits canonical, so a read the verifier let through fails a handler's
        // assert at once, and a 64-bit one gives a value the differential runs tell from the evaluator's.
        constexpr uint64_t POISON = 0xA5A5A5A5A5A5A5A5ull;

        // The deepest recursion a context allows, so the registers of its deepest frames, at most 256 a frame, are
        // counted in 32 bits (R2). A larger limit is this one.
        constexpr uint32_t RECURSION_LIMIT_MAXIMUM = UINT32_MAX / 256 - 1;

        // An execution context's settings, each zero meaning its default (R2, R9).
        struct options_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint32_t recursion_limit;     // 0 = VM_RECURSION_LIMIT; the host's call of an entry counts one level
            uint64_t step_budget;         // 0 = no budget: steps are counted, and only an interrupt stops a run
            // The register stack's first registers, 0 = VM_REGISTER_CAPACITY, at most what the limit lets a run use:
            // (recursion_limit + 1) * 256. The frame records' first capacity is one for each 256 of them, at least one
            // and at most the limit, so a host that wants no allocation during a run gives all the limit lets it use.
            uint32_t register_capacity;
            bool relocate_at_every_call; // a test mode (R2): every call moves both stacks to new blocks
            // The seed a map the run makes hashes its keys under (plans/005-data 07 R21): the VM's internal option, 0
            // by default, so a default run is the same on every machine; a program's maps are made under 0 whatever
            // it is. Nothing a program observes turns on it (R3).
            uint64_t map_seed;
            // A chunk of the frames' memory, 0 = VM_MEMORY_CHUNK_SIZE: a constant's run's context sets its own, so its
            // count (counter_t) is a function of the program alone, never of the host's configuration
            // (plans/006-abstraction 04 R6, AQ476).
            uint64_t memory_chunk_size;
            // The frames' memory's first chunk made with the context, part of its first state, as its first registers
            // and frames are (a constant's run's: what its frames hold within it is counted nothing, AQ476).
            bool first_chunk;
        };

        // A frame of the call stack: its function, its registers' base in the register stack, the call instruction in
        // its caller's code that made it, null for the host's call, and its function's constant pool. Aligned to 64, so
        // it is 64 bytes and none lies across a memory page's end, where the pairs of words a call and a return write
        // and read are slow: calls ran up to 2.9 times slower at 56 bytes aligned to 8 (AQ673).
        struct alignas(64) frame_t
        {
            uint32_t function;
            uint32_t base;
            const uint32_t *call;
            const uint64_t *constants;
            uint8_t *memory;     // its memory's first byte, aligned to 16; null for none
            uint32_t chunk;      // the memory stack's chunk in use before its memory was taken, given back at its return
            uint64_t used;       // and the bytes of that chunk then used
            uint32_t counted;    // its function's counted slots (plans/005-data 05 R19), which its return releases
        };

        // A chunk of the frames' memory, and an entry of the record walk's stack (`==` field by field, R8, K3), which
        // holds at most bytecode::RECORD_DEPTH_MAXIMUM (R21).
        struct memory_chunk_t
        {
            uint8_t *bytes;
            uint64_t size;
        };

        struct walk_entry_t
        {
            uint32_t record;
            uint32_t field;
            uint64_t offset;
        };

        // A context's compile-time count (plans/006-abstraction 04 R6, X10): what a constant's run makes, in the
        // language's terms, held to 18's memory limit. `base` is the compile's own, what its constants hold so far;
        // `used` what the run holds alive, each string's, array's, map's and interface value's block by its type's
        // layout (vm_compile_time.h, AQ664) and an operation's scratch by its bytes, given back as each is freed;
        // `kept` what the context made and keeps from run to run, its frames' memory in bytes and its stacks'
        // registers and frames. A make that would take their sum past `limit` is refused, as its allocator's refusal
        // is, and sets `past`. It is read only where storage is made and released, never in `_execute`'s primary
        // handlers; a run's context at run time has none.
        // The last four are the compile-time object's alone (R30's block made, AQ517): `owed` is what a row's work
        // owes that has no steps to charge, in 1024ths of a step, each block made and each turn of a counting walk
        // at its rate; the next instruction's dispatch charges it and sets it back to none, the entry's return's at a
        // normal end. A constant's run allocates through `counting`, which forwards to `inner`, the run's allocator,
        // and owes each block it gives and counts its bytes, so a block made anywhere a run's allocator reaches
        // (vm.cpp, maps.cpp, the text writer, core's scratch) is counted; a value's block, whose site has counted it
        // in the language's terms, through `storing`, which owes it and counts no more.
        struct counter_t
        {
            uint64_t base;
            uint64_t used;
            uint64_t kept;
            uint64_t limit;
            bool past;
            uint64_t owed;
            const allocator_t *inner;
            allocator_t counting;
            allocator_t storing;
        };

        // One thread's execution context (D8): its stacks and limits, and its last entry's report, which stays until
        // the next. The one field another thread may write is `_interrupted`, through interrupt().
        struct context_t
        {
            const allocator_t *allocator;
            // The run's (W6): every value a run makes (strings, arrays, maps, interface values, a slice's header) and
            // the scratch of its sorts, equality walks and text writer; the entry's own, or the context's. The stacks,
            // the frames' memory and a trap's message stay the context's.
            const allocator_t *run_allocator;
            uint32_t recursion_limit;
            uint64_t step_budget;
            bool relocate_at_every_call;
            uint64_t map_seed; // options_t's
            uint64_t *registers;
            uint32_t register_capacity;
            frame_t *frames;
            uint32_t frame_capacity;
            uint32_t frame_count; // after a trap, the frames as they stood, the entry's first and the trapping one's last
            memory_chunk_t *chunks; // the frames' memory, each chunk kept once made
            uint32_t chunk_capacity;
            uint32_t chunk_count;
            uint32_t chunk;   // in use
            uint64_t used;    // bytes of it
            uint32_t _interrupted;
            // The last entry's report: its program, its trap, `none` when it returned, the trapping instruction's
            // function and word offset and its debug range (for a trap at the entry, the function's name range, the
            // offset 0, and `trap_at_entry`), and the steps it took and the deepest it nested.
            const bytecode::verified_program_t *program;
            bytecode::trap_t trap;
            uint32_t trap_function;
            uint32_t trap_offset;
            source::range_t trap_range;
            bool trap_at_entry;
            uint64_t steps;
            uint32_t deepest;
            // A trap's message (plans/005-data 05 R28): the string a `trap_message` names, retained at the trap, then
            // its bytes copied into the context's allocator before the run returns, so a host's reset of a run
            // allocator leaves the message whole; freed at the next run or the context's destruction. `message_lost`
            // when that copy was refused: the trap stands, its message empty.
            uint64_t message_word;
            char *message;
            uint32_t message_length;
            bool has_message;
            bool message_lost;
            counter_t *counter; // a constant's run's count (plans/006-abstraction 04 R6), null at run time
            uint64_t memory_chunk_size;      // options_t's, its default applied
            uint32_t first_register_capacity; // the stacks' first room, which `shrink` gives the context back
            uint32_t first_frame_capacity;
            uint32_t first_chunks; // the chunks of its first state, 1 with `first_chunk`, which `shrink` keeps
        };

        // The functions below are the run's VM's (vm.cpp.o). The compile-time VM (vm_compile_time.h,
        // plans/006-abstraction 04 R25) is vm.cpp built again with PYCO_SCRIPT_VM_COMPILE_TIME, which its wrapper alone
        // defines, and defines the same functions in `vm::compile_time`; there these declarations are left out, so no
        // call of the file's finds the run's VM's by its `context_t` argument, and none can call into it.
#if !defined(PYCO_SCRIPT_VM_COMPILE_TIME)
        // A context with its first stacks; false when the allocator refused them, the context then holding nothing.
        [[nodiscard]] bool create(const options_t &options, context_t *context);
        void destroy(context_t *context);
        // The limits of the context's next entries, each 0 its default as create reads it, between entries. Its stacks
        // keep what they hold, and grow to the new limit's bound when a run needs them to.
        void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget);
        // The context's stacks and frames' memory given back to their first room, between entries, its last report's
        // frames with them (AQ476): a constant's run starts each run alike, so what an earlier one grew counts against
        // no later one. False when the allocator refused a smaller block, that stack then as it was.
        [[nodiscard]] bool shrink(context_t *context);
        // Stops the running entry, or the next, at its next `step` or call, or at the next entry's own step, which
        // traps with budget_exhausted there (R9). The one function another thread may call on a context; the trap
        // consumes the interrupt.
        void interrupt(context_t *context);
#endif

#if PYCO_SCRIPT_COVERAGE && !defined(PYCO_SCRIPT_VM_COMPILE_TIME)
        // How many times each row of the opcode table was dispatched, by every context of the process, by
        // bytecode::opcode_t (plans/003 10 R5): the coverage preset's alone, which the test runner writes out at exit.
        core::view_t<const uint64_t> code_counts();
        // And each `string_call` built-in's, by bytecode::built_in_t (005-data 10 R5).
        core::view_t<const uint64_t> built_in_counts();
        // And each parser's by its `T` (10-2, R10): `parse_int`'s at its type_t, then `parse_float`'s at TYPE_COUNT
        // plus its type_t.
        core::view_t<const uint64_t> parse_counts();
#endif

        enum class ran_t : uint32_t
        {
            returned = 0, // `results` holds the function's results, its write-backs after them
            trapped,      // the context's report says where, with the call stack in its frames
        };

#if !defined(PYCO_SCRIPT_VM_COMPILE_TIME)
        // Runs the function at `function` of `program` with `arguments`' bits, one per parameter, each canonical for
        // its parameter's type, and writes its results' bits to `results`, which holds as many as the function's
        // results. An address parameter's argument is the address of a struct of its slot's record, aligned as it is: a
        // struct result's is the area the run writes it to (plans/005-data 01 R10), which a host never calls, since no
        // function with an address in its signature is callable. The entry counts one level, then one step, as a call
        // does. An allocation refused in the run, the register stack's, the frame records' or the frames' memory's
        // growth, traps with out_of_memory at the call that needed it, or at the entry. The run's values (strings,
        // arrays, maps, interface values) and its scratch come from `run_allocator` (W6), 0 the context's, and each is
        // released to it by the time the run returns, a trap's too, but for what a struct area holds (release_area).
        [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr);

        // Releases the counted values a struct area of `record` holds (plans/005-data 05 R3), and zeroes it: an entry's
        // struct parameter's or result's area, which a run writes and its host owns, once it has read them, whether the
        // run returned or trapped.
        void release_area(const context_t *context, uint32_t record, uint8_t *area);

        // The word offset in its caller's code of the call that made the frame at `frame` of the last entry's, which a
        // trap leaves standing: NO_OFFSET for the entry's.
        uint32_t call_offset(const context_t *context, uint32_t frame);
#endif

        // Where the last entry's trap is reported (plans/006-abstraction 01 R24): the innermost frame whose function
        // has a source, its function, the trapping instruction's offset or its call's, and that instruction's debug
        // range (empty without debug info). A trap inside a function with no source, a built-in's, is its caller's
        // call's.
        struct trap_place_t
        {
            uint32_t frame; // its index in the machine's frames, the innermost `frame_count - 1` (AQ394)
            uint32_t function;
            uint32_t offset;
            source::range_t range;
        };
#if !defined(PYCO_SCRIPT_VM_COMPILE_TIME)
        trap_place_t trap_place(const context_t *context);

        // The dispatch the VM was built with, for a suite's log (R1).
        core::string_view_t dispatch_name();
#endif
    } // namespace vm
} // namespace pyco_script
