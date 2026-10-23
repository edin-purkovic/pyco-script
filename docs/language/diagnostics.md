# Diagnostics

The catalogue of every diagnostic code and every trap. A diagnostic's shape (its ranges, labels, notes and fixes) and
its JSON form are defined in the [README](README.md#diagnostics); each entry below links to the section that defines
the rule and shows an example that triggers it.

## Codes

- `E` and four digits is an **error**: the module does not compile. `W` and four digits is a **warning**: the module
  compiles and runs exactly as it would without it.
- The first two digits name the chapter that defines the code: `01` lexical structure, `02` declarations and scopes,
  `03` scalars and operators, `04` statements, `05` functions. Later chapters continue the series, and `99` is the
  implementation limits.
- A code is never reused and never renumbered. A code that is retired stays in this file, marked retired, so its
  number is never given to anything else. No code has been retired.

## Errors and warnings together

- **A module that has an error reports no warnings.** Warnings are about programs that run; while a module has errors
  they would only be noise.
- **One mistake is reported once.** A construct in error (an undefined name, a parameter without a type, an operation
  on mismatched types) takes an error type that is accepted wherever any type is, so nothing that depends on it is
  reported again. Every independent error is reported.
- **A host may treat warnings as errors.** A warning treated that way keeps its `W` code.

## Fixes

A fix is a list of edits, each a range and its replacement. A fix marked `machine` is always correct to apply as it
is, and tools may apply it without asking: it never changes what a correct program means. A fix marked `manual` is a
suggestion an author has to check, usually because it has to guess what was meant. In the tables below, "fix" names
what the fix does, and which kind it is.

## 01 Lexical structure

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0101 | Source text that is not valid UTF-8 | | [Source text](01-lexical.md#source-text) |
| E0102 | A NUL byte in the source | | [Source text](01-lexical.md#source-text) |
| E0103 | A carriage return not followed by a line feed | machine: replace it with a line feed | [Source text](01-lexical.md#source-text) |
| E0104 | A non-ASCII character outside a string, a character literal or a comment | | [Source text](01-lexical.md#source-text) |
| E0105 | An unexpected character, one that starts no token | | [Tokens](01-lexical.md#tokens) |
| E0106 | A `;` | machine: remove it, or replace it with a line break between two statements | [How statements end](01-lexical.md#how-statements-end) |
| E0107 | A decimal literal with a leading zero, such as `017` | manual: remove the leading zeros | [Integer literals](01-lexical.md#integer-literals) |
| E0108 | A `_` in a numeric literal that is not between two digits | machine: remove it | [Integer literals](01-lexical.md#integer-literals) |
| E0109 | A numeric literal that runs into letters or digits it can't hold, such as `12px` or `0b102`, or a `0x` or `0b` with no digit after it | | [Integer literals](01-lexical.md#integer-literals) |
| E0110 | An upper-case `0X`, `0B` or exponent `E` | machine: lower case | [Integer literals](01-lexical.md#integer-literals) |
| E0111 | A malformed float literal, such as `.5`, `5.` or `1e` | machine where the meaning is clear: `0.5`, `5.0` | [Float literals](01-lexical.md#float-literals) |
| E0112 | A string literal with no closing quote on its line | | [String literals](01-lexical.md#string-literals) |
| E0113 | An unknown escape sequence, such as `\d` | | [String literals](01-lexical.md#string-literals) |
| E0114 | An escape of a value it can't have: `\x80` to `\xFF`, a surrogate, a value above `\u{10FFFF}`, a malformed `\u{}` | | [String literals](01-lexical.md#string-literals) |
| E0115 | A `}` in a string that closes no interpolation | machine: `}}` | [Interpolation](01-lexical.md#interpolation) |
| E0116 | An empty `{}`, or an interpolation not closed on its line or in its string | | [Interpolation](01-lexical.md#interpolation) |
| E0117 | A character literal holding more than one character | manual: double quotes | [Character literals](01-lexical.md#character-literals) |
| E0118 | An empty or unterminated character literal | | [Character literals](01-lexical.md#character-literals) |
| E0119 | A reserved word used as a name | | [Keywords](01-lexical.md#keywords) |
| E0120 | `//` or `/*`, which are not comments in Pyco | machine: `#` | [Comments](01-lexical.md#comments) |
| E0121 | A syntax error: text that fits no rule of the grammar, naming what was expected and what was found | | [Syntax errors](01-lexical.md#syntax-errors) |
| E0122 | A line that starts with a binary operator | machine: move the operator to the end of the previous line | [How statements end](01-lexical.md#how-statements-end) |
| E0123 | A second statement on a line where one has just ended | machine: a line break | [How statements end](01-lexical.md#how-statements-end) |
| E0124 | A block's `{` not on the line of its header | machine: join the lines | [How statements end](01-lexical.md#how-statements-end) |
| E0125 | An `else` not on the line of the `}` before it | machine: join the lines | [How statements end](01-lexical.md#how-statements-end) |

## 02 Declarations and scopes

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0201 | A name declared while the same name is already visible, the label pointing at the other declaration | manual: for a local, `=` in place of `:=` | [The shadowing ban](02-declarations-and-scopes.md#the-shadowing-ban) |
| E0202 | A name that is not declared | manual: `:=` in place of `=`, for an assignment | [Assignment](02-declarations-and-scopes.md#assignment) |
| E0203 | A name used before its declaration, the label pointing at the declaration | | [Blocks and scopes](02-declarations-and-scopes.md#blocks-and-scopes) |
| E0204 | An assignment to a constant | | [Assignment](02-declarations-and-scopes.md#assignment) |
| E0205 | A local declared with a written type, `x: int = 5` or `x: int` | machine: `x := int(5)`, `x := int(0)` | [Local declarations](02-declarations-and-scopes.md#local-declarations) |
| E0206 | A constant whose name is not in UPPER_SNAKE case (with an optional leading `_`) | machine (manual on a collision): rename | [Names](02-declarations-and-scopes.md#names) |
| E0207 | A name, other than a constant's, that is not in snake_case | machine (manual on a collision): rename | [Names](02-declarations-and-scopes.md#names) |
| E0208 | A name containing `__` | manual: rename | [Names](02-declarations-and-scopes.md#names) |
| E0209 | A constant whose expression is not a constant expression | | [Constants](02-declarations-and-scopes.md#constants) |
| E0210 | A constant that depends on itself, labels on every definition in the cycle | | [Constants](02-declarations-and-scopes.md#constants) |
| E0211 | A typed constant written `NAME :: T = value` | machine: `NAME :: T(value)` | [Constants](02-declarations-and-scopes.md#constants) |
| E0212 | A function defined inside a function body | | [Constants](02-declarations-and-scopes.md#constants) |
| E0213 | A `:=` declaration or a statement at the module level | manual: a constant, for a declaration whose value is constant | [The module level](02-declarations-and-scopes.md#the-module-level) |
| W0201 | A local that is never read and never assigned | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |
| W0202 | A local that is assigned but never read | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |
| W0203 | A private module-level definition that nothing uses | | [Unused declarations](02-declarations-and-scopes.md#unused-declarations) |

## 03 Scalars and operators

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0301 | The operands of a binary operator (or a range's bounds) have different types, the labels naming each type | manual: a conversion | [Operand types](03-scalars-and-operators.md#operand-types) |
| E0302 | An operator applied to a type it is not defined for; the note names the likely intent | manual: `x == 0` for `!` on an integer | [Operand types](03-scalars-and-operators.md#operand-types) |
| E0303 | Unary `-` on an unsigned type | manual: `0 - x` or `wrapping_neg(x)` | [Integers](03-scalars-and-operators.md#integers) |
| E0304 | A constant that does not fit the type it takes, an integer constant not exactly representable in the float type it takes, or a conversion of a constant that would trap | | [Untyped constants](03-scalars-and-operators.md#untyped-constants) |
| E0305 | A float constant where an integer type is required | | [Untyped constants](03-scalars-and-operators.md#untyped-constants) |
| E0306 | An integer division or remainder by a constant zero | | [Integers](03-scalars-and-operators.md#integers) |
| E0307 | A constant shift count out of range: negative, or at least the width of a typed left operand | | [Bitwise operators and shifts](03-scalars-and-operators.md#bitwise-operators-and-shifts) |
| E0308 | A constant expression on typed operands whose result does not fit their type | | [Constant expressions](03-scalars-and-operators.md#constant-expressions) |
| E0309 | A constant expression whose value is an infinity or NaN | | [Constant expressions](03-scalars-and-operators.md#constant-expressions) |
| E0310 | A conversion of a number to `bool` | machine: `x != 0` | [Conversions](03-scalars-and-operators.md#conversions) |
| E0311 | A chain of comparisons, such as `low < value < high` | machine: `low < value && value < high` | [Precedence](03-scalars-and-operators.md#precedence) |
| E0312 | Operators that may not be combined without parentheses | machine: the parentheses C would read | [Precedence](03-scalars-and-operators.md#precedence) |
| E0313 | `and`, `or` or `not` used as an operator | machine: `&&`, `\|\|`, `!` | [Logic](03-scalars-and-operators.md#logic) |
| E0314 | `**`, which is not an operator; the note points to `math.pow` | | [Floats](03-scalars-and-operators.md#floats) |
| E0315 | An unknown type name | machine for the known spellings: `uint32` for `uint`, `float64` for `double`, and so on | [Type names](03-scalars-and-operators.md#type-names) |
| E0316 | A value of one type where another is required: an assigned or returned value | | [Operand types](03-scalars-and-operators.md#operand-types) |

## 04 Statements

| Code | Meaning | Fix | Defined in |
|---|---|---|---|
| E0401 | A condition that is not a `bool` | manual: `x != 0` for an integer | [if](04-statements.md#if) |
| E0402 | An expression statement that has no effect | manual: `x = 1` for `x == 1` | [Expression statements](04-statements.md#expression-statements) |
| E0403 | A call statement that drops the value it returns | machine: `_ = ` | [Expression statements](04-statements.md#expression-statements) |
| E0404 | `_` read as a value, or declared with `:=` | machine: `_ = value` for `_ := value` | [Discarding a result](04-statements.md#discarding-a-result) |
| E0405 | `break` or `continue` outside a loop | | [break and continue](04-statements.md#break-and-continue) |
| E0406 | A `break` or `continue` naming a label no enclosing loop has | | [Labels](04-statements.md#labels) |
| E0407 | A loop reusing the label of a loop that encloses it | | [Labels](04-statements.md#labels) |
| E0408 | An assignment to a loop variable | | [for](04-statements.md#for) |
| E0409 | Range bounds that are not integers | | [for](04-statements.md#for) |
| E0410 | `..`, which is not a range operator | manual: `..<` or `..=` | [for](04-statements.md#for) |
| E0411 | A C-style `for init; condition; step` loop | machine for a counting loop: a range | [for](04-statements.md#for) |
| E0412 | `for { }` without a range | machine: `while { }` | [for](04-statements.md#for) |
| E0413 | An assignment to something that is not a variable | | [Assignment](04-statements.md#assignment) |
| E0414 | A prefix `++` or `--` | machine: postfix | [Increment and decrement](04-statements.md#increment-and-decrement) |
| E0415 | `++` or `--` used as an expression | | [Increment and decrement](04-statements.md#increment-and-decrement) |
| E0416 | A `return`, `break` or `continue` that would leave a deferred block | | [defer](04-statements.md#defer) |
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
| E0505 | A call with the wrong number of arguments, the label pointing at the definition | | [Calls](05-functions.md#calls) |
| E0506 | An argument of the wrong type, the label pointing at the parameter | | [Calls](05-functions.md#calls) |
| E0507 | An assignment to a by-value parameter | manual: make it `&mutable`, or copy it into a local | [Parameters](05-functions.md#parameters) |
| E0508 | A `&mutable` argument without its marker | machine: insert `&mutable` | [Parameters](05-functions.md#parameters) |
| E0509 | A `&mutable` marker on an argument whose parameter is not `&mutable` | machine: remove it | [Parameters](05-functions.md#parameters) |
| E0510 | A `&mutable` argument that is not an assignable variable | | [Parameters](05-functions.md#parameters) |
| E0511 | A variable passed as `&mutable` and again by reference in the same call | | [Parameters](05-functions.md#parameters) |
| E0512 | An assignment to a `&` parameter | manual: make it `&mutable` | [Parameters](05-functions.md#parameters) |
| E0513 | A parameter without a type | | [Definitions](05-functions.md#definitions) |
| E0514 | A call returning several values, or none, used as one value; or a call returning none discarded with `_ =` | | [Multiple results](05-functions.md#multiple-results) |
| E0515 | A destructuring whose number of names differs from the number of results | | [Multiple results](05-functions.md#multiple-results) |
| E0516 | A default parameter value, which this version does not have | | [Definitions](05-functions.md#definitions) |
| E0517 | A named argument, which this version does not have | | [Calls](05-functions.md#calls) |
| E0518 | `->` before a result type | machine: remove it | [Definitions](05-functions.md#definitions) |
| E0519 | A parameter written `name: type` | machine: remove the colon | [Definitions](05-functions.md#definitions) |
| E0520 | `fn`, `func`, `fun` or `def` in place of `function` | machine: `function` | [Definitions](05-functions.md#definitions) |
| E0521 | A call of something that is not a function | | [Calls](05-functions.md#calls) |
| E0522 | A bare `&` before an argument | machine: `&mutable` for a `&mutable` parameter, otherwise remove it | [Parameters](05-functions.md#parameters) |
| E0523 | A single result type in parentheses | machine: remove them | [Definitions](05-functions.md#definitions) |
| W0501 | A parameter the function never uses | manual: start its name with `_` | [Parameters](05-functions.md#parameters) |

## 99 Implementation limits

| Code | Meaning | Defined in |
|---|---|---|
| E9901 | An integer literal of `2^128` or more | [Integer literals](01-lexical.md#integer-literals) |
| E9902 | An integer constant expression with an intermediate magnitude of `2^128` or more | [Constants](02-declarations-and-scopes.md#constants) |

A compiler has other limits, each of which will be an `E99xx` error rather than a crash, whatever the input: how
deeply expressions and blocks nest, the parameters and results of one function, the locals of one function, the
length of a string literal, and the size of a source file. Milestone M3 sets their numbers and gives them codes and
examples; until then they have no codes.

## Traps

A trap stops the running entry and reports the trap's name, the source position of the operation that trapped, and
the call stack ([README](README.md#normative-terms)).

| Trap | Raised by | Defined in |
|---|---|---|
| `integer_overflow` | Integer `+`, `-`, `*` and their compound and `++`/`--` forms, unary `-` and `abs` of the smallest signed value, and the smallest signed value divided by -1, when the exact result does not fit | [Integers](03-scalars-and-operators.md#integers) |
| `division_by_zero` | Integer `/` and `%` by zero | [Integers](03-scalars-and-operators.md#integers) |
| `shift_out_of_range` | A shift count that is negative or at least the width of the shifted type | [Bitwise operators and shifts](03-scalars-and-operators.md#bitwise-operators-and-shifts) |
| `conversion_out_of_range` | A conversion whose value the target type can't hold, including a float NaN or infinity converted to an integer | [Conversions](03-scalars-and-operators.md#conversions) |
| `assertion_failed` | An `assert` whose condition is false | [assert](04-statements.md#assert) |
| `stack_overflow` | A call deeper than the host's recursion limit | [Limits the host sets](05-functions.md#limits-the-host-sets) |
| `budget_exhausted` | An entry that runs out of the step budget the host gave it | [Limits the host sets](05-functions.md#limits-the-host-sets) |

`stack_overflow` and `budget_exhausted` are the only traps whose occurrence depends on the host's configuration.
