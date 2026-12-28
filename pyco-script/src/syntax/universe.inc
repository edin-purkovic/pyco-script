// syntax/universe.inc - the universe scope (docs/language 02 "The universe scope"): the names every module sees, once,
// in the order the checker numbers them. Here, below the checker, since a host may declare none of them either (20) and
// a library without a checker says so too (host/registry.cpp). Include it with
//
//     PYCO_SCRIPT_UNIVERSE(name, kind, type, built_in, flags)
//
// defined; it does not undefine it. `kind`, `type`, `built_in` and `flags` are the checker's words (semantic.h): a
// symbol_kind_t, a type's TYPE_*, a function's built_in_t and SYMBOL_TYPE for a type.

// Types, which double as conversions (03).
PYCO_SCRIPT_UNIVERSE(bool, built_in_type, TYPE_BOOL, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(int, built_in_type, TYPE_INT32, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(int8, built_in_type, TYPE_INT8, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(int16, built_in_type, TYPE_INT16, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(int32, built_in_type, TYPE_INT32, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(int64, built_in_type, TYPE_INT64, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(uint8, built_in_type, TYPE_UINT8, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(uint16, built_in_type, TYPE_UINT16, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(uint32, built_in_type, TYPE_UINT32, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(uint64, built_in_type, TYPE_UINT64, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(float, built_in_type, TYPE_FLOAT32, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(float32, built_in_type, TYPE_FLOAT32, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(float64, built_in_type, TYPE_FLOAT64, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(string, built_in_type, TYPE_STRING, none, SYMBOL_TYPE)
// Vector, quaternion and matrix types (15): the vectors 08-1's (005/08), `quat` and the matrices 08-2's.
PYCO_SCRIPT_UNIVERSE(vec2, built_in_type, TYPE_VEC2, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(vec3, built_in_type, TYPE_VEC3, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(vec4, built_in_type, TYPE_VEC4, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(ivec2, built_in_type, TYPE_IVEC2, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(ivec3, built_in_type, TYPE_IVEC3, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(ivec4, built_in_type, TYPE_IVEC4, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(quat, built_in_type, TYPE_QUAT, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(mat3, built_in_type, TYPE_MAT3, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(mat4, built_in_type, TYPE_MAT4, none, SYMBOL_TYPE)
// Generic types (08, 11) and the constraints (14).
PYCO_SCRIPT_UNIVERSE(optional, optional_type, TYPE_ERROR, none, SYMBOL_TYPE)
PYCO_SCRIPT_UNIVERSE(span, span_type, TYPE_ERROR, none, SYMBOL_TYPE)
// The seven constraints (14, plans/006-abstraction 03 R6, R7, R15): no types, their bits by their names
// below.
PYCO_SCRIPT_UNIVERSE(comparable, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(ordered, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(numeric, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(integer, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(hashable, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(defaulted, constraint, TYPE_ERROR, none, 0)
PYCO_SCRIPT_UNIVERSE(printable, constraint, TYPE_ERROR, none, 0)
// Scalar functions (03); the checked forms give an optional (08).
PYCO_SCRIPT_UNIVERSE(min, built_in_function, TYPE_NONE, min, 0)
PYCO_SCRIPT_UNIVERSE(max, built_in_function, TYPE_NONE, max, 0)
PYCO_SCRIPT_UNIVERSE(clamp, built_in_function, TYPE_NONE, clamp, 0)
PYCO_SCRIPT_UNIVERSE(abs, built_in_function, TYPE_NONE, abs, 0)
PYCO_SCRIPT_UNIVERSE(wrapping_add, built_in_function, TYPE_NONE, wrapping_add, 0)
PYCO_SCRIPT_UNIVERSE(wrapping_sub, built_in_function, TYPE_NONE, wrapping_sub, 0)
PYCO_SCRIPT_UNIVERSE(wrapping_mul, built_in_function, TYPE_NONE, wrapping_mul, 0)
PYCO_SCRIPT_UNIVERSE(wrapping_neg, built_in_function, TYPE_NONE, wrapping_neg, 0)
PYCO_SCRIPT_UNIVERSE(checked_add, built_in_function, TYPE_NONE, checked_add, 0)
PYCO_SCRIPT_UNIVERSE(checked_sub, built_in_function, TYPE_NONE, checked_sub, 0)
PYCO_SCRIPT_UNIVERSE(checked_mul, built_in_function, TYPE_NONE, checked_mul, 0)
PYCO_SCRIPT_UNIVERSE(checked_neg, built_in_function, TYPE_NONE, checked_neg, 0)
PYCO_SCRIPT_UNIVERSE(saturating_add, built_in_function, TYPE_NONE, saturating_add, 0)
PYCO_SCRIPT_UNIVERSE(saturating_sub, built_in_function, TYPE_NONE, saturating_sub, 0)
PYCO_SCRIPT_UNIVERSE(saturating_mul, built_in_function, TYPE_NONE, saturating_mul, 0)
PYCO_SCRIPT_UNIVERSE(saturating_neg, built_in_function, TYPE_NONE, saturating_neg, 0)
PYCO_SCRIPT_UNIVERSE(rotate_left, built_in_function, TYPE_NONE, rotate_left, 0)
PYCO_SCRIPT_UNIVERSE(rotate_right, built_in_function, TYPE_NONE, rotate_right, 0)
// Deliberate conversions (03).
PYCO_SCRIPT_UNIVERSE(checked_convert, built_in_function, TYPE_NONE, checked_convert, 0)
PYCO_SCRIPT_UNIVERSE(saturating_convert, built_in_function, TYPE_NONE, saturating_convert, 0)
PYCO_SCRIPT_UNIVERSE(wrapping_convert, built_in_function, TYPE_NONE, wrapping_convert, 0)
PYCO_SCRIPT_UNIVERSE(bit_cast, built_in_function, TYPE_NONE, bit_cast, 0)
// Checks (04), and `must`, which takes an optional's or a result's value or traps (08).
PYCO_SCRIPT_UNIVERSE(assert, built_in_function, TYPE_NONE, assertion, 0)
PYCO_SCRIPT_UNIVERSE(must, built_in_function, TYPE_NONE, must, 0)
