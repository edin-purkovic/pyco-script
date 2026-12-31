// benchmarks/turrets/turrets.cpp - turrets' C++ references (runner/benchmarks.h): the same 64 turrets in a heap-owned
// array. Pyco Script's `sin`, `cos` and `atan2` of a float are correctly rounded, which C's float functions don't
// promise, so C++ takes the double ones and rounds: the same bits, at the price that C++ pays for them. Built with
// -ffp-contract=off as the library is. No integer operation of a step can trap, so the checked reference is the plain.

#include "runner/benchmarks.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    constexpr int32_t _TURRETS = 64;
    constexpr float _PI = 3.14159274101257324219f;
    constexpr float _TAU = 6.28318548202514648438f;

    struct _turret_t
    {
        float x;
        float y;
        float angle;
    };

    static float _sine(float x)
    {
        return static_cast<float>(sin(static_cast<double>(x)));
    }

    static float _cosine(float x)
    {
        return static_cast<float>(cos(static_cast<double>(x)));
    }

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static BENCHMARK_NOINLINE bool _turrets(int32_t n, uint32_t *result)
    {
        _turret_t *placed = static_cast<_turret_t *>(malloc(sizeof(_turret_t) * _TURRETS));
        if (placed == nullptr)
        {
            return false;
        }
        for (int32_t index = 0; index < _TURRETS; index++)
        {
            placed[index] = {static_cast<float>(index % 8) * 4.0f - 14.0f, static_cast<float>(index / 8) * 4.0f - 14.0f, 0.0f};
        }
        uint32_t h = 2166136261u;
        for (int32_t step = 0; step < n; step++)
        {
            BENCHMARK_BARRIER();
            const float turned = static_cast<float>(step & 1023) * 0.0125f;
            const float target_x = _cosine(turned) * 20.0f;
            const float target_y = _sine(turned) * 20.0f;
            float ends = 0.0f;
            for (int32_t index = 0; index < _TURRETS; index++)
            {
                _turret_t &one = placed[index];
                const float wanted = static_cast<float>(atan2(static_cast<double>(target_y - one.y), static_cast<double>(target_x - one.x)));
                float turn = wanted - one.angle;
                if (turn > _PI)
                {
                    turn -= _TAU;
                }
                else if (turn < -_PI)
                {
                    turn += _TAU;
                }
                const float least = turn > -0.0625f ? turn : -0.0625f;
                one.angle += least < 0.0625f ? least : 0.0625f;
                ends += one.x + _cosine(one.angle) * 1.5f - (one.y + _sine(one.angle) * 1.5f);
            }
            h = (h ^ _bits(ends)) * 16777619u;
        }
        free(placed);
        *result = h;
        return true;
    }

    uint64_t turrets(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _turrets(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool turrets_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        const bool made = _turrets(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
