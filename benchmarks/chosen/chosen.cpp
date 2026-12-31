// benchmarks/chosen/chosen.cpp - chosen's C++ references (runner/benchmarks.h): the same 64 walkers in a heap-owned
// array, each step's stance, goal and side picked by `?:` over structs, its float arithmetic component by component as
// Pyco Script's vectors round it, built with -ffp-contract=off as the library is. The checked reference holds the one
// integer sum of a step as Pyco Script does; it never traps.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    constexpr int32_t _WALKERS = 64;

    struct _vec3_t
    {
        float x;
        float y;
        float z;
    };

    struct _stance_t
    {
        _vec3_t push;
        float drag;
        int32_t weight;
    };

    struct _walker_t
    {
        _vec3_t at;
        _vec3_t going;
        _vec3_t goal;
        bool has_goal;
        bool grounded;
    };

    static _vec3_t _add(_vec3_t a, _vec3_t b)
    {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    }

    static _vec3_t _scale(_vec3_t a, float by)
    {
        return {a.x * by, a.y * by, a.z * by};
    }

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    template <bool checked>
    static BENCHMARK_NOINLINE bool _chosen(int32_t n, uint32_t *result)
    {
        _walker_t *walkers = static_cast<_walker_t *>(malloc(sizeof(_walker_t) * _WALKERS));
        if (walkers == nullptr)
        {
            return false;
        }
        for (int32_t index = 0; index < _WALKERS; index++)
        {
            const float x = static_cast<float>(index) * 0.5f;
            walkers[index] = {{x, 4.0f + x, -x}, {1.0f, 0.0f, 0.5f}, {x, 0.0f, 8.0f}, index % 3 == 0, index % 2 == 0};
        }
        const _stance_t standing = {{0.0f, 0.0f, 0.0f}, 0.875f, 3};
        const _stance_t falling = {{0.0f, -0.5f, 0.0f}, 1.0f, 5};
        const _vec3_t home = {16.0f, 0.0f, 16.0f};
        uint32_t h = 2166136261u;
        bool held = true;
        for (int32_t step = 0; step < n && held; step++)
        {
            BENCHMARK_BARRIER();
            int32_t carried = 0;
            for (int32_t index = 0; index < _WALKERS && held; index++)
            {
                _walker_t &one = walkers[index];
                const _stance_t now = one.grounded ? standing : falling;
                const _vec3_t goal = one.has_goal ? one.goal : home;
                const _vec3_t side = one.at.x < goal.x ? _vec3_t{0.25f, 0.0f, 0.0f} : _vec3_t{-0.25f, 0.0f, 0.0f};
                one.going = _add(_add(_scale(one.going, now.drag), now.push), side);
                one.at = _add(one.at, _scale(one.going, 0.0625f));
                one.grounded = one.at.y <= 0.0f;
                if (one.grounded)
                {
                    one.at.y = 0.0f;
                    one.going.y = 0.0f;
                }
                if (checked)
                {
                    held = add_checked(carried, now.weight, &carried);
                }
                else
                {
                    carried += now.weight;
                }
            }
            const _vec3_t first = walkers[step & 63].at;
            h = (h ^ _bits(first.x)) * 16777619u;
            h = (h ^ _bits(first.y + first.z)) * 16777619u;
            h = (h ^ static_cast<uint32_t>(carried)) * 16777619u;
        }
        free(walkers);
        *result = h;
        return held;
    }

    uint64_t chosen(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _chosen<false>(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool chosen_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        const bool made = _chosen<true>(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
