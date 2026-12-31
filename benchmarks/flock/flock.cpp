// benchmarks/flock/flock.cpp - flock's C++ references (runner/benchmarks.h): the same 48 birds in a heap-owned array,
// `length`, `dot`, `distance` and `normalize` written out as 21 gives them, each product and sum rounded in its order,
// built with -ffp-contract=off as the library is. The checked reference holds the sum of two indexes and each index as
// Pyco Script does; none is out of the array.

#include "runner/benchmarks.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    constexpr int32_t _BIRDS = 48;

    struct _vec3_t
    {
        float x;
        float y;
        float z;
    };

    struct _bird_t
    {
        _vec3_t at;
        _vec3_t going;
    };

    static _vec3_t _add(_vec3_t a, _vec3_t b)
    {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    }

    static _vec3_t _subtract(_vec3_t a, _vec3_t b)
    {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }

    static _vec3_t _scale(_vec3_t a, float by)
    {
        return {a.x * by, a.y * by, a.z * by};
    }

    static _vec3_t _divide(_vec3_t a, float by)
    {
        return {a.x / by, a.y / by, a.z / by};
    }

    static float _dot(_vec3_t a, _vec3_t b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    static float _length(_vec3_t a)
    {
        return sqrtf(_dot(a, a));
    }

    static _vec3_t _normalize(_vec3_t a)
    {
        const float length = _length(a);
        return length != 0.0f ? _divide(a, length) : a;
    }

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    template <bool checked>
    static BENCHMARK_NOINLINE bool _flock(int32_t n, uint32_t *result)
    {
        _bird_t *birds = static_cast<_bird_t *>(malloc(sizeof(_bird_t) * _BIRDS));
        if (birds == nullptr)
        {
            return false;
        }
        uint32_t drawn = 2463534242u;
        for (int32_t index = 0; index < _BIRDS; index++)
        {
            drawn = (drawn ^ (drawn >> 15)) * 2654435769u;
            const _vec3_t whole = {static_cast<float>(static_cast<int32_t>(drawn & 1023)), static_cast<float>(static_cast<int32_t>((drawn >> 10) & 1023)), static_cast<float>(static_cast<int32_t>(drawn >> 22))};
            const _vec3_t place = _subtract(_scale(whole, 0.03125f), {16.0f, 16.0f, 16.0f});
            birds[index] = {place, _normalize({place.z, 1.0f, -place.x})};
        }
        uint32_t h = 2166136261u;
        bool held = true;
        for (int32_t step = 0; step < n && held; step++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < _BIRDS && held; index++)
            {
                const _bird_t me = birds[index];
                _vec3_t apart = {0.0f, 0.0f, 0.0f};
                _vec3_t along = me.going;
                for (int32_t near = 1; near < 9 && held; near++)
                {
                    int32_t at = index + near;
                    if (checked)
                    {
                        held = add_checked(index, near, &at) && at % _BIRDS >= 0 && at % _BIRDS < _BIRDS;
                    }
                    const _bird_t &other = birds[at % _BIRDS];
                    const _vec3_t offset = _subtract(me.at, other.at);
                    const float far = _length(offset);
                    if (far > 0.0f && far < 6.0f)
                    {
                        apart = _add(apart, _divide(offset, far * far));
                    }
                    if (_dot(me.going, other.going) > 0.25f)
                    {
                        along = _add(along, _scale(other.going, 0.125f));
                    }
                }
                const _vec3_t back = _length(_subtract(me.at, {0.0f, 0.0f, 0.0f})) > 20.0f ? _scale(me.at, -0.03125f) : _vec3_t{0.0f, 0.0f, 0.0f};
                const _vec3_t going = _normalize(_add(_add(along, _scale(apart, 0.5f)), back));
                birds[index].going = going;
                birds[index].at = _add(me.at, _scale(going, 0.25f));
            }
            const _vec3_t seen = birds[step % _BIRDS].at;
            h = (h ^ _bits(seen.x)) * 16777619u;
            h = (h ^ _bits(seen.y)) * 16777619u;
            h = (h ^ _bits(seen.z)) * 16777619u;
        }
        free(birds);
        *result = h;
        return held;
    }

    uint64_t flock(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _flock<false>(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool flock_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        const bool made = _flock<true>(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
