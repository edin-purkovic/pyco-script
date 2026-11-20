# The Pyco Script language

Pyco Script is a statically typed scripting language for embedding in game engines and tools. A script always compiles
to optimized bytecode, which a register VM runs. This directory is the language specification: the contract the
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
| 08 | [Optionals and results](08-optionals-and-results.md) | `?T`, `none`, `T or E`, `fail`, getting the value out with `if`, `??`, the `else` guard, `must` and `?.`, and `try` |
| 09 | [Arrays and maps](09-arrays-and-maps.md) | `[]T`, `[N]T`, `[K: V]`, their operations, and iteration |
| 10 | [Strings](10-strings.md) | Strings, format specifiers, and the text form of every value |
| 11 | [Values and references](11-values-and-references.md) | Copying and destroying, equality, exclusivity, spans |
| 12 | [Functions as parameters](12-functions-as-parameters.md) | Function types, inline functions, captures |
| 13 | [Interfaces](13-interfaces.md) | Interface definitions, implicit satisfaction, interface values |
| 14 | [Generics](14-generics.md) | Type parameters, constraints, inference |
| 15 | [Vectors and matrices](15-vectors-and-matrices.md) | `vec2` to `vec4`, `ivec2` to `ivec4`, `quat`, `mat3`, `mat4` |
| 16 | [Type definitions](16-type-definitions.md) | Aliases and distinct types |
| 17 | [Modules](17-modules.md) | Modules and their files, imports, `export`, modules together |
| 18 | [Compile-time evaluation](18-compile-time-evaluation.md) | Constant expressions, calls at compile time, what a constant can hold |
| 19 | [Annotations](19-annotations.md) | Writing annotations, where they go, how a host registers and reads them |
| 20 | [The host](20-the-host.md) | Host modules, types and functions, events and `emit`, entry points, batches, state, layouts |
| 21 | [The `math` module](21-math.md) | Every `math` function, to the bit |
| | [The `math` module's results](21-math-results.txt) | The result bits of the functions defined by Pyco Script's own algorithm, on a fixed list of inputs |
| 22 | [The `strings` module](22-strings.md) | Parsing numbers, case, joining and padding, bytes |
| 23 | [Coroutines](23-coroutines.md) | Async functions, `await`, tasks, `race`, cancellation, async entries and host awaitables |
| | [Grammar](grammar.md) | The whole grammar, one production per construct, and how its ambiguities are read |
| | [Diagnostics](diagnostics.md) | The catalogue of every diagnostic code |

## Normative terms

This specification is normative. Its words mean exactly this:

- **must** and **must not** state a rule a conforming compiler or VM enforces.
- **is an error (Ennnn)** means a conforming compiler refuses the program with that diagnostic code. A program with
  an error never runs.
- **is a warning (Wnnnn)** means the compiler reports that code and still compiles the program. A warning never
  changes what a program does. A host may ask for warnings to be treated as errors; a warning treated that way keeps
  its `W` code, and its severity is `error`.
- **traps with `name`** means the operation stops the running entry and reports the trap `name` with the source
  position of the operation that trapped and the call stack. Nothing after the trap runs, and `defer` blocks do not run
  ([04](04-statements.md#defer)). What the host then does with the script is the host's business.

**Every operation is defined for every input.** Nothing in Pyco Script is undefined, unspecified or
implementation-defined: an operation produces its stated result or traps with a named trap, and the result is the same
on every machine, at every optimization level and in every build configuration. Three traps, `stack_overflow`,
`budget_exhausted` and `out_of_memory` ([05](05-functions.md#limits-the-host-sets)), and the traps host functions raise
([20](20-the-host.md#host-traps)), are the only ones whose occurrence depends on the host.

## Grammar notation

Grammar is written in ```` ```grammar ```` blocks, in the notation of the Go specification. The notation itself is
written in it below, in a block marked ```` ```notation ````, since it is no part of Pyco Script's grammar:

```notation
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
character of a set described in the text, and `line_end` for a line ending that ends a statement
([01](01-lexical.md#how-statements-end)). The whole grammar is in [grammar.md](grammar.md), and a chapter's `grammar`
blocks show productions written there, identically.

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

**Every ```` ```pyco ```` block is an example and is run**; there are no illustration-only Pyco Script blocks. Each is a
complete program: one module, or several written as files ([below](#programs-of-several-files)). The runner is a host
([the test host](#the-runners-test-host)): it registers `main` as the one required entry point
([20](20-the-host.md#entry-points)) and, if the program compiles, calls `main` with no arguments. An async `main`
([23](23-coroutines.md)) it drives to its end, turn by turn ([below](#the-runners-test-host)).

The expectations are ordinary `#` comments, so an example is valid Pyco Script exactly as written and can be copied out:

| Tag | Meaning |
|---|---|
| `# expect: <value>` | The module compiles without errors (any warnings have tags of their own) and `main` returns `<value>`, written in its text form ([10](10-strings.md#the-text-form-of-a-value)). Several results are separated by `, `. A string result is written as a string inside another value is: in double quotes, with `\\`, `\"`, `\n`, `\t`, `\r` and `\0` escaped, any other control character written as `\xNN`, and every other character, braces included, as itself. It sits on a line of its own, once per example. |
| `# expect error E0201 at "text"` | The compiler reports error E0201 whose primary range covers exactly the first occurrence of `text` on this line. |
| `# expect warning W0201 at "text"` | The same for a warning. |
| `# expect trap integer_overflow` | The module compiles without errors, and running `main` traps with `integer_overflow` at an operation on this line. A host trap is written with its module, `# expect trap test.refused`. A trap that carries a message, `assert`'s and `must`'s, writes it after a colon as a string result is written, `# expect trap assertion_failed: "health must stay positive, is -5"`; a tag without one expects the trap to carry none. |
| `# expect emitted: test.happened(3), test.happened(4)` | The events `main` emits, in order, in the text form of a call. It sits on a line of its own, once per example; an example without it emits nothing. |
| `# expect log: "text"` | One line `main` writes to the test host's log, as a quoted string. One tag per line, in order, each on a line of its own; an example without them writes nothing. |

- **Finding tags.** A tag is the text from `# expect` to the end of its line, found wherever it stands on the line,
  even where the compiler would read it as part of something else (inside an unterminated string, say). The part of
  the line before the tag is the line's source. A line ends at a line feed, even where the compiler reads a line
  ending before one: a lone carriage return, which the compiler reads as a line ending
  ([01](01-lexical.md#source-text), E0103), is part of the line it stands in, so E0103's example tags it
  `at column 15`.
- **Quoted text.** The quoted text is matched literally against the line's source, with no escape processing. It
  may be delimited by `"` or by `'`, so either quote character can be part of it. `at "text" (2)` names the second
  occurrence, `(3)` the third, and so on, counting every place the text starts, overlapping ones included: on a line
  whose source holds `aaa`, `at "aa" (2)` names the `aa` that starts at the second `a`.
- **`at column N`** in place of a quoted text names the one character at column `N` of the line (or the one byte, for
  invalid UTF-8): for characters a tag can't quote, such as a control character.
- **`at end`** in place of a quoted text means the end of the module: the range is empty and sits after the last
  character.
- **One outcome.** An example with no error tags has exactly one `# expect:` or `# expect trap` tag, because a module
  that compiles always runs.
- **Exactly these.** An example lists every diagnostic the module produces, no more and no fewer. A module that has
  an error reports no warnings ([diagnostics](diagnostics.md#errors-and-warnings-together)), so an example with an
  error lists only errors.
- **The runner's limits.** The runner gives every entry a recursion limit, a step budget, an allocator that refuses
  to hold more than 256 MiB at once, and, for the values its run makes (its strings), one that refuses to hold more than
  64 MiB of them at once. So an example that recurses or loops without end, or asks for more memory than those, traps
  with `stack_overflow`, `budget_exhausted` or `out_of_memory` instead of running forever or exhausting the machine.

### Programs of several files

A line `# file: path.pyco` starts a new file of the example's program. The text before the first such line is the
file `main.pyco`. The runner resolves imports with the standard resolver ([17](17-modules.md#modules-and-files)), so
`# file: geometry.pyco` is the module `geometry` and `# file: gfx/mesh.pyco` is a file of `gfx.mesh`, or of `gfx` if
`gfx/` is a module of several files. Tags apply to the line they are on, in its file. Such an example can't be copied
out as one file, which is the price of showing imports run.

```pyco
import shapes

main :: function() int {
    return shapes.area(3, 4)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
# expect: 12
```

### Bytes a file cannot hold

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
- **notes**: further sentences, such as the Pyco Script spelling of an idiom from another language;
- **fixes**: each a message and a list of edits (a range and its replacement text), marked `machine` when applying
  the edits is always correct, or `manual` when they are a suggestion a person or an author must check.

A range is a start and an end position, the end exclusive. A position is given three ways: the byte offset from the
start of the file (from 0), the line (from 1), and the column (from 1, counted in Unicode code points, a tab counting as
one). A compiler reports diagnostics as text for people and, on request, as JSON in exactly this shape. This one is for
the module of the [shadowing example](02-declarations-and-scopes.md#the-shadowing-ban), saved as `player.pyco`:

```json
{
  "version": 1,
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
      "notes": ["Pyco Script does not allow a name to be declared again while it is visible."],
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

**What is promised.** The codes and the fields are promised; the message text is not, and may be improved in any
release, so a tool keys on `code`. A field may be added in any release. Removing a field, or changing what one means,
is a new `version`, which a tool checks before it reads the rest.

## Reading this specification

The chapters build on each other in order. Each states its rules, then shows them. Where a rule exists to catch a
mistake that authors commonly make, coming from another language or from the old engine's scripting language, the
chapter says so and the diagnostic names the Pyco Script spelling.

## The runner's test host

Examples about the host need one, so the runner is a host: it declares one host module, `test`
([20](20-the-host.md#host-modules)), registers the annotations and the entry points below, and nothing else. Each
example starts with no objects, an empty log and no events.

| Declaration | What it is |
|---|---|
| `test.object` | A handle ([20](20-the-host.md#handles)). Its value is the object's serial, so the first one made is `test.object(0x0000000000000001)` |
| `object.value int` | A property with a getter and a setter: the number the object holds |
| `object.serial int` | A property without a setter: the object's serial, counting from 1 in each example |
| `object.doubled() int` | A host method: twice `value` |
| `test.particle` | A host value type ([20](20-the-host.md#host-value-types)): `position vec3` at offset 0 and `velocity vec3` at offset 12, size 24, alignment 4 |
| `test.level` | A host enum, `enum uint8 { low, high }` |
| `test.LIMIT` | A host constant, the `int` 100 |
| `test.make(value int) test.object` | Makes an object holding `value`. No effect declared |
| `test.find(serial int) ?test.object` | `reads`: the object with that serial, or `none` |
| `test.square(value int) int` | `pure`: `value * value`, trapping with `integer_overflow` as the script's `*` would |
| `test.log(text string)` | Writes `text` as one line of the example's log, which `# expect log:` tags check |
| `test.refuse()` | Traps with the host trap `test.refused` |
| `test.run_batch(kernel function(&mutable int, int), &mutable values span[int], step int)` | `may_call_script`: runs `kernel` over `values` as a batch ([20](20-the-host.md#batches)), with `step` as the second argument for every element |
| `test.happened(value int)` | An event, which `# expect emitted:` tags check |
| `test.turns(count int) async[]` | `awaitable` ([23](23-coroutines.md#host-awaitables)): finishes `count` turns after the turn it is called in, or one turn after when `count` is below 1 |
| `test.never() async[]` | `awaitable`: never finishes, so a task that awaits it waits until it is cancelled |
| `test.keep(job async[int])` | Keeps a copy of `job`, replacing the one kept before. No effect declared |
| `test.kept() async[int]` | `reads`: the task last kept, or the zero handle |
| `@test_range(low float, high float)` | An annotation for fields and parameters |
| `@test_note(text string = "")` | An annotation for every target, repeatable |
| `@test_level(value test.level)` | An annotation for functions |
| `@test_entry` | An annotation for functions, registered as marking an entry point of the signature `function()` |
| `main` | A required entry point: no parameters, any results, async or not |

**Turns.** An async `main` is the root of its example ([23](23-coroutines.md#async-entries)). The runner starts it, in
turn 0, and then, while it has not finished, begins turn after turn, counting from 1. At the start of each turn it
finishes every `test.turns` wait due in that turn, in the order the waits began, and then resumes the root. `main`'s
results, when it finishes, are the example's result. An entry that leaves `main` unfinished with no wait pending traps
with `deadlock` ([23](23-coroutines.md#a-root-nothing-can-wake)). A `main` that waits only on `test.never()` never
finishes, so it fails the example, which no tag expects.
