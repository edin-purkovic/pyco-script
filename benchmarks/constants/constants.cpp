// benchmarks/constants/constants.cpp - constants' C++ references (runner/benchmarks.h): the nested structs of
// constants.pyco, each copied whole from a static every round, written into and read, as its kernel does.

#include "runner/benchmarks.h"

#include <string.h>

namespace benchmarks
{
    namespace
    {
        struct _s1
        {
            int32_t a = 1;
            int32_t b = 2;
        };
        struct _s2
        {
            _s1 a;
            _s1 b;
        };
        struct _s3
        {
            _s2 a;
            _s2 b;
        };
        struct _s4
        {
            _s3 a;
            _s3 b;
        };
        struct _s5
        {
            _s4 a;
            _s4 b;
        };
        struct _s6
        {
            _s5 a;
            _s5 b;
        };
        struct _s7
        {
            _s6 a;
            _s6 b;
        };
        struct _s8
        {
            _s7 a;
            _s7 b;
        };
        struct _s9
        {
            _s8 a;
            _s8 b;
        };
        struct _s10
        {
            _s9 a;
            _s9 b;
        };

        const _s8 _S8 = {};
        const _s10 _S10 = {};

        // `n` rounds of a whole copy of `source`, its deepest `b` path's `a` written, and two leaves read; its total
        // masked as the kernel's. The copy's source and its destination escape, so neither is folded away.
        template <typename T>
        BENCHMARK_NOINLINE int32_t _copied(const T &source, int32_t n, int32_t *(*deep)(T *), int32_t *(*other)(T *), bool checked, bool *fits)
        {
            int32_t total = 0;
            *fits = true;
            for (int32_t index = 0; index < n; index++)
            {
                const T *from = &source;
                BENCHMARK_OPAQUE(from);
                T copy;
                memcpy(&copy, from, sizeof(T));
                BENCHMARK_ESCAPE(&copy);
                *deep(&copy) = index;
                int32_t sum = 0;
                if (checked)
                {
                    *fits = *fits && add_checked(total, *deep(&copy), &sum) && add_checked(sum, *other(&copy), &sum);
                }
                else
                {
                    sum = total + *deep(&copy) + *other(&copy);
                }
                total = sum & 65535;
            }
            return total;
        }

        int32_t *_deep8(_s8 *x)
        {
            return &x->b.b.b.b.b.b.b.a;
        }

        int32_t *_other8(_s8 *x)
        {
            return &x->a.b.b.b.b.b.b.a;
        }

        int32_t *_deep10(_s10 *x)
        {
            return &x->b.b.b.b.b.b.b.b.b.a;
        }

        int32_t *_other10(_s10 *x)
        {
            return &x->a.b.b.b.b.b.b.b.b.a;
        }
    } // namespace

    uint64_t copied_under(const int32_t *arguments)
    {
        bool fits = true;
        return bits_of(_copied(_S8, arguments[0], _deep8, _other8, false, &fits));
    }

    bool copied_under_checked(const int32_t *arguments, uint64_t *result)
    {
        bool fits = true;
        *result = bits_of(_copied(_S8, arguments[0], _deep8, _other8, true, &fits));
        return fits;
    }

    uint64_t copied_over(const int32_t *arguments)
    {
        bool fits = true;
        return bits_of(_copied(_S10, arguments[0], _deep10, _other10, false, &fits));
    }

    bool copied_over_checked(const int32_t *arguments, uint64_t *result)
    {
        bool fits = true;
        *result = bits_of(_copied(_S10, arguments[0], _deep10, _other10, true, &fits));
        return fits;
    }
} // namespace benchmarks
