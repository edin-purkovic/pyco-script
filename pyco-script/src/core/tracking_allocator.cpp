// core/tracking_allocator.cpp - the tracking allocator (pyco-script/src/internal.h): every block made through it is
// recorded with its size, alignment and allocation number, guarded by 16 bytes after it, and checked when it is freed
// or reallocated. Misuse is recorded as an error and refused, never trapped on, so the test that misused memory reports
// it and the suite goes on. With the address sanitizer the guard is poisoned but while it is checked: the parent's
// block ends after the guard, so the sanitizer alone would let an access there pass (AQ586). What nothing wrote yet, a
// new block and what a growth adds, is filled, and so is a freed block: a system's memory is often zeros, which most
// defaults are, so a read of either could pass for right (AQ800).
//
// The records are an open-addressing table keyed by address, with linear probing and backward-shift removal, allocated
// from the parent and not tracked itself. It can't be core's hash map: the containers are built on this allocator.

#include "../internal.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace core
    {
        struct tracking_record_t
        {
            void *_pointer; // 0 = an empty slot
            size_t _size;
            size_t _alignment;
            uint64_t _sequence;
        };

        constexpr uint8_t _GUARD_FILL = 0xA5;
        constexpr uint8_t _NEW_FILL = 0xCD; // no address, count or length that a holder could take for right
        constexpr uint8_t _FREED_FILL = 0xDD;
        constexpr uint32_t _FIRST_CAPACITY = 64;

        static uint32_t _home(const tracking_allocator_t *tracking, const void *pointer)
        {
            // Fibonacci hashing of the address, without its low bits, which alignment makes mostly zero.
            uint64_t key = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pointer)) >> 4;
            return static_cast<uint32_t>((key * 0x9E3779B97F4A7C15ull) >> 32) & (tracking->_capacity - 1);
        }

        static tracking_record_t *_find(const tracking_allocator_t *tracking, const void *pointer)
        {
            if (!tracking->_capacity)
            {
                return nullptr;
            }
            for (uint32_t slot = _home(tracking, pointer);; slot = (slot + 1) & (tracking->_capacity - 1))
            {
                tracking_record_t *record = &tracking->_records[slot];
                if (record->_pointer == pointer)
                {
                    return record;
                }
                if (!record->_pointer)
                {
                    return nullptr;
                }
            }
        }

        static void _place(tracking_allocator_t *tracking, const tracking_record_t &record)
        {
            uint32_t slot = _home(tracking, record._pointer);
            while (tracking->_records[slot]._pointer)
            {
                slot = (slot + 1) & (tracking->_capacity - 1);
            }
            tracking->_records[slot] = record;
        }

        // Keeps the table at most half full, so probes stay short. Returns false when the parent can't give a bigger
        // table; the allocation that needed it then fails, as it should.
        static bool _make_room(tracking_allocator_t *tracking)
        {
            if (tracking->_live + 1 <= tracking->_capacity / 2)
            {
                return true;
            }
            uint32_t capacity = tracking->_capacity ? tracking->_capacity * 2 : _FIRST_CAPACITY;
            void *memory = core::allocate(tracking->parent, sizeof(tracking_record_t) * capacity, alignof(tracking_record_t));
            if (!memory)
            {
                return false;
            }
            memset(memory, 0, sizeof(tracking_record_t) * capacity);
            tracking_record_t *old_records = tracking->_records;
            uint32_t old_capacity = tracking->_capacity;
            tracking->_records = static_cast<tracking_record_t *>(memory);
            tracking->_capacity = capacity;
            for (uint32_t slot = 0; slot < old_capacity; slot++)
            {
                if (old_records[slot]._pointer)
                {
                    _place(tracking, old_records[slot]);
                }
            }
            if (old_records)
            {
                core::free(tracking->parent, old_records, sizeof(tracking_record_t) * old_capacity, alignof(tracking_record_t));
            }
            return true;
        }

        // Backward-shift removal: the records after the hole that would be found sooner from their home slot move
        // into it, so a lookup never stops early at an empty slot that a removal left.
        static void _remove(tracking_allocator_t *tracking, tracking_record_t *record)
        {
            uint32_t mask = tracking->_capacity - 1;
            uint32_t hole = static_cast<uint32_t>(record - tracking->_records);
            uint32_t slot = (hole + 1) & mask;
            while (tracking->_records[slot]._pointer)
            {
                uint32_t home = _home(tracking, tracking->_records[slot]._pointer);
                // Moves when its home is not cyclically within (hole, slot].
                if (((slot - home) & mask) >= ((slot - hole) & mask))
                {
                    tracking->_records[hole] = tracking->_records[slot];
                    hole = slot;
                }
                slot = (slot + 1) & mask;
            }
            tracking->_records[hole] = {};
        }

        static void _record_error(tracking_allocator_t *tracking, tracking_error_kind_t kind, const tracking_record_t *record, size_t given)
        {
            if (tracking->_error_count < TRACKING_KEPT_ERRORS)
            {
                tracking_error_t &error = tracking->_errors[tracking->_error_count];
                error = {.kind = kind, .given = given};
                if (record)
                {
                    error.sequence = record->_sequence;
                    error.size = record->_size;
                    error.alignment = record->_alignment;
                }
            }
            tracking->_error_count++;
        }

        // The guard after a block of `size` bytes, written and poisoned.
        static void _set_guard(void *block, size_t size)
        {
            uint8_t *guard = static_cast<uint8_t *>(block) + size;
            memset(guard, _GUARD_FILL, TRACKING_GUARD_SIZE);
            core::poison(guard, TRACKING_GUARD_SIZE);
        }

        static bool _guard_intact(const tracking_record_t &record)
        {
            const uint8_t *guard = static_cast<const uint8_t *>(record._pointer) + record._size;
            bool intact = true;
            core::unpoison(guard, TRACKING_GUARD_SIZE);
            for (size_t index = 0; index < TRACKING_GUARD_SIZE; index++)
            {
                intact = intact && guard[index] == _GUARD_FILL;
            }
            core::poison(guard, TRACKING_GUARD_SIZE);
            return intact;
        }

        // Gives a block back to the parent, its bytes and its guard's filled. All of it is unpoisoned first: a chunk of
        // an arena that was never destroyed still has poisoned bytes inside it.
        static void _give_back(tracking_allocator_t *tracking, const tracking_record_t &record)
        {
            core::unpoison(record._pointer, record._size + TRACKING_GUARD_SIZE);
            memset(record._pointer, _FREED_FILL, record._size + TRACKING_GUARD_SIZE);
            core::free(tracking->parent, record._pointer, record._size + TRACKING_GUARD_SIZE, record._alignment);
        }

        // Every allocate and reallocate has a number; `break_at` and `fail_at` name them.
        static bool _take_number(tracking_allocator_t *tracking, uint64_t *sequence)
        {
            *sequence = ++tracking->_sequence;
            if (tracking->break_at == *sequence)
            {
                fprintf(stderr, "pyco_script tracking allocator: break_at %llu reached\n", static_cast<unsigned long long>(*sequence));
#if defined(_MSC_VER)
                __debugbreak();
#else
                __builtin_trap();
#endif
            }
            return tracking->fail_at != *sequence;
        }

        // Whether `added` more live bytes would pass `limit_bytes`, counted when they would (AQ101: a runaway in a
        // test ends at its case's budget, its allocations refused, before it takes the machine's memory).
        static bool _past_limit(tracking_allocator_t *tracking, size_t added)
        {
            if (tracking->limit_bytes == 0 || (added <= tracking->limit_bytes && tracking->_live_bytes <= tracking->limit_bytes - added))
            {
                return false;
            }
            tracking->_past_limit++;
            return true;
        }

        // A refusal: counted as `limit_bytes`'s when _past_limit counted it during the call, else as one made
        // otherwise, so a caller tells its cap's end from its parent's refusal (005/06-1, AQ161).
        static void *_refusal(tracking_allocator_t *tracking, uint64_t limited)
        {
            tracking->_refused += tracking->_past_limit == limited ? 1 : 0;
            return nullptr;
        }

        static void *_tracking_allocate(void *user_data, size_t size, size_t alignment)
        {
            tracking_allocator_t *tracking = static_cast<tracking_allocator_t *>(user_data);
            uint64_t limited = tracking->_past_limit;
            uint64_t sequence = 0;
            if (!_take_number(tracking, &sequence) || size > SIZE_MAX - TRACKING_GUARD_SIZE || _past_limit(tracking, size) || !_make_room(tracking))
            {
                return _refusal(tracking, limited);
            }
            void *block = core::allocate(tracking->parent, size + TRACKING_GUARD_SIZE, alignment);
            if (!block)
            {
                return _refusal(tracking, limited);
            }
            memset(block, _NEW_FILL, size);
            _set_guard(block, size);
            _place(tracking, {._pointer = block, ._size = size, ._alignment = alignment, ._sequence = sequence});
            tracking->_live++;
            tracking->_live_bytes += size;
            if (tracking->_live_bytes > tracking->_peak_bytes)
            {
                tracking->_peak_bytes = tracking->_live_bytes;
            }
            return block;
        }

        // Finds a live block and checks that a call describes it as it is; records and refuses otherwise.
        static tracking_record_t *_checked(tracking_allocator_t *tracking, void *pointer, size_t size, size_t alignment, tracking_error_kind_t unknown)
        {
            tracking_record_t *record = _find(tracking, pointer);
            if (!record)
            {
                _record_error(tracking, unknown, nullptr, size);
                return nullptr;
            }
            if (record->_size != size)
            {
                _record_error(tracking, tracking_error_kind_t::size_mismatch, record, size);
                return nullptr;
            }
            if (record->_alignment != alignment)
            {
                _record_error(tracking, tracking_error_kind_t::alignment_mismatch, record, alignment);
                return nullptr;
            }
            if (!_guard_intact(*record))
            {
                // Recorded, but not refused: the call itself is right, and the block is released as asked.
                _record_error(tracking, tracking_error_kind_t::guard_damaged, record, 0);
            }
            return record;
        }

        static void *_tracking_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            tracking_allocator_t *tracking = static_cast<tracking_allocator_t *>(user_data);
            uint64_t limited = tracking->_past_limit;
            uint64_t sequence = 0;
            bool numbered = true;
#if PYCO_SCRIPT_MOVED_BELOW
            // A move of the setting's. While a refusal is ahead, the run is the one a sweep has made whole, with every
            // move, and only what follows the refusal is new: the block stays until then (006/05-1: moved at every
            // refusal's every growth, a sweep of a compile took many times its time).
            if (new_size == old_size && !tracking->counts_moves && tracking->fail_at > tracking->_sequence)
            {
                return pointer;
            }
            numbered = new_size != old_size || tracking->counts_moves;
#endif
            if (numbered && !_take_number(tracking, &sequence))
            {
                return _refusal(tracking, limited);
            }
            tracking_record_t *record = _checked(tracking, pointer, old_size, alignment, tracking_error_kind_t::unknown_reallocate);
            if (!record || new_size > SIZE_MAX - TRACKING_GUARD_SIZE || _past_limit(tracking, new_size > old_size ? new_size - old_size : 0))
            {
                return _refusal(tracking, limited);
            }
            uint8_t *old_guard = static_cast<uint8_t *>(pointer) + old_size;
            core::unpoison(old_guard, TRACKING_GUARD_SIZE);
            void *moved = core::reallocate(tracking->parent, pointer, old_size + TRACKING_GUARD_SIZE, new_size + TRACKING_GUARD_SIZE, alignment);
            if (!moved)
            {
                core::poison(old_guard, TRACKING_GUARD_SIZE); // the block stays as it was
                return _refusal(tracking, limited);
            }
            if (new_size > old_size)
            {
                memset(static_cast<uint8_t *>(moved) + old_size, _NEW_FILL, new_size - old_size);
            }
            _set_guard(moved, new_size);
            // The block keeps the number of the allocation that made it, which is what break_at finds it by.
            tracking_record_t updated = {._pointer = moved, ._size = new_size, ._alignment = alignment, ._sequence = record->_sequence};
            _remove(tracking, record);
            _place(tracking, updated);
            tracking->_live_bytes = tracking->_live_bytes - old_size + new_size;
            if (tracking->_live_bytes > tracking->_peak_bytes)
            {
                tracking->_peak_bytes = tracking->_live_bytes;
            }
            return moved;
        }

        static void _release(tracking_allocator_t *tracking, tracking_record_t *record)
        {
            size_t size = record->_size;
            _give_back(tracking, *record);
            _remove(tracking, record);
            tracking->_live--;
            tracking->_live_bytes -= size;
        }

        static void _tracking_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            tracking_allocator_t *tracking = static_cast<tracking_allocator_t *>(user_data);
            tracking_record_t *record = _checked(tracking, pointer, size, alignment, tracking_error_kind_t::unknown_free);
            if (record)
            {
                _release(tracking, record);
            }
        }

        const allocator_t *allocator_of(tracking_allocator_t *tracking)
        {
            tracking->_view = {.allocate = _tracking_allocate, .reallocate = _tracking_reallocate, .free = _tracking_free, .user_data = tracking};
            return &tracking->_view;
        }

        uint32_t live_count(const tracking_allocator_t *tracking)
        {
            return tracking->_live;
        }

        size_t live_bytes(const tracking_allocator_t *tracking)
        {
            return tracking->_live_bytes;
        }

        size_t peak_bytes(const tracking_allocator_t *tracking)
        {
            return tracking->_peak_bytes;
        }

        uint64_t past_limit(const tracking_allocator_t *tracking)
        {
            return tracking->_past_limit;
        }

        uint64_t refused_count(const tracking_allocator_t *tracking)
        {
            return tracking->_refused;
        }

        uint64_t allocation_count(const tracking_allocator_t *tracking)
        {
            return tracking->_sequence;
        }

        uint32_t leaks(const tracking_allocator_t *tracking, tracking_leak_t *leaks, uint32_t capacity)
        {
            // The smallest numbers first, by selection: a report lists a handful, and the table is small in tests.
            uint64_t after = 0;
            uint32_t written = 0;
            while (written < capacity && written < tracking->_live)
            {
                const tracking_record_t *next = nullptr;
                for (uint32_t slot = 0; slot < tracking->_capacity; slot++)
                {
                    const tracking_record_t &record = tracking->_records[slot];
                    if (record._pointer && record._sequence > after && (!next || record._sequence < next->_sequence))
                    {
                        next = &record;
                    }
                }
                leaks[written++] = {.sequence = next->_sequence, .size = next->_size, .alignment = next->_alignment};
                after = next->_sequence;
            }
            return tracking->_live;
        }

        uint32_t error_count(const tracking_allocator_t *tracking)
        {
            return tracking->_error_count;
        }

        tracking_error_t error(const tracking_allocator_t *tracking, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < tracking->_error_count && index < TRACKING_KEPT_ERRORS, "an error index within the kept errors");
            return tracking->_errors[index];
        }

        void check(tracking_allocator_t *tracking)
        {
            for (uint32_t slot = 0; slot < tracking->_capacity; slot++)
            {
                const tracking_record_t &record = tracking->_records[slot];
                if (record._pointer && !_guard_intact(record))
                {
                    _record_error(tracking, tracking_error_kind_t::guard_damaged, &record, 0);
                }
            }
        }

        void destroy(tracking_allocator_t *tracking)
        {
            // The table goes away with the blocks, so they are freed straight from their slots, without the removals
            // that keep the table searchable.
            for (uint32_t slot = 0; slot < tracking->_capacity; slot++)
            {
                const tracking_record_t &record = tracking->_records[slot];
                if (record._pointer)
                {
                    _give_back(tracking, record);
                }
            }
            if (tracking->_records)
            {
                core::free(tracking->parent, tracking->_records, sizeof(tracking_record_t) * tracking->_capacity, alignof(tracking_record_t));
            }
#if PYCO_SCRIPT_MOVED_BELOW
            bool counts_moves = tracking->counts_moves;
#endif
            *tracking = {.parent = tracking->parent, .fail_at = tracking->fail_at, .break_at = tracking->break_at, .limit_bytes = tracking->limit_bytes, ._view = tracking->_view};
#if PYCO_SCRIPT_MOVED_BELOW
            tracking->counts_moves = counts_moves;
#endif
        }
    } // namespace core
} // namespace pyco_script
