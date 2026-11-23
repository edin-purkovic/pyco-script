// benchmarks/counted/counted.cpp - counted's C++ references (runner/benchmarks.h): a char buffer grown by doubling,
// four noinline calls taking a pointer and a length, and a noinline call, which C++ makes with no counted slot whatever
// the Pyco Script function holds, so the four `calls_K` share one reference.

#include "runner/benchmarks.h"

#include <stdlib.h>

namespace benchmarks
{
    // `text += "x"` n times from "", its room doubled from 4 as the VM's (05 R5); -1 where the allocator refused.
    static BENCHMARK_NOINLINE int32_t _appended(int32_t n, bool checked, bool *fits)
    {
        char *bytes = nullptr;
        uint32_t capacity = 0;
        int32_t length = 0;
        *fits = true;
        for (int32_t index = 0; index < n; index++)
        {
            if (static_cast<uint32_t>(length) == capacity)
            {
                capacity = capacity < 4 ? 4 : capacity * 2;
                char *grown = static_cast<char *>(realloc(bytes, capacity));
                if (grown == nullptr)
                {
                    free(bytes);
                    return -1;
                }
                bytes = grown;
            }
            bytes[length] = 'x';
            if (checked && !add_checked(length, 1, &length))
            {
                *fits = false;
                break;
            }
            length += checked ? 0 : 1;
        }
        free(bytes);
        return length;
    }

    BENCHMARK_NOINLINE int32_t counted_f3(const char *text, int32_t length)
    {
        return text != nullptr ? length : 0;
    }

    BENCHMARK_NOINLINE int32_t counted_f2(const char *text, int32_t length)
    {
        return counted_f3(text, length);
    }

    BENCHMARK_NOINLINE int32_t counted_f1(const char *text, int32_t length)
    {
        return counted_f2(text, length);
    }

    BENCHMARK_NOINLINE int32_t counted_f0(const char *text, int32_t length)
    {
        return counted_f1(text, length);
    }

    // `slots_K(x)`: 0 for every input the kernel gives, 1 for none.
    BENCHMARK_NOINLINE int32_t counted_slots(int32_t x)
    {
        return x < 0 ? 1 : 0;
    }

    uint64_t appended(const int32_t *arguments)
    {
        bool fits = true;
        return bits_of(_appended(arguments[0], false, &fits));
    }

    bool appended_checked(const int32_t *arguments, uint64_t *result)
    {
        bool fits = true;
        *result = bits_of(_appended(arguments[0], true, &fits));
        return fits;
    }

    uint64_t passed(const int32_t *arguments)
    {
        static const char TEXT[] = "abc";
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            // Its text and length unknown each round, so the calls, which read no memory, are made every round, not
            // taken out of the loop as one (R32: its growth guard held 1.0x).
            const char *text = TEXT;
            int32_t length = 3;
            BENCHMARK_OPAQUE(text);
            BENCHMARK_OPAQUE(length);
            total += counted_f0(text, length);
        }
        return bits_of(total);
    }

    bool passed_checked(const int32_t *arguments, uint64_t *result)
    {
        static const char TEXT[] = "abc";
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            const char *text = TEXT;
            int32_t length = 3;
            BENCHMARK_OPAQUE(text);
            BENCHMARK_OPAQUE(length);
            if (!add_checked(total, counted_f0(text, length), &total))
            {
                return false;
            }
        }
        *result = bits_of(total);
        return true;
    }

    uint64_t calls(const int32_t *arguments)
    {
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            total += counted_slots(index);
        }
        return bits_of(total + arguments[0]);
    }

    bool calls_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            if (!add_checked(total, counted_slots(index), &total))
            {
                return false;
            }
        }
        if (!add_checked(total, arguments[0], &total))
        {
            return false;
        }
        *result = bits_of(total);
        return true;
    }

    // calls_through's (006/01 R2): calls' loop through a function pointer the compiler can't see through.
    uint64_t calls_through(const int32_t *arguments)
    {
        int32_t (*step)(int32_t) = counted_slots;
        BENCHMARK_OPAQUE(step);
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            total += step(index);
        }
        return bits_of(total + arguments[0]);
    }

    bool calls_through_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t (*step)(int32_t) = counted_slots;
        BENCHMARK_OPAQUE(step);
        int32_t total = 0;
        for (int32_t index = 0; index < arguments[0]; index++)
        {
            if (!add_checked(total, step(index), &total))
            {
                return false;
            }
        }
        if (!add_checked(total, arguments[0], &total))
        {
            return false;
        }
        *result = bits_of(total);
        return true;
    }
} // namespace benchmarks
