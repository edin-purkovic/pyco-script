#pragma once
// core/atomic.h - relaxed atomic loads, stores and adds on 32- and 64-bit unsigned integers, the one place their
// platform branches are written: a value another thread writes, which must be seen and needs no order with anything
// else, such as the VM's interrupt flag (plans/003 09 R9). Each is __atomic_* under clang and gcc, and under MSVC a
// volatile read or the _Interlocked* family. MSVC's branch is written from the reading and not yet built
// (docs/claude/verification.md, by hand).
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
    } // namespace core
} // namespace pyco_script
