// tests/codegen/math_tests.cpp - 21's `math` on bytecode (plans/005-data 09 R6, R17): programs run three ways, the IR
// interpreter, the evaluator and the VM, at O0 and optimized, every result and trap alike. Each engine calls core's one
// routine (N11), so these show a wrong wiring of a row's operands, code, kind or type, and the verifier's walk of each
// row: every one-source function of a vector (AQ306), `mix` and `smoothstep` of three, the rows that write a float,
// each quaternion shape (AQ307), and 09 Q4's and Q12's edge tables (R17's case), their values the formulas' own.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

namespace
{
    struct _math_program_t
    {
        const char *name;
        const char *text;
    };
} // namespace

void math_programs_run_alike(test::context_t *context)
{
    static const _math_program_t PROGRAMS[] = {
        // AQ306 (i): each one-source function of a vector, its `c` no source.
        {"one source on a vector (AQ306)", "import math\n\nmain :: function() (vec3, vec3, vec3, vec3, vec3, vec3, vec3, vec3, vec3) {\n    v := vec3(1.5, -1.5, 0.25)\n    w := vec3(4.0, 2.25, 0.0)\n"
                                           "    return math.floor(v), math.ceil(v), math.trunc(v), math.round(v), math.fract(v), math.sign(v), math.sqrt(w), math.radians(v), math.degrees(v)\n}\n"},
        // AQ306 (ii): three sources, `d` a source; a scalar standing for a vector (U3).
        {"three sources and the scalar forms (AQ306)", "import math\n\nmain :: function() (vec2, vec2, vec2, vec2, vec2, vec2) {\n    a := vec2(0.0, 10.0)\n    b := vec2(4.0, 20.0)\n    t := vec2(0.25, 0.5)\n"
                                                       "    return math.mix(a, b, t), math.mix(a, b, 0.5), math.smoothstep(a, b, t), math.smoothstep(0.0, 1.0, t), math.mod(b, 3.0), math.step(5.0, b)\n}\n"},
        // U3's forms with each scalar a parameter, so the splat's varying loop runs (the program above has the constant
        // loop: `mix(a, b, 0.5)`, `mod(b, 3.0)`, `step(5.0, b)`, `smoothstep(0.0, 1.0, t)`), a quat's `mix` among them.
        {"each U3 scalar a parameter, the splat's varying loop", "import math\n\nforms :: function(s float, low float, high float) (vec3, vec3, vec3, vec3, quat) {\n    a := vec3(0.0, 2.0, 10.0)\n"
                                                                "    b := vec3(4.0, 7.0, 20.0)\n    q := quat(0.0, 0.0, 0.0, 1.0)\n    r := quat(1.0, 0.0, 0.0, 0.0)\n"
                                                                "    return math.mix(a, b, s), math.mod(b, high), math.step(low, b), math.smoothstep(low, high, a), math.mix(q, r, s)\n}\n\n"
                                                                "main :: function() (vec3, vec3, vec3, vec3, quat) {\n    return forms(0.25, 1.5, 6.0)\n}\n"},
        // AQ306 (iii): the rows that write a float to `a`, and the destination rows beside them.
        {"dot, length, distance, normalize and cross (AQ306)", "import math\n\nmain :: function() (float, float, float, vec3, vec3, vec2) {\n    a := vec3(1.0, 2.0, 2.0)\n    b := vec3(3.0, 0.0, 4.0)\n"
                                                               "    return math.dot(a, b), math.length(a), math.distance(vec2(1.0, 1.0), vec2(4.0, 5.0)), math.normalize(b), math.cross(a, b), math.normalize(vec2(0.0))\n}\n"},
        // AQ307: each quaternion shape.
        {"a quaternion's mix, dot and normalize (AQ307)", "import math\n\nmain :: function() (quat, float, quat) {\n    a := quat(0.0, 0.0, 0.0, 1.0)\n    b := quat(1.0, 0.0, 0.0, 0.0)\n    return math.mix(a, b, 0.25), math.dot(a, b), math.normalize(quat(0.0, 3.0, 0.0, 4.0))\n}\n"},
        // R17's case, Q4's table in float32: zeros, NaN, the infinities, values past 2^23 and 2^24.
        {"Q4's edges in float32 (R17)", "import math\n\nmain :: function() (float, float, float, float, float, float, float, float, float, float, float, float, float, float) {\n    zero := 0.0\n    nan := zero / zero\n    inf := 1.0 / zero\n"
                                        "    return math.fract(-zero), math.fract(-1e-30), math.fract(16777216.0), math.fract(inf), math.mod(5.0, zero), math.mod(5.0, inf), math.mod(6.0, -2.0), math.mod(1e-30, -1.0),\n"
                                        "        math.step(nan, 1.0), math.smoothstep(1.0, 0.0, 0.25), math.smoothstep(2.0, 2.0, nan), math.mix(-zero, 5.0, 0.0), math.mix(inf, 1.0, 1.0), math.sign(nan)\n}\n"},
        {"rounding at its edges in float32 and float64 (R9)", "import math\n\nmain :: function() (float, float, float, float, float64, float64, float64, float) {\n    small := 0.49999997\n    half := float64(-0.5)\n"
                                                              "    return math.round(small), math.round(-0.3), math.ceil(-0.5), math.floor(-0.0), math.round(half), math.ceil(half), math.trunc(float64(4503599627370497.0)), math.sign(-0.0)\n}\n"},
        {"the formula functions in float64", "import math\n\nmain :: function() (float64, float64, float64, float64, float64, float64) {\n    x := float64(-7.5)\n    y := float64(2.0)\n"
                                             "    return math.mod(x, y), math.fract(x), math.mix(x, y, float64(0.25)), math.smoothstep(float64(0.0), float64(1.0), float64(0.5)), math.radians(float64(180.0)), math.degrees(float64(1.0))\n}\n"},
        // Q12's edges: each division of each sign, the smallest value's remainders by -1 (R5), unsigned alike.
        {"the integer divisions at their edges (R14)", "import math\n\nmain :: function() (int, int, int, int, int, int, int8, int8, uint32, uint32, int64) {\n    least := -2147483648\n    small := int8(-128)\n"
                                                       "    return math.div_floor(-7, 2), math.mod_floor(7, -2), math.div_euclid(-7, -2), math.mod_euclid(-7, 2), math.mod_floor(least, -1), math.mod_euclid(least, -1),\n"
                                                       "        math.div_floor(small, int8(3)), math.mod_euclid(int8(-1), small), math.div_floor(uint32(7), uint32(2)), math.mod_euclid(uint32(7), uint32(4294967295)), math.div_euclid(int64(-9223372036854775807), int64(2))\n}\n"},
        {"a floor division's overflow traps (R5)", "import math\n\nmain :: function() int {\n    least := -2147483648\n    return math.div_floor(least, -1)\n}\n"},
        {"a Euclidean division by zero traps", "import math\n\nmain :: function() int {\n    zero := 0\n    return math.div_euclid(5, zero)\n}\n"},
        {"a remainder by zero traps", "import math\n\nmain :: function() int8 {\n    zero := int8(0)\n    return math.mod_floor(int8(5), zero)\n}\n"},
    };
    for (const _math_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}

// `min`, `max`, `clamp`, `abs` and `-` of a `float` in the lanes (008/06 W22), each on another's result and through a
// field, over NaNs, both zeros, infinities and subnormals: a result's bits, a NaN's apart, and whether it is one.
void a_floats_bounds_run_alike_beside_arithmetic(test::context_t *context)
{
    static const char TEXT[] =
        "body :: struct { speed float, mass float }\n"
        "\n"
        "bits :: function(x float) uint32 {\n"
        "    return if x != x then 1 else bit_cast[uint32](x)\n"
        "}\n"
        "\n"
        "mixed :: function(x float, y float, z float) uint32 {\n"
        "    b := body { .speed = x, .mass = z }\n"
        "    total := bits(min(x, y)) ^ rotate_left(bits(max(x, y)), 1) ^ rotate_left(bits(clamp(x, y, z)), 2)\n"
        "    total ^= rotate_left(bits(-min(x, y)), 3) ^ rotate_left(bits(min(x, z) + y), 4) ^ rotate_left(bits(max(-x, y) * z), 5)\n"
        "    total ^= rotate_left(bits(clamp(x + y, -z, z)), 6) ^ rotate_left(bits(abs(min(x, y))), 7) ^ rotate_left(bits(max(abs(x), -y)), 8)\n"
        "    b.speed = clamp(-b.speed, y, b.mass)\n"
        "    b.mass = min(b.speed, max(b.mass, -x))\n"
        "    return total ^ rotate_left(bits(b.speed), 9) ^ rotate_left(bits(b.mass), 10)\n"
        "}\n"
        "\n"
        "main :: function() (uint32, uint32, uint32, uint32, bool, bool) {\n"
        "    edges := [uint32(0x00000000), 0x80000000, 0x00000001, 0x807FFFFF, 0x00800000, 0x3F800000, 0xBF800000, 0x40490FDB, 0x7F7FFFFF, 0xFF7FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00001]\n"
        "    total := uint32(0)\n"
        "    for one in edges {\n"
        "        for other in edges {\n"
        "            for third in edges {\n"
        "                total = wrapping_add(rotate_left(total, 5), mixed(bit_cast[float](one), bit_cast[float](other), bit_cast[float](third)))\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    zero := bit_cast[float](edges[0])\n"
        "    below := bit_cast[float](edges[1])\n"
        "    nan := bit_cast[float](edges[12])\n"
        "    return total, bits(min(zero, below)), bits(max(below, zero)), bits(clamp(below, zero, zero)), bits(min(1.0, nan)) == 1, bits(clamp(1.0, nan, 2.0)) == 1\n"
        "}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "a float's bounds beside arithmetic"));
}
