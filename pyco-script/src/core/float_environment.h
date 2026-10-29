#pragma once
// core/float_environment.h - Pyco Script's floating-point environment (docs/language/20, "The float environment";
// plans/003 09 R7, R13): round to nearest with ties to even, denormals kept, no trap enabled, whatever the host set.
// Everything that computes a float for a host enters it: each entry the VM runs, and each compile, whose folding 03
// holds bit-identical to the run. Leaving restores what the host had, on every way out.
//
// The environment is the thread's control register, FPCR on arm64 and MXCSR on x86-64, read and written with no header
// beyond the library's own: inline assembly, or MSVC's intrinsics. A target with neither fails the build.

#include <stdint.h>

namespace pyco_script
{
    namespace core
    {
#if defined(__aarch64__) || defined(_M_ARM64)
        constexpr uint64_t FLOAT_CONTROL_FLUSH_TO_ZERO = uint64_t{1} << 24; // FPCR.FZ
        constexpr uint64_t FLOAT_CONTROL_TOWARD_ZERO = uint64_t{3} << 22;   // FPCR.RMode, 0b11
        // What Pyco Script clears of the host's FPCR: FIZ, AH and NEP (FEAT_AFP), the six trap enables, FZ16, RMode,
        // FZ, DN and AHP. Its other bits are the host's.
        constexpr uint64_t _FLOAT_CONTROL_CLEARED = 0x7uLL | (0x1FuLL << 8) | (1uLL << 15) | (1uLL << 19) | (3uLL << 22) | (1uLL << 24) | (1uLL << 25) | (1uLL << 26);
        constexpr uint64_t _FLOAT_CONTROL_SET = 0;
#elif defined(__x86_64__) || defined(_M_X64)
        constexpr uint64_t FLOAT_CONTROL_FLUSH_TO_ZERO = (uint64_t{1} << 15) | (uint64_t{1} << 6); // MXCSR.FZ and DAZ
        constexpr uint64_t FLOAT_CONTROL_TOWARD_ZERO = uint64_t{3} << 13;                          // MXCSR.RC, 0b11
        // What Pyco Script clears of the host's MXCSR, DAZ, RC and FZ, and sets: every exception masked. Its sticky
        // flags are the host's.
        constexpr uint64_t _FLOAT_CONTROL_CLEARED = (1uLL << 6) | (3uLL << 13) | (1uLL << 15);
        constexpr uint64_t _FLOAT_CONTROL_SET = 0x3FuLL << 7;
#else
#error "Pyco Script's float environment has no implementation for this target (core/float_environment.h)"
#endif

        // What entering saved: the host's register, and whether Pyco Script's differed from it, so leaving writes only
        // then.
        struct float_environment_t
        {
            uint64_t _host;
            bool _changed;
        };

        // Sets Pyco Script's environment on this thread, reading the register once and writing it only when it differs.
        float_environment_t enter_float_environment();
        // Restores the host's environment that `entered` saved.
        void leave_float_environment(const float_environment_t &entered);

        // The thread's control register itself, for a test that sets a host's environment and reads it back.
        uint64_t float_control();
        void set_float_control(uint64_t value);
    } // namespace core
} // namespace pyco_script
