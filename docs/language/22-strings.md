# 22 The `strings` module

`strings` is a built-in module, in every program, for what a string's own methods ([10](10-strings.md#strings)) don't
do: reading numbers from text, changing case, repeating, joining and padding, and moving between strings and bytes.
Every function is defined for every input, and each is constant-evaluable
([18](18-compile-time-evaluation.md#calls-at-compile-time)).

## Numbers from text

- **These read data, not source,** so they don't take a literal's restrictions ([01](01-lexical.md#integer-literals)).
  01 bans a leading zero because C reads `017` as octal and a reader of source can't tell which was meant; data such
  as dates, times and zero-padded counters has leading zeros, and these functions read no octal. Neither takes `_`,
  a prefix, spaces or a hex float: `_` groups digits for people reading source, and in data it is more likely a
  mistake than intent.
- **`parse_int[T](text)`** reads an integer of the integer type `T` and returns a `?T`. The text is an optional `+`
  or `-`, then one or more ASCII digits, leading zeros allowed. Anything else, the empty string and surrounding
  spaces included, gives `none`, and so does a value `T` can't hold. `trim()` first when the text may have spaces.
- **`parse_float[T](text)`** reads a `float32` or a `float64` and returns a `?T`. The text is an optional sign, then
  digits with an optional `.` and at least one digit on one side of it (`5`, `5.`, `.5`, `007.25`), then an optional
  exponent: `e` or `E`, an optional sign, and digits. Or it is `inf` or `nan`, as 03 writes them, after an optional
  sign. The value is correctly rounded to `T`, to nearest with ties to even, so one too large for `T` is an
  infinity. Anything else gives `none`.
- **Every value's text survives the round trip.** The text form of a float
  ([03](03-scalars-and-operators.md#formatting)) parses back to the same value, and an integer's to the same integer.
- `T` can't be inferred from a string, so it is always written: `parse_int[int]("42")`.

```pyco
import strings

main :: function() (?int, ?int, ?uint8, ?int, ?float, ?float64, ?float) {
    return strings.parse_int[int]("-42"), strings.parse_int[int]("007"), strings.parse_int[uint8]("300"),
        strings.parse_int[int](" 1"), strings.parse_float[float](".5"), strings.parse_float[float64]("1E-1"),
        strings.parse_float[float]("1_000.0")
}
# expect: -42, 7, none, none, 0.5, 0.1, none
```

```pyco
import strings

main :: function() (bool, float, ?int) {
    third := 1.0 / 3.0
    back := strings.parse_float[float]("{third}") ?? 0.0
    return back == third, back, strings.parse_int[int](strings.pad_left("7", 3, '0'))
}
# expect: true, 0.33333334, 7
```

## Case, repeating, joining and padding

| Function | Result |
|---|---|
| `to_upper(text)`, `to_lower(text)` | The text with the ASCII letters `a` to `z` and `A` to `Z` changed; every other byte stays as it is. Case outside ASCII depends on tables and language, and is not in this version |
| `repeat(text, count)` | `count` copies of `text`, `""` for 0. A negative `count` traps with `negative_count` |
| `join(parts, separator)` | The strings of `parts`, a `[]string`, with `separator` between each two; `""` for no parts |
| `pad_left(text, width, fill)`, `pad_right(text, width, fill)` | `text` with copies of the character `fill` before or after it until it has `width` characters (code points); `text` itself when it already has that many or more, which every text has when `width` is negative. `fill` is a character as an `int`, so it is written `' '`; one that is not a Unicode scalar value traps with `conversion_out_of_range`, whether or not any padding is needed |

```pyco
import strings

main :: function() (string, string, string, string, string, string) {
    return strings.to_upper("héllo, Pyco"), strings.to_lower("ÀB"), strings.repeat("ab", 3),
        strings.join(["a", "b", "c"], ", "), strings.pad_left("7", 3, '0'), strings.pad_right("né", 4, '.')
}
# expect: "HéLLO, PYCO", "Àb", "ababab", "a, b, c", "007", "né.."
```

```pyco
import strings

main :: function() string {
    count := -1
    return strings.repeat("ab", count)   # expect trap negative_count
}
```

```pyco
import strings

main :: function() string {
    fill := 0xD800
    return strings.pad_left("x", 3, fill)   # expect trap conversion_out_of_range
}
```

## Bytes

- **`from_bytes(bytes)`** makes a string from a `[]uint8`, and returns a `?string`: `none` when the bytes are not valid
  UTF-8, since a string always is ([10](10-strings.md#strings)).
- **`to_bytes(text)`** gives a string's bytes as a `[]uint8`.

```pyco
import strings

main :: function() (?string, ?string, []uint8) {
    return strings.from_bytes([uint8(104), uint8(105)]), strings.from_bytes([uint8(0xC3)]), strings.to_bytes("é")
}
# expect: "hi", none, [195, 169]
```
