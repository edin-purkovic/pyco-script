# Grammar

The whole grammar of Pyco Script, from a module down to the tokens of [01](01-lexical.md), in the
[README's notation](README.md#grammar-notation). It is normative. Each construct has one production, and each
production names the chapter that specifies what it means. A chapter that shows a production in a `grammar` block
shows the production written here, identically.

## Reading the grammar

- **`line_end` is a line ending that ends a statement** ([01](01-lexical.md#how-statements-end)): a line ending after a
  token that can end a line, outside the brackets in which line endings are whitespace. The end of the file ends its
  last line as a line ending does. Line endings that are whitespace, inside brackets, after a token that can't end a
  line, or on a line with no token, do not appear in the grammar.
- **The line rules** of 01 apply on top of the grammar: a line never starts with a binary operator (E0122), and a
  token that starts a new statement where one has just ended is an error (E0123). A block's `{` on the line after its
  header (E0124), and an `else` on the line after its `}` (E0125), are outside the grammar, which has no `line_end`
  between them.
- **Two more rules apply on top of it:** an annotation's positional arguments come before its named ones (E1904), and
  the parts of a program nest at most 256 deep ([Nesting](#nesting)).
- **Comments and whitespace** separate tokens and appear nowhere in the grammar
  ([01](01-lexical.md#comments)).
- **The grammar describes valid programs.** It is wider only where what an expression means decides: any expression
  may stand as a statement, and one that does nothing is E0402; any expression may be an assignment's target, and one
  that is not a variable is E0413.
- **Text the grammar does not describe** is an error: the one that [Syntax diagnostics](#syntax-diagnostics) lists for
  its form, or E0121.

## Modules

```grammar
module              = { import_declaration line_end } { module_item line_end } .
import_declaration  = "import" module_path ( [ "as" name ] | "{" name { "," name } [ "," ] "}" ) .
module_path         = name { "." name } .
module_item         = annotations ( definition | exported_definition ) .
exported_definition = "export" definition .
definition          = function_definition | method_definition | struct_definition | enum_definition
                      | interface_definition | type_definition | constant_definition .
```

- `module`: one file of a module ([17](17-modules.md#modules-and-files)). Its imports come first, then only
  definitions ([02](02-declarations-and-scopes.md#the-module-level)).
- `import_declaration`, `module_path`: [17](17-modules.md#imports).
- `module_item`: a definition with the annotations before it ([19](19-annotations.md#where-annotations-go)).
- `exported_definition`: [17](17-modules.md#export).
- `definition`: what `::` defines at the module level ([02](02-declarations-and-scopes.md#the-module-level)).

## Names

```grammar
name           = identifier .
constant_name  = identifier .
type_name      = identifier .
label          = name .
binding        = name | "_" .
member_name    = name | "none" .
qualified_name = name [ "." name ] .
```

- `name`, `constant_name`, `type_name`: an identifier, in the case of what it names
  ([02](02-declarations-and-scopes.md#names)). The case is checked against what the name turns out to name, so it
  never decides a parse.
- `label`: the name of a loop ([04](04-statements.md#labels)).
- `binding`: a name a declaration, a loop or a pattern binds, or `_`, which binds nothing
  ([07](07-enums-and-match.md#match), [04](04-statements.md#discarding-a-result)).
- `member_name`: the name after a selector's or a pattern's `.`, of a field, a method, a component, a case or a
  module's member. `none` is a keyword, and there it names the optional's empty case
  ([08](08-optionals-and-results.md#optionals)): `optional[int].none`, and `.none` in a pattern, which is E0806's
  since an optional is not taken apart by its cases ([07](07-enums-and-match.md#match)). Every other `.` takes a
  `name`, so `none` is never one there: a field value's (`.x = 1`), a method definition's (`point.length ::`), a
  module path's and a qualified name's.
- `qualified_name`: a name, or a name reached through an import's module name, `geometry.point`
  ([17](17-modules.md#imports)).

## Definitions

### Functions

```grammar
function_definition = name "::" [ "async" ] "function" [ type_parameters ] parameters [ results ] block .
parameters          = "(" [ parameter { "," parameter } [ "," ] ] ")" .
parameter           = annotations [ "&" [ "mutable" ] ] name type .
results             = type | "(" type "," type { "," type } [ "," ] ")" [ "or" type_operand ] .
```

- `function_definition`: [05](05-functions.md#definitions); `async` makes it a coroutine
  ([23](23-coroutines.md#async-functions)), and type parameters make it generic ([14](14-generics.md#type-parameters)).
- `parameters`, `parameter`: [05](05-functions.md#parameters).
- `results`: one type, or two or more in parentheses ([05](05-functions.md#definitions)). In a signature `or` belongs
  to the results, so `(layout, int) or parse_error` returns both values or the error
  ([08](08-optionals-and-results.md#results)).

### Structs and methods

```grammar
struct_definition  = type_name [ type_parameters ] "::" "struct" "{" [ field { "," field } [ "," ] ] "}" .
field              = annotations name type [ "=" expression ] .
method_definition  = type_name [ type_parameters ] "." name "::" [ "mutable" ] [ "async" ] function_signature block .
function_signature = "function" parameters [ results ] .
```

- `struct_definition`, `field`: [06](06-structs-and-methods.md#struct-definitions).
- `method_definition`: [06](06-structs-and-methods.md#methods). A generic type restates its type parameters on the
  receiver ([14](14-generics.md#type-parameters)), and `async` makes the method a coroutine
  ([23](23-coroutines.md#async-methods)).
- `function_signature`: a method's or an interface member's signature, which has no type parameters of its own
  ([06](06-structs-and-methods.md#methods)).

### Enums

```grammar
enum_definition = type_name [ type_parameters ] "::" "enum" [ type_name ] "{" case { "," case } [ "," ] "}" .
case            = annotations name [ "(" payload_field { "," payload_field } [ "," ] ")" ] [ "=" expression ] .
payload_field   = name type .
```

- `enum_definition`, `case`, `payload_field`: [07](07-enums-and-match.md#enum-definitions). The `type_name` after
  `enum` is the underlying type ([07](07-enums-and-match.md#enums-without-payloads)).

### Interfaces

```grammar
interface_definition = type_name "::" "interface" "{" member { "," member } [ "," ] "}" .
member               = annotations name "::" [ "mutable" ] function_signature .
```

- `interface_definition`, `member`: [13](13-interfaces.md#interface-definitions).

### Type definitions and constants

```grammar
type_definition     = type_name "::" [ "distinct" ] type .
constant_definition = constant_name "::" expression .
```

- `type_definition`: an alias, or a distinct type ([16](16-type-definitions.md#16-type-definitions)).
- `constant_definition`: [02](02-declarations-and-scopes.md#constants), at the module level or as a statement.

### Generics

```grammar
type_parameters = "[" type_parameter { "," type_parameter } [ "," ] "]" .
type_parameter  = constant_name [ ":" constraint { "+" constraint } ] .
constraint      = qualified_name .
type_arguments  = "[" type { "," type } [ "," ] "]" .
```

- `type_parameters`, `type_parameter`: [14](14-generics.md#type-parameters).
- `constraint`: a built-in constraint or an interface ([14](14-generics.md#constraints)).
- `type_arguments`: [14](14-generics.md#type-arguments).

### Annotations

```grammar
annotations          = { annotation } .
annotation           = "@" annotation_name [ "(" annotation_arguments ")" ] .
annotation_name      = name | keyword .
annotation_arguments = annotation_argument { "," annotation_argument } [ "," ] .
annotation_argument  = [ name "=" ] expression .
```

- `annotations`: the annotations before a definition, a field, an enum case, a parameter or an interface member
  ([19](19-annotations.md#where-annotations-go)). The line ending after an annotation is whitespace.
- `annotation`, `annotation_name`, `annotation_arguments`, `annotation_argument`:
  [19](19-annotations.md#writing-an-annotation). An annotation's name may be a keyword, since the `@` marks it.
  Positional arguments come before named ones (E1904).

## Types

```grammar
type           = type_operand [ "or" type_operand ] .
type_operand   = named_type | array_type | map_type | optional_type | function_type | task_type | "(" type ")" .
named_type     = qualified_name [ type_arguments ] .
array_type     = "[" [ expression ] "]" type_operand .
map_type       = "[" type ":" type "]" .
optional_type  = "?" type_operand .
function_type  = "function" "(" [ parameter_type { "," parameter_type } [ "," ] ] ")" [ results ] .
parameter_type = [ "&" [ "mutable" ] ] type .
task_type      = "async" "[" [ results ] "]" .
```

- `type`: [03](03-scalars-and-operators.md#type-names), or with `or` a result type, its success on the left and its
  error type on the right ([08](08-optionals-and-results.md#results)). `?` and `[]` bind tighter, so
  `?level or load_error` is an optional level or a load error. A second error type, `a or b or c`, is E0810.
- `type_operand`: a type `or` does not join; in parentheses, any type, which they group: `[](level or load_error)` is
  an array of results ([08](08-optionals-and-results.md#results)).
- `named_type`: a scalar, vector, matrix or defined type, a type parameter, or a generic type with its arguments,
  `span[int]` ([11](11-values-and-references.md#spans)) and `optional[int]` among them.
- `array_type`, `map_type`: `[]T`, `[N]T` and `[K: V]` ([09](09-arrays-and-maps.md#types-and-literals)). A fixed
  array's length is a constant expression.
- `optional_type`: [08](08-optionals-and-results.md#optionals).
- `function_type`, `parameter_type`: [12](12-functions-as-parameters.md#function-types-and-values).
- `task_type`: the type of a started task ([23](23-coroutines.md#starting-a-task)).

## Statements

```grammar
block                = "{" [ statement { line_end statement } [ line_end ] ] "}" .
statement            = declaration | guard_declaration | assignment | increment | expression_statement
                       | if_statement | while_statement | for_statement | break_statement | continue_statement
                       | return_statement | fail_statement | defer_statement | emit_statement | block
                       | constant_definition .
expression_statement = expression .
expression_list      = expression { "," expression } .
```

- `block`: [02](02-declarations-and-scopes.md#blocks-and-scopes). A block's `}` ends its last statement, so the last
  needs no `line_end` ([01](01-lexical.md#how-statements-end)).
- `statement`: [04](04-statements.md#04-statements). A bare block is a statement
  ([02](02-declarations-and-scopes.md#blocks-and-scopes)).
- `expression_statement`: an expression that does something ([04](04-statements.md#expression-statements)); any
  other is E0402.
- `expression_list`: the values of a declaration ([02](02-declarations-and-scopes.md#local-declarations)), an
  assignment ([04](04-statements.md#assignment)) or a `return` ([05](05-functions.md#multiple-results)).

```grammar
declaration       = identifier_list ":=" expression_list .
identifier_list   = binding { "," binding } .
guard_declaration = identifier_list ":=" expression "else" block .
```

- `declaration`, `identifier_list`: [02](02-declarations-and-scopes.md#local-declarations).
- `guard_declaration`: the `else` guard ([08](08-optionals-and-results.md#getting-the-value-out)), whose block may
  not reach its end. It names an optional's value, or each value of a result's success.

```grammar
assignment        = target_list "=" expression_list | target compound_operator expression .
target_list       = target { "," target } .
target            = expression | "_" .
compound_operator = "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
increment         = postfix ( "++" | "--" ) .
```

- `assignment`, `target_list`, `target`, `compound_operator`: [04](04-statements.md#assignment). A compound
  assignment takes one target and one value. A target that is not a variable is E0413, and `_` discards its value
  ([04](04-statements.md#discarding-a-result)).
- `increment`: [04](04-statements.md#increment-and-decrement).

```grammar
if_statement    = "if" condition block [ "else" ( if_statement | block ) ] .
condition       = [ ( identifier_list | "&" [ "mutable" ] binding ) ":=" ] expression .
while_statement = [ label ":" ] "while" [ expression ] block .
for_statement   = [ label ":" ] "for" [ binding "," ] [ "&" [ "mutable" ] ] binding "in" iterable block .
iterable        = expression [ ( "..<" | "..=" ) expression [ "by" expression ] ] .
```

- `if_statement`: [04](04-statements.md#if).
- `condition`: a condition ([04](04-statements.md#if)), or with `:=` the binding of an optional's value, or of each
  value of a result's success ([08](08-optionals-and-results.md#getting-the-value-out)); with `&` or `&mutable`, one
  key's value where its map holds it, the expression a map's index ([09](09-arrays-and-maps.md#indexing-and-slicing)).
- `while_statement`: [04](04-statements.md#while).
- `for_statement`, `iterable`: a range ([04](04-statements.md#for)), or a collection with an optional position and a
  reference ([09](09-arrays-and-maps.md#iteration)).

```grammar
break_statement    = "break" [ label ] .
continue_statement = "continue" [ label ] .
return_statement   = "return" [ expression_list ] .
fail_statement     = "fail" expression .
defer_statement    = "defer" block .
```

- `break_statement`, `continue_statement`: [04](04-statements.md#break-and-continue).
- `return_statement`: [05](05-functions.md#returns).
- `fail_statement`: [08](08-optionals-and-results.md#results).
- `defer_statement`: [04](04-statements.md#defer).

## Expressions

```grammar
expression          = ternary | logic .
logic               = comparison { "&&" comparison } | comparison { "||" comparison } .
comparison          = fallback [ comparison_operator fallback | "is" pattern { "|" pattern } ] .
fallback            = operand [ "??" fallback ] .
operand             = arithmetic | bitwise | shift .
arithmetic          = term { ( "+" | "-" ) term } .
term                = unary { ( "*" | "/" | "%" ) unary } .
bitwise             = unary { "&" unary } | unary { "|" unary } | unary { "^" unary } .
shift               = unary ( "<<" | ">>" ) unary .
unary               = ( "-" | "!" | "~" ) unary | await_expression | try_expression | postfix .
postfix             = primary { selector | index | type_arguments | arguments } .
primary             = literal | name | "this" | "(" expression ")" | struct_literal | array_literal | map_literal
                      | inline_function | match | start_expression .
comparison_operator = "==" | "!=" | "<" | "<=" | ">" | ">=" .
ternary             = "if" expression "then" expression "else" expression .
```

- `expression`, `logic`, `comparison`, `fallback`, `operand`, `arithmetic`, `term`, `bitwise`, `shift`, `unary`,
  `comparison_operator`: the partial order of [03](03-scalars-and-operators.md#precedence). Mixing operators it does
  not relate is E0312, and a chain of comparisons E0311. `is` with a pattern is [07](07-enums-and-match.md#is).
- `postfix`: an operand followed by members, indices, type arguments and calls, applied left to right
  ([03](03-scalars-and-operators.md#precedence)).
- `primary`: [03](03-scalars-and-operators.md#precedence). `this` is a method's receiver
  ([06](06-structs-and-methods.md#methods)).
- `ternary`: [04](04-statements.md#the-ternary). It binds loosest, and a ternary used as an operand is written in
  parentheses.

```grammar
selector  = ( "." | "?." ) member_name .
index     = "[" expression [ ( "..<" | "..=" ) expression ] "]" .
arguments = "(" [ argument { "," argument } [ "," ] ] ")" .
argument  = [ "&" "mutable" ] expression .
call      = postfix arguments .
```

- `selector`: a field, a method, a component or a swizzle ([06](06-structs-and-methods.md#fields),
  [15](15-vectors-and-matrices.md#components-and-swizzles)), a name reached through a module
  ([17](17-modules.md#imports)), or with `?.` through an optional
  ([08](08-optionals-and-results.md#getting-the-value-out)).
- `index`: an element, or with a range a slice ([09](09-arrays-and-maps.md#indexing-and-slicing)).
- `arguments`, `argument`: [05](05-functions.md#calls); `&mutable` marks the argument of a `&mutable` parameter
  ([05](05-functions.md#parameters)).
- `call`: a postfix expression whose last part is its arguments, as `async`
  ([23](23-coroutines.md#starting-a-task)) and `emit` ([20](20-the-host.md#events-and-emit)) take them.

```grammar
literal         = integer_literal | float_literal | string_literal | raw_string | character_literal | "true" | "false" | "none" .
struct_literal  = type "{" [ field_value { "," field_value } [ "," ] ] "}" .
field_value     = "." name "=" expression .
array_literal   = "[" expression { "," expression } [ "," ] "]" .
map_literal     = "[" map_entry { "," map_entry } [ "," ] "]" .
map_entry       = expression ":" expression .
inline_function = "function" parameters [ results ] block .
```

- `literal`: the literals of [01](01-lexical.md#tokens), and `none` ([08](08-optionals-and-results.md#optionals)).
- `struct_literal`, `field_value`: [06](06-structs-and-methods.md#struct-literals). With no field values it is the
  default value of any type, `[]int{}` and `?int{}` among them ([06](06-structs-and-methods.md#default-values)).
- `array_literal`, `map_literal`, `map_entry`: [09](09-arrays-and-maps.md#types-and-literals).
- `inline_function`: [12](12-functions-as-parameters.md#function-types-and-values).

```grammar
match    = "match" expression "{" [ arm { line_end arm } [ line_end ] ] "}" .
arm      = pattern { "|" pattern } "=>" ( expression | statement | block ) .
pattern  = "." member_name [ "(" binding { "," binding } [ "," ] ")" ] | constant [ ( "..<" | "..=" ) constant ]
           | "_" .
constant = [ "-" ] integer_literal | character_literal | string_literal | raw_string | "true" | "false" .
```

- `match`, `arm`, `pattern`, `constant`: [07](07-enums-and-match.md#match). Each arm stands on a line of its own. A
  `match` used as a value has an expression in every arm. Patterns are constants, so the `|` between an arm's or an
  `is`'s patterns is never the bitwise operator; a line ending in one goes on, and no line starts with one.

```grammar
await_expression = "await" unary .
try_expression   = "try" unary .
start_expression = "async" call .
emit_statement   = "emit" call .
```

- `await_expression`: [23](23-coroutines.md#awaiting-in-place). It binds as the unary operators do.
- `try_expression`: [08](08-optionals-and-results.md#passing-a-failure-up). It binds as the unary operators do.
- `start_expression`: [23](23-coroutines.md#starting-a-task).
- `emit_statement`: [20](20-the-host.md#events-and-emit). It is a statement only.

## Tokens

The productions of [01](01-lexical.md), where the characters of a token are read. Tokens are as long as possible
([01](01-lexical.md#tokens)), and the keywords are reserved ([01](01-lexical.md#keywords)).

```grammar
letter        = "a" … "z" | "A" … "Z" .
decimal_digit = "0" … "9" .
identifier    = letter { letter | decimal_digit | "_" }
                | "_" ( letter | decimal_digit | "_" ) { letter | decimal_digit | "_" } .
keyword       = "and" | "as" | "async" | "await" | "break" | "by" | "continue" | "defer" | "distinct" | "else"
                | "emit" | "enum" | "export" | "fail" | "false" | "for" | "function" | "if" | "import" | "in"
                | "interface" | "is" | "match" | "mutable" | "none" | "not" | "or" | "return" | "struct" | "then"
                | "this" | "true" | "try" | "while" .
```

- `letter`, `decimal_digit`, `identifier`: [01](01-lexical.md#tokens). `_` alone is the blank, not an identifier
  ([01](01-lexical.md#identifiers)).
- `keyword`: the reserved words ([01](01-lexical.md#keywords)). A word that is one is never an `identifier`, so it
  is a name only as an `annotation_name`.

```grammar
integer_literal = decimal_literal | hex_literal | binary_literal .
decimal_literal = "0" | nonzero_digit { [ "_" ] decimal_digit } .
hex_literal     = "0x" hex_digit { [ "_" ] hex_digit } .
binary_literal  = "0b" binary_digit { [ "_" ] binary_digit } .
nonzero_digit   = "1" … "9" .
hex_digit       = decimal_digit | "a" … "f" | "A" … "F" .
binary_digit    = "0" | "1" .
float_literal   = integer_part "." decimals [ exponent ] | integer_part exponent .
integer_part    = "0" | nonzero_digit { [ "_" ] decimal_digit } .
decimals        = decimal_digit { [ "_" ] decimal_digit } .
exponent        = "e" [ "+" | "-" ] decimals .
```

- `integer_literal`, `decimal_literal`, `hex_literal`, `binary_literal`, `nonzero_digit`, `hex_digit`,
  `binary_digit`: [01](01-lexical.md#integer-literals).
- `float_literal`, `integer_part`, `decimals`, `exponent`: [01](01-lexical.md#float-literals).

```grammar
string_literal    = `"` { string_character | escape | `\"` | interpolation | "{{" | "}}" } `"` .
raw_string        = "r" { "#" } `"` { raw_character } `"` { "#" } .
character_literal = "'" ( quoted_character | escape | `\'` ) "'" .
escape            = `\n` | `\t` | `\r` | `\0` | `\\` | `\x` hex_digit hex_digit | `\u{` hex_digit { hex_digit } "}" .
interpolation     = "{" expression [ ":" format_specifier ] "}" .
format_specifier  = [ "0" ] [ width ] [ "." precision ] [ "x" | "b" | "e" ] .
width             = decimal_digit { decimal_digit } .
precision         = decimal_digit { decimal_digit } .
```

- `string_literal`, `escape`: [01](01-lexical.md#string-literals). A `string_character` is any character but `"`, `\`,
  `{`, `}` and a line ending.
- `raw_string`: [01](01-lexical.md#string-literals). A `raw_character` is any character, a line ending included; the
  close is the first quote followed by as many `#` as the opening.
- `character_literal`: [01](01-lexical.md#character-literals). A `quoted_character` is any character but `'`, `\` and
  a line ending.
- `interpolation`: [01](01-lexical.md#interpolation).
- `format_specifier`, `width`, `precision`: [10](10-strings.md#format-specifiers).

## Ambiguities

The grammar alone reads some text two ways. Each is settled as follows.

- **`name {` in a header.** In the header of an `if`, `while`, `for` or `match`, outside any bracket the header opens,
  `{` always opens the body ([01](01-lexical.md#how-statements-end)), so a struct literal there is written in
  parentheses (E0612). Everywhere else a type followed by `{` on its line is a struct literal: `point { .x = 1 }`,
  `stack[int]{}`, `?int{}`.
- **`x[...]` after an operand** is an index or type arguments, and only what `x` denotes tells which (`values[0]`,
  `parse_int[int]`). Where both readings fit, it is one bracket that the checker reads by what `x` denotes
  ([14](14-generics.md#type-arguments)). Where one fits, it is that one: `[]int` and `?int` are only types, and
  `1 + 2` and `low ..< high` only an index.
- **`name :: ...`** is decided by what follows `::`. `function` or `async function` begins a function when a `{`
  follows its signature, on its line or (E0124) the next, and a function type otherwise, so
  `comparer :: function(int, int) bool` is an alias. `struct`, `enum`, `interface` and `distinct` begin their
  definitions. With none of these, the right side is a type or an expression, and the definition is a type alias or a
  constant by what it denotes, never by the name's case ([16](16-type-definitions.md#aliases)). Before `::`,
  `name.name` and `name[...].name` begin a method, and `name[...]` a generic type. A function body holds only
  constants, so a function or a type defined in one is E0212, never a constant whose value is an inline function.
- **`T(x)`**, a conversion or a call, is one call, read by what `T` denotes
  ([03](03-scalars-and-operators.md#conversions)).
- **`[` at an operand** begins an array literal (`[1, 2]`), a map literal (`["a": 1]`) when a `:` follows its first
  element, or a type when a type or a `{` follows its `]` on the line: `[]int{}`, `[4]float{}`, `[string: int]{}`. An
  empty `[]` followed by neither is E0912.
  `[K: V]` with nothing after it could be a map's type or a literal of one entry. As a definition's right side it is
  read by what `K` and `V` denote: a type when they name types (`pairs :: [string: int]`), a literal when one names a
  value (`LOOKUP :: [SIZE: WIDTH]`). In a bracket it is a type argument when the bracket follows a generic type.
- **`[` in a type** begins a map type when a `:` follows its first part, and an array type otherwise.
- **`?`** begins an optional type where a type is expected and at an operand (`?int{}`). After an operand, `?.` is a
  member and `??` a fallback. In a type, `??` is two `?`: `??int` is an optional optional.
- **`or`** joins two types into a result type where a type is expected. In an expression it is no operator (E0313),
  except where a type sits inside one and only a type could be followed by what follows `a or b`: an item of a bracket
  after an operand that ends at its `]` or `,` (type arguments, `stack[level or load_error]{}`), a map's key before
  its `:`, a map's one value before its `]` when its key could be a type (`[string: level or load_error]{}`), and a
  definition's right side that `a or b` ends (`outcome :: level or load_error`). There `a or b`, each side of a
  type's shape, is a result type, and the checker reads it by what its sides denote, as it reads a bracket: one whose
  sides are values (`values[ready or done]`, `LIMIT :: ready or done`) is E0313 then. Parentheses in an expression
  hold an expression, so `x[(a or b)]` is E0313, as are `[a or b]` and `f(a or b)`.
- **`if` at a statement's start** begins an `if_statement`, and anywhere else a ternary.
- **`name :` at a statement's start** is a label only when `while` or `for` follows it. Anything else after it is a
  local written with its type, which is E0205.
- **A statement that starts with an expression** is told by what follows its expressions: `:=` a declaration, `=` or a
  compound operator an assignment, `++` or `--` an increment, and the end of the statement an expression statement.
  A declaration whose value is followed by `else` on its line is a guard; a ternary's `else` is the ternary's, so the
  guard's comes after it.
- **`async` at an operand** begins a task type's default value before `[` (`async[int]{}`), and a start expression
  otherwise. **`function` at an operand** begins an inline function when a `{` follows its signature, on its line or
  (E0124) the next, and a function type otherwise, as after `::`: `[string: function(int) int]{}` and
  `stack[function(int) int]{}` are literals of types that hold one.
- **`async`, `emit` and `await` take the longest expression they can:** `async a.b(1).c()` starts the call of `c`,
  and `await job.next()` awaits the call's result.

## Nesting

**The parts of a program nest at most 256 levels deep.** A definition's parts are at level 1: its annotations, type
parameters, signature, fields, cases, members and body, and a constant's or a type definition's right side. **An
operator adds no level:** what nests is what a bracket holds, what a prefix opens and what a keyword begins, each one
level below the construct it is part of:

- **what a bracket holds:** the expression in parentheses, a call's arguments, an index or type arguments, a
  literal's elements, entries and field values, an interpolation's expression, and an annotation's arguments;
- **the operand of a prefix:** of `-`, `!` and `~`, of `await` and `try`, and the call after `async` or `emit`;
- **the parts of a construct a keyword begins:** a ternary's conditions and arms, a `match`'s subject and arms and
  an arm's pattern and result, an inline function's parameters, results and block, and a statement's expressions,
  types and blocks;
- **a type's parts:** its element, key, value, argument, parameter and result types, and a fixed array's length.

**Declarations and signatures.** A declaration's name, mode, type and default value are at the declaration's own
level: a parameter's, a field's, a payload field's, and a type parameter's with its constraints. Its annotations are
one level below it, as a definition's are. A signature has its parameters and results one level below it:

- after `::` and in an interface member, the signature is the definition's part at level 1, whether a function or a
  function type follows ([Ambiguities](#ambiguities) decides which only at the `{`), so its parameters are at level 2
  either way, and a function's body stays at level 1;
- elsewhere, in an inline function and in a function type within a type or at an operand, the parameters and results
  are one level below the construct;
- a case's payload is what its parentheses hold, one level below the case.

**Everything an operator joins is at the operator's own level:** both operands of a binary operator, the two types an
`or` joins, the value and the pattern of an `is`, every operand of a chain (`a + b - c`, `a && b && c`,
`a ?? b ?? c`), the operand a member, an index, type arguments or a call follow (`a.b().c[0].d()`), and the type a
literal's `{` follows. So is the `if` after an `else`: an `if` with its `else if`s, in a statement or a ternary, is one
construct, all its conditions and arms or blocks one level below it. A block's statements are at the block's own
level.

Every construct that adds a level begins with a token of its own, so a part's level is known at its first token.
**A part at level 257 is an error (E9907)**, reported once, at the first token of the first such part. The bound is
on how deeply a program nests, which is how deeply a compiler recurses over it, and never on how long flat code is: a
chain of any length, an `if` with any number of `else if`s and a block of any number of statements add no level.

```pyco
DEEP :: (((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((1)))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))   # expect error E9907 at "(" (257)

main :: function() int {
    return 1
}
```

A sum of 300 terms is one chain at level 2, and so is each term: the body is at level 1, and so is the `return` in
it.

```pyco
main :: function() int {
    return 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1
}
# expect: 300
```

## Syntax diagnostics

These forms have a diagnostic of their own instead of E0121: the forms outside the grammar that a chapter names, and
the rules on top of it. Each is specified in its chapter; this list gathers them.

| Code | The form |
|---|---|
| E0106 | `;` ([01](01-lexical.md#how-statements-end)) |
| E0119 | A keyword where a name goes ([01](01-lexical.md#keywords)) |
| E0122, E0123, E0124, E0125 | The line rules ([01](01-lexical.md#how-statements-end)) |
| E0205 | `count: int = 5` and `count: int` ([02](02-declarations-and-scopes.md#local-declarations)) |
| E0211 | `LIMIT :: int64 = 5` ([02](02-declarations-and-scopes.md#constants)) |
| E0212 | A function or a type defined in a function body ([02](02-declarations-and-scopes.md#constants)) |
| E0213 | A declaration or another statement at the module level ([02](02-declarations-and-scopes.md#the-module-level)) |
| E0311 | A chain of comparisons, `low < value < high` ([03](03-scalars-and-operators.md#precedence)) |
| E0312 | Operators the partial order does not relate, mixed without parentheses ([03](03-scalars-and-operators.md#precedence)) |
| E0313 | `and`, `or` and `not` as operators ([03](03-scalars-and-operators.md#logic)) |
| E0314 | `**` ([03](03-scalars-and-operators.md#floats)) |
| E0410, E0411, E0412 | `..`, a C-style `for`, and `for { }` ([04](04-statements.md#for)) |
| E0414, E0415 | A prefix `++` or `--`, and either one used as a value ([04](04-statements.md#increment-and-decrement)) |
| E0404 | `_` read as a value ([04](04-statements.md#discarding-a-result)) |
| E0417 | A ternary without `else` ([04](04-statements.md#the-ternary)) |
| E0513, E0516, E0518, E0519, E0520, E0523 | A parameter without a type, a default value, `->`, `name: type`, `fn` and its kin, and one result in parentheses ([05](05-functions.md#definitions)) |
| E0517 | A named argument ([05](05-functions.md#calls)) |
| E0522 | A bare `&` before an argument ([05](05-functions.md#parameters)) |
| E0606, E0612 | A field value without `.name =`, and a struct literal in a header ([06](06-structs-and-methods.md#struct-literals)) |
| E0607 | A type form where a value goes, `[]int` or `?int` ([06](06-structs-and-methods.md#default-values)) |
| E0702 | A case without its enum's name, `.circle(1.0)`, in an expression ([07](07-enums-and-match.md#enum-definitions)) |
| E0707 | `->` or `:` in place of `=>` ([07](07-enums-and-match.md#match)) |
| E0810 | A second error type, `a or b or c` ([08](08-optionals-and-results.md#results)) |
| E0912 | An empty `[]` with no type ([09](09-arrays-and-maps.md#types-and-literals)) |
| E1303 | A member of an interface that is not a method ([13](13-interfaces.md#interface-definitions)) |
| E1602 | `distinct` before something that is not a type ([16](16-type-definitions.md#distinct-types)) |
| E1701, E1707, E1714 | An import after a definition, `from m import a`, and `as` with a list ([17](17-modules.md#imports)) |
| E1710 | `export` before an import or a definition in a function body ([17](17-modules.md#export)) |
| E1903, E1904 | `@name()`, and a positional argument after a named one ([19](19-annotations.md#writing-an-annotation)) |
| E1910 | An annotation on a local, a statement or an import, or with no declaration after it ([19](19-annotations.md#where-annotations-go)) |
| E2005 | `emit` where a value is expected ([20](20-the-host.md#events-and-emit)) |
| E2311 | `async` in a function type ([12](12-functions-as-parameters.md#function-types-and-values)) |
| E2312 | An async interface member ([23](23-coroutines.md#not-in-this-version)) |
| E9907 | Nesting past 256 levels ([above](#nesting)) |
