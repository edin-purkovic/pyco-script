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
            uint32_t told;       // of a trap's report: its frames from the innermost to this one's last (008/03 T3)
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

        // The last pages an entry, or a constant's run, read of the blocks past the near caches' size
        // (plans/007-boundary 06 G7, AQ663): a read on a page that isn't among them is charged as one far away. A page
        // is named by its block's number, given in the order the run first reads them, and its place in the block, so
        // the count is the same on every machine. A block is known by where it stands until it is freed, or a host's
        // function has returned, which may have freed one and made another there; then by a new number. The charging
        // VM's alone.
        struct far_pages_t
        {
            uint64_t pages[1024]; // by a hash of the page: a block's number past 32 bits, and which of its pages
            struct
            {
                uintptr_t from; // what the run has seen of it: an array's storage, or what its spans viewed
                uint64_t bytes;
                uintptr_t first; // where it was first seen from, which its pages are counted from, before it and after
                uint32_t number;
            } blocks[16];
            uint32_t count;
            uint32_t next;    // the block that goes when there is room for no more
            uint32_t numbers; // given so far
            bool fresh;       // a run began since: nothing here is its own
        };

        // What a host did that its declaration, or its call, doesn't allow (plans/007-boundary 02 T7): the entry ends
        // with it once the host's function has returned, and the first of a call is the one said.
        enum class breach_t : uint32_t
        {
            none = 0,
            argument,          // an argument read as another type than its own, or past the last
            result,            // a result given as another type than its own, or past the last
            missing_result,    // a result never given
            wrong_result,      // a result its type does not hold: a `bool` of 2, an enum's value no case has
            wrong_value,       // the same in what it was lent for writing
            anothers_result,   // a result that holds a string, an array or a map of another program's (03 T3)
            anothers_value,    // the same in what it was lent for writing
            unnamed_trap,      // a trap its declaration does not name
            entry,             // an entry started while it runs
            destroyed_context, // the context's destruction asked for while it runs
            float_environment, // the float environment left changed
            counted_value,     // a value that holds a count asked for to be written in place, by the public header's
            past_the_last,     // an element written past those it was lent
            // The makers' (the public header's `make_array`, `insert_entry`), each with its type's place among those
            // the host asked for (`bytecode::asked_type`), UINT32_MAX for another:
            unused_type, // a type that no function the program calls takes, gives or holds
            two_types,   // one asked for by what the host's own language calls two of them, at its place and the next
            wrong_parts, // one made of parts of another type or size, or as an array where it is a map
            scalar_value, // a number, a `bool`, an enum's value or a handle asked for to be written in place (AQ766)
        };

        // What `host_call_t::raised` is for a function that ran out of memory: the entry ends as a script's own does.
        constexpr uint32_t RAISED_OUT_OF_MEMORY = UINT32_MAX - 1;

        // What stands on a context and holds a count or a block of it: a string, an array or a map a host's function
        // made in the call in progress, until that call ends (02), what is returned or stored taking a count of its
        // own; one made between entries, and what an entry gave its host, until the next entry has ended, or for an
        // entry inside another until the host's function it was started by has returned (03 T11).
        enum class made_kind_t : uint32_t
        {
            string = 0,
            array,
            map,
            record, // a struct result's bytes with the counts in them (plans/007-boundary 03-2): a block of its own
            elements, // an array of what an entry left in the elements of a span its host lent it for writing
            value,  // the counts in an entry's own copy of what it was given by value, for as long as it runs
            copy,   // no count: where a host's function has its own copy of what it was lent, until it returns (AQ728)
        };
        struct made_t
        {
            uint64_t word;
            made_kind_t kind;
            bool holds;    // its program too (`bytecode::holds_t`): it may outlive the entry it was made in
            uint32_t size; // a record's index among its program's, or a copy's bytes
            const bytecode::verified_program_t *program; // whose types it is made of; null for a string
            const allocator_t *allocator;                // what gave it, and gets it back
        };

        // A context's compile-time count (plans/006-abstraction 04 R6, X10): what a constant's run makes, in the
        // language's terms, held to 18's memory limit. `base` is the compile's own, what its constants hold so far;
        // `used` what the run holds alive, each string's, array's, map's and interface value's block by its type's
        // layout (vm_charging.h, AQ664) and an operation's scratch by its bytes, given back as each is freed;
        // `kept` what the context made and keeps from run to run, its frames' memory in bytes and its stacks'
        // registers and frames. A make that would take their sum past `limit` is refused, as its allocator's refusal
        // is, and sets `past`. It is read only where storage is made and released, never in `_execute`'s primary
        // handlers; a run's context at run time has none.
        // The rest are the charging object's alone (R30's block made, AQ517): `owed` is what a row's work
        // owes that has no steps to charge, in 1024ths of a step, each block made and each turn of a counting walk
        // at its rate; where the count is next held to its budget it is charged and set back to none, the entry's
        // return last. A constant's run allocates through `counting`, which forwards to `inner`, the run's allocator,
        // and owes each block it gives and counts its bytes, so a block made anywhere a run's allocator reaches
        // (vm.cpp, maps.cpp, the text writer, core's scratch) is counted; a value's block, whose site has counted it
        // in the language's terms, through `storing`, which owes it and counts no more.
        //
        // `work` is what the run has cost so far (plans/007-boundary 06 B1, B2), held to `work_budget`: apart from its
        // steps, which stand where every run's do. Past its budget it says so from there on, and that is how a trap by
        // it is told from one by the steps. `hosted` while a function of the host's runs (B8). An entry of a host's
        // with a work budget has a counter of its own too, on the native stack of the call that made it, with no limit
        // on memory (`entry_counter`).
        //
        // `far` is where the context has its table of pages (`far_pages_t`), made of its allocator as the first run to
        // count begins, or null for no table and nothing charged; `near` where the page of the last such read begins,
        // `near_bytes` of it its block's, 0 for none, which the table holds for certain; and `far_reads` how many were
        // charged.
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
            uint64_t work;
            uint64_t work_budget;
            bool hosted;
            far_pages_t **far;
            uintptr_t near;
            uint64_t near_bytes;
            uint64_t far_reads;
        };

        // A counter from none, held to `limit` on memory and to `work_budget`, UINT64_MAX for none of either.
        inline counter_t run_counter(uint64_t limit, uint64_t work_budget, far_pages_t **far = nullptr)
        {
            return {.base = 0, .used = 0, .kept = 0, .limit = limit, .past = false, .owed = 0, .inner = nullptr, .counting = {}, .storing = {}, .work = 0, .work_budget = work_budget, .hosted = false, .far = far, .near = 0, .near_bytes = 0, .far_reads = 0};
        }

        // The counter of a host's entry (plans/007-boundary 06 B4), which goes on from `work`. Its memory has no limit,
        // since a host's allocator is what bounds that (W6), and its counts of it begin in the middle, for an entry may
        // free a block that was made before it.
        inline counter_t entry_counter(uint64_t work, uint64_t work_budget, far_pages_t **far)
        {
            counter_t counter = run_counter(UINT64_MAX, work_budget, far);
            counter.used = uint64_t{1} << 62;
            counter.kept = uint64_t{1} << 62;
            counter.work = work;
            return counter;
        }

        // What the bytes an entry is lent for writing hold, by the counts of each string, array, map and interface
        // value that stands in them (03 T11): what their host says they do; a block no count of which is but the
        // context's, in what the host calls its own; or one that the context doesn't hold, in what it doesn't. It holds
        // what its list does and what that reaches; `unknown` when there was no memory to look.
        enum class held_t : uint32_t
        {
            right = 0,
            borrowed,
            foreign,
            unknown,
        };

        // An entry while it runs (plans/007-boundary 03-1): where its own part of the context's stacks begins, and what
        // stood in the context before it, which its end puts back. It stands on the native stack of the `run` that
        // made it, so an entry inside an entry allocates nothing to begin.
        enum class ran_t : uint32_t
        {
            returned = 0, // `results` holds the function's results, its write-backs after them
            trapped,      // the context's report says where, with the call stack in its frames
            busy,         // nothing ran: an entry of the context's is running, which ends with `breach_t::entry`
            refused,      // a batch's element holds a byte its type has no value for: those before it are done (04 T8)
        };

        struct context_t;

        // One turn of a batch (plans/007-boundary 04 B2, B3): how a register is bound anew for the next element, or
        // where what a scalar came to be goes when one ends.
        enum class batch_kind_t : uint8_t
        {
            same = 0,     // `bits`, whatever the element
            address,      // the element's place
            loaded,       // the scalar that stands there; with a stride of 0 a sum's, as the last element left it
            copied,       // the element's bytes, in the entry's own at `bits`
            copied_short, // the same of 8 to 16 bytes
            counted,      // the same with a count more for all that stands in them, the element's before given back
            text,         // a string made of the text there, likewise
        };
        struct batch_row_t
        {
            uint8_t *from; // the first element's place
            uint64_t bits;
            uint32_t stride;
            uint32_t size;
            uint32_t value; // among those the batch was given
            uint32_t form;  // of an element whose bytes are looked at first, or NO_TYPE_FORM
            uint32_t record; // of an element that holds a count, whose program is looked at first, or NO_RECORD
            uint32_t line;   // of one that is `counted` or `text`, on the context's list
            const uint8_t *kept; // where the context has the results that hold a count, or null for a register's
            bytecode::type_t type;
            batch_kind_t kind;
            uint8_t at;   // the register
            uint8_t sign; // how far a signed scalar's bits are shifted to its sign's place and back; 0 for any other
        };
        struct batch_t
        {
            // The next element from the return of the one before, or null where the batch has ended (`batch_ended`): by
            // the record, since the charging VM's `_execute` is this text too and it runs no batch.
            const uint32_t *(*next)(context_t *context);
            const batch_value_t *spans; // as the host gave them, for the entries that come to stand inside this one
            uint32_t count;
            uint32_t element; // the one that runs: as many are done
            const batch_row_t *given; // what an element gives from a register or the context's own, written as it ends
            uint32_t given_count;
            const batch_row_t *bound;
            uint32_t bound_count;
            bool looks; // an element's bytes are looked at first, those of one of `bound` at least
            bool takes; // an element has something of its own that holds a count
            const bytecode::callee_t *callee; // of the function that runs, and what a turn asks of it and of the entry
            uint64_t memory;                  // its frame's, as it is held
            uint32_t wrong; // the value whose bytes ended it
        };

        // Who says why a batch ended at `element`, for its value `value`: asked before the entry ends, since what the
        // context held for its host until then goes with it, and an element may stand there, or name it (AQ755).
        struct refusing_t
        {
            void (*say)(void *asked, uint32_t value, uint32_t element);
            void *asked;
        };

        // What an entry is given: `call`'s values, or a batch's first element's, whose `spans` say how far each stands
        // from the next, null for a plain entry. And where the elements that one of them stands for are: a span's, a
        // batch's where each has one, or the one value.
        struct given_t
        {
            const argument_t *values;
            const batch_value_t *spans;
            uint32_t count; // of the batch's elements; 1 for a plain entry
        };
        struct elements_t
        {
            const uint8_t *first;
            uint64_t count;
            uint64_t stride;
            uint32_t type; // an element's type word
            uint32_t form; // of a batch's, what each after the first is held to before it is read; or NO_TYPE_FORM
        };

        struct entry_t
        {
            entry_t *outer; // the one it stands in, whose host function started it; null for the outermost
            // What its host lent it, for the entries that come to stand inside it (03 T6); null for one by `run`.
            const bytecode::entry_callee_t *callee;
            uint32_t function; // the one that runs
            const argument_t *values;
            uint32_t made; // how many stood on the context's list before it
            uint32_t kept; // how many after those it leaves its host: its results' counts, and what it wrote's
            uint32_t depth; // how many stand, itself counted
            uint32_t first_frame;
            const bytecode::verified_program_t *program;
            const allocator_t *run_allocator;
            uint64_t step_budget;
            uint64_t steps;
            bool own_steps; // counted from 0, none of them the outer's
            batch_t *batch; // null for a plain entry
            uint32_t chunk;
            uint64_t used;
        };

        // One thread's execution context (D8): its stacks and limits, and its last entry's report, which stays until
        // the next. The one field another thread may write is `_step_limit`, through interrupt().
        struct context_t
        {
            const allocator_t *allocator;
            // The run's (W6): every value a run makes (strings, arrays, maps, interface values, a slice's header) and
            // the scratch of its sorts, equality walks and text writer; the entry's own, or the context's. The stacks,
            // the frames' memory and a trap's message stay the context's.
            const allocator_t *run_allocator;
            bool *refused; // of what a host's function takes being made anew (`renew_value`): one was refused; else null
            uint32_t recursion_limit;
            uint64_t step_budget;
            bool relocate_at_every_call;
            uint64_t map_seed; // options_t's
            uint64_t *registers;
            uint32_t register_capacity;
            frame_t *frames;
            uint32_t frame_capacity;
            uint32_t frame_count; // after an outermost entry's trap as they stood, the trapping one's last
            // Below how many frames a call does nothing but push one more (plans/008-speed 03 T13): the deepest that
            // the entry has nested, since what stood before is within the depth allowed, or the records' room where an
            // inlined call, which has no record, nested deeper (T19). Neither shrinks while an entry runs. 0 in the
            // test that moves the stacks at every call.
            uint32_t frame_mark;
            memory_chunk_t *chunks; // the frames' memory, each chunk kept once made
            uint32_t chunk_capacity;
            uint32_t chunk_count;
            uint32_t chunk;   // in use
            uint64_t used;    // bytes of it
            // The steps the run is held to: the innermost entry's budget, UINT64_MAX without one, and 0 once it was
            // interrupted, which stays until the outermost entry takes it back (plans/008-speed 03 T14). Between
            // entries it is what the last one left, or 0 where one was interrupted since: each holds its own as it
            // begins.
            uint64_t _step_limit;
            // The last entry's report: its trap, `none` when it returned, the trapping instruction's function and word
            // offset and its debug range (for a trap at the entry, the function's name range, the offset 0, and
            // `trap_at_entry`), and the steps it took and the deepest it nested. `program` is the running entry's, or
            // the last's; the report's own, with its frames' place among the context's, stands past the host's below.
            const bytecode::verified_program_t *program;
            const bytecode::callee_t *callees; // the running entry's program's
            bytecode::trap_t trap;
            uint32_t trap_function;
            uint32_t trap_offset;
            source::range_t trap_range;
            bool trap_at_entry;
            uint32_t trap_call; // where the trap is an inlined call's own, which of its function's, from 1; else 0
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
            // A constant's run's count (plans/006-abstraction 04 R6), or that of the entry that runs where it has a
            // work budget or stands in one that has (plans/007-boundary 06 B4); null for any other's.
            counter_t *counter;
            uint64_t memory_chunk_size;      // options_t's, its default applied
            uint32_t first_register_capacity; // the stacks' first room, which `shrink` gives the context back
            uint32_t first_frame_capacity;
            uint32_t first_chunks; // the chunks of its first state, 1 with `first_chunk`, which `shrink` keeps
            // The host's functions (plans/007-boundary 02), past everything a script's own code reads. The innermost
            // entry that runs, on this thread, or null (B5); the limits asked for meanwhile, which the next entry has.
            // The call of the host's in progress, or null, and the row that made it (B3). The last entry's trap when
            // it was one of the host's, by its index among the program's, or its breach, with the function that did it
            // and which of its values.
            entry_t *entry;
            bool interrupt_met; // an interrupt ended the outermost entry that runs, or one inside it
            bool limits_waiting;
            uint32_t waiting_recursion_limit;
            uint64_t waiting_step_budget;
            host_call_t *host_call;
            const uint32_t *host_call_at;
            uint32_t host_trap;
            breach_t breach;
            uint32_t breach_function;
            uint32_t breach_value;
            made_t *made; // of the context's allocator, a call's past the count it began with
            uint32_t made_count;
            uint32_t made_capacity;
            // The report's program and its frames, which stand where they stood until the context's next call: a nested
            // entry's lie past the entry's it stood in (03 B3).
            const bytecode::verified_program_t *trap_program;
            const bytecode::verified_program_t *reported; // the same, held for as long as the report stands; or null
            uint32_t trap_first;
            ran_t batch_ended;       // how the running batch did, set as its last element returned
            uint64_t given_calls; // of the host's functions that take one of the script's, so far: the last one's number
            uint32_t elements_done;  // of the last entry, a batch; 0 of any other
            bool trap_has_element;   // the report is a batch's, and `elements_done` the element it ended at
            uint32_t trap_frames;
            uint32_t trap_told; // the report's frames, an inlined call's its own among them (plans/008-speed 03 T3)
        };

        // The functions below are the run's VM's (vm.cpp.o). The charging VM (vm_charging.h,
        // plans/006-abstraction 04 R25) is vm.cpp built again with PYCO_SCRIPT_VM_CHARGING, which its wrapper alone
        // defines, and defines the same functions in `vm::charging`; there these declarations are left out, so no
        // call of the file's finds the run's VM's by its `context_t` argument, and none can call into it.
#if !defined(PYCO_SCRIPT_VM_CHARGING)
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

#if PYCO_SCRIPT_COVERAGE && !defined(PYCO_SCRIPT_VM_CHARGING)
        // How many times each row of the opcode table was dispatched, by every context of the process, by
        // bytecode::opcode_t (plans/003 10 R5): the coverage preset's alone, which the test runner writes out at exit.
        core::view_t<const uint64_t> code_counts();
        // And each `string_call` built-in's, by bytecode::built_in_t (005-data 10 R5).
        core::view_t<const uint64_t> built_in_counts();
        // And each parser's by its `T` (10-2, R10): `parse_int`'s at its type_t, then `parse_float`'s at TYPE_COUNT
        // plus its type_t.
        core::view_t<const uint64_t> parse_counts();
#endif

        // What an entry runs: a function a host found, or one a script gave it (04-3), whose places are its type's and
        // whose captures stand in the frame that gave it, null for one that has none.
        struct entered_t
        {
            const bytecode::entry_callee_t *callee;
            uint32_t function;
            const uint8_t *captures;
        };

        // The run's VM's alone, which the charging VM calls too, since neither runs anything nor makes a block:
        //
        // Whether `at`, `size` bytes, lies in what the script lent for writing to the function of the host's that is
        // in progress, `program`'s: a variable of the script's, which holds its counts.
        bool is_lent_on(const context_t *context, const bytecode::verified_program_t *program, const void *at, uint64_t size);
        // Whether a value of `type` at `at` is of another program's (03 T3): a string, an array or a map that is a
        // constant of none of `program`'s, or an array or a map whose types are numbered otherwise, for the value that
        // is one itself; and with asserts for each that stands in it, `*kind` then saying what. Two programs of one
        // text number their types alike, so of theirs the constants alone are told.
        bool is_anothers(const bytecode::verified_program_t *program, uint32_t type, const uint8_t *at, bytecode::record_kind_t *kind);
        // The function that parameter `index` of the call numbered `number` is, and its program; false where no call
        // that stands has the number.
        [[nodiscard]] bool find_given(const context_t *context, uint64_t number, uint32_t index, entered_t *entered, const bytecode::verified_program_t **program);

#if !defined(PYCO_SCRIPT_VM_CHARGING)
        // Runs the function at `function` of `program` with `arguments`' bits, one per parameter, each canonical for
        // its parameter's type, and writes its results' bits to `results`, which holds as many as the function's
        // results. An address parameter's argument is the address of a struct of its slot's record, aligned as it is: a
        // struct result's is the area the run writes it to (plans/005-data 01 R10), which a host never calls, since no
        // function with an address in its signature is callable. The entry counts one level, then one step, as a call
        // does. An allocation refused in the run, the register stack's, the frame records' or the frames' memory's
        // growth, traps with out_of_memory at the call that needed it, or at the entry. The run's values (strings,
        // arrays, maps, interface values) and its scratch come from `run_allocator` (W6), 0 the context's, and each is
        // released to it by the time the run returns, a trap's too, but for what a struct area holds (release_area).
        // `step_budget` is this entry's alone, 0 the context's, or for an entry inside another what that one has left.
        [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr, uint64_t step_budget = 0);
        // `run` of a function a host can call, by `call`'s own list (03-2): each value at its address, held to its
        // place by the caller, as T4 to T6 and T1 have it. A scalar is read from there and written back there, a record
        // is read and written where it stands, and a result that holds a count is copied there, its counts the
        // context's (`made_kind_t::record`). What is given by value, and a text's string, is the entry's own copy with
        // counts of its own, whatever becomes of the host's while it runs (AQ727).
        [[nodiscard]] ran_t enter(context_t *context, const bytecode::verified_program_t *program, const entered_t &entered, const argument_t *values, const allocator_t *run_allocator, uint64_t step_budget);
        // The same for each of `count` elements, 1 at least, in one entry: `values` are the first one's, and `spans`
        // say how far each stands from the next (04). `refused` where an element holds a wrong byte, which `refusing`
        // has said.
        [[nodiscard]] ran_t enter_batch(context_t *context, const bytecode::verified_program_t *program, const entered_t &entered, const argument_t *values, const batch_value_t *spans, uint32_t count, const allocator_t *run_allocator, uint64_t step_budget, const refusing_t &refusing);
        // The elements that value `index` of what an entry is given stands for; none for a text.
        elements_t elements_given(const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const given_t &given, uint32_t index);
        // Whether a byte from `from` to `to` stands in an array, a map or an interface value that the elements hold, to
        // any depth; false too when the context's allocator gives no memory to look.
        bool is_reached(const context_t *context, const bytecode::verified_program_t *program, const elements_t &elements, const uint8_t *from, const uint8_t *to);
        // The function in progress has its own copy, `size` bytes at `at` until it returns, of a value it was lent,
        // whose counts are the script's; and one count more of all that stands in the value of `record` at `at`, which
        // is written at `to` as it is then held, given back once that function has returned. False when the context's
        // allocator refuses, nothing then written.
        [[nodiscard]] bool note_copy(context_t *context, const void *at, uint32_t size);
        [[nodiscard]] bool hold_counted(context_t *context, const bytecode::verified_program_t *program, uint32_t record, const uint8_t *at, uint8_t *to);
        // How each string, array, map and interface value in what an entry is lent for writing is held, by what its
        // host says of it: `right`, or how the first that isn't is, its argument in `*index` and what it is in `*kind`.
        held_t held_by(const context_t *context, const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, uint32_t *index, bytecode::record_kind_t *kind);
        // The same of a string of the host's own, by its word.
        held_t string_held(const context_t *context, uint64_t word);
        // A value of `record` of the host's own: each block that stands in it counted once more, or let go to the
        // context's allocator, whichever entry runs, its bytes then zero (03-3).
        void retain_value(const bytecode::verified_program_t *program, uint32_t record, uint8_t *at);
        // The same value held apart from what the script that runs may still write (AQ816): an array, a map or an
        // interface's value that it has a reference for writing into, with all that stands in it, is made anew, by the
        // context's allocator. Outside every entry nothing is. False when the allocator refuses, the value whole still.
        [[nodiscard]] bool renew_value(context_t *context, const bytecode::verified_program_t *program, uint32_t record, uint8_t *at);
        void release_value(context_t *context, const bytecode::verified_program_t *program, uint32_t record, uint8_t *at);
        // A struct constant written at `at`, whose strings, arrays and maps are the program's and count nothing.
        void write_constant(const bytecode::verified_program_t *program, uint32_t constant, uint8_t *at);
        // A string of `length` bytes from the context's allocator, counted once and on no list; 0 when it refuses.
        uint64_t new_string(context_t *context, const char *bytes, uint32_t length);
        void release_string(context_t *context, uint64_t word);
        // The same of what an entry is given, its argument in `*index`: those that are one themselves in every build,
        // and a batch's first element's, since each other's is looked at as it is bound.
        bool is_given_anothers(const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, uint32_t *index, bytecode::record_kind_t *kind);
        // Gives back what stands on the context between entries: what its host made and what its last entry gave.
        void release_results(context_t *context);
        // The last entry's report gone, its message with it, and the program it was read by let go.
        void forget_report(context_t *context);
        // Whether an entry may start on the context: none runs, or a function of the host's that may call script does
        // (20 "Nested entries"), whose entry then stands inside the one that called it.
        bool may_enter(const context_t *context);

        // Releases the counted values a struct area of `record` holds (plans/005-data 05 R3), and zeroes it: an entry's
        // struct parameter's or result's area, which a run writes and its host owns, once it has read them, whether the
        // run returned or trapped.
        void release_area(const context_t *context, uint32_t record, uint8_t *area);

        // The word offset in its caller's code of the call that made the frame at `frame`, one that stands or one of
        // the report's, whose functions are `program`'s: NO_OFFSET for an entry's.
        uint32_t call_offset(const context_t *context, const bytecode::verified_program_t *program, uint32_t frame);
#endif

#if !defined(PYCO_SCRIPT_VM_CHARGING)
        // ---- for the header's functions a host calls inside a call (plans/007-boundary 02 Q1) -----------------------
        //
        // What makes, counts or moves a value is the VM's, so all of it is here and the header's functions only read a
        // call and name a type. Each type is a text form of the program's.

        // The last entry's message, a copy of `text` in the context's allocator, in place of the one it has: what a
        // breach was, once the entry has ended (T7). False when the allocator refuses, and it has none.
        [[nodiscard]] bool set_message(context_t *context, core::string_view_t text);
        // The call's window, an argument each: good until a function of the header is called with the call or its
        // context.
        const uint64_t *arguments_of(const host_call_t *call);
        // The call of a host's function that the row at `pc` of the innermost frame makes (B3): `none`, its results in
        // the window, or how it ends the entry, which the context's `host_trap` or `breach` then says more of.
        // `_execute`'s, and the tests' oracles', whose frames are their own.
        bytecode::trap_t call_host(context_t *context, const uint32_t *pc);
        // Records a breach of the call in progress, the first alone; nothing where no function of the host's runs.
        void breach(context_t *context, breach_t kind, uint32_t value = 0);
        // What the context holds of its own past the first `count`, given back: what a call made, which the call itself
        // does, and what was made with none in progress.
        void release_made(context_t *context, uint32_t count);
        // A string of `length` bytes, an array of `count` elements, `stride` bytes apart, each copied with a count of
        // its own for what it holds, and an entry put into a map, the last two of `form` among the forms of `program`,
        // the running entry's or another: `*word` is what a value of the type holds, 0 the empty one. Each is the
        // context's until the call ends, and one made between entries, of the context's allocator, until the next
        // entry has (03 Q2). False, and `*word` as it was, for bytes that are no UTF-8, for an element, a key or a
        // value its type does not hold, past the most either holds, and when the allocator refuses. A map that was not
        // made here since is copied first, so the script's stays as it is.
        [[nodiscard]] bool make_string(context_t *context, const char *bytes, uint64_t length, uint64_t *word);
        [[nodiscard]] bool make_array(context_t *context, const bytecode::verified_program_t *program, uint32_t form, const uint8_t *elements, uint64_t count, uint64_t stride, uint64_t *word);
        [[nodiscard]] bool insert_entry(context_t *context, const bytecode::verified_program_t *program, uint32_t form, const uint8_t *key, const uint8_t *value, uint64_t *word);
        // The place of the call in progress's declared result `index`, where it is one of `record`'s sort; else the
        // breach, and null. Whoever gives a result asks for it once, and then gives by one of the three below: a
        // scalar's bits, tested once the function has returned where its type leaves any to test;
        const bytecode::host_place_t *result_place(host_call_t *call, uint32_t index, bool record);
        void give_scalar(host_call_t *call, uint32_t index, uint64_t bits);
        // a record's value copied, with a count for what it holds, where one its type does not hold is a breach;
        void give_record(host_call_t *call, uint32_t index, const uint8_t *value);
        // and a string of `length` bytes copied: the program's own from the start, by the one count that it is made
        // with, so nothing of it is walked (plans/008-speed 04 U9). False as `make_string` is.
        [[nodiscard]] bool give_string(host_call_t *call, uint32_t index, const char *bytes, uint64_t length);
        // A value of `form` written over the one at `to`, lent for writing: what it holds counted, then what `to` held
        // released: `wrong`, and nothing written, for one its type does not hold; `refused` where the run's allocator
        // gives no memory to hold it apart from what the script may write (`renew_value`).
        enum class stored_t : uint8_t
        {
            stored = 0,
            wrong,
            refused,
        };
        [[nodiscard]] stored_t store_value(context_t *context, uint32_t form, uint8_t *to, const uint8_t *value);
        // The array at `slot`, lent for writing, its elements its own, so a write reaches no other holder: `*elements`
        // their address, null for an empty array. False when the allocator refuses, the array as it was.
        [[nodiscard]] bool own_elements(context_t *context, uint32_t form, uint8_t *slot, uint8_t **elements);
        // A map's entry at or after `*position`, in the order its keys were inserted, and `*position` past it; false
        // once there is none.
        bool next_entry(uint64_t word, uint64_t *position, const uint8_t **key, const uint8_t **value);
#endif

        // Where the last entry's trap is reported (plans/006-abstraction 01 R24): the innermost frame whose function
        // has a source, its function, the trapping instruction's offset or its call's, and that instruction's debug
        // range (empty without debug info). A trap inside a function with no source, a built-in's, is its caller's
        // call's. A row of an inlined call is its own function's, whose code stands in the frame's (008/03 T3).
        struct trap_place_t
        {
            uint32_t frame; // its index in the machine's frames, the innermost `trap_first + trap_frames - 1` (AQ394)
            uint32_t function;
            uint32_t offset; // in the code of the frame's function
            uint32_t call;   // which of that function's inlined calls it stands in, from 1, or 0
            source::range_t range;
            bytecode::debug_position_t position; // all zero without debug info
        };
#if !defined(PYCO_SCRIPT_VM_CHARGING)
        trap_place_t trap_place(const context_t *context);
        // The report's frame `index` of `trap_told`, the innermost first.
        trap_place_t trap_frame(const context_t *context, uint32_t index);
        // The same of the host's call in progress: where in the script it was called from (B3).
        trap_place_t host_call_place(const context_t *context);

        // The dispatch the VM was built with, for a suite's log (R1).
        core::string_view_t dispatch_name();
#endif
    } // namespace vm

    // A call of a host's function while it runs (plans/007-boundary 02 B3), on the native stack of the routine that
    // makes it. Its arguments are the window's registers, a scalar's bits or a record's address, found by the window's
    // place each time they are asked for, since what the host does may move the stack. Its results stand here, apart
    // from them, until the function has returned (N3): the scalars', then the write-backs, which begin as the arguments
    // they go back to.
    struct host_call_t
    {
        vm::context_t *context;
        const bytecode::host_callee_t *callee;
        const bytecode::verified_program_t *program; // that makes it
        host_call_t *outer;      // the one it stands in, or null
        uint64_t number;         // among its context's that were given a function, or 0 for one that takes none (04-3)
        uint32_t window;         // its first register's place in the context's registers
        uint32_t function;       // among the program's
        uint32_t made;           // where its own part of what the context's calls made begins
        uint32_t raised;         // 1 more than the trap it raised, among the program's, or 0; or vm::RAISED_OUT_OF_MEMORY
        vm::breach_t breach;     // its first
        uint32_t breach_value;   // which of its parameters or declared results, where the breach is of one
        // A bit for each declared result: the scalars', which `results` holds, and the records', whose addresses are
        // among the arguments.
        uint64_t given[(bytecode::RESULTS_MAXIMUM + bytecode::PARAMETERS_MAXIMUM + 63) / 64];
        uint64_t results[bytecode::RESULTS_MAXIMUM];
    };

#if !defined(PYCO_SCRIPT_VM_CHARGING)
    namespace vm
    {
        inline const bytecode::host_place_t *result_place(host_call_t *call, uint32_t index, bool record)
        {
            const bytecode::host_callee_t &callee = *call->callee;
            const bytecode::host_place_t *place = index < callee.declared_count ? &callee.places[callee.parameter_count + index] : nullptr;
            if (place == nullptr || (place->record != bytecode::NO_RECORD) != record)
            {
                breach(call->context, breach_t::result, index);
                return nullptr;
            }
            return place;
        }

        inline void give_scalar(host_call_t *call, uint32_t index, uint64_t bits)
        {
            call->results[call->callee->places[call->callee->parameter_count + index].at] = bits;
            call->given[index / 64] |= uint64_t{1} << (index % 64);
        }
    } // namespace vm
#endif
} // namespace pyco_script
