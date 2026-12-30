// tests/fuzzer/callbacks.cpp - the callbacks the compiler's coverage instrumentation calls (fuzzer.h, plans/003 10
// R16): `inline-8bit-counters` registers each instrumented object's counters once, before main, by
// __sanitizer_cov_8bit_counters_init; `pc-table` registers their program counters, which the engine does not read;
// `trace-cmp` calls one function for each compare and switch, whose constant and value go to a ring of each width when
// the compare is against a constant, made while the target runs (fuzzer.h says why no other is kept). They are
// plain C functions of this library: nothing is linked from outside (R13). On a build without the instrumentation
// nothing calls them, and `instrumented()` is false.

#include "fuzzer.h"

#include <string.h>

namespace pyco_script
{
    namespace fuzzer
    {
        namespace
        {
            // The regions registered. On ELF each instrumented object registers its own section's counters; on Mach-O
            // the linker makes one section of them all, and each object's constructor registers that whole section,
            // so a region already held, or inside one, is not registered again (48 times over in the spec suite).
            constexpr uint32_t _REGIONS = 256;

            struct _region_t
            {
                uint8_t *start;
                uint8_t *end;
            };

            _region_t _regions[_REGIONS];
            uint32_t _region_count = 0;
            uint32_t _counters = 0;

            compare_t _rings[COMPARE_WIDTHS][COMPARE_RING];
            uint32_t _ring_next[COMPARE_WIDTHS];
            uint32_t _ring_filled[COMPARE_WIDTHS];
            bool _tracing = false;

            void _compare(uint32_t width_index, uint64_t constant, uint64_t variable)
            {
                // A compare of two equal operands tells a mutation nothing, and one against 0 is most often a pointer's
                // test, whose other operand is an address (fuzzer.h).
                if (!_tracing || constant == variable || constant == 0)
                {
                    return;
                }
                uint32_t at = _ring_next[width_index];
                _rings[width_index][at] = {.constant = constant, .variable = variable};
                _ring_next[width_index] = (at + 1) % COMPARE_RING;
                _ring_filled[width_index] += _ring_filled[width_index] < COMPARE_RING ? 1 : 0;
            }
        } // namespace

        bool instrumented()
        {
            return _counters > 0;
        }

        uint32_t counter_count()
        {
            return _counters;
        }

        uint32_t region_count()
        {
            return _region_count;
        }

        const uint8_t *region(uint32_t index, uint32_t *size)
        {
            *size = index < _region_count ? static_cast<uint32_t>(_regions[index].end - _regions[index].start) : 0;
            return index < _region_count ? _regions[index].start : nullptr;
        }

        void clear_counters()
        {
            for (uint32_t region = 0; region < _region_count; region++)
            {
                memset(_regions[region].start, 0, static_cast<size_t>(_regions[region].end - _regions[region].start));
            }
        }

        const compare_t *compares(uint32_t width_index, uint32_t *count)
        {
            *count = width_index < COMPARE_WIDTHS ? _ring_filled[width_index] : 0;
            return width_index < COMPARE_WIDTHS ? _rings[width_index] : nullptr;
        }

        void clear_compares()
        {
            memset(_ring_next, 0, sizeof(_ring_next));
            memset(_ring_filled, 0, sizeof(_ring_filled));
        }

        void trace_compares(bool tracing)
        {
            _tracing = tracing;
        }
    } // namespace fuzzer
} // namespace pyco_script

// The instrumentation's own names, C's, which the compiler calls; never instrumented themselves, since the tests are
// built without the flags.
extern "C"
{
    void __sanitizer_cov_8bit_counters_init(char *start, char *end)
    {
        using namespace pyco_script::fuzzer;
        uint8_t *first = reinterpret_cast<uint8_t *>(start);
        uint8_t *past = reinterpret_cast<uint8_t *>(end);
        for (uint32_t index = 0; index < _region_count; index++)
        {
            if (first >= _regions[index].start && past <= _regions[index].end)
            {
                return;
            }
        }
        if (_region_count < _REGIONS && start < end)
        {
            _regions[_region_count++] = {.start = reinterpret_cast<uint8_t *>(start), .end = reinterpret_cast<uint8_t *>(end)};
            _counters += static_cast<uint32_t>(end - start);
        }
    }

    // The PC table, which Mach-O registers once an object as it does the counters (48 times in the spec suite), is read
    // by nothing.
    void __sanitizer_cov_pcs_init(const uintptr_t *start, const uintptr_t *end)
    {
        static_cast<void>(start);
        static_cast<void>(end);
    }

    // A compare of two values: neither operand is the binary's, and either can be an address (fuzzer.h), so none is
    // kept.
    void __sanitizer_cov_trace_cmp1(uint8_t first, uint8_t second)
    {
        static_cast<void>(first);
        static_cast<void>(second);
    }

    void __sanitizer_cov_trace_cmp2(uint16_t first, uint16_t second)
    {
        static_cast<void>(first);
        static_cast<void>(second);
    }

    void __sanitizer_cov_trace_cmp4(uint32_t first, uint32_t second)
    {
        static_cast<void>(first);
        static_cast<void>(second);
    }

    void __sanitizer_cov_trace_cmp8(uint64_t first, uint64_t second)
    {
        static_cast<void>(first);
        static_cast<void>(second);
    }

    // A compare against a constant: the compiler passes the constant first.
    void __sanitizer_cov_trace_const_cmp1(uint8_t constant, uint8_t variable)
    {
        pyco_script::fuzzer::_compare(0, constant, variable);
    }

    void __sanitizer_cov_trace_const_cmp2(uint16_t constant, uint16_t variable)
    {
        pyco_script::fuzzer::_compare(1, constant, variable);
    }

    void __sanitizer_cov_trace_const_cmp4(uint32_t constant, uint32_t variable)
    {
        pyco_script::fuzzer::_compare(2, constant, variable);
    }

    void __sanitizer_cov_trace_const_cmp8(uint64_t constant, uint64_t variable)
    {
        pyco_script::fuzzer::_compare(3, constant, variable);
    }

    // A switch's value against each case: `cases[0]` is their count, `cases[1]` the value's width in bits. Outside a
    // traced run it ends before the walk, since a switch of the bytecode's opcodes has hundreds of cases (AQ797).
    void __sanitizer_cov_trace_switch(uint64_t value, uint64_t *cases)
    {
        if (!pyco_script::fuzzer::_tracing)
        {
            return;
        }
        uint32_t width_index = cases[1] <= 8 ? 0 : cases[1] <= 16 ? 1
                                               : cases[1] <= 32   ? 2
                                                                  : 3;
        for (uint64_t index = 0; index < cases[0]; index++)
        {
            pyco_script::fuzzer::_compare(width_index, cases[2 + index], value);
        }
    }
}
