// tests/ir/vector_tests.cpp - vectors in the IR (plans/005-data 08): each operation of 15 and its lowering run by the
// interpreter, at O0 and optimized alike, its results read as scalars: constructors (components, a splat, a
// conversion), components as fields, swizzles read and written of either component, the operators with vectors and
// scalars, compound assignment, `min`, `max`, `clamp` and `abs`, `==` by IEEE, a vector in a struct, an array and a
// fixed array, and integer traps in component order.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

namespace
{
    struct _vector_row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
} // namespace

void vectors_run_as_15_says(test::context_t *context)
{
    static const _vector_row_t ROWS[] = {
        {"components and a splat", "main :: function() (float, float, float, int) {\n    v := vec3(1.0, 2.0, 3.0)\n    s := vec2(4.5)\n    i := ivec2(7)\n    return v.x + v.y, v.z, s.y, i.x + i.y\n}\n", "returned 3.0, 3.0, 4.5, 14"},
        {"a vector from smaller ones", "main :: function() (float, float) {\n    xy := vec2(1.0, 2.0)\n    v := vec4(xy, 3.0, xy.y)\n    return v.z, v.w\n}\n", "returned 3.0, 2.0"},
        {"a conversion each way", "main :: function() (int, float) {\n    v := vec2(2.75, -1.5)\n    i := ivec2(v)\n    back := vec2(ivec2(3, 4))\n    return i.x + i.y, back.y\n}\n", "returned 1, 4.0"},
        {"the operators", "main :: function() (float, float, float, int) {\n    a := vec3(1.0, 2.0, 3.0)\n    b := vec3(4.0, 5.0, 6.0)\n    c := a + b * 2.0 - a / 2.0\n    d := 2.0 / a\n    i := ivec3(7, 8, 9) % 4\n    return c.x, c.z, d.x, i.x + i.y + i.z\n}\n",
         "returned 8.5, 13.5, 2.0, 4"},
        {"compound assignment", "main :: function() (float, int) {\n    v := vec2(1.0, 2.0)\n    v += vec2(1.0, 1.0)\n    v *= 3.0\n    i := ivec2(10, 20)\n    i -= ivec2(1, 2)\n    i /= 3\n    return v.x + v.y, i.x + i.y\n}\n", "returned 15.0, 9"},
        {"a component written", "main :: function() float {\n    v := vec3(1.0, 2.0, 3.0)\n    v.y = 5.0\n    v.z += 1.0\n    return v.x + v.y + v.z\n}\n", "returned 10.0"},
        {"swizzles read and written", "main :: function() (float, float, float) {\n    v := vec4(1.0, 2.0, 3.0, 4.0)\n    w := v.wzy\n    v.xz = vec2(9.0, 8.0)\n    v.yw += vec2(10.0, 20.0)\n    return w.x + w.y * 10.0, v.x + v.z, v.y + v.w\n}\n", "returned 34.0, 17.0, 36.0"},
        {"integer swizzles read and written (AQ277)", "main :: function() (int, int, int) {\n    cell := ivec3(-1, 2, 3)\n    back := cell.yx\n    cell.zy = ivec2(7, 8)\n    cell.xz += ivec2(10, 20)\n    wide := back.xyyx\n    return back.x * 10 + back.y, cell.x + cell.y + cell.z, wide.z * 100 + wide.w\n}\n", "returned 19, 44, -98"},
        {"an optional of a vector (AQ278)", "spot :: struct { at ?vec2 }\n\nfind :: function(x float) ?vec2 {\n    if x > 0.0 {\n        return vec2(x, 1.0)\n    }\n    return none\n}\n\nmain :: function() (float, float, float, bool) {\n    a := find(2.0) ?? vec2(-1.0)\n    b := find(-1.0) ?? vec2(-1.0)\n    c := 0.0\n    if v := find(3.0) {\n        c = v.x\n    }\n    s := spot{}\n    return a.x + a.y, b.x, c, s.at == none\n}\n", "returned 3.0, -1.0, 3.0, true"},
        // R17 (Q4): no multiply and add fused on any preset. With a = 1 + 2^-12 and c = 1 + 2^-11 the exact a * a is
        // 1 + 2^-11 + 2^-24, which float32 rounds to c, so `a * a - c` is 0 by separate operations and 2^-24 fused; run
        // through a function and folded as a constant. MSVC's flag is unproven (cmake/pyco_script_flags.cmake), and
        // this is its proof.
        {"no multiply and add fused (R17)", "fused :: function(a vec2, c vec2) vec2 {\n    return a * a - c\n}\n\nA :: vec2(1.000244140625, 2.0)\nC :: vec2(1.00048828125, 4.0)\nFOLDED :: A * A - C\n\nmain :: function() (float, float, float, float) {\n    r := fused(A, C)\n    return r.x, r.y, FOLDED.x, FOLDED.y\n}\n", "returned 0.0, 0.0, 0.0, 0.0"},
        {"unary minus and abs", "main :: function() (float, int) {\n    v := -vec2(1.5, -2.5)\n    a := abs(v)\n    i := abs(ivec2(-3, 4))\n    return a.x + a.y, i.x + i.y\n}\n", "returned 4.0, 7"},
        {"min, max and clamp", "main :: function() (float, float, int) {\n    v := vec3(-1.0, 0.5, 2.0)\n    c := clamp(v, 0.0, 1.0)\n    m := min(v, vec3(0.0, 0.0, 0.0))\n    i := max(ivec2(1, 5), 3)\n    return c.x + c.y + c.z, m.x, i.x + i.y\n}\n", "returned 1.5, -1.0, 8"},
        {"`==` by IEEE", "main :: function() (bool, bool, bool, bool) {\n    zero := vec2(0.0, 1.0)\n    negative := vec2(-0.0, 1.0)\n    empty := 0.0\n    nan := vec2(empty / empty, 1.0)\n    return zero == negative, nan == nan, nan != nan, ivec2(1, 2) != ivec2(1, 3)\n}\n",
         "returned true, false, true, true"},
        {"a vector in a struct and an array", "particle :: struct { position vec3, velocity vec3 }\n\nmain :: function() float {\n    items := [particle { .position = vec3(0.0, 0.0, 0.0), .velocity = vec3(1.0, 2.0, 3.0) }]\n    for &mutable p in items {\n        p.position += p.velocity * 2.0\n    }\n    items[0].position.y += 1.0\n    return items[0].position.x + items[0].position.y + items[0].position.z\n}\n",
         "returned 13.0"},
        {"a fixed array of vectors", "main :: function() float {\n    corners := [2]vec2{}\n    corners[1] = vec2(3.0, 4.0)\n    corners[1] += vec2(1.0, 1.0)\n    return corners[0].x + corners[1].x + corners[1].y\n}\n", "returned 9.0"},
        {"a literal by name and the default", "main :: function() (float, float) {\n    v := vec3 { .y = 2.0 }\n    z := vec3{}\n    return v.x + v.y + v.z, z.z\n}\n", "returned 2.0, 0.0"},
        {"an integer trap in component order", "main :: function() int {\n    big := ivec2(1, 2147483647)\n    sum := big + ivec2(1, 1)\n    return sum.x\n}\n", "trapped with integer_overflow at 3:16"},
        // Q4: two components trap, the first one's trap is the row's (division_by_zero, never the second's overflow).
        {"the first of two components' traps (Q4)", "main :: function() int {\n    d := ivec2(0, -1)\n    q := ivec2(1, -2147483648) / d\n    return q.x\n}\n", "trapped with division_by_zero at 3:32"},
        // AQ281, 04's order: `v` is read before the call that changes it, though the argument between is a name; the
        // scalar's twin, `max`'s two, and an `ivec3` with a scalar bound alike.
        {"a later argument's call changes an earlier one's variable (AQ281)", "bump :: function(&mutable value vec2) vec2 {\n    value = vec2(100.0, 100.0)\n    return vec2(8.0, 8.0)\n}\n\nnudge :: function(&mutable value float) float {\n    value = 100.0\n    return 8.0\n}\n\nlift :: function(&mutable value ivec3) ivec3 {\n    value = ivec3(100)\n    return ivec3(8)\n}\n\nmain :: function() (float, float, float, float, int) {\n    v := vec2(1.0, 5.0)\n    low := vec2(2.0, 2.0)\n    r := clamp(v, low, bump(&mutable v))\n    s := 1.0\n    t := clamp(s, 2.0, nudge(&mutable s))\n    w := vec2(1.0, 5.0)\n    m := max(w, bump(&mutable w))\n    i := ivec3(1, 5, 9)\n    j := clamp(i, 2, lift(&mutable i))\n    return r.x, r.y, t, m.y, j.x * 100 + j.y * 10 + j.z\n}\n", "returned 2.0, 5.0, 2.0, 8.0, 258"},
        {"a quaternion's literal, default and components (08-2)", "main :: function() (float, float, float, float, float) {\n    q := quat { .x = 0.5 }\n    d := quat{}\n    made := quat(vec3(1.0, 2.0, 3.0), 4.0)\n    return q.x, q.w, d.w, q.y, made.z + made.w\n}\n", "returned 0.5, 1.0, 1.0, 0.0, 7.0"},
        {"the Hamilton product and a rotation (15, 08-2)", "main :: function() (float, float, float, float, float, float) {\n    turn := quat(0.0, 0.0, 1.0, 0.0)\n    v := turn * vec3(1.0, 0.0, 0.0)\n    twice := turn * turn\n    return v.x, v.y, twice.z, twice.w, (turn + turn).z, (turn * 2.0).z\n}\n", "returned -1.0, 0.0, 0.0, -1.0, 2.0, 2.0"},
        {"matrices: columns, the identity, products and the resize (15, U6, 08-2)", "main :: function() (float, float, float, float, float, float, float) {\n    moved := mat4{} * vec4(1.0, 2.0, 3.0, 1.0)\n    scale := mat3 { .c0 = vec3(2.0, 0.0, 0.0) }\n    v := scale * vec3(1.0, 1.0, 1.0)\n    both := scale * scale\n    small := mat3(mat4{})\n    big := mat4(scale)\n    return moved.z, v.x, v.y, both.c0.x, small.c2.z, big.c3.w, big.c0.w\n}\n", "returned 3.0, 2.0, 1.0, 4.0, 1.0, 1.0, 0.0"},
        {"a quaternion's and a matrix's own operand and column writes (Q7, 08-2)", "main :: function() (float, float, float) {\n    m := mat3 { .c0 = vec3(2.0, 0.0, 0.0) }\n    m = m * m\n    m.c1 = m * m.c1\n    q := quat(0.0, 0.0, 1.0, 0.0)\n    q = q * q\n    m.c2.z += 1.0\n    return m.c0.x, q.w, m.c2.z\n}\n", "returned 4.0, -1.0, 2.0"},
        // AQ294: a construction read through a selector before it is held, its type the construction's and not the
        // selector's: a vector's component and swizzle, a conversion's, a `quat`'s and a matrix's column.
        {"a construction read through a selector (AQ294)", "main :: function() (float, float, int, float, float, float) {\n    a := vec4(1.0, 2.0, 3.0, 4.0)\n    xy := vec2(5.0, 6.0)\n    q := quat(0.0, 0.0, 1.0, 0.5)\n"
                                                           "    m := mat3 { .c1 = vec3(7.0, 8.0, 9.0) }\n    return vec4(a).w, vec3(xy, 3.0).z, ivec2(vec2(2.5, -1.5)).y, quat(q).w, mat3(m).c1.y, vec4(a).zy.x\n}\n",
         "returned 4.0, 3.0, -1, 0.5, 8.0, 3.0"},
        // R4 (08-2): each place a value is made with no constructor written, by 06's table: a struct field without a
        // default, a fixed array's fill (`fixed_fill`), an enum's first case's payload, a result's `ok` of `T{}`, a
        // distinct type's `T{}`; each the identity, its diagonal 1 and the rest 0.
        {"R4: every default of a quat and a matrix the identity (06's table, 08-2)", "failure :: enum { bad }\n\nspot :: struct { turn quat, frame mat3 }\n\nwrap :: enum { held(turn quat, frame mat4), empty }\n\noutcome :: quat or failure\n\nspin :: distinct quat\n\nmain :: function() (float, float, float, float, float, float, float, float) {\n    s := spot{}\n    corners := [4]quat{}\n    frames := [2]mat4{}\n    w := wrap{}\n    held := match w {\n        .held(turn, frame) => turn.w + frame.c3.w\n        .empty => -1.0\n    }\n    o := outcome{}\n    ok := match o {\n        .ok(turn) => turn.w\n        .failed(_) => -1.0\n    }\n    d := quat(spin{})\n    return s.turn.w, s.frame.c1.y, corners[3].w, frames[1].c2.z, held, ok, d.w, s.frame.c0.y\n}\n", "returned 1.0, 1.0, 1.0, 1.0, 2.0, 1.0, 1.0, 0.0"},
        // R17 with 08-2's products: `m * v`'s first component is `A * A + -C * 1.0 + 0.0 * 0.0`, 0 by separate
        // operations and 2^-24 fused, run through a function and folded as a constant.
        {"no multiply and add fused in m * v (R17, 08-2)", "transform :: function(m mat3, v vec3) vec3 {\n    return m * v\n}\n\nA :: 1.000244140625\nC :: 1.00048828125\nM :: mat3(vec3(A, 0.0, 0.0), vec3(-C, 0.0, 0.0), vec3(0.0))\nV :: vec3(A, 1.0, 0.0)\nFOLDED :: M * V\n\nmain :: function() (float, float) {\n    r := transform(M, V)\n    return r.x, FOLDED.x\n}\n", "returned 0.0, 0.0"},
        // Q7, R11: a destination that is its own source, read whole before it is written.
        {"a vector its own swizzle's source (R11)", "main :: function() (float, float, int) {\n    v := vec3(1.0, 2.0, 3.0)\n    v = v.zyx\n    w := ivec2(5, 7)\n    w = w.yx\n    w.yx = w\n    return v.x, v.z, w.x * 10 + w.y\n}\n", "returned 3.0, 1.0, 57"},
        {"division by zero in a component", "main :: function() int {\n    d := ivec2(4, 0)\n    q := ivec2(8, 8) / d\n    return q.x\n}\n", "trapped with division_by_zero at 3:22"},
        // AQ420, AQ82: a declaration's slot is no call's among a `math` call's or a vector built-in's arguments: a
        // constructed vec3 given to `math.translation`, a mat4 declared, built its floats into the mat4's slot, a store
        // the verifier refused; so did one inside `math.transpose`, and one assigned to a `?mat4`, whose payload field
        // is the place built into (the auditor's forms 1, 17 and 18); a `min` of constructed vectors, of one type, was
        // misbuilt silently alike.
        {"a math call's constructed argument never takes its declaration's slot (AQ420)",
         "import math\n\nmain :: function() (float, float, float, float) {\n    s := 2.0\n    v := vec3(1.0, s, 3.0)\n    mt := math.translation(vec3(v.x, v.y, s))\n    c := min(vec2(s, 1.0), vec2(1.0, s))\n"
         "    t := math.transpose(math.translation(vec3(s, 3.0, 4.0)))\n    maybe := ?mat4{}\n    maybe = math.translation(vec3(s, 1.0, 4.0))\n    return mt.c3.y, c.y, t.c0.w, (maybe ?? math.scaling(vec3(s, s, s))).c3.x\n}\n",
         "returned 2.0, 1.0, 2.0, 2.0"},
        // And a `match` expression's arms and a fallback, each built into the local it defines (the auditor's forms 21
        // and 23).
        {"a math call's constructed argument in a match's arm and a fallback (AQ420)",
         "import math\n\nstep :: enum { move, grow }\n\nmain :: function() (float, float) {\n    s := 2.0\n    k := step.move\n    m := match k {\n        .move => math.translation(vec3(s, 1.0, 4.0))\n"
         "        .grow => math.scaling(vec3(s, 3.0, 4.0))\n    }\n    maybe := ?mat4{}\n    held := maybe ?? math.translation(vec3(s, 1.0, 4.0))\n    return m.c3.x, held.c3.z\n}\n",
         "returned 2.0, 4.0"},
        // AQ687: two constants and three before a value of each family, a named one, `math.PI` and a division among
        // them, folded into one the chain starts with, in a generic's instance too.
        {"a chain's constants before a vector, a quat and a matrix (AQ687)",
         "import math\n\nSCALE :: 2.0\nSTEP :: 3\n\nlift :: function[Z](_z Z, v vec3) vec3 {\n    return 2.0 * SCALE * v\n}\n\n"
         "main :: function() (float, float, float, int, int, float, float, float, float, float, float, float) {\n    v := vec3(1.0, 2.0, 4.0)\n    cell := ivec2(1, 2)\n    turn := quat(0.0, 0.5, 0.0, 1.0)\n"
         "    small := mat3(vec3(1.0, 2.0, 3.0), vec3(4.0, 5.0, 6.0), vec3(7.0, 8.0, 9.0))\n"
         "    large := mat4(vec4(1.0, 2.0, 3.0, 4.0), vec4(5.0, 6.0, 7.0, 8.0), vec4(9.0, 10.0, 11.0, 12.0), vec4(13.0, 14.0, 15.0, 16.0))\n    a := 2.0 * math.PI * v\n    b := SCALE * 3.0 * 0.5 * v\n"
         "    c := 6.0 / 2.0 / v\n    d := 7 / 2 * cell\n    e := 2 * STEP * 5 * cell\n    f := 6.0 / SCALE * turn\n    g := 2.0 * 3.0 / 4.0 * turn\n    h := SCALE * 3.0 * small\n"
         "    i := math.PI * 2.0 / math.PI * small\n    j := 3.0 * 0.5 * large\n    k := SCALE * 2.0 * 0.5 * large\n"
         "    return a.x, b.x + b.y * 10.0 + b.z * 100.0, c.x + c.y + c.z, d.x * 10 + d.y, e.x + e.y, f.y + f.w, g.y + g.w, h.c0.y + h.c2.z, i.c1.x + i.c2.y, j.c0.w + j.c3.x, k.c3.w, lift(1, v).z\n}\n",
         "returned 6.2831855, 1263.0, 5.25, 36, 90, 4.5, 2.25, 66.0, 24.0, 25.5, 32.0, 16.0"},
    };
    for (const _vector_row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void a_vectors_text_takes_no_specifier(test::context_t *context)
{
    // R14 below the checker: a format specifier on a vector is E1003 (U5), and the IR verifier holds it too. `"{v}"`
    // of a `vec2` verifies as built; its text write given a precision of 2 fails, naming the specifier's rule.
    static const char RULE[] = "a text write's specifier is not canonical, or has a part its value does not suit";
    for (uint32_t trial = 0; trial < 2; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, "main :: function() string {\n    v := vec2(1.5, 2.0)\n    return \"{v}\"\n}\n", &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count > 0);
        ir::function_t *main = &built.ir.functions.data[built.ir.functions.count - 1];
        bool changed = trial == 0;
        for (uint32_t index = 0; index < main->instructions.count && trial == 1; index++)
        {
            ir::instruction_t &row = main->instructions.data[index];
            if (row.opcode == ir::opcode_t::string_text)
            {
                row.specifier = ir::pack_specifier({.zero_pad = false, .has_width = false, .has_precision = true, .letter = core::specifier_letter_t::none, .width = 0, .precision = 2, .padding_end = 0, .precision_end = 0});
                changed = true;
            }
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify(&built.ir, built.ir.functions.count - 1, &message);
        uint32_t at = 0;
        bool held = changed && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(RULE), &at));
        if (!held)
        {
            printf("a vector's text, %s: changed %d, verified %u: %.*s\n", trial == 0 ? "as built" : "with a precision", changed ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}
