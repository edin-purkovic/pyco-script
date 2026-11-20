#pragma once
// tests/fuzzer/fuzzer.h - the coverage-guided fuzzer of Pyco Script's own (plans/003 10-3, R13, R16-R25), the
// `pyco-script-fuzzer` library, outside libpyco_script.a as every test library is. The instrumentation is the
// compiler's: on the `fuzz` preset the library's modules are built with
// `-fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp`, and the callbacks they call are defined here
// (callbacks.cpp), so no runtime is linked and no outside code enters the build (R13). The engine is the loop around
// them (engine.cpp):
// - feedback: each counter's hits bucketed (1, 2, 3, 4-7, 8-15, 16-31, 32-127, 128 and more), and an input kept when
//   it gives any counter a bucket it never had;
// - scheduling: the next input's base drawn from the corpus by weight, favouring the entries that added the most and
//   the smaller ones, recent ones boosted for a count of inputs, never a time (R17: a run is a function of its seed
//   and the binary alone);
// - mutations: bytes flipped, set, inserted, deleted and copied, two entries spliced, a dictionary's words, the
//   operands of recent compares written in, and a target's own structured mutator, by fixed weights (R18);
// - crashes and hangs: each input written to a mapped file before it runs, so whatever ends the process leaves it on
//   disk, and a per-input bound enforced by a thread of its own (R19);
// - the merge: the corpus replayed smallest first, keeping only the entries that still add coverage.
// Without the instrumentation (every other preset, and a compiler without these hooks) the engine runs as a plain
// mutator, and `instrumented()` says so (R23).

#include "test/test.h"

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace fuzzer
    {
        // ---- coverage (callbacks.cpp) -----------------------------------------------------------------------------

        // Whether the instrumented code registered its 8-bit counters, so feedback means anything.
        bool instrumented();
        // The counters' count, over every region registered.
        uint32_t counter_count();
        // The regions, each an instrumented object's counters, in registration order: the one at `index`, its `size`
        // counters, which the engine reads after an input runs.
        uint32_t region_count();
        const uint8_t *region(uint32_t index, uint32_t *size);
        // Every counter zeroed, before an input runs.
        void clear_counters();

        // The operands of recent compares, the last COMPARE_RING of each width (1, 2, 4 and 8 bytes), as the
        // trace-cmp callbacks and the switch's report them (R18). Only a compare against a constant of the binary is
        // kept, made while the target runs (trace_compares), and never against 0: a compare of two values, or one
        // the engine's own calls into the library make, can hold an address, and an address in an input would make
        // the run depend on where the process was loaded, not on the seed and the binary alone (R17). The cost: a
        // compare of two values, whose values can come from the input, guides no mutation.
        constexpr uint32_t COMPARE_WIDTHS = 4;
        constexpr uint32_t COMPARE_RING = 64;

        struct compare_t
        {
            uint64_t constant;
            uint64_t variable;
        };

        // The ring of width `width_index` (0: 1 byte, 1: 2, 2: 4, 3: 8): its pairs, of which `count` are filled.
        const compare_t *compares(uint32_t width_index, uint32_t *count);
        void clear_compares();
        // Compares are kept only between trace_compares(true) and trace_compares(false), around the target's run.
        void trace_compares(bool tracing);

        // ---- the engine (engine.cpp) ------------------------------------------------------------------------------

        // A target: one input run, true when it ran as it must, false when it found a failure it reports itself. A
        // crash, an assert, a sanitizer's report or the hang bound ends the process instead, and the mapped file holds
        // the input.
        using target_t = bool (*)(void *user_data, const uint8_t *data, size_t size);
        // A target's own structured mutation of `data`, `size` bytes of `capacity`, in place: the new size, or 0 when
        // it found nothing to change.
        using mutator_t = size_t (*)(void *user_data, test::random_t *random, uint8_t *data, size_t size, size_t capacity);

        struct seed_t
        {
            const uint8_t *data;
            size_t size;
        };

        struct options_t
        {
            uint64_t seed;         // the run's generator: the run is a function of it and the binary (R17)
            uint32_t inputs;       // how many inputs run
            uint32_t maximum_size; // an input's bytes at most
            bool feedback;         // keep an input that adds coverage; off, the corpus is the seeds alone (R22)
            bool compares;         // write recent compares' constants into inputs
            const core::string_view_t *dictionary;
            uint32_t dictionary_count;
            mutator_t structured;        // null for none
            const char *mapped_path;     // the file each input is written to before it runs; null for none
            uint32_t input_milliseconds; // the hang bound: past it the process ends; 0 for none
            uint32_t progress_every;     // inputs between progress lines; 0 for none
            const char *name;            // the run's name in its lines
            const char *corpus_path;     // the corpus at the end, after the merge, written there (write_corpus), and the
                                         // slowest input beside it as `<path>.slowest`, a corpus of one; null for none
            // The processor clock the slowest input is told by, read as each input starts and ends: null for the input
            // thread's own. A test plants its own schedule here, so that a run is no function of the clock is checked
            // without the clock deciding it (AQ235). The hang bound reads the thread's own clock whatever this is.
            uint64_t (*processor_nanoseconds)(void *clock_data);
            void *clock_data;
        };

        struct result_t
        {
            uint32_t inputs;                        // run
            uint32_t corpus;                        // entries at the end, after the merge
            uint32_t reached;                       // counters reached at the end
            uint32_t found_at;                      // the input that failed, from 0, when `failed`
            bool failed;                            // the target returned false
            core::array_t<uint8_t> failing;         // that input's bytes
            uint64_t slowest_nanoseconds;           // the slowest input's wall time, for R19's hang bound; nothing else reads it
            uint64_t slowest_processor_nanoseconds; // the slowest input's processor time, which the bound is held to
            uint32_t merges;                        // the corpus's merges during the run, at its entries' cap or its bytes' (AQ174)
            uint64_t digest;                        // FNV-1a of the corpus's entries in order, sizes and bytes (R17)
        };

        // Runs `target` from `seeds` under `options`, into `result`, whose `failing` the caller destroys. False when an
        // allocation was refused or the mapped file could not be made.
        [[nodiscard]] bool run(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> seeds, const options_t &options, result_t *result);

        // The merge alone (run ends with it too): of `entries`, those that still add coverage when replayed smallest
        // first, by index into `kept`, in that order, and into `reached`, when not null, the counters they reach. False
        // when refused.
        [[nodiscard]] bool merge(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> entries, core::array_t<uint32_t> *kept, uint32_t *reached);

        // Each entry of a corpus file (write_corpus) run once, in order, until one fails: true when every one passed;
        // false too when the file can't be read whole, which `read` tells.
        bool replay(const allocator_t *allocator, target_t target, void *user_data, const char *path, bool *read);

        // A failing input made smaller (R19): runs of its bytes taken out, halving, then single bytes, each candidate
        // kept when `still_fails` says it still fails, until nothing more can go. Into `reduced`. False when refused.
        using still_fails_t = bool (*)(void *user_data, const uint8_t *data, size_t size);
        [[nodiscard]] bool reduce(const allocator_t *allocator, const uint8_t *data, size_t size, still_fails_t still_fails, void *user_data, core::array_t<uint8_t> *reduced);

        // The mapped file's input: its length, then its bytes, as run() writes them before each input runs. False when
        // the file can't be read.
        bool read_mapped(const char *path, core::array_t<uint8_t> *input);

        // A corpus as a file (R21: each process's corpus kept, then merged across processes): its entries one after
        // another, each as the mapped file holds an input, its length in 4 bytes and then its bytes. A mapped file is
        // no corpus: past its input it holds what longer inputs left. read_corpus appends each entry's bytes to
        // `bytes` and its size to `sizes`. False when the file can't be written or read whole, or an allocation was
        // refused.
        [[nodiscard]] bool write_corpus(const char *path, core::view_t<const seed_t> entries);
        // The digest the end line prints of a corpus (result_t::digest), of `entries` in order: so a replay, which
        // keeps every input it runs, is shown to have run exactly a corpus's entries.
        uint64_t corpus_digest(core::view_t<const seed_t> entries);
        [[nodiscard]] bool read_corpus(const char *path, core::array_t<uint8_t> *bytes, core::array_t<uint32_t> *sizes);

        // For the self tests alone (AQ61): with it on, the watch, between its read of the input thread's clock and its
        // decision, waits for that clock to pass its read and then for two more inputs to begin, so an input begins
        // between the two every time, the order an old watch wrapped on. Off unless a self test sets it; the long runs
        // and the coverage targets never do. The watch thread alone reads it, so the input thread's path is
        // unchanged. Turning it either way clears the count of races arranged, each one whose waits all completed.
        void race_the_watch(bool on);
        // The corpus's bytes at which it is merged (AQ174): 1.5 GB, so a long run's footprint stays its corpus's, which
        // a process of the milestone's four fits; a self-test sets another, 0 putting the default back.
        void set_corpus_bytes_cap(uint64_t bytes);
        // The corpus's entries at which it is first merged (4,096); after a merge, at half as many again as it kept
        // (AQ322). A self-test sets another, 0 putting the default back.
        void set_corpus_entries_cap(uint32_t entries);
        uint32_t races_arranged();

        // ---- reduction in processes of their own (reduction.cpp) ---------------------------------------------------

        // A failure's signature, read from a replay's output line by line, so a reduction keeps only candidates that
        // fail as the input did (pyco-62's ruling at 10-3-2: an input reduced into another failure pins the wrong
        // bug, and the original is lost):
        // - a trap or a sanitizer's report: lldb's stop reason, without what it gives in parentheses, which can be an
        //   address, and the first frame of the backtrace in a module of the library, by its function's name;
        // - a target's reported failure: the line it prints, `fuzz failure: <what>`, its input's size or text on the
        //   lines after it, so they are no part of it;
        // - a hang: the watchdog's line.
        // Empty when the replay did not fail.
        constexpr size_t SIGNATURE_CAPACITY = 1024;

        struct signature_reader_t
        {
            char reason[256];
            char frame[512];
            char reported[512];
            bool hang;
        };

        void read_signature_line(signature_reader_t *reader, const char *line);
        void failure_signature(const signature_reader_t *reader, char *signature, size_t capacity);

        struct reduction_result_t
        {
            bool fails;                        // the input failed when replayed alone
            char original[SIGNATURE_CAPACITY]; // its signature
            char reduced[SIGNATURE_CAPACITY];  // the reduced input's, replayed once more
            uint32_t candidates;               // replays run, the input's and the last one's among them
        };

        // A failing input reduced (reduce), each candidate written to `candidate_path` as a corpus of one and replayed
        // by `command`, a shell command the candidate's quoted path ends (a debugger's launch of the suite's replay
        // option, so a trap writes no crash report and its stop shows its backtrace), kept only when it fails with the
        // input's signature. True when the input failed, the reduction was made, and the reduced input's signature is
        // the input's; `result` says which.
        [[nodiscard]] bool reduce_in_processes(const allocator_t *allocator, const uint8_t *data, size_t size, const char *command, const char *candidate_path, core::array_t<uint8_t> *reduced, reduction_result_t *result);

        // ---- the dictionary (dictionary.cpp) ----------------------------------------------------------------------

        // Pyco Script's own words: every token whose spelling the lexer's table (syntax/tokens.inc) gives in
        // backquotes, the keywords, the operators and the punctuation, without them (R18), for the source target. Views
        // into static text, `count` of them.
        const core::string_view_t *pyco_dictionary(uint32_t *count);
    } // namespace fuzzer
} // namespace pyco_script
