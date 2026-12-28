// benchmarks/entries/entries.cpp - entries.pyco's C++ counterparts: calls across translation units, noinline, that a
// host's entry of the script is set beside, each doing what the script's function does.

#include "entries/entries.h"

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    BENCHMARK_NOINLINE void entry_nothing()
    {
    }

    BENCHMARK_NOINLINE int32_t entry_added(int32_t a, int32_t b)
    {
        return a + b;
    }

    BENCHMARK_NOINLINE void entry_pushed(body_t &body, pyco_script::float32_t gain)
    {
        pyco_script::float32_t values[16];
        static_assert(sizeof(values) == sizeof(body), "a mat4 is sixteen floats");
        memcpy(values, &body, sizeof(values));
        for (pyco_script::float32_t &value : values)
        {
            value *= gain;
        }
        memcpy(&body, values, sizeof(values));
    }

    BENCHMARK_NOINLINE char *entry_greeted(const char *name, uint32_t length)
    {
        char *made = static_cast<char *>(malloc(length + 1));
        if (made != nullptr)
        {
            memcpy(made, name, length);
            made[length] = '!';
        }
        return made;
    }

    BENCHMARK_NOINLINE int32_t entry_measured(const char *name, uint32_t length)
    {
        return name != nullptr ? static_cast<int32_t>(length) : 0;
    }

    BENCHMARK_NOINLINE void entry_updated(state_t &state, pyco_script::float32_t gain)
    {
        state.travelled += gain;
    }

    BENCHMARK_NOINLINE void entry_bounced(void (*back)())
    {
        back();
    }
} // namespace benchmarks
