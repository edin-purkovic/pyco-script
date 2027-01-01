#pragma once
// core/lanes.h - a `float32` as the VM's register holds it (plans/008-speed 06 W14): its bits below and zero above.
// Read as two float lanes that is the value and 0.0, and an operation on both lanes that gives 0.0 above again leaves
// the register right. So it is loaded, worked on and stored whole by a float's registers: a value that goes on from row
// to row then waits for its operations alone, and not for a move to a float's register and one back at each. Each
// operation stands here in two forms, by lanes and by one scalar, whose registers are the same for every input, a NaN's
// payload apart (03); the VM takes the lanes where the compiler has them. internal.h includes this file after math.h;
// include internal.h, not this.

// GNU's vectors, which clang and GCC have, on a target whose vectors work as its scalars do: a 32-bit ARM's take a
// subnormal for zero.
#if (defined(__clang__) || defined(__GNUC__)) && (defined(__aarch64__) || defined(__x86_64__))
#define PYCO_SCRIPT_FLOAT_LANES 1
#else
#define PYCO_SCRIPT_FLOAT_LANES 0
#endif

namespace pyco_script
{
    namespace core
    {
        // By one scalar: for a compiler without the lanes, and what the lanes are held against.
        struct float32_scalars_t
        {
            static float32_t value(uint64_t only)
            {
                return from_bits<float32_t>(only);
            }

            static uint64_t add(uint64_t first, uint64_t second)
            {
                return to_bits(value(first) + value(second));
            }

            static uint64_t subtract(uint64_t first, uint64_t second)
            {
                return to_bits(value(first) - value(second));
            }

            static uint64_t multiply(uint64_t first, uint64_t second)
            {
                return to_bits(value(first) * value(second));
            }

            static uint64_t divide(uint64_t first, uint64_t second)
            {
                return to_bits(value(first) / value(second));
            }

            static uint64_t minimum(uint64_t first, uint64_t second)
            {
                return to_bits(core::minimum(value(first), value(second)));
            }

            static uint64_t maximum(uint64_t first, uint64_t second)
            {
                return to_bits(core::maximum(value(first), value(second)));
            }

            static uint64_t negate(uint64_t only)
            {
                return to_bits(-value(only));
            }

            static uint64_t absolute(uint64_t only)
            {
                return only & 0x7FFFFFFFu;
            }

            static uint64_t square_root(uint64_t only)
            {
                return to_bits(math_sqrt(value(only)));
            }

            static uint64_t floor(uint64_t only)
            {
                return to_bits(math_floor(value(only)));
            }

            static uint64_t ceil(uint64_t only)
            {
                return to_bits(math_ceil(value(only)));
            }

            static uint64_t trunc(uint64_t only)
            {
                return to_bits(math_trunc(value(only)));
            }

            static uint64_t round(uint64_t only)
            {
                return to_bits(math_round(value(only)));
            }

            // 15's of two vectors of `N` components in memory, as math.h has them.
            template <uint32_t N>
            static uint64_t dot(const void *first, const void *second)
            {
                return to_bits(vector_dot<N>(first, second));
            }

            template <uint32_t N>
            static uint64_t length(const void *vector)
            {
                return to_bits(vector_length<N>(vector));
            }

            template <uint32_t N>
            static uint64_t distance(const void *first, const void *second)
            {
                return to_bits(vector_distance<N>(first, second));
            }
        };

#if PYCO_SCRIPT_FLOAT_LANES
        // By two lanes, the same.
        struct float32_lanes_t
        {
            using floats_t = float32_t __attribute__((vector_size(8)));
            using bits_t = uint32_t __attribute__((vector_size(8)));

            static floats_t lanes(uint64_t only)
            {
                floats_t held;
                memcpy(&held, &only, sizeof(held));
                return held;
            }

            template <typename lanes_t>
            static uint64_t whole(lanes_t held)
            {
                static_assert(sizeof(lanes_t) == sizeof(uint64_t), "two lanes of 32 bits");
                uint64_t bits = 0;
                memcpy(&bits, &held, sizeof(bits));
                return bits;
            }

            static uint64_t add(uint64_t first, uint64_t second)
            {
                return whole(lanes(first) + lanes(second));
            }

            static uint64_t subtract(uint64_t first, uint64_t second)
            {
                return whole(lanes(first) - lanes(second));
            }

            static uint64_t multiply(uint64_t first, uint64_t second)
            {
                return whole(lanes(first) * lanes(second));
            }

            // 1.0 above in the divisor, since 0.0 / 0.0 is a NaN.
            static uint64_t divide(uint64_t first, uint64_t second)
            {
                return whole(lanes(first) / __builtin_shufflevector(lanes(second), floats_t{1.0f, 1.0f}, 0, 2));
            }

            // 03's `min` and `max` are IEEE 754-2019's minimum and maximum, a NaN where either is one and -0.0 under
            // 0.0: this target's instructions, for which the compilers have no operator. The second value goes first,
            // as core's scalar form gives back the second of two NaNs.
#if defined(__aarch64__)
            static uint64_t minimum(uint64_t first, uint64_t second)
            {
                floats_t least;
                __asm__("fmin %0.2s, %1.2s, %2.2s" : "=w"(least) : "w"(lanes(second)), "w"(lanes(first)));
                return whole(least);
            }

            static uint64_t maximum(uint64_t first, uint64_t second)
            {
                floats_t greatest;
                __asm__("fmax %0.2s, %1.2s, %2.2s" : "=w"(greatest) : "w"(lanes(second)), "w"(lanes(first)));
                return whole(greatest);
            }
#else
            static uint64_t minimum(uint64_t first, uint64_t second)
            {
                return float32_scalars_t::minimum(first, second);
            }

            static uint64_t maximum(uint64_t first, uint64_t second)
            {
                return float32_scalars_t::maximum(first, second);
            }
#endif

            // The lower lane's sign alone, since -0.0 above is another register.
#if defined(__aarch64__)
            static uint64_t negate(uint64_t only)
            {
                floats_t negated; // an instruction of one lane leaves 0.0 above it
                __asm__("fneg %s0, %s1" : "=w"(negated) : "w"(lanes(only)));
                return whole(negated);
            }

            static uint64_t absolute(uint64_t only)
            {
                floats_t cleared;
                __asm__("fabs %s0, %s1" : "=w"(cleared) : "w"(lanes(only)));
                return whole(cleared);
            }
#else
            static uint64_t negate(uint64_t only)
            {
                return whole(reinterpret_cast<bits_t>(lanes(only)) ^ bits_t{0x80000000u, 0});
            }

            static uint64_t absolute(uint64_t only)
            {
                return whole(reinterpret_cast<bits_t>(lanes(only)) & bits_t{0x7FFFFFFFu, 0});
            }
#endif

#if defined(__clang__)
            static uint64_t square_root(uint64_t only)
            {
                return whole(__builtin_elementwise_sqrt(lanes(only)));
            }
#else
            static uint64_t square_root(uint64_t only)
            {
                return float32_scalars_t::square_root(only);
            }
#endif

            // By lanes where math.h takes the target's instruction, which gives 0.0 for 0.0 above.
#if defined(__clang__) && defined(__aarch64__)
            static uint64_t floor(uint64_t only)
            {
                return whole(__builtin_elementwise_floor(lanes(only)));
            }

            static uint64_t ceil(uint64_t only)
            {
                return whole(__builtin_elementwise_ceil(lanes(only)));
            }

            static uint64_t trunc(uint64_t only)
            {
                return whole(__builtin_elementwise_trunc(lanes(only)));
            }

            static uint64_t round(uint64_t only)
            {
                return whole(__builtin_elementwise_round(lanes(only)));
            }
#else
            static uint64_t floor(uint64_t only)
            {
                return float32_scalars_t::floor(only);
            }

            static uint64_t ceil(uint64_t only)
            {
                return float32_scalars_t::ceil(only);
            }

            static uint64_t trunc(uint64_t only)
            {
                return float32_scalars_t::trunc(only);
            }

            static uint64_t round(uint64_t only)
            {
                return float32_scalars_t::round(only);
            }
#endif

            // Each component in a lower lane of its own, so the sum is a register's whole as it ends.
            template <uint32_t N>
            static uint64_t dot(const void *first, const void *second)
            {
                floats_t sum = _component(first, 0) * _component(second, 0);
                for (uint32_t component = 1; component < N; component++)
                {
                    sum = sum + _component(first, component) * _component(second, component);
                }
                return whole(sum);
            }

            template <uint32_t N>
            static uint64_t length(const void *vector)
            {
                return square_root(dot<N>(vector, vector));
            }

            template <uint32_t N>
            static uint64_t distance(const void *first, const void *second)
            {
                floats_t apart = _component(first, 0) - _component(second, 0);
                floats_t sum = apart * apart;
                for (uint32_t component = 1; component < N; component++)
                {
                    apart = _component(first, component) - _component(second, component);
                    sum = sum + apart * apart;
                }
                return square_root(whole(sum));
            }

            static floats_t _component(const void *vector, uint32_t component)
            {
                float32_t held = 0.0f;
                memcpy(&held, static_cast<const uint8_t *>(vector) + component * sizeof(held), sizeof(held));
                return floats_t{held, 0.0f};
            }
        };
#endif
    } // namespace core
} // namespace pyco_script
