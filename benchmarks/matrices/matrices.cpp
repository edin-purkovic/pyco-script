// benchmarks/matrices/matrices.cpp - the matrix kernels' C++ references (runner/benchmarks.h): `m * v` and `m * r` on
// four-float columns, each product's component summed left to right as 15 orders it (`m.c0 * v.x + m.c1 * v.y +
// m.c2 * v.z + m.c3 * v.w`, column `i` of `a * b` being `a * b.ci`), each operation rounded alone, built with
// -ffp-contract=off as the library is, then FNV-1a over the sums' bits. Its float arithmetic is unchecked in Pyco
// Script as in C++, and its integer operations can't trap (a remainder by a constant, the loops' counters bounded by
// the arrays' lengths), so the checked reference fails only where an array can't be made, where Pyco Script traps out
// of memory.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    struct _vec4_t
    {
        float v[4];
    };

    struct _mat4_t
    {
        _vec4_t c[4];
    };

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static uint32_t _hash(uint32_t h, const _vec4_t &value)
    {
        for (int32_t component = 0; component < 4; component++)
        {
            h = (h ^ _bits(value.v[component])) * 16777619u;
        }
        return h;
    }

    static _vec4_t _vec4(float x, float y, float z, float w)
    {
        return {{x, y, z, w}};
    }

    // `m * v`, 15's order: each component ((c0 * x + c1 * y) + c2 * z) + c3 * w.
    static _vec4_t _times(const _mat4_t &m, const _vec4_t &v)
    {
        _vec4_t made = {};
        for (int32_t row = 0; row < 4; row++)
        {
            float sum = m.c[0].v[row] * v.v[0];
            sum = sum + m.c[1].v[row] * v.v[1];
            sum = sum + m.c[2].v[row] * v.v[2];
            sum = sum + m.c[3].v[row] * v.v[3];
            made.v[row] = sum;
        }
        return made;
    }

    static void _add(_vec4_t *into, const _vec4_t &value)
    {
        for (int32_t component = 0; component < 4; component++)
        {
            into->v[component] = into->v[component] + value.v[component];
        }
    }

    static BENCHMARK_NOINLINE bool _transforms(int32_t rounds, uint32_t *result)
    {
        constexpr int32_t COUNT = 1000;
        auto *points = static_cast<_vec4_t *>(malloc(sizeof(_vec4_t) * COUNT));
        if (points == nullptr)
        {
            return false;
        }
        for (int32_t index = 0; index < COUNT; index++)
        {
            points[index] = _vec4(static_cast<float>(index % 17) * 0.25f, static_cast<float>(index % 5) - 2.0f, static_cast<float>(index) * 0.0625f, 1.0f);
        }
        const _mat4_t m = {{_vec4(0.5f, 0.25f, 0.0f, 0.0f), _vec4(-0.25f, 0.5f, 0.125f, 0.0f), _vec4(0.0f, -0.125f, 0.75f, 0.0f), _vec4(1.5f, -2.0f, 0.5f, 1.0f)}};
        _vec4_t sum = {};
        _vec4_t last = {};
        for (int32_t round = 0; round < rounds; round++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < COUNT; index++)
            {
                last = _times(m, points[index]);
                _add(&sum, last);
            }
        }
        free(points);
        *result = _hash(_hash(2166136261u, sum), last);
        return true;
    }

    static BENCHMARK_NOINLINE bool _compositions(int32_t rounds, uint32_t *result)
    {
        constexpr int32_t COUNT = 100;
        auto *frames = static_cast<_mat4_t *>(malloc(sizeof(_mat4_t) * COUNT));
        if (frames == nullptr)
        {
            return false;
        }
        for (int32_t index = 0; index < COUNT; index++)
        {
            float f = static_cast<float>(index % 9) * 0.125f;
            frames[index] = {{_vec4(f, 0.5f, 0.0f, 0.0f), _vec4(-0.5f, f, 0.25f, 0.0f), _vec4(0.0f, -0.25f, 1.0f, 0.0f), _vec4(f * 2.0f, 1.0f, -1.0f, 1.0f)}};
        }
        const _mat4_t turn = {{_vec4(0.5f, 0.5f, 0.0f, 0.0f), _vec4(-0.5f, 0.5f, 0.0f, 0.0f), _vec4(0.0f, 0.0f, 1.0f, 0.0f), _vec4(0.25f, -0.25f, 0.5f, 1.0f)}};
        _vec4_t first = {};
        _vec4_t fourth = {};
        for (int32_t round = 0; round < rounds; round++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < COUNT; index++)
            {
                // Column i of `frames[index] * turn` is `frames[index] * turn.ci`; `first += c0 + c1` and
                // `fourth += c2 + c3`.
                _vec4_t columns[4] = {};
                for (int32_t column = 0; column < 4; column++)
                {
                    columns[column] = _times(frames[index], turn.c[column]);
                }
                _add(&columns[0], columns[1]);
                _add(&columns[2], columns[3]);
                _add(&first, columns[0]);
                _add(&fourth, columns[2]);
            }
        }
        free(frames);
        *result = _hash(_hash(2166136261u, first), fourth);
        return true;
    }

    uint64_t transforms(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _transforms(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool transforms_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _transforms(arguments[0], &value);
        *result = value;
        return made;
    }

    uint64_t compositions(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _compositions(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool compositions_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _compositions(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
