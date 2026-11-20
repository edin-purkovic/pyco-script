# 21 The `math` module

`math` is a built-in module, in every program: `import math`, then `math.sqrt(x)`, or `import math { sqrt, dot }` for
the names alone ([17](17-modules.md#imports)). Like every operation in Pyco Script, each function is defined to the bit,
so a program gets the same results on every machine and at every optimization level. Each is also constant-evaluable,
with the same result at compile time ([18](18-compile-time-evaluation.md#calls-at-compile-time)). `min`, `max`, `clamp`
and `abs` are in the universe scope ([03](03-scalars-and-operators.md#built-in-functions)).

## How results are defined

- **Correctly rounded.** `sqrt` in both types, and `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `exp`, `exp2`, `log`,
  `log2` and `log10` in `float32`, give the exact mathematical result rounded to nearest, ties to even. Each is checked
  against an exact reference over every `float32` input.
- **Pyco Script's own algorithm.** `atan2` and `pow` in `float32`, and every transcendental in `float64`, are defined by
  the library's routine: a fixed algorithm of IEEE operations, with a written analysis bounding its error under one ulp
  over its whole domain, published with a file of inputs and result bits that a second implementation must reproduce:
  [21-math-results.txt](21-math-results.txt), each line a function, its inputs' bits and its result's.
  Their bits are the same on every machine and at every optimization level. A later version may replace a routine only
  with a correctly rounded one, so a result can move only toward the exact one, by its last bit. Pyco Script carries
  its own implementations of every function here, since C libraries disagree in the last bit.
- **Special values** follow IEEE 754-2019's recommended operations (section 9.2) in both kinds: `sin(inf)` is NaN,
  `log(0.0)` is `-inf`, `log(-1.0)` is NaN. `pow` follows C's Annex F, so `pow(x, 0.0)` is `1.0` for every `x`, NaN
  included, and `pow(1.0, y)` is `1.0`.
- **Everything else is defined by its formula** below, each operation rounding on its own, left to right, as
  [15](15-vectors-and-matrices.md#operators) does for the vector operators.
- **Shapes.** A function on floats takes `float32` or `float64`, and the vector types component by component where the
  table says so; the result has the argument's type. These are built-in functions that accept each listed type, as the
  universe's `min` does, not overloads ([05](05-functions.md#definitions)). The tables are the whole list:
  - **A scalar beside a vector** stands for a vector of its value only where shader languages allow it: `mix`'s third
    argument, `step`'s first, `smoothstep`'s first two, `mod`'s second and `pow`'s second. Elsewhere it is an error,
    `atan2(v, 1.0)` among them, and `mix` of quaternions takes a `float` third argument alone.
  - **Integer vectors** are taken by none of these functions, since each is written in floats: `dot(ivec3, ivec3)` is
    an error.
  - **A distinct type** is converted first, as for any library function ([16](16-type-definitions.md)):
    `math.normalize(vec3(p))`.
  - **An untyped constant** takes `float` where no argument is typed, since every shape of a float function is a
    float's: `math.sqrt(2)` is `math.sqrt(2.0)`. An integer variable is converted first, `math.sqrt(float(count))`. The
    integer functions' constants take `int`.

  An argument that fits no shape, given the arguments before it, is an error (E0506) whose note names the shapes; a
  wrong number of arguments is E0505.

## Constants

`math.PI`, `math.TAU` (2π) and `math.E` are untyped float constants, exact to more digits than `float64` holds, so each
is rounded once, to the type it takes at its use ([03](03-scalars-and-operators.md#untyped-constants)).

## Scalars and vectors

| Function | Takes | Definition |
|---|---|---|
| `floor(x)`, `ceil(x)`, `trunc(x)` | Floats, vectors | The integer value below, above, or toward zero; exact. A zero result has `x`'s sign, as IEEE's roundToIntegral gives: `ceil(-0.5)` is `-0.0` |
| `round(x)` | Floats, vectors | The nearest integer value, halves away from zero, as C's `round`; exact, a zero result with `x`'s sign |
| `fract(x)` | Floats, vectors | `x - floor(x)`, which can round to `1.0`: `fract(-1e-30)` is `1.0` |
| `sign(x)` | Floats, vectors | `1.0` above zero, `-1.0` below; a zero or a NaN is returned as it is |
| `mod(x, y)` | Floats, vectors | `x - y * floor(x / y)`, GLSL's: a nonzero result takes `y`'s sign, and a zero result is `0.0`. The subtraction rounds, so the result can equal `y` in magnitude (`mod(1e-30, -1.0)` is `-1.0`), and `mod(x, inf)` is NaN, unlike C's `fmod`. 03's `%` is C's truncated remainder |
| `step(edge, x)` | Floats, vectors | `0.0` where `x < edge`, else `1.0` |
| `smoothstep(low, high, x)` | Floats, vectors | `t * t * (3.0 - 2.0 * t)` with `t = clamp((x - low) / (high - low), 0.0, 1.0)`; when `low == high`, `step(low, x)` |
| `mix(a, b, t)` | Floats, vectors, quaternions | `a * (1.0 - t) + b * t`. For finite `a` and `b` it gives `a` at `t == 0.0` and `b` at `t == 1.0`, except that a zero end may come back with the other zero's sign; an infinite end gives NaN at the other end, since `inf * 0.0` is NaN |
| `dot(a, b)` | Vectors, quaternions | `a.x * b.x + a.y * b.y`, and the further components, summed left to right |
| `length(v)` | Vectors | `sqrt(dot(v, v))`, with no scaling against overflow |
| `distance(a, b)` | Vectors | `length(a - b)` |
| `normalize(v)` | Vectors, quaternions | `v / length(v)`, component by component, **and `v` itself when `length(v)` is zero**, so a zero vector stays zero rather than becoming NaN; that includes a vector so small that `dot(v, v)` underflows to zero |
| `cross(a, b)` | `vec3` | 15's definition |
| `radians(degrees)`, `degrees(radians)` | Floats, vectors | `x * (PI / 180.0)` and `x * (180.0 / PI)`, the constant rounded once to the argument's type |

```pyco
import math

main :: function() (float, float, vec3, vec3, float) {
    a := vec3(1.0, 2.0, 2.0)
    return math.dot(a, a), math.length(a), math.normalize(vec3(0.0)), math.normalize(vec3(3.0, 0.0, 4.0)), math.distance(vec2(1.0, 1.0), vec2(4.0, 5.0))
}
# expect: 9.0, 3.0, vec3(0.0, 0.0, 0.0), vec3(0.6, 0.0, 0.8), 5.0
```

```pyco
import math

main :: function() (float, vec2, float, float, float, float) {
    return math.mix(10.0, 20.0, 0.25), math.mix(vec2(0.0), vec2(4.0, 8.0), 0.5), math.smoothstep(0.0, 1.0, 0.5),
        math.smoothstep(2.0, 2.0, 1.0), math.smoothstep(2.0, 2.0, 2.0), math.step(1.0, 0.5)
}
# expect: 12.5, vec2(2.0, 4.0), 0.5, 0.0, 1.0, 0.0
```

```pyco
import math

main :: function() (float, float, float, float, float, float, float, float) {
    return math.floor(-1.5), math.ceil(-1.5), math.trunc(-1.5), math.round(2.5), math.round(-2.5), math.fract(-1.25),
        math.sign(-3.0), math.mod(-7.5, 2.0)
}
# expect: -2.0, -1.0, -1.0, 3.0, -3.0, 0.75, -1.0, 0.5
```

## Transcendental functions

| Function | Takes |
|---|---|
| `sqrt(x)` | Floats, vectors (IEEE's square root, which is correctly rounded) |
| `sin(x)`, `cos(x)`, `tan(x)`, `asin(x)`, `acos(x)`, `atan(x)` | Floats, vectors; angles in radians |
| `atan2(y, x)` | Floats, vectors: the angle of `(x, y)`, in `[-PI, PI]` |
| `exp(x)`, `exp2(x)`, `log(x)`, `log2(x)`, `log10(x)` | Floats, vectors |
| `pow(x, y)` | Floats, vectors. `**` is not an operator ([03](03-scalars-and-operators.md#floats)) |

A fused multiply-add is not in this version: Pyco Script never fuses operations on its own
([03](03-scalars-and-operators.md#floats)), and an explicit `fma` can be added later without changing any result.

```pyco
import math

main :: function() (float, float, float, float, float, float, float64) {
    return math.sqrt(2.0), math.sin(1.0), math.atan2(0.0, -1.0), math.pow(2.0, 10.0), math.log2(8.0), math.radians(180.0),
        math.sqrt(float64(2.0))
}
# expect: 1.4142135, 0.84147096, 3.1415927, 1024.0, 3.0, 3.1415927, 1.4142135623730951
```

```pyco
import math

main :: function() (float, float, float, float, float, float) {
    zero := 0.0
    nothing := zero / zero
    return math.pow(nothing, 0.0), math.pow(1.0, nothing), math.log(zero), math.log(-1.0), math.sin(1.0 / zero), math.sqrt(-4.0)
}
# expect: 1.0, 1.0, -inf, nan, nan, nan
```

## Integers

| Function | Takes | Definition |
|---|---|---|
| `div_floor(a, b)`, `mod_floor(a, b)` | Two values of one integer type | Division rounding toward negative infinity, and its remainder, which takes `b`'s sign: `a == div_floor(a, b) * b + mod_floor(a, b)` |
| `div_euclid(a, b)`, `mod_euclid(a, b)` | Two values of one integer type | Euclidean division and its remainder, which is never negative |

Each traps as 03's `/` and `%` do ([03](03-scalars-and-operators.md#integers)), only where the result does not fit or
`b` is zero:

- all four trap with `division_by_zero` when `b` is zero, and a divisor that is a constant zero is an error (E0306);
- `div_floor` and `div_euclid` of the smallest value by -1 trap with `integer_overflow`, since the quotient does not
  fit;
- `mod_floor` and `mod_euclid` of it give 0, as `%` does.

```pyco
import math

main :: function() (int, int, int, int, int, int) {
    return math.div_floor(-7, 2), math.mod_floor(-7, 2), math.mod_floor(7, -2), math.div_euclid(-7, -2),
        math.mod_euclid(-7, -2), math.mod_euclid(-7, 2)
}
# expect: -4, 1, -1, 4, 1, 1
```

```pyco
import math

main :: function() int {
    zero := 0
    return math.div_floor(5, zero)   # expect trap division_by_zero
}
```

## Matrices and quaternions

| Function | Takes | Definition |
|---|---|---|
| `transpose(m)` | `mat3`, `mat4` | Rows and columns exchanged |
| `determinant(m)` | `mat3`, `mat4` | The cofactor expansion along column 0, written out below |
| `inverse(m)` | `mat3`, `mat4`, `quat` | For a matrix, the adjugate times `r = 1.0 / determinant(m)`, written out below: a singular matrix gives infinities and NaN, as float operations do, never a trap. For a quaternion, `conjugate(q) * (1.0 / dot(q, q))` |
| `translation(v)` | `vec3` | The `mat4` identity with `v` in column 3's `xyz` |
| `scaling(v)` | `vec3` | The `mat4` with `v.x`, `v.y`, `v.z` and `1.0` on its diagonal |
| `rotation(q)`, `rotation3(q)` | `quat` | The `mat4` and the `mat3` rotating as `q * v` does, from the standard formula, written out below |
| `quat_axis_angle(axis, angle)` | `vec3`, float | `quat(n.x * s, n.y * s, n.z * s, cos(angle * 0.5))`, where `n = normalize(axis)` and `s = sin(angle * 0.5)` |
| `conjugate(q)` | `quat` | `quat(-q.x, -q.y, -q.z, q.w)` |
| `slerp(a, b, t)` | `quat`, `quat`, float | Below |

- **`determinant`** of a `mat3` with columns `a`, `b`, `c` is the expansion along column 0,
  `a.x * (b.y * c.z - c.y * b.z) - a.y * (b.x * c.z - c.x * b.z) + a.z * (b.x * c.y - c.x * b.y)`, summed left to
  right. Of a `mat4` with columns `a`, `b`, `c`, `d` it is
  `a.x * m0 - a.y * m1 + a.z * m2 - a.w * m3`, summed left to right, where `mi` is the determinant, by the `mat3` rule,
  of the columns `b`, `c`, `d` with their component `i` removed.
- **`inverse`** of a `mat3` with columns `a`, `b`, `c` has the rows `cross(b, c) * r`, `cross(c, a) * r` and
  `cross(a, b) * r`, with `cross` as 15 orders it and `r = 1.0 / determinant(m)`; its columns are those rows'
  components. Of a `mat4`, the component `i` of column `j` is `cofactor * r`, where the cofactor is the determinant, by
  the `mat3` rule, of the three columns other than column `i`, in column order and each with its component `j` removed,
  negated when `i + j` is odd.
- **`rotation`** of `q` has columns `vec3(1.0 - 2.0 * (q.y * q.y + q.z * q.z), 2.0 * (q.x * q.y + q.w * q.z),
  2.0 * (q.x * q.z - q.w * q.y))`, `vec3(2.0 * (q.x * q.y - q.w * q.z), 1.0 - 2.0 * (q.x * q.x + q.z * q.z),
  2.0 * (q.y * q.z + q.w * q.x))` and `vec3(2.0 * (q.x * q.z + q.w * q.y), 2.0 * (q.y * q.z - q.w * q.x),
  1.0 - 2.0 * (q.x * q.x + q.y * q.y))`, as a `mat3`, or with a fourth row and column of the identity's as a `mat4`.
- **`slerp(a, b, t)`** takes the shorter path. With `d = dot(a, b)`: when `d < 0.0`, `b` becomes `b * -1.0` and `d`
  becomes `-d`. Then, when `d > 0.9995`, the result is `normalize(mix(a, b, t))`. Otherwise, with
  `angle = acos(d)`, `share = sin(angle * t) / sin(angle)` and `rest = cos(angle * t) - d * share`, it is
  `a * rest + b * share`.
- **`look_at` and `perspective` are not in this version.** Each fixes conventions that hosts disagree on, such as a
  right- or left-handed space and a clip depth of 0 to 1 or -1 to 1. Any one choice would be silently wrong for half the
  hosts, as a mirrored or clipped image. A host provides its own, as host functions
  ([20](20-the-host.md#host-functions)).

```pyco
import math

main :: function() (float, vec4, mat3, quat, quat) {
    stretch := mat3(vec3(2.0, 0.0, 0.0), vec3(0.0, 3.0, 0.0), vec3(0.0, 0.0, 4.0))
    turn := math.quat_axis_angle(vec3(0.0, 0.0, 2.0), math.PI)
    return math.determinant(stretch), math.translation(vec3(1.0, 2.0, 3.0)) * vec4(0.0, 0.0, 0.0, 1.0),
        math.transpose(mat3 { .c0 = vec3(1.0, 2.0, 3.0) }), turn, math.slerp(quat{}, quat{}, 0.5)
}
# expect: 24.0, vec4(1.0, 2.0, 3.0, 1.0), mat3(vec3(1.0, 0.0, 0.0), vec3(2.0, 1.0, 0.0), vec3(3.0, 0.0, 1.0)), quat(0.0, 0.0, 1.0, -4.371139e-08), quat(0.0, 0.0, 0.0, 1.0)
```
