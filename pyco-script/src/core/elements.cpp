// core/elements.cpp - a whole run of elements added, compared or written (elements.h).

#include "../internal.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
        // ---- sums ---------------------------------------------------------------------------------------------------

        // How many integers one block adds before it asks whether any order of them could pass their type.
        constexpr uint64_t _BLOCK = 1024;

        // Adds `count` integer elements to `total` one by one: false at the first component past its type.
        template <scalar_type T, uint32_t N>
        static bool _add_each(const uint8_t *at, uint64_t count, T (&total)[N])
        {
            for (uint64_t element = 0; element < count; element++)
            {
                T read[N];
                memcpy(read, at + element * sizeof(read), sizeof(read));
                for (uint32_t component = 0; component < N; component++)
                {
                    if (add(total[component], read[component], &total[component]) != scalar_trap_t::none)
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // Adds `count` integer elements, a block at most, to `total`: at once where its rising and its falling part,
        // each added whole, stay within the type, since then no order of them passes it; else one by one, which finds
        // where it does. A 64-bit block is asked first whether its parts can be added at all.
        template <scalar_type T, uint32_t N>
        static bool _add_block(const uint8_t *at, uint64_t count, T (&total)[N])
        {
            using traits = scalar_traits_t<T>;
            constexpr bool WIDE = traits::bits == 64;
            int64_t rising[N] = {};
            int64_t falling[N] = {};
            uint64_t bits = 0; // each element's, a negative one's complement
            for (uint64_t element = 0; element < count; element++)
            {
                T read[N];
                memcpy(read, at + element * sizeof(read), sizeof(read));
                for (uint32_t component = 0; component < N; component++)
                {
                    const uint64_t wide = static_cast<uint64_t>(read[component]);
                    const uint64_t sign = traits::is_signed && read[component] < T{0} ? UINT64_MAX : 0;
                    bits |= wide ^ sign;
                    rising[component] = static_cast<int64_t>(static_cast<uint64_t>(rising[component]) + (wide & ~sign));
                    falling[component] = static_cast<int64_t>(static_cast<uint64_t>(falling[component]) + (wide & sign));
                }
            }
            bool within = !WIDE || bits < (uint64_t{1} << 52); // 1,024 of them add up to less than 2^62
            T most[N] = {};
            T least[N] = {};
            for (uint32_t component = 0; component < N && within; component++)
            {
                within = static_cast<uint64_t>(rising[component]) <= static_cast<uint64_t>(traits::maximum) && falling[component] >= static_cast<int64_t>(traits::minimum) &&
                         add(total[component], static_cast<T>(rising[component]), &most[component]) == scalar_trap_t::none &&
                         add(total[component], static_cast<T>(falling[component]), &least[component]) == scalar_trap_t::none;
            }
            if (!within)
            {
                return _add_each<T, N>(at, count, total);
            }
            for (uint32_t component = 0; component < N; component++)
            {
                // Both parts are within the type past the total, so the total and the two are too.
                total[component] = static_cast<T>(static_cast<uint64_t>(most[component]) + static_cast<uint64_t>(falling[component]));
            }
            return true;
        }

        template <scalar_type T, uint32_t N>
        static scalar_trap_t _sum(const uint8_t *at, uint64_t count, uint8_t *to)
        {
            T total[N] = {};
            if constexpr (scalar_traits_t<T>::is_integer)
            {
                for (uint64_t first = 0; first < count; first += _BLOCK)
                {
                    const uint64_t taken = count - first < _BLOCK ? count - first : _BLOCK;
                    if (!_add_block<T, N>(at + first * sizeof(total), taken, total))
                    {
                        return scalar_trap_t::integer_overflow;
                    }
                }
            }
            else
            {
                // Rounded at each element, so in their order alone (D14).
                for (uint64_t element = 0; element < count; element++)
                {
                    T read[N];
                    memcpy(read, at + element * sizeof(read), sizeof(read));
                    for (uint32_t component = 0; component < N; component++)
                    {
                        total[component] = total[component] + read[component];
                    }
                }
            }
            memcpy(to, total, sizeof(total));
            return scalar_trap_t::none;
        }

        // ---- the least and the greatest -----------------------------------------------------------------------------

        // Several elements side by side, each held apart until the end: `min` of numbers gives one result in any order
        // of them, but for which NaN, the last there is, and that one is looked for by itself.
        template <vector_operation_t O, scalar_type T, uint32_t N>
        static void _bound_all(const uint8_t *at, uint64_t count, uint8_t *to)
        {
            constexpr uint32_t APART = N == 1 ? 16 : 4;
            constexpr uint64_t SIZE = sizeof(T) * N;
            T held[APART * N];
            for (uint32_t side = 0; side < APART; side++)
            {
                memcpy(held + side * N, at, SIZE);
            }
            uint64_t element = 0;
            for (; count - element >= APART; element += APART)
            {
                T read[APART * N];
                memcpy(read, at + element * SIZE, sizeof(read));
                for (uint32_t which = 0; which < APART * N; which++)
                {
                    held[which] = _bound<O>(held[which], read[which]);
                }
            }
            for (; element < count; element++)
            {
                T read[N];
                memcpy(read, at + element * SIZE, SIZE);
                for (uint32_t component = 0; component < N; component++)
                {
                    held[component] = _bound<O>(held[component], read[component]);
                }
            }
            for (uint32_t component = 0; component < N; component++)
            {
                T found = held[component];
                for (uint32_t side = 1; side < APART; side++)
                {
                    found = _bound<O>(found, held[side * N + component]);
                }
                for (uint64_t from = count; found != found; from--)
                {
                    T read = T{0};
                    memcpy(&read, at + (from - 1) * SIZE + component * sizeof(T), sizeof(T));
                    if (read != read)
                    {
                        found = read;
                        break;
                    }
                }
                memcpy(to + component * sizeof(T), &found, sizeof(T));
            }
        }

        template <scalar_type T, uint32_t N>
        static void _bound_either(bool greatest, const uint8_t *at, uint64_t count, uint8_t *to)
        {
            if (greatest)
            {
                _bound_all<vector_operation_t::maximum, T, N>(at, count, to);
                return;
            }
            _bound_all<vector_operation_t::minimum, T, N>(at, count, to);
        }

        // ---- by kind ------------------------------------------------------------------------------------------------

        // Runs `ONE<type, components>` for the kind and the count of an element: a number of any kind alone; a vector
        // of two to four float32s or int32s; a quaternion's four float32s, a matrix's nine or sixteen.
#define PYCO_SCRIPT_BY_COMPONENTS(type, ONE, arguments) \
    switch (components)                                 \
    {                                                   \
    case 2:                                             \
        return ONE<type, 2> arguments;                  \
    case 3:                                             \
        return ONE<type, 3> arguments;                  \
    case 4:                                             \
        return ONE<type, 4> arguments;                  \
    default:                                            \
        break;                                          \
    }
#define PYCO_SCRIPT_BY_KIND(ONE, arguments)                                                                                     \
    PYCO_SCRIPT_ASSERT(components == 1 || kind == scalar_kind_t::int32 || kind == scalar_kind_t::float32, "a vector's components"); \
    switch (kind)                                                                                                               \
    {                                                                                                                           \
    case scalar_kind_t::int8:                                                                                                   \
        return ONE<int8_t, 1> arguments;                                                                                        \
    case scalar_kind_t::int16:                                                                                                  \
        return ONE<int16_t, 1> arguments;                                                                                       \
    case scalar_kind_t::int32:                                                                                                  \
        PYCO_SCRIPT_BY_COMPONENTS(int32_t, ONE, arguments)                                                                      \
        return ONE<int32_t, 1> arguments;                                                                                       \
    case scalar_kind_t::int64:                                                                                                  \
        return ONE<int64_t, 1> arguments;                                                                                       \
    case scalar_kind_t::uint8:                                                                                                  \
        return ONE<uint8_t, 1> arguments;                                                                                       \
    case scalar_kind_t::uint16:                                                                                                 \
        return ONE<uint16_t, 1> arguments;                                                                                      \
    case scalar_kind_t::uint32:                                                                                                 \
        return ONE<uint32_t, 1> arguments;                                                                                      \
    case scalar_kind_t::uint64:                                                                                                 \
        return ONE<uint64_t, 1> arguments;                                                                                      \
    case scalar_kind_t::float64:                                                                                                \
        return ONE<float64_t, 1> arguments;                                                                                     \
    case scalar_kind_t::float32:                                                                                                \
        PYCO_SCRIPT_BY_COMPONENTS(float32_t, ONE, arguments)                                                                    \
        return components == 9    ? ONE<float32_t, 9> arguments                                                                 \
               : components == 16 ? ONE<float32_t, 16> arguments                                                                \
                                  : ONE<float32_t, 1> arguments;                                                                \
    case scalar_kind_t::boolean:                                                                                                \
        break;                                                                                                                  \
    }

        scalar_trap_t sum_of_elements(scalar_kind_t kind, uint32_t components, const uint8_t *at, uint64_t count, uint8_t *to)
        {
            PYCO_SCRIPT_BY_KIND(_sum, (at, count, to))
            return scalar_trap_t::none;
        }

        void bound_of_elements(scalar_kind_t kind, uint32_t components, bool greatest, const uint8_t *at, uint64_t count, uint8_t *to)
        {
            PYCO_SCRIPT_ASSERT(count > 0, "a least of no elements");
            PYCO_SCRIPT_BY_KIND(_bound_either, (greatest, at, count, to))
        }

#undef PYCO_SCRIPT_BY_KIND
#undef PYCO_SCRIPT_BY_COMPONENTS

        // ---- fills --------------------------------------------------------------------------------------------------

        void fill_elements(uint8_t *to, uint64_t count, const uint8_t *from, uint64_t size)
        {
            if (count == 0 || size == 0)
            {
                return;
            }
            if (size == 1)
            {
                memset(to, from[0], static_cast<size_t>(count));
                return;
            }
            // The first by its bytes, then what is written copied after itself, twice as much each time, up to a run
            // that the nearest cache holds.
            constexpr uint64_t RUN = 8192;
            const uint64_t bytes = count * size;
            memcpy(to, from, static_cast<size_t>(size));
            uint64_t written = size;
            while (written < bytes)
            {
                const uint64_t whole = written < RUN ? written : RUN / size * size;
                const uint64_t taken = size > RUN ? size : whole;
                const uint64_t copied = bytes - written < taken ? bytes - written : taken;
                memcpy(to + written, to, static_cast<size_t>(copied));
                written += copied;
            }
        }
    } // namespace core
} // namespace pyco_script
