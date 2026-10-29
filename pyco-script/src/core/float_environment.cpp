// core/float_environment.cpp - reading and writing the thread's floating-point control register, and entering and
// leaving Pyco Script's environment with it (float_environment.h). MSVC on x86-64 uses its intrinsics, and on arm64 has
// no implementation yet; both are in docs/claude/verification.md's by-hand list.

#include "float_environment.h"

#if defined(_MSC_VER)
#if defined(_M_X64)
#include <intrin.h>
#else
#error "Pyco Script's float environment has no MSVC implementation for this target (core/float_environment.cpp)"
#endif
#endif

namespace pyco_script
{
    namespace core
    {
        uint64_t float_control()
        {
#if defined(_MSC_VER)
            return _mm_getcsr();
#elif defined(__aarch64__)
            uint64_t value = 0;
            __asm__ volatile("mrs %0, fpcr" : "=r"(value));
            return value;
#else
            uint32_t value = 0;
            __asm__ volatile("stmxcsr %0" : "=m"(value));
            return value;
#endif
        }

        // A write is a barrier ("memory"), so nothing that computes a float moves across it.
        void set_float_control(uint64_t value)
        {
#if defined(_MSC_VER)
            _mm_setcsr(static_cast<unsigned int>(value));
#elif defined(__aarch64__)
            __asm__ volatile("msr fpcr, %0" : : "r"(value) : "memory");
#else
            uint32_t bits = static_cast<uint32_t>(value);
            __asm__ volatile("ldmxcsr %0" : : "m"(bits) : "memory");
#endif
        }

        float_environment_t enter_float_environment()
        {
            uint64_t host = float_control();
            uint64_t pyco = (host & ~_FLOAT_CONTROL_CLEARED) | _FLOAT_CONTROL_SET;
            if (pyco != host)
            {
                set_float_control(pyco);
            }
            return {._host = host, ._changed = pyco != host};
        }

        void leave_float_environment(const float_environment_t &entered)
        {
            if (entered._changed)
            {
                set_float_control(entered._host);
            }
        }
    } // namespace core
} // namespace pyco_script
