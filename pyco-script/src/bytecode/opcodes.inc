// bytecode/opcodes.inc - every opcode of Pyco Script's bytecode, defined once (plans/003 07 R1, V6): the enum, the
// names, the encoder and decoder, the disassembler, stage 08's per-operand rules and the VM's handler table all come
// from this list.
//
//     PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics)
//
// - `format` is how the instruction's words hold its operands (format_t): which bytes are registers written and read,
//   and what the second word holds, an immediate, an offset, or an index.
// - `page` is `primary`, its code the opcode byte, or `extended`, run through the primary `extended` with its code in
//   `c` (R3). Which page is decided by use, not by family, so moving a row changes no handler.
// - `result` and `operands` are the type, or the class of types, of the register written and of those read
//   (type_class_t). A class's opcode serves every type of it on canonical bits, every operand of one type, which the
//   result keeps; stage 08's dataflow carries the concrete type through it and refuses mixed operands (R1).
// - `traps` is every trap it may raise, as TRAP_* bits, which the IR's table gives too, entry for entry (G3's rule).
// - `evaluation`, `kind` and `other` are what core's evaluator computes it with (core/evaluate.h), on its operands'
//   canonical bits: an opcode of a class names the 64-bit kind that reads every type of it; `none` for one no
//   evaluator runs.
// - `writes` is each reference it writes through or moves from (writes_t, plans/005-data 06 R41), which must be a
//   mutable one; every other reference it takes it only reads. Each row states it, so no row writes by default.
// - `semantics` is one line, in the disassembler's terms: registers a, b, c and d, the immediate, the offset.

// Checked integer arithmetic (03) of 32 and 64 bits, one opcode per type, since each traps at its own bounds.
PYCO_SCRIPT_OPCODE(add_int32, abc, primary, int32, int32, TRAP_INTEGER_OVERFLOW, add, int32, int32, none, "a = b + c, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_int64, abc, primary, int64, int64, TRAP_INTEGER_OVERFLOW, add, int64, int64, none, "a = b + c, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_uint32, abc, primary, uint32, uint32, TRAP_INTEGER_OVERFLOW, add, uint32, uint32, none, "a = b + c, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_uint64, abc, primary, uint64, uint64, TRAP_INTEGER_OVERFLOW, add, uint64, uint64, none, "a = b + c, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(subtract_int32, abc, primary, int32, int32, TRAP_INTEGER_OVERFLOW, subtract, int32, int32, none, "a = b - c, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_int64, abc, primary, int64, int64, TRAP_INTEGER_OVERFLOW, subtract, int64, int64, none, "a = b - c, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_uint32, abc, primary, uint32, uint32, TRAP_INTEGER_OVERFLOW, subtract, uint32, uint32, none, "a = b - c, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_uint64, abc, primary, uint64, uint64, TRAP_INTEGER_OVERFLOW, subtract, uint64, uint64, none, "a = b - c, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(multiply_int32, abc, primary, int32, int32, TRAP_INTEGER_OVERFLOW, multiply, int32, int32, none, "a = b * c, trapping when the product does not fit")
PYCO_SCRIPT_OPCODE(multiply_int64, abc, primary, int64, int64, TRAP_INTEGER_OVERFLOW, multiply, int64, int64, none, "a = b * c, trapping when the product does not fit")
PYCO_SCRIPT_OPCODE(multiply_uint32, abc, primary, uint32, uint32, TRAP_INTEGER_OVERFLOW, multiply, uint32, uint32, none, "a = b * c, trapping when the product does not fit")
PYCO_SCRIPT_OPCODE(multiply_uint64, abc, primary, uint64, uint64, TRAP_INTEGER_OVERFLOW, multiply, uint64, uint64, none, "a = b * c, trapping when the product does not fit")
PYCO_SCRIPT_OPCODE(divide_int32, abc, primary, int32, int32, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide, int32, int32, none, "a = b / c, truncated, trapping on a zero divisor and on the minimum by -1")
PYCO_SCRIPT_OPCODE(divide_int64, abc, primary, int64, int64, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide, int64, int64, none, "a = b / c, truncated, trapping on a zero divisor and on the minimum by -1")
PYCO_SCRIPT_OPCODE(divide_uint32, abc, primary, uint32, uint32, TRAP_DIVISION_BY_ZERO, divide, uint32, uint32, none, "a = b / c, truncated, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(divide_uint64, abc, primary, uint64, uint64, TRAP_DIVISION_BY_ZERO, divide, uint64, uint64, none, "a = b / c, truncated, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(remainder_int32, abc, primary, int32, int32, TRAP_DIVISION_BY_ZERO, remainder, int32, int32, none, "a = b % c, of the dividend's sign, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(remainder_int64, abc, primary, int64, int64, TRAP_DIVISION_BY_ZERO, remainder, int64, int64, none, "a = b % c, of the dividend's sign, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(remainder_uint32, abc, primary, uint32, uint32, TRAP_DIVISION_BY_ZERO, remainder, uint32, uint32, none, "a = b % c, of the dividend's sign, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(remainder_uint64, abc, primary, uint64, uint64, TRAP_DIVISION_BY_ZERO, remainder, uint64, uint64, none, "a = b % c, of the dividend's sign, trapping on a zero divisor")
PYCO_SCRIPT_OPCODE(negate_int32, ab, primary, int32, int32, TRAP_INTEGER_OVERFLOW, negate, int32, int32, none, "a = -b, trapping on the minimum")
PYCO_SCRIPT_OPCODE(negate_int64, ab, primary, int64, int64, TRAP_INTEGER_OVERFLOW, negate, int64, int64, none, "a = -b, trapping on the minimum")
PYCO_SCRIPT_OPCODE(absolute_int32, ab, primary, int32, int32, TRAP_INTEGER_OVERFLOW, absolute, int32, int32, none, "a = |b|, trapping on the minimum")
PYCO_SCRIPT_OPCODE(absolute_int64, ab, primary, int64, int64, TRAP_INTEGER_OVERFLOW, absolute, int64, int64, none, "a = |b|, trapping on the minimum")
PYCO_SCRIPT_OPCODE(add_immediate_int32, ab_immediate, primary, int32, int32, TRAP_INTEGER_OVERFLOW, add, int32, int32, none, "a = b + the immediate, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_immediate_int64, ab_immediate, primary, int64, int64, TRAP_INTEGER_OVERFLOW, add, int64, int64, none, "a = b + the immediate, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_immediate_uint32, ab_immediate, primary, uint32, uint32, TRAP_INTEGER_OVERFLOW, add, uint32, uint32, none, "a = b + the immediate, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(add_immediate_uint64, ab_immediate, primary, uint64, uint64, TRAP_INTEGER_OVERFLOW, add, uint64, uint64, none, "a = b + the immediate, trapping when the sum does not fit")
PYCO_SCRIPT_OPCODE(subtract_immediate_int32, ab_immediate, primary, int32, int32, TRAP_INTEGER_OVERFLOW, subtract, int32, int32, none, "a = b - the immediate, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_immediate_int64, ab_immediate, primary, int64, int64, TRAP_INTEGER_OVERFLOW, subtract, int64, int64, none, "a = b - the immediate, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_immediate_uint32, ab_immediate, primary, uint32, uint32, TRAP_INTEGER_OVERFLOW, subtract, uint32, uint32, none, "a = b - the immediate, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(subtract_immediate_uint64, ab_immediate, primary, uint64, uint64, TRAP_INTEGER_OVERFLOW, subtract, uint64, uint64, none, "a = b - the immediate, trapping when the difference does not fit")
PYCO_SCRIPT_OPCODE(remainder_immediate_int32, ab_immediate, primary, int32, int32, 0, remainder, int32, int32, none, "a = b % the immediate, which is neither 0 nor -1, of the dividend's sign")
PYCO_SCRIPT_OPCODE(shift_right_immediate_uint32, ab_immediate, primary, uint32, uint32, 0, shift_right, uint32, int64, none, "a = b >> the immediate, which is under 32")
PYCO_SCRIPT_OPCODE(bit_and_immediate, ab_immediate, primary, int32, integer, 0, bit_and, int64, int64, none, "a = b & the immediate, which is not below 0: an integer of any type of 32 bits or more")

// Wrapping and saturating arithmetic (03's built-in functions), one opcode per type, the wrapping of 32 and 64 bits.
// Saturating arithmetic on 8- and 16-bit integers is rare, so it is on the extended page (R3).
PYCO_SCRIPT_OPCODE(wrapping_add_int32, abc, primary, int32, int32, 0, wrapping_add, int32, int32, none, "a = b + c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_add_int64, abc, primary, int64, int64, 0, wrapping_add, int64, int64, none, "a = b + c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_add_uint32, abc, primary, uint32, uint32, 0, wrapping_add, uint32, uint32, none, "a = b + c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_add_uint64, abc, primary, uint64, uint64, 0, wrapping_add, uint64, uint64, none, "a = b + c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_subtract_int32, abc, primary, int32, int32, 0, wrapping_subtract, int32, int32, none, "a = b - c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_subtract_int64, abc, primary, int64, int64, 0, wrapping_subtract, int64, int64, none, "a = b - c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_subtract_uint32, abc, primary, uint32, uint32, 0, wrapping_subtract, uint32, uint32, none, "a = b - c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_subtract_uint64, abc, primary, uint64, uint64, 0, wrapping_subtract, uint64, uint64, none, "a = b - c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_multiply_int32, abc, primary, int32, int32, 0, wrapping_multiply, int32, int32, none, "a = b * c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_multiply_int64, abc, primary, int64, int64, 0, wrapping_multiply, int64, int64, none, "a = b * c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_multiply_uint32, abc, primary, uint32, uint32, 0, wrapping_multiply, uint32, uint32, none, "a = b * c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_multiply_uint64, abc, primary, uint64, uint64, 0, wrapping_multiply, uint64, uint64, none, "a = b * c, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_negate_int32, ab, primary, int32, int32, 0, wrapping_negate, int32, int32, none, "a = -b, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_negate_int64, ab, primary, int64, int64, 0, wrapping_negate, int64, int64, none, "a = -b, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_negate_uint32, ab, primary, uint32, uint32, 0, wrapping_negate, uint32, uint32, none, "a = -b, wrapped to the type")
PYCO_SCRIPT_OPCODE(wrapping_negate_uint64, ab, primary, uint64, uint64, 0, wrapping_negate, uint64, uint64, none, "a = -b, wrapped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_int8, abc, extended, int8, int8, 0, saturating_add, int8, int8, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_int16, abc, extended, int16, int16, 0, saturating_add, int16, int16, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_int32, abc, primary, int32, int32, 0, saturating_add, int32, int32, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_int64, abc, primary, int64, int64, 0, saturating_add, int64, int64, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_uint8, abc, extended, uint8, uint8, 0, saturating_add, uint8, uint8, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_uint16, abc, extended, uint16, uint16, 0, saturating_add, uint16, uint16, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_uint32, abc, primary, uint32, uint32, 0, saturating_add, uint32, uint32, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_add_uint64, abc, primary, uint64, uint64, 0, saturating_add, uint64, uint64, none, "a = b + c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_int8, abc, extended, int8, int8, 0, saturating_subtract, int8, int8, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_int16, abc, extended, int16, int16, 0, saturating_subtract, int16, int16, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_int32, abc, primary, int32, int32, 0, saturating_subtract, int32, int32, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_int64, abc, primary, int64, int64, 0, saturating_subtract, int64, int64, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_uint8, abc, extended, uint8, uint8, 0, saturating_subtract, uint8, uint8, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_uint16, abc, extended, uint16, uint16, 0, saturating_subtract, uint16, uint16, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_uint32, abc, primary, uint32, uint32, 0, saturating_subtract, uint32, uint32, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_subtract_uint64, abc, primary, uint64, uint64, 0, saturating_subtract, uint64, uint64, none, "a = b - c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_int8, abc, extended, int8, int8, 0, saturating_multiply, int8, int8, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_int16, abc, extended, int16, int16, 0, saturating_multiply, int16, int16, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_int32, abc, primary, int32, int32, 0, saturating_multiply, int32, int32, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_int64, abc, primary, int64, int64, 0, saturating_multiply, int64, int64, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_uint8, abc, extended, uint8, uint8, 0, saturating_multiply, uint8, uint8, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_uint16, abc, extended, uint16, uint16, 0, saturating_multiply, uint16, uint16, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_uint32, abc, primary, uint32, uint32, 0, saturating_multiply, uint32, uint32, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_multiply_uint64, abc, primary, uint64, uint64, 0, saturating_multiply, uint64, uint64, none, "a = b * c, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_int8, ab, extended, int8, int8, 0, saturating_negate, int8, int8, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_int16, ab, extended, int16, int16, 0, saturating_negate, int16, int16, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_int32, ab, primary, int32, int32, 0, saturating_negate, int32, int32, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_int64, ab, primary, int64, int64, 0, saturating_negate, int64, int64, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_uint8, ab, extended, uint8, uint8, 0, saturating_negate, uint8, uint8, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_uint16, ab, extended, uint16, uint16, 0, saturating_negate, uint16, uint16, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_uint32, ab, primary, uint32, uint32, 0, saturating_negate, uint32, uint32, none, "a = -b, clamped to the type")
PYCO_SCRIPT_OPCODE(saturating_negate_uint64, ab, primary, uint64, uint64, 0, saturating_negate, uint64, uint64, none, "a = -b, clamped to the type")

// Bitwise operators and `!` (03). `and`, `or` and `xor` keep both extensions, so one opcode serves every integer type;
// `bit_not` keeps the sign extension, so one serves the signed types, and the unsigned ones mask to their width.
// `bit_not_narrow` is the unsigned ones' of 8 and 16 bits.
PYCO_SCRIPT_OPCODE(bit_and, abc, primary, integer, integer, 0, bit_and, int64, int64, none, "a = b & c, of one integer type")
PYCO_SCRIPT_OPCODE(bit_or, abc, primary, integer, integer, 0, bit_or, int64, int64, none, "a = b | c, of one integer type")
PYCO_SCRIPT_OPCODE(bit_xor, abc, primary, integer, integer, 0, bit_xor, int64, int64, none, "a = b ^ c, of one integer type")
PYCO_SCRIPT_OPCODE(bit_not_signed, ab, primary, signed_integer, signed_integer, 0, bit_not, int64, int64, none, "a = ~b, of one signed type")
PYCO_SCRIPT_OPCODE(bit_not_uint32, ab, primary, uint32, uint32, 0, bit_not, uint32, uint32, none, "a = ~b")
PYCO_SCRIPT_OPCODE(bit_not_uint64, ab, primary, uint64, uint64, 0, bit_not, uint64, uint64, none, "a = ~b")
PYCO_SCRIPT_OPCODE(logic_not, ab, primary, boolean, boolean, 0, logic_not, boolean, boolean, none, "a = !b")

// Shifts and rotations (03), one opcode per shifted type, the shifts of 32 and 64 bits. The count is any integer
// type: its canonical bits read as an int64 give its value whenever that is below 2^63, and a negative int64
// otherwise, which a shift refuses as any count past the width and a rotation reduces modulo the width, as the count
// itself would be. Rotations are on the extended page.
PYCO_SCRIPT_OPCODE(shift_left_int32, abc_count, primary, int32, int32, TRAP_SHIFT_OUT_OF_RANGE, shift_left, int32, int64, none, "a = b << c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_left_int64, abc_count, primary, int64, int64, TRAP_SHIFT_OUT_OF_RANGE, shift_left, int64, int64, none, "a = b << c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_left_uint32, abc_count, primary, uint32, uint32, TRAP_SHIFT_OUT_OF_RANGE, shift_left, uint32, int64, none, "a = b << c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_left_uint64, abc_count, primary, uint64, uint64, TRAP_SHIFT_OUT_OF_RANGE, shift_left, uint64, int64, none, "a = b << c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_right_int32, abc_count, primary, int32, int32, TRAP_SHIFT_OUT_OF_RANGE, shift_right, int32, int64, none, "a = b >> c, arithmetic for a signed type, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_right_int64, abc_count, primary, int64, int64, TRAP_SHIFT_OUT_OF_RANGE, shift_right, int64, int64, none, "a = b >> c, arithmetic for a signed type, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_right_uint32, abc_count, primary, uint32, uint32, TRAP_SHIFT_OUT_OF_RANGE, shift_right, uint32, int64, none, "a = b >> c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(shift_right_uint64, abc_count, primary, uint64, uint64, TRAP_SHIFT_OUT_OF_RANGE, shift_right, uint64, int64, none, "a = b >> c, trapping on a count outside the width")
PYCO_SCRIPT_OPCODE(rotate_left_int8, abc_count, extended, int8, int8, 0, rotate_left, int8, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_int16, abc_count, extended, int16, int16, 0, rotate_left, int16, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_int32, abc_count, extended, int32, int32, 0, rotate_left, int32, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_int64, abc_count, extended, int64, int64, 0, rotate_left, int64, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_uint8, abc_count, extended, uint8, uint8, 0, rotate_left, uint8, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_uint16, abc_count, extended, uint16, uint16, 0, rotate_left, uint16, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_uint32, abc_count, extended, uint32, uint32, 0, rotate_left, uint32, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_left_uint64, abc_count, extended, uint64, uint64, 0, rotate_left, uint64, int64, none, "a = b rotated left by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_int8, abc_count, extended, int8, int8, 0, rotate_right, int8, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_int16, abc_count, extended, int16, int16, 0, rotate_right, int16, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_int32, abc_count, extended, int32, int32, 0, rotate_right, int32, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_int64, abc_count, extended, int64, int64, 0, rotate_right, int64, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_uint8, abc_count, extended, uint8, uint8, 0, rotate_right, uint8, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_uint16, abc_count, extended, uint16, uint16, 0, rotate_right, uint16, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_uint32, abc_count, extended, uint32, uint32, 0, rotate_right, uint32, int64, none, "a = b rotated right by c modulo the width")
PYCO_SCRIPT_OPCODE(rotate_right_uint64, abc_count, extended, uint64, uint64, 0, rotate_right, uint64, int64, none, "a = b rotated right by c modulo the width")

// The arithmetic, the bitwise not and the shifts of 8 and 16 bits (03; plans/008-speed 01 L1), one row for an
// operation's two or four types: it names its type in the second word's third byte, its operands' and its result's but
// for a shift's count, any integer's. Rare, so on the extended page. In this order, by which `CHARGES.narrow` holds
// their charges.
PYCO_SCRIPT_OPCODE(add_narrow, narrow_abc, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW, add, none, none, none, "a = b + c, trapping when the sum does not fit, of its type")
PYCO_SCRIPT_OPCODE(subtract_narrow, narrow_abc, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW, subtract, none, none, none, "a = b - c, trapping when the difference does not fit, of its type")
PYCO_SCRIPT_OPCODE(multiply_narrow, narrow_abc, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW, multiply, none, none, none, "a = b * c, trapping when the product does not fit, of its type")
PYCO_SCRIPT_OPCODE(divide_narrow, narrow_abc, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, divide, none, none, none, "a = b / c, truncated, trapping on a zero divisor and on a signed minimum by -1, of its type")
PYCO_SCRIPT_OPCODE(remainder_narrow, narrow_abc, extended, narrow_integer, narrow_integer, TRAP_DIVISION_BY_ZERO, remainder, none, none, none, "a = b % c, of the dividend's sign, trapping on a zero divisor, of its type")
PYCO_SCRIPT_OPCODE(negate_narrow, narrow_ab, extended, narrow_signed, narrow_signed, TRAP_INTEGER_OVERFLOW, negate, none, none, none, "a = -b, trapping on the minimum, of its type")
PYCO_SCRIPT_OPCODE(absolute_narrow, narrow_ab, extended, narrow_signed, narrow_signed, TRAP_INTEGER_OVERFLOW, absolute, none, none, none, "a = |b|, trapping on the minimum, of its type")
PYCO_SCRIPT_OPCODE(add_immediate_narrow, narrow_ab_immediate, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW, add, none, none, none, "a = b + the immediate, trapping when the sum does not fit, of its type")
PYCO_SCRIPT_OPCODE(subtract_immediate_narrow, narrow_ab_immediate, extended, narrow_integer, narrow_integer, TRAP_INTEGER_OVERFLOW, subtract, none, none, none, "a = b - the immediate, trapping when the difference does not fit, of its type")
PYCO_SCRIPT_OPCODE(wrapping_add_narrow, narrow_abc, extended, narrow_integer, narrow_integer, 0, wrapping_add, none, none, none, "a = b + c, wrapped to the type, of its type")
PYCO_SCRIPT_OPCODE(wrapping_subtract_narrow, narrow_abc, extended, narrow_integer, narrow_integer, 0, wrapping_subtract, none, none, none, "a = b - c, wrapped to the type, of its type")
PYCO_SCRIPT_OPCODE(wrapping_multiply_narrow, narrow_abc, extended, narrow_integer, narrow_integer, 0, wrapping_multiply, none, none, none, "a = b * c, wrapped to the type, of its type")
PYCO_SCRIPT_OPCODE(wrapping_negate_narrow, narrow_ab, extended, narrow_integer, narrow_integer, 0, wrapping_negate, none, none, none, "a = -b, wrapped to the type, of its type")
PYCO_SCRIPT_OPCODE(bit_not_narrow, narrow_ab, extended, narrow_unsigned, narrow_unsigned, 0, bit_not, none, none, none, "a = ~b, of its type")
PYCO_SCRIPT_OPCODE(shift_left_narrow, narrow_abc_count, extended, narrow_integer, narrow_integer, TRAP_SHIFT_OUT_OF_RANGE, shift_left, none, none, none, "a = b << c, trapping on a count outside the width, of its type")
PYCO_SCRIPT_OPCODE(shift_right_narrow, narrow_abc_count, extended, narrow_integer, narrow_integer, TRAP_SHIFT_OUT_OF_RANGE, shift_right, none, none, none, "a = b >> c, arithmetic for a signed type, trapping on a count outside the width, of its type")

// Floats' arithmetic (03), which never traps.
PYCO_SCRIPT_OPCODE(add_float32, abc, primary, float32, float32, 0, add, float32, float32, none, "a = b + c")
PYCO_SCRIPT_OPCODE(add_float64, abc, primary, float64, float64, 0, add, float64, float64, none, "a = b + c")
PYCO_SCRIPT_OPCODE(subtract_float32, abc, primary, float32, float32, 0, subtract, float32, float32, none, "a = b - c")
PYCO_SCRIPT_OPCODE(subtract_float64, abc, primary, float64, float64, 0, subtract, float64, float64, none, "a = b - c")
PYCO_SCRIPT_OPCODE(multiply_float32, abc, primary, float32, float32, 0, multiply, float32, float32, none, "a = b * c")
PYCO_SCRIPT_OPCODE(multiply_float64, abc, primary, float64, float64, 0, multiply, float64, float64, none, "a = b * c")
PYCO_SCRIPT_OPCODE(divide_float32, abc, primary, float32, float32, 0, divide, float32, float32, none, "a = b / c")
PYCO_SCRIPT_OPCODE(divide_float64, abc, primary, float64, float64, 0, divide, float64, float64, none, "a = b / c")
PYCO_SCRIPT_OPCODE(remainder_float32, abc, primary, float32, float32, 0, remainder, float32, float32, none, "a = fmod(b, c)")
PYCO_SCRIPT_OPCODE(remainder_float64, abc, primary, float64, float64, 0, remainder, float64, float64, none, "a = fmod(b, c)")
PYCO_SCRIPT_OPCODE(negate_float32, ab, primary, float32, float32, 0, negate, float32, float32, none, "a = -b")
PYCO_SCRIPT_OPCODE(negate_float64, ab, primary, float64, float64, 0, negate, float64, float64, none, "a = -b")
PYCO_SCRIPT_OPCODE(absolute_float32, ab, primary, float32, float32, 0, absolute, float32, float32, none, "a = |b|")
PYCO_SCRIPT_OPCODE(absolute_float64, ab, primary, float64, float64, 0, absolute, float64, float64, none, "a = |b|")

// `min`, `max` and `clamp` (03), one opcode per order: signed integers, unsigned ones, and each float type.
PYCO_SCRIPT_OPCODE(minimum_signed, abc, primary, signed_integer, signed_integer, 0, minimum, int64, int64, none, "a = min(b, c)")
PYCO_SCRIPT_OPCODE(minimum_unsigned, abc, primary, unsigned_integer, unsigned_integer, 0, minimum, uint64, uint64, none, "a = min(b, c)")
PYCO_SCRIPT_OPCODE(minimum_float32, abc, primary, float32, float32, 0, minimum, float32, float32, none, "a = min(b, c)")
PYCO_SCRIPT_OPCODE(minimum_float64, abc, primary, float64, float64, 0, minimum, float64, float64, none, "a = min(b, c)")
PYCO_SCRIPT_OPCODE(maximum_signed, abc, primary, signed_integer, signed_integer, 0, maximum, int64, int64, none, "a = max(b, c)")
PYCO_SCRIPT_OPCODE(maximum_unsigned, abc, primary, unsigned_integer, unsigned_integer, 0, maximum, uint64, uint64, none, "a = max(b, c)")
PYCO_SCRIPT_OPCODE(maximum_float32, abc, primary, float32, float32, 0, maximum, float32, float32, none, "a = max(b, c)")
PYCO_SCRIPT_OPCODE(maximum_float64, abc, primary, float64, float64, 0, maximum, float64, float64, none, "a = max(b, c)")
PYCO_SCRIPT_OPCODE(clamp_signed, abcd, primary, signed_integer, signed_integer, 0, clamp, int64, int64, none, "a = clamp(b, c, d), d the second word's register")
PYCO_SCRIPT_OPCODE(clamp_unsigned, abcd, primary, unsigned_integer, unsigned_integer, 0, clamp, uint64, uint64, none, "a = clamp(b, c, d), d the second word's register")
PYCO_SCRIPT_OPCODE(clamp_float32, abcd, primary, float32, float32, 0, clamp, float32, float32, none, "a = clamp(b, c, d), d the second word's register")
PYCO_SCRIPT_OPCODE(clamp_float64, abcd, primary, float64, float64, 0, clamp, float64, float64, none, "a = clamp(b, c, d), d the second word's register")

// Comparisons giving a bool (03). Equality of canonical bits is one opcode for every integer type and `bool`; order is
// one for the signed types and one for the unsigned ones; each float type has its own, for NaN and -0.0. `>` and `>=`
// are `<` and `<=` with the operands swapped.
PYCO_SCRIPT_OPCODE(equal, abc, primary, boolean, integer_or_bool, 0, equal, int64, int64, none, "a = b == c, of one integer type or bool")
PYCO_SCRIPT_OPCODE(not_equal, abc, primary, boolean, integer_or_bool, 0, not_equal, int64, int64, none, "a = b != c, of one integer type or bool")
PYCO_SCRIPT_OPCODE(less_signed, abc, primary, boolean, signed_integer, 0, less, int64, int64, none, "a = b < c, of one signed type")
PYCO_SCRIPT_OPCODE(less_unsigned, abc, primary, boolean, unsigned_integer, 0, less, uint64, uint64, none, "a = b < c, of one unsigned type")
PYCO_SCRIPT_OPCODE(less_equal_signed, abc, primary, boolean, signed_integer, 0, less_equal, int64, int64, none, "a = b <= c, of one signed type")
PYCO_SCRIPT_OPCODE(less_equal_unsigned, abc, primary, boolean, unsigned_integer, 0, less_equal, uint64, uint64, none, "a = b <= c, of one unsigned type")
PYCO_SCRIPT_OPCODE(equal_float32, abc, primary, boolean, float32, 0, equal, float32, float32, none, "a = b == c")
PYCO_SCRIPT_OPCODE(not_equal_float32, abc, primary, boolean, float32, 0, not_equal, float32, float32, none, "a = b != c")
PYCO_SCRIPT_OPCODE(less_float32, abc, primary, boolean, float32, 0, less, float32, float32, none, "a = b < c")
PYCO_SCRIPT_OPCODE(less_equal_float32, abc, primary, boolean, float32, 0, less_equal, float32, float32, none, "a = b <= c")
PYCO_SCRIPT_OPCODE(equal_float64, abc, primary, boolean, float64, 0, equal, float64, float64, none, "a = b == c")
PYCO_SCRIPT_OPCODE(not_equal_float64, abc, primary, boolean, float64, 0, not_equal, float64, float64, none, "a = b != c")
PYCO_SCRIPT_OPCODE(less_float64, abc, primary, boolean, float64, 0, less, float64, float64, none, "a = b < c")
PYCO_SCRIPT_OPCODE(less_equal_float64, abc, primary, boolean, float64, 0, less_equal, float64, float64, none, "a = b <= c")

// Fused compare-and-branch (L9, R4): a comparison whose one use is the branch after it. Each jumps by its offset when
// its comparison holds, or, `unless`, when it does not, which a float's NaN needs, since `!(a < b)` is not `a >= b`.
// A short immediate is 16 bits in `b` and `c`, extended as the opcode's types are.
PYCO_SCRIPT_OPCODE(branch_equal, branch_registers, primary, none, integer_or_bool, 0, equal, int64, int64, none, "jump when a == b, of one integer type or bool")
PYCO_SCRIPT_OPCODE(branch_not_equal, branch_registers, primary, none, integer_or_bool, 0, not_equal, int64, int64, none, "jump when a != b, of one integer type or bool")
PYCO_SCRIPT_OPCODE(branch_less_signed, branch_registers, primary, none, signed_integer, 0, less, int64, int64, none, "jump when a < b, of one signed type")
PYCO_SCRIPT_OPCODE(branch_less_unsigned, branch_registers, primary, none, unsigned_integer, 0, less, uint64, uint64, none, "jump when a < b, of one unsigned type")
PYCO_SCRIPT_OPCODE(branch_less_equal_signed, branch_registers, primary, none, signed_integer, 0, less_equal, int64, int64, none, "jump when a <= b, of one signed type")
PYCO_SCRIPT_OPCODE(branch_less_equal_unsigned, branch_registers, primary, none, unsigned_integer, 0, less_equal, uint64, uint64, none, "jump when a <= b, of one unsigned type")
PYCO_SCRIPT_OPCODE(branch_equal_signed_short, branch_short, primary, none, signed_integer, 0, equal, int64, int64, none, "jump when a == the immediate")
PYCO_SCRIPT_OPCODE(branch_not_equal_signed_short, branch_short, primary, none, signed_integer, 0, not_equal, int64, int64, none, "jump when a != the immediate")
PYCO_SCRIPT_OPCODE(branch_equal_unsigned_short, branch_short, primary, none, unsigned_or_bool, 0, equal, uint64, uint64, none, "jump when a == the immediate")
PYCO_SCRIPT_OPCODE(branch_not_equal_unsigned_short, branch_short, primary, none, unsigned_or_bool, 0, not_equal, uint64, uint64, none, "jump when a != the immediate")
PYCO_SCRIPT_OPCODE(branch_less_signed_short, branch_short, primary, none, signed_integer, 0, less, int64, int64, none, "jump when a < the immediate")
PYCO_SCRIPT_OPCODE(branch_less_equal_signed_short, branch_short, primary, none, signed_integer, 0, less_equal, int64, int64, none, "jump when a <= the immediate")
PYCO_SCRIPT_OPCODE(branch_greater_signed_short, branch_short, primary, none, signed_integer, 0, greater, int64, int64, none, "jump when a > the immediate")
PYCO_SCRIPT_OPCODE(branch_greater_equal_signed_short, branch_short, primary, none, signed_integer, 0, greater_equal, int64, int64, none, "jump when a >= the immediate")
PYCO_SCRIPT_OPCODE(branch_less_unsigned_short, branch_short, primary, none, unsigned_integer, 0, less, uint64, uint64, none, "jump when a < the immediate")
PYCO_SCRIPT_OPCODE(branch_less_equal_unsigned_short, branch_short, primary, none, unsigned_integer, 0, less_equal, uint64, uint64, none, "jump when a <= the immediate")
PYCO_SCRIPT_OPCODE(branch_greater_unsigned_short, branch_short, primary, none, unsigned_integer, 0, greater, uint64, uint64, none, "jump when a > the immediate")
PYCO_SCRIPT_OPCODE(branch_greater_equal_unsigned_short, branch_short, primary, none, unsigned_integer, 0, greater_equal, uint64, uint64, none, "jump when a >= the immediate")
PYCO_SCRIPT_OPCODE(branch_equal_float32, branch_registers, primary, none, float32, 0, equal, float32, float32, none, "jump when a == b")
PYCO_SCRIPT_OPCODE(branch_not_equal_float32, branch_registers, primary, none, float32, 0, not_equal, float32, float32, none, "jump when a != b")
PYCO_SCRIPT_OPCODE(branch_less_float32, branch_registers, primary, none, float32, 0, less, float32, float32, none, "jump when a < b")
PYCO_SCRIPT_OPCODE(branch_less_equal_float32, branch_registers, primary, none, float32, 0, less_equal, float32, float32, none, "jump when a <= b")
PYCO_SCRIPT_OPCODE(branch_unless_less_float32, branch_registers_unless, primary, none, float32, 0, less, float32, float32, none, "jump unless a < b")
PYCO_SCRIPT_OPCODE(branch_unless_less_equal_float32, branch_registers_unless, primary, none, float32, 0, less_equal, float32, float32, none, "jump unless a <= b")
PYCO_SCRIPT_OPCODE(branch_equal_float64, branch_registers, primary, none, float64, 0, equal, float64, float64, none, "jump when a == b")
PYCO_SCRIPT_OPCODE(branch_not_equal_float64, branch_registers, primary, none, float64, 0, not_equal, float64, float64, none, "jump when a != b")
PYCO_SCRIPT_OPCODE(branch_less_float64, branch_registers, primary, none, float64, 0, less, float64, float64, none, "jump when a < b")
PYCO_SCRIPT_OPCODE(branch_less_equal_float64, branch_registers, primary, none, float64, 0, less_equal, float64, float64, none, "jump when a <= b")
PYCO_SCRIPT_OPCODE(branch_unless_less_float64, branch_registers_unless, primary, none, float64, 0, less, float64, float64, none, "jump unless a < b")
PYCO_SCRIPT_OPCODE(branch_unless_less_equal_float64, branch_registers_unless, primary, none, float64, 0, less_equal, float64, float64, none, "jump unless a <= b")
PYCO_SCRIPT_OPCODE(branch_true, branch_bool, primary, none, boolean, 0, none, none, none, none, "jump when a is true")
PYCO_SCRIPT_OPCODE(branch_false, branch_bool_unless, primary, none, boolean, 0, none, none, none, none, "jump when a is false")

// A loop's round (plans/008-speed 01 C1): a counted loop's last three rows, its counter one more, wrapped to `int`,
// the compare with its end, and, where another round begins, the `step` at the loop's header, which `the offset`
// names and the row goes past. A round refused by the budget or the interrupt traps at that `step`, as it did, so the
// row itself raises nothing.
PYCO_SCRIPT_OPCODE(round_less_int32, round_registers, primary, int32, int32, 0, none, none, none, none, "past the step at the offset, spending it, when a + 1 < b; a = a + 1 either way, wrapped to the type")
PYCO_SCRIPT_OPCODE(round_less_int32_short, round_short, primary, int32, int32, 0, none, none, none, none, "past the step at the offset, spending it, when a + 1 < the immediate; a = a + 1 either way, wrapped to the type")
PYCO_SCRIPT_OPCODE(round_less_int32_counted, round_registers, primary, int32, int32, 0, none, none, none, none, "as round_less_int32, and past the `call_inlined` after that step, spending what it counts too, since every way here has passed it")
PYCO_SCRIPT_OPCODE(round_array_load, round_array, primary, int32, address, 0, none, none, none, none, "as round_less_int32 with the length of b's array for its end, and past the `array_load` after that step, of b at a, having done it, where a + 1 is an element's index")
PYCO_SCRIPT_OPCODE(round_array_element, round_array, primary, int32, address, 0, none, none, none, none, "as round_array_load, past an `array_element`")
PYCO_SCRIPT_OPCODE(round_array_element_mutable, round_array, primary, int32, address, 0, none, none, none, none, "as round_array_load, past an `array_element_mutable` of an array that is its own already")

// Conversions (03 "Conversions"). A conversion whose canonical bits are the same for every value of its source type, a
// widening one, is no instruction (R1). The rest are typed by their target and by their source's class: a signed
// source's canonical bits read as an int64 and an unsigned one's as a uint64 give its value, so one opcode serves every
// source of the class. The plain conversions among `int`, `float`, `int64` and `float64` are primary, and the rest are
// on the extended page.
PYCO_SCRIPT_OPCODE(convert_signed_to_float32, ab, primary, float32, signed_integer, 0, convert, float32, int64, none, "a = b as the nearest float32")
PYCO_SCRIPT_OPCODE(convert_signed_to_float64, ab, primary, float64, signed_integer, 0, convert, float64, int64, none, "a = b as the nearest float64")
PYCO_SCRIPT_OPCODE(convert_unsigned_to_float32, ab, extended, float32, unsigned_integer, 0, convert, float32, uint64, none, "a = b as the nearest float32")
PYCO_SCRIPT_OPCODE(convert_unsigned_to_float64, ab, extended, float64, unsigned_integer, 0, convert, float64, uint64, none, "a = b as the nearest float64")
PYCO_SCRIPT_OPCODE(convert_bool_to_float32, ab, extended, float32, boolean, 0, convert, float32, boolean, none, "a = 1.0 for true, 0.0 for false")
PYCO_SCRIPT_OPCODE(convert_bool_to_float64, ab, extended, float64, boolean, 0, convert, float64, boolean, none, "a = 1.0 for true, 0.0 for false")
PYCO_SCRIPT_OPCODE(convert_float32_to_float64, ab, primary, float64, float32, 0, convert, float64, float32, none, "a = b exactly")
PYCO_SCRIPT_OPCODE(convert_float64_to_float32, ab, primary, float32, float64, 0, convert, float32, float64, none, "a = b rounded to the nearest float32")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_int8, ab, extended, int8, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int8, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_int16, ab, extended, int16, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int16, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_int32, ab, primary, int32, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int32, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_uint8, ab, extended, uint8, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint8, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_uint16, ab, extended, uint16, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint16, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_uint32, ab, primary, uint32, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint32, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_signed_to_uint64, ab, extended, uint64, signed_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint64, int64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_int8, ab, extended, int8, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int8, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_int16, ab, extended, int16, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int16, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_int32, ab, primary, int32, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int32, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_int64, ab, extended, int64, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, int64, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_uint8, ab, extended, uint8, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint8, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_uint16, ab, extended, uint16, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint16, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_unsigned_to_uint32, ab, extended, uint32, unsigned_integer, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint32, uint64, none, "a = b, trapping when the target can't hold it")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_int8, ab, extended, int8, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, int8, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_int16, ab, extended, int16, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, int16, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_int32, ab, primary, int32, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, int32, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_int64, ab, primary, int64, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, int64, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_uint8, ab, extended, uint8, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint8, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_uint16, ab, extended, uint16, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint16, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_uint32, ab, extended, uint32, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint32, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float32_to_uint64, ab, extended, uint64, float32, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint64, float32, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_int8, ab, extended, int8, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, int8, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_int16, ab, extended, int16, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, int16, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_int32, ab, primary, int32, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, int32, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_int64, ab, primary, int64, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, int64, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_uint8, ab, extended, uint8, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint8, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_uint16, ab, extended, uint16, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint16, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_uint32, ab, extended, uint32, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint32, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(convert_checked_float64_to_uint64, ab, extended, uint64, float64, TRAP_CONVERSION_OUT_OF_RANGE, convert, uint64, float64, none, "a = b truncated, trapping on NaN, an infinity or a value the target can't hold")
PYCO_SCRIPT_OPCODE(saturating_signed_to_int8, ab, extended, int8, signed_integer, 0, saturating_convert, int8, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_int16, ab, extended, int16, signed_integer, 0, saturating_convert, int16, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_int32, ab, extended, int32, signed_integer, 0, saturating_convert, int32, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_uint8, ab, extended, uint8, signed_integer, 0, saturating_convert, uint8, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_uint16, ab, extended, uint16, signed_integer, 0, saturating_convert, uint16, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_uint32, ab, extended, uint32, signed_integer, 0, saturating_convert, uint32, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_signed_to_uint64, ab, extended, uint64, signed_integer, 0, saturating_convert, uint64, int64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_int8, ab, extended, int8, unsigned_integer, 0, saturating_convert, int8, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_int16, ab, extended, int16, unsigned_integer, 0, saturating_convert, int16, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_int32, ab, extended, int32, unsigned_integer, 0, saturating_convert, int32, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_int64, ab, extended, int64, unsigned_integer, 0, saturating_convert, int64, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_uint8, ab, extended, uint8, unsigned_integer, 0, saturating_convert, uint8, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_uint16, ab, extended, uint16, unsigned_integer, 0, saturating_convert, uint16, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_unsigned_to_uint32, ab, extended, uint32, unsigned_integer, 0, saturating_convert, uint32, uint64, none, "a = b clamped to the target")
PYCO_SCRIPT_OPCODE(saturating_float32_to_int8, ab, extended, int8, float32, 0, saturating_convert, int8, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_int16, ab, extended, int16, float32, 0, saturating_convert, int16, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_int32, ab, extended, int32, float32, 0, saturating_convert, int32, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_int64, ab, extended, int64, float32, 0, saturating_convert, int64, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_uint8, ab, extended, uint8, float32, 0, saturating_convert, uint8, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_uint16, ab, extended, uint16, float32, 0, saturating_convert, uint16, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_uint32, ab, extended, uint32, float32, 0, saturating_convert, uint32, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float32_to_uint64, ab, extended, uint64, float32, 0, saturating_convert, uint64, float32, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_int8, ab, extended, int8, float64, 0, saturating_convert, int8, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_int16, ab, extended, int16, float64, 0, saturating_convert, int16, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_int32, ab, extended, int32, float64, 0, saturating_convert, int32, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_int64, ab, extended, int64, float64, 0, saturating_convert, int64, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_uint8, ab, extended, uint8, float64, 0, saturating_convert, uint8, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_uint16, ab, extended, uint16, float64, 0, saturating_convert, uint16, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_uint32, ab, extended, uint32, float64, 0, saturating_convert, uint32, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_uint64, ab, extended, uint64, float64, 0, saturating_convert, uint64, float64, none, "a = b truncated and clamped to the target, NaN to 0")
PYCO_SCRIPT_OPCODE(saturating_float64_to_float32, ab, extended, float32, float64, 0, saturating_convert, float32, float64, none, "a = b rounded, clamped to the finite float32s")
PYCO_SCRIPT_OPCODE(wrap_to_int8, ab, extended, int8, integer, 0, wrapping_convert, int8, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(wrap_to_int16, ab, extended, int16, integer, 0, wrapping_convert, int16, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(wrap_to_int32, ab, extended, int32, integer, 0, wrapping_convert, int32, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(wrap_to_uint8, ab, extended, uint8, integer, 0, wrapping_convert, uint8, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(wrap_to_uint16, ab, extended, uint16, integer, 0, wrapping_convert, uint16, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(wrap_to_uint32, ab, extended, uint32, integer, 0, wrapping_convert, uint32, int64, none, "a = b's low bits as the target, from any integer type")
PYCO_SCRIPT_OPCODE(bit_cast_float32_to_int32, ab, extended, int32, float32, 0, bit_cast, int32, float32, none, "a = b's bits as an int32, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float32_to_uint32, ab, primary, uint32, float32, 0, bit_cast, uint32, float32, none, "a = b's bits as a uint32, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_int64, ab, extended, int64, float64, 0, bit_cast, int64, float64, none, "a = b's bits as an int64, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_float64_to_uint64, ab, extended, uint64, float64, 0, bit_cast, uint64, float64, none, "a = b's bits as a uint64, a NaN the canonical quiet NaN's")
PYCO_SCRIPT_OPCODE(bit_cast_int32_to_float32, ab, extended, float32, int32, 0, bit_cast, float32, int32, none, "a = b's bits as a float32")

// Moves and loads (R2). A register's type follows what was written to it: a move carries its source's, and a load names
// its type in `b`. An immediate is the second word extended by that type, sign extension for a signed type and zero
// extension for the rest; a constant is the function's pool slot the second word names.
PYCO_SCRIPT_OPCODE(move, ab, primary, scalar, scalar, 0, none, none, none, none, "a = b")
PYCO_SCRIPT_OPCODE(load_immediate, a_type_immediate, primary, scalar, none, 0, none, none, none, none, "a = the immediate, extended as the type in b, canonical for it")
PYCO_SCRIPT_OPCODE(load_constant, a_type_constant, primary, scalar, none, 0, none, none, none, none, "a = the pool constant the second word names, canonical for the type in b")

// Memory (plans/005-data 01 R4, R7, R8, R17). A frame's memory holds its struct slots at the offsets its slots
// declare; a reference is a slot's address, which `address_of` and an address parameter alone make, and nothing stores,
// returns or computes. A load's or a store's type is an operand, as a pool load's is (R4, the type an operand); a copy,
// a zeroing and the comparisons walk the record the second word names, a comparison field by field (R8).
PYCO_SCRIPT_OPCODE(load_frame, frame_load, primary, scalar, none, 0, none, none, none, none, "a = the field of the type in b at the frame's memory plus the offset")
PYCO_SCRIPT_OPCODE(store_frame, frame_store, primary, none, scalar, 0, none, none, none, none, "the field of the type in b at the frame's memory plus the offset = a")
PYCO_SCRIPT_OPCODE(load_through, through_load, primary, scalar, address, 0, none, none, none, none, "a = the field of the type in c at b's slot plus the offset")
PYCO_SCRIPT_OPCODE(store_through, through_store, primary, none, scalar, 0, none, none, none, b, "the field of the type in c at b's slot plus the offset = a")
PYCO_SCRIPT_OPCODE(address_of, address_of, primary, address, none, 0, none, none, none, none, "a = the address of the frame's slot at the offset")
// A counted slot let go of where its value ends (plans/007-boundary 07-8): what its record counts released, and the
// slot zero, as `zero` leaves it, with no reference taken.
PYCO_SCRIPT_OPCODE(release, frame_release, primary, none, none, 0, none, none, none, none, "the frame's counted slot at the offset, of the record in the first word = zeros, what it counts let go of")
PYCO_SCRIPT_OPCODE(copy, memory_copy, primary, none, address, 0, none, none, none, a, "a's slot = b's slot, the record's bytes")
PYCO_SCRIPT_OPCODE(copy_constant, memory_constant, primary, none, address, 0, none, none, none, a, "a's slot = the struct constant the second word names")
PYCO_SCRIPT_OPCODE(zero, memory_zero, primary, none, address, 0, none, none, none, a, "a's slot = zeros, the record's bytes")
PYCO_SCRIPT_OPCODE(equal_records, memory_compare, primary, boolean, address, TRAP_BUDGET_EXHAUSTED, none, none, none, none, "a = b's slot == c's slot, field by field, a step a pair of array elements")
PYCO_SCRIPT_OPCODE(not_equal_records, memory_compare, extended, boolean, address, TRAP_BUDGET_EXHAUSTED, none, none, none, none, "a = b's slot != c's slot, field by field, a step a pair of array elements")
// An enum with payloads (plans/005-data 03 R9, C6), each row naming a case by its payload's record: one slot is the
// enum's, the other the payload's, and each writes its `a` whole.
PYCO_SCRIPT_OPCODE(make_case, memory_case, primary, none, address, 0, none, none, none, a, "a's enum = the payload's case, its tag that case, its payload b's slot, the rest of its union zero")
PYCO_SCRIPT_OPCODE(unpack_case, memory_case, primary, none, address, 0, none, none, none, a, "a's payload = b's enum's payload when its tag is the payload's case, else zeros")
// A case's payload read where it stands, and a case made with no slot of its payload's (plans/008-speed 02 S15). What
// asks the tag gives what `unpack_case` gives where it is another case's, zeros, so each may stand anywhere:
// `load_case` a scalar of the payload; `case_address` a reference to it, for reading alone, which stands in the enum's
// place until its last use, so nothing writes, moves or lets go of the enum meanwhile, as an element's stands in its
// array's. A payload past NOTHING_BYTES has no zeros to refer to and is unpacked. `make_case_of` makes the case whose
// payload is one scalar.
PYCO_SCRIPT_OPCODE(load_case, case_load, primary, scalar, address, 0, none, none, none, none, "a = the field of the type in c of a case's payload in b's record, when its enum's tag is the case, else zero")
PYCO_SCRIPT_OPCODE(case_address, case_at, primary, address, address, 0, none, none, none, none, "a = the address of a case's payload in b's enum, when its tag is the case, else of zeros")
PYCO_SCRIPT_OPCODE(make_case_of, case_make, primary, none, scalar, 0, none, none, none, a, "a's enum = the case, its tag that case, its payload b, the rest of its union zero; or a's optional = some of b")
// Strings (plans/005-data 05 R1 to R6, R20, R21). Each reference is a string's, a record of kind `string`: a word that
// points at a counted header and its bytes, or 0 for "". A write retains what it writes before it releases what it
// overwrites, so `a = a` keeps its string; an append grows `a`'s own bytes in place when it holds the only count,
// doubling, and anything else makes a new string; every string made is valid UTF-8 below 2^31 bytes, and reaching that
// bound, or the allocator's refusal, traps with `out_of_memory`. A slice's offsets are in range when 0 <= first <=
// end <= length, its end one past `last` for `..=`, and each falls at a character's boundary. `move` takes any record,
// counted or not: its counts move with its bytes, and its source is left zero.
PYCO_SCRIPT_OPCODE(string_append, string_pair, primary, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's string = a's string then b's")
PYCO_SCRIPT_OPCODE(string_join, string_join, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's string = b's string then c's")
PYCO_SCRIPT_OPCODE(string_compare, string_compare, extended, boolean, address, 0, none, none, none, none, "a = b's string against c's in byte order, by the condition")
PYCO_SCRIPT_OPCODE(string_length, string_measure, primary, int32, address, 0, none, none, none, none, "a = b's string's length in bytes")
PYCO_SCRIPT_OPCODE(string_byte, string_at, primary, uint8, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = the byte at offset c of b's string, trapping outside it")
PYCO_SCRIPT_OPCODE(string_slice, string_slice, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's string = b's bytes between the offsets, trapping outside it or inside a character")
PYCO_SCRIPT_OPCODE(string_decode, string_at, extended, int32, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY, none, none, none, none, "a = the code point at offset c of b's string, trapping outside it or inside a character")
PYCO_SCRIPT_OPCODE(string_next, string_at, extended, int32, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY, none, none, none, none, "a = the offset after the character at offset c of b's string, trapping as string_decode does")
PYCO_SCRIPT_OPCODE(move_record, memory_copy, primary, none, address, 0, none, none, none, a_moving_b, "a's slot = b's slot, the record's bytes, and b's slot zeros, its counts moved")
// A reference to a field of a reference's record (plans/005-data 01 R22, R22a): the field the offset begins, the
// shallowest record there, its reference mutable only when b's is. It keeps b's slot, so the slot's written bit and its
// dominance are as they were, and writing the field needs the slot written.
PYCO_SCRIPT_OPCODE(address_field, memory_field, primary, address, address, 0, none, none, none, none, "a = the address of the field of b's record that the offset begins")
// The built-in call (plans/005-data 05 R6, R27): the second word's low byte the built-in (bytecode.h's table), `text`
// appending the text form of b to a's string by the format its upper 24 bits name, b a reference to its form's record
// or a register of its scalar type, and 10's methods on two strings' references, c the second word's second byte; and
// 22's `strings` functions (005-data 10 R5), each writing a whole, `repeat`'s count trapping `negative_count` and a
// padding's fill `conversion_out_of_range`.
PYCO_SCRIPT_OPCODE(string_call, string_call, primary, none, address, TRAP_NEGATIVE_COUNT | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_OUT_OF_MEMORY, none, none, none, built_in, "the built-in in the second word: `text` appends b's text form to a's string by a format; `contains`, `starts_with` and `ends_with` make a = whether b's string holds c's so; `find` makes a's ?int32 c's offset in b's; `trim` makes a's string b's without its blanks; 22's functions make a's string, ?string or []uint8 from b's and c's, c's count, or c's width and d's fill")
// Dynamic arrays (plans/005-data 06 R1, R4, R5, R7, R16). Each array reference is an array slot's, a record of kind
// `array`: a word that points at a header (count, length, capacity, its elements, its owner) or is 0 for the empty
// array. An index is a register of any integer type, its canonical bits read as a uint64 against the length, so every
// integer type is compared in full and a negative one is outside. A row that writes an array first decides its own
// traps (an index's bounds, an empty pop), then makes the array its own: written in place only when its count is 1 and
// it has no owner, else its elements copied into a block of its own (a counted element retained), the old released;
// growth doubles, from 4, its length within 2^31 - 1 and its bytes within 32 bits, else `out_of_memory`, as is the
// allocator's refusal. A scalar row names its element's type, a record row its element's record; no row puts an
// element's address in a register (R4). A slice shares its source's elements and retains the block that holds them,
// never another slice (owners never chain); an empty one is the zero word. `==` is `equal_records`', which walks an
// array's elements.
PYCO_SCRIPT_OPCODE(array_length, array_measure, primary, int32, address, 0, none, none, none, none, "a = b's array's length")
PYCO_SCRIPT_OPCODE(array_load, array_at, primary, scalar, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = the element at index c of b's array, of the type in the second word, trapping outside it")
PYCO_SCRIPT_OPCODE(array_store, array_put, primary, none, scalar, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, b, "the element at index c of b's array, of the type in the second word, = a, trapping outside it")
PYCO_SCRIPT_OPCODE(array_push, array_push, primary, none, scalar, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array gains b, of the type in c, as its last element")
PYCO_SCRIPT_OPCODE(array_pop, array_pop, primary, scalar, address, TRAP_ARRAY_EMPTY | TRAP_OUT_OF_MEMORY, none, none, none, b, "a = b's array's last element, of the type in c, removed, trapping when it is empty")
PYCO_SCRIPT_OPCODE(array_slice, array_slice, primary, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array = b's elements between the indexes, sharing them, trapping outside it")
PYCO_SCRIPT_OPCODE(array_load_record, array_record_at, primary, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "a's slot = a copy of the element at index c of b's array, trapping outside it")
PYCO_SCRIPT_OPCODE(array_store_record, array_record_put, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, b, "the element at index c of b's array = a copy of a's slot, trapping outside it")
PYCO_SCRIPT_OPCODE(array_push_record, array_record_push, primary, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array gains a copy of b's slot as its last element")
PYCO_SCRIPT_OPCODE(array_pop_record, array_record_pop, extended, none, address, TRAP_ARRAY_EMPTY | TRAP_OUT_OF_MEMORY, none, none, none, a_and_b, "a's slot = b's array's last element, removed, trapping when it is empty")
PYCO_SCRIPT_OPCODE(array_split, array_split, primary, none, address, TRAP_EMPTY_SEPARATOR | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's []string = b's string's pieces between the occurrences of c's, trapping when c's is empty")
// Fixed arrays (005/06 R2, R35). Each fixed reference is a reference to a fixed array's record, a slot's or a field's
// (`address_of`, `address_field`), its elements in place, no header and no count. An index is a register of any
// integer type, its canonical bits read as a uint64 against the record's length, so every integer type is compared in
// full and a negative one is outside. A scalar row names its element's type, a record row its element's record; no row
// puts an element's address in a register. A constant index is codegen's offset into the array's place instead, a
// field load, store or reference, which the verifier holds inside it. `fixed_fill` and `fixed_fill_record` write every
// element whole, as R35's repeated value is built: a record's old counts released, the element's retained once a place.
PYCO_SCRIPT_OPCODE(fixed_load, fixed_at, primary, scalar, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = the element at index c of b's fixed array, of the type in the second word, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_store, fixed_put, primary, none, scalar, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, b, "the element at index c of b's fixed array, of the type in the second word, = a, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_load_record, fixed_record_at, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "a's slot = a copy of the element at index c of b's fixed array, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_store_record, fixed_record_put, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, b, "the element at index c of b's fixed array = a copy of a's slot, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_fill, fixed_fill, extended, none, scalar, 0, none, none, none, a, "every element of a's fixed array = b, of the type in the second word")
PYCO_SCRIPT_OPCODE(fixed_fill_record, fixed_record_fill, extended, none, address, 0, none, none, none, a, "every element of a's fixed array = a copy of b's slot")
// 09's other methods (005/06-2c): a dynamic array's ten in one row, its method in the second word (array_method_t); a
// fixed array's five a row each, in fixed_record_at's form, its record above `c` (R7 ruled). A writing method makes its
// array its own first; `contains` and `index_of` spend a step a pair they compare, `sort` its count before it starts
// (R33); an index is compared in full, `insert`'s may equal the length.
PYCO_SCRIPT_OPCODE(array_call, array_call, primary, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY | TRAP_BUDGET_EXHAUSTED, none, none, none, method, "the array method in the second word, its registers by the method")
PYCO_SCRIPT_OPCODE(array_insert, array_insert, extended, none, scalar, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array gains b, of the second word's type, before index c, trapping past its length")
PYCO_SCRIPT_OPCODE(array_insert_record, array_insert, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array gains a copy of b's slot before index c, trapping past its length")
PYCO_SCRIPT_OPCODE(array_reserve, array_reserve, primary, none, scalar, TRAP_NEGATIVE_COUNT | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array of the second word's type made room for b elements in all")
PYCO_SCRIPT_OPCODE(array_reserve_record, array_reserve, extended, none, address, TRAP_NEGATIVE_COUNT | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array of the second word's record made room for b elements in all")
PYCO_SCRIPT_OPCODE(fixed_contains, fixed_method, extended, none, address, TRAP_BUDGET_EXHAUSTED, none, none, none, none, "a = whether b's fixed array holds c, a register or a record's slot")
PYCO_SCRIPT_OPCODE(fixed_index_of, fixed_method, extended, none, address, TRAP_BUDGET_EXHAUSTED, none, none, none, a, "a's ?int32 = the first index of c in b's fixed array, or none")
PYCO_SCRIPT_OPCODE(fixed_sort, fixed_method, extended, none, address, TRAP_BUDGET_EXHAUSTED | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's fixed array sorted, stably")
PYCO_SCRIPT_OPCODE(fixed_reversed, fixed_method, extended, none, address, 0, none, none, none, a, "a's fixed array = b's elements in reverse order")
PYCO_SCRIPT_OPCODE(fixed_swap, fixed_method, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "the elements at indexes b and c of a's fixed array exchanged")
// A fixed array's slice (09: a new `[]T` of the elements kept, copied, since it can't share a frame's memory; AQ184):
// its bounds' bits read as uint64s, the first c's and the end the second word's low byte's register, `..=`'s end and a
// negative index made so by codegen, so `first <= end <= length` is the whole test, outside it `index_out_of_bounds`.
PYCO_SCRIPT_OPCODE(fixed_slice, fixed_slice, primary, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's array = a copy of b's fixed array's elements from index c to the second word's end, trapping outside it")
// Maps (plans/005-data 07 R1, R2, R4, R8, R14). Each map reference is a map slot's, a record of kind `map`: a word that
// points at a block (its header, its entries in insertion order, each its stored hash, key and value, then its tagged
// index) or is 0 for the empty map. A key or a value is a register of its scalar type, or a reference read to a slot of
// its record. A row that writes a map first decides its own traps, then makes the map its own (R8: written in place
// only when its count is 1, else a copy of its live entries, compacted as it copies); a length past 2^31 - 1, bytes
// past 2^32 - 1, or the allocator's refusal is `out_of_memory`, the map as it was. A removal on a map of its own
// compacts in place, past R2's bound, and allocates nothing. The rows a loop runs each step are primary (R14): a
// lookup, an insert or replace, the next live entry, and a scalar key or value at a position, its type in the second
// word's low byte; the rest extended. An entry's key or value at a position
// that names no live entry, which `map_next` never gives but no rule can hold, is `index_out_of_bounds`.
PYCO_SCRIPT_OPCODE(map_lookup, map_at, primary, none, address, 0, none, none, none, a, "a's ?V = b's map's value at key c, or none")
PYCO_SCRIPT_OPCODE(map_insert, map_at, primary, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's map's value at key b = c, a new key appended, a present one's value replaced in its place")
PYCO_SCRIPT_OPCODE(map_next, map_at, primary, int32, address, 0, none, none, none, none, "a = the position of b's map's first live entry at or after position c, or -1")
PYCO_SCRIPT_OPCODE(map_key_at, map_at, primary, scalar, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = the key of b's map's live entry at position c, of the scalar type in the second word's low byte")
PYCO_SCRIPT_OPCODE(map_value_at, map_at, primary, scalar, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = the value of b's map's live entry at position c, of the scalar type in the second word's low byte")
PYCO_SCRIPT_OPCODE(map_length, map_method, extended, int32, address, 0, none, none, none, none, "a = b's map's length")
PYCO_SCRIPT_OPCODE(map_contains, map_method, extended, boolean, address, 0, none, none, none, none, "a = whether b's map holds key c")
PYCO_SCRIPT_OPCODE(map_remove, map_method, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a_and_b, "a's ?V = b's map's value at key c, removed, or none")
PYCO_SCRIPT_OPCODE(map_clear, map_method, extended, none, address, 0, none, none, none, a, "a's map emptied: let go of when shared, its entries released in place when its own")
PYCO_SCRIPT_OPCODE(map_keys, map_method, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's []K = b's map's keys in order")
PYCO_SCRIPT_OPCODE(map_values, map_method, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's []V = b's map's values in order")
PYCO_SCRIPT_OPCODE(map_key_at_record, map_method, primary, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "a's slot = a copy of the key of b's map's live entry at position c")
PYCO_SCRIPT_OPCODE(map_value_at_record, map_method, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "a's slot = a copy of the value of b's map's live entry at position c")
// A reference loop over a map (005/07 R7): its map made its own before its first position (a copy compacts, so a
// position taken on a shared block would name another entry), and a scalar value written back at a live position,
// the map made its own first, a position that names no live entry `index_out_of_bounds`. Extended, as 06's element
// rows are (the auditor's ruling of 2026-11-18).
PYCO_SCRIPT_OPCODE(map_own, map_method, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's map made its own: a shared one copied, its live entries compacted")
PYCO_SCRIPT_OPCODE(map_value_store, map_method, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's map made its own, then the value of its live entry at position b = c, a scalar of the map record's value type")
// One key's value bound in place (005/07 R20): the key's live entry's position, or -1 when it is absent, which the
// binding's branch tests before it binds the value there; a `&mutable` binding's map is made its own first.
PYCO_SCRIPT_OPCODE(map_find, map_method, extended, int32, address, 0, none, none, none, none, "a = the position of b's map's live entry for key c, or -1")
// A trap carrying a message (R28): `assert`'s and `must`'s, `a` the trap and `b` the string its failing path made.
PYCO_SCRIPT_OPCODE(trap_message, trap_message, extended, none, address, TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none, none, none, none, "raise the trap in a, b's string its message")
// An element by reference (plans/005-data 06 R4, R43), a record element's: its index compared in full against the
// length, outside it `index_out_of_bounds`; a `_mutable` row's dynamic array made its own after the bounds (R5), which
// may run out of memory. A register of its element's address, where it stands, a reference of the element's record.
PYCO_SCRIPT_OPCODE(array_element, element_at, primary, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = a reference to the element at index c of b's array, trapping outside it")
PYCO_SCRIPT_OPCODE(array_element_mutable, element_at, primary, address, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, b, "a = a mutable reference to the element at index c of b's array, made its own, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_element, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = a reference to the element at index c of b's fixed array, trapping outside it")
PYCO_SCRIPT_OPCODE(fixed_element_mutable, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, b, "a = a mutable reference to the element at index c of b's fixed array, trapping outside it")
// A map's record value by reference (005/07 R7): the value of the live entry at a position, a position that names no
// live entry `index_out_of_bounds`; the `_mutable` row's map made its own first (R8), which may run out of memory, and
// the position checked after, in the block it owns.
PYCO_SCRIPT_OPCODE(map_value_element, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = a reference to the value of b's map's live entry at position c, trapping when none")
PYCO_SCRIPT_OPCODE(map_value_element_mutable, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_OUT_OF_MEMORY, none, none, none, b, "a = a mutable reference to the value of b's map's live entry at position c, the map made its own first, trapping when none")
// A span (plans/005-data 07 R11, R23, R28): a view of contiguous elements another owns, a slot of a span record, its
// first element's address, its length and its element's size. Made only by these rows into a frame's slot of its own
// (`a`, written whole): `span_make` from an array's, a fixed array's or a span's slot (`b`), the source's record above
// the low byte, which gives its kind, a fixed array's length and the element's size; `span_slice` from a span alone,
// its bounds the second word's registers as `string_slice`'s, of one 64-bit integer type, `..=`'s end given by
// codegen, compared in full, a part outside the span `index_out_of_bounds`. A `_mutable` row makes a writable span, a
// dynamic array made its own first (which may run out of memory), from a writable span or any array or fixed array.
// Its elements by reference (`element_at`, the span's record above the low byte), the `_mutable` row through a
// writable span alone, each index compared in full against the length; its length an int32.
PYCO_SCRIPT_OPCODE(span_make, memory_copy, extended, none, address, 0, none, none, none, a, "a's span = a view of b's array, fixed array or span")
PYCO_SCRIPT_OPCODE(span_make_mutable, memory_copy, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a_and_b, "a's span = a writable view of b's array, made its own, fixed array or writable span")
PYCO_SCRIPT_OPCODE(span_slice, string_slice, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a, "a's span = a view of b's span's elements from the first index to the end, trapping outside them")
PYCO_SCRIPT_OPCODE(span_slice_mutable, string_slice, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, a_and_b, "a's span = a writable view of b's writable span's elements from the first index to the end, trapping outside them")
PYCO_SCRIPT_OPCODE(span_element, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, none, "a = a reference to the element at index c of b's span, trapping outside it")
PYCO_SCRIPT_OPCODE(span_element_mutable, element_at, extended, address, none, TRAP_INDEX_OUT_OF_BOUNDS, none, none, none, b, "a = a mutable reference to the element at index c of b's writable span, trapping outside it")
PYCO_SCRIPT_OPCODE(span_length, string_measure, extended, int32, address, 0, none, none, none, none, "a = b's span's length")
// A program constant read where the program holds it (005/06 R41, 006/05 R16): a's register the address of the place of
// the constant the second word names, which holds it as a slot of its record would. A read-only reference: every row
// reads it as it reads a slot, a call takes it for a `&` parameter, and none writes it or moves from it (the verifier).
PYCO_SCRIPT_OPCODE(constant_address, constant_address, primary, address, none, 0, none, none, none, none, "a = the address of the program constant the second word names, read-only")

// Vectors (plans/005-data 08 R19, R23): one row a vector operation, each of the `vector` format, every vector an
// address in a register, n the second word's, the routine core/vectors.h's fixed form for it. A float vector's rows
// never trap; an int vector's trap per component in order, nothing written then (Q4). Its equality is
// `equal_records`, its bytes (R1). All extended (R19).
PYCO_SCRIPT_OPCODE(vector_add, vector, primary, none, address, 0, none, none, none, a, "a's vector = b's + c's, component by component")
PYCO_SCRIPT_OPCODE(vector_subtract, vector, primary, none, address, 0, none, none, none, a, "a's vector = b's - c's")
PYCO_SCRIPT_OPCODE(vector_multiply, vector, extended, none, address, 0, none, none, none, a, "a's vector = b's * c's")
PYCO_SCRIPT_OPCODE(vector_divide, vector, extended, none, address, 0, none, none, none, a, "a's vector = b's / c's")
PYCO_SCRIPT_OPCODE(vector_scale, vector, primary, none, address, 0, none, none, none, a, "a's vector = b's * the scalar c")
PYCO_SCRIPT_OPCODE(vector_divide_scalar, vector, extended, none, address, 0, none, none, none, a, "a's vector = b's / the scalar c")
PYCO_SCRIPT_OPCODE(vector_scalar_divide, vector, extended, none, address, 0, none, none, none, a, "a's vector = the scalar c / each of b's")
PYCO_SCRIPT_OPCODE(vector_negate, vector, extended, none, address, 0, none, none, none, a, "a's vector = -b's")
PYCO_SCRIPT_OPCODE(vector_absolute, vector, extended, none, address, 0, none, none, none, a, "a's vector = abs(b's)")
PYCO_SCRIPT_OPCODE(vector_minimum, vector, extended, none, address, 0, none, none, none, a, "a's vector = min(b's, c's)")
PYCO_SCRIPT_OPCODE(vector_maximum, vector, extended, none, address, 0, none, none, none, a, "a's vector = max(b's, c's)")
PYCO_SCRIPT_OPCODE(vector_clamp, vector, extended, none, address, 0, none, none, none, a, "a's vector = clamp(b's, c's, d's)")
PYCO_SCRIPT_OPCODE(vector_equal, vector, extended, boolean, address, 0, none, none, none, none, "a = b's vector == c's, by IEEE per component")
PYCO_SCRIPT_OPCODE(ivector_add, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = b's + c's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_subtract, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = b's - c's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_multiply, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = b's * c's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_divide, vector, extended, none, address, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = b's / c's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_remainder, vector, extended, none, address, TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = b's % c's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_scale, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = b's * the scalar c, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_divide_scalar, vector, extended, none, address, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = b's / the scalar c, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_scalar_divide, vector, extended, none, address, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = the scalar c / each of b's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_remainder_scalar, vector, extended, none, address, TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = b's % the scalar c, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_scalar_remainder, vector, extended, none, address, TRAP_DIVISION_BY_ZERO, none, none, none, a, "a's vector = the scalar c % each of b's, trapping per component in order")
PYCO_SCRIPT_OPCODE(ivector_negate, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = -b's, trapping on a component's minimum")
PYCO_SCRIPT_OPCODE(ivector_absolute, vector, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's vector = abs(b's), trapping on a component's minimum")
PYCO_SCRIPT_OPCODE(ivector_minimum, vector, extended, none, address, 0, none, none, none, a, "a's vector = min(b's, c's)")
PYCO_SCRIPT_OPCODE(ivector_maximum, vector, extended, none, address, 0, none, none, none, a, "a's vector = max(b's, c's)")
PYCO_SCRIPT_OPCODE(ivector_clamp, vector, extended, none, address, 0, none, none, none, a, "a's vector = clamp(b's, c's, d's)")
PYCO_SCRIPT_OPCODE(vector_to_ivector, vector, extended, none, address, TRAP_CONVERSION_OUT_OF_RANGE, none, none, none, a, "a's ivec = b's vec, each component truncated, trapping in order")
PYCO_SCRIPT_OPCODE(ivector_to_vector, vector, extended, none, address, 0, none, none, none, a, "a's vec = b's ivec, each component rounded to nearest")
PYCO_SCRIPT_OPCODE(swizzle_read, vector, extended, none, address, 0, none, none, none, a, "a's vector = b's at the lanes")
PYCO_SCRIPT_OPCODE(swizzle_write, vector, extended, none, address, 0, none, none, none, a, "a's vector at the lanes = b's")
// 15's products and the resize (plans/005-data 08-2, R23), each by core/vectors.h's one formula, never trapping: n
// the second word's, 4 for a `quat`'s, a matrix's columns for its products, a resize's its destination's. A `quat`'s
// and a matrix's other operations are the rows above over their 4, 9 or 16 components.
PYCO_SCRIPT_OPCODE(quaternion_multiply, vector, extended, none, address, 0, none, none, none, a, "a's quat = b's * c's, the Hamilton product")
PYCO_SCRIPT_OPCODE(quaternion_rotate, vector, extended, none, address, 0, none, none, none, a, "a's vec3 = b's quat * c's vec3, its rotation")
PYCO_SCRIPT_OPCODE(matrix_vector, vector, primary, none, address, 0, none, none, none, a, "a's vector = b's matrix * c's vector")
PYCO_SCRIPT_OPCODE(matrix_multiply, vector, primary, none, address, 0, none, none, none, a, "a's matrix = b's * c's")
PYCO_SCRIPT_OPCODE(matrix_resize, vector, extended, none, address, 0, none, none, none, a, "a's matrix = b's of the other size, mat3(m4) or mat4(m3)")
// 21's `math` (plans/005-data 09 R6, R15): the five functions that are one instruction where the target has it, each in
// each float type, a row of its own (a call through a function code cost `sqrt` 6.8 times and `floor` 2.8 times its
// inline form, Q11), each computed by core/math.h; then a vector's: `vector_math` each component-wise function of a
// float vector, or a `quat`'s `mix`, the function (core::math_function_t) the second word's top byte, its sources b,
// then c and the third byte's d as the function takes them; `vector_normalize` and `vector_cross` by their formulas;
// `math_float32` and `math_float64` a scalar's formula functions by their code (R17), and at 09-2 its transcendentals;
// `integer_division` the four integer functions by their code and kind, its traps by its code (R5);
// `vector_dot`, `vector_length` and `vector_distance` a float32 written to a, of b's (and c's) vector. All extended
// (R6, R17).
PYCO_SCRIPT_OPCODE(sqrt_float32, ab, primary, float32, float32, 0, math_sqrt, float32, float32, none, "a = IEEE's square root of b, correctly rounded")
PYCO_SCRIPT_OPCODE(sqrt_float64, ab, extended, float64, float64, 0, math_sqrt, float64, float64, none, "a = IEEE's square root of b, correctly rounded")
PYCO_SCRIPT_OPCODE(floor_float32, ab, extended, float32, float32, 0, math_floor, float32, float32, none, "a = b rounded down, exactly")
PYCO_SCRIPT_OPCODE(floor_float64, ab, extended, float64, float64, 0, math_floor, float64, float64, none, "a = b rounded down, exactly")
PYCO_SCRIPT_OPCODE(ceil_float32, ab, extended, float32, float32, 0, math_ceil, float32, float32, none, "a = b rounded up, exactly")
PYCO_SCRIPT_OPCODE(ceil_float64, ab, extended, float64, float64, 0, math_ceil, float64, float64, none, "a = b rounded up, exactly")
PYCO_SCRIPT_OPCODE(trunc_float32, ab, extended, float32, float32, 0, math_trunc, float32, float32, none, "a = b rounded toward zero, exactly")
PYCO_SCRIPT_OPCODE(trunc_float64, ab, extended, float64, float64, 0, math_trunc, float64, float64, none, "a = b rounded toward zero, exactly")
PYCO_SCRIPT_OPCODE(round_float32, ab, extended, float32, float32, 0, math_round, float32, float32, none, "a = b rounded to the nearest, halves away from zero, exactly")
PYCO_SCRIPT_OPCODE(round_float64, ab, extended, float64, float64, 0, math_round, float64, float64, none, "a = b rounded to the nearest, halves away from zero, exactly")
PYCO_SCRIPT_OPCODE(math_float32, math_call, extended, float32, float32, 0, none, float32, float32, none, "a = the function in the second word's third byte of b, c and d, as it takes them")
PYCO_SCRIPT_OPCODE(math_float64, math_call, extended, float64, float64, 0, none, float64, float64, none, "a = the function in the second word's third byte of b, c and d, as it takes them")
PYCO_SCRIPT_OPCODE(integer_division, integer_division, extended, integer, integer, TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO, none, none, none, none, "a = the division in the second word's second byte of b by c, of its third byte's kind")
PYCO_SCRIPT_OPCODE(vector_math, vector, extended, none, address, 0, none, none, none, a, "a's vector = the function in the second word's top byte of b's, c's and d's, per component")
PYCO_SCRIPT_OPCODE(vector_normalize, vector, primary, none, address, 0, none, none, none, a, "a's vector = normalize(b's), b's itself where its length is zero")
PYCO_SCRIPT_OPCODE(vector_cross, vector, extended, none, address, 0, none, none, none, a, "a's vec3 = cross(b's, c's)")
PYCO_SCRIPT_OPCODE(vector_dot, vector, primary, float32, address, 0, none, none, none, none, "a = dot(b's vector, c's)")
PYCO_SCRIPT_OPCODE(vector_length, vector, primary, float32, address, 0, none, none, none, none, "a = length(b's vector)")
PYCO_SCRIPT_OPCODE(vector_distance, vector, extended, float32, address, 0, none, none, none, none, "a = distance(b's vector, c's)")
// 21's matrices' and quaternions' functions (plans/005-data 09-4, R26), each computed by core/math.h's one routine, the
// function (core::matrix_function_t) in the second word's top byte: `matrix_math` a's place = the function of b's and
// (`slerp`'s) c's places and (`quat_axis_angle`'s angle, `slerp`'s t) the float32 in the third byte's register d;
// `matrix_determinant` a float32 written to a, of b's matrix. Extended, out of `_execute` (R18).
PYCO_SCRIPT_OPCODE(matrix_math, vector, extended, none, address, 0, none, none, none, a, "a's place = the function in the second word's top byte of b's, c's and d's float, as it takes them")
PYCO_SCRIPT_OPCODE(matrix_determinant, vector, extended, float32, address, 0, none, none, none, none, "a = determinant(b's matrix), the function in the second word's top byte")
// A function value (plans/006-abstraction 01 R1, R5): a slot of a function record, its function's index and its
// captures' address, made only by these rows into a frame's slot of its own (`a`, written whole), the function the
// second word's index: `function_make` a module function's, or an inline function's that captures nothing, its
// captures' address 0; `function_make_captures` an inline function's, its captures the slot `b` refers to, whose record
// is its last parameter's. The verifier holds the function to the slot's signature and the captures to that parameter,
// pins the captures slot from the make to the call that consumes the value, and lets no other row read the slot.
PYCO_SCRIPT_OPCODE(function_make, function_make, primary, none, address, 0, none, none, none, a, "a's function value = the function the second word names, with no captures")
PYCO_SCRIPT_OPCODE(function_make_captures, function_make_captures, primary, none, address, 0, none, none, none, a, "a's function value = the function the second word names, its captures b's slot")
// `sort_by` (09, plans/006-abstraction 01 R13) on a fixed array: a's fixed array sorted stably by b's keys, an array of
// its length the compiler filled by calling the key on each element in index order; it calls nothing, compares the
// keys as `sort` compares their type, and moves the elements by the order found, spending a step for each element
// before it starts, as `sort` does; keys of another length than the array's are `index_out_of_bounds`, which no
// compiled program gives.
PYCO_SCRIPT_OPCODE(fixed_sort_by, fixed_method, extended, none, address, TRAP_INDEX_OUT_OF_BOUNDS | TRAP_BUDGET_EXHAUSTED | TRAP_OUT_OF_MEMORY, none, none, none, a, "a's fixed array sorted, stably, by b's array of keys, trapping when their lengths differ")

// Control (R4, 06 R5). `jump_table` is the IR's `switch`; `step` counts V14's step at a loop body's entry; `call`
// checks the depth, then counts its step, then enters the callee with its window at register a, b arguments in, c
// results back there; `call_function` is `call` through a function value (plans/006-abstraction 01 R1): the second
// word's low byte `d` the register referring to its slot and the signature's index above it, the function's index and
// its captures' address read from the slot, the captures' address written into register a + b, past the arguments, then
// as `call`; `return_values` gives its caller the b registers from a, and `return_value` and `return_none` are it with
// b 1 and 0, which most functions return by (plans/008-speed 03 T13); `trap` raises the trap in a; `extended` runs the
// extended page's row in c.
PYCO_SCRIPT_OPCODE(jump, jump, primary, none, none, 0, none, none, none, none, "jump by the offset")
PYCO_SCRIPT_OPCODE(jump_table, switch_table, primary, none, integer, 0, none, none, none, none, "jump by the table's entry for a, or its default")
PYCO_SCRIPT_OPCODE(call, call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, none, none, none, "call the function the second word names, its window at a")
PYCO_SCRIPT_OPCODE(call_function, call_function, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, none, none, none, "call the function value d refers to, its window at a, its captures' address into register a + b, of the signature above d")
PYCO_SCRIPT_OPCODE(return_values, return_values, primary, none, none, 0, none, none, none, none, "return the b registers from a")
PYCO_SCRIPT_OPCODE(return_value, return_values, primary, none, none, 0, none, none, none, none, "return the one register a")
PYCO_SCRIPT_OPCODE(return_none, return_values, primary, none, none, 0, none, none, none, none, "return nothing")
PYCO_SCRIPT_OPCODE(step, step, primary, none, none, TRAP_BUDGET_EXHAUSTED, none, none, none, none, "count one step")
// Calls whose functions' rows stand in their place (plans/008-speed 03 T19): a of them, that nothing which can trap
// stands between, each asked its level and then its step in their order, as a call asks them; the deepest stands b
// levels past the frame, and the first is the function's inlined call at the second word, the rest the ones after it.
PYCO_SCRIPT_OPCODE(call_inlined, inlined, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW, none, none, none, none, "count a inlined calls, from the one at the second word on, the deepest b levels past the frame")
PYCO_SCRIPT_OPCODE(trap, trap, primary, none, none, TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED | TRAP_INVALID_STEP, none, none, none, none, "raise the trap in a")
PYCO_SCRIPT_OPCODE(extended, extended, primary, none, none, 0, none, none, none, none, "run the extended page's row in c")

// Interfaces (13, plans/006-abstraction 02 R1, R2, R4, R6), each row last on its page, so no earlier code moves.
// `interface_make` and `interface_make_scalar` make an interface value into the slot a refers to: a block of the held
// value, a record's whose slot b refers to or the scalar in b, copied in with each count it holds retained, and the
// method table the second word names, both words written together and what the slot held released after. `member_call`
// calls, as `call` does, the function the table of the interface value d refers to names for the member above d, its
// receiver the held value's address, written into register a, the arguments after it; a zero slot traps
// `empty_interface`, as a program constant's always is, since none holds an interface value (`record_may_be_constant`,
// 006/05 R16). `member_call_mutable` first makes the block its slot holds its own, copying it when another holds it too
// (R6).
PYCO_SCRIPT_OPCODE(interface_make, interface_make, primary, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's interface value = a block holding b's record and the method table the second word names")
PYCO_SCRIPT_OPCODE(interface_make_scalar, interface_make_scalar, primary, none, scalar, TRAP_OUT_OF_MEMORY, none, none, none, a, "a's interface value = a block holding b and the method table the second word names")
PYCO_SCRIPT_OPCODE(member_call, member_call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY | TRAP_EMPTY_INTERFACE, none, none, none, none, "call the member above d of the interface value d refers to, its window at a, its receiver into register a")
PYCO_SCRIPT_OPCODE(member_call_mutable, member_call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY | TRAP_EMPTY_INTERFACE, none, none, none, d, "as member_call, the block d's slot holds made its own first")

// An optional's value by a writable reference (08, plans/006-abstraction 05, AQ626), a record value's, where it stands:
// the value at the optional's own start, its presence byte tested, an absent one `none_unwrapped`. It is the element of
// a container of one at most, so its reference pins the optional as an element's pins its array (R43): while it lives
// nothing writes, copies or refers to the optional, whose presence can't change under it.
PYCO_SCRIPT_OPCODE(optional_value_mutable, optional_at, extended, address, none, TRAP_NONE_UNWRAPPED, none, none, none, b, "a = a mutable reference to the value of b's optional, trapping when it is absent")

// 09's `sum`, `min`, `max` and `fill` over a whole array, fixed array or span where it stands (plans/008-speed 06 V7),
// last on the extended page: its record above the second word's low byte, which tells the three apart, and in that byte
// a number's or a filled scalar's type. Each spends no step, as a copy spends none. An integer's sum is
// `integer_overflow` at the first element whose total passes its type; the least and the greatest of no elements are
// `none`; a fill makes a dynamic array its own first.
PYCO_SCRIPT_OPCODE(whole_sum, whole_method, extended, scalar, address, TRAP_INTEGER_OVERFLOW, none, none, none, none, "a = the numbers of b's array, fixed array or span, of the type in the second word, added in their order")
PYCO_SCRIPT_OPCODE(whole_sum_record, whole_method, extended, none, address, TRAP_INTEGER_OVERFLOW, none, none, none, a, "a's slot = the vectors, quaternions or matrices of b's array, fixed array or span added in their order")
PYCO_SCRIPT_OPCODE(whole_least, whole_method, extended, none, address, 0, none, none, none, a, "a's optional = the least of b's array's, fixed array's or span's elements, or none")
PYCO_SCRIPT_OPCODE(whole_greatest, whole_method, extended, none, address, 0, none, none, none, a, "a's optional = the greatest of b's array's, fixed array's or span's elements, or none")
PYCO_SCRIPT_OPCODE(whole_fill, whole_method, extended, none, scalar, TRAP_OUT_OF_MEMORY, none, none, none, a, "every element of a's array, fixed array or writable span = b, of the type in the second word")
PYCO_SCRIPT_OPCODE(whole_fill_record, whole_method, extended, none, address, TRAP_OUT_OF_MEMORY, none, none, none, a, "every element of a's array, fixed array or writable span = a copy of b's slot")

// A call of a host's function (20, plans/007-boundary 02 B2), last on the primary page: the second word its index among
// the program's `host_functions`, its window as `call`'s, by its signature. It counts no step and no level (T4), enters
// no frame, and reads its results only once the function returned and each is what its form says (T6). It ends the
// entry by one of the function's own traps, by `out_of_memory` where it had none, or where the host broke its
// declaration; at compile time it only ends the
// run.
PYCO_SCRIPT_OPCODE(host_call, host_call, primary, none, none, TRAP_OUT_OF_MEMORY | TRAP_HOST_TRAP | TRAP_HOST_BREACH | TRAP_NO_HOST, none, none, none, none, "call the host's function the second word names, its window at a")
