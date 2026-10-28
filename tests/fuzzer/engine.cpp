// tests/fuzzer/engine.cpp - the fuzzer's loop (fuzzer.h, plans/003 10 R17-R19): the corpus and its scheduling, the
// mutations, the feedback of the 8-bit counters, the mapped file each input is written to before it runs, the hang
// bound's watchdog, the merge, one input replayed from a file, and a failing input reduced.

#include "fuzzer.h"

#include <pyco/src/core/atomic.h>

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

namespace pyco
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
            // generator's bound does, the mapped file holding the input.
            struct _watch_t
            {
                uint64_t started; // the wall clock's at the input's start, relaxed
                uint32_t running;
                uint32_t stop;
                uint32_t bound_milliseconds;
                const char *name;
                test::thread_t thread;
            };

            void _watch(void *argument)
            {
                _watch_t *watch = static_cast<_watch_t *>(argument);
                while (core::load_relaxed(&watch->stop) == 0)
                {
                    test::sleep_microseconds(10000);
                    if (core::load_relaxed(&watch->running) == 0)
                    {
                        continue;
                    }
                    uint64_t elapsed = test::wall_nanoseconds() - core::load_relaxed(&watch->started);
                    if (elapsed > static_cast<uint64_t>(watch->bound_milliseconds) * 1000000)
                    {
                        fprintf(stderr, "pyco-fuzzer: %s: an input passed its %u ms bound, so the process ends; the mapped file holds it\n", watch->name, watch->bound_milliseconds);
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

            constexpr uint32_t _CORPUS_CAP = 4096;   // entries; at the cap the corpus is merged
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
                uint64_t slowest; // the slowest input's wall nanoseconds, reported for R19's bound and read by nothing else
                _mapped_t mapped;
                _watch_t *watch;
            };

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

            // One input run: the counters cleared, the input written to the mapped file, the watchdog told, the
            // target's verdict.
            bool _run_one(_state_t *state, const uint8_t *data, size_t size)
            {
                clear_counters();
                _write_mapped(&state->mapped, data, size);
                if (state->watch)
                {
                    core::store_relaxed(&state->watch->started, test::wall_nanoseconds());
                    core::store_relaxed(&state->watch->running, 1u);
                }
                uint64_t started = test::wall_nanoseconds();
                trace_compares(true);
                bool ran = state->target(state->user_data, data, size);
                trace_compares(false);
                uint64_t taken = test::wall_nanoseconds() - started;
                state->slowest = taken > state->slowest ? taken : state->slowest;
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
            static_assert(PYCO_COUNT_OF(_WEIGHTS) == static_cast<uint32_t>(_mutation_t::count), "a weight for each mutation");

            _mutation_t _draw(test::random_t *random)
            {
                uint32_t total = 0;
                for (uint32_t index = 0; index < PYCO_COUNT_OF(_WEIGHTS); index++)
                {
                    total += _WEIGHTS[index];
                }
                uint32_t point = test::below(random, total);
                for (uint32_t index = 0; index < PYCO_COUNT_OF(_WEIGHTS); index++)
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
                        PYCO_UNUSED(core::push(data, from[index]));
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
                            PYCO_UNUSED(core::insert(data, at + index, static_cast<uint8_t>(word.data[index])));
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
                        PYCO_UNUSED(core::push(data, state->bytes.data[other.first + index]));
                    }
                    return;
                }
                if (mutation == _mutation_t::insert && data->count < capacity)
                {
                    uint32_t at = test::below(random, data->count + 1);
                    uint32_t run = 1 + test::below(random, 8);
                    for (uint32_t index = 0; index < run && data->count < capacity; index++)
                    {
                        PYCO_UNUSED(core::insert(data, at, static_cast<uint8_t>(test::next(random))));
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
                    PYCO_UNUSED(core::push(data, static_cast<uint8_t>(test::next(random))));
                    return;
                }
                uint32_t at = test::below(random, data->count);
                if (mutation == _mutation_t::interesting)
                {
                    data->data[at] = _INTERESTING[test::below(random, PYCO_COUNT_OF(_INTERESTING))];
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
                made = made && merge(state->allocator, state->target, state->user_data, {views.data, views.count}, &kept);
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
                    PYCO_UNUSED(_run_one(state, state->bytes.data + entry.first, entry.size));
                    PYCO_UNUSED(_new_bits(&state->seen));
                }
                return true;
            }
        } // namespace

        bool merge(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> entries, core::array_t<uint32_t> *kept)
        {
            _seen_t seen = {};
            core::array_t<uint32_t> order = {.allocator = allocator};
            bool made = _make_seen(allocator, &seen) && _sort_by_size(&order, entries);
            for (uint32_t index = 0; index < order.count && made; index++)
            {
                const seed_t &entry = entries.data[order.data[index]];
                clear_counters();
                PYCO_UNUSED(target(user_data, entry.data, entry.size));
                if (_new_bits(&seen) > 0)
                {
                    made = core::push(kept, order.data[index]);
                }
            }
            core::destroy(&order);
            core::destroy(&seen.bits);
            return made;
        }

        bool run(const allocator_t *allocator, target_t target, void *user_data, core::view_t<const seed_t> seeds, const options_t &options, result_t *result)
        {
            *result = {.inputs = 0, .corpus = 0, .reached = 0, .found_at = 0, .failed = false, .failing = {.allocator = allocator}, .slowest_nanoseconds = 0};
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
                              .slowest = 0,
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
                    printf("pyco-fuzzer: %s: the mapped file %s can't be made\n", name, options.mapped_path);
                }
            }
            _watch_t watch = {.started = 0, .running = 0, .stop = 0, .bound_milliseconds = options.input_milliseconds, .name = name, .thread = {}};
            if (made && options.input_milliseconds > 0)
            {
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
                    PYCO_UNUSED(core::push(&state.input, state.bytes.data[base.first + at]));
                }
                uint32_t stacked = 1 + test::below(&state.random, 4);
                for (uint32_t step = 0; step < stacked; step++)
                {
                    _mutate_once(&state, &state.input, capacity);
                }
                bool ran = _run_one(&state, state.input.data, state.input.count);
                uint32_t added = _new_bits(&state.seen);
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
                    if (made && state.entries.count >= _CORPUS_CAP)
                    {
                        made = _merge_corpus(&state);
                    }
                }
                state.last_new = added > 0 ? state.inputs : state.last_new;
                state.inputs++;
                if (options.progress_every > 0 && state.inputs % options.progress_every == 0)
                {
                    double seconds = static_cast<double>(test::wall_nanoseconds() - started) / 1e9;
                    printf("pyco-fuzzer: %s: %u inputs, %.0f a second, corpus %u, counters reached %u of %u, the last new coverage at input %u\n", name, state.inputs, seconds > 0 ? state.inputs / seconds : 0.0, state.entries.count, state.seen.reached,
                           counter_count(), state.last_new);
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
            printf("pyco-fuzzer: %s: ended after %u inputs on seed %llu: corpus %u (merged from %u), counters reached %u of %u, the slowest input %.1f ms%s%s\n", name, state.inputs, static_cast<unsigned long long>(options.seed), state.entries.count, before, state.seen.reached, counter_count(), static_cast<double>(state.slowest) / 1e6,
                   instrumented() ? "" : " (not instrumented: a plain mutator)", result->failed ? ", a failure found" : "");
            _unmap(&state.mapped);
            core::destroy(&state.bytes);
            core::destroy(&state.entries);
            core::destroy(&state.cumulative);
            core::destroy(&state.seen.bits);
            core::destroy(&state.input);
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

        bool replay(const allocator_t *allocator, target_t target, void *user_data, const char *path, bool *read)
        {
            core::array_t<uint8_t> input = {.allocator = allocator};
            FILE *file = fopen(path, "rb");
            *read = file != nullptr;
            for (int byte = file ? fgetc(file) : EOF; byte != EOF && *read; byte = fgetc(file))
            {
                *read = core::push(&input, static_cast<uint8_t>(byte));
            }
            if (file)
            {
                fclose(file);
            }
            clear_counters();
            bool ran = *read && target(user_data, input.data, input.count);
            core::destroy(&input);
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
            // and the same run tried again where it stands.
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
                        at++;
                    }
                }
            }
            core::destroy(&candidate);
            return made;
        }
    } // namespace fuzzer
} // namespace pyco
