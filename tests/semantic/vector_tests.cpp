// tests/semantic/vector_tests.cpp - the vectors in the checker (15, plans/005-data 08-1, R1 to R9, R14, R15):
// `vec2` to `ivec4` as types; their constructors by one rule (R3: E1504, E0506, E0305, the splat, a vector of one
// length converted); components and swizzles (R5: E1502, E1503, E0604, a component a path); the operators' table and
// the codes outside it (R6, R7, R8: E0301, E0302, E0306, E0308); `min`, `max`, `clamp` and `abs`; the integer vectors
// as keys and a float vector E0904; constants folded. Below the checker each use of a vector's name is `unsupported`
// until 08-1's rows (R13), so these read the diagnostics alone.

#include "cases.h"
#include "programs.h"

#include <pyco-script/src/bytecode/bytecode.h> // RECORD_DEPTH_MAXIMUM, the checker's and the loader's (R3)

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void vectors_are_made_by_one_rule(test::context_t *context)
{
    // R3: components counted from scalars and vectors of the component's type, the sum the vector's (E1504 at the
    // call); one scalar the splat; one vector of the same length and the other component converted; an untyped
    // constant taking the component's type (E0305 for a float constant where an `int` goes); anything else E0506.
    const program_case_t PROGRAMS[] = {
        _one("the forms", "main :: function() vec4 {\n    a := vec3(1, 2, 3)\n    b := vec4(a, 1.0)\n    c := vec4(vec2(0.5), a.xy)\n    d := vec3(ivec3(1, 2, 3))\n    e := ivec3(d)\n    f := vec3(0.5)\n    g := vec2(f.xy)\n    return b + c + vec4(d, 0.0) + vec4(vec3(e), 1.0) + vec4(f, g.x)\n}\n", ""),
        _one("too few", "main :: function() vec3 {\n    return vec3(1.0, 2.0)\n}\n", "E1504 main.pyco:2 `vec3(1.0, 2.0)`\n  note `vec3` takes 3 components, one value for all of them, or a vector of its length; 2 are given\n"),
        _one("too many", "main :: function() vec2 {\n    a := vec2(1.0, 2.0)\n    return vec2(a, 3.0)\n}\n", "E1504 main.pyco:3 `vec2(a, 3.0)`\n  note `vec2` takes 2 components, one value for all of them, or a vector of its length; 3 are given\n"),
        _one("none", "main :: function() vec2 {\n    return vec2()\n}\n", "E1504 main.pyco:2 `vec2()`\n  note `vec2` takes 2 components, one value for all of them, or a vector of its length; 0 are given\n"),
        _one("a float constant for an int", "main :: function() ivec2 {\n    return ivec2(1.0, 2)\n}\n", "E0305 main.pyco:2 `1.0`\n"),
        _one("a float64", "main :: function() vec2 {\n    x := float64(1.0)\n    return vec2(x, 2.0)\n}\n", "E0506 main.pyco:3 `x`\n  note `vec2` takes `float` components and vectors of them, not `float64`\n"),
        _one("an integer vector in a float one", "main :: function() vec3 {\n    cell := ivec2(1, 2)\n    return vec3(cell, 1.0)\n}\n", "E0506 main.pyco:3 `cell`\n  note `vec3` takes `float` components and vectors of them, not `ivec2`\n"),
        _one("another length converted", "main :: function() vec3 {\n    return vec3(ivec2(1, 2))\n}\n", "E0506 main.pyco:2 `ivec2(1, 2)`\n  note `vec3` takes `float` components and vectors of them, not `ivec2`\n"),
        _one("a constant converted traps", "main :: function() ivec2 {\n    return ivec2(vec2(3000000000.0, 0.0))\n}\n", "E0304 main.pyco:2 `ivec2(vec2(3000000000.0, 0.0))`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_components_and_swizzles_are_read(test::context_t *context)
{
    // R5: one letter a component of the component's type, two to four a swizzle in any order with repeats, the two
    // sets alike; E1502 for the sets mixed, E1503 for a letter past the count or more than four, E0604 for any other
    // name.
    const program_case_t PROGRAMS[] = {
        _one("the forms", "main :: function() float {\n    v := vec4(1.0, 2.0, 3.0, 4.0)\n    w := v.wzyx\n    c := ivec3(1, 2, 3)\n    k := c.zz\n    return v.x + v.g + w.a + float(k.y + c.b) + v.rgba.w\n}\n", ""),
        _one("mixed", "main :: function() vec2 {\n    color := vec4(1.0)\n    return color.xg\n}\n", "E1502 main.pyco:3 `xg`\n"),
        _one("past the count", "main :: function() float {\n    flat := vec2(1.0, 2.0)\n    return flat.z\n}\n", "E1503 main.pyco:3 `z`\n"),
        _one("past four", "main :: function() float {\n    v := vec4(1.0)\n    return v.xxxxx.x\n}\n", "E1503 main.pyco:3 `xxxxx`\n  note a swizzle names two to four components\n"),
        _one("another name", "main :: function() float {\n    v := vec3(1.0)\n    return v.length\n}\n", "E0604 main.pyco:3 `length`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_operators_are_the_tables(test::context_t *context)
{
    // R6 to R8: `+ - * /` between two vectors of one type, `%` between integer vectors, `*` `/` (and `%` of an
    // integer vector) with the component's scalar on either side, unary `-`, `==` and `!=`; E0302 where the left
    // type has no row, E0301 where no row takes the pair; a constant zero integer divisor E0306; a folded overflow
    // E0308.
    const program_case_t PROGRAMS[] = {
        _one("the rows", "main :: function() bool {\n    a := vec3(1.0, 2.0, 3.0)\n    b := a * 2.0 + 2.0 * a - a / 2.0 + -a\n    i := ivec2(7, 9)\n    j := i % 4 + i % ivec2(2, 5) + 3 * i - i / 2\n    s := 2.0\n    return a * s == s * b && i != j && 10 / i == j\n}\n", ""),
        _one("compound", "main :: function() vec2 {\n    v := vec2(1.0)\n    v += vec2(2.0)\n    v *= 3.0\n    v /= 2.0\n    i := ivec2(5)\n    i %= 3\n    return v + vec2(i)\n}\n", ""),
        _one("a vector and a scalar added", "main :: function() vec2 {\n    v := vec2(1.0)\n    return v + 1.0\n}\n", "E0301 main.pyco:3 `v + 1.0`\n  label main.pyco:3 `v` this is `vec2`\n  label main.pyco:3 `1.0` this is `untyped float`\n"),
        _one("two lengths", "main :: function() vec2 {\n    return vec2(1.0) + vec3(1.0).xy.xyy.xy + vec3(1.0)\n}\n", "E0301 main.pyco:2 `vec2(1.0) + vec3(1.0).xy.xyy.xy + vec3(1.0)`\n  label main.pyco:2 `vec2(1.0) + vec3(1.0).xy.xyy.xy` this is `vec2`\n  label main.pyco:2 `vec3(1.0)` this is `vec3`\n"),
        _one("another scalar type", "main :: function() vec2 {\n    v := vec2(1.0)\n    x := float64(2.0)\n    return v * x\n}\n", "E0301 main.pyco:4 `v * x`\n  label main.pyco:4 `v` this is `vec2`\n  label main.pyco:4 `x` this is `float64`\n"),
        _one("an int scaling a float vector", "main :: function() vec2 {\n    v := vec2(1.0)\n    n := 2\n    return v * n\n}\n", "E0301 main.pyco:4 `v * n`\n  label main.pyco:4 `v` this is `vec2`\n  label main.pyco:4 `n` this is `int`\n"),
        _one("a remainder of floats", "main :: function() vec2 {\n    v := vec2(1.0)\n    return v % v\n}\n", "E0302 main.pyco:3 `v % v`\n"),
        _one("a bit operator", "main :: function() ivec2 {\n    v := ivec2(1)\n    return v & v\n}\n", "E0302 main.pyco:3 `v & v`\n"),
        _one("an order", "main :: function() bool {\n    v := vec2(1.0)\n    return v < v\n}\n", "E0302 main.pyco:3 `v < v`\n"),
        _one("a logical not", "main :: function() ivec2 {\n    v := ivec2(1)\n    return ~v\n}\n", "E0302 main.pyco:3 `~v`\n"),
        _one("a constant zero divisor", "main :: function() ivec2 {\n    v := ivec2(1)\n    return v / ivec2(1, 0)\n}\n", "E0306 main.pyco:3 `ivec2(1, 0)`\n"),
        _one("a folded overflow", "BIG :: ivec2(2147483647, 0)\n\nmain :: function() ivec2 {\n    return BIG + ivec2(1, 0)\n}\n", "E0308 main.pyco:4 `BIG + ivec2(1, 0)`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_functions_and_keys(test::context_t *context)
{
    // `min`, `max`, `clamp` and `abs` of vectors, a scalar of the component's type standing for every component in
    // the first three, anything else E0506; an integer vector a key, a float vector E0904 with 09's note.
    const program_case_t PROGRAMS[] = {
        _one("the functions", "main :: function() vec3 {\n    v := vec3(-1.0, 0.5, 2.0)\n    i := abs(ivec2(-3, 4))\n    return clamp(v, 0.0, 1.0) + max(v, vec3(0.0)) + min(1.0, v) + abs(v) + vec3(vec2(i), 0.0)\n}\n", ""),
        _one("two vector types", "main :: function() vec3 {\n    return max(vec3(1.0), vec2(1.0))\n}\n", "E0506 main.pyco:2 `vec2(1.0)`\n"),
        _one("a scalar to abs", "main :: function() vec3 {\n    return clamp(vec3(1.0), 0, 2.5) + abs(vec3(1.0)) + max(vec3(1.0), 2)\n}\n", ""),
        _one("keys", "main :: function() int {\n    tiles := [ivec2: string]{}\n    tiles[ivec2(1, 2)] = \"wall\"\n    return tiles.length()\n}\n", ""),
        _one("a float key", "main :: function() int {\n    marks := [vec2: string]{}\n    return marks.length()\n}\n", "E0904 main.pyco:2 `vec2`\n  note a float vector is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_components_and_swizzles_are_written(test::context_t *context)
{
    // R5: a component is a path, written as a field is, `v.x` and `v.r` one path (E0511 for two `&mutable` of it, R2);
    // a swizzle is written as an assignment's last suffix alone, each component once (E1501), and a swizzle before
    // another suffix is a value (E0413); a swizzle is no variable to pass `&mutable` (E0510).
    const program_case_t PROGRAMS[] = {
        _one("the forms", "bump :: function(&mutable a float, &mutable b float) {\n    a += b\n}\n\nmain :: function() vec3 {\n    v := vec3(1.0, 2.0, 3.0)\n    v.x = 4.0\n    v.g += 1.0\n    v.xy = vec2(5.0, 6.0)\n    v.zy += vec2(1.0)\n    v.xz = v.zx\n    points := [vec3(0.0)]\n    points[0].yz = v.xy\n    bump(&mutable v.x, &mutable v.y)\n    return v + points[0]\n}\n", ""),
        _one("a name twice", "main :: function() vec3 {\n    position := vec3(1.0, 2.0, 3.0)\n    position.xx = vec2(1.0, 2.0)\n    return position\n}\n", "E1501 main.pyco:3 `xx`\n"),
        _one("through a swizzle", "main :: function() vec3 {\n    v := vec3(1.0)\n    v.xy.x = 2.0\n    return v\n}\n", "E0413 main.pyco:3 `v.xy.x`\n"),
        _one("one component twice", "bump :: function(&mutable a float, &mutable b float) {\n    a += b\n}\n\nmain :: function() vec3 {\n    v := vec3(1.0)\n    bump(&mutable v.x, &mutable v.r)\n    return v\n}\n", "E0511 main.pyco:7 `v.r`\n  label main.pyco:7 `v.x` passed here too\n"),
        _one("a swizzle by `&mutable`", "shift :: function(&mutable at vec2) {\n    at.x += 1.0\n}\n\nmain :: function() vec3 {\n    v := vec3(1.0)\n    shift(&mutable v.xy)\n    return v\n}\n", "E0510 main.pyco:7 `v.xy`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_literals_defaults_and_constants(test::context_t *context)
{
    // 15: named components, `vec3 { .y = 1.0 }`, the others the default's, zero (R3: a name twice E0605, a swizzle as a
    // name E1503, the two sets in one literal E1502); `vec3{}` the default, a field's default its type's (R4); module
    // constants of constructors, their components and swizzles folded, and their text form (R14: a format specifier on
    // a vector E1003).
    const program_case_t PROGRAMS[] = {
        _one("the forms", "UP :: vec3(0.0, 1.0, 0.0)\nSIDE :: UP.yxz\nLIFT :: UP * 2.0 + SIDE\nTEXT :: \"{LIFT}\"\n\nbody :: struct { position vec3, cell ivec2 }\n\nmain :: function() vec3 {\n    a := vec3 { .y = 1.0 }\n    b := vec4 { .r = 0.5, .a = 1.0 }\n    c := vec3{}\n    d := body{}\n    return a + b.xyz + c + d.position + LIFT + vec3(float(TEXT.length()))\n}\n", ""),
        _one("a name twice", "main :: function() vec2 {\n    return vec2 { .x = 1.0, .x = 2.0 }\n}\n", "E0605 main.pyco:2 `.x`\n"),
        _one("a swizzle as a name", "main :: function() vec3 {\n    return vec3 { .xy = vec2(1.0) }\n}\n", "E1503 main.pyco:2 `xy`\n"),
        _one("the two sets", "main :: function() vec4 {\n    return vec4 { .x = 1.0, .g = 2.0 }\n}\n", "E1502 main.pyco:2 `g`\n"),
        _one("a specifier", "main :: function() string {\n    position := vec2(1.0, 2.0)\n    return \"{position:.2}\"\n}\n", "E1003 main.pyco:3 `.2`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void vector_optionals_compile_whole(test::context_t *context)
{
    // An optional of a vector is a value like any other's (08, AQ278): `?vec2{}`, `none` returned, a struct's optional
    // field, `== none`, a binding by `if`, and `??`, each compiled with no error left in the model; and a vector's
    // layout its components'.
    const program_case_t PROGRAMS[] = {
        _one("an empty literal", "main :: function() ?vec2 {\n    maybe := ?vec2{}\n    return maybe\n}\n", ""),
        _one("none returned", "main :: function() ?vec2 {\n    return none\n}\n", ""),
        _one("a struct's field", "spot :: struct { at ?vec2 }\n\nmain :: function() bool {\n    s := spot{}\n    return s.at == none\n}\n", ""),
        _one("compared with none", "main :: function() bool {\n    maybe := ?vec2{}\n    return maybe == none\n}\n", ""),
        _one("bound by if", "main :: function() float {\n    maybe := ?vec2{}\n    if spot := maybe {\n        return spot.x\n    }\n    return 0.0\n}\n", ""),
        _one("a default by ??", "main :: function() vec2 {\n    maybe := ?vec2{}\n    return maybe ?? vec2(-1.0)\n}\n", ""),
        // A vector laid out as its components, as the block lays its record out (AQ278: in no bytes, so a type of
        // vectors past 2^31 bytes passed): 2^27 `vec4`s are 2^31 bytes, E9915; one fewer fits.
        _one("vectors past a struct's size", "big :: struct { cells [134217728]vec4 }\n\nmain :: function() int {\n    return 0\n}\n", "E9915 main.pyco:1 `big`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // A vector one level by its shape too, as by its layout (R34's two derivations agree): s0 holds a `vec2`, s<n>
    // holds s<n-1>, so s<n> is n + 2 deep; s62 compiles at 64 and s63 is E9918 at 65, at its own line (64). Its shape
    // counted the vector as a scalar, so s63 was 64 by its shape and 65 by its layout, and the debug build's assert
    // stopped there.
    for (uint32_t trial = 0; trial < 2; trial++)
    {
        uint32_t last = bytecode::RECORD_DEPTH_MAXIMUM - 2 + trial;
        core::string_builder_t chain = {.bytes = {.allocator = context->allocator}};
        bool chained = core::append(&chain, core::text("s0 :: struct { at vec2 }\n"));
        for (uint32_t level = 1; level <= last && chained; level++)
        {
            chained = core::append_byte(&chain, 's') && core::append_unsigned(&chain, level) && core::append(&chain, core::text(" :: struct { held s")) &&
                      core::append_unsigned(&chain, level - 1) && core::append(&chain, core::text(" }\n"));
        }
        chained = chained && core::append(&chain, core::text("\nmain :: function() s")) && core::append_unsigned(&chain, last) && core::append(&chain, core::text(" {\n    return s")) &&
                  core::append_unsigned(&chain, last) && core::append(&chain, core::text("{}\n}\n")) && core::append_byte(&chain, '\0');
        PYCO_SCRIPT_REQUIRE(context, chained);
        const program_file_t chain_files[] = {{"main.pyco", chain.bytes.data}};
        compiled_program_t nested = {};
        compile_program(context->allocator, context->allocator, chain_files, 1, "main", &nested);
        char listing[64] = "";
        if (trial == 1)
        {
            snprintf(listing, sizeof listing, "E9918 main.pyco:%u `s%u`\n", last + 1, last);
        }
        PYCO_SCRIPT_CHECK(context, lists_as(context, &nested, listing, trial == 0 ? "structs 64 deep around a vector" : "structs past 64 deep around a vector"));
        destroy_program(&nested);
        core::destroy(&chain.bytes);
    }
}

void a_bit_cast_of_no_scalar_is_e0318(test::context_t *context)
{
    // AQ279: a `bit_cast` whose target or operand is no scalar is E0318, as its row and 03 say, of each kind: a vector
    // either way, a struct, a string, an array, a fixed array, a map, an optional and a result. An enum's is E0310, as
    // E0310's row names it, and so is every other deliberate conversion, `checked_convert[ivec2]` of a struct's among
    // them. Each was E0310 since 005/01.
    const program_case_t PROGRAMS[] = {
        _one("a vector's", "main :: function() int64 {\n    return bit_cast[int64](vec2(1.0))\n}\n", "E0318 main.pyco:2 `bit_cast[int64](vec2(1.0))`\n"),
        _one("to a vector", "main :: function() ivec2 {\n    return bit_cast[ivec2](int64(1))\n}\n", "E0318 main.pyco:2 `bit_cast[ivec2](int64(1))`\n"),
        _one("a struct's", "spot :: struct { x int }\n\nmain :: function() int {\n    return bit_cast[int](spot{})\n}\n", "E0318 main.pyco:4 `bit_cast[int](spot{})`\n"),
        _one("a string's", "main :: function() int {\n    return bit_cast[int](\"a\")\n}\n", "E0318 main.pyco:2 `bit_cast[int](\"a\")`\n"),
        _one("an array's", "main :: function() int64 {\n    return bit_cast[int64]([1, 2])\n}\n", "E0318 main.pyco:2 `bit_cast[int64]([1, 2])`\n"),
        _one("a fixed array's", "main :: function() int64 {\n    return bit_cast[int64]([2]int{})\n}\n", "E0318 main.pyco:2 `bit_cast[int64]([2]int{})`\n"),
        _one("a map's", "main :: function() int64 {\n    return bit_cast[int64]([1: 2])\n}\n", "E0318 main.pyco:2 `bit_cast[int64]([1: 2])`\n"),
        _one("to an optional", "main :: function() ?int {\n    return bit_cast[?int](1)\n}\n", "E0318 main.pyco:2 `bit_cast[?int](1)`\n"),
        _one("a result's", "failure :: enum { bad }\n\noutcome :: int or failure\n\nmain :: function() int {\n    return bit_cast[int](outcome{})\n}\n",
             "E0318 main.pyco:6 `bit_cast[int](outcome{})`\n"),
        _one("an enum's", "mode :: enum { off, on }\n\nmain :: function() int {\n    return bit_cast[int](mode.on)\n}\n", "E0310 main.pyco:4 `bit_cast[int](mode.on)`\n"),
        _one("checked_convert of a struct to a vector", "spot :: struct { x int }\n\nmain :: function() ?ivec2 {\n    return checked_convert[ivec2](spot{})\n}\n",
             "E0310 main.pyco:4 `checked_convert[ivec2](spot{})`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void quaternions_and_matrices_check_as_15_says(test::context_t *context)
{
    // 005/08-2: `quat` and the matrices in the checker. R3's one rule with no splat for either (E1504), a matrix's
    // columns each its own size (E0506), a `quat` or a matrix as a vector's argument E0310; U3's names (`q.r` E1503),
    // a `mat3`'s `c3` E1503 and a matrix's letter E0604; R6 and R7's table: `v * m` E0301 with its note, `%` on a
    // `quat` E0302, `f / q` and `q * vec4` E0301, `m *= v` and `q *= v` E0301 (AQ289), and R9's two of one row
    // type of one type; `min` on vectors alone (15). Then every form R3 and U6 accept, and constants folded through
    // the routine, compiling clean.
    const program_case_t PROGRAMS[] = {
        _one("a quat's splat", "main :: function() quat {\n    return quat(0.5)\n}\n", "E1504 main.pyco:2 `quat(0.5)`\n  note `quat` takes 4 components (no one value for all of them), or a `quat`; 1 is given\n"),
        _one("a matrix's splat", "main :: function() mat3 {\n    return mat3(2.0)\n}\n", "E1504 main.pyco:2 `mat3(2.0)`\n  note `mat3` takes 3 columns of `vec3`, or a matrix (no one value for all of them); 1 is given\n"),
        _one("a matrix of too few columns", "main :: function() mat3 {\n    return mat3(vec3(1.0), vec3(2.0))\n}\n", "E1504 main.pyco:2 `mat3(vec3(1.0), vec3(2.0))`\n  note `mat3` takes 3 columns of `vec3`, or a matrix (no one value for all of them); 2 are given\n"),
        _one("a matrix's column of another size", "main :: function() mat3 {\n    return mat3(vec3(1.0), vec4(2.0), vec3(1.0))\n}\n", "E0506 main.pyco:2 `vec4(2.0)`\n  note `mat3` takes `vec3` columns, not `vec4`\n"),
        _one("a quat as a vector's argument", "main :: function() vec4 {\n    q := quat{}\n    return vec4(q)\n}\n", "E0310 main.pyco:3 `q`\n  note a `quat` is no argument of a constructor; read its components as `q.xyzw`\n"),
        _one("a quat's color names", "main :: function() float {\n    q := quat{}\n    return q.r\n}\n", "E1503 main.pyco:3 `r`\n  note a `quat`'s components are `x y z w`: a quaternion is no color\n"),
        _one("a mat3's fourth column", "main :: function() vec3 {\n    m := mat3{}\n    return m.c3\n}\n", "E1503 main.pyco:3 `c3`\n  note a `mat3`'s columns are `c0`, `c1` and `c2`\n"),
        _one("a matrix's component letter", "main :: function() float {\n    m := mat3{}\n    return m.x\n}\n", "E0604 main.pyco:3 `x`\n  note a `mat3`'s columns are `c0`, `c1` and `c2`\n"),
        _one("v * m", "main :: function() vec3 {\n    m := mat3{}\n    return vec3(1.0) * m\n}\n", "E0301 main.pyco:3 `vec3(1.0) * m`\n  label main.pyco:3 `vec3(1.0)` this is `vec3`\n  label main.pyco:3 `m` this is `mat3`\n  note `v * m` has no meaning here: write `m * v`, or `math.transpose(m) * v` for the row vector's product\n"),
        _one("a quat's remainder", "main :: function() quat {\n    q := quat{}\n    return q % 2.0\n}\n", "E0302 main.pyco:3 `q % 2.0`\n"),
        _one("a scalar divided by a quat", "main :: function() quat {\n    q := quat{}\n    return 2.0 / q\n}\n", "E0301 main.pyco:3 `2.0 / q`\n  label main.pyco:3 `2.0` this is `float`\n  label main.pyco:3 `q` this is `quat`\n"),
        _one("a quat times a vec4", "main :: function() vec4 {\n    q := quat{}\n    return q * vec4(1.0)\n}\n", "E0301 main.pyco:3 `q * vec4(1.0)`\n  label main.pyco:3 `q` this is `quat`\n  label main.pyco:3 `vec4(1.0)` this is `vec4`\n"),
        _one("m *= v (AQ289)", "main :: function() mat3 {\n    m := mat3{}\n    m *= vec3(1.0)\n    return m\n}\n", "E0301 main.pyco:3 `m *= vec3(1.0)`\n  label main.pyco:3 `m` this is `mat3`\n  label main.pyco:3 `vec3(1.0)` this is `vec3`\n"),
        _one("q *= v (AQ289)", "main :: function() quat {\n    q := quat{}\n    q *= vec3(1.0)\n    return q\n}\n", "E0301 main.pyco:3 `q *= vec3(1.0)`\n  label main.pyco:3 `q` this is `quat`\n  label main.pyco:3 `vec3(1.0)` this is `vec3`\n"),
        _one("a distinct quat times a quat (R9)", "rotation :: distinct quat\n\nmain :: function() rotation {\n    r := rotation(quat{})\n    return r * quat{}\n}\n", "E0301 main.pyco:5 `r * quat{}`\n  label main.pyco:5 `r` this is `rotation`\n  label main.pyco:5 `quat{}` this is `quat`\n"),
        _one("min of matrices (15: vectors alone)", "main :: function() mat3 {\n    return min(mat3{}, mat3{})\n}\n", "E0506 main.pyco:2 `mat3{}`\n"),
        _one("every form R3 and U6 accept, and constants folded", "TURN :: quat(0.0, 0.0, 1.0, 0.0)\nTWICE :: TURN * TURN\nMOVED :: mat4{} * vec4(1.0, 2.0, 3.0, 1.0)\nSMALL :: mat3(mat4{})\n\nposition :: distinct vec3\n\nmain :: function() (quat, quat, vec4, mat3, mat4, position, float) {\n    axis := vec3(0.0, 0.0, 1.0)\n    made := quat(axis, 0.0)\n    four := quat(vec4(1.0))\n    big := mat4(mat3{})\n    p := position(vec3(1.0))\n    moved := mat3{} * p\n    return made * four, TWICE, MOVED, SMALL, big, moved, -TURN.z\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
