// tests/fuzzer/engine.cpp - the fuzzer's loop (fuzzer.h, plans/003 10 R17-R19): the corpus and its scheduling, the
// mutations, the feedback of the 8-bit counters, the mapped file each input is written to before it runs, the hang
// bound's watchdog, the merge, one input replayed from a file, and a failing input reduced.

#include "fuzzer.h"

#include <pyco-script/src/core/atomic.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace pyco_script
{
    namespace fuzzer
    {
        namespace
        {
            // A counter's hits as the bit of its bucket: 1, 2, 3, 4-7, 8-15, 16-31, 32-127, 128 and more.
            uint8_t _bucket_bit(uint8_t hits)
            {
                if (hits == 0)
                {
                    return 0;
                }
                if (hits <= 3)
                {
                    return static_cast<uint8_t>(1u << (hits - 1));
                }
                if (hits <= 7)
                {
                    return 1u << 3;
                }
                if (hits <= 15)
                {
                    return 1u << 4;
                }
                if (hits <= 31)
                {
                    return 1u << 5;
                }
                return hits <= 127 ? 1u << 6 : 1u << 7;
            }

            // The buckets each counter has reached, a byte of bits each, over every region.
            struct _seen_t
            {
                core::array_t<uint8_t> bits;
                uint32_t reached; // counters with any bit
            };

            bool _make_seen(const allocator_t *allocator, _seen_t *seen)
            {
                *seen = {.bits = {.allocator = allocator}, .reached = 0};
                if (!core::resize(&seen->bits, counter_count()))
                {
                    return false;
                }
                if (seen->bits.count > 0)
                {
                    memset(seen->bits.data, 0, seen->bits.count);
                }
                return true;
            }

            // How many buckets the last input reached that `seen` lacks, added to it. Recorded with feedback off too,
            // so a run's reach is told either way; feedback decides only what is kept.
            uint32_t _new_bits(_seen_t *seen)
            {
                uint32_t added = 0;
                uint32_t at = 0;
                for (uint32_t index = 0; index < region_count(); index++)
                {
                    uint32_t size = 0;
                    const uint8_t *counters = region(index, &size);
                    for (uint32_t offset = 0; offset < size && at < seen->bits.count; offset++, at++)
                    {
                        // Most counters stay zero: a zero word of eight is passed in one read.
                        uint64_t word = 1;
                        if (offset + 8 <= size && at + 8 <= seen->bits.count)
                        {
                            memcpy(&word, counters + offset, 8);
                        }
                        if (word == 0)
                        {
                            offset += 7;
                            at += 7;
                            continue;
                        }
                        uint8_t bit = _bucket_bit(counters[offset]);
                        if (bit == 0 || (seen->bits.data[at] & bit) != 0)
                        {
                            continue;
                        }
                        added++;
                        seen->reached += seen->bits.data[at] == 0 ? 1 : 0;
                        seen->bits.data[at] = static_cast<uint8_t>(seen->bits.data[at] | bit);
                    }
                }
                return added;
            }

            // ---- the mapped file (R19) ------------------------------------------------------------------------------

            // The input's length, 4 bytes, then its bytes, written before it runs, so a process that ends inside the
            // target leaves it on disk.
            struct _mapped_t
            {
                uint8_t *memory;
                size_t size;
#if defined(_WIN32)
                HANDLE file;
                HANDLE mapping;
#else
                int descriptor;
#endif
            };

            bool _map(const char *path, size_t capacity, _mapped_t *mapped)
            {
                *mapped = {};
                mapped->size = 4 + capacity;
#if defined(_WIN32)
                // Win32's branch: CreateFileMapping over the file, unbuilt here (docs/claude/verification.md, by hand).
                mapped->file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (mapped->file == INVALID_HANDLE_VALUE)
                {
                    return false;
                }
                mapped->mapping = CreateFileMappingA(mapped->file, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(mapped->size), nullptr);
                mapped->memory = mapped->mapping ? static_cast<uint8_t *>(MapViewOfFile(mapped->mapping, FILE_MAP_WRITE, 0, 0, mapped->size)) : nullptr;
                return mapped->memory != nullptr;
#else
                mapped->descriptor = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
                if (mapped->descriptor < 0)
                {
                    return false;
                }
                if (ftruncate(mapped->descriptor, static_cast<off_t>(mapped->size)) != 0)
                {
                    close(mapped->descriptor);
                    return false;
                }
                void *memory = mmap(nullptr, mapped->size, PROT_READ | PROT_WRITE, MAP_SHARED, mapped->descriptor, 0);
                if (memory == MAP_FAILED)
                {
                    close(mapped->descriptor);
                    return false;
                }
                mapped->memory = static_cast<uint8_t *>(memory);
                return true;
#endif
            }

            void _write_mapped(_mapped_t *mapped, const uint8_t *data, size_t size)
            {
                if (!mapped->memory)
                {
                    return;
                }
                uint32_t length = static_cast<uint32_t>(size);
                memcpy(mapped->memory, &length, 4);
                if (size > 0)
                {
                    memcpy(mapped->memory + 4, data, size);
                }
            }

            void _unmap(_mapped_t *mapped)
            {
                if (!mapped->memory)
                {
                    return;
                }
#if defined(_WIN32)
                UnmapViewOfFile(mapped->memory);
                CloseHandle(mapped->mapping);
                CloseHandle(mapped->file);
#else
                munmap(mapped->memory, mapped->size);
                close(mapped->descriptor);
#endif
                *mapped = {};
            }

            // ---- the hang bound (R19) -------------------------------------------------------------------------------

            // A thread of its own watches the input running: past the bound it says so and ends the process, as the
            // generator's bound does, the mapped file holding the input. The bound is the input thread's processor
            // time, not the wall clock's (pyco-62's ruling at 10-3-2): a hang in Pyco Script's code spins, and a
            // machine that stalls a process, paging or not scheduling it, ends no input. The line names the input's
            // number, so two runs of one seed that end so can be told apart: the same number is one slow input (R17),
            // another is not. Every time the watch compares is one it read itself. It once read the clock and then the
            // input's start, which the input thread had stored: an input begun between the two stored a start later
            // than the watch's read, the difference wrapped, and the input was ended at once, as five of 10-3-2's
            // redo's eight processes were within 35 s, the block target's inputs of tens of microseconds most. So the
            // watch takes an input's first read as its start, one poll late at most, an input begun since (`runs`)
            // starting it again, and a read that goes back or can't be made (0) is passed over.
            struct _watch_t
            {
                test::thread_clock_t input; // the thread inputs run on, run()'s caller
                uint32_t runs;              // inputs begun, the merge's replays among them, relaxed: a new one restarts
                uint32_t index;             // the input's number in the run, as found_at counts it, relaxed
                uint32_t running;
                uint32_t stop;
                uint32_t bound_milliseconds;
                const char *name;
                test::thread_t thread;
            };

            // The self tests' seam (AQ61): off unless race_the_watch() sets it, read by the watch thread alone.
            uint32_t _racing = 0;
            uint32_t _races = 0; // races arranged since it was set, each with every wait completed

            // Between the watch's read of the input thread's clock, `now`, and its decision: the clock waited past
            // `now`, then two more inputs begun. The second read its start after the first stored its `runs`, which
            // was after the watch saw the clock past `now`, so any start an input thread stores is later than `now`:
            // the order that once wrapped the watch's difference, made every time. A wait gives up after 1 s, or when
            // the watch is stopped, and then no race is counted.
            void _arrange_race(_watch_t *watch, uint64_t now)
            {
                uint64_t deadline = test::wall_nanoseconds() + 1000000000ull;
                while (test::thread_nanoseconds(watch->input) <= now)
                {
                    if (core::load_relaxed(&watch->stop) != 0 || test::wall_nanoseconds() > deadline)
                    {
                        return;
                    }
                    test::sleep_microseconds(100);
                }
                uint32_t runs = core::load_relaxed(&watch->runs);
                while (core::load_relaxed(&watch->runs) - runs < 2)
                {
                    if (core::load_relaxed(&watch->stop) != 0 || test::wall_nanoseconds() > deadline)
                    {
                        return;
                    }
                    test::sleep_microseconds(100);
                }
                core::store_relaxed(&_races, core::load_relaxed(&_races) + 1);
            }

            void _watch(void *argument)
            {
                _watch_t *watch = static_cast<_watch_t *>(argument);
                uint32_t watched = 0;
                uint64_t started = 0;
                bool timing = false;
                while (core::load_relaxed(&watch->stop) == 0)
                {
                    test::sleep_microseconds(10000);
                    if (core::load_relaxed(&watch->running) == 0)
                    {
                        timing = false;
                        continue;
                    }
                    uint32_t runs = core::load_relaxed(&watch->runs);
                    uint64_t now = test::thread_nanoseconds(watch->input);
                    if (now == 0)
                    {
                        continue;
                    }
                    if (core::load_relaxed(&_racing) != 0)
                    {
                        _arrange_race(watch, now);
                    }
                    if (!timing || runs != watched || now < started)
                    {
                        timing = true;
                        watched = runs;
                        started = now;
                        continue;
                    }
                    if (now - started > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)
                    {
                        fprintf(stderr, "pyco-script-fuzzer: %s: input %u passed its %u ms bound of processor time, so the process ends; the mapped file holds it\n", watch->name, core::load_relaxed(&watch->index), watch->bound_milliseconds);
                        fflush(stderr);
                        _Exit(1);
                    }
                }
            }

            // ---- the corpus -----------------------------------------------------------------------------------------

            struct _entry_t
            {
                uint32_t first; // in the corpus's bytes
                uint32_t size;
                uint32_t score;    // the buckets it added when kept
                uint32_t added_at; // the input it was found at
            };

            // Entries: at the cap the corpus is merged, and after a merge that keeps most of them, only once it has
            // grown by half again, as at its bytes (AQ322: a merge that kept every entry left the corpus at the cap, so
            // each new entry merged it again; sources_1 of 47967a8's coverage hour spent 26 minutes a merge there).
            // Neither cap is then a hard one; what bounds the corpus is that an entry is kept only when it adds a
            // bucket, at most eight a counter, and each holds at most `maximum_size` bytes.
            constexpr uint32_t _CORPUS_CAP = 4096;
            uint32_t _corpus_entries_cap = _CORPUS_CAP;
            // Bytes: the corpus is merged when its inputs reach them too (AQ174: a block process's footprint reached
            // 2.4 GB at 2,254 entries of up to 787 KB), and after a merge that keeps most of them, only once it has
            // grown by half again, so a corpus that needs its bytes is not merged at every entry.
            constexpr uint64_t _CORPUS_BYTES_CAP = uint64_t{1536} << 20;
            uint64_t _corpus_bytes_cap = _CORPUS_BYTES_CAP;
            constexpr uint32_t _RECENT = 2000;       // inputs an entry stays boosted for (R17: counted, not timed)
            constexpr uint32_t _REWEIGH_EVERY = 256; // inputs between the scheduler's weights being worked out again

            struct _state_t
            {
                const allocator_t *allocator;
                const options_t *options;
                target_t target;
                void *user_data;
                test::random_t random;
                core::array_t<uint8_t> bytes;
                core::array_t<_entry_t> entries;
                core::array_t<uint64_t> cumulative; // the scheduler's weights, summed in entry order
                uint32_t weighed_at;
                _seen_t seen;
                core::array_t<uint8_t> input;
                uint32_t inputs;
                uint32_t last_new;
                uint64_t merge_at;         // the corpus's bytes at which it is merged next (AQ174)
                uint32_t merge_entries_at; // and its entries (AQ322)
                uint32_t merges;
                uint64_t slowest;           // the slowest input's wall nanoseconds, reported for R19's bound and read by nothing else
                uint64_t slowest_processor; // its processor nanoseconds on `clock`, the time the bound is held to
                core::array_t<uint8_t> slowest_input; // the input of slowest_processor, written beside the corpus (AQ177)
                bool slowest_kept;                    // false once a copy of it was refused
                bool slowest_pending;                 // the input just run is the slowest so far, copied once its
                                                      // coverage is read (`_keep_slowest`, AQ235)
                test::thread_clock_t clock; // the thread inputs run on, run()'s caller
                _mapped_t mapped;
                _watch_t *watch;
            };

            // The corpus's digest: FNV-1a over each entry's size, low byte first, and its bytes, in the corpus's order.
            // Two runs of one seed on one binary print the same (R17); a run that depends on anything else, as AQ50's
            // did on the load address, shows it here though its counts agree.
            uint64_t _digest_entry(uint64_t digest, const uint8_t *data, uint32_t size)
            {
                for (uint32_t shift = 0; shift < 32; shift += 8)
                {
                    digest = (digest ^ ((size >> shift) & 0xffu)) * 1099511628211ull;
                }
                for (uint32_t at = 0; at < size; at++)
                {
                    digest = (digest ^ data[at]) * 1099511628211ull;
                }
                return digest;
            }

            uint64_t _digest(const _state_t *state)
            {
                uint64_t digest = 14695981039346656037ull;
                for (uint32_t index = 0; index < state->entries.count; index++)
                {
                    const _entry_t &entry = state->entries.data[index];
                    digest = _digest_entry(digest, state->bytes.data + entry.first, entry.size);
                }
                return digest;
            }

            bool _add_entry(_state_t *state, const uint8_t *data, size_t size, uint32_t score)
            {
                _entry_t entry = {.first = state->bytes.count, .size = static_cast<uint32_t>(size), .score = score, .added_at = state->inputs};
                for (size_t at = 0; at < size; at++)
                {
                    if (!core::push(&state->bytes, data[at]))
                    {
                        return false;
                    }
                }
                state->weighed_at = UINT32_MAX;
                return core::push(&state->entries, entry);
            }

            // The input just run kept as the slowest so far, once its coverage is read (AQ235): the copy runs the
            // library's own allocator, which is instrumented, and whether it runs is the clock's, so made before the
            // read it counted as the input's coverage and two processes of one seed kept different corpora.
            void _keep_slowest(_state_t *state, const uint8_t *data, size_t size)
            {
                if (!state->slowest_pending)
                {
                    return;
                }
                state->slowest_pending = false;
                core::clear(&state->slowest_input);
                state->slowest_kept = core::reserve(&state->slowest_input, static_cast<uint32_t>(size));
                for (size_t at = 0; at < size && state->slowest_kept; at++)
                {
                    state->slowest_kept = core::push(&state->slowest_input, data[at]);
                }
            }

            // The processor clock the slowest input is told by: the options' planted one, or the input thread's.
            uint64_t _processor_now(const _state_t *state)
            {
                return state->options->processor_nanoseconds != nullptr ? state->options->processor_nanoseconds(state->options->clock_data) : test::thread_nanoseconds(state->clock);
            }

            // One input run: the counters cleared, the input written to the mapped file, the watchdog told, the
            // target's verdict.
            bool _run_one(_state_t *state, const uint8_t *data, size_t size)
            {
                clear_counters();
                _write_mapped(&state->mapped, data, size);
                uint64_t processor_started = _processor_now(state);
                if (state->watch)
                {
                    core::store_relaxed(&state->watch->index, state->inputs);
                    core::store_relaxed(&state->watch->runs, core::load_relaxed(&state->watch->runs) + 1);
                    core::store_relaxed(&state->watch->running, 1u);
                }
                uint64_t started = test::wall_nanoseconds();
                trace_compares(true);
                bool ran = state->target(state->user_data, data, size);
                trace_compares(false);
                uint64_t taken = test::wall_nanoseconds() - started;
                state->slowest = taken > state->slowest ? taken : state->slowest;
                uint64_t processor_ended = _processor_now(state);
                uint64_t processor_taken = processor_started > 0 && processor_ended > processor_started ? processor_ended - processor_started : 0;
                state->slowest_pending = processor_taken > state->slowest_processor;
                state->slowest_processor = state->slowest_pending ? processor_taken : state->slowest_processor;
                if (state->watch)
                {
                    core::store_relaxed(&state->watch->running, 0u);
                }
                return ran;
            }

            // The base of the next input, by weight: (1 + its score) times 4 while recent, over (64 + its size).
            uint32_t _pick(_state_t *state)
            {
                if (state->weighed_at == UINT32_MAX || state->inputs - state->weighed_at >= _REWEIGH_EVERY)
                {
                    core::clear(&state->cumulative);
                    uint64_t total = 0;
                    for (uint32_t index = 0; index < state->entries.count; index++)
                    {
                        const _entry_t &entry = state->entries.data[index];
                        uint64_t weight = (1 + static_cast<uint64_t>(entry.score)) * (state->inputs - entry.added_at < _RECENT ? 4 : 1) * 4096 / (64 + entry.size);
                        total += weight > 0 ? weight : 1;
                        if (!core::push(&state->cumulative, total))
                        {
                            return test::below(&state->random, state->entries.count);
                        }
                    }
                    state->weighed_at = state->inputs;
                }
                uint64_t total = state->cumulative.data[state->cumulative.count - 1];
                uint64_t point = test::next(&state->random) % total;
                uint32_t low = 0;
                uint32_t high = state->cumulative.count - 1;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (state->cumulative.data[middle] > point)
                    {
                        high = middle;
                    }
                    else
                    {
                        low = middle + 1;
                    }
                }
                return low;
            }

            // ---- the mutations (R18) --------------------------------------------------------------------------------

            const uint8_t _INTERESTING[] = {0x00, 0x01, 0x10, 0x20, 0x40, 0x7F, 0x80, 0xFF};

            enum class _mutation_t : uint32_t
            {
                bit,
                interesting,
                byte,
                insert,
                erase,
                copy,
                splice,
                word,
                compare,
                structured,
                count,
            };

            // The fixed weights, in _mutation_t's order (R18: fixed first); a mutation with nothing to work on falls
            // back to a bit.
            const uint32_t _WEIGHTS[] = {10, 8, 8, 6, 6, 5, 4, 10, 10, 8};
            static_assert(PYCO_SCRIPT_COUNT_OF(_WEIGHTS) == static_cast<uint32_t>(_mutation_t::count), "a weight for each mutation");

            _mutation_t _draw(test::random_t *random)
            {
                uint32_t total = 0;
                for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_WEIGHTS); index++)
                {
                    total += _WEIGHTS[index];
                }
                uint32_t point = test::below(random, total);
                for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_WEIGHTS); index++)
                {
                    if (point < _WEIGHTS[index])
                    {
                        return static_cast<_mutation_t>(index);
                    }
                    point -= _WEIGHTS[index];
                }
                return _mutation_t::bit;
            }

            // `count` bytes of `from` written over `data` at `at`, the input grown when they pass its end.
            void _write_bytes(core::array_t<uint8_t> *data, uint32_t at, const uint8_t *from, uint32_t count, uint32_t capacity)
            {
                for (uint32_t index = 0; index < count && at + index < capacity; index++)
                {
                    if (at + index < data->count)
                    {
                        data->data[at + index] = from[index];
                    }
                    else
                    {
                        PYCO_SCRIPT_UNUSED(core::push(data, from[index]));
                    }
                }
            }

            // A compare's operand written over the other's bytes where the input holds them, little-endian, or at a
            // place drawn when it holds none, so a value a compare wants is met (R18).
            bool _write_compare(_state_t *state, core::array_t<uint8_t> *data, uint32_t capacity)
            {
                const uint32_t widths[COMPARE_WIDTHS] = {1, 2, 4, 8};
                uint32_t width_index = test::below(&state->random, COMPARE_WIDTHS);
                uint32_t filled = 0;
                const compare_t *ring = compares(width_index, &filled);
                for (uint32_t tries = 0; tries < COMPARE_WIDTHS && filled == 0; tries++)
                {
                    width_index = (width_index + 1) % COMPARE_WIDTHS;
                    ring = compares(width_index, &filled);
                }
                if (filled == 0)
                {
                    return false;
                }
                // The constant written where the input holds the value it was compared with, else at a random place.
                const compare_t &pair = ring[test::below(&state->random, filled)];
                uint64_t find = pair.variable;
                uint64_t write = pair.constant;
                uint32_t width = widths[width_index];
                uint8_t found[8];
                uint8_t written[8];
                memcpy(found, &find, 8);
                memcpy(written, &write, 8);
                for (uint32_t at = 0; at + width <= data->count; at++)
                {
                    if (memcmp(data->data + at, found, width) == 0)
                    {
                        memcpy(data->data + at, written, width);
                        return true;
                    }
                }
                uint32_t at = data->count >= width ? test::below(&state->random, data->count - width + 1) : 0;
                _write_bytes(data, at, written, width, capacity);
                return true;
            }

            // One mutation of `data` in place, its size kept to `capacity`.
            void _mutate_once(_state_t *state, core::array_t<uint8_t> *data, uint32_t capacity)
            {
                const options_t &options = *state->options;
                test::random_t *random = &state->random;
                _mutation_t mutation = _draw(random);
                if (mutation == _mutation_t::word && options.dictionary_count > 0)
                {
                    core::string_view_t word = options.dictionary[test::below(random, options.dictionary_count)];
                    uint32_t at = test::below(random, data->count + 1);
                    if (test::below(random, 2) == 0)
                    {
                        // Inserted.
                        for (uint32_t index = 0; index < word.length && data->count < capacity; index++)
                        {
                            PYCO_SCRIPT_UNUSED(core::insert(data, at + index, static_cast<uint8_t>(word.data[index])));
                        }
                    }
                    else
                    {
                        _write_bytes(data, at, reinterpret_cast<const uint8_t *>(word.data), word.length, capacity);
                    }
                    return;
                }
                if (mutation == _mutation_t::compare && options.compares && _write_compare(state, data, capacity))
                {
                    return;
                }
                if (mutation == _mutation_t::structured && options.structured)
                {
                    // The mutator works in place in the input's whole capacity, its size given and its new one taken.
                    uint32_t size = data->count;
                    if (core::resize(data, capacity))
                    {
                        size_t made = options.structured(state->user_data, random, data->data, size, capacity);
                        data->count = made > 0 && made <= capacity ? static_cast<uint32_t>(made) : size;
                        if (made > 0)
                        {
                            return;
                        }
                    }
                }
                if (mutation == _mutation_t::splice && state->entries.count > 1 && data->count > 0)
                {
                    const _entry_t &other = state->entries.data[test::below(random, state->entries.count)];
                    uint32_t at = test::below(random, data->count);
                    uint32_t from = other.size > 0 ? test::below(random, other.size) : 0;
                    data->count = at;
                    for (uint32_t index = from; index < other.size && data->count < capacity; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::push(data, state->bytes.data[other.first + index]));
                    }
                    return;
                }
                if (mutation == _mutation_t::insert && data->count < capacity)
                {
                    uint32_t at = test::below(random, data->count + 1);
                    uint32_t run = 1 + test::below(random, 8);
                    for (uint32_t index = 0; index < run && data->count < capacity; index++)
                    {
                        PYCO_SCRIPT_UNUSED(core::insert(data, at, static_cast<uint8_t>(test::next(random))));
                    }
                    return;
                }
                if (mutation == _mutation_t::erase && data->count > 1)
                {
                    uint32_t at = test::below(random, data->count);
                    uint32_t run = 1 + test::below(random, data->count - at < 16 ? data->count - at : 16);
                    memmove(data->data + at, data->data + at + run, data->count - at - run);
                    data->count -= run;
                    return;
                }
                if (mutation == _mutation_t::copy && data->count > 1)
                {
                    uint32_t from = test::below(random, data->count);
                    uint32_t to = test::below(random, data->count);
                    uint32_t run = 1 + test::below(random, 8);
                    for (uint32_t index = 0; index < run && from + index < data->count && to + index < data->count; index++)
                    {
                        data->data[to + index] = data->data[from + index];
                    }
                    return;
                }
                if (data->count == 0)
                {
                    PYCO_SCRIPT_UNUSED(core::push(data, static_cast<uint8_t>(test::next(random))));
                    return;
                }
                uint32_t at = test::below(random, data->count);
                if (mutation == _mutation_t::interesting)
                {
                    data->data[at] = _INTERESTING[test::below(random, PYCO_SCRIPT_COUNT_OF(_INTERESTING))];
                }
                else if (mutation == _mutation_t::byte)
                {
                    data->data[at] = static_cast<uint8_t>(test::next(random));
                }
                else
                {
                    data->data[at] = static_cast<uint8_t>(data->data[at] ^ (1u << test::below(random, 8)));
                }
            }

            bool _sort_by_size(core::array_t<uint32_t> *order, core::view_t<const seed_t> entries)
            {
                for (uint32_t index = 0; index < entries.count; index++)
                {
                    if (!core::push(order, index))
                    {
                        return false;
                    }
                }
                for (uint32_t i = 1; i < order->count; i++)
                {
                    for (uint32_t j = i; j > 0 && entries.data[order->data[j - 1]].size > entries.data[order->data[j]].size; j--)
                    {
                        uint32_t swapped = order->data[j];
                        order->data[j] = order->data[j - 1];
                        order->data[j - 1] = swapped;
                    }
                }
                return true;
            }

            // The corpus merged in place: replayed smallest first, an entry kept when it still adds a bucket.
            bool _merge_corpus(_state_t *state)
            {
                core::array_t<seed_t> views = {.allocator = state->allocator};
                core::array_t<uint32_t> kept = {.allocator = state->allocator};
                bool made = true;
                for (uint32_t index = 0; index < state->entries.count && made; index++)
                {
                    made = core::push(&views, {.data = state->bytes.data + state->entries.data[index].first, .size = state->entries.data[index].size});
                }
                made = made && merge(state->allocator, state->target, state->user_data, {views.data, views.count}, &kept, nullptr);
                core::array_t<uint8_t> bytes = {.allocator = state->allocator};
                core::array_t<_entry_t> entries = {.allocator = state->allocator};
                for (uint32_t index = 0; index < kept.count && made; index++)
                {
                    const _entry_t &entry = state->entries.data[kept.data[index]];
                    _entry_t moved = {.first = bytes.count, .size = entry.size, .score = entry.score, .added_at = entry.added_at};
                    for (uint32_t at = 0; at < entry.size && made; at++)
                    {
                        made = core::push(&bytes, state->bytes.data[entry.first + at]);
                    }
                    made = made && core::push(&entries, moved);
                }
                core::destroy(&views);
                core::destroy(&kept);
                if (!made)
                {
                    core::destroy(&bytes);
                    core::destroy(&entries);
                    return false;
                }
                core::destroy(&state->bytes);
                core::destroy(&state->entries);
                state->bytes = bytes;
                state->entries = entries;
                state->weighed_at = UINT32_MAX;
                // The seen buckets follow the corpus kept, so the run goes on against what it holds: each kept entry
                // replayed into a fresh map.
                core::destroy(&state->seen.bits);
                if (!_make_seen(state->allocator, &state->seen))
                {
                    return false;
                }
                for (uint32_t index = 0; index < state->entries.count; index++)
                {
                    const _entry_t &entry = state->entries.data[index];
                    PYCO_SCRIPT_UNUSED(_run_one(state, state->bytes.data + entry.first, entry.size));
                    PYCO_SCRIPT_UNUSED(_new_bits(&state->seen));
                    _keep_slowest(state, state->bytes.data + entry.first, entry.size);
                }
                return true;
            }
        } // namespace

        void set_corpus_bytes_cap(uint64_t bytes)
        {
            _corpus_bytes_cap = bytes == 0 ? _CORPUS_BYTES_CAP : bytes;
        }

        void set_corpus_entries_cap(uint32_t entries)
        {
            _corpus_entries_cap = entries == 0 ? _CORPUS_CAP : entries;
        }

        void race_the_watch(bool on)
        {
            core::store_relaxed(&_races, 0u);
            core::store_relaxed(&_racing, on ? 1u : 0u);
        }

        uint32_t races_arranged()
        {
            return core::load_relaxed(&_races);
        }

        bool merge(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> entries, core::array_t<uint32_t> *kept, uint32_t *reached)
        {
            _seen_t seen = {};
            core::array_t<uint32_t> order = {.allocator = allocator};
            bool made = _make_seen(allocator, &seen) && _sort_by_size(&order, entries);
            for (uint32_t index = 0; index < order.count && made; index++)
            {
                const seed_t &entry = entries.data[order.data[index]];
                clear_counters();
                PYCO_SCRIPT_UNUSED(target(user_data, entry.data, entry.size));
                if (_new_bits(&seen) > 0)
                {
                    made = core::push(kept, order.data[index]);
                }
            }
            if (reached)
            {
                *reached = seen.reached;
            }
            core::destroy(&order);
            core::destroy(&seen.bits);
            return made;
        }

        bool run(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> seeds, const options_t &options, result_t *result)
        {
            *result = {.inputs = 0, .corpus = 0, .reached = 0, .found_at = 0, .failed = false, .failing = {.allocator = allocator}, .slowest_nanoseconds = 0, .slowest_processor_nanoseconds = 0, .merges = 0};
            _state_t state = {.allocator = allocator,
                              .options = &options,
                              .target = target,
                              .user_data = user_data,
                              .random = {.state = options.seed},
                              .bytes = {.allocator = allocator},
                              .entries = {.allocator = allocator},
                              .cumulative = {.allocator = allocator},
                              .weighed_at = UINT32_MAX,
                              .seen = {},
                              .input = {.allocator = allocator},
                              .inputs = 0,
                              .last_new = 0,
                              .merge_at = _corpus_bytes_cap,
                              .merge_entries_at = _corpus_entries_cap,
                              .merges = 0,
                              .slowest = 0,
                              .slowest_processor = 0,
                              .slowest_input = {.allocator = allocator},
                              .slowest_kept = true,
                              .slowest_pending = false,
                              .clock = test::this_thread_clock(),
                              .mapped = {},
                              .watch = nullptr};
            const char *name = options.name ? options.name : "a target";
            uint32_t capacity = options.maximum_size > 0 ? options.maximum_size : 4096;
            bool made = _make_seen(allocator, &state.seen) && core::reserve(&state.input, capacity);
            if (made && options.mapped_path)
            {
                made = _map(options.mapped_path, capacity, &state.mapped);
                if (!made)
                {
                    printf("pyco-script-fuzzer: %s: the mapped file %s can't be made\n", name, options.mapped_path);
                }
            }
            _watch_t watch = {.input = {}, .runs = 0, .index = 0, .running = 0, .stop = 0, .bound_milliseconds = options.input_milliseconds, .name = name, .thread = {}};
            if (made && options.input_milliseconds > 0)
            {
                watch.input = state.clock;
                made = test::start_thread(&watch.thread, _watch, &watch);
                state.watch = made ? &watch : nullptr;
            }
            clear_compares();
            uint64_t started = test::wall_nanoseconds();
            // The seeds first: each run, and kept when it adds coverage, or always without feedback or
            // instrumentation, so the corpus is never empty.
            for (uint32_t index = 0; index < seeds.count && made && !result->failed; index++)
            {
                const seed_t &seed = seeds.data[index];
                size_t size = seed.size < capacity ? seed.size : capacity;
                bool ran = _run_one(&state, seed.data, size);
                uint32_t added = _new_bits(&state.seen);
                _keep_slowest(&state, seed.data, size);
                if (!ran)
                {
                    result->failed = true;
                    result->found_at = state.inputs;
                    for (size_t at = 0; at < size && made; at++)
                    {
                        made = core::push(&result->failing, seed.data[at]);
                    }
                }
                else if (added > 0 || !options.feedback || !instrumented())
                {
                    made = _add_entry(&state, seed.data, size, added);
                }
                state.inputs++;
            }
            if (made && state.entries.count == 0)
            {
                const uint8_t zeros[8] = {};
                made = _add_entry(&state, zeros, sizeof(zeros), 0);
            }
            // Then the mutants: a base drawn by weight, one to four mutations stacked, run, and kept when it adds a
            // bucket (R14), until `inputs` have run or one fails.
            while (made && !result->failed && state.inputs < options.inputs)
            {
                const _entry_t &base = state.entries.data[_pick(&state)];
                core::clear(&state.input);
                for (uint32_t at = 0; at < base.size; at++)
                {
                    PYCO_SCRIPT_UNUSED(core::push(&state.input, state.bytes.data[base.first + at]));
                }
                uint32_t stacked = 1 + test::below(&state.random, 4);
                for (uint32_t step = 0; step < stacked; step++)
                {
                    _mutate_once(&state, &state.input, capacity);
                }
                bool ran = _run_one(&state, state.input.data, state.input.count);
                uint32_t added = _new_bits(&state.seen);
                _keep_slowest(&state, state.input.data, state.input.count);
                if (!ran)
                {
                    result->failed = true;
                    result->found_at = state.inputs;
                    for (uint32_t at = 0; at < state.input.count && made; at++)
                    {
                        made = core::push(&result->failing, state.input.data[at]);
                    }
                }
                else if (options.feedback && added > 0)
                {
                    made = _add_entry(&state, state.input.data, state.input.count, added);
                    if (made && (state.entries.count >= state.merge_entries_at || state.bytes.count >= state.merge_at))
                    {
                        made = _merge_corpus(&state);
                        state.merges++;
                        uint64_t grown = state.bytes.count + state.bytes.count / 2;
                        state.merge_at = grown > _corpus_bytes_cap ? grown : _corpus_bytes_cap;
                        uint32_t kept = state.entries.count + state.entries.count / 2;
                        state.merge_entries_at = kept > _corpus_entries_cap ? kept : _corpus_entries_cap;
                    }
                }
                state.last_new = added > 0 ? state.inputs : state.last_new;
                state.inputs++;
                if (options.progress_every > 0 && state.inputs % options.progress_every == 0)
                {
                    double seconds = static_cast<double>(test::wall_nanoseconds() - started) / 1e9;
                    printf("pyco-script-fuzzer: %s: %u inputs, %.0f a second, corpus %u of %u bytes, counters reached %u of %u, the last new coverage at input %u\n", name, state.inputs, seconds > 0 ? state.inputs / seconds : 0.0, state.entries.count, state.bytes.count,
                           state.seen.reached, counter_count(), state.last_new);
                    // Out now, not when the process ends: a long run's output is a pipe, which stdio buffers whole,
                    // and its progress log must show each line as it comes (CLAUDE.md, "Nothing waits on stuck work").
                    fflush(stdout);
                }
            }
            if (state.watch)
            {
                core::store_relaxed(&watch.stop, 1u);
                test::join_thread(&watch.thread);
            }
            uint32_t before = state.entries.count;
            if (made && options.feedback && instrumented() && !result->failed)
            {
                made = _merge_corpus(&state);
            }
            result->inputs = state.inputs;
            result->corpus = state.entries.count;
            result->reached = state.seen.reached;
            result->slowest_nanoseconds = state.slowest;
            result->slowest_processor_nanoseconds = state.slowest_processor;
            result->merges = state.merges;
            result->digest = _digest(&state);
            // The corpus kept, for the merge across processes (R21).
            if (made && options.corpus_path)
            {
                core::array_t<seed_t> views = {.allocator = allocator};
                for (uint32_t index = 0; index < state.entries.count && made; index++)
                {
                    made = core::push(&views, {.data = state.bytes.data + state.entries.data[index].first, .size = state.entries.data[index].size});
                }
                made = made && write_corpus(options.corpus_path, {views.data, views.count});
                core::destroy(&views);
            }
            // The slowest input beside it, a corpus of one entry that --fuzz-replay reads (AQ177): its bytes kept, as
            // the corpus keeps only what adds coverage. Not kept, the line says so and the run's verdict stands.
            if (made && options.corpus_path && state.slowest_input.count > 0)
            {
                char path[1024];
                int length = snprintf(path, sizeof(path), "%s.slowest", options.corpus_path);
                seed_t slowest = {.data = state.slowest_input.data, .size = state.slowest_input.count};
                bool kept = state.slowest_kept && length > 0 && static_cast<size_t>(length) < sizeof(path) && write_corpus(path, {&slowest, 1});
                printf("pyco-script-fuzzer: %s: the slowest input, %u bytes, %s %s\n", name, state.slowest_input.count, kept ? "written to" : "not kept: it was not written to", length > 0 && static_cast<size_t>(length) < sizeof(path) ? path : "a path too long");
            }
            printf("pyco-script-fuzzer: %s: ended after %u inputs on seed %llu: corpus %u (merged from %u), digest %016llx, counters reached %u of %u, the slowest input %.1f ms (%.1f ms of processor time)%s%s\n", name, state.inputs, static_cast<unsigned long long>(options.seed), state.entries.count, before, static_cast<unsigned long long>(result->digest), state.seen.reached, counter_count(), static_cast<double>(state.slowest) / 1e6, static_cast<double>(state.slowest_processor) / 1e6,
                   instrumented() ? "" : " (not instrumented: a plain mutator)", result->failed ? ", a failure found" : "");
            _unmap(&state.mapped);
            test::release_thread_clock(state.clock);
            core::destroy(&state.bytes);
            core::destroy(&state.entries);
            core::destroy(&state.cumulative);
            core::destroy(&state.seen.bits);
            core::destroy(&state.input);
            core::destroy(&state.slowest_input);
            return made;
        }

        bool read_mapped(const char *path, core::array_t<uint8_t> *input)
        {
            FILE *file = fopen(path, "rb");
            if (!file)
            {
                return false;
            }
            uint32_t length = 0;
            bool read = fread(&length, 1, 4, file) == 4;
            for (uint32_t at = 0; at < length && read; at++)
            {
                int byte = fgetc(file);
                read = byte != EOF && core::push(input, static_cast<uint8_t>(byte));
            }
            fclose(file);
            return read;
        }

        uint64_t corpus_digest(core::view_t<const seed_t> entries)
        {
            uint64_t digest = 14695981039346656037ull;
            for (uint32_t index = 0; index < entries.count; index++)
            {
                digest = _digest_entry(digest, entries.data[index].data, static_cast<uint32_t>(entries.data[index].size));
            }
            return digest;
        }

        bool write_corpus(const char *path, core::view_t<const seed_t> entries)
        {
            FILE *file = fopen(path, "wb");
            if (!file)
            {
                return false;
            }
            bool written = true;
            for (uint32_t index = 0; index < entries.count && written; index++)
            {
                uint32_t length = static_cast<uint32_t>(entries.data[index].size);
                written = fwrite(&length, 1, 4, file) == 4 && (length == 0 || fwrite(entries.data[index].data, 1, length, file) == length);
            }
            return fclose(file) == 0 && written;
        }

        bool read_corpus(const char *path, core::array_t<uint8_t> *bytes, core::array_t<uint32_t> *sizes)
        {
            FILE *file = fopen(path, "rb");
            if (!file)
            {
                return false;
            }
            bool read = true;
            while (read)
            {
                uint32_t length = 0;
                size_t got = fread(&length, 1, 4, file);
                if (got == 0 && feof(file))
                {
                    break;
                }
                // A length or an entry cut short is a file not read whole.
                read = got == 4;
                for (uint32_t at = 0; at < length && read; at++)
                {
                    int byte = fgetc(file);
                    read = byte != EOF && core::push(bytes, static_cast<uint8_t>(byte));
                }
                read = read && core::push(sizes, length);
            }
            read = read && !ferror(file);
            fclose(file);
            return read;
        }

        bool replay(const allocator_t *allocator, target_t target, void *user_data, const char *path, bool *read)
        {
            core::array_t<uint8_t> bytes = {.allocator = allocator};
            core::array_t<uint32_t> sizes = {.allocator = allocator};
            *read = read_corpus(path, &bytes, &sizes);
            bool ran = *read;
            uint32_t first = 0;
            for (uint32_t index = 0; index < sizes.count && ran; index++)
            {
                clear_counters();
                ran = target(user_data, bytes.data + first, sizes.data[index]);
                first += sizes.data[index];
            }
            core::destroy(&sizes);
            core::destroy(&bytes);
            return ran;
        }

        bool reduce(const allocator_t *allocator, const uint8_t *data, size_t size, still_fails_t still_fails, void *user_data, core::array_t<uint8_t> *reduced)
        {
            core::clear(reduced);
            bool made = true;
            for (size_t at = 0; at < size && made; at++)
            {
                made = core::push(reduced, data[at]);
            }
            core::array_t<uint8_t> candidate = {.allocator = allocator};
            // Runs of the input taken out, from half its length down to a byte; a candidate that still fails is kept,
            // and the same run tried again where it stands; one that does not steps on by the run, so a pass of each
            // length tries each run once, about twice the input's length in candidates in all, where stepping on by a
            // byte tried about its length times log2 of it (10-3-2: 448 bytes, some 4,000 candidates, at 3.6 s each
            // under the debugger). The pass of one byte still tries every byte once, as it did; like it, it is not
            // repeated, so a byte it passed can become removable after a later one goes.
            for (uint32_t run = reduced->count / 2 > 0 ? reduced->count / 2 : 1; run > 0 && made; run /= 2)
            {
                for (uint32_t at = 0; at + run <= reduced->count && made;)
                {
                    core::clear(&candidate);
                    for (uint32_t index = 0; index < reduced->count && made; index++)
                    {
                        made = index >= at && index < at + run ? true : core::push(&candidate, reduced->data[index]);
                    }
                    if (made && still_fails(user_data, candidate.data, candidate.count))
                    {
                        core::clear(reduced);
                        for (uint32_t index = 0; index < candidate.count && made; index++)
                        {
                            made = core::push(reduced, candidate.data[index]);
                        }
                    }
                    else
                    {
                        at += run;
                    }
                }
            }
            core::destroy(&candidate);
            return made;
        }
    } // namespace fuzzer
} // namespace pyco_script
