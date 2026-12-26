# 15 Vectors and matrices

The vector, quaternion and matrix types are part of the language, not of a host, so the VM gives them instructions of
their own and shader targets map them directly. Their layout is the host's usual one, so a host's own math types cross
the boundary with no copy ([20](20-the-host.md#host-layouts)).

## Types

| Type | Components | Size, alignment (bytes) |
|---|---|---|
| `vec2`, `vec3`, `vec4` | 2, 3, 4 floats | 8, 12, 16; 4 |
| `ivec2`, `ivec3`, `ivec4` | 2, 3, 4 `int`s | 8, 12, 16; 4 |
| `quat` | 4 floats, `x y z w` | 16; 4 |
| `mat3` | 3 columns of `vec3` | 36; 4 |
| `mat4` | 4 columns of `vec4` | 64; 4 |

The layout is C's `float[n]` or `int32_t[n]` (matrices column by column), which is how GLM and most engines lay out
their types. The old engine's scripting language's `color3` and `color4` are not separate types: colors are vectors in
every shader language, and every vector names its components both `x y z w` and `r g b a`. A script that wants colors
kept apart from positions declares `color :: distinct vec4` ([16](16-type-definitions.md)). Unknown spellings such as
`Vector3`, `float3` and `Quaternion` are E0315, with a fix to the Pyco Script name.

## Construction

- **Components:** `vec3(1.0, 0.0, 0.0)`, `ivec2(3, 4)`, `quat(x, y, z, w)` in lane order.
- **One value for every component:** `vec3(0.5)`, a vector's alone: `quat(0.5)` and `mat3(2.0)` are E1504.
- **From smaller vectors and scalars,** in order: `vec4(position.xyz, 1.0)`. Too many or too few components is an
  error (E1504). The rule is a `quat`'s too, `quat(axis, w)` and `quat(v)` of a `vec4` among its forms. A `quat` or a
  matrix is no argument of a vector's constructor (E0310, its note `q.xyzw`).
- **From another vector type of the same length,** component by component with the scalar conversion rules
  ([03](03-scalars-and-operators.md#conversions)): `vec3(cell)` from an `ivec3`; `ivec3(position)` truncates each
  component toward zero and traps with `conversion_out_of_range` exactly as `int(x)` does.
- **Named components:** `vec3 { .y = 1.0 }`. The components not named take the default value's: zero for vectors, and
  the identity's for `quat` and the matrices, so `quat { .x = 0.5 }` has `w` 1 and `mat3 { .c0 = ... }` keeps the
  identity's other columns.
- **Default values:** `vec3{}` is zero; `quat{}`, `mat3{}` and `mat4{}` are the identity, a valid value.
- **Matrices from columns:** `mat4(column0, column1, column2, column3)`, `mat3(column0, column1, column2)`, each a
  `vec` of the matrix's size (E0506 otherwise). A matrix is also made from one of its own type, and from the other
  size: `mat3(m4)` is `m4`'s upper left, each of its first three columns' `xyz`, and `mat4(m3)` is `m3`'s columns,
  each with a fourth component 0.0, and a fourth column `vec4(0.0, 0.0, 0.0, 1.0)`. Both copy components, so nothing
  in them rounds.
- Literals of constants are constant expressions: `UP :: vec3(0.0, 1.0, 0.0)`.

## Components and swizzles

- `v.x`, `v.y`, `v.z`, `v.w` (or `v.r`, `v.g`, `v.b`, `v.a`) read and write one component. A component the type does not
  have is an error (E1503). A `quat`'s components are `x y z w` alone: a quaternion is no color, so `q.r` is E1503.
- **Swizzles** read two to four components as a vector, in any order and with repeats: `v.xy`, `v.zyx`, `v.xxxx`,
  `color.rgb`. A swizzle may be assigned when it names no component twice: `v.xy = vec2(1.0, 2.0)`; a repeated name in a
  write is an error (E1501). Mixing the two sets of names in one swizzle (`v.xg`) is an error (E1502).
- A matrix's columns are `m.c0`, `m.c1`, `m.c2` (and `m.c3` for `mat4`), each a vector that can be read and written.
  `c3` of a `mat3` is E1503, and a component's letter on a matrix is E0604.

## Operators

- **Vectors:** `+ - * /` component by component between two vectors of one type; `*` and `/` between a vector and a
  scalar of its component type, on either side; unary `-`; `==` and `!=`, true when every component is equal. Integer
  vectors also have `%`, in every shape `/` has: between two integer vectors of one type, and between one and a
  scalar of its component type on either side. Each component's remainder is `int`'s
  ([03](03-scalars-and-operators.md#integers)): it has the sign of the dividend, and the least value `% -1` is 0.
  Integer vectors trap with `integer_overflow` and `division_by_zero` per component, as `int` does. Operands of
  different types are an error (E0301).
- **Quaternions:** `+` and `-` between quaternions, `*` with a float on either side, `/` by one, and unary `-`, each
  component by component; `q * r` is the Hamilton product; `q * v` rotates a `vec3`.
- **Matrices:** `+` and `-` between two matrices of one size, `*` with a float on either side, `/` by one, and unary
  `-`, each component by component; `a * b` between two matrices of one size; `m * v` with a vector of the matrix's
  size. `v * m` is an error (E0301): GLSL reads the vector as a row, so it means `transpose(m) * v`, and the error's
  note says to write `m * v` or `math.transpose(m) * v`.
- **`==` and `!=`** compare a quaternion and a matrix component by component, as a float vector does.
- **Compound assignment** follows each row whose result is its left operand's type: `v op= w`, `v *= s`, `q *= r`,
  `m *= m`, `m *= s`. `m *= v` and `q *= v` are an error (E0301), since each gives a vector.
- **The codes.** An operator with no row for its left operand's type, or a unary operator's operand, is E0302 (`%` on
  a float vector, a quaternion or a matrix, the bit operators, `<` and its kin). One with rows of which none takes the
  pair is E0301 (`v + 1.0`, `vec3 + vec4`, `f / q`, `q * vec4`).
- **Order of operations.** Every result is defined to the bit (the language promises the same results on every
  machine), so each operation's order is fixed:
  - `cross(a, b)` is `vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)`.
  - `q * v` is `v + q.w * t + cross(q.xyz, t)` with `t = 2.0 * cross(q.xyz, v)`.
  - `q * r` is `quat(q.w * r.x + q.x * r.w + q.y * r.z - q.z * r.y, q.w * r.y - q.x * r.z + q.y * r.w + q.z * r.x,
    q.w * r.z + q.x * r.y - q.y * r.x + q.z * r.w, q.w * r.w - q.x * r.x - q.y * r.y - q.z * r.z)`.
  - `m * v` is `m.c0 * v.x + m.c1 * v.y + m.c2 * v.z` (`+ m.c3 * v.w` for `mat4`), summed left to right; column `i`
    of `a * b` is `a * b.ci`.
  - Each `+`, `-` and `*` rounds on its own, left to right, as everywhere ([03](03-scalars-and-operators.md#floats)).
- **`min`, `max`, `clamp` and `abs`** ([03](03-scalars-and-operators.md#built-in-functions)) work component by
  component on vectors of one type. `min`, `max` and `clamp` also accept a scalar of the component type in place of
  any vector argument and apply it to every component, as shader languages do: `clamp(color, 0.0, 1.0)`.
- **Everything else is in the `math` module** ([21](21-math.md)), with the names shader languages use, each working on
  every vector type: `dot`, `cross`, `length`, `distance`, `normalize`, `mix`, `floor`, `ceil`, `sqrt`, `step`,
  `smoothstep`, `transpose`, `inverse`, `determinant`, `quat_axis_angle`, and the translation, scaling and rotation
  builders. `look_at` and `perspective` are not in this version, since hosts disagree on their conventions. Old Pyco
  Script Script's `dot3`, `length2`, `normalize4` and their kin are the one generic name each, and its `quat_mul` and
  `quat_rotate` are the `*` above.

```pyco
main :: function() (vec3, float, vec2, vec4, ivec2) {
    position := vec3(1.0, 2.0, 3.0)
    velocity := vec3(0.5)
    position += velocity * 2.0
    color := vec4(position.xyz, 1.0)
    cell := ivec2(3, 4)
    return position, position.y, color.rg, vec4(color.bgr, color.a), cell * 2
}
# expect: vec3(2.0, 3.0, 4.0), 3.0, vec2(2.0, 3.0), vec4(4.0, 3.0, 2.0, 1.0), ivec2(6, 8)
```

```pyco
main :: function() (vec3, vec4, quat, vec3, ivec2) {
    turn := quat(0.0, 0.0, 1.0, 0.0)
    moved := mat4{} * vec4(1.0, 2.0, 3.0, 1.0)
    spot := vec3(1.5, -0.5, 2.0)
    spot.xz = vec2(0.0, 1.0)
    return turn * vec3(1.0, 0.0, 0.0), moved, quat{}, clamp(spot, 0.0, 1.0), ivec2(vec2(1.7, -2.7))
}
# expect: vec3(-1.0, 0.0, 0.0), vec4(1.0, 2.0, 3.0, 1.0), quat(0.0, 0.0, 0.0, 1.0), vec3(0.0, 0.0, 1.0), ivec2(1, -2)
```

```pyco
main :: function() (quat, mat3, vec2) {
    return quat { .x = 0.5 }, mat3 { .c0 = vec3(2.0, 0.0, 0.0) }, max(vec2(-1.0, 3.0), 0.0)
}
# expect: quat(0.5, 0.0, 0.0, 1.0), mat3(vec3(2.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0)), vec2(0.0, 3.0)
```

What a literal leaves out is the identity's also when a value it gives is known only as it runs:

```pyco
tilted :: function(amount float) (quat, mat3) {
    return quat { .x = amount }, mat3 { .c1 = vec3(0.0, amount, 0.0) }
}

main :: function() (quat, mat3) {
    return tilted(0.5)
}
# expect: quat(0.5, 0.0, 0.0, 1.0), mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 0.5, 0.0), vec3(0.0, 0.0, 1.0))
```

```pyco
main :: function() quat {
    q := quat{}
    q.xy = vec2(9.0, 8.0)
    q.zw += vec2(1.0, 2.0)
    return q
}
# expect: quat(9.0, 8.0, 1.0, 3.0)
```

```pyco
main :: function() ivec2 {
    far := vec2(3000000000.0, 0.0)
    return ivec2(far)   # expect trap conversion_out_of_range
}
```

```pyco
main :: function() vec3 {
    position := vec3(1.0, 2.0, 3.0)
    position.xx = vec2(1.0, 2.0)   # expect error E1501 at "xx"
    return position
}
```

```pyco
main :: function() vec2 {
    color := vec4(1.0)
    return color.xg   # expect error E1502 at "xg"
}
```

```pyco
main :: function() float {
    flat := vec2(1.0, 2.0)
    return flat.z   # expect error E1503 at "z"
}
```

```pyco
main :: function() vec3 {
    return vec3(1.0, 2.0)   # expect error E1504 at "vec3(1.0, 2.0)"
}
```

```pyco
main :: function() mat3 {
    m := mat3{}
    m *= vec3(1.0)   # expect error E0301 at "m *= vec3(1.0)"
    return m
}
```

```pyco
main :: function() Vector3 {   # expect error E0315 at "Vector3"
    return vec3(1.0)
}
```
