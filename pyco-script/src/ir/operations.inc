// ir/operations.inc - every operation of the IR, defined once (plans/003 06 R3): the builder makes them, and the
// verifier, the dump, the interpreter, and 06-2's folding, DCE and capabilities read them from here alone.
//
//     PYCO_SCRIPT_OPERATION(name, dump name, form, operand types, traps, evaluated, destination)
//
// The form says what an instruction holds (ir.h's form_t): its operands, its results and, for a terminator, its edges.
// The operand types are what its value operands may be (operand_types_t), a shift's or a rotation's count aside, which
// is any integer type. The traps are every trap it may raise, as TRAP_* bits, so **each trapping behavior is an
// operation of its own** and no pass can turn a checked add into a wrapping one. Evaluated is core's operation that
// computes it (core/evaluate.h), or `none` for an operation no evaluator runs.
// The destination says whether the place a row writes whole may be one it reads (plans/008-speed 02 M6, S9): `shared`
// for one that reads its operands, decides its trap and makes its value before it lets go of what the place held, so
// it may be an operand's very place; `apart` for every other, one that writes no place among them.

// 03's integer arithmetic, trapping as 03 says. `op=`, `++` and `--` are these too.
PYCO_SCRIPT_OPERATION(add, "add", binary, integers, TRAP_INTEGER_OVERFLOW, add, apart)
PYCO_SCRIPT_OPERATION(subtract, "subtract", binary, integers, TRAP_INTEGER_OVERFLOW, subtract, apart)
PYCO_SCRIPT_OPERATION(multiply, "multiply", binary, integers, TRAP_INTEGER_OVERFLOW, multiply, apart)
// `divide` overflows only for a signed minimum divided by -1.
PYCO_SCRIPT_OPERATION(divide, "divide", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide, apart)
// `remainder` of a signed minimum by -1 is 0 (03), so it never overflows.
PYCO_SCRIPT_OPERATION(remainder, "remainder", binary, integers, TRAP_DIVISION_BY_ZERO, remainder, apart)
// `negate` takes a signed integer: E0303 refuses an unsigned one.
PYCO_SCRIPT_OPERATION(negate, "negate", unary, signed_integers, TRAP_INTEGER_OVERFLOW, negate, apart)
// `absolute` takes a signed integer: an unsigned `abs` is its operand, and builds nothing.
PYCO_SCRIPT_OPERATION(absolute, "absolute", unary, signed_integers, TRAP_INTEGER_OVERFLOW, absolute, apart)
PYCO_SCRIPT_OPERATION(shift_left, "shift_left", shift, integers, TRAP_SHIFT_OUT_OF_RANGE, shift_left, apart)
PYCO_SCRIPT_OPERATION(shift_right, "shift_right", shift, integers, TRAP_SHIFT_OUT_OF_RANGE, shift_right, apart)
// `T(x)` to an integer type that may not hold every value of x's: an integer narrower or of the other signedness, or
// any float.
PYCO_SCRIPT_OPERATION(convert_checked, "convert_checked", conversion, numeric, TRAP_CONVERSION_OUT_OF_RANGE, convert, apart)

// The tests `checked_add`, `checked_sub`, `checked_mul`, `checked_neg` and `checked_convert` branch on (005/04 R7):
// each whether its operation traps, by core's evaluator (`tested_operation`), so each oracle's meaning is core's. A
// `fits` row's immediate is the scalar type it converts to, and the conversion one `convert_checked` takes.
PYCO_SCRIPT_OPERATION(add_overflows, "add_overflows", overflow, integers, 0, none, apart)
PYCO_SCRIPT_OPERATION(subtract_overflows, "subtract_overflows", overflow, integers, 0, none, apart)
PYCO_SCRIPT_OPERATION(multiply_overflows, "multiply_overflows", overflow, integers, 0, none, apart)
PYCO_SCRIPT_OPERATION(convert_fits, "convert_fits", fits, numeric, 0, none, apart)

// Floats' arithmetic, which never traps (03): an overflow is an infinity, and 0 / 0 a NaN.
PYCO_SCRIPT_OPERATION(float_add, "float_add", binary, floats, 0, add, apart)
PYCO_SCRIPT_OPERATION(float_subtract, "float_subtract", binary, floats, 0, subtract, apart)
PYCO_SCRIPT_OPERATION(float_multiply, "float_multiply", binary, floats, 0, multiply, apart)
PYCO_SCRIPT_OPERATION(float_divide, "float_divide", binary, floats, 0, divide, apart)
PYCO_SCRIPT_OPERATION(float_remainder, "float_remainder", binary, floats, 0, remainder, apart)
PYCO_SCRIPT_OPERATION(float_negate, "float_negate", unary, floats, 0, negate, apart)
PYCO_SCRIPT_OPERATION(float_absolute, "float_absolute", unary, floats, 0, absolute, apart)

// The bitwise operators and `!`.
PYCO_SCRIPT_OPERATION(bit_and, "bit_and", binary, integers, 0, bit_and, apart)
PYCO_SCRIPT_OPERATION(bit_or, "bit_or", binary, integers, 0, bit_or, apart)
PYCO_SCRIPT_OPERATION(bit_xor, "bit_xor", binary, integers, 0, bit_xor, apart)
PYCO_SCRIPT_OPERATION(bit_not, "bit_not", unary, integers, 0, bit_not, apart)
PYCO_SCRIPT_OPERATION(logic_not, "not", unary, bools, 0, logic_not, apart)

// Comparisons, giving a bool. `&&` and `||` are control flow (R4), so they have no operation.
PYCO_SCRIPT_OPERATION(equal, "equal", comparison, scalars, 0, equal, apart)
PYCO_SCRIPT_OPERATION(not_equal, "not_equal", comparison, scalars, 0, not_equal, apart)
PYCO_SCRIPT_OPERATION(less, "less", comparison, numeric, 0, less, apart)
PYCO_SCRIPT_OPERATION(less_equal, "less_equal", comparison, numeric, 0, less_equal, apart)
PYCO_SCRIPT_OPERATION(greater, "greater", comparison, numeric, 0, greater, apart)
PYCO_SCRIPT_OPERATION(greater_equal, "greater_equal", comparison, numeric, 0, greater_equal, apart)

// 03's built-in functions, none of which traps but `abs`.
PYCO_SCRIPT_OPERATION(minimum, "minimum", binary, numeric, 0, minimum, apart)
PYCO_SCRIPT_OPERATION(maximum, "maximum", binary, numeric, 0, maximum, apart)
PYCO_SCRIPT_OPERATION(clamp, "clamp", ternary, numeric, 0, clamp, apart)
PYCO_SCRIPT_OPERATION(wrapping_add, "wrapping_add", binary, integers, 0, wrapping_add, apart)
PYCO_SCRIPT_OPERATION(wrapping_subtract, "wrapping_subtract", binary, integers, 0, wrapping_subtract, apart)
PYCO_SCRIPT_OPERATION(wrapping_multiply, "wrapping_multiply", binary, integers, 0, wrapping_multiply, apart)
PYCO_SCRIPT_OPERATION(wrapping_negate, "wrapping_negate", unary, integers, 0, wrapping_negate, apart)
PYCO_SCRIPT_OPERATION(saturating_add, "saturating_add", binary, integers, 0, saturating_add, apart)
PYCO_SCRIPT_OPERATION(saturating_subtract, "saturating_subtract", binary, integers, 0, saturating_subtract, apart)
PYCO_SCRIPT_OPERATION(saturating_multiply, "saturating_multiply", binary, integers, 0, saturating_multiply, apart)
PYCO_SCRIPT_OPERATION(saturating_negate, "saturating_negate", unary, integers, 0, saturating_negate, apart)
PYCO_SCRIPT_OPERATION(rotate_left, "rotate_left", shift, integers, 0, rotate_left, apart)
PYCO_SCRIPT_OPERATION(rotate_right, "rotate_right", shift, integers, 0, rotate_right, apart)

// Conversions that never trap: a value every target holds or rounds to (an integer to a wider one of its signedness or
// to a float, a float to a float, a bool to a number), and the deliberate conversions, each by its own table (03).
PYCO_SCRIPT_OPERATION(convert, "convert", conversion, scalars, 0, convert, apart)
PYCO_SCRIPT_OPERATION(saturating_convert, "saturating_convert", conversion, numeric, 0, saturating_convert, apart)
PYCO_SCRIPT_OPERATION(wrapping_convert, "wrapping_convert", conversion, integers, 0, wrapping_convert, apart)
PYCO_SCRIPT_OPERATION(bit_cast, "bit_cast", conversion, numeric, 0, bit_cast, apart)

// V14's counts (R5): a step at each loop body's entry, and a call, which counts its own step and depth level. A call
// meets the depth first, since a call not made is no step (20 "Steps and depth").
PYCO_SCRIPT_OPERATION(step, "step", step, none, TRAP_BUDGET_EXHAUSTED, none, apart)
PYCO_SCRIPT_OPERATION(call, "call", call, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, apart)
// What an inlined call leaves in its place (plans/008-speed 03 T1): its level and its step, asked in that order as a
// call's are, the immediate its place among the function's `inlined`.
PYCO_SCRIPT_OPERATION(call_inlined, "call_inlined", step, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW, none, apart)
// A function value (plans/006-abstraction 01 R1, R5, R14): `function_make` writes a value's slot whole, the function
// the immediate names and its captures slot when it takes one; `call_indirect` calls the value its first access reads,
// by the signature the immediate names, as `call` calls its callee, and counts a step and a level of depth as it does.
PYCO_SCRIPT_OPERATION(function_make, "function_make", function_make, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(call_indirect, "call_indirect", call_indirect, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, apart)
// An interface value (plans/006-abstraction 02 R1 to R6, R12): `interface_make` writes a value's slot whole, a new
// block holding a copy of the struct its second access reads, `interface_make_value` of the scalar its operand is, with
// the method table the immediate names; its block may be refused. `member_call` calls the member the immediate names of
// the value its first access reads, the held value's place its receiver, as `call_indirect` calls, after the trap of an
// empty value, which counts no step; `member_call_mutable` makes the block its own after the depth and the step.
PYCO_SCRIPT_OPERATION(interface_make, "interface_make", interface_make, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(interface_make_value, "interface_make_value", interface_make, scalars, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(member_call, "member_call", member_call, none, TRAP_EMPTY_INTERFACE | TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(member_call_mutable, "member_call_mutable", member_call, none, TRAP_EMPTY_INTERFACE | TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, apart)
// A call of a host's function (20, plans/007-boundary 02 B2), the immediate its index among the program's
// `host_functions`: its values as `call`'s, by its signature, no step and no level its own (T4). It ends by one of the
// traps the function names, by the host's breach, or, in a constant's run, where no host is.
PYCO_SCRIPT_OPERATION(host_call, "host_call", host_call, none, TRAP_OUT_OF_MEMORY | TRAP_HOST_TRAP | TRAP_HOST_BREACH | TRAP_NO_HOST, none, apart)

// A struct's slots (005/01 R3): read and written by field paths, never by an address, and evaluated by no evaluator.
// A write is an effect, kept until M6's passes learn memory; a read is not. `equal_structures` compares field by field
// in declaration order, each float as IEEE compares it (11 "Equality"), each pair of a dynamic array's elements it
// reaches one step, so it can trap `budget_exhausted` (R33) and stays at every level when its value is not used.
PYCO_SCRIPT_OPERATION(load, "load", load, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(store, "store", store, scalars, 0, none, apart)
PYCO_SCRIPT_OPERATION(copy, "copy", copy, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(copy_constant, "copy_constant", copy_constant, none, 0, none, apart)
// A struct written whole with every scalar zero: before a struct ternary's first condition, so its slot is written by
// a write that dominates its read after the merge (005/01 R18).
PYCO_SCRIPT_OPERATION(zero, "zero", zero, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(equal_structures, "equal_structures", compare, none, TRAP_BUDGET_EXHAUSTED, none, apart)
PYCO_SCRIPT_OPERATION(not_equal_structures, "not_equal_structures", compare, none, TRAP_BUDGET_EXHAUSTED, none, apart)
// An enum with payloads (005/03 R9): written whole from a case and its payload, every other case's payload zero, and a
// payload read whole from it, zeros on another tag (the mismatch rule (i)). Its tag is a `load` at [0], and nothing
// else reads or writes into one, so an enum slot's inactive payloads are always zero and `equal_structures` compares it
// by case and then payload.
PYCO_SCRIPT_OPERATION(make_case, "make_case", make_case, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(unpack_case, "unpack_case", unpack_case, none, 0, none, apart)
// A case whose payload is one scalar, or an optional's `some` of one, made of it (plans/008-speed 02 S15): what a
// zeroed payload's slot, a store and `make_case` leave, with no slot. Forwarding makes it, the builder never.
PYCO_SCRIPT_OPERATION(make_case_of, "make_case_of", make_case_of, scalars, 0, none, apart)

// A string's slot (005/05 R2): one counted leaf, read and written by these, by `copy`, `copy_constant` and `zero`
// (whole, or as a record's field), and compared by bytes by `equal_structures` and these orderings, which for UTF-8 is
// the code points' order (10). Every string they make is valid UTF-8 below 2^31 bytes, and one past that bound, or one
// the allocator refuses, traps with `out_of_memory` (R1). A slice's offsets are in range when 0 <= first <= end <=
// length, and each a character's boundary (R20).
PYCO_SCRIPT_OPERATION(string_less, "string_less", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_less_equal, "string_less_equal", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_greater, "string_greater", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_greater_equal, "string_greater_equal", compare, none, 0, none, apart)
// 10's methods (005/05-2), core's routines on bytes: whether the second string occurs in the first, begins it or ends
// it; the first occurrence's byte offset as a `?int`; and the first without its leading and trailing blanks.
PYCO_SCRIPT_OPERATION(string_contains, "string_contains", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_starts_with, "string_starts_with", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_ends_with, "string_ends_with", compare, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_find, "string_find", find, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_trim, "string_trim", trim, none, TRAP_OUT_OF_MEMORY, none, shared)
PYCO_SCRIPT_OPERATION(string_append, "string_append", append, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(string_join, "string_join", join, none, TRAP_OUT_OF_MEMORY, none, shared)
PYCO_SCRIPT_OPERATION(string_length, "string_length", measure, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(string_byte, "string_byte", byte, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(string_slice, "string_slice", slice, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY | TRAP_OUT_OF_MEMORY, none, shared)
// A `for` over a string's step (R21): the code point at an offset, and the next one's offset, two instructions as
// bytecode's two rows. An offset outside the string, or inside a character's bytes, traps, so no input reads past its
// bytes.
PYCO_SCRIPT_OPERATION(string_decode, "string_decode", decode, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY, none, apart)
PYCO_SCRIPT_OPERATION(string_next, "string_next", decode, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY, none, apart)
// A value's text form appended to a string (R25, R27): the text type the immediate names walks the value, scalars
// written by core's formatter by the instruction's specifier. Past R1's bound, or refused, `out_of_memory`.
PYCO_SCRIPT_OPERATION(string_text, "string_text", text, none, TRAP_OUT_OF_MEMORY, none, apart)
// 22's `strings` functions (005-data 10 R5), core's routines on bytes, the function (core::strings_function_t) the
// immediate: the destination written whole, then the sources; `repeat`'s count, and a padding's width and fill, `int32`
// operands. A count below zero traps `negative_count` before its size, a `fill` that is no Unicode scalar value
// `conversion_out_of_range` whether or not padding is needed, and a result past R1's bound, or one refused,
// `out_of_memory`.
PYCO_SCRIPT_OPERATION(strings_call, "strings_call", strings_call, none, TRAP_NEGATIVE_COUNT | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_OUT_OF_MEMORY, none, shared)
// A dynamic array's slot (005/06 R1, R4, R5, R16): one counted leaf, read and written by these, by `copy`,
// `copy_constant`, `zero` and `move` (whole, or as a record's field), and compared element by element by
// `equal_structures`. An index is an operand of any integer type, compared in full, so a negative one is outside. Each
// operation decides its own trap first, an index's bounds or an empty pop, then makes its array its own (a shared one
// copied); a length past 2^31 - 1, bytes past 2^32 - 1, or the allocator's refusal traps with `out_of_memory`. A
// slice's bounds are in range when 0 <= first <= end <= length.
PYCO_SCRIPT_OPERATION(array_length, "array_length", array_measure, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(array_load, "array_load", array_load, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(array_store, "array_store", array_store, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_push, "array_push", array_push, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_pop, "array_pop", array_pop, none, TRAP_ARRAY_EMPTY | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_slice, "array_slice", array_slice, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, shared)
PYCO_SCRIPT_OPERATION(array_load_record, "array_load_record", array_record_load, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(array_store_record, "array_store_record", array_record_store, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_push_record, "array_push_record", array_record_push, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_pop_record, "array_pop_record", array_record_pop, none, TRAP_ARRAY_EMPTY | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_split, "array_split", array_split, none, TRAP_EMPTY_SEPARATOR | TRAP_OUT_OF_MEMORY, none, apart)
// 09's other methods on a dynamic array (005/06-2c), and the five a fixed array has, its accesses a fixed array's. A
// writing one makes its array its own first. Their accesses and operands, a scalar element's value an operand and a
// record element's a slot: `array_last` the `?T` written whole, then the array; `array_insert` the array (a record's
// element slot after it), an index (a scalar's value after it); `array_remove` the array (a record's destination slot
// before it, written whole), an index (a scalar's element its result); `array_clear` the array; `array_reserve` the
// array, a count; `array_contains` the array (a record's value slot after it; a scalar's value its operand), a bool;
// `array_index_of` the `?int32` written whole, the array (a record's value slot after it; a scalar's value its
// operand); `array_sort` the array; `array_reversed` the destination written whole, the array; `array_swap` the array,
// two indexes; `array_sort_by` the array, then its keys' array, of its length, which the key's calls filled in index
// order (plans/006-abstraction 01 R13), keys of another length `index_out_of_bounds`, which no built program gives.
// An index is compared in full, `insert`'s may equal the length; `contains` and `index_of` spend a step a pair they
// compare and `sort` and `sort_by` its count before it starts (R33). Over a whole array, fixed array or span parameter
// (09, plans/008-speed 06 V7), spending no step: `array_sum` the array, a number's sum its result and a vector's, a
// `quat`'s or a matrix's written whole before it; `array_least` and `array_greatest` the `?T` written whole, then the
// array; `array_fill` the array (a record's value slot after it; a scalar's value its operand).
PYCO_SCRIPT_OPERATION(array_last, "array_last", array_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(array_insert, "array_insert", array_call, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_remove, "array_remove", array_call, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_clear, "array_clear", array_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(array_reserve, "array_reserve", array_call, none, TRAP_NEGATIVE_COUNT | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_contains, "array_contains", array_call, none, TRAP_BUDGET_EXHAUSTED, none, apart)
PYCO_SCRIPT_OPERATION(array_index_of, "array_index_of", array_call, none, TRAP_BUDGET_EXHAUSTED, none, apart)
PYCO_SCRIPT_OPERATION(array_sort, "array_sort", array_call, none, TRAP_BUDGET_EXHAUSTED | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_sort_by, "array_sort_by", array_call, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_BUDGET_EXHAUSTED | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_reversed, "array_reversed", array_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_swap, "array_swap", array_call, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(array_sum, "array_sum", array_call, none, TRAP_INTEGER_OVERFLOW, none, apart)
PYCO_SCRIPT_OPERATION(array_least, "array_least", array_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(array_greatest, "array_greatest", array_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(array_fill, "array_fill", array_call, none, TRAP_OUT_OF_MEMORY, none, apart)
// A fixed array's element (005/06 R2), its index compared in full against the length, outside it `index_out_of_bounds`;
// in place, so nothing is made and nothing refused: a record element's counted words retained where it is copied.
PYCO_SCRIPT_OPERATION(fixed_load, "fixed_load", fixed_load, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(fixed_store, "fixed_store", fixed_store, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(fixed_load_record, "fixed_load_record", fixed_record_load, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(fixed_store_record, "fixed_store_record", fixed_record_store, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
// R35's repeated value built in its place: every element written whole, a scalar's value or a record's slot copied.
PYCO_SCRIPT_OPERATION(fixed_fill, "fixed_fill", fixed_fill, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(fixed_fill_record, "fixed_fill_record", fixed_record_fill, none, 0, none, apart)
// A fixed array's slice (09, AQ184): a new `[]T` of a copy of the elements from the first index to the end, their bits
// read as uint64s, `..=`'s end and a negative index made so by the builder; outside the array `index_out_of_bounds`.
PYCO_SCRIPT_OPERATION(fixed_slice, "fixed_slice", fixed_slice, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
// A record element by reference (06 R4, R43): its element slot bound to the element of a dynamic or a fixed array at an
// index, compared in full, outside it `index_out_of_bounds`; bound for writing, a dynamic array made its own after the
// bounds, which may run out of memory. The slot then reads and writes the element where it stands until its binding's
// last use, and nothing writes the array meanwhile (R43's pin, which the bytecode verifier holds).
//
// An optional is a container of at most one element, a record: bound for writing alone, with no index, an absent one
// `none_unwrapped` (plans/006-abstraction 05, AQ626). So while its value is bound nothing writes, copies or refers to
// the optional, and its presence stands. A read needs no binding: it reads the value by its fields' path.
PYCO_SCRIPT_OPERATION(element_reference, "element_reference", element_reference, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY | TRAP_NONE_UNWRAPPED, none, apart)
// A case's payload read where its enum stands (plans/008-speed 02 S15, S16): an element slot of the payload's type
// bound for reading in the enum, whose container the enum is, so nothing writes, moves or lets go of the enum until the
// slot's last use, and nothing writes through the slot. Where the tag is another case's it reads zeros, as
// `unpack_case` leaves them, so it may stand anywhere. Forwarding makes it of an `unpack_case`; the builder never.
PYCO_SCRIPT_OPERATION(case_reference, "case_reference", element_reference, none, 0, none, apart)
// A map's slot (005/07 R1, R2, R8): one counted leaf, read and written by these, by `copy`, `copy_constant`, `zero` and
// `move`, and compared key by key by `equal_structures` (R9). A key or a value is an operand when its type is a scalar
// and a slot of its type when it is a record; each access order below puts a destination written whole first, then the
// map, then the key's slot, then the value's. A writing operation makes its map its own first (a shared one copied, and
// compacted as it is copied); an entry past 2^31 - 1, bytes past 2^32 - 1, or the allocator's refusal traps with
// `out_of_memory`, decided before anything changes. A removal on a map of its own compacts in place and allocates
// nothing (R14). `map_lookup` the `?V` written whole, the map, the key; `map_insert` the map, the key, the value (a
// present key's value replaced in its place, a new one appended); `map_remove` the `?V` written whole, the map, the
// key; `map_contains` the map, the key, a bool; `map_clear` the map; `map_keys` and `map_values` a `[]K` or a `[]V`
// written whole, the map, in insertion order. A by-value loop (R6) walks a copy of the map, the snapshot: `map_next`
// the map and an int32 position, the first live entry's at or after it, or -1; `map_key_at` and `map_value_at` the map
// and a live entry's position, its key or value (a record's written whole into a slot before the map), a position that
// names no live entry trapping with `index_out_of_bounds`, which the loop never gives.
PYCO_SCRIPT_OPERATION(map_length, "map_length", map_measure, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(map_lookup, "map_lookup", map_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(map_insert, "map_insert", map_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(map_remove, "map_remove", map_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(map_contains, "map_contains", map_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(map_clear, "map_clear", map_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(map_keys, "map_keys", map_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(map_values, "map_values", map_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(map_next, "map_next", map_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(map_key_at, "map_key_at", map_call, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(map_value_at, "map_value_at", map_call, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
// A reference loop over a map (005/07 R7): `map_own` the map, made its own (R8) before a `&mutable` loop's first
// `map_next`, so a position it gives names the entry it will (a copy compacts); `map_value_store` the map, a live
// entry's position and a scalar value, its value replaced, the map made its own first, a position that names no live
// entry trapping with `index_out_of_bounds`: a `&mutable` loop's scalar value written back, as `array_store` writes an
// array's. A record value is bound by `element_reference` over the map.
PYCO_SCRIPT_OPERATION(map_own, "map_own", map_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(map_value_store, "map_value_store", map_call, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, apart)
// One key's value bound in place (005/07 R20): `map_find` the map and the key, an int32, the key's live entry's
// position, or -1 when it is absent; `if &value := scores[key]` binds the value there as a reference loop does, a
// `&mutable` binding's map made its own (`map_own`) before it, so the position names the entry it will.
PYCO_SCRIPT_OPERATION(map_find, "map_find", map_call, none, 0, none, apart)
// A span (005/07 R11, R23): a view of contiguous elements another owns, its address and its length, in a call's
// temporary or a parameter's slot alone, never stored. `span_make` the span written whole from an array's, a fixed
// array's or a span's place, its immediate 1 for a writable one, whose dynamic array is made its own first (which may
// run out of memory); `span_slice` likewise from a span alone, the part from its first bound to its end, two 64-bit
// bounds of one type (the builder widens them and makes `..=`'s end), a part outside `index_out_of_bounds`;
// `span_length` the span, an int32; `span_load` the span and an index, a scalar element; `span_store` the span, an
// index and a scalar element, each index compared in full, outside the span `index_out_of_bounds`. A record element is
// bound by `element_reference` over the span.
PYCO_SCRIPT_OPERATION(span_make, "span_make", span_call, none, TRAP_OUT_OF_MEMORY, none, apart)
PYCO_SCRIPT_OPERATION(span_slice, "span_slice", span_call, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(span_length, "span_length", span_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(span_load, "span_load", span_call, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
PYCO_SCRIPT_OPERATION(span_store, "span_store", span_call, none, TRAP_INDEX_OUT_OF_BOUNDS, none, apart)
// A vector (005/08 R2, R16, R23): a struct of 2 to 4 components of one type, `float` or `int`, each a field. One
// operation a row of the bytecode's table, each through core/vectors.h: an access to the destination, written whole,
// then the sources by the operation (each source read whole before the write, R11). A `float` vector's: two vectors
// (add to divide, minimum, maximum), a vector and a scalar operand of its component (`scale` both `v * s` and `s * v`,
// `divide_scalar` `v / s`, `scalar_divide` `s / v`), one vector (negate, absolute), three (clamp: the value, its low
// bounds, its high bounds; a scalar bound a vector made of it first). `vector_equal` has no destination: its two
// vectors and a bool, by IEEE per component (R1). An `int` vector's likewise, trapping per component in order (Q4),
// with `%` in each of `/`'s shapes (R6); its equality is `compare`'s, its bytes (R1). `vector_to_ivector` and
// `ivector_to_vector` convert each component (R3), the first that traps the trap, nothing written then. A swizzle
// (R5): `swizzle_read` the destination, written whole, then the source, the immediate its lanes, two bits each from
// the low ones, and their count above them; `swizzle_write` the target, written in it at those lanes, then the source
// vector of the swizzle's length.
PYCO_SCRIPT_OPERATION(vector_add, "vector_add", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_subtract, "vector_subtract", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_multiply, "vector_multiply", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_divide, "vector_divide", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_scale, "vector_scale", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_divide_scalar, "vector_divide_scalar", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_scalar_divide, "vector_scalar_divide", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_negate, "vector_negate", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_absolute, "vector_absolute", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_minimum, "vector_minimum", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_maximum, "vector_maximum", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_clamp, "vector_clamp", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_equal, "vector_equal", vector_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(ivector_add, "ivector_add", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_subtract, "ivector_subtract", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_multiply, "ivector_multiply", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_divide, "ivector_divide", vector_call, none, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_remainder, "ivector_remainder", vector_call, none, TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_scale, "ivector_scale", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_divide_scalar, "ivector_divide_scalar", vector_call, none, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_scalar_divide, "ivector_scalar_divide", vector_call, none, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_remainder_scalar, "ivector_remainder_scalar", vector_call, none, TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_scalar_remainder, "ivector_scalar_remainder", vector_call, none, TRAP_DIVISION_BY_ZERO, none, shared)
PYCO_SCRIPT_OPERATION(ivector_negate, "ivector_negate", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_absolute, "ivector_absolute", vector_call, none, TRAP_INTEGER_OVERFLOW, none, shared)
PYCO_SCRIPT_OPERATION(ivector_minimum, "ivector_minimum", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(ivector_maximum, "ivector_maximum", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(ivector_clamp, "ivector_clamp", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_to_ivector, "vector_to_ivector", vector_call, none, TRAP_CONVERSION_OUT_OF_RANGE, none, shared)
PYCO_SCRIPT_OPERATION(ivector_to_vector, "ivector_to_vector", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(swizzle_read, "swizzle_read", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(swizzle_write, "swizzle_write", vector_call, none, 0, none, shared)
// The products of 15 (08-2, R23), each computed by core/vectors.h's one formula, never trapping: the destination,
// written whole, then the two sources. `quaternion_multiply` two `quat`s, a `quat`; `quaternion_rotate` a `quat` and a
// `vec3`, a `vec3`; `matrix_vector` a matrix and a vector of its count, that vector's type; `matrix_multiply` two
// matrices of one type, that type; `matrix_resize` the destination and one matrix of the other size, `mat3(m4)` and
// `mat4(m3)` (U6). Every other operation of a `quat` or a matrix is a vector operation over its components, 4, 9 or
// 16 of them, its places the `quat`'s or the matrix's.
PYCO_SCRIPT_OPERATION(quaternion_multiply, "quaternion_multiply", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(quaternion_rotate, "quaternion_rotate", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(matrix_vector, "matrix_vector", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(matrix_multiply, "matrix_multiply", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(matrix_resize, "matrix_resize", vector_call, none, 0, none, shared)
// 21's `math` (plans/005-data 09 Q10, R15), one operation a function, typed, never lowered here: a target maps each or
// lowers it itself (D2), the capability `math` saying it does. Each is computed by core/math.h's routine. On a scalar
// of one float type, the result of it: the rounding functions, `sqrt`, `fract`, `sign`, `radians`, `degrees`; `mod`
// and `step` (the edge, then x) of two; `mix` and `smoothstep` of three. On two values of one integer type, the
// divisions, each trapping as 03's `/` and `%` do (R5): `div_*` with both traps, `mod_*` with division_by_zero alone.
PYCO_SCRIPT_OPERATION(math_floor, "math_floor", unary, floats, 0, math_floor, apart)
PYCO_SCRIPT_OPERATION(math_ceil, "math_ceil", unary, floats, 0, math_ceil, apart)
PYCO_SCRIPT_OPERATION(math_trunc, "math_trunc", unary, floats, 0, math_trunc, apart)
PYCO_SCRIPT_OPERATION(math_round, "math_round", unary, floats, 0, math_round, apart)
PYCO_SCRIPT_OPERATION(math_sqrt, "math_sqrt", unary, floats, 0, math_sqrt, apart)
PYCO_SCRIPT_OPERATION(math_fract, "math_fract", unary, floats, 0, math_fract, apart)
PYCO_SCRIPT_OPERATION(math_sign, "math_sign", unary, floats, 0, math_sign, apart)
PYCO_SCRIPT_OPERATION(math_radians, "math_radians", unary, floats, 0, math_radians, apart)
PYCO_SCRIPT_OPERATION(math_degrees, "math_degrees", unary, floats, 0, math_degrees, apart)
PYCO_SCRIPT_OPERATION(math_mod, "math_mod", binary, floats, 0, math_mod, apart)
PYCO_SCRIPT_OPERATION(math_step, "math_step", binary, floats, 0, math_step, apart)
PYCO_SCRIPT_OPERATION(math_mix, "math_mix", ternary, floats, 0, math_mix, apart)
PYCO_SCRIPT_OPERATION(math_smoothstep, "math_smoothstep", ternary, floats, 0, math_smoothstep, apart)
// The transcendentals (R1, R2, R3, R10): float32's at 09-2, correctly rounded, atan2 (y, then x) and pow under one unit
// in the last place; float64's at 09-3, each under one unit in the last place, the same bits everywhere.
PYCO_SCRIPT_OPERATION(math_sin, "math_sin", unary, floats, 0, math_sin, apart)
PYCO_SCRIPT_OPERATION(math_cos, "math_cos", unary, floats, 0, math_cos, apart)
PYCO_SCRIPT_OPERATION(math_tan, "math_tan", unary, floats, 0, math_tan, apart)
PYCO_SCRIPT_OPERATION(math_asin, "math_asin", unary, floats, 0, math_asin, apart)
PYCO_SCRIPT_OPERATION(math_acos, "math_acos", unary, floats, 0, math_acos, apart)
PYCO_SCRIPT_OPERATION(math_atan, "math_atan", unary, floats, 0, math_atan, apart)
PYCO_SCRIPT_OPERATION(math_exp, "math_exp", unary, floats, 0, math_exp, apart)
PYCO_SCRIPT_OPERATION(math_exp2, "math_exp2", unary, floats, 0, math_exp2, apart)
PYCO_SCRIPT_OPERATION(math_log, "math_log", unary, floats, 0, math_log, apart)
PYCO_SCRIPT_OPERATION(math_log2, "math_log2", unary, floats, 0, math_log2, apart)
PYCO_SCRIPT_OPERATION(math_log10, "math_log10", unary, floats, 0, math_log10, apart)
PYCO_SCRIPT_OPERATION(math_atan2, "math_atan2", binary, floats, 0, math_atan2, apart)
PYCO_SCRIPT_OPERATION(math_pow, "math_pow", binary, floats, 0, math_pow, apart)
PYCO_SCRIPT_OPERATION(div_floor, "div_floor", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, div_floor, apart)
PYCO_SCRIPT_OPERATION(mod_floor, "mod_floor", binary, integers, TRAP_DIVISION_BY_ZERO, mod_floor, apart)
PYCO_SCRIPT_OPERATION(div_euclid, "div_euclid", binary, integers, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, div_euclid, apart)
PYCO_SCRIPT_OPERATION(mod_euclid, "mod_euclid", binary, integers, TRAP_DIVISION_BY_ZERO, mod_euclid, apart)
// On a float vector, or a `quat` where 21 says so, by its places as 08's: `vector_math` the destination, then the
// function's sources by its operand count (math_operands), the function (core::math_function_t) the immediate and part
// of its type; `vector_normalize` and `vector_cross` the destination, then one source and two; `vector_dot`,
// `vector_length` and `vector_distance` their sources, two, one and two, and a `float` result.
PYCO_SCRIPT_OPERATION(vector_math, "vector_math", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_normalize, "vector_normalize", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_cross, "vector_cross", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(vector_dot, "vector_dot", vector_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(vector_length, "vector_length", vector_call, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(vector_distance, "vector_distance", vector_call, none, 0, none, apart)
// 21's matrices' and quaternions' functions (09-4, R26), each computed by core/math.h's one routine, the function
// (core::matrix_function_t) the immediate and part of its type: `matrix_math` the destination, then the function's
// sources by their places, a `mat3`, `mat4`, `quat` or `vec3` each as the function takes, and `quat_axis_angle`'s
// angle or `slerp`'s t one `float` operand; `matrix_determinant` its matrix's place and one `float` result.
PYCO_SCRIPT_OPERATION(matrix_math, "matrix_math", vector_call, none, 0, none, shared)
PYCO_SCRIPT_OPERATION(matrix_determinant, "matrix_determinant", vector_call, none, 0, none, apart)
// A struct moved whole (R3): the destination gets the source's leaves, and the source is left zero, a string in it
// "", so its counts move with it and none changes.
PYCO_SCRIPT_OPERATION(move, "move", move, none, 0, none, apart)

// Terminators, each a block's last instruction.
PYCO_SCRIPT_OPERATION(jump, "jump", jump, none, 0, none, apart)
PYCO_SCRIPT_OPERATION(branch, "branch", branch, bools, 0, none, apart)
PYCO_SCRIPT_OPERATION(switch_branch, "switch", switch_branch, integers, 0, none, apart)
PYCO_SCRIPT_OPERATION(return_values, "return", return_values, none, 0, none, apart)
// A trap with a message (005/05 R28): `assert`'s or `must`'s, its one access the string its failing path made, its
// immediate the trap, one of those three.
PYCO_SCRIPT_OPERATION(trap_message, "trap_message", trap_message, none, TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none, apart)
// Its immediate names its trap: an `assert`'s, an enum's conversion's (005/03 R3), or `must`'s (005/04 R11).
PYCO_SCRIPT_OPERATION(trap, "trap", trap, none, TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none, apart)
