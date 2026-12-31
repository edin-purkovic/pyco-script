#pragma once
// core/atomic.h - atomic loads, stores, adds and raises on 32- and 64-bit unsigned integers, the one place their
// platform branches are written. The relaxed ones are for a value another thread writes, which must be seen and needs
// no order with anything else, such as the VM's step limit, by which it is interrupted (plans/003 09 R9). The ordered
// two are for a count of the values that hold a block (plans/007-boundary 01), where the last holder must see all that
// the others did. Each is __atomic_* under clang and gcc, and under MSVC a volatile read or the _Interlocked* family.
// MSVC's branch is written from the reading and not yet built (docs/claude/verification.md, by hand).
//
// A volatile read of an aligned uint64_t is single-copy atomic only on a 64-bit target. Pyco Script builds only for
// arm64 and x86-64, as core/float_environment.h requires; a 32-bit x86 target would need
// _InterlockedCompareExchange64(p, 0, 0) for the load.

#include <stdint.h>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace pyco_script
{
    namespace core
    {
        inline uint32_t load_relaxed(const uint32_t *value)
        {
#if defined(_MSC_VER)
            return static_cast<uint32_t>(*reinterpret_cast<const volatile long *>(value));
#else
            return __atomic_load_n(value, __ATOMIC_RELAXED);
#endif
        }

        inline uint64_t load_relaxed(const uint64_t *value)
        {
#if defined(_MSC_VER)
            return static_cast<uint64_t>(*reinterpret_cast<const volatile long long *>(value));
#else
            return __atomic_load_n(value, __ATOMIC_RELAXED);
#endif
        }

        inline void store_relaxed(uint32_t *value, uint32_t stored)
        {
#if defined(_MSC_VER)
            _InterlockedExchange(reinterpret_cast<volatile long *>(value), static_cast<long>(stored));
#else
            __atomic_store_n(value, stored, __ATOMIC_RELAXED);
#endif
        }

        inline void store_relaxed(uint64_t *value, uint64_t stored)
        {
#if defined(_MSC_VER)
            _InterlockedExchange64(reinterpret_cast<volatile long long *>(value), static_cast<long long>(stored));
#else
            __atomic_store_n(value, stored, __ATOMIC_RELAXED);
#endif
        }

        // Stores the value and returns the one before it, in one step.
        inline uint64_t exchange_relaxed(uint64_t *value, uint64_t stored)
        {
#if defined(_MSC_VER)
            return static_cast<uint64_t>(_InterlockedExchange64(reinterpret_cast<volatile long long *>(value), static_cast<long long>(stored)));
#else
            return __atomic_exchange_n(value, stored, __ATOMIC_RELAXED);
#endif
        }

        // Adds `amount`, wrapping, and returns the value before it.
        inline uint32_t add_relaxed(uint32_t *value, uint32_t amount)
        {
#if defined(_MSC_VER)
            return static_cast<uint32_t>(_InterlockedExchangeAdd(reinterpret_cast<volatile long *>(value), static_cast<long>(amount)));
#else
            return __atomic_fetch_add(value, amount, __ATOMIC_RELAXED);
#endif
        }

        inline uint64_t add_relaxed(uint64_t *value, uint64_t amount)
        {
#if defined(_MSC_VER)
            return static_cast<uint64_t>(_InterlockedExchangeAdd64(reinterpret_cast<volatile long long *>(value), static_cast<long long>(amount)));
#else
            return __atomic_fetch_add(value, amount, __ATOMIC_RELAXED);
#endif
        }

        // Reads the value with acquire: what another thread did before the `subtract_ordered` this reads is seen after
        // it.
        inline uint32_t load_acquire(const uint32_t *value)
        {
#if defined(_MSC_VER) && defined(_M_ARM64)
            return __ldar32(reinterpret_cast<const volatile unsigned __int32 *>(value));
#elif defined(_MSC_VER)
            uint32_t loaded = static_cast<uint32_t>(*reinterpret_cast<const volatile long *>(value));
            _ReadWriteBarrier(); // x86-64 orders its loads itself, so the compiler alone is held
            return loaded;
#else
            return __atomic_load_n(value, __ATOMIC_ACQUIRE);
#endif
        }

        // Takes `amount` off, wrapping, and returns the value before it, with release and acquire: what this thread did
        // before is seen by whoever reads the result with acquire, and what those who took off before it did is seen
        // here.
        inline uint32_t subtract_ordered(uint32_t *value, uint32_t amount)
        {
#if defined(_MSC_VER)
            return static_cast<uint32_t>(_InterlockedExchangeAdd(reinterpret_cast<volatile long *>(value), -static_cast<long>(amount)));
#else
            return __atomic_fetch_sub(value, amount, __ATOMIC_ACQ_REL);
#endif
        }

        // Raises the value to `least` when it is less, and returns what it then holds: of values that several threads
        // give, the most so far.
        inline uint64_t raise_relaxed(uint64_t *value, uint64_t least)
        {
            uint64_t held = load_relaxed(value);
            while (held < least)
            {
#if defined(_MSC_VER)
                uint64_t found = static_cast<uint64_t>(_InterlockedCompareExchange64(reinterpret_cast<volatile long long *>(value), static_cast<long long>(least), static_cast<long long>(held)));
                held = found == held ? least : found;
#else
                if (__atomic_compare_exchange_n(value, &held, least, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
                {
                    held = least;
                }
#endif
            }
            return held;
        }
    } // namespace core
} // namespace pyco_script
