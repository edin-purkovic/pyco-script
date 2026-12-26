// benchmarks/shapes/shapes.cpp - shapes' C++ references (runner/benchmarks.h): the same three types in the same order,
// each object in a counted block of its own, as an interface value holds its value (13), an array of pointers to them
// grown by doubling from 4 as the VM's (06 R5), and each member called through a virtual function (006/05 F6). The
// checked reference tests a block's count before a mutable call, as the VM does before it writes a shared value; each
// is held once, so neither side copies one. Float arithmetic can't trap, and the rounds' `% 4` and `% 2` have constant
// divisors, so a reference fails only where a block or the array can't be made.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    struct _shape_t
    {
        uint32_t held = 1;
        virtual float area() const = 0;
        virtual void grow(float factor) = 0;
        // A block that can't be made gives a null pointer, not an exception.
        static void *operator new(size_t size) noexcept
        {
            return malloc(size);
        }
        static void operator delete(void *block)
        {
            free(block);
        }
        virtual ~_shape_t() = default;
    };

    struct _square_t final : _shape_t
    {
        float side;
        explicit _square_t(float size) : side(size)
        {
        }
        float area() const override
        {
            return side * side;
        }
        void grow(float factor) override
        {
            side *= factor;
        }
    };

    struct _rectangle_t final : _shape_t
    {
        float width;
        float height;
        _rectangle_t(float across, float up) : width(across), height(up)
        {
        }
        float area() const override
        {
            return width * height;
        }
        void grow(float factor) override
        {
            width *= factor;
            height *= factor;
        }
    };

    struct _drop_t final : _shape_t
    {
        float size;
        explicit _drop_t(float given) : size(given)
        {
        }
        float area() const override
        {
            return size * 0.5f;
        }
        void grow(float factor) override
        {
            size = size * factor;
        }
    };

    constexpr int32_t _COUNT = 1000;

    static void _released(_shape_t **items, int32_t count)
    {
        for (int32_t index = 0; index < count; index++)
        {
            if (--items[index]->held == 0)
            {
                delete items[index];
            }
        }
        free(items);
    }

    static _shape_t **_shapes_of()
    {
        _shape_t **items = nullptr;
        int32_t capacity = 0;
        for (int32_t index = 0; index < _COUNT; index++)
        {
            if (index == capacity)
            {
                capacity = capacity < 4 ? 4 : capacity * 2;
                auto **grown = static_cast<_shape_t **>(realloc(items, sizeof(_shape_t *) * static_cast<uint32_t>(capacity)));
                if (grown == nullptr)
                {
                    _released(items, index);
                    return nullptr;
                }
                items = grown;
            }
            float size = static_cast<float>(index % 16 + 1);
            _shape_t *item = nullptr;
            if (index % 3 == 0)
            {
                item = new _square_t(size);
            }
            else if (index % 3 == 1)
            {
                item = new _rectangle_t(size, size + 1.0f);
            }
            else
            {
                item = new _drop_t(size);
            }
            if (item == nullptr)
            {
                _released(items, index);
                return nullptr;
            }
            items[index] = item;
        }
        return items;
    }

    static float _summed(_shape_t *const *items)
    {
        float sum = 0.0f;
        for (int32_t index = 0; index < _COUNT; index++)
        {
            sum += items[index]->area();
        }
        return sum;
    }

    template <bool grown, bool checked>
    static BENCHMARK_NOINLINE bool _shapes(int32_t rounds, uint32_t *result)
    {
        _shape_t **items = _shapes_of();
        if (items == nullptr)
        {
            return false;
        }
        float total = 0.0f;
        for (int32_t round = 0; round < rounds; round++)
        {
            if (grown)
            {
                float factor = round % 2 == 0 ? 2.0f : 0.5f;
                for (int32_t index = 0; index < _COUNT; index++)
                {
                    if (checked && items[index]->held != 1)
                    {
                        _released(items, _COUNT);
                        return false; // never: a shared value would be copied here, and none is shared
                    }
                    items[index]->grow(factor);
                }
            }
            total = total * 0.5f + _summed(items) + static_cast<float>(round % 4);
        }
        _released(items, _COUNT);
        memcpy(result, &total, sizeof(total));
        return true;
    }

    uint64_t shapes(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _shapes<false, false>(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool shapes_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _shapes<false, true>(arguments[0], &value);
        *result = value;
        return made;
    }

    uint64_t shapes_grown(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _shapes<true, false>(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool shapes_grown_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _shapes<true, true>(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
