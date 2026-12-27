# 03 Scalars and operators

The scalar types are `bool`, the integer types and the float types. This chapter defines each, the untyped constants
that literals are, the conversions between types, every operator, the scalar built-in functions, and how a scalar is
formatted as text. **Every operation here is defined for every input**: it gives the stated result, the same on every
machine and at every optimization level, or it traps with a named trap.

## Types

### bool

`bool` has two values, `true` and `false`. Its operators are `==`, `!=`, `&&`, `||` and `!`; nothing else, and no
other type, is a truth value.

### Integer types

| Type | Bits | Smallest | Largest |
|---|---|---|---|
| `int8` | 8 | -128 | 127 |
| `int16` | 16 | -32768 | 32767 |
| `int32`, also written `int` | 32 | -2147483648 | 2147483647 |
| `int64` | 64 | -9223372036854775808 | 9223372036854775807 |
| `uint8` | 8 | 0 | 255 |
| `uint16` | 16 | 0 | 65535 |
| `uint32` | 32 | 0 | 4294967295 |
| `uint64` | 64 | 0 | 18446744073709551615 |

Signed integers are two's complement. `int` and `int32` are two names for one type, and diagnostics write it `int`.
Integer types never mix: an operation on two different integer types is an error until one side is converted, and no
operation widens or narrows by itself.

### Float types

| Type | Format | Precision | Largest finite |
|---|---|---|---|
| `float32`, also written `float` | IEEE 754 binary32 | 24 bits (about 7 decimal digits) | 3.4028235e+38 |
| `float64` | IEEE 754 binary64 | 53 bits (about 16 decimal digits) | 1.7976931348623157e+308 |

`float` and `float32` are two names for one type, and diagnostics write it `float`. A float holds finite values, both
zeros (`0.0` and `-0.0`), both infinities and NaN.

### Type names

The types above are the scalar type names; `string`, the vector and matrix types and the types a module defines are
the others. A name in a type's place that is none of them is an error (E0315). Its fix names the Pyco Script type for
the spellings other languages use: `uint` and `unsigned` become `uint32`, `double` becomes `float64`, `long` becomes
`int64`, `short` becomes `int16`, `i32`, `u8`, `f32`, `f64` and their kin become `int32`, `uint8`, `float32` and
`float64`, and `Vector3`, `Vec3`, `float3` and `Quaternion` and their kin become `vec3` and `quat`
([15](15-vectors-and-matrices.md)).

```pyco
half :: function(count uint) int {   # expect error E0315 at "uint"
    return 1
}

main :: function() int {
    return half(4)
}
```

## Untyped constants

A literal has no type of its own. It is an **untyped constant**: an integer constant (an integer or character literal)
or a float constant (a float literal). An expression of untyped constants alone is an untyped constant too, computed as
stated under [constant expressions](#constant-expressions); an operation on two integer constants is integer
arithmetic, and an operation with a float constant on either side is float arithmetic.

An untyped constant takes its type from where it is used:

- **Beside a typed operand**, it takes that operand's type: in `small + 5`, with `small` a `uint8`, the `5` is a
  `uint8`.
- **As an argument, a returned value or an assigned value**, it takes the type of the parameter, the result or the
  variable.
- **In a conversion** `T(constant)` it takes the type `T` directly: `float64(0.1)` is the float64 nearest to 0.1, not a
  float32 widened.
- **As the left operand of a shift whose count is not constant**, it takes the type it would take if the shift were
  replaced by its left operand alone.
- **As an arm of a ternary or of a `match` whose arms are all untyped**, it takes the type it would take in the whole
  expression's place ([below](#constants-that-wait-for-a-type)).
- **Where nothing gives it a type**, as in `count := 5`, it takes its default type: `int` for an integer constant,
  `float` for a float constant.

Where it takes the type without a conversion, it must be representable in that type (a conversion follows its own
rules, [below](#conversions)):

- An integer constant in an integer type must be within the type's range, and in a float type must be exactly
  representable. Otherwise it is an error (E0304).
- A float constant in an integer type is an error (E0305), even when its value is whole: `2.0` is never an `int`.
- A float constant in a float type is rounded once, correctly, to nearest with ties to even. If it rounds to an
  infinity it is an error (E0304).

```pyco
main :: function() (uint8, float, int) {
    small := uint8(250)
    ratio := 0.5
    return small + 5, ratio * 2, 7 / 2
}
# expect: 255, 1.0, 3
```

```pyco
main :: function() int {
    population := 3_000_000_000   # expect error E0304 at "3_000_000_000"
    return population
}
```

```pyco
main :: function() int {
    return 2.5   # expect error E0305 at "2.5"
}
```

### Constants that wait for a type

*Pending user review (plans/007-boundary, AQ685, AQ686).* An expression of untyped constants can have no single value,
when a condition or a count is known only as the program runs. It then **waits**: it takes its type wherever an untyped
constant does, and each constant in it takes that type as if it stood there itself. These wait:

- a ternary or a `match` whose arms are all untyped constants or wait;
- an untyped constant shifted by a count that is not constant;
- an operation on one of these and untyped constants, or on two of these;
- an array or a map literal whose elements, or keys and values, are all untyped constants or wait
  ([09](09-arrays-and-maps.md#types-and-literals)).

So in `speed * (if left then -1 else 1)`, with `speed` a `float`, both arms are `float`s, and in `small + (1 << n)`,
with `small` a `uint8`, the `1` is a `uint8`. The rules above hold at each constant: `small + (if left then -4 else 5)`
is an error at the `-4` (E0304).

- **Its kind** is a constant expression's: float where a float constant is in it, else integer. Two that wait with
  nothing else to give them a type take the default type of the two together, `float` where either is one.
- **An operation on two integers is integer arithmetic,** whatever type they are given. Of integers that wait, `/`,
  `%`, a shift, `&`, `|`, `^` and `~` can't be computed in a float type, so where a `float` is expected each is an error
  (E0302): write a constant as a float (`7.0`), or convert the result. `+`, `-` and `*` give one value either way.
- **A conversion reaches the arms:** `int(if left then 2.75 else 1.5)` is `if left then int(2.75) else int(1.5)`. An
  operation that waits is computed in the conversion's type where that is of its own kind, and else in its default
  type, then converted: `float((if left then 7 else 3) / 2)` is 3.0 or 1.0. A distinct type's conversion gives it the
  base's type ([16](16-type-definitions.md#distinct-types)).
- **A shift's count that waits** is an `int`, or of the left operand's type where that is a distinct type or a type
  parameter.

```pyco
direction :: function(speed float, left bool) float {
    return speed * (if left then -1 else 1)
}

flag :: function(flags uint8, n int) uint8 {
    return flags | (1 << n)
}

main :: function() (float, float, uint8, float, int) {
    odd := 7 > 3
    halved := float((if odd then 7 else 3) / 2)
    return direction(2.5, true), direction(2.5, false), flag(1, 3), halved, int(if odd then 2.75 else 1.5)
}
# expect: -2.5, 2.5, 9, 3.0, 2
```

```pyco
half :: function(more bool) float {
    return (if more then 7 else 3) / 2   # expect error E0302 at "(if more then 7 else 3) / 2"
}

main :: function() int {
    return int(half(true))
}
```

## Conversions

A type name called with one value, `T(x)`, converts `x` to the scalar type `T`. Every conversion is defined for every
input: it gives the exact value, rounds as stated, or traps. **Nothing saturates or wraps silently.** A conversion's
target is a scalar type, an enum (07) or a distinct type (16): `string`, an optional, a result or an array, named
directly or through an alias, is no conversion's target (E0310).

| From | To | Result |
|---|---|---|
| any type | the same type | The value itself |
| integer | integer | The same value; traps with `conversion_out_of_range` if the target can't hold it |
| float | integer | The value truncated toward zero; traps with `conversion_out_of_range` if that is outside the target's range, or if the value is NaN or an infinity |
| integer | float | The nearest float, ties to even; never traps (above 2^24, float32 holds only some integers) |
| `float32` | `float64` | The same value |
| `float64` | `float32` | The nearest float32, ties to even; beyond float32's range, an infinity of the same sign |
| `bool` | integer or float | 1 for `true`, 0 for `false` |
| integer or float | `bool` | Not a conversion: an error (E0310) whose fix writes `x != 0` |

A conversion of a constant is computed at compile time by exactly the rules of this table, so it gives what the same
conversion gives when it runs: `int(2.75)` is 2 and `float(16_777_217)` is 16777216.0. Where the conversion would
trap, it is an error (E0304) instead. An untyped constant converted to a type takes that type directly, so
`float64(0.1)` is the float64 nearest to 0.1, not a float32 widened, and an untyped float constant converted to an
integer type truncates the constant's exact value, with no float type in between: `int(2147483647.0)` is 2147483647,
while `int(float(2147483647))` is an error, because `float(2147483647)` rounds to 2^31. Only a float literal, a
constant that names one, and their negation have an exact value. Any other untyped float constant is computed in its
default type, `float`, since float constant arithmetic is always done in some type
([constant expressions](#constant-expressions)), and that value is truncated: `int(16777217.0)` is 16777217, while
`int(16777217.0 * 1.0)` is 16777216, since `16777217.0` is a `float` in the product. A conversion takes exactly one
argument (E0505).

```pyco
EXACT :: 16777217.0

main :: function() (int, int, int) {
    return int(EXACT), int(-EXACT), int(EXACT * 1.0)
}
# expect: 16777217, -16777217, 16777216
```

### Deliberate conversions

Where a conversion must not trap, one of these says what to do instead. Each takes its target type as a type argument
([14](14-generics.md#type-arguments)), and given a constant argument each is a constant expression.

| Function | From, to | Result |
|---|---|---|
| `checked_convert[T](x)` | Any conversion `T(x)` | `T(x)` as a `?T`, and `none` where `T(x)` would trap |
| `saturating_convert[T](x)` | An integer or a float to an integer type, or `float64` to `float32` | The value clamped to `T.MINIMUM` to `T.MAXIMUM`, a float first truncated toward zero; NaN gives 0 |
| `wrapping_convert[T](x)` | An integer type to another | The low bits: the value modulo `2^width`, read as two's complement, the conversion counterpart of `wrapping_add` |
| `bit_cast[T](x)` | Between two scalar types of one size (`float32`, `int32`, `uint32`; `float64`, `int64`, `uint64`; `int8`, `uint8`; `int16`, `uint16`) | The same bits read as `T`; a NaN gives the canonical quiet NaN's bits, so NaN bits stay unobservable |

A deliberate conversion between types it does not cover is an error (E0310), and a `bit_cast` between types of different
sizes, or of a type that is not a scalar (an enum's is E0310), is an error (E0318). An untyped constant given to
`bit_cast` takes its default type first, so `bit_cast[uint32](1.0)` reads a `float`'s bits. An untyped float constant
given to `saturating_convert` or `checked_convert` follows `T(x)`'s rule: a literal and its negation keep their exact
value, and anything else is a `float` first. The vector forms of these functions are not in this version.

```pyco
main :: function() (int, int, float, int, uint8) {
    ratio := 2.75
    negative := -2.75
    big := 16_777_217
    flag := true
    small := 200
    return int(ratio), int(negative), float(big), int(flag), uint8(small)
}
# expect: 2, -2, 16777216.0, 1, 200
```

```pyco
main :: function() int {
    return int(2147483647.0)
}
# expect: 2147483647
```

```pyco
main :: function() int {
    return int(float(2147483647))   # expect error E0304 at "int(float(2147483647))"
}
```

```pyco
main :: function() uint8 {
    value := 300
    return uint8(value)   # expect trap conversion_out_of_range
}
```

```pyco
main :: function() int {
    zero := 0.0
    return int(zero / zero)   # expect trap conversion_out_of_range
}
```

```pyco
main :: function() bool {
    count := 3
    return bool(count)   # expect error E0310 at "bool(count)"
}
```

## Operators

### Precedence

Pyco Script's precedence is a partial order rather than one table. The familiar levels are kept, and the combinations
whose meaning C-family languages disagree on, or that C gets wrong, need parentheses:

1. **Unary** `-` `!` `~` bind tightest, and so do `await` ([23](23-coroutines.md#awaiting-in-place)) and `try`
   ([08](08-optionals-and-results.md#passing-a-failure-up)). `-x * y` is `(-x) * y`, and `try f(x) + 1` is
   `(try f(x)) + 1`.
2. **Multiplication** `*` `/` `%`, left to right.
3. **Addition** `+` `-`, left to right.
4. **Bitwise** `&`, `|`, `^`, and **shifts** `<<`, `>>`. Each of `&`, `|` and `^` chains with itself, left to right
   (`a | b | c`). Their operands are unary expressions: mixing two different operators of this group, chaining shifts
   (`a << b << c`), or mixing any of them with arithmetic (`a + b << 2`, `x << n + 1`, `mask & a * b`) needs
   parentheses.
5. **Fallback** `??` ([08](08-optionals-and-results.md#getting-the-value-out)), chaining with itself to the right
   (`a ?? b ?? c` is `a ?? (b ?? c)`). It binds below everything above it and above the comparisons, so
   `lookup(key) ?? 0 > limit` is `(lookup(key) ?? 0) > limit`, and `count ?? 0 + 1` is `count ?? (0 + 1)`.
6. **Comparison** `==` `!=` `<` `<=` `>` `>=`, and `is` with a pattern ([07](07-enums-and-match.md#is)), one level,
   non-associative. Bitwise expressions bind above it, so `flags & MASK == 0` means `(flags & MASK) == 0` (in C it
   means `flags & (MASK == 0)`).
7. **Logic** `&&` and `||`. Each chains with itself; mixing them needs parentheses.
8. **The ternary** `if c then a else b` binds loosest ([04](04-statements.md#the-ternary)). Its arms extend as far right
   as they can, and a ternary used as an operand is written in parentheses.

```grammar
expression    = ternary | logic .
logic         = comparison { "&&" comparison } | comparison { "||" comparison } .
comparison    = fallback [ comparison_operator fallback | "is" pattern { "|" pattern } ] .
fallback      = operand [ "??" fallback ] .
operand       = arithmetic | bitwise | shift .
arithmetic    = term { ( "+" | "-" ) term } .
term          = unary { ( "*" | "/" | "%" ) unary } .
bitwise       = unary { "&" unary } | unary { "|" unary } | unary { "^" unary } .
shift         = unary ( "<<" | ">>" ) unary .
unary         = ( "-" | "!" | "~" ) unary | await_expression | try_expression | postfix .
postfix       = primary { selector | index | type_arguments | arguments } .
primary       = literal | name | "this" | "(" expression ")" | struct_literal | array_literal | map_literal
                | inline_function | match | start_expression .
comparison_operator = "==" | "!=" | "<" | "<=" | ">" | ">=" .
```

- A combination that needs parentheses is an error (E0312) at the operator that may not follow; its `machine` fix adds
  the parentheses C would read, so the meaning is the familiar one, now visible.
- A chain of comparisons such as `low < value < high` is an error (E0311), with a fix to `low < value && value < high`.
  The fix repeats each middle operand, so it is `machine` only when no middle operand holds a call, `await` or
  `async`; otherwise it would run twice, and the fix is `manual`.
- `--` is the decrement token, so a doubled minus is written with a space or parentheses: `- -x`.

```pyco
main :: function() bool {
    ready := true
    armed := false
    forced := true
    return ready && armed || forced   # expect error E0312 at "||"
}
```

```pyco
main :: function() int {
    flags := 0b0110
    bit := 0b1000
    return flags & 0b0010 | bit   # expect error E0312 at "|"
}
```

```pyco
main :: function() bool {
    low := 1
    value := 2
    high := 3
    return low < value < high   # expect error E0311 at "<" (2)
}
```

```pyco
next_value :: function() int {
    return 2
}

main :: function() bool {
    return 1 < next_value() < 3   # expect error E0311 at "<" (2)
}
```

### Operand types

The operands of a binary operator have one type (an untyped constant adapts to the other operand). Two different
types are an error (E0301) whose label names each operand's type, signed against unsigned included: there is no
"usual arithmetic conversion". A shift is the one exception: its count may be any integer type. An operator applied
to a type it is not defined for is an error (E0302), and where the author probably meant something else, the note
says what: `!count` on an integer suggests `count == 0`, and `^` on floats explains that `^` is exclusive or and points
to `math.pow`. A value used where another type is required (an assignment, a returned value) is an error (E0316).

```pyco
main :: function() int64 {
    count := 3
    total := int64(10)
    return total + count   # expect error E0301 at "total + count"
}
```

```pyco
main :: function() bool {
    count := 3
    return !count   # expect error E0302 at "!count"
}
```

```pyco
main :: function() int {
    count := 3
    ratio := 0.5
    count = ratio   # expect error E0316 at "ratio"
    return count
}
```

## Arithmetic

### Integers

- **`+`, `-`, `*`** give the exact result, and **trap with `integer_overflow`** when it does not fit the operands' type,
  signed and unsigned alike: with `count` a `uint32` holding 0, `count - 1` traps, it does not wrap. Wrapping arithmetic
  is spelled with `wrapping_add` and its kin ([built-in functions](#built-in-functions)); `checked_add` gives the result
  as an optional, and `saturating_add` clamps it to the type's range.
- **Unary `-`** negates; negating the smallest value of a signed type traps with `integer_overflow`. Unary `-` on an
  unsigned type is an error (E0303), because it could only give 0 or trap; the fix offers `0 - x` or `wrapping_neg(x)`.
- **`/`** truncates toward zero. **`%`** gives the remainder with the sign of the dividend, so that
  `a == (a / b) * b + a % b` for every `a` and every nonzero `b`.
- **Division or remainder by zero traps with `division_by_zero`.** A divisor that is a constant zero is an error
  (E0306), in any expression. A divisor with a call in it, a method's such as `length()` among them, is no constant
  outside the places that require one ([18](18-compile-time-evaluation.md#constant-expressions)), so it traps when it
  is zero.
- **The smallest signed value divided by -1 traps with `integer_overflow`**, because the result does not fit. The
  remainder of that division is 0, which does fit, so it does not trap.

```pyco
main :: function() (int, int, int, int) {
    seven := 7
    minimum := -2147483648
    return -seven / 2, -seven % 2, seven % -2, minimum % -1
}
# expect: -3, -1, 1, 0
```

```pyco
main :: function() int {
    big := 2147483647
    return big + 1   # expect trap integer_overflow
}
```

```pyco
main :: function() int {
    minimum := -2147483648
    return minimum / -1   # expect trap integer_overflow
}
```

```pyco
main :: function() int {
    zero := 0
    return 7 / zero   # expect trap division_by_zero
}
```

```pyco
main :: function() int {
    zero := 0
    _ = 7 / zero   # expect trap division_by_zero
    return 1
}
```

```pyco
main :: function() int {
    count := 7
    return count / 0   # expect error E0306 at "0"
}
```

```pyco
main :: function() int {
    return 7 / ("abc".length() - 3)   # expect trap division_by_zero
}
```

```pyco
main :: function() uint32 {
    value := uint32(5)
    return -value   # expect error E0303 at "-value"
}
```

### Floats

Float arithmetic is IEEE 754: `+`, `-`, `*` and `/` give the exact result rounded to nearest, ties to even, in the
operands' type; unary `-` flips the sign. **Floats never trap.** Division by zero gives an infinity, or NaN for
`0.0 / 0.0`; operations on NaN give NaN.

- **`%`** on floats is the truncated remainder, C's `fmod`: exact, with the sign of the dividend. `x % 0.0` and
  `inf % y` are NaN, and `x % inf` is `x` for finite `x`.
- **One environment.** Arithmetic always rounds to nearest, ties to even, and keeps denormal values (it never flushes
  them to zero). This holds whatever floating-point environment the host has set: each entry runs in Pyco Script's own
  ([20](20-the-host.md#the-float-environment)).
- **Each operation rounds on its own.** No operation is fused with another (no fused multiply-add), reassociated, or
  carried out at a wider precision, at any optimization level. A program therefore gives the same float results on
  every machine.
- **NaN bits are never observable.** Formatting writes every NaN as `nan`, and any operation that exposes a float's
  bits gives the canonical quiet NaN, `0x7FC00000` for `float32` and `0x7FF8000000000000` for `float64`. That is
  why results stay identical across machines that produce different NaN bits.

```pyco
main :: function() string {
    a := 0.1
    b := 0.2
    c := float64(0.1)
    d := float64(0.2)
    zero := 0.0
    return "{a + b} {c + d} {1.0 / zero} {-1.0 / zero} {zero / zero} {-7.5 % 2.0}"
}
# expect: "0.3 0.30000000000000004 inf -inf nan -1.5"
```

`**` is not an operator in Pyco Script; it is an error (E0314) that points to `math.pow`.

```pyco
main :: function() int {
    base := 3
    return base ** 2   # expect error E0314 at "**"
}
```

## Bitwise operators and shifts

- **`&`, `|`, `^`** are and, or and exclusive or on the bits of two values of one integer type; signed values are
  operated on as their two's complement bits. **`~`** inverts every bit.
- **`<<` and `>>`** shift the left operand, of any integer type, by a count of any integer type; the result has the
  left operand's type.
  - A count outside `0` to `width - 1` (negative, or at least the type's width in bits) **traps with
    `shift_out_of_range`**. A constant count out of range is an error (E0307).
  - `<<` discards the bits shifted out, the sign bit included, and never traps on the value: `int(1) << 31` is
    `-2147483648`.
  - `>>` is arithmetic on signed types (it copies the sign bit in) and logical on unsigned types (it shifts zeros in).
  - On untyped constants, shifts are exact (`1 << 100` is 2^100), and a negative count is an error (E0307).

```pyco
FLAG_VISIBLE :: 0b0001
FLAG_SOLID :: 0b0100

main :: function() (bool, int, int, int, int, uint32) {
    flags := FLAG_VISIBLE | FLAG_SOLID
    negative := -16
    pattern := uint32(0xF000_0000)
    return flags & FLAG_SOLID == FLAG_SOLID, flags ^ 0b1111, ~flags, negative >> 2, int(1) << 31, pattern >> 28
}
# expect: true, 10, -6, -4, -2147483648, 15
```

```pyco
main :: function() int {
    count := 32
    return 1 << count   # expect trap shift_out_of_range
}
```

```pyco
main :: function() int {
    value := 1
    return value << 32   # expect error E0307 at "32"
}
```

## Comparisons

`==`, `!=`, `<`, `<=`, `>` and `>=` compare two values of one type and give a `bool`. They are defined on every integer
and float type, and `==` and `!=` on `bool`. Operands of different types are an error (E0301), and a constant outside
the other operand's range is an error (E0304) rather than a comparison that is always false.

Floats compare as IEEE 754 says: NaN is unordered, so every comparison with NaN is `false` except `!=`, which is `true`;
`-0.0 == 0.0`; and the infinities are the smallest and largest values.

Two untyped constants compared give no type to each other. Two integer constants compare exactly, as their arithmetic
is exact, so `BIG > 0` is `true` for `BIG :: 1 << 100`. With a float constant on either side, both are computed in the
default type, `float`, as the expression would run: `0.1 + 0.2 == 0.3` is `true`, because it compares `float`s. Where
either waits for a type ([above](#constants-that-wait-for-a-type)), both take the default type of the two together.

```pyco
BIG :: 1 << 100

main :: function() (bool, bool, bool) {
    return BIG > 0, 0.1 + 0.2 == 0.3, float64(0.1) + float64(0.2) == float64(0.3)
}
# expect: true, true, false
```

```pyco
main :: function() (bool, bool, bool, bool) {
    zero := 0.0
    nan := zero / zero
    return nan == nan, nan != nan, -zero == zero, nan < 1.0
}
# expect: false, true, true, false
```

## Logic

`&&` and `||` take two `bool` operands and evaluate left to right: the right operand runs only when the left one does
not decide the result. `!` negates a `bool`. Nothing else is a truth value: an integer is not true when nonzero
(E0302 here, E0401 as a condition), and the fixes write the comparison.

`and`, `or` and `not` are reserved words, and using one as an operator is an error (E0313) with a `machine` fix to
`&&`, `||` or `!`. The fix keeps what the words mean in the languages that have them, writing the parentheses Pyco
Script's order then needs: `not` applies to everything up to the next `and` or `or`, so `not count == 0` becomes
`!(count == 0)`, and `and` binds above `or`, so `a or b and c` becomes `a || (b && c)`. In a type, `or` is no
operator but joins a result type, `level or load_error` ([08](08-optionals-and-results.md#results)).

```pyco
main :: function() (bool, bool) {
    count := 0
    guarded := count != 0 && 10 / count > 1 # the division never runs
    either := count == 0 || 10 / count > 1
    return guarded, either
}
# expect: false, true
```

```pyco
main :: function() bool {
    ready := true
    armed := true
    return ready and armed   # expect error E0313 at "and"
}
```

```pyco
main :: function() bool {
    count := 0
    return not count == 0   # expect error E0313 at "not"
}
```

## Constant expressions

An expression made only of constants (literals, `::` constants, and the operators, conversions and universe
functions of this chapter applied to them) is a constant expression, wherever it appears, and is computed at compile
time:

- Integer constant arithmetic is exact, with every intermediate magnitude below `2^128` (beyond that is E9902); only
  the final value has to fit the type it takes (E0304). Typed operands, as in `int8(100) + int8(100)`, compute in
  their type, and a result that does not fit is an error (E0308).
- Float constant arithmetic is computed in the type the result takes, with the IEEE operations of this chapter in source
  order, so a folded constant is bit-identical to the same expression run. An operation in a constant expression whose
  operands are finite and whose result is an infinity or NaN is an error (E0309), a conversion of a typed `float64`
  constant to `float32` beyond its range included. An operation that carries an infinity or NaN it was given is not,
  and neither is naming `float.INFINITY` or `float.NAN` ([limits](#limits)), so `NO_LIMIT :: float.INFINITY` and
  `NO_FLOOR :: -float.INFINITY` are constants. An untyped constant that rounds to an infinity in the type it takes is
  E0304, as stated above. A float division by a constant zero in an expression that is not constant is not an error:
  it gives an infinity or NaN when it runs.
- A constant divisor of zero (E0306) and a constant shift count out of range (E0307) are errors, as stated above.
- **An untyped float constant is computed in each type its uses give it,** and one that nothing uses in its default
  type, `float`, so its errors are found either way. An error of the computation (E0306, E0307, E0309, E9902) is
  reported once, at its operation, however many types give it. So is an operand that does not fit the type the
  computation takes (E0304), at the operand, such as the integer in `16777217 * 1.0` computed as a `float`, with a
  label at the use that gave the type. A constant's own value that does not fit the type it takes (E0304) is
  reported at the use that gives the type, and for a constant that nothing uses, at its expression.

```pyco
NO_FLOOR :: -float.INFINITY
STILL_INFINITE :: float.INFINITY + 1.0
LARGE :: 1e300 # used only as a float64, so never computed as a float

main :: function() (float, float, float64) {
    return NO_FLOOR, STILL_INFINITE, LARGE
}
# expect: -inf, inf, 1e+300
```

```pyco
HUGE :: float64(1e300)
SMALLER :: float(HUGE)   # expect error E0309 at "float(HUGE)"

main :: function() int {
    return 1
}
```

```pyco
LARGE :: 1e300

main :: function() (float64, float) {
    return LARGE, LARGE   # expect error E0304 at "LARGE" (2)
}
```

```pyco
UNUSED :: 1e40   # expect error E0304 at "1e40"

main :: function() int {
    return 1
}
```

```pyco
ODD :: 16777217 * 1.0   # expect error E0304 at "16777217"

main :: function() float {
    return ODD
}
```

**An expression that involves a local or a parameter is not a constant expression**, even when an optimizer could
compute it: it runs, and traps when it runs, at every optimization level, even when its value is discarded.
`return 2147483647 + 1` is a compile-time error, and the same addition through a local is a run-time trap:

```pyco
main :: function() int {
    return 2147483647 + 1   # expect error E0304 at "2147483647 + 1"
}
```

```pyco
SMALL :: int8(100)

main :: function() int8 {
    return SMALL + SMALL   # expect error E0308 at "SMALL + SMALL"
}
```

```pyco
INFINITE :: 1.0 / 0.0   # expect error E0309 at "1.0 / 0.0"

main :: function() int {
    return 1
}
```

## Built-in functions

These functions are in the universe scope. Each is defined for every input, and each, given constant arguments, is a
constant expression. Their arguments are checked like any call's (E0505, E0506); where a function takes several
values of "one type", untyped constants among them adapt to the typed ones, and if all are untyped the type is the
default of the kind (`float` if any is a float constant).

| Function | Arguments | Result |
|---|---|---|
| `min(a, b)`, `max(a, b)` | Two values of one integer or float type | The smaller or larger. On floats, IEEE 754-2019 `minimum` and `maximum`: NaN if either value is NaN, and `-0.0` counts as less than `0.0` |
| `clamp(value, low, high)` | Three values of one integer or float type | `min(max(value, low), high)`, for every input; when `low > high` that is `high` |
| `abs(x)` | One integer or float value | Its magnitude. The smallest value of a signed type traps with `integer_overflow`; an unsigned value is returned as it is; a float has its sign cleared, so `abs(-0.0)` is `0.0` |
| `wrapping_add(a, b)`, `wrapping_sub(a, b)`, `wrapping_mul(a, b)` | Two values of one integer type | The exact result reduced modulo `2^width` into the type, as two's complement hardware gives it |
| `wrapping_neg(a)` | One integer value | `wrapping_sub(0, a)`, for signed and unsigned types |
| `rotate_left(x, count)`, `rotate_right(x, count)` | A value of any integer type and a count of any integer type | `x`'s bits rotated by `count` modulo the width; a negative count rotates the other way. Never traps |
| `checked_add(a, b)`, `checked_sub(a, b)`, `checked_mul(a, b)`, `checked_neg(a)` | Values of one integer type | The exact result as a `?T`, and `none` where the operator would trap |
| `saturating_add(a, b)`, `saturating_sub(a, b)`, `saturating_mul(a, b)`, `saturating_neg(a)` | Values of one integer type | The exact result clamped to the type's range |

The `wrapping_*`, `checked_*` and `saturating_*` functions take integers; a float is E0302, and operands of two types
E0301.

`assert` is in the universe scope too ([04](04-statements.md#assert)). Everything else, from `sqrt` to the vector
functions, floored and Euclidean division among them, is in the `math` module ([21](21-math.md)).

```pyco
main :: function() (int, float, int, uint8, uint32) {
    health := -5
    return max(health, 0), min(2.5, 1.5), clamp(150, 0, 100), wrapping_add(uint8(250), 10), rotate_left(uint32(0x8000_0001), 1)
}
# expect: 0, 1.5, 100, 4, 3
```

```pyco
main :: function() (uint8, int8, uint32) {
    seed := uint32(2_654_435_769)
    return wrapping_neg(uint8(1)), wrapping_sub(int8(-128), 1), wrapping_mul(seed, 3)
}
# expect: 255, 127, 3668340011
```

```pyco
main :: function() (float, float, float, int) {
    zero := 0.0
    nan := zero / zero
    count := -7
    return min(nan, 1.0), max(-zero, zero), abs(-zero), abs(count)
}
# expect: nan, 0.0, 0.0, 7
```

```pyco
main :: function() int {
    minimum := -2147483648
    return abs(minimum)   # expect trap integer_overflow
}
```

```pyco
main :: function() (?int8, ?int8, int8, uint8, ?uint8, uint8, int8, uint32) {
    big := int8(100)
    return checked_add(big, 27), checked_add(big, 28), saturating_add(big, 100), saturating_sub(uint8(3), 10),
        checked_convert[uint8](300), saturating_convert[uint8](-5), wrapping_convert[int8](200), bit_cast[uint32](1.0)
}
# expect: 127, none, 127, 0, none, 0, -56, 1065353216
```

```pyco
main :: function() (int, int, float, int32) {
    zero := 0.0
    huge := float64(1e300)
    return saturating_convert[int](zero / zero), saturating_convert[int](1e20), saturating_convert[float](huge), bit_cast[int32](zero / zero)
}
# expect: 0, 2147483647, 3.4028235e+38, 2143289344
```

```pyco
main :: function() uint64 {
    return bit_cast[uint64](1.0)   # expect error E0318 at "bit_cast[uint64](1.0)"
}
```

## Limits

Each scalar type names its limits as typed constants: `int8.MINIMUM`, `T.MAXIMUM`.

| Constant | Integer types | `float32` (`float`) and `float64` |
|---|---|---|
| `MINIMUM` | The smallest value | The most negative finite value, `-MAXIMUM` |
| `MAXIMUM` | The largest value | The largest finite value |
| `SMALLEST_NORMAL` | | The smallest positive normal value |
| `EPSILON` | | The difference between 1 and the next value |
| `INFINITY`, `NAN` | | Positive infinity, and the canonical quiet NaN |

A generic function reaches them through a type parameter constrained to `numeric` ([14](14-generics.md)). A name the
type does not have is an error (E0317); `MAX`, `MIN`, `max_value` and the other spellings of other languages get a fix
to `MAXIMUM` or `MINIMUM`. Unlike C's `FLT_MIN`, `float.MINIMUM` is the most negative value, not the smallest positive
one.

```pyco
NO_LIMIT :: float.INFINITY

main :: function() (int8, int8, uint16, float, float, float, bool) {
    return int8.MINIMUM, int8.MAXIMUM, uint16.MAXIMUM, float.MAXIMUM, float.EPSILON, NO_LIMIT, float.NAN != float.NAN
}
# expect: -128, 127, 65535, 3.4028235e+38, 1.1920929e-07, inf, true
```

```pyco
main :: function() int {
    return int.MAX   # expect error E0317 at "MAX"
}
```

## Formatting

Interpolation ([01](01-lexical.md#interpolation)) and the examples' `# expect:` lines write scalars as text the same
way on every machine, with Pyco Script's own formatter:

- **Integers** in decimal, with a `-` before a negative value and nothing else.
- **`bool`** as `true` or `false`.
- **A string** as its text, unchanged.
- **Floats**:
  1. NaN is `nan`, and the infinities are `inf` and `-inf`. Zero is `0.0` or `-0.0`.
  2. Otherwise, take the shortest digits `d1 d2 ... dn` (with `d1` not zero) and exponent `e` such that
     `d1.d2...dn × 10^e` converts back to exactly the same value of the float's own type (`float32` values use the
     shortest digits for `float32`). Where several such digit strings are shortest, take the one nearest the exact
     value, and of two equally near, the one whose last digit is even.
  3. If `-4 <= e < 16`, write the digits in positional notation, with at least one digit after the point: `0.0001`,
     `1.5`, `100.0`, `16777216.0`.
  4. Otherwise write `d1`, then `.` and the remaining digits if there are any, then `e`, the exponent's sign and at
     least two exponent digits: `1e-05`, `1.5e+16`, `3.4028235e+38`.
  5. A negative value is preceded by `-`.

  This is the text Python's `repr` gives for a `float64`, with the same rule applied to `float32`'s own shortest
  digits.

```pyco
main :: function() string {
    zero := 0.0
    return "{1.5} {100.0} {0.0001} {0.00001} {1e16} {-zero} {16777216.0} {float64(0.1)} {true} {-42}"
}
# expect: "1.5 100.0 0.0001 1e-05 1e+16 -0.0 16777216.0 0.1 true -42"
```
