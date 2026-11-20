// semantic/strings.inc - the functions of 22's `strings` module, defined once (plans/005-data 10 R3): the checker
// reads them from here alone, as symbols a qualified or a selective `import strings` reaches, never as a file.
//
//     PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature)
//
// - `kind` is the type argument it takes, written at the call (`parse_int[int](text)`): `I` an integer type, `F`
//   `float32` or `float64`, or empty for none. A missing one is E1401, a second one, or one on a function of none,
//   E1405, and one of another kind, a distinct type included, E1403 (R2, R3).
// - `parameters` are its parameters' types in order, each checked as a script function's parameter of that type is,
//   by 05's rules alone (U3): `s` a `string`, `i` an `int`, `S` a `[]string`, `B` a `[]uint8`.
// - `result` is its result's type: `s` a `string`, `o` a `?string`, `B` a `[]uint8`, `T` a `?T` of its type argument.
// - `signature` is how 22 writes it, the note of an argument of the wrong type (E0506).

// Numbers from text (22), 10-2's: a call ends `unsupported` with strings_module until then (R9).
PYCO_SCRIPT_STRINGS_FUNCTION(parse_int, "I", "s", "T", "parse_int[T](text string) ?T, T an integer type")
PYCO_SCRIPT_STRINGS_FUNCTION(parse_float, "F", "s", "T", "parse_float[T](text string) ?T, T `float32` or `float64`")
// Case, repeating, joining and padding (22).
PYCO_SCRIPT_STRINGS_FUNCTION(to_upper, "", "s", "s", "to_upper(text string) string")
PYCO_SCRIPT_STRINGS_FUNCTION(to_lower, "", "s", "s", "to_lower(text string) string")
PYCO_SCRIPT_STRINGS_FUNCTION(repeat, "", "si", "s", "repeat(text string, count int) string")
PYCO_SCRIPT_STRINGS_FUNCTION(join, "", "Ss", "s", "join(parts []string, separator string) string")
PYCO_SCRIPT_STRINGS_FUNCTION(pad_left, "", "sii", "s", "pad_left(text string, width int, fill int) string")
PYCO_SCRIPT_STRINGS_FUNCTION(pad_right, "", "sii", "s", "pad_right(text string, width int, fill int) string")
// Bytes (22).
PYCO_SCRIPT_STRINGS_FUNCTION(from_bytes, "", "B", "o", "from_bytes(bytes []uint8) ?string")
PYCO_SCRIPT_STRINGS_FUNCTION(to_bytes, "", "s", "B", "to_bytes(text string) []uint8")
