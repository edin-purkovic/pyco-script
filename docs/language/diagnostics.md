# Diagnostics

The catalogue of every diagnostic code and every trap. A diagnostic's shape (its ranges, labels, notes and fixes) and
its JSON form are defined in the [README](README.md#diagnostics); each entry below links to the section that defines
the rule and shows an example that triggers it.

## Codes

- `E` and four digits is an **error**: the module does not compile. `W` and four digits is a **warning**: the module
  compiles and runs exactly as it would without it.
- The first two digits name the chapter that defines the code: `01` lexical structure, `02` declarations and scopes,
  `03` scalars and operators, `04` statements, `05` functions, `06` structs and methods, `07` enums and match, `08`
  optionals and results, `09` arrays and maps, `10` strings, `11` values and references, `12` functions as
  parameters, `13` interfaces, `14` generics, `15` vectors and matrices, `16` type definitions, `17` modules, `18`
  compile-time evaluation, `19` annotations, `20` the host, `23` coroutines. The `math` and `strings` modules (21 and
  22) have no codes of their own. Later chapters continue the series, and `99` is the implementation limits.
- A code is never reused and never renumbered. A code that is retired stays in this file, marked retired, so its
  number is never given to anything else. Two codes have been retired: E0602 and E9920.

## Errors and warnings together

- **A module that has an error reports no warnings.** Warnings are about programs that run; while a module has errors
  they would only be noise.
- **One mistake is reported once.** A construct in error (an undefined name, a parameter without a type, an operation
  on mismatched types) takes an error type that is accepted wherever any type is, so nothing that depends on it is
  reported again. Every independent error is reported. *Pending user review (plans/006-abstraction 05):* a generic
  type's instance at a type that contains itself by value is in error with that type (E0603), so a cycle through the
  instance's defaults is not reported beside it.
- **A host may treat warnings as errors.** A warning treated that way keeps its `W` code, and its severity is
  `error`.

## Fixes

A fix is a list of edits, each a range and its replacement. A fix marked `machine` is always correct to apply as it
is, and tools may apply it without asking: it never changes what a correct program means. A fix marked `manual` is a
suggestion an author has to check, usually because it has to guess what was meant. No fix writes text that is not
valid UTF-8 or a name that holds an invalid byte (E0101): the diagnostic then stands without its fix. In the tables
below, "fix" names what the fix does, and which kind it is.

## 01 Lexical structure

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0101 | Source text that is not valid UTF-8 | | [Source text](01-lexical.md#source-text) |
| E0102 | A NUL byte in the source | | [Source text](01-lexical.md#source-text) |
| E0103 | A carriage return not followed by a line feed | machine: replace it with a line feed | [Source text](01-lexical.md#source-text) |
| E0104 | A non-ASCII character outside a string, a character literal or a comment | | [Source text](01-lexical.md#source-text) |
| E0105 | An unexpected character, one that starts no token; a run of them is one error | | [Tokens](01-lexical.md#tokens) |
| E0106 | A `;` | machine: remove it, or replace it with a line break between two statements | [How statements end](01-lexical.md#how-statements-end) |
| E0107 | A decimal literal with a leading zero, such as `017` | manual: remove the leading zeros | [Integer literals](01-lexical.md#integer-literals) |
| E0108 | A `_` in a numeric literal that is not between two digits | machine: remove it | [Integer literals](01-lexical.md#integer-literals) |
| E0109 | A numeric literal that runs into letters or digits it can't hold, such as `12px` or `0b102`, or a `0x` or `0b` with no digit after it | | [Integer literals](01-lexical.md#integer-literals) |
| E0110 | An upper-case `0X`, `0B` or exponent `E` | machine: lower case | [Integer literals](01-lexical.md#integer-literals) |
| E0111 | A malformed float literal, such as `.5`, `5.` or `1e` | machine where the meaning is clear: `0.5`, `5.0` | [Float literals](01-lexical.md#float-literals) |
| E0112 | A string literal with no closing quote on its line, or a raw string with no close before the file's end, at its `r` | | [String literals](01-lexical.md#string-literals) |
| E0113 | An unknown escape sequence, such as `\d` | | [String literals](01-lexical.md#string-literals) |
| E0114 | An escape of a value it can't have: `\x80` to `\xFF`, a surrogate, a value above `\u{10FFFF}`, a malformed `\u{}` | | [String literals](01-lexical.md#string-literals) |
| E0115 | A `}` in a string that closes no interpolation | machine: `}}` | [Interpolation](01-lexical.md#interpolation) |
| E0116 | An empty `{}`, or an interpolation not closed on its line or in its string, a `#` inside it included, which the note names | | [Interpolation](01-lexical.md#interpolation) |
| E0117 | A character literal holding more than one character | manual: double quotes | [Character literals](01-lexical.md#character-literals) |
| E0118 | An empty or unterminated character literal | | [Character literals](01-lexical.md#character-literals) |
| E0119 | A reserved word used as a name | | [Keywords](01-lexical.md#keywords) |
| E0120 | `//` or `/*`, which are not comments in Pyco Script | machine: `#` | [Comments](01-lexical.md#comments) |
| E0121 | A syntax error: text that fits no rule of the grammar, naming what was expected and what was found | | [Syntax errors](01-lexical.md#syntax-errors) |
| E0122 | A line that starts with a binary operator | machine: move the operator to the end of the previous line | [How statements end](01-lexical.md#how-statements-end) |
| E0123 | A second statement on a line where one has just ended | machine: a line break | [How statements end](01-lexical.md#how-statements-end) |
| E0124 | A block's `{` not on the line of its header | machine: join the lines; manual when a comment stands between, which joining would drop | [How statements end](01-lexical.md#how-statements-end) |
| E0125 | An `else` not on the line of the `}` before it | machine: join the lines; manual when a comment stands between, which joining would drop | [How statements end](01-lexical.md#how-statements-end) |

## 02 Declarations and scopes

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0201 | A name declared while the same name is already visible, the label pointing at the other declaration | manual: for a local, `=` in place of `:=` | [The shadowing ban](02-declarations-and-scopes.md#the-shadowing-ban) |
| E0202 | A name that is not declared | manual: `:=` in place of `=`, for an assignment | [Assignment](02-declarations-and-scopes.md#assignment) |
| E0203 | A name used before its declaration, the label pointing at the declaration | | [Blocks and scopes](02-declarations-and-scopes.md#blocks-and-scopes) |
| E0204 | An assignment to a constant | | [Assignment](02-declarations-and-scopes.md#assignment) |
| E0205 | A local declared with a written type, `x: int = 5` or `x: int` | machine: `x := T{}` for `x: T`; for `x: T = value`, `x := T(value)` when `T` is scalar and the value an untyped constant, `x := value` when it already is a `T`; manual otherwise; none for `x: T` of a type with no default (E0615's), nor where it would write a type with `or`, whose notes say so | [Local declarations](02-declarations-and-scopes.md#local-declarations) |
| E0206 | A constant whose name is not in UPPER_SNAKE case (with an optional leading `_`) | machine (manual on a collision): rename | [Names](02-declarations-and-scopes.md#names) |
| E0207 | A name, other than a constant's, that is not in snake_case | machine (manual on a collision): rename; none for a module path's, since renaming a path renames a file | [Names](02-declarations-and-scopes.md#names) |
| E0208 | A name containing `__` | manual: rename | [Names](02-declarations-and-scopes.md#names) |
| E0209 | A constant whose expression is not a constant expression | | [Constants](02-declarations-and-scopes.md#constants) |
| E0210 | A constant or a field's default that depends on itself, through constants, field defaults, a fixed array's length or any of them: once per cycle, at its first member in program order, labels on every other member | | [Constants](02-declarations-and-scopes.md#constants), [Struct definitions](06-structs-and-methods.md#struct-definitions), [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0211 | A typed constant written `NAME :: T = value` | as E0205's: machine `NAME :: T(value)` or `NAME :: value`, manual otherwise | [Constants](02-declarations-and-scopes.md#constants) |
| E0212 | A function or a type defined inside a function body | | [Constants](02-declarations-and-scopes.md#constants) |
| E0213 | A `:=` declaration or a statement at the module level | manual: a constant, for a declaration whose value is constant | [The module level](02-declarations-and-scopes.md#the-module-level) |
| W0201 | A local that is never read and never assigned | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |
| W0202 | A local that is assigned but never read | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |
| W0203 | A private module-level definition that nothing uses | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |

## 03 Scalars and operators

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0301 | The operands of a binary operator (or a range's bounds) have different types, the labels naming each type | manual: a conversion | [Operand types](03-scalars-and-operators.md#operand-types) |
| E0302 | An operator applied to a type it is not defined for; the note names the likely intent, and for `==`, `!=`, an array's `contains` or `index_of` on a type that is or holds an interface value, the place that blocks it; `maybe == none` asks presence alone and is never refused. An array's `sort`, `sum`, `min` or `max` over elements that have no order, no `+`, or that `min(a, b)` doesn't take | manual: `x == 0` for `!` on an integer | [Operand types](03-scalars-and-operators.md#operand-types) |
| E0303 | Unary `-` on an unsigned type | manual: `0 - x` or `wrapping_neg(x)` | [Integers](03-scalars-and-operators.md#integers) |
| E0304 | A constant that does not fit the type it takes, an integer constant not exactly representable in the float type it takes, or a conversion of a constant that would trap | | [Untyped constants](03-scalars-and-operators.md#untyped-constants) |
| E0305 | A float constant where an integer type is required | | [Untyped constants](03-scalars-and-operators.md#untyped-constants) |
| E0306 | An integer division or remainder by a constant zero | | [Integers](03-scalars-and-operators.md#integers) |
| E0307 | A constant shift count out of range: negative, or at least the width of a typed left operand | | [Bitwise operators and shifts](03-scalars-and-operators.md#bitwise-operators-and-shifts) |
| E0308 | A constant expression on typed operands whose result does not fit their type | | [Constant expressions](03-scalars-and-operators.md#constant-expressions) |
| E0309 | An operation in a constant expression that makes an infinity or NaN from finite operands, a conversion included | | [Constant expressions](03-scalars-and-operators.md#constant-expressions) |
| E0310 | A conversion of a number to `bool`, or a conversion (deliberate ones included) between types it does not cover, a distinct type's to or from any type but its base among them, whose note writes the conversion through the base, a constant to a distinct type whose base takes none of its kind, an enum's to any type but an integer type or from any but an integer, an enum with payloads from anything but itself, any deliberate conversion of an enum, and any conversion to `string`, an optional, a result or an array, through an alias too | machine for `bool`: `x != 0` | [Conversions](03-scalars-and-operators.md#conversions) |
| E0311 | A chain of comparisons, such as `low < value < high` | `low < value && value < high`: machine when no middle operand holds a call, `await` or `async`, manual otherwise | [Precedence](03-scalars-and-operators.md#precedence) |
| E0312 | Operators that may not be combined without parentheses | machine: the parentheses C would read | [Precedence](03-scalars-and-operators.md#precedence) |
| E0313 | `and`, `or` or `not` used as an operator | machine: `&&`, `\|\|`, `!`, with the parentheses the words' usual precedence implies | [Logic](03-scalars-and-operators.md#logic) |
| E0314 | `**`, which is not an operator; the note points to `math.pow` | | [Floats](03-scalars-and-operators.md#floats) |
| E0315 | An unknown type name; for `byte` and `rune`, the note says how to define them | machine for the known spellings: `uint32` for `uint`, `float64` for `double`, `vec3` for `Vector3`, `quat` for `Quaternion`, and so on | [Type names](03-scalars-and-operators.md#type-names) |
| E0316 | A value of one type where another is required: an assigned or returned value, or a map's key | | [Operand types](03-scalars-and-operators.md#operand-types) |
| E0317 | A limit a scalar type does not have, such as `int.MAX` | machine for the known spellings: `MAXIMUM`, `MINIMUM` | [Limits](03-scalars-and-operators.md#limits) |
| E0318 | A `bit_cast` between types of different sizes, or of a type that is not a scalar (an enum's is E0310) | | [Deliberate conversions](03-scalars-and-operators.md#deliberate-conversions) |

## 04 Statements

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0401 | A condition that is not a `bool`, a distinct type's of `bool` among them | manual: `x != 0` for an integer; machine for a distinct `bool`: `bool(flag)` | [if](04-statements.md#if) |
| E0402 | An expression statement that has no effect | manual: `x = 1` for `x == 1` | [Expression statements](04-statements.md#expression-statements) |
| E0403 | A call statement that drops the value it returns | machine: `_ = ` | [Expression statements](04-statements.md#expression-statements) |
| E0404 | `_` read as a value, or declared with `:=` | machine: `_ = value` for `_ := value` | [Discarding a result](04-statements.md#discarding-a-result) |
| E0405 | `break` or `continue` outside a loop | | [break and continue](04-statements.md#break-and-continue) |
| E0406 | A `break` or `continue` naming a label no enclosing loop has | | [Labels](04-statements.md#labels) |
| E0407 | A loop reusing the label of a loop that encloses it | | [Labels](04-statements.md#labels) |
| E0408 | An assignment to a loop variable, a `&` binding of a map's value included | | [for](04-statements.md#for) |
| E0409 | Range bounds that are not integers, a distinct type's among them | | [for](04-statements.md#for) |
| E0410 | `..`, which is not a range operator | manual: `..<` or `..=` | [for](04-statements.md#for) |
| E0411 | A C-style `for init; condition; step` loop | for a counting loop, a range: machine when its bound holds no call, `await` or `async` and the body neither writes the counter or a name in the bound nor calls a method on one, manual otherwise | [for](04-statements.md#for) |
| E0412 | `for { }` without a range | machine: `while { }` | [for](04-statements.md#for) |
| E0413 | An assignment to something that is not a variable | | [Assignment](04-statements.md#assignment) |
| E0414 | A prefix `++` or `--` | machine: postfix | [Increment and decrement](04-statements.md#increment-and-decrement) |
| E0415 | `++` or `--` used as an expression | | [Increment and decrement](04-statements.md#increment-and-decrement) |
| E0416 | A `return`, `fail`, `try`, `break` or `continue` that would leave a deferred block | | [defer](04-statements.md#defer) |
| E0417 | A ternary without `else` | | [The ternary](04-statements.md#the-ternary) |
| E0418 | Ternary arms of different types | | [The ternary](04-statements.md#the-ternary) |
| E0419 | A ternary arm that is a call returning nothing | | [The ternary](04-statements.md#the-ternary) |
| E0420 | A multiple declaration or assignment whose numbers of targets and values differ | | [Assignment](04-statements.md#assignment) |
| W0401 | Code that can never run | | [Unreachable code](04-statements.md#unreachable-code) |
| W0402 | A label no `break` or `continue` names | | [Labels](04-statements.md#labels) |

## 05 Functions

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0501 | A function with results whose body can reach its end | | [Returns](05-functions.md#returns) |
| E0502 | A `return` without a value in a function with results | | [Returns](05-functions.md#returns) |
| E0503 | A `return` with a value in a function without results | | [Returns](05-functions.md#returns) |
| E0504 | A `return` with the wrong number of values | | [Multiple results](05-functions.md#multiple-results) |
| E0505 | A call with the wrong number of arguments, the label pointing at the definition; a case without a payload written with parentheses, `shape.empty()`, its note saying the case takes none | | [Calls](05-functions.md#calls) |
| E0506 | An argument of the wrong type, the label pointing at the parameter | | [Calls](05-functions.md#calls) |
| E0507 | An assignment to a by-value parameter | manual: make it `&mutable`, or copy it into a local | [Parameters](05-functions.md#parameters) |
| E0508 | A `&mutable` argument without its marker | machine: insert `&mutable` | [Parameters](05-functions.md#parameters) |
| E0509 | A `&mutable` marker on an argument whose parameter is not `&mutable` | machine: remove it | [Parameters](05-functions.md#parameters) |
| E0510 | A `&mutable` argument that is not an assignable variable | | [Parameters](05-functions.md#parameters) |
| E0511 | A `&mutable` argument (a mutable method's receiver included) that overlaps another argument passed by reference (a plain method's receiver included, as a `&` argument, and one reached through `?.`) in the same call: the same variable, or overlapping paths; or a `&mutable` argument (or receiver) of a call inside a later argument of a call, writing a path an earlier argument of that call passes by reference, reported at the write; or a `&mutable` argument (or receiver) of a call inside an index, writing the span whose element the index reads | | [Parameters](05-functions.md#parameters), [Exclusivity](11-values-and-references.md#exclusivity) |
| E0512 | An assignment to a `&` parameter | manual: make it `&mutable` | [Parameters](05-functions.md#parameters) |
| E0513 | A parameter without a type | | [Definitions](05-functions.md#definitions) |
| E0514 | A call returning several values, or none, used as one value; or a call returning none discarded with `_ =` | | [Multiple results](05-functions.md#multiple-results) |
| E0515 | A destructuring whose number of names differs from the number of results, or an `else` guard or an `if :=` whose names are not one for each value of a result's success, or one for an optional's | | [Multiple results](05-functions.md#multiple-results), [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| E0516 | A default parameter value, which this version does not have | | [Definitions](05-functions.md#definitions) |
| E0517 | A named argument, which this version does not have | | [Calls](05-functions.md#calls) |
| E0518 | `->` before a result type | machine: remove it | [Definitions](05-functions.md#definitions) |
| E0519 | A parameter written `name: type` | machine: remove the colon | [Definitions](05-functions.md#definitions) |
| E0520 | `fn`, `func`, `fun` or `def` in place of `function` | machine: `function` | [Definitions](05-functions.md#definitions) |
| E0521 | A call of something that is not a function | | [Calls](05-functions.md#calls) |
| E0522 | A bare `&` before an argument | machine: `&mutable` for a `&mutable` parameter, otherwise remove it | [Parameters](05-functions.md#parameters) |
| E0523 | A single result type in parentheses | machine: remove them | [Definitions](05-functions.md#definitions) |
| W0501 | A parameter the function never uses | manual: start its name with `_` | [Parameters](05-functions.md#parameters) |

## 06 Structs and methods

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0601 | Two fields of one struct with the same name | | [Struct definitions](06-structs-and-methods.md#struct-definitions) |
| E0602 | Retired in 001/03: a field default that is not a constant expression. Since compile-time calls, every expression a default can hold is constant or is one of E1801, E1803 and E0613 | | [Struct definitions](06-structs-and-methods.md#struct-definitions) |
| E0603 | A struct or enum that contains itself by value, directly or through an optional, a fixed array, a result or a generic type's instance; a generic type that holds an instance of itself by value: once per cycle, at its first field in program order, labels at the other structs' fields in it | | [Struct definitions](06-structs-and-methods.md#struct-definitions) |
| E0604 | A field or method the type does not have; the note names the nearest one when one is close ([19](19-annotations.md#checking)), or for a distinct type over an array or a fixed array the conversion to its base | manual: the nearest name | [Fields](06-structs-and-methods.md#fields) |
| E0605 | A field named twice in a literal | | [Struct literals](06-structs-and-methods.md#struct-literals) |
| E0606 | A literal value without its field's `.name =` | machine where the field is clear: add the names | [Struct literals](06-structs-and-methods.md#struct-literals) |
| E0607 | A type used where a value is expected; for `T.name()`, a function of a type, which this version has not, the note says a plain function does that | machine: append `{}`, in parentheses with the type where a header's `{` follows, and none for a result's type, which no expression writes; except for `T.name()`, where `T{}.name()` would call a method on a default value | [Default values](06-structs-and-methods.md#default-values) |
| E0608 | An assignment to a field of `this` in a method that is not `mutable` | machine: `mutable function` | [Methods](06-structs-and-methods.md#methods) |
| E0609 | A mutable method called on a receiver that can't be assigned | | [Methods](06-structs-and-methods.md#methods) |
| E0610 | A method named like a field or another method of its type, or like what a distinct type keeps of its base | | [Methods](06-structs-and-methods.md#methods) |
| E0611 | A method on a built-in type, on an interface, on a name that is not a type, or on an alias, whose note names its target | | [Methods](06-structs-and-methods.md#methods) |
| E0612 | A struct literal in the header of an `if`, `while`, `for` or `match` without parentheses | machine: add them | [Struct literals](06-structs-and-methods.md#struct-literals) |
| E0613 | `this` outside a method | | [Methods](06-structs-and-methods.md#methods) |
| E0614 | A `:=` declaration in a method of a name that is a member of `this`'s type | machine: `this.name = ...` | [Methods](06-structs-and-methods.md#methods) |
| E0615 | A default value of a type that has none, an interface or a type that holds one by value: `T{}`, a struct literal leaving out a field of such a type, `[N]T{}`; labelled at the place that needs it, the note naming the field whose type has none | | [Default values](06-structs-and-methods.md#default-values) |

## 07 Enums and match

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0701 | Two cases of one enum with the same name | | [Enum definitions](07-enums-and-match.md#enum-definitions) |
| E0702 | A case in an expression without its enum's name | machine: add the name | [Enum definitions](07-enums-and-match.md#enum-definitions) |
| E0703 | A case value that is not a distinct constant integer within the enum's underlying type, a case's position included, or an explicit value on an enum with payloads | | [Enums without payloads](07-enums-and-match.md#enums-without-payloads) |
| E0704 | A `match` that does not cover every value; the cases missing are listed | machine: add an arm for each | [match](07-enums-and-match.md#match) |
| E0705 | A pattern that names the wrong number of payload fields | | [match](07-enums-and-match.md#match) |
| E0706 | A pattern that is not a case of the value's enum, or a constant of another type | | [match](07-enums-and-match.md#match) |
| E0707 | `->` or `:` in place of `=>` | machine: `=>` | [match](07-enums-and-match.md#match) |
| E0708 | An arm of a `match` expression of another type than the others, or with no value | | [match](07-enums-and-match.md#match) |
| E0709 | A pattern for a case with a payload written without it | machine: `_` for each field | [match](07-enums-and-match.md#match) |
| E0710 | An underlying type that is not an integer type, or one on an enum with payloads | | [Enums without payloads](07-enums-and-match.md#enums-without-payloads) |
| E0711 | A pattern that binds a name in an `is` that is not the whole condition of an `if` or a `while` | machine: `_` for each name | [is](07-enums-and-match.md#is) |
| E0712 | An arm's or an `is`'s alternatives joined by `\|` that bind different names, or a name of different types, at the first alternative that differs, labelled at the first | | [match](07-enums-and-match.md#match) |
| W0701 | An arm that can never be reached, an empty range's included, its note saying so; an alternative of an arm's that adds nothing to what is before it; and a pattern that always matches, in `is` | | [match](07-enums-and-match.md#match) |

## 08 Optionals and results

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0801 | `none` where nothing gives it a type | manual: `?int{}` and kin | [Optionals](08-optionals-and-results.md#optionals) |
| E0802 | An optional or a result used where its value is needed | manual: `??` or `if value :=` | [Optionals](08-optionals-and-results.md#optionals) |
| E0803 | `if name := expression` or an `else` guard with an expression that is not one optional or result | | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| E0804 | `?.` on something other than an optional, or `??`, `try` or `must` on something that is neither an optional nor a result | | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| E0805 | `.unwrap()`, the spelling of other languages | machine: `must(...)` | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| E0806 | A `match` or an `is` on an optional | manual: `if value := maybe` for its value, `maybe == none` for its empty case | [Optionals](08-optionals-and-results.md#optionals) |
| E0807 | An `else` guard whose block can reach its end | | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| E0808 | A `try` whose failure the enclosing function can't return: a result's with another error type, or in a function that returns no result; an optional's in a function that returns no optional | manual: convert the error with a `match` | [Passing a failure up](08-optionals-and-results.md#passing-a-failure-up) |
| E0809 | `fail` in a function that returns no result | | [Results](08-optionals-and-results.md#results) |
| E0810 | A second error type, `a or b or c` | manual: one enum with a case for each kind of failure | [Results](08-optionals-and-results.md#results) |
| E0811 | `??` on a result whose success is several values | manual: the `else` guard | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |

## 09 Arrays and maps

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0901 | A constant index or slice bound outside a fixed array's length | | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| E0902 | An array literal of another length where a fixed array is expected | | [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0903 | An array literal whose elements have different types | | [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0904 | A key type that is not hashable, such as a float; the note says why | | [Operations](09-arrays-and-maps.md#operations) |
| E0905 | A compound assignment to a map element, or a write through one | machine, for a compound assignment: `m[k] = (m[k] ?? V{}) + value` and kin; the note, for a write through: the value read out, changed and assigned back | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| E0906 | A constant key written twice in a map literal | | [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0907 | A `for` over something that can't be iterated; for a distinct type over an array or a fixed array, the note writes the conversion to its base | | [Iteration](09-arrays-and-maps.md#iteration) |
| E0908 | A `by` step that is a constant zero | | [Iteration](09-arrays-and-maps.md#iteration) |
| E0909 | A reference loop over something that is not a variable, or a field or element of one, such as a temporary or a range, or a reference binding into such a map | | [Iteration](09-arrays-and-maps.md#iteration) |
| E0910 | An index that is not an integer | | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| E0911 | `len()`, `size()`, `count` or `length` without parentheses | machine: `length()` | [Operations](09-arrays-and-maps.md#operations) |
| E0912 | An empty array literal `[]` | machine where the context gives the type: `[]T{}` | [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0913 | A fixed array's length that is no integer, or below 0 | | [Types and literals](09-arrays-and-maps.md#types-and-literals) |
| E0914 | An index or a slice of a value of no array, fixed array, string or map type; for a distinct type over an array or a fixed array, the note writes the conversion to its base, or through an alias of a written base | | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| E0915 | A `&mutable` loop over a collection that can't be assigned, or a `&mutable` binding into such a map: a `&` or by-value parameter, a by-value or `&` loop's variable, a constant, or `this` in a plain method, or a field or element of one | | [Iteration](09-arrays-and-maps.md#iteration) |
| E0916 | A reference binding, `if &name :=` or `if &mutable name :=`, of anything but a map's index | | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| E0917 | A `for` over a range with two names: a range's value is its own position | machine: drop the first name and its comma | [Iteration](09-arrays-and-maps.md#iteration) |

## 10 Strings

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1001 | Indexing a string; the note names `byte(i)` and the `for` loop | | [Strings](10-strings.md#strings) |
| E1002 | An unknown format specifier | machine for `.2f` and kin: `.2` | [Format specifiers](10-strings.md#format-specifiers) |
| E1003 | A format specifier that does not suit the value's type | | [Format specifiers](10-strings.md#format-specifiers) |
| E1004 | An interface or function value interpolated, or a value that holds an interface value, which has no text form; the note names the place that holds one | | [The text form of a value](10-strings.md#the-text-form-of-a-value) |
| E1005 | `split` with a constant empty separator | | [Strings](10-strings.md#strings) |
| E1006 | `for &` or `for &mutable` over a string's characters, which have no reference form | machine: drop the `&` | [Strings](10-strings.md#strings) |

## 11 Values and references

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1101 | A use, inside a reference loop or a reference binding's block, of a path that overlaps the collection it holds | | [Exclusivity](11-values-and-references.md#exclusivity) |
| E1102 | A span parameter passed by value | machine: `&` | [Spans](11-values-and-references.md#spans) |
| E1103 | A span, function value or reference stored, returned, captured or chosen by an expression, a span in parentheses, or a span or function type written outside a parameter's own type; the label names the escape | machine, for a span in parentheses: remove them | [Value semantics](11-values-and-references.md#value-semantics) |

## 12 Functions as parameters

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1201 | A write of a captured variable inside an inline function: an assignment, `&mutable`, a mutating method or `for &mutable` | | [Captures](12-functions-as-parameters.md#captures) |
| E1202 | A method used as a value, a script's or a built-in type's | manual: an inline function that calls it | [Function types and values](12-functions-as-parameters.md#function-types-and-values) |
| E1203 | `&` or `&mutable` on a parameter of a function type, a function's, a method's, an inline function's or a function type's | machine: remove the marker | [Function types and values](12-functions-as-parameters.md#function-types-and-values) |

## 13 Interfaces

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1301 | A value whose type does not satisfy the interface it converts to; the member missing or different is named. Also an interface value converted to another interface, a distinct type of an interface given where that interface is expected (its note the conversion to the base), and an optional, a result or an untyped constant written as a conversion | | [Satisfying an interface](13-interfaces.md#satisfying-an-interface) |
| E1302 | Two members of one interface with the same name | | [Interface definitions](13-interfaces.md#interface-definitions) |
| E1303 | A member of an interface that is not a method | | [Interface definitions](13-interfaces.md#interface-definitions) |

## 14 Generics

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1401 | A type parameter the call does not let the compiler infer | manual: write the type arguments, each parameter's name a placeholder (*pending user review, 03 R18*) | [Type arguments](14-generics.md#type-arguments) |
| E1402 | A type parameter inferred as two different types, both named | | [Type arguments](14-generics.md#type-arguments) |
| E1403 | A type argument that does not meet a constraint; the missing method or operator is named | | [Type arguments](14-generics.md#type-arguments) |
| E1404 | An operation in a generic body that its constraints do not allow | machine: add the constraint | [Constraints](14-generics.md#constraints) |
| E1405 | A wrong number of type arguments | | [Type parameters](14-generics.md#type-parameters) |
| E1406 | A generic type written without its type arguments | | [Type parameters](14-generics.md#type-parameters) |
| E1407 | A method of a generic type whose receiver does not restate the type parameters | machine: `stack[T].push` | [Type parameters](14-generics.md#type-parameters) |
| E1408 | *Pending user review (plans/006-abstraction 03 R6).* A constraint that is none (a type that is no interface; a name of no type is E0315), a constraint named twice on one type parameter, or two interface constraints of one parameter with a member of one name and different signatures; at the constraint's name, its note saying which | | [Constraints](14-generics.md#constraints) |
| E1409 | *Pending user review (03 R8).* Type parameters on a definition that takes none in this version: an alias, a function type, a distinct type, an interface, a constant, or a method's own beside its type's; at the type parameters | | [Type parameters](14-generics.md#type-parameters) |

## 15 Vectors and matrices

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1501 | A swizzle that names a component twice, assigned | | [Components and swizzles](15-vectors-and-matrices.md#components-and-swizzles) |
| E1502 | A swizzle that mixes `xyzw` and `rgba` names | | [Components and swizzles](15-vectors-and-matrices.md#components-and-swizzles) |
| E1503 | A component the vector does not have | | [Components and swizzles](15-vectors-and-matrices.md#components-and-swizzles) |
| E1504 | A constructor given too many or too few components | | [Construction](15-vectors-and-matrices.md#construction) |

## 16 Type definitions

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1601 | A type definition that depends on itself; labels on every definition in the cycle | | [Aliases](16-type-definitions.md#aliases) |
| E1602 | `distinct` before something that is not a type | | [Distinct types](16-type-definitions.md#distinct-types) |

## 17 Modules

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1701 | An import after a definition in its file | machine: move it to the top | [Imports](17-modules.md#imports) |
| E1702 | A module path the resolver finds nothing for | | [Modules and files](17-modules.md#modules-and-files) |
| E1703 | A module path that is both a file and a directory of files | | [Modules and files](17-modules.md#modules-and-files) |
| E1704 | A module path naming a file that belongs to a directory module the program also imports | | [Modules and files](17-modules.md#modules-and-files) |
| E1705 | A selectively imported name the module does not have or does not export; the note says which | | [Imports](17-modules.md#imports) |
| E1706 | A second import of the same form of one module in a file | machine: remove it, adding the names it lists that no earlier list has to the first list, or writing the first import's name at each use of its own name | [Imports](17-modules.md#imports) |
| E1707 | `from m import a`, the spelling of other languages | machine: `import m { a }` | [Imports](17-modules.md#imports) |
| E1708 | An exported method of a private type | | [Export](17-modules.md#export) |
| E1709 | A private type in an exported definition's signature; *pending user review (plans/006-abstraction 03 R9):* a private interface as an exported generic's constraint | machine: export the type | [Export](17-modules.md#export) |
| E1710 | `export` before an import or a definition in a function body | | [Export](17-modules.md#export) |
| E1711 | An import cycle; labels on each other import in it | | [The import graph](17-modules.md#the-import-graph) |
| E1712 | A module path that is reserved or taken: `math`, `strings`, or a host module's | | [The import graph](17-modules.md#the-import-graph) |
| E1713 | A name reached through a module that the module does not export or does not have; the note says which | | [Imports](17-modules.md#imports) |
| E1714 | An import with both `as` and a list of names | | [Imports](17-modules.md#imports) |
| E1715 | A module's name used where a value or a type goes; the note says it is reached through its exports | | [Imports](17-modules.md#imports) |
| W1701 | An import whose module nothing in the file uses | machine: remove it | [Imports](17-modules.md#imports) |
| W1702 | A selectively imported name that nothing uses | machine: remove it | [Imports](17-modules.md#imports) |

## 18 Compile-time evaluation

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1801 | A constant expression that reaches a host function, `emit` or a coroutine; labels on each call of the stack | | [Calls at compile time](18-compile-time-evaluation.md#calls-at-compile-time) |
| E1802 | A compile-time call or slice that traps, naming the trap; labels on the calls of the stack | | [Traps and limits](18-compile-time-evaluation.md#traps-and-limits) |
| E1803 | A constant or a field's default whose value is or holds an interface value, or is a result (`T or E`, pending the user's review); the note names the place, or says to unwrap the result | | [What a constant can hold](18-compile-time-evaluation.md#what-a-constant-can-hold) |

## 19 Annotations

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E1901 | An annotation the host has not registered | manual: the nearest registered name, when one is close | [Checking](19-annotations.md#checking) |
| E1902 | An annotation on a declaration its registration does not allow; the note lists the ones it does | | [Checking](19-annotations.md#checking) |
| E1903 | `@name()` with nothing in the parentheses | machine: remove them | [Writing an annotation](19-annotations.md#writing-an-annotation) |
| E1904 | A positional annotation argument after a named one | | [Writing an annotation](19-annotations.md#writing-an-annotation) |
| E1905 | An annotation parameter with no default and no argument | | [Checking](19-annotations.md#checking) |
| E1906 | A named argument the annotation does not have | | [Checking](19-annotations.md#checking) |
| E1907 | An annotation parameter given twice | | [Checking](19-annotations.md#checking) |
| E1908 | More positional arguments than the annotation has parameters | | [Checking](19-annotations.md#checking) |
| E1909 | An annotation twice on one declaration, not registered as repeatable | | [Where annotations go](19-annotations.md#where-annotations-go) |
| E1910 | An annotation on what is no declaration of the module's (a local, a statement, an import, a type, a result), or with no declaration after it | | [Where annotations go](19-annotations.md#where-annotations-go) |

## 20 The host

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E2001 | An assignment to a property that has no setter | | [Properties](20-the-host.md#properties) |
| E2002 | A property's value changed in place: as a `&mutable` argument, a mutable method's receiver or a `&mutable` loop's or binding's collection, or by assigning an element of its dynamic array or a key of its map | manual: through a local | [Properties](20-the-host.md#properties) |
| E2003 | An event called without `emit` | machine: insert `emit`, where the call is a whole statement | [Events and emit](20-the-host.md#events-and-emit) |
| E2004 | `emit` of something that is not an event | manual: remove `emit` | [Events and emit](20-the-host.md#events-and-emit) |
| E2005 | An event used as a value, or `emit` where a value is expected | | [Events and emit](20-the-host.md#events-and-emit) |
| E2006 | A required entry point the host registered that the root module does not have | | [Entry points](20-the-host.md#entry-points) |
| E2007 | An entry point whose signature is not the one the host registered; the note shows that one | | [Entry points](20-the-host.md#entry-points) |

## 23 Coroutines

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E2301 | A call of an async function or method without `await` or `async` | machine, inside an async function: insert `await` | [Async functions](23-coroutines.md#async-functions) |
| E2302 | `await` outside an async function, an inline function's body included | | [Async functions](23-coroutines.md#async-functions) |
| E2303 | A task dropped: `async f()`, or a call of an awaitable host function, as a statement | machine: `_ = `; for an awaitable, also manual: insert `await` | [Starting a task](23-coroutines.md#starting-a-task), [Host awaitables](23-coroutines.md#host-awaitables) |
| E2304 | `async f()`, or a call of an awaitable host function, outside an async function | | [Starting a task](23-coroutines.md#starting-a-task) |
| E2305 | A cycle of in-place awaits, at the `await` that closes it; labels on the cycle's other `await`s | manual: `await async` | [Awaiting in place](23-coroutines.md#awaiting-in-place) |
| E2306 | A parameter of an async function that is not by value: `&`, `&mutable`, a span or a function value | | [Async functions](23-coroutines.md#async-functions) |
| E2307 | An `await` while a reference is live: after a reference argument of the same call, in a `for &` or `for &mutable` body, or in the value of a compound assignment through a mutable async method's `this`; a label on the reference | | [What may be live across an await](23-coroutines.md#what-may-be-live-across-an-await) |
| E2308 | `await` or `async` in a `defer` block | | [Cancellation](23-coroutines.md#cancellation) |
| E2309 | A `mutable` async method started as a task, or called on anything but `this` | | [Async methods](23-coroutines.md#async-methods) |
| E2310 | `await` of something that is not a call of an async function or method, a task or a `race()`; `async` before a call of a function that is not async | | [Awaiting in place](23-coroutines.md#awaiting-in-place) |
| E2311 | An async function type, or an async function or method passed as a function value | | [Not in this version](23-coroutines.md#not-in-this-version) |
| E2312 | An async interface member | | [Not in this version](23-coroutines.md#not-in-this-version) |

## 99 Implementation limits

| Code | Meaning | Defined in |
|---|---|---|
| E9901 | An integer literal of `2^128` or more | [Integer literals](01-lexical.md#integer-literals) |
| E9902 | An integer constant expression with an intermediate magnitude of `2^128` or more | [Constants](02-declarations-and-scopes.md#constants) |
| E9903 | A constant whose computation goes past compile-time evaluation's recursion, step, memory or nesting limit; the message names the limit | [Traps and limits](18-compile-time-evaluation.md#traps-and-limits) |
| E9904 | A compilation whose sources reach 2^31 bytes, each file counting one byte more for its end; reported at the start of the file that reaches it, which is kept with no text. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9905 | More than 10,000 diagnostics in one compilation, or (*pending user review, AQ595*) more than 4 MiB of their text, every part of each counted: the next error is reported as E9905, at its own position, and every later diagnostic is dropped. A warning past the limit is dropped without a report, since a warning never stops a module compiling. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9906 | Interpolations nested more than 16 deep, reported at the 17th `{` | [Interpolation](01-lexical.md#interpolation) |
| E9907 | A part of the program nested more than 256 levels deep, reported at the first token of the first part at level 257 | [Nesting](grammar.md#nesting) |
| E9908 | A function whose intermediate form, the compiler's IR, would hold more than 4,096 operands plus 32 for each byte of its source, from its name to its closing `}`, block arguments included, counted as each edge to a join records its construct's written variables. It is reported at the function's name, and the function is not built further. A constant's expression that calls is compiled for its run ([18](18-compile-time-evaluation.md)) as a function of no parameters, whose limits these are, reported at the expression with a note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9909 | A function that needs more than 255 registers at once. Each value live at once takes one, and so does a constant an instruction reads from a register, at that instruction; a call's arguments or results take consecutive registers above every register in use there. Reported at the function's name. A constant's expression that calls is compiled for its run ([18](18-compile-time-evaluation.md)) as a function of no parameters, whose limits these are, reported at the expression with a note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9910 | A function with more than 255 parameters, a method's receiver and an inline function's captures counted among them, or more than 255 results with its `&mutable` parameters' write-backs, a result's success values counted as results ([08](08-optionals-and-results.md#results)). Reported at the function's name. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9912 | A function whose bytecode would pass 2^30 words, a branch's reach. Reported at the function's name. A constant's expression that calls is compiled for its run ([18](18-compile-time-evaluation.md)) as a function of no parameters, whose limits these are, reported at the expression with a note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9913 | A program whose bytecode would pass 4 GiB, or hold more than 2^24 records, text forms or formats, the ones its interpolations need, or a constant map whose bytes, or the block it is loaded into, would pass 4 GiB, counted on the program as written, so the optimizer never changes the verdict. Reported at the entry's name, or at the first function's when there is no entry. In a constant's compile-time program ([18](18-compile-time-evaluation.md)), which grows as its runs need, it is also an interface first met after 65,536 other signatures of that program, whose member a member call cannot name: a limit of that program alone, which the final program, its interfaces' members named first, does not meet; reported at the constant's expression, its note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9914 | A struct with more than 65,535 fields. Reported at the struct's name. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9915 | A struct, an enum with payloads or an optional whose size, as 06, 07 and 20 lay it out, would reach 2^31 bytes. Reported at the name of the first struct or enum, in containment order, that reaches it, the structs that hold it not reported again, or at a written optional type that reaches it where no struct or enum holds it: a local's, a parameter's, a result's or a type definition's. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9916 | A function whose places for the struct values live at once, as E9917 counts those, would need 2^31 bytes or more of its frame's memory, each laid out at its alignment. Reported at the function's name. A constant's expression that calls is compiled for its run ([18](18-compile-time-evaluation.md)) as a function of no parameters, whose limits these are, reported at the expression with a note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9917 | A function needing more than 32,762 places for its struct values: for each struct type, the most of its values live at once; then one for each struct parameter and result, and for what an inline function captures; and one for each place inside those that a reference reaches, each field by itself and the elements of one array, fixed array, map or span together. Two values of one struct type whose lives do not meet share a place, so a function's length alone never reaches it. Reported at the function's name. A constant's expression that calls is compiled for its run ([18](18-compile-time-evaluation.md)) as a function of no parameters, whose limits these are, reported at the expression with a note naming the constant's compile-time program (pending the user's review). Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9918 | A type that nests more than 64 deep: a struct is 1 more than its deepest field, an enum with payloads or an optional 2 more than the deepest value it holds, its record and its case's or its value's payload, a fixed array 1 more than its element, a dynamic array or a map 1 whatever it holds, since its elements are elsewhere (so a type that holds an array of itself is finite), and a scalar, an enum without payloads among them, adds none; so a struct of scalar fields alone, or of none, is 1 deep, and `?int` 2. Reported at the name of the first struct or enum, in containment order, that reaches 65, the structs that hold it not reported again, or at a written optional type that reaches it where no struct or enum holds it: a local's, a parameter's, a result's or a type definition's. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9919 | An enum with more than 65,535 cases. Reported at the enum's name. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9920 | Retired in 005/06-2c: a constant string of 2^31 bytes or more. Compile-time evaluation's memory limit (E9903, 2^26 bytes over a compile) stops every fold long before it, and E9904 keeps every literal below it | [Strings](10-strings.md#strings) |
| E9921 | A format specifier whose width or precision is more than 65,535. Reported at that part of the specifier: the width with its leading `0`, or the `.` and the precision. A specifier with both over is two errors | [Format specifiers](10-strings.md#format-specifiers) |
| E9922 | An interface with more than 256 members, or a program whose interfaces' members have more than 65,536 distinct signatures between them, counted in the order the interfaces are defined. Reported at the interface's name, for the signatures at the first interface that passes it. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9923 | *Pending user review (03 R12).* An instance asked for more than 64 instances deep: one asked for by code in no instance is at depth 1, and one first asked for by an instance's body is one deeper than that instance. Reported at the call, through its arguments, or the type that asked, its note the instance and how depth is counted, labelled at the use the chain began at. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9924 | *Pending user review (03 R12).* A program's instances charged more than 1,048,576 bytes and 256 for each byte of the program's source, each instance charged its generic's source from its name to its closing brace, and (*pending user review, AQ562*) its own name's bytes, `stack[int]`. Reported at the call, through its arguments, or the type that asked for the instance that passed it, its note the count of instances and the generic with the most. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |
| E9925 | *Pending user review (plans/006-abstraction 04 R15).* A check the compiler makes by need inside another, a function's body a constant's computation reaches through a type or a method found by its receiver, that would nest past 256 levels: the levels of the place that needs it, of the walk between, and of the deepest part of what it checks, counted as [Nesting](grammar.md#nesting) counts them. Reported at the place whose need would open the check, its note the constant being computed. Shown by the library's tests, not by an example | [Implementation limits](#99-implementation-limits) |

E9904 and E9905 keep a compilation's memory bounded whatever its input: every location of a compilation is below
2^31, and a hostile file can't make the list of diagnostics grow without end, in count or in text: a report may hold a
name or an enum's missing cases as long as the source itself. No example can hold 2^31 bytes of source, 10,001
diagnostics or 4 MiB of them, so the library's tests show these two, and their rows say so.

E9906 and E9907 bound how deeply a program nests, so that no stage of a compiler recurses without bound on a hostile
input: E9906 inside a string, E9907 in everything the grammar nests ([grammar.md](grammar.md#nesting) defines the
levels).

E9908 bounds what one function compiles to. The compiler's intermediate form can grow faster than the source does, as
the square of its size at worst, so a few megabytes of hostile source could ask for billions of operands. The limit
grows with the function's own size, so hostile input costs at most a constant factor more than written code of its
size, and written code stays far below it.

E9909 to E9913 are the bytecode's own limits, which its encoding fixes. A register is a byte, so a function's frame
holds at most 256, one kept for the compiler's own moves. E9909 counts registers as the compiler gives them. Each value
live at once takes one (locals, and the parts of an expression still to be used), and so does a constant an instruction
reads from a register, at that instruction: a `for` loop's step among them, which the loop adds from a register. At a
call, its arguments or results take consecutive registers above every register in use there. So a function needs at
least as many registers as it has values live at once, and near the limit it can need more, where a call's window must
sit above values made while earlier ones held lower registers. A constant the compiler would keep in a register of its
own across a loop is loaded where it is used instead, before E9909 is reported. A call's arguments and results are a
byte's count too (E9910), a branch reaches 2^30 words either way (E9912), and a program's sections are addressed by 32
bits (E9913). There is no limit of a function's own on its constants: each is named by a whole word, so the code's size
bounds them first. Written code stays far below each limit.

E9914, E9915 and E9918 are a struct's limits ([06](06-structs-and-methods.md#struct-definitions)), and E9915 and E9918
an enum's and an optional's too: a field is named in the compiled program by its place, which 16 bits hold, and an
offset into a struct is held in 31 bits. Structs that hold one another can double a size at every level, so a few lines
of source could ask for a struct of 2^40 bytes; the size is computed in 64 bits, saturating, and the first struct past
the limit is the one reported. A type nests at most 64 deep, so that reading or comparing a field takes at most 64 steps
however the types are written, and no program's loader does more than that for each of its accesses. No value's size
causes E9909 (a struct lives in memory, D19).

*Pending user review (plans/006-abstraction 03 R4, AQ453).* A limit an instance's type arguments alone pass, E9915 or
E9918 at a `?T` or a `[N]T`, or E9903 where its folds, charged as its generic's are, pass compile-time evaluation's
memory or steps, is reported at the call or the type that asked for the instance, its note naming the instance and
what passed, once an instance: the generic was checked once, and no limit is a check it failed.

E9919 is an enum's limit ([07](07-enums-and-match.md#enum-definitions)), on its cases as E9914 is on a struct's fields:
a case is named by its place in 16 bits, as a field is.

E9921 bounds what one interpolation writes ([10](10-strings.md#format-specifiers)): with a width and a precision of at
most 65,535, each piece is at most that many bytes past its own text, so a specifier alone can't ask for gigabytes
before a string's length is checked. 65,535 holds every digit a `float64` has, 1,074 after the point.

E9922 bounds what a member call names ([13](13-interfaces.md#interface-values)): its member by its place among its
interface's members, in 8 bits, and the member's signature by its place among the signatures of the program's
interfaces' members, in 16. A member's signature is a function's too, with the receiver its table's function takes
counted among its parameters, so E9910 holds it, at the member's name.

E9916 and E9917 are a function's limits on its structs: its frame's memory is addressed by 31 bits, as a struct's
size is, and the compiled program names each struct value a function holds, and each it reaches by reference, in 16
bits. A struct value lives from its first use to its last, over a whole loop when it is live into one, and two of one
struct type whose lives do not meet share their place in the frame, as two values share a register (E9909). Values of
different struct types never share one, so each type needs as many places as the most of its values live at once.

A compiler has other limits, each of which will be an `E99xx` error rather than a crash, whatever the input: the cases
of an enum, the type parameters of a generic, the length of a fixed array and of a string literal. The stages of
Milestones M4a and M4b that bring those forms set their numbers and give them codes; until then they have none.

## Traps

A trap stops the running entry and reports the trap's name, the source position of the operation that trapped, and
the call stack ([README](README.md#normative-terms)). The position is where the operation is written:

- **an operator's**, its token: in `a + b + c`, the `+` whose addition trapped, and the operator of a compound
  assignment, `+=`, or of `++` and `--`;
- **a conversion's, a built-in function's and a call's**, the call, from the name it calls to its closing
  parenthesis: `int8(x)`, `abs(x)`, `count_down(&mutable exits)`;
- **an `assert`'s**, its call;
- **`budget_exhausted` at a loop's iteration**, the loop's keyword, `while` or `for`, after its label when it has one;
  at a call, as **`stack_overflow`** and a call's **`out_of_memory`** are, the call. *Pending user review
  (plans/007-boundary 06):* where a budget of [work](20-the-host.md#work) ran out, also at an operation that follows its
  data, the operation, and at the entry's own end, the `return` that ended it or the function's closing brace.

Four traps carry a message too, which the report gives after the trap's name: `assertion_failed` the `assert`'s, when
it has one, `none_unwrapped` the `must`'s, `failure_unwrapped` the `must`'s with the error's text form after it
([08](08-optionals-and-results.md#getting-the-value-out)), and `budget_exhausted` which of its budgets ran out, or that
the entry was interrupted.

| Trap | Raised by | Defined in |
|---|---|---|
| `integer_overflow` | Integer `+`, `-`, `*` and their compound and `++`/`--` forms, unary `-` and `abs` of the smallest signed value, and the smallest signed value divided by -1, when the exact result does not fit; per component on integer vectors | [Integers](03-scalars-and-operators.md#integers), [Operators](15-vectors-and-matrices.md#operators) |
| `division_by_zero` | Integer `/` and `%` by zero, per component on integer vectors | [Integers](03-scalars-and-operators.md#integers) |
| `shift_out_of_range` | A shift count that is negative or at least the width of the shifted type | [Bitwise operators and shifts](03-scalars-and-operators.md#bitwise-operators-and-shifts) |
| `conversion_out_of_range` | A conversion whose value the target type can't hold, including a float NaN or infinity converted to an integer, an integer converted to an enum that has no case for it, and a vector component | [Conversions](03-scalars-and-operators.md#conversions), [Enums without payloads](07-enums-and-match.md#enums-without-payloads), [Construction](15-vectors-and-matrices.md#construction) |
| `index_out_of_bounds` | An index, slice or byte offset outside its array, span or string | [Indexing and slicing](09-arrays-and-maps.md#indexing-and-slicing) |
| `array_empty` | `pop()` on an empty array, and `race()` on an empty array of tasks | [Operations](09-arrays-and-maps.md#operations), [race](23-coroutines.md#race) |
| `none_unwrapped` | `must` on an empty optional | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| `failure_unwrapped` | `must` on a failed result | [Getting the value out](08-optionals-and-results.md#getting-the-value-out) |
| `string_boundary` | A string slice whose end falls inside a character's bytes | [Strings](10-strings.md#strings) |
| `invalid_step` | A `for` whose `by` step is zero when the loop starts | [Iteration](09-arrays-and-maps.md#iteration) |
| `empty_separator` | `split` with an empty separator | [Strings](10-strings.md#strings) |
| `negative_count` | A count below zero where a count is required: an array's `reserve`, `strings.repeat` | [Operations](09-arrays-and-maps.md#operations), [Case, repeating, joining and padding](22-strings.md#case-repeating-joining-and-padding) |
| `assertion_failed` | An `assert` whose condition is false | [assert](04-statements.md#assert) |
| `deadlock` | An entry of a coroutine root that ends with the root unfinished and no wait on a host awaitable pending under it, reported at the root task's `await` | [A root nothing can wake](23-coroutines.md#a-root-nothing-can-wake) |
| `task_gone` | An `await` of a task that was cancelled, or whose results an earlier `await` took; a `race()` with such a task, or whose tasks all became gone while it waited | [Awaiting a task](23-coroutines.md#awaiting-a-task), [race](23-coroutines.md#race) |
| `stack_overflow` | A call deeper than the host's recursion limit | [Limits the host sets](05-functions.md#limits-the-host-sets) |
| `budget_exhausted` | An entry that runs out of the budget of steps or of work the host gave it, or that the host interrupts | [Limits the host sets](05-functions.md#limits-the-host-sets), [Work](20-the-host.md#work) |
| `out_of_memory` | A value, or a call's frame, that needs memory the host's allocator does not give | [Limits the host sets](05-functions.md#limits-the-host-sets) |

`stack_overflow`, `budget_exhausted` and `out_of_memory` depend on the host's configuration, and a host function may
trap with a host trap of its own, named `module.name` ([Host traps](20-the-host.md#host-traps)); those are the only
traps whose occurrence depends on the host. Host traps are the host's, so this catalogue does not list them; the
runner's test host has one, `test.refused` ([README](README.md#the-runners-test-host)).
