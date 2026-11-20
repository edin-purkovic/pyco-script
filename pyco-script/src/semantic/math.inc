// semantic/math.inc - the names of 21's `math` module, defined once (plans/005-data 09 Q1, R15): the checker reads them
// from here alone, as symbols a qualified or a selective `import math` reaches, never as a file.
//
//     PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note, half)
//     PYCO_SCRIPT_MATH_CONSTANT(name, float32 bits, float64 bits)
//
// - `shapes` is 09 R11's closed table: each shape the argument kinds in order, the shapes separated by `|`. `S` a float
//   scalar, `float32` or `float64`, every `S` of one type; `V` a float vector, every `V` of one type; `Q` a `quat`; `f`
//   a `float32` scalar standing for every component (U3); `3` a `vec3`; `M` a `mat3`, `N` a `mat4`; `I` an integer
//   type, every `I` of one type.
//   An argument fits a shape by the arguments before it (R11): the first that fits none is E0506 there, with `note`.
// - `half` is the half of stage 09 that brings the function: 1, or 2 for the transcendentals (float32's at 09-2, and
//   float64's at 09-3 under the same entries); a call of a later half's ends the compilation `unsupported` with
//   `math_module` until it is built (4: the matrices' and quaternions'). Its shapes are checked first all the same.
// - A constant is an untyped float, its value rounded once to each float type (21 "Constants"), from the digits the
//   literature gives (pi, OEIS A000796; e, A001113): its bits in each, computed exactly.

// Scalars and vectors (21), in 21's order.
PYCO_SCRIPT_MATH_FUNCTION(floor, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(ceil, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(trunc, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(round, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(fract, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(sign, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(mod, "SS|VV|Vf", "two floats of one type, two vectors of one type, or a vector and a `float`", 1)
PYCO_SCRIPT_MATH_FUNCTION(step, "SS|VV|fV", "two floats of one type, two vectors of one type, or a `float` and a vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(smoothstep, "SSS|VVV|ffV", "three floats of one type, three vectors of one type, or two `float`s and a vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(mix, "SSS|VVV|VVf|QQf", "three floats of one type, three vectors of one type, two vectors and a `float`, or two `quat`s and a `float`", 1)
PYCO_SCRIPT_MATH_FUNCTION(dot, "VV|QQ", "two vectors of one type, or two `quat`s", 1)
PYCO_SCRIPT_MATH_FUNCTION(length, "V", "a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(distance, "VV", "two float vectors of one type", 1)
PYCO_SCRIPT_MATH_FUNCTION(normalize, "V|Q", "a float vector or a `quat`", 1)
PYCO_SCRIPT_MATH_FUNCTION(cross, "33", "two `vec3`s", 1)
PYCO_SCRIPT_MATH_FUNCTION(radians, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(degrees, "S|V", "a float or a float vector", 1)
// The transcendentals (21, P1): `sqrt` is IEEE's, 09-1's; the rest 09-2's in float32 and 09-3's in float64.
PYCO_SCRIPT_MATH_FUNCTION(sqrt, "S|V", "a float or a float vector", 1)
PYCO_SCRIPT_MATH_FUNCTION(sin, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(cos, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(tan, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(asin, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(acos, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(atan, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(atan2, "SS|VV", "two floats of one type, or two vectors of one type", 2)
PYCO_SCRIPT_MATH_FUNCTION(exp, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(exp2, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(log, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(log2, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(log10, "S|V", "a float or a float vector", 2)
PYCO_SCRIPT_MATH_FUNCTION(pow, "SS|VV|Vf", "two floats of one type, two vectors of one type, or a vector and a `float`", 2)
// Integers (21, 09 R5, R14).
PYCO_SCRIPT_MATH_FUNCTION(div_floor, "II", "two values of one integer type", 1)
PYCO_SCRIPT_MATH_FUNCTION(mod_floor, "II", "two values of one integer type", 1)
PYCO_SCRIPT_MATH_FUNCTION(div_euclid, "II", "two values of one integer type", 1)
PYCO_SCRIPT_MATH_FUNCTION(mod_euclid, "II", "two values of one integer type", 1)
// Matrices and quaternions (21), 09-4's.
PYCO_SCRIPT_MATH_FUNCTION(transpose, "M|N", "a `mat3` or a `mat4`", 4)
PYCO_SCRIPT_MATH_FUNCTION(determinant, "M|N", "a `mat3` or a `mat4`", 4)
PYCO_SCRIPT_MATH_FUNCTION(inverse, "M|N|Q", "a `mat3`, a `mat4` or a `quat`", 4)
PYCO_SCRIPT_MATH_FUNCTION(translation, "3", "a `vec3`", 4)
PYCO_SCRIPT_MATH_FUNCTION(scaling, "3", "a `vec3`", 4)
PYCO_SCRIPT_MATH_FUNCTION(rotation, "Q", "a `quat`", 4)
PYCO_SCRIPT_MATH_FUNCTION(rotation3, "Q", "a `quat`", 4)
PYCO_SCRIPT_MATH_FUNCTION(quat_axis_angle, "3f", "a `vec3` and a `float`", 4)
PYCO_SCRIPT_MATH_FUNCTION(conjugate, "Q", "a `quat`", 4)
PYCO_SCRIPT_MATH_FUNCTION(slerp, "QQf", "two `quat`s and a `float`", 4)

// The constants (21 "Constants"; 09 Q4: pi from 100 digits, its bits by exact rationals).
PYCO_SCRIPT_MATH_CONSTANT(PI, 0x40490FDBu, 0x400921FB54442D18ull)
PYCO_SCRIPT_MATH_CONSTANT(TAU, 0x40C90FDBu, 0x401921FB54442D18ull)
PYCO_SCRIPT_MATH_CONSTANT(E, 0x402DF854u, 0x4005BF0A8B145769ull)
