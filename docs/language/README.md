# The Pyco language

Pyco is a statically typed scripting language for embedding in game engines and tools. A script always compiles to
optimized bytecode, which a register VM runs. This directory is the language specification: the contract the
compiler, the VM and every test are built against.

## Chapters

| # | Chapter | What it covers |
|---|---|---|
| 01 | [Lexical structure](01-lexical.md) | Source text, comments, identifiers, keywords, literals, operators, how statements end |
| 02 | [Declarations and scopes](02-declarations-and-scopes.md) | `::`, `:=` and `=`, blocks and scopes, the shadowing ban, constants, names, unused declarations |
| 03 | [Scalars and operators](03-scalars-and-operators.md) | `bool`, the integer and float types, conversions, every operator, the scalar built-ins, formatting |
| 04 | [Statements](04-statements.md) | Expression statements, assignment, `if`, the ternary, loops, labels, `defer`, `assert`, unreachable code |
| 05 | [Functions](05-functions.md) | Definitions, parameters and references, calls, returns and multiple results, recursion |
| 06 | [Structs and methods](06-structs-and-methods.md) | Struct definitions, default values, literals, fields, methods and `this` |
| 07 | [Enums and match](07-enums-and-match.md) | Enums with and without payloads, `match`, patterns, exhaustiveness |
| 08 | [Optionals](08-optionals.md) | `?T`, `none`, unwrapping with `if`, `??`, `unwrap()` and `?.` |
| 09 | [Arrays and maps](09-arrays-and-maps.md) | `[]T`, `[N]T`, `[K: V]`, their operations, and iteration |
| 10 | [Strings](10-strings.md) | Strings, format specifiers, and the text form of every value |
| 11 | [Values and references](11-values-and-references.md) | Copying and destroying, equality, exclusivity, spans |
| 12 | [Functions as parameters](12-functions-as-parameters.md) | Function types, inline functions, captures |
| 13 | [Interfaces](13-interfaces.md) | Interface definitions, implicit satisfaction, interface values |
| 14 | [Generics](14-generics.md) | Type parameters, constraints, inference |
| 15 | [Vectors and matrices](15-vectors-and-matrices.md) | `vec2` to `vec4`, `ivec2` to `ivec4`, `quat`, `mat3`, `mat4` |
| 16 | [Type definitions](16-type-definitions.md) | Aliases and distinct types |
| | [Diagnostics](diagnostics.md) | The catalogue of every diagnostic code |

Modules, annotations and the host boundary come with stage 03 of the specification plan; coroutines with stage 04.

## Normative terms

This specification is normative. Its words mean exactly this:

- **must** and **must not** state a rule a conforming compiler or VM enforces.
- **is an error (Ennnn)** means a conforming compiler refuses the program with that diagnostic code. A program with
  an error never runs.
- **is a warning (Wnnnn)** means the compiler reports that code and still compiles the program. A warning never
  changes what a program does. A host may ask for warnings to be treated as errors; a warning treated that way keeps
  its `W` code.
- **traps with `name`** means the operation stops the running entry and reports the trap `name` with the source
  position of the operation that trapped and the call stack. Nothing after the trap runs, and `defer` blocks do not run
  ([04](04-statements.md#defer)). What the host then does with the script is the host's business.

**Every operation is defined for every input.** Nothing in Pyco is undefined, unspecified or implementation-defined:
an operation produces its stated result or traps with a named trap, and the result is the same on every machine, at
every optimization level and in every build configuration. Three traps, `stack_overflow`, `budget_exhausted` and
`out_of_memory`, are the only ones whose occurrence depends on the host's configuration ([05](05-functions.md#limits-the-host-sets)).

## Grammar notation

Grammar is written in ```` ```grammar ```` blocks, in the notation of the Go specification:

```grammar
production  = name "=" [ expression ] "." .
expression  = term { "|" term } .
term        = factor { factor } .
factor      = name | token [ "…" token ] | group | option | repetition .
group       = "(" expression ")" .
option      = "[" expression "]" .
repetition  = "{" expression "}" .
```

`"…"` between two tokens means a range of characters. A token is written in double quotes, or in backquotes when it
holds a double quote (`` `"` ``). Lower-case names are productions; a name that ends in `_character` stands for one
character of a set described in the text.

## Examples

Every rule that an example can show is shown by one, and **every example states its expected result**, so the
examples are a test suite: from milestone M3 on, every example in this directory is compiled and run, unoptimized
and optimized, and the two results must be equal and must match the expectation.

Until a compiler exists the examples are checked by review. From M3 on, the specification's own test suite extracts
every example from these files and runs it as described below, so a reader runs them all with that suite (its command
is in `docs/claude/verification.md`); one example can also be copied into a file of its own and compiled.

An example is a fenced block whose info string is `pyco`:

```pyco
square :: function(value int) int {
    return value * value
}

main :: function() int {
    return square(-7)
}
# expect: 49
```

**Every ```` ```pyco ```` block is an example and is run**; there are no illustration-only Pyco blocks. Each is a
complete module. The runner compiles it with `main` as the module's one entry point (a convention of the runner;
entry points are specified with modules in stage 03) and, if it compiles, calls `main` with no arguments.

The expectations are ordinary `#` comments, so an example is valid Pyco exactly as written and can be copied out:

| Tag | Meaning |
|---|---|
| `# expect: <value>` | The module compiles without errors (any warnings have tags of their own) and `main` returns `<value>`, written in its text form ([10](10-strings.md#the-text-form-of-a-value)). Several results are separated by `, `. A string result is written as a string inside another value is: in double quotes, with `\\`, `\"`, `\n`, `\t`, `\r` and `\0` escaped, any other control character written as `\xNN`, and every other character, braces included, as itself. It sits on a line of its own, once per example. |
| `# expect error E0201 at "text"` | The compiler reports error E0201 whose primary range covers exactly the first occurrence of `text` on this line. |
| `# expect warning W0201 at "text"` | The same for a warning. |
| `# expect trap integer_overflow` | The module compiles without errors, and running `main` traps with `integer_overflow` at an operation on this line. |

- **Finding tags.** A tag is the text from `# expect` to the end of its line, found wherever it stands on the line,
  even where the compiler would read it as part of something else (inside an unterminated string, say). The part of
  the line before the tag is the line's source.
- **Quoted text.** The quoted text is matched literally against the line's source, with no escape processing. It
  may be delimited by `"` or by `'`, so either quote character can be part of it. `at "text" (2)` names the second
  occurrence, `(3)` the third, and so on.
- **`at column N`** in place of a quoted text names the one character at column `N` of the line (or the one byte, for
  invalid UTF-8): for characters a tag can't quote, such as a control character.
- **`at end`** in place of a quoted text means the end of the module: the range is empty and sits after the last
  character.
- **One outcome.** An example with no error tags has exactly one `# expect:` or `# expect trap` tag, because a module
  that compiles always runs.
- **Exactly these.** An example lists every diagnostic the module produces, no more and no fewer. A module that has
  an error reports no warnings ([diagnostics](diagnostics.md#errors-and-warnings-together)), so an example with an
  error lists only errors.
- **The runner's limits.** The runner gives every example a recursion limit, a step budget and an allocator that
  refuses to hold more than 256 MiB at once, so an example that recurses or loops without end, or asks for more memory
  than that, traps with `stack_overflow`, `budget_exhausted` or `out_of_memory` instead of running forever or
  exhausting the machine.

A few rules are about bytes that a Markdown file cannot hold, such as a NUL byte or invalid UTF-8. Those examples
are fenced with the info string `pyco-bytes`. Inside one, `\xNN` (two hexadecimal digits) stands for the byte `NN`
and `\\` for one backslash; any other backslash makes the example malformed. The runner decodes the block
before compiling it, and everything else is as above.

```pyco-bytes
# Every line of this module ends with a carriage return and a line feed.\x0D
main :: function() int {\x0D
    return 1\x0D
}\x0D
# expect: 1
```

## Diagnostics

Every diagnostic has a stable code: `E` and four digits for an error, `W` and four digits for a warning. The first
two digits are the chapter that defines it (`E01xx` in 01, `E02xx` in 02, and so on, with later chapters continuing
the numbering) and `E99xx` are the implementation limits. A code is never reused or renumbered; a retired code stays
reserved in [the catalogue](diagnostics.md).

A diagnostic carries:

- its **code** and **severity** (`error` or `warning`);
- its **primary range**: the exact source text it is about;
- its **message**, one sentence;
- **labels**: secondary ranges with a short message each, such as "first declared here" for a name declared twice;
- **notes**: further sentences, such as the Pyco spelling of an idiom from another language;
- **fixes**: each a message and a list of edits (a range and its replacement text), marked `machine` when applying
  the edits is always correct, or `manual` when they are a suggestion a person or an author must check.

A range is a start and an end position, the end exclusive. A position is given three ways: the byte offset from the
start of the file (from 0), the line (from 1), and the column (from 1, counted in Unicode code points, a tab counting
as one). A compiler reports diagnostics as text for people and, on request, as JSON in exactly this shape. This one is for
the module of the [shadowing example](02-declarations-and-scopes.md#the-shadowing-ban), saved as `player.pyco`:

```json
{
  "diagnostics": [
    {
      "code": "E0201",
      "severity": "error",
      "message": "`count` is already declared",
      "file": "player.pyco",
      "range": {
        "start": { "offset": 67, "line": 4, "column": 9 },
        "end": { "offset": 72, "line": 4, "column": 14 }
      },
      "labels": [
        {
          "file": "player.pyco",
          "range": {
            "start": { "offset": 29, "line": 2, "column": 5 },
            "end": { "offset": 34, "line": 2, "column": 10 }
          },
          "message": "first declared here"
        }
      ],
      "notes": ["Pyco does not allow a name to be declared again while it is visible."],
      "fixes": [
        {
          "message": "assign to the existing `count` instead",
          "applicability": "manual",
          "edits": [
            {
              "file": "player.pyco",
              "range": {
                "start": { "offset": 73, "line": 4, "column": 15 },
                "end": { "offset": 75, "line": 4, "column": 17 }
              },
              "replacement": "="
            }
          ]
        }
      ]
    }
  ]
}
```

Every field is always present; `labels`, `notes` and `fixes` may be empty arrays. Messages are plain text.

## Reading this specification

The chapters build on each other in order. Each states its rules, then shows them. Where a rule exists to catch a
mistake that authors commonly make, coming from another language or from old Pyco Script, the chapter says so and
the diagnostic names the Pyco spelling.
