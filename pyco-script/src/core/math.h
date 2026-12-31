#pragma once
// core/math.h - docs/language 21's `math` module, each function defined once (N11; plans/005-data 09 R15): the folder,
// the IR interpreter, the evaluator and the VM all call these, and no engine holds a formula of its own. The bytecode
// runs each through a row of its own or a coded row (09 R17), `radians` and `degrees` as one multiply by the constants
// below; codegen's math case runs 09 Q4's and Q12's edges through every engine.
// - **The rounding functions** `floor`, `ceil`, `trunc` and `round` are exact. Where the target has the instruction
//   (arm64's `frintm`, `frintp`, `frintz`, `frinta`) the compiler's builtin gives it; elsewhere (x86-64's baseline,
//   where `roundss` is SSE4.1 and a builtin would call libm, which the library never links) the routines below by the
//   significand's bits, which the rounding check holds to the instruction over every `float32` input. A zero result
//   has the argument's sign, as IEEE's roundToIntegral gives.
// - **`sqrt`** is IEEE's square root, correctly rounded, the target's instruction (`fsqrt`, `sqrtss`/`sqrtsd`).
// - **The formula functions** are 21's formulas, each operation rounded alone, left to right; the library is built with
//   no fused operation (-ffp-contract=off), which a case holds.
// - **The integer functions** are 03's `/` and `%`, then a fix-up in wrapping arithmetic that can't overflow (09 R14),
//   so each traps only as `/` and `%` do (R5).
// - **A vector's forms** are a scalar's per component, in component order, through `math_vector` (one function code a
//   row, 09 R6), and `dot`, `length`, `distance`, `normalize` and `cross` by their formulas.
// internal.h includes this file after vectors.h; include internal.h, not this.

#if defined(_MSC_VER) && defined(_M_X64)
#include <immintrin.h>
#endif

namespace pyco_script
{
    namespace core
    {
        // The functions a coded row names (09 R6), in the order the bytecode encodes them: a code is its row's
        // immediate, so the order is part of the format. A vector row takes every one; a scalar row of its type the
        // ones its form serves. MATH_FUNCTION_COUNT bounds what the verifier accepts.
        enum class math_function_t : uint8_t
        {
            floor = 0,
            ceil,
            trunc,
            round,
            sqrt,
            fract,
            sign,
            radians,
            degrees,
            mod,        // two operands
            step,       // two operands: the edge, then x
            mix,        // three operands: a, b, then t
            smoothstep, // three operands: low, high, then x
            // The transcendentals (R1, R17), appended so 09-1's codes keep theirs: float32 and its vectors at 09-2,
            // float64 at 09-3.
            sin,
            cos,
            tan,
            asin,
            acos,
            atan,
            exp,
            exp2,
            log,
            log2,
            log10,
            atan2, // two operands: y, then x
            pow,   // two operands: x, then y
        };
        // Every code a float32 row, a float64 row or a vector row takes.
        constexpr uint32_t MATH_FUNCTION_COUNT = static_cast<uint32_t>(math_function_t::pow) + 1;

        // How many operands a function takes: 1, 2 or 3.
        constexpr uint32_t math_operands(math_function_t function)
        {
            switch (function)
            {
            case math_function_t::mod:
            case math_function_t::step:
            case math_function_t::atan2:
            case math_function_t::pow:
                return 2;
            case math_function_t::mix:
            case math_function_t::smoothstep:
                return 3;
            default:
                return 1;
            }
        }

        // The float32 transcendentals (core/math_float32.cpp, 09 R2, R3): `math_float32` the eleven correctly rounded
        // ones of one argument, `decided` false where the float64 evaluation left the rounding undecided and the
        // function's table answered (the exhaustive run's measure); atan2 and pow under one unit in the last place.
        float32_t math_float32(math_function_t function, float32_t x, bool *decided);
        // A correctly rounded function's table of undecided inputs (core/math_exceptions.cpp, R21), strictly ascending
        // by input, and its rows' count: the exhaustive rows run holds it to exactly the inputs `math_float32` leaves
        // undecided, each row's result the reference's.
        struct math_exception_t
        {
            uint32_t input;
            uint32_t result;
        };
        const math_exception_t *math_float32_table(math_function_t function, uint32_t *count);
        float32_t math_atan2_float32(float32_t y, float32_t x);
        float32_t math_pow_float32(float32_t x, float32_t y);
        // The float64 transcendentals (core/math_float64.cpp, 09 R1, R10, R22): Pyco Script's own algorithm, each under
        // one unit in the last place of the exact result and the same bits on every target, which U2's file
        // (docs/language/21-math-results.txt) holds. `math_float64` the eleven of one argument.
        float64_t math_float64(math_function_t function, float64_t x);
        float64_t math_atan2_float64(float64_t y, float64_t x);
        float64_t math_pow_float64(float64_t x, float64_t y);

        // `radians` and `degrees`' constants: pi/180 and 180/pi, each the exact value rounded once to the type (09 R9),
        // from pi's digits (OEIS A000796). 03's untyped arithmetic would give 0x42652ee0 for float32's 180/pi.
        constexpr uint32_t RADIANS_PER_DEGREE_FLOAT32 = 0x3c8efa35u;
        constexpr uint32_t DEGREES_PER_RADIAN_FLOAT32 = 0x42652ee1u;
        constexpr uint64_t RADIANS_PER_DEGREE_FLOAT64 = 0x3f91df46a2529d39ull;
        constexpr uint64_t DEGREES_PER_RADIAN_FLOAT64 = 0x404ca5dc1a63c1f8ull;

        // float32 and float64: the scalars that are neither integers nor bool.
        template <typename T>
        concept math_float = scalar_traits_t<T>::is_scalar && !scalar_traits_t<T>::is_integer && scalar_traits_t<T>::bits >= 32;

        // ---- the rounding functions, by the significand's bits ------------------------------------------------------

        // `x` toward zero, exact: a value of magnitude 2^(p-1) or more is whole already (p the significand's bits), as
        // are the infinities and NaN, which are returned as they are; one below 1 is a zero of its sign; otherwise the
        // fraction's bits are cleared.
        template <math_float T>
        T truncate_by_bits(T x)
        {
            using traits = scalar_traits_t<T>;
            using bits_t = typename traits::bits_t;
            constexpr uint32_t fraction_bits = traits::significand_bits - 1;
            constexpr uint32_t exponent_bits = traits::bits - 1 - fraction_bits;
            constexpr int32_t bias = (1 << (exponent_bits - 1)) - 1;
            bits_t bits = bits_of(x);
            int32_t exponent = static_cast<int32_t>((bits >> fraction_bits) & ((bits_t{1} << exponent_bits) - 1)) - bias;
            if (exponent >= static_cast<int32_t>(fraction_bits))
            {
                return x;
            }
            if (exponent < 0)
            {
                return from_bits<T>(bits & (bits_t{1} << (traits::bits - 1)));
            }
            bits_t fraction = (bits_t{1} << (fraction_bits - static_cast<uint32_t>(exponent))) - 1;
            return from_bits<T>(bits & ~fraction);
        }

        // Below: toward zero, then one lower when a negative value had a fraction. The subtraction is exact (a whole
        // value below 2^(p-1) less one), and a value already whole keeps its bits, -0.0 among them.
        template <math_float T>
        T floor_by_bits(T x)
        {
            T whole = truncate_by_bits(x);
            return (x < T(0) && whole != x) ? whole - T(1) : whole;
        }

        // Above: toward zero, then one higher when a positive value had a fraction; a negative value's whole part is
        // above it, a zero of the negative sign when it is above -1, as roundToIntegral gives.
        template <math_float T>
        T ceil_by_bits(T x)
        {
            T whole = truncate_by_bits(x);
            return (x > T(0) && whole != x) ? whole + T(1) : whole;
        }

        // The nearest whole value, halves away from zero, as C's `round`: below a half in magnitude, a zero of `x`'s
        // sign (not `floor(x + 0.5)`, which gives 1.0 for 0.49999997); otherwise toward zero, then one further when the
        // fraction, exact as `x - whole`, is a half or more.
        template <math_float T>
        T round_by_bits(T x)
        {
            T whole = truncate_by_bits(x);
            T fraction = x - whole;
            if (fraction >= T(0.5))
            {
                return whole + T(1);
            }
            if (fraction <= T(-0.5))
            {
                return whole - T(1);
            }
            return whole;
        }

        // ---- the functions on a scalar ------------------------------------------------------------------------------

        template <math_float T>
        T math_floor(T x)
        {
#if defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
            if constexpr (sizeof(T) == 4)
            {
                return __builtin_floorf(x);
            }
            else
            {
                return __builtin_floor(x);
            }
#else
            return floor_by_bits(x);
#endif
        }

        template <math_float T>
        T math_ceil(T x)
        {
#if defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
            if constexpr (sizeof(T) == 4)
            {
                return __builtin_ceilf(x);
            }
            else
            {
                return __builtin_ceil(x);
            }
#else
            return ceil_by_bits(x);
#endif
        }

        template <math_float T>
        T math_trunc(T x)
        {
#if defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
            if constexpr (sizeof(T) == 4)
            {
                return __builtin_truncf(x);
            }
            else
            {
                return __builtin_trunc(x);
            }
#else
            return truncate_by_bits(x);
#endif
        }

        template <math_float T>
        T math_round(T x)
        {
#if defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
            if constexpr (sizeof(T) == 4)
            {
                return __builtin_roundf(x);
            }
            else
            {
                return __builtin_round(x);
            }
#else
            return round_by_bits(x);
#endif
        }

        // IEEE's square root, correctly rounded: the target's instruction, through the compiler's builtin (MSVC's
        // intrinsic on x64). A negative value, -0.0 aside, gives NaN.
        template <math_float T>
        T math_sqrt(T x)
        {
#if defined(__clang__) || defined(__GNUC__)
            if constexpr (sizeof(T) == 4)
            {
                return __builtin_sqrtf(x);
            }
            else
            {
                return __builtin_sqrt(x);
            }
#elif defined(_MSC_VER) && defined(_M_X64)
            if constexpr (sizeof(T) == 4)
            {
                return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x)));
            }
            else
            {
                return _mm_cvtsd_f64(_mm_sqrt_sd(_mm_setzero_pd(), _mm_set_sd(x)));
            }
#else
#error "core/math.h: no square root instruction is known for this target"
#endif
        }

        // `x - floor(x)`: it can round to 1.0 (`fract(-1e-30)`), and is NaN for an infinity.
        template <math_float T>
        T math_fract(T x)
        {
            return x - math_floor(x);
        }

        // 1.0 above zero, -1.0 below; a zero and a NaN are returned as they are, their bits kept.
        template <math_float T>
        T math_sign(T x)
        {
            if (x > T(0))
            {
                return T(1);
            }
            if (x < T(0))
            {
                return T(-1);
            }
            return x;
        }

        // `x - y * floor(x / y)`, GLSL's, each operation rounded alone: NaN for a zero or an infinite `y`, and for an
        // infinite `x`.
        template <math_float T>
        T math_mod(T x, T y)
        {
            T quotient = x / y;
            T whole = math_floor(quotient);
            T product = y * whole;
            return x - product;
        }

        // 0.0 where `x < edge`, else 1.0: a NaN on either side gives 1.0, so it is not `x >= edge`.
        template <math_float T>
        T math_step(T edge, T x)
        {
            return x < edge ? T(0) : T(1);
        }

        // `a * (1.0 - t) + b * t`, left to right.
        template <math_float T>
        T math_mix(T a, T b, T t)
        {
            T rest = T(1) - t;
            T first = a * rest;
            T second = b * t;
            return first + second;
        }

        // `t * t * (3.0 - 2.0 * t)` with `t = clamp((x - low) / (high - low), 0.0, 1.0)`, 03's clamp; when
        // `low == high`, `step(low, x)`.
        template <math_float T>
        T math_smoothstep(T low, T high, T x)
        {
            if (low == high)
            {
                return math_step(low, x);
            }
            T above = x - low;
            T width = high - low;
            T t = clamp(above / width, T(0), T(1));
            T square = t * t;
            T twice = T(2) * t;
            T rest = T(3) - twice;
            return square * rest;
        }

        // `x * (PI / 180.0)` and `x * (180.0 / PI)`, the constant rounded once to the type.
        template <math_float T>
        T math_radians(T x)
        {
            if constexpr (sizeof(T) == 4)
            {
                return x * float32_of(RADIANS_PER_DEGREE_FLOAT32);
            }
            else
            {
                return x * float64_of(RADIANS_PER_DEGREE_FLOAT64);
            }
        }

        template <math_float T>
        T math_degrees(T x)
        {
            if constexpr (sizeof(T) == 4)
            {
                return x * float32_of(DEGREES_PER_RADIAN_FLOAT32);
            }
            else
            {
                return x * float64_of(DEGREES_PER_RADIAN_FLOAT64);
            }
        }

        // A function of `math_operands(function)` operands, on a scalar: the second and third are read only by the
        // functions that take them.
        template <math_float T>
        T math_scalar(math_function_t function, T first, T second, T third)
        {
            switch (function)
            {
            case math_function_t::floor:
                return math_floor(first);
            case math_function_t::ceil:
                return math_ceil(first);
            case math_function_t::trunc:
                return math_trunc(first);
            case math_function_t::round:
                return math_round(first);
            case math_function_t::sqrt:
                return math_sqrt(first);
            case math_function_t::fract:
                return math_fract(first);
            case math_function_t::sign:
                return math_sign(first);
            case math_function_t::radians:
                return math_radians(first);
            case math_function_t::degrees:
                return math_degrees(first);
            case math_function_t::mod:
                return math_mod(first, second);
            case math_function_t::step:
                return math_step(first, second);
            case math_function_t::mix:
                return math_mix(first, second, third);
            case math_function_t::smoothstep:
                return math_smoothstep(first, second, third);
            case math_function_t::sin:
            case math_function_t::cos:
            case math_function_t::tan:
            case math_function_t::asin:
            case math_function_t::acos:
            case math_function_t::atan:
            case math_function_t::exp:
            case math_function_t::exp2:
            case math_function_t::log:
            case math_function_t::log2:
            case math_function_t::log10:
            case math_function_t::atan2:
            case math_function_t::pow:
                if constexpr (sizeof(T) == 4)
                {
                    bool decided = false;
                    return function == math_function_t::atan2 ? math_atan2_float32(first, second)
                                                              : (function == math_function_t::pow ? math_pow_float32(first, second) : math_float32(function, first, &decided));
                }
                else
                {
                    return function == math_function_t::atan2 ? math_atan2_float64(first, second)
                                                              : (function == math_function_t::pow ? math_pow_float64(first, second) : math_float64(function, first));
                }
            }
            return first;
        }

        // ---- the functions on a float vector, quaternion or matrix's components -------------------------------------

        // A function on each of `count` float32 components, in order, its operands memory as core/vectors.h's: each
        // source read whole before the result is written (08 R11), so the result may be a source. A scalar operand that
        // stands for a vector (21's shapes: `mix`'s t, `step`'s edge, `smoothstep`'s bounds, `mod`'s y) is made a
        // vector of its value by the caller first, as `vector_clamp`'s bounds are.
        inline void math_vector(math_function_t function, uint32_t count, const void *first, const void *second, const void *third, void *result)
        {
            PYCO_SCRIPT_ASSERT(count <= VECTOR_COMPONENTS_MAXIMUM, "a vector's components fit the largest");
            float32_t a[VECTOR_COMPONENTS_MAXIMUM];
            float32_t b[VECTOR_COMPONENTS_MAXIMUM] = {};
            float32_t c[VECTOR_COMPONENTS_MAXIMUM] = {};
            uint32_t operands = math_operands(function);
            memcpy(a, first, count * sizeof(float32_t));
            if (operands >= 2)
            {
                memcpy(b, second, count * sizeof(float32_t));
            }
            if (operands >= 3)
            {
                memcpy(c, third, count * sizeof(float32_t));
            }
            for (uint32_t component = 0; component < count; component++)
            {
                a[component] = math_scalar(function, a[component], b[component], c[component]);
            }
            memcpy(result, a, count * sizeof(float32_t));
        }

        // `a.x * b.x + a.y * b.y`, and the further components, each product rounded, summed left to right: of N
        // components, and below of a count known only as it runs.
        template <uint32_t N>
        float32_t vector_dot(const void *first, const void *second)
        {
            float32_t a[N];
            float32_t b[N];
            memcpy(a, first, sizeof(a));
            memcpy(b, second, sizeof(b));
            float32_t sum = a[0] * b[0];
            for (uint32_t component = 1; component < N; component++)
            {
                float32_t product = a[component] * b[component];
                sum = sum + product;
            }
            return sum;
        }

        // `sqrt(dot(v, v))`, with no scaling against overflow.
        template <uint32_t N>
        float32_t vector_length(const void *vector)
        {
            return math_sqrt(vector_dot<N>(vector, vector));
        }

        // `length(a - b)`, each difference rounded.
        template <uint32_t N>
        float32_t vector_distance(const void *first, const void *second)
        {
            float32_t a[N];
            float32_t b[N];
            memcpy(a, first, sizeof(a));
            memcpy(b, second, sizeof(b));
            for (uint32_t component = 0; component < N; component++)
            {
                a[component] = a[component] - b[component];
            }
            return vector_length<N>(a);
        }

        // `v / length(v)`, component by component, and `v` itself when `length(v)` is zero, an underflowed `dot`
        // included.
        template <uint32_t N>
        void vector_normalize(const void *vector, void *result)
        {
            float32_t v[N];
            memcpy(v, vector, sizeof(v));
            const float32_t length = vector_length<N>(v);
            if (length != 0.0f)
            {
                for (uint32_t component = 0; component < N; component++)
                {
                    v[component] = v[component] / length;
                }
            }
            memcpy(result, v, sizeof(v));
        }

        // A count of 1 is `vector_dot`'s alone, a sum of one product.
        inline float32_t vector_dot(uint32_t count, const void *first, const void *second)
        {
            PYCO_SCRIPT_ASSERT(count >= 1 && count <= 4, "a vector or a quaternion");
            return count == 1 ? vector_dot<1>(first, second) : count == 2 ? vector_dot<2>(first, second) : count == 3 ? vector_dot<3>(first, second) : vector_dot<4>(first, second);
        }

        inline float32_t vector_length(uint32_t count, const void *vector)
        {
            return math_sqrt(vector_dot(count, vector, vector));
        }

        inline float32_t vector_distance(uint32_t count, const void *first, const void *second)
        {
            PYCO_SCRIPT_ASSERT(count >= 2 && count <= 4, "a vector or a quaternion");
            return count == 2 ? vector_distance<2>(first, second) : count == 3 ? vector_distance<3>(first, second) : vector_distance<4>(first, second);
        }

        inline void vector_normalize(uint32_t count, const void *vector, void *result)
        {
            PYCO_SCRIPT_ASSERT(count >= 2 && count <= 4, "a vector or a quaternion");
            if (count == 2)
            {
                vector_normalize<2>(vector, result);
            }
            else if (count == 3)
            {
                vector_normalize<3>(vector, result);
            }
            else
            {
                vector_normalize<4>(vector, result);
            }
        }

        // 15's `cross(a, b)`, `_cross`'s order.
        inline void vector_cross(const void *first, const void *second, void *result)
        {
            float32_t a[3];
            float32_t b[3];
            float32_t made[3];
            memcpy(a, first, sizeof(a));
            memcpy(b, second, sizeof(b));
            _cross(a, b, made);
            memcpy(result, made, sizeof(made));
        }

        // ---- the matrices' and quaternions' functions (21, 09-4, Q13) -----------------------------------------------

        // 21's functions on `mat3`, `mat4` and `quat`, each its written formula on float32 components: every `+`,
        // `-`, `*` and `/` rounded alone (core/scalars.h's, as vectors.h's products), every sum left to right, in the
        // order 21 writes. Operands are memory, a matrix its columns and a `quat` `x y z w`, each read whole before the
        // result is written (08's R11). A singular matrix's inverse is infinities and NaN, as float operations give;
        // nothing traps.
        enum class matrix_function_t : uint8_t
        {
            transpose3 = 0,     // a `mat3`, a `mat3`
            transpose4,         // a `mat4`, a `mat4`
            determinant3,       // a `mat3`, a `float`
            determinant4,       // a `mat4`, a `float`
            inverse3,           // a `mat3`, a `mat3`
            inverse4,           // a `mat4`, a `mat4`
            inverse_quaternion, // a `quat`, a `quat`
            translation,        // a `vec3`, a `mat4`
            scaling,            // a `vec3`, a `mat4`
            rotation3,          // a `quat`, a `mat3`
            rotation4,          // a `quat`, a `mat4`
            quat_axis_angle,    // a `vec3` and a `float`, a `quat`
            conjugate,          // a `quat`, a `quat`
            slerp,              // two `quat`s and a `float`, a `quat`
        };
        constexpr uint32_t MATRIX_FUNCTION_COUNT = static_cast<uint32_t>(matrix_function_t::slerp) + 1;

        // A function's components: its result's (1 for a determinant), its first operand's and its second's (0 for
        // none), and whether it takes a scalar last (`quat_axis_angle`'s angle, `slerp`'s t).
        constexpr uint32_t matrix_result_count(matrix_function_t function)
        {
            switch (function)
            {
            case matrix_function_t::transpose3:
            case matrix_function_t::inverse3:
            case matrix_function_t::rotation3:
                return 9;
            case matrix_function_t::transpose4:
            case matrix_function_t::inverse4:
            case matrix_function_t::translation:
            case matrix_function_t::scaling:
            case matrix_function_t::rotation4:
                return 16;
            case matrix_function_t::determinant3:
            case matrix_function_t::determinant4:
                return 1;
            default:
                return 4;
            }
        }

        constexpr uint32_t matrix_first_count(matrix_function_t function)
        {
            switch (function)
            {
            case matrix_function_t::transpose3:
            case matrix_function_t::determinant3:
            case matrix_function_t::inverse3:
                return 9;
            case matrix_function_t::transpose4:
            case matrix_function_t::determinant4:
            case matrix_function_t::inverse4:
                return 16;
            case matrix_function_t::translation:
            case matrix_function_t::scaling:
            case matrix_function_t::quat_axis_angle:
                return 3;
            default:
                return 4;
            }
        }

        constexpr uint32_t matrix_second_count(matrix_function_t function)
        {
            return function == matrix_function_t::slerp ? 4 : 0;
        }

        constexpr bool matrix_takes_scalar(matrix_function_t function)
        {
            return function == matrix_function_t::quat_axis_angle || function == matrix_function_t::slerp;
        }

        // Rows and columns exchanged.
        template <uint32_t N>
        void matrix_transpose(const void *matrix, void *result)
        {
            float32_t m[N * N];
            float32_t made[N * N];
            memcpy(m, matrix, sizeof(m));
            for (uint32_t column = 0; column < N; column++)
            {
                for (uint32_t row = 0; row < N; row++)
                {
                    made[column * N + row] = m[row * N + column];
                }
            }
            memcpy(result, made, sizeof(made));
        }

        // A `mat3`'s determinant from its columns a, b and c, each three floats: 21's expansion along column 0,
        // `a.x * (b.y * c.z - c.y * b.z) - a.y * (b.x * c.z - c.x * b.z) + a.z * (b.x * c.y - c.x * b.y)`.
        inline float32_t _determinant3(const float32_t *a, const float32_t *b, const float32_t *c)
        {
            float32_t first = _product(a[0], _difference(_product(b[1], c[2]), _product(c[1], b[2])));
            float32_t second = _product(a[1], _difference(_product(b[0], c[2]), _product(c[0], b[2])));
            float32_t third = _product(a[2], _difference(_product(b[0], c[1]), _product(c[0], b[1])));
            return _sum(_difference(first, second), third);
        }

        // The `mat3` rule on three of a `mat4`'s columns, each with its component `removed` taken out and the others
        // kept in order.
        inline float32_t _minor4(const float32_t *m, uint32_t first, uint32_t second, uint32_t third, uint32_t removed)
        {
            const uint32_t columns[3] = {first, second, third};
            float32_t kept[3][3];
            for (uint32_t which = 0; which < 3; which++)
            {
                uint32_t at = 0;
                for (uint32_t component = 0; component < 4; component++)
                {
                    if (component != removed)
                    {
                        kept[which][at++] = m[columns[which] * 4 + component];
                    }
                }
            }
            return _determinant3(kept[0], kept[1], kept[2]);
        }

        // 21's `determinant`: a `mat3`'s by the expansion above; a `mat4`'s
        // `a.x * m0 - a.y * m1 + a.z * m2 - a.w * m3`, summed left to right, `mi` the `mat3` rule on the columns b, c
        // and d without component i.
        template <uint32_t N>
        float32_t matrix_determinant(const void *matrix)
        {
            float32_t m[N * N];
            memcpy(m, matrix, sizeof(m));
            if constexpr (N == 3)
            {
                return _determinant3(m, m + 3, m + 6);
            }
            else
            {
                float32_t sum = _product(m[0], _minor4(m, 1, 2, 3, 0));
                sum = _difference(sum, _product(m[1], _minor4(m, 1, 2, 3, 1)));
                sum = _sum(sum, _product(m[2], _minor4(m, 1, 2, 3, 2)));
                return _difference(sum, _product(m[3], _minor4(m, 1, 2, 3, 3)));
            }
        }

        // 21's `inverse` of a matrix, with `r = 1.0 / determinant(m)`. A `mat3`'s rows are `cross(b, c) * r`,
        // `cross(c, a) * r` and `cross(a, b) * r`, column j's component i row i's component j. A `mat4`'s column j's
        // component i is `cofactor(i, j) * r`: the `mat3` rule on the three columns other than column i, in column
        // order, each without component j, negated when i + j is odd; the sixteen in index order, i then j.
        template <uint32_t N>
        void matrix_inverse(const void *matrix, void *result)
        {
            float32_t m[N * N];
            memcpy(m, matrix, sizeof(m));
            float32_t r = 0.0f;
            PYCO_SCRIPT_UNUSED(divide(1.0f, matrix_determinant<N>(m), &r));
            float32_t made[N * N];
            if constexpr (N == 3)
            {
                float32_t rows[3][3];
                _cross(m + 3, m + 6, rows[0]);
                _cross(m + 6, m, rows[1]);
                _cross(m, m + 3, rows[2]);
                for (uint32_t i = 0; i < 3; i++)
                {
                    for (uint32_t j = 0; j < 3; j++)
                    {
                        made[j * 3 + i] = _product(rows[i][j], r);
                    }
                }
            }
            else
            {
                for (uint32_t i = 0; i < 4; i++)
                {
                    uint32_t others[3];
                    uint32_t at = 0;
                    for (uint32_t column = 0; column < 4; column++)
                    {
                        if (column != i)
                        {
                            others[at++] = column;
                        }
                    }
                    for (uint32_t j = 0; j < 4; j++)
                    {
                        float32_t cofactor = _minor4(m, others[0], others[1], others[2], j);
                        cofactor = (i + j) % 2 == 1 ? -cofactor : cofactor;
                        made[j * 4 + i] = _product(cofactor, r);
                    }
                }
            }
            memcpy(result, made, sizeof(made));
        }

        // 21's `conjugate`: `quat(-q.x, -q.y, -q.z, q.w)`.
        inline void quaternion_conjugate(const void *quaternion, void *result)
        {
            float32_t q[4];
            memcpy(q, quaternion, sizeof(q));
            float32_t made[4] = {-q[0], -q[1], -q[2], q[3]};
            memcpy(result, made, sizeof(made));
        }

        // A `quat`'s `inverse`: `conjugate(q) * (1.0 / dot(q, q))`, the reciprocal rounded first.
        inline void quaternion_inverse(const void *quaternion, void *result)
        {
            float32_t q[4];
            memcpy(q, quaternion, sizeof(q));
            float32_t r = 0.0f;
            PYCO_SCRIPT_UNUSED(divide(1.0f, vector_dot(4, q, q), &r));
            float32_t made[4] = {_product(-q[0], r), _product(-q[1], r), _product(-q[2], r), _product(q[3], r)};
            memcpy(result, made, sizeof(made));
        }

        // `translation(v)`: the `mat4` identity with v in column 3's xyz; `scaling(v)`: v.x, v.y, v.z and 1.0 on the
        // diagonal. Copies, so nothing rounds.
        inline void matrix_translation(const void *vector, void *result)
        {
            float32_t v[3];
            memcpy(v, vector, sizeof(v));
            float32_t made[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, v[0], v[1], v[2], 1.0f};
            memcpy(result, made, sizeof(made));
        }

        inline void matrix_scaling(const void *vector, void *result)
        {
            float32_t v[3];
            memcpy(v, vector, sizeof(v));
            float32_t made[16] = {v[0], 0.0f, 0.0f, 0.0f, 0.0f, v[1], 0.0f, 0.0f, 0.0f, 0.0f, v[2], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
            memcpy(result, made, sizeof(made));
        }

        // `1.0 - 2.0 * (p * p + q * q)` and `2.0 * (p * q + s * t)` or `2.0 * (p * q - s * t)`, 21's rotation terms.
        inline float32_t _diagonal(float32_t p, float32_t q)
        {
            return _difference(1.0f, _product(2.0f, _sum(_product(p, p), _product(q, q))));
        }

        inline float32_t _off_diagonal(float32_t p, float32_t q, float32_t s, float32_t t, bool add)
        {
            float32_t first = _product(p, q);
            float32_t second = _product(s, t);
            return _product(2.0f, add ? _sum(first, second) : _difference(first, second));
        }

        // 21's `rotation3` and `rotation`: the columns `vec3(1 - 2(y² + z²), 2(xy + wz), 2(xz - wy))`,
        // `vec3(2(xy - wz), 1 - 2(x² + z²), 2(yz + wx))` and `vec3(2(xz + wy), 2(yz - wx), 1 - 2(x² + y²))`, each
        // product and sum as 21 writes it; a `mat4` adds the identity's fourth row and column.
        template <uint32_t N>
        void matrix_rotation(const void *quaternion, void *result)
        {
            float32_t q[4];
            memcpy(q, quaternion, sizeof(q));
            float32_t x = q[0];
            float32_t y = q[1];
            float32_t z = q[2];
            float32_t w = q[3];
            const float32_t columns[3][3] = {
                {_diagonal(y, z), _off_diagonal(x, y, w, z, true), _off_diagonal(x, z, w, y, false)},
                {_off_diagonal(x, y, w, z, false), _diagonal(x, z), _off_diagonal(y, z, w, x, true)},
                {_off_diagonal(x, z, w, y, true), _off_diagonal(y, z, w, x, false), _diagonal(x, y)},
            };
            float32_t made[N * N];
            for (uint32_t column = 0; column < N; column++)
            {
                for (uint32_t row = 0; row < N; row++)
                {
                    made[column * N + row] = column < 3 && row < 3 ? columns[column][row] : (column == row ? 1.0f : 0.0f);
                }
            }
            memcpy(result, made, sizeof(made));
        }

        // 21's `quat_axis_angle(axis, angle)`: `quat(n.x * s, n.y * s, n.z * s, cos(angle * 0.5))`, with
        // `n = normalize(axis)` and `s = sin(angle * 0.5)`, sin and cos float32's correctly rounded ones.
        inline void quaternion_axis_angle(const void *axis, float32_t angle, void *result)
        {
            float32_t n[3];
            vector_normalize(3, axis, n);
            float32_t half = _product(angle, 0.5f);
            bool decided = false;
            float32_t s = math_float32(math_function_t::sin, half, &decided);
            float32_t c = math_float32(math_function_t::cos, half, &decided);
            float32_t made[4] = {_product(n[0], s), _product(n[1], s), _product(n[2], s), c};
            memcpy(result, made, sizeof(made));
        }

        // `slerp`'s threshold, 0.9995 rounded to float32 (0x3f7fdf3b, 0.99949998).
        constexpr uint32_t SLERP_THRESHOLD_FLOAT32 = 0x3f7fdf3bu;

        // 21's `slerp(a, b, t)`, the shorter path: `d = dot(a, b)`; when `d < 0.0`, `b` becomes `b * -1.0` and `d`
        // `-d`. When `d > 0.9995`, `normalize(mix(a, b, t))`. Otherwise, with `angle = acos(d)`,
        // `share = sin(angle * t) / sin(angle)` and `rest = cos(angle * t) - d * share`, `a * rest + b * share`. A NaN
        // `d` fails both comparisons, so acos's NaN makes every component NaN.
        inline void quaternion_slerp(const void *first, const void *second, float32_t t, void *result)
        {
            float32_t a[4];
            float32_t b[4];
            memcpy(a, first, sizeof(a));
            memcpy(b, second, sizeof(b));
            float32_t d = vector_dot(4, a, b);
            if (d < 0.0f)
            {
                for (uint32_t index = 0; index < 4; index++)
                {
                    b[index] = _product(b[index], -1.0f);
                }
                d = -d;
            }
            float32_t made[4];
            if (d > float32_of(SLERP_THRESHOLD_FLOAT32))
            {
                for (uint32_t index = 0; index < 4; index++)
                {
                    made[index] = math_mix(a[index], b[index], t);
                }
                vector_normalize(4, made, made);
            }
            else
            {
                bool decided = false;
                float32_t angle = math_float32(math_function_t::acos, d, &decided);
                float32_t share = 0.0f;
                PYCO_SCRIPT_UNUSED(divide(math_float32(math_function_t::sin, _product(angle, t), &decided), math_float32(math_function_t::sin, angle, &decided), &share));
                float32_t rest = _difference(math_float32(math_function_t::cos, _product(angle, t), &decided), _product(d, share));
                for (uint32_t index = 0; index < 4; index++)
                {
                    made[index] = _sum(_product(a[index], rest), _product(b[index], share));
                }
            }
            memcpy(result, made, sizeof(made));
        }

        // A function by its code, on memory: `first` its first operand, `second` slerp's second (else unread), `scalar`
        // the angle or t (else unread); `result` gets matrix_result_count(function) floats, a determinant's one.
        inline void matrix_math(matrix_function_t function, const void *first, const void *second, float32_t scalar, void *result)
        {
            switch (function)
            {
            case matrix_function_t::transpose3:
                matrix_transpose<3>(first, result);
                return;
            case matrix_function_t::transpose4:
                matrix_transpose<4>(first, result);
                return;
            case matrix_function_t::determinant3:
            {
                float32_t made = matrix_determinant<3>(first);
                memcpy(result, &made, sizeof(made));
                return;
            }
            case matrix_function_t::determinant4:
            {
                float32_t made = matrix_determinant<4>(first);
                memcpy(result, &made, sizeof(made));
                return;
            }
            case matrix_function_t::inverse3:
                matrix_inverse<3>(first, result);
                return;
            case matrix_function_t::inverse4:
                matrix_inverse<4>(first, result);
                return;
            case matrix_function_t::inverse_quaternion:
                quaternion_inverse(first, result);
                return;
            case matrix_function_t::translation:
                matrix_translation(first, result);
                return;
            case matrix_function_t::scaling:
                matrix_scaling(first, result);
                return;
            case matrix_function_t::rotation3:
                matrix_rotation<3>(first, result);
                return;
            case matrix_function_t::rotation4:
                matrix_rotation<4>(first, result);
                return;
            case matrix_function_t::quat_axis_angle:
                quaternion_axis_angle(first, scalar, result);
                return;
            case matrix_function_t::conjugate:
                quaternion_conjugate(first, result);
                return;
            case matrix_function_t::slerp:
                quaternion_slerp(first, second, scalar, result);
                return;
            }
        }

        // matrix_math on float32 components' canonical bits (evaluate.h), for the evaluator and the IR's interpreter.
        inline void evaluate_matrix(matrix_function_t function, const uint64_t *first, const uint64_t *second, uint64_t scalar, uint64_t *result)
        {
            float32_t a[16] = {};
            float32_t b[4] = {};
            float32_t made[16] = {};
            for (uint32_t index = 0; index < matrix_first_count(function); index++)
            {
                a[index] = from_bits<float32_t>(first[index]);
            }
            for (uint32_t index = 0; index < matrix_second_count(function); index++)
            {
                b[index] = from_bits<float32_t>(second[index]);
            }
            matrix_math(function, a, b, matrix_takes_scalar(function) ? from_bits<float32_t>(scalar) : 0.0f, made);
            for (uint32_t index = 0; index < matrix_result_count(function); index++)
            {
                result[index] = to_bits(made[index]);
            }
        }

        // ---- the integer functions (21, 09 R5, R14) -----------------------------------------------------------------

        // 03's truncated pair, `q = a / b` and `r = a % b`, each trapping as its operator does: division_by_zero
        // first, then integer_overflow for the smallest signed value by -1 from the quotient alone.
        enum class integer_division_t : uint8_t
        {
            div_floor = 0,
            mod_floor,
            div_euclid,
            mod_euclid,
        };

        // `first + second`, or `first - second`, modulo 2^w, through the unsigned type.
        template <scalar_type T>
        T _wrapping(T first, T second, bool add)
        {
            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
            unsigned_t left = static_cast<unsigned_t>(first);
            unsigned_t right = static_cast<unsigned_t>(second);
            return static_cast<T>(static_cast<unsigned_t>(add ? left + right : left - right));
        }

        // The fix-ups in wrapping arithmetic, which can't overflow: `q - 1` and `q + 1` only where `|b| >= 2` or `r` is
        // nonzero; `r + b` where `r` and `b` differ in sign; `r - b` for a negative `b`, which at the smallest `b` is
        // `a + 2^(w-1)` for `a` in (min, 0) and fits, where `r + |b|` would not.
        template <scalar_type T>
        scalar_trap_t integer_division(integer_division_t function, T a, T b, T *result)
        {
            using traits = scalar_traits_t<T>;
            static_assert(traits::is_integer, "the integer functions take integers");
            bool quotient = function == integer_division_t::div_floor || function == integer_division_t::div_euclid;
            T q = 0;
            T r = 0;
            scalar_trap_t trap = quotient ? divide(a, b, &q) : remainder(a, b, &r);
            if (trap != scalar_trap_t::none)
            {
                return trap;
            }
            if (quotient)
            {
                PYCO_SCRIPT_UNUSED(remainder(a, b, &r));
            }
            if constexpr (!traits::is_signed)
            {
                *result = quotient ? q : r;
                return scalar_trap_t::none;
            }
            else
            {
                switch (function)
                {
                case integer_division_t::div_floor:
                    *result = (r != 0 && ((r < 0) != (b < 0))) ? _wrapping(q, T(1), false) : q;
                    break;
                case integer_division_t::mod_floor:
                    *result = (r != 0 && ((r < 0) != (b < 0))) ? _wrapping(r, b, true) : r;
                    break;
                case integer_division_t::div_euclid:
                    *result = r < 0 ? _wrapping(q, T(1), b < 0) : q;
                    break;
                case integer_division_t::mod_euclid:
                    *result = r < 0 ? _wrapping(r, b, b > 0) : r;
                    break;
                }
                return scalar_trap_t::none;
            }
        }
    } // namespace core
} // namespace pyco_script
