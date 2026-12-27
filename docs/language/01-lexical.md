# 01 Lexical structure

A module's source is a sequence of characters. This chapter says which characters may appear, how they group into
tokens, and how the end of a line ends a statement.

## Source text

- **Encoding.** Source is UTF-8. A byte sequence that is not valid UTF-8, anywhere in the file (comments and
  strings included), is an error (E0101). Each maximal run of invalid bytes is one error, and each of its bytes counts
  as one column. Invalid bytes touching an identifier are read as part of it, as a non-ASCII character is (below);
  where the compiler writes such a name itself, each of them is `\x` and its two hex digits.
- **Byte order mark.** A UTF-8 byte order mark (`EF BB BF`) at the very start of the file is ignored. Anywhere else,
  U+FEFF is an ordinary non-ASCII character.
- **NUL.** A NUL byte anywhere in the file is an error (E0102). A string that needs the character writes the escape
  `\0`.
- **Lines.** A line ends with a line feed or with a carriage return followed by a line feed, and a file may mix the
  two. A carriage return that is not followed by a line feed, the line ending of classic Mac OS files, is an error
  (E0103) whose fix replaces it with a line feed, and the compiler then reads it as a line ending.
- **Whitespace** is the space, the tab and the line ending. A tab counts as one column. Any other control character
  is an unexpected character (E0105).
- **ASCII outside strings and comments.** Outside string literals, character literals and comments, every character
  is ASCII. A non-ASCII character there is an error (E0104). A run of non-ASCII characters touching an identifier is
  reported once per occurrence and read as part of that identifier, so the rest of the module is checked as if the
  name were valid.

```pyco-bytes
\xEF\xBB\xBF# A byte order mark at the start of the file is ignored.
main :: function() int {
\x09return 1 # a tab indents like spaces
}
# expect: 1
```

```pyco-bytes
main :: function() int {
    return 1 # an \xFF is never valid UTF-8   # expect error E0101 at column 19
}
```

```pyco-bytes
main :: function() int {
    return 1 # a NUL byte: \x00   # expect error E0102 at column 28
}
```

```pyco-bytes
main :: function() int {
    count := 1\x0D    # expect error E0103 at column 15
    return count
}
```

```pyco-bytes
main :: function() int {
    return r"one\x0Dtwo".length()    # expect error E0103 at column 17
}
```

```pyco-bytes
main :: function() int {
    return 1 \x0C   # expect error E0105 at column 14
}
```

```pyco
main :: function() int {
    naïve := 1   # expect error E0104 at "ï"
    return naïve # expect error E0104 at "ï"
}
```

## Comments

A comment starts with `#` and runs to the end of the line. Inside a string or character literal, `#` is an ordinary
character. There are no block comments.

A run of comment lines directly above a declaration, with no blank line between them and the declaration, is that
declaration's documentation; when the declaration has annotations, the run stands directly above the first of them
([19](19-annotations.md#where-annotations-go)). Tools and host reflection read it; it has no effect on the program.

```pyco
# The square of `value`. A comment run directly above a definition documents it.
square :: function(value int) int {
    return value * value # a comment may follow code
}

main :: function() int {
    return square(7)
}
# expect: 49
```

`//` and `/*` start comments in C-family languages; in Pyco Script they are an error (E0120) whose fix replaces them
with `#`. The compiler then reads the rest of the line after `//` as a comment, and everything from `/*` to the next
`*/`.

```pyco
main :: function() int {
    // the C spelling   # expect error E0120 at "//"
    return 1
}
```

## Tokens

The characters outside comments group into tokens, each as long as possible: `<<=` is one token, not `<<` and `=`.
Tokens are identifiers, keywords, the blank `_`, literals, operators and punctuation, and the line ending, which is
significant ([How statements end](#how-statements-end)).

```grammar
letter        = "a" … "z" | "A" … "Z" .
decimal_digit = "0" … "9" .
identifier    = letter { letter | decimal_digit | "_" }
                | "_" ( letter | decimal_digit | "_" ) { letter | decimal_digit | "_" } .
```

An unexpected character, one that starts no token, is an error (E0105), and the compiler skips it. That includes
`$`, `` ` `` and `\`. A run of unexpected characters with nothing between them is one error, as a run of invalid bytes
is ([Source text](#source-text)).

```pyco
main :: function() int {
    $count := 1   # expect error E0105 at "$"
    return count
}
```

## Identifiers

An identifier is a letter or `_`, then letters, digits and `_`, all ASCII. Identifiers are case-sensitive. Which case a
name must be written in depends on what it names, and is stated with declarations
([02](02-declarations-and-scopes.md#names)). `_` alone is not an identifier: it is the blank, which discards a value
([04](04-statements.md#discarding-a-result)).

## Keywords

These words are reserved and cannot name anything but an annotation, whose `@` marks its name
([19](19-annotations.md#writing-an-annotation)). Using one as any other name is an error (E0119).

| Words | Status |
|---|---|
| `break` `by` `continue` `defer` `distinct` `else` `enum` `fail` `false` `for` `function` `if` `in` `interface` `is` `match` `mutable` `none` `return` `struct` `then` `this` `true` `try` `while` | Keywords |
| `as` `emit` `export` `import` | Keywords: imports ([17](17-modules.md#imports)), `export` ([17](17-modules.md#export)) and `emit` ([20](20-the-host.md#events-and-emit)) |
| `async` `await` | Keywords: coroutines ([23](23-coroutines.md)) |
| `or` | Keyword: a result type, `T or E` ([08](08-optionals-and-results.md#results)); in an expression reserved, as `and` and `not` are |
| `and` `not` | Reserved so that their use gets a diagnostic naming `&&` and `!`, and `||` for `or` in an expression ([03](03-scalars-and-operators.md#logic)) |

The names of the built-in types and functions (`int`, `float`, `min`, `assert`, ...) are not keywords. They are names
in the universe scope ([02](02-declarations-and-scopes.md#the-universe-scope)).

```pyco
main :: function() int {
    match := 1   # expect error E0119 at "match"
    return 1
}
```

## Operators and punctuation

| Tokens | Meaning |
|---|---|
| `+` `-` `*` `/` `%` | Arithmetic ([03](03-scalars-and-operators.md#arithmetic)) |
| `&` `\|` `^` `~` `<<` `>>` | Bitwise operators and shifts ([03](03-scalars-and-operators.md#bitwise-operators-and-shifts)); `&` also marks a reference ([05](05-functions.md#parameters)) |
| `!` `&&` `\|\|` | Logic ([03](03-scalars-and-operators.md#logic)) |
| `==` `!=` `<` `<=` `>` `>=` | Comparison ([03](03-scalars-and-operators.md#comparisons)) |
| `::` `:=` `=` | Definition, declaration, assignment ([02](02-declarations-and-scopes.md)) |
| `+=` `-=` `*=` `/=` `%=` `&=` `\|=` `^=` `<<=` `>>=` | Compound assignment ([04](04-statements.md#assignment)) |
| `++` `--` | Increment and decrement statements ([04](04-statements.md#increment-and-decrement)) |
| `..<` `..=` | Ranges ([04](04-statements.md#for)) |
| `(` `)` `{` `}` `,` `:` | Grouping, calls, blocks, lists, labels, map types and literals |
| `[` `]` `.` | Arrays and indexing ([09](09-arrays-and-maps.md)), type arguments ([14](14-generics.md)), fields and methods ([06](06-structs-and-methods.md)) |
| `?` `??` `?.` | Optional types, fallbacks and chaining ([08](08-optionals-and-results.md)) |
| `=>` | The arms of a `match` ([07](07-enums-and-match.md)) |
| `@` | Annotations ([19](19-annotations.md)) |

**Trailing commas.** In every comma-separated list (parameters, arguments, the members of a struct, enum or interface,
the elements of a literal) a comma may follow the last item. Where one goes is a matter of layout only, which the
formatter (milestone M8) will settle: a trailing comma exactly when the closing bracket stands on a line of its own.

These are tokens only so that their use gets a precise diagnostic: `;` (E0106), `//` and `/*` (E0120), `**` (E0314),
`..` (E0410) and `->` (E0518).

## Integer literals

```grammar
integer_literal = decimal_literal | hex_literal | binary_literal .
decimal_literal = "0" | nonzero_digit { [ "_" ] decimal_digit } .
hex_literal     = "0x" hex_digit { [ "_" ] hex_digit } .
binary_literal  = "0b" binary_digit { [ "_" ] binary_digit } .
nonzero_digit   = "1" … "9" .
hex_digit       = decimal_digit | "a" … "f" | "A" … "F" .
binary_digit    = "0" | "1" .
```

- **Forms.** Decimal, hexadecimal after `0x`, binary after `0b`. The prefix is lower case; hex digits may be either
  case. There are no octal literals and no type suffixes.
- **Separators.** `_` may stand between two digits, to group them: `1_000_000`, `0xFF_FF`, `0b1010_0101`. It may not
  lead, trail, be doubled or follow the prefix (E0108).
- **No leading zero.** A decimal literal does not start with `0` unless it is `0`. `017` is an error (E0107), because C
  and its relatives read it as octal fifteen, and a reader can't tell which was meant.
- **No suffix.** A literal that runs straight into letters, digits or `_` that it can't hold (`12px`, `0b102`, `0x1G`)
  is an error (E0109), and so is a prefix with no digit after it (`0x`, `0b`).
- **Upper-case prefix.** `0X` and `0B` are errors (E0110), with a fix to the lower-case prefix.
- **Value.** A literal's value is the integer it spells, of any size up to the limit: a literal of `2^128` or more is
  an error (E9901). A literal has no type of its own: it is an untyped constant that takes its type from where it is
  used ([03](03-scalars-and-operators.md#untyped-constants)). There are no negative literals; `-5` is the operator
  `-` applied to `5`, and is still a constant.

```pyco
main :: function() int {
    million := 1_000_000
    mask := 0xFF_FF
    flags := 0b1010
    return million + mask + flags - 1_065_545
}
# expect: 0
```

```pyco
main :: function() int {
    return 017   # expect error E0107 at "017"
}
```

```pyco
main :: function() int {
    return 1_000_   # expect error E0108 at "_" (2)
}
```

```pyco
main :: function() int {
    return 0b102   # expect error E0109 at "0b102"
}
```

```pyco
main :: function() int {
    return 0x   # expect error E0109 at "0x"
}
```

```pyco
main :: function() int {
    return 0XFF   # expect error E0110 at "0X"
}
```

```pyco
X :: 340282366920938463463374607431768211456 # expect error E9901 at "340282366920938463463374607431768211456"

main :: function() int {
    return 1
}
```

## Float literals

```grammar
float_literal = integer_part "." decimals [ exponent ] | integer_part exponent .
integer_part  = "0" | nonzero_digit { [ "_" ] decimal_digit } .
decimals      = decimal_digit { [ "_" ] decimal_digit } .
exponent      = "e" [ "+" | "-" ] decimals .
```

- **Forms.** `1.0`, `0.5`, `1.5e-3`, `1e9`. A float literal has digits on both sides of its `.`, and the exponent
  marker is a lower-case `e` (an upper-case `E` is E0110). The integer part follows the decimal rule, so `01.5` is
  E0107. `_` separates digits as in integers and may not touch the `.` or the `e` (E0108).
- **Malformed.** `.5`, `5.`, `1e`, `1e+` and hexadecimal floats such as `0x1.8p1` are errors (E0111), with fixes to
  `0.5` and `5.0` where the meaning is clear. A `.` followed by another `.` never belongs to a number, so `0..<5` is
  `0`, `..<`, `5`.
- **Value.** A float literal is an untyped constant whose value is the exact decimal number it spells. It is rounded
  once, correctly (to nearest, ties to even), to the float type it finally takes, and never through a wider type
  first. A literal too large for that type is an error (E0304); a literal too small for it rounds to zero, or to a
  denormal, like any other.
- Infinities and NaN are not literals. They are `float.INFINITY` and `float.NAN` (and the same for `float64`,
  [03](03-scalars-and-operators.md#limits)), or come from arithmetic.

```pyco
main :: function() float {
    return 1.5e-3 * 2_000.0
}
# expect: 3.0
```

```pyco
main :: function() float {
    return .5   # expect error E0111 at ".5"
}
```

## String literals

```grammar
string_literal = `"` { string_character | escape | `\"` | interpolation | "{{" | "}}" } `"` .
escape         = `\n` | `\t` | `\r` | `\0` | `\\` | `\x` hex_digit hex_digit | `\u{` hex_digit { hex_digit } "}" .
interpolation  = "{" expression [ ":" format_specifier ] "}" .
```

A string literal is written in double quotes and holds UTF-8 text. Any character except `"`, `\`, `{`, `}` and the
line ending stands for itself; a raw tab is allowed.

- **Escapes.** `\n` line feed, `\t` tab, `\r` carriage return, `\0` NUL, `\\` backslash, `\"` double quote,
  `\x00` to `\x7F` one ASCII character, and `\u{1F600}` any Unicode scalar value, in 1 to 6 hex digits. A string's
  text is always valid UTF-8, which is why `\x` stops at `7F`.
- **Errors.** A line ending or the end of the file before the closing quote is an unterminated string (E0112),
  reported at the opening quote. An unknown escape such as `\d` is an error (E0113). An escape of a value it can't
  have (`\x80` to `\xFF`, a surrogate `\u{D800}` to `\u{DFFF}`, anything above `\u{10FFFF}`, or a malformed `\u{}`)
  is an error (E0114).
- **Raw strings.** `r"C:\data\maps"` and `r#"{"name": "ana"}"#` hold their text as written, between the quotes: no
  escape and no interpolation, so `\`, `{` and `}` are text, and so is `"` inside a fence of one `#` or more. A raw
  string closes at a quote followed by as many `#` as its opening; a quote followed by fewer is text. It may span lines,
  each line ending in it one line feed, whichever form the file uses, and its indentation and a line ending right after
  its opening quote are kept. A carriage return with no line feed after it is E0103 there too, and read as a line
  ending. The end of the file before its close is E0112, at the `r`. `r` starts a raw string only
  as a whole name followed at once by `"`, or by `#`s and then `"`, so `r #"` is the name `r` and a comment.

```grammar
raw_string = "r" { "#" } `"` { raw_character } `"` { "#" } .
```

The value of a string literal has the type `string`, specified in [10](10-strings.md).

```pyco
main :: function() string {
    return "tab:\t, quote:\", snowman:\u{2603}"
}
# expect: "tab:\t, quote:\", snowman:☃"
```

```pyco
main :: function() string {
    name := "player    # expect error E0112 at column 13
    return name
}
```

```pyco
main :: function() string {
    return "c:\data"   # expect error E0113 at "\d"
}
```

```pyco
main :: function() string {
    return "\u{D800}"   # expect error E0114 at "\u{D800}"
}
```

### Interpolation

Inside a string literal, `{expression}` is replaced by the expression's value, formatted as stated in
[03](03-scalars-and-operators.md#formatting). Any expression may be interpolated, including one that holds string
literals of its own, as long as it has no line ending inside the braces; spaces around it are ignored. The
interpolation ends at the `}` that closes its `{`, counting the brackets and braces of anything inside it, so
`"{point { .x = 1 }}"` interpolates a struct literal. Every value
except interface and function values can be interpolated, as its text form, and a format specifier may follow the
expression ([10](10-strings.md#format-specifiers)). `{{` and `}}` stand for literal braces.

- A `}` that closes nothing is an error (E0115), with a fix to `}}`.
- An empty `{}`, a `{` whose line ends before its `}`, or a `{` the string ends inside, is an error (E0116).
- **Interpolations nest at most 16 deep:** a `{` that opens a 17th inside 16 open ones is an error (E9906), so a
  compiler's work on a string stays bounded whatever its input.
- **`#` inside the braces starts a comment,** as anywhere in code, and the comment runs to the end of the line. The
  interpolation is then unclosed on its line (E0116), and the diagnostic's note names the `#`, since a `}` may still be
  visible on the line.
- A string with an interpolation is a constant expression when every part of it is
  ([18](18-compile-time-evaluation.md#constant-expressions)): `"{PI}"` is one, and gives the text it would at run
  time.

```pyco
main :: function() string {
    health := 75
    maximum_health := 100
    return "hp {health} of {maximum_health} ({health * 100 / maximum_health}%), {{braces}}"
}
# expect: "hp 75 of 100 (75%), {braces}"
```

```pyco
main :: function() string {
    return "a } b"   # expect error E0115 at "}"
}
```

```pyco
main :: function() string {
    return "value: {}"   # expect error E0116 at "{}"
}
```

```pyco
main :: function() string {
    count := 3
    return "count: {count # how many}"   # expect error E0116 at "{"
}
```

```pyco
main :: function() string {
    return "{"{"{"{"{"{"{"{"{"{"{"{"{"{"{"{"{1}"}"}"}"}"}"}"}"}"}"}"}"}"}"}"}"}"   # expect error E9906 at "{" (17)
}
```

## Character literals

```grammar
character_literal = "'" ( quoted_character | escape | `\'` ) "'" .
```

`'a'` is an untyped integer constant whose value is the Unicode scalar value of the one character between the
quotes. The escapes of a string literal apply, with `\'` in place of `\"`, and any character, ASCII or not, may stand
between the quotes. Its default type is `int` ([03](03-scalars-and-operators.md#untyped-constants)).

- More than one character between single quotes is an error (E0117), with a fix to double quotes: Pyco Script strings
  are always written in double quotes.
- An empty `''`, or a `'` with no closing quote on its line, is an error (E0118).

```pyco
main :: function() int {
    return 'A' + '\n' + 'é'
}
# expect: 308
```

```pyco
main :: function() int {
    answer := 'yes'   # expect error E0117 at "'yes'"
    return 1
}
```

```pyco
main :: function() int {
    return ''   # expect error E0118 at "''"
}
```

## How statements end

The line ending is the only thing that ends a statement. There are no semicolons.

1. **Inside brackets, newlines are whitespace.** The innermost open bracket decides: inside `( )` and `[ ]`, and
   inside the braces of a literal ([06](06-structs-and-methods.md), [09](09-arrays-and-maps.md)) or of a struct, enum
   or interface definition, a line ending is whitespace, so a call, a parameter list or a condition
   in parentheses can run over as many lines as it needs. Inside a block's `{ }`, line endings are significant again.
2. **A line that can end, ends.** Anywhere else, a line ending ends the current statement when the line's last token is
   one that can end one: an identifier, a literal, `true`, `false`, `none`, `this`, `return`, `break`, `continue`, `)`,
   `]`, `}`, `++` or `--`. After any other token, such as a binary operator, `,`, `.`, `:=`, `=`, `::`, `then` or
   `else`, the statement continues on the next line. An annotation never ends a line: the line ending after one is
   whitespace, so the annotation belongs to the declaration that follows ([19](19-annotations.md#where-annotations-go)).
3. **A line never starts with a binary operator.** A line whose first token is a binary operator (`+ - * / % & | ^
   << >> && || == != < <= > >= ?? is`) is an error (E0122), because the previous line has already ended. The
   diagnostic says to end the previous line with the operator instead, and the compiler then reads the operator as if
   it stood there, so the expression goes on. A `match` arm whose pattern is a negative constant, `-1 => ...`, begins
   its line with that pattern's `-`, which is no operator ([07](07-enums-and-match.md#match)).
4. **A block's `}` ends its last statement**, so a short block fits on one line: `if done { break }`.
5. **One statement per line.** A token that starts a new statement on a line where one has just ended is an error
   (E0123). The compiler then reads it as if a line ending stood before it.
6. **One layout for blocks.** The `{` that opens a block is on the same line as its header (the `if`, `while`, `for`,
   `defer` or function signature), and an `else` is on the same line as the `}` before it. Anything else is an error,
   E0124 or E0125, each with a fix. In the header of an `if`, `while`, `for` or `match`, `name {` always opens the body;
   a struct literal there is written in parentheses ([06](06-structs-and-methods.md#struct-literals)).
7. **No semicolons.** `;` is an error (E0106) whose fix removes it, or replaces it with a line break where two
   statements share the line. So every statement has one spelling. There is no backslash line continuation either.

```pyco
clamp_sum :: function(first int,
                      second int,
                      limit int) int {
    total := first +
        second
    return if total > limit then limit else
        total
}

main :: function() int {
    count := 0
    while {
        count++
        if count == 3 { break }
    }
    return clamp_sum(40,
                     count,
                     42)
}
# expect: 42
```

`none` and `this` end a line like a name does:

```pyco
main :: function() (?int, int) {
    nothing := ?int{}
    nothing = none
    count := 1
    return nothing, count
}
# expect: none, 1
```

A `return` at the end of its line is a bare `return`, so a value meant to be returned has to start on the same line:

```pyco
main :: function() int {
    return    # expect error E0502 at "return"
        42    # expect error E0402 at "42"
}
```

```pyco
main :: function() int {
    total := 1
        + 2   # expect error E0122 at "+"
    return total
}
```

```pyco
main :: function() int {
    first := 1 second := 2   # expect error E0123 at "second"
    return first + second
}
```

```pyco
main :: function() int {
    count := 3
    if count > 2
    {   # expect error E0124 at "{"
        return 1
    }
    return 0
}
```

```pyco
main :: function() int {
    count := 3
    if count > 2 {
        return 1
    }
    else {   # expect error E0125 at "else"
        return 0
    }
}
```

```pyco
main :: function() int {
    total := 1;   # expect error E0106 at ";"
    return total
}
```

### Syntax errors

Text that fits no rule of the grammar, and has no more specific diagnostic, is an error (E0121) that names what was
expected and what was found.

```pyco
main :: function() int {
    return 1
# expect error E0121 at end
```
