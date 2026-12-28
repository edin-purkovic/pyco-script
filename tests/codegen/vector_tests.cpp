// tests/codegen/vector_tests.cpp - vectors on bytecode (plans/005-data 08): the IR suite's vector programs
// (tests/ir/vector_tests.cpp) generated and run three ways, the IR interpreter, the evaluator and the VM, at O0 and
// optimized, every result and trap alike: each row of R23 as codegen emits it, verified by R12's rules.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

namespace
{
    struct _vector_program_t
    {
        const char *name;
        const char *text;
    };
} // namespace

void vector_programs_run_alike(test::context_t *context)
{
    static const _vector_program_t PROGRAMS[] = {
        {"components and a splat", "main :: function() (float, float, float, int) {\n    v := vec3(1.0, 2.0, 3.0)\n    s := vec2(4.5)\n    i := ivec2(7)\n    return v.x + v.y, v.z, s.y, i.x + i.y\n}\n"},
        {"a vector from smaller ones", "main :: function() (float, float) {\n    xy := vec2(1.0, 2.0)\n    v := vec4(xy, 3.0, xy.y)\n    return v.z, v.w\n}\n"},
        {"a conversion each way", "main :: function() (int, float) {\n    v := vec2(2.75, -1.5)\n    i := ivec2(v)\n    back := vec2(ivec2(3, 4))\n    return i.x + i.y, back.y\n}\n"},
        {"compound assignment", "main :: function() (float, int) {\n    v := vec2(1.0, 2.0)\n    v += vec2(1.0, 1.0)\n    v *= 3.0\n    i := ivec2(10, 20)\n    i -= ivec2(1, 2)\n    i /= 3\n    return v.x + v.y, i.x + i.y\n}\n"},
        {"a component written", "main :: function() float {\n    v := vec3(1.0, 2.0, 3.0)\n    v.y = 5.0\n    v.z += 1.0\n    return v.x + v.y + v.z\n}\n"},
        {"swizzles read and written", "main :: function() (float, float, float) {\n    v := vec4(1.0, 2.0, 3.0, 4.0)\n    w := v.wzy\n    v.xz = vec2(9.0, 8.0)\n    v.yw += vec2(10.0, 20.0)\n    return w.x + w.y * 10.0, v.x + v.z, v.y + v.w\n}\n"},
        {"integer swizzles read and written (AQ277)", "main :: function() (int, int, int) {\n    cell := ivec3(-1, 2, 3)\n    back := cell.yx\n    cell.zy = ivec2(7, 8)\n    cell.xz += ivec2(10, 20)\n    wide := back.xyyx\n    return back.x * 10 + back.y, cell.x + cell.y + cell.z, wide.z * 100 + wide.w\n}\n"},
        {"an optional of a vector (AQ278)", "spot :: struct { at ?vec2 }\n\nfind :: function(x float) ?vec2 {\n    if x > 0.0 {\n        return vec2(x, 1.0)\n    }\n    return none\n}\n\nmain :: function() (float, float, float, bool) {\n    a := find(2.0) ?? vec2(-1.0)\n    b := find(-1.0) ?? vec2(-1.0)\n    c := 0.0\n    if v := find(3.0) {\n        c = v.x\n    }\n    s := spot{}\n    return a.x + a.y, b.x, c, s.at == none\n}\n"},
        {"no multiply and add fused (R17)", "fused :: function(a vec2, c vec2) vec2 {\n    return a * a - c\n}\n\nA :: vec2(1.000244140625, 2.0)\nC :: vec2(1.00048828125, 4.0)\nFOLDED :: A * A - C\n\nmain :: function() (float, float, float, float) {\n    r := fused(A, C)\n    return r.x, r.y, FOLDED.x, FOLDED.y\n}\n"},
        {"unary minus and abs", "main :: function() (float, int) {\n    v := -vec2(1.5, -2.5)\n    a := abs(v)\n    i := abs(ivec2(-3, 4))\n    return a.x + a.y, i.x + i.y\n}\n"},
        {"min, max and clamp", "main :: function() (float, float, int) {\n    v := vec3(-1.0, 0.5, 2.0)\n    c := clamp(v, 0.0, 1.0)\n    m := min(v, vec3(0.0, 0.0, 0.0))\n    i := max(ivec2(1, 5), 3)\n    return c.x + c.y + c.z, m.x, i.x + i.y\n}\n"},
        {"a fixed array of vectors", "main :: function() float {\n    corners := [2]vec2{}\n    corners[1] = vec2(3.0, 4.0)\n    corners[1] += vec2(1.0, 1.0)\n    return corners[0].x + corners[1].x + corners[1].y\n}\n"},
        {"a literal by name and the default", "main :: function() (float, float) {\n    v := vec3 { .y = 2.0 }\n    z := vec3{}\n    return v.x + v.y + v.z, z.z\n}\n"},
        {"an integer trap in component order", "main :: function() int {\n    big := ivec2(1, 2147483647)\n    sum := big + ivec2(1, 1)\n    return sum.x\n}\n"},
        {"the first of two components' traps (Q4)", "main :: function() int {\n    d := ivec2(0, -1)\n    q := ivec2(1, -2147483648) / d\n    return q.x\n}\n"},
        {"a later argument's call changes an earlier one's variable (AQ281)", "bump :: function(&mutable value vec2) vec2 {\n    value = vec2(100.0, 100.0)\n    return vec2(8.0, 8.0)\n}\n\nnudge :: function(&mutable value float) float {\n    value = 100.0\n    return 8.0\n}\n\nlift :: function(&mutable value ivec3) ivec3 {\n    value = ivec3(100)\n    return ivec3(8)\n}\n\nmain :: function() (float, float, float, float, int) {\n    v := vec2(1.0, 5.0)\n    low := vec2(2.0, 2.0)\n    r := clamp(v, low, bump(&mutable v))\n    s := 1.0\n    t := clamp(s, 2.0, nudge(&mutable s))\n    w := vec2(1.0, 5.0)\n    m := max(w, bump(&mutable w))\n    i := ivec3(1, 5, 9)\n    j := clamp(i, 2, lift(&mutable i))\n    return r.x, r.y, t, m.y, j.x * 100 + j.y * 10 + j.z\n}\n"},
        {"a quaternion's literal, default and components (08-2)", "main :: function() (float, float, float, float, float) {\n    q := quat { .x = 0.5 }\n    d := quat{}\n    made := quat(vec3(1.0, 2.0, 3.0), 4.0)\n    return q.x, q.w, d.w, q.y, made.z + made.w\n}\n"},
        {"the Hamilton product and a rotation (15, 08-2)", "main :: function() (float, float, float, float, float, float) {\n    turn := quat(0.0, 0.0, 1.0, 0.0)\n    v := turn * vec3(1.0, 0.0, 0.0)\n    twice := turn * turn\n    return v.x, v.y, twice.z, twice.w, (turn + turn).z, (turn * 2.0).z\n}\n"},
        {"matrices: columns, the identity, products and the resize (15, U6, 08-2)", "main :: function() (float, float, float, float, float, float, float) {\n    moved := mat4{} * vec4(1.0, 2.0, 3.0, 1.0)\n    scale := mat3 { .c0 = vec3(2.0, 0.0, 0.0) }\n    v := scale * vec3(1.0, 1.0, 1.0)\n    both := scale * scale\n    small := mat3(mat4{})\n    big := mat4(scale)\n    return moved.z, v.x, v.y, both.c0.x, small.c2.z, big.c3.w, big.c0.w\n}\n"},
        {"a quaternion's and a matrix's own operand and column writes (Q7, 08-2)", "main :: function() (float, float, float) {\n    m := mat3 { .c0 = vec3(2.0, 0.0, 0.0) }\n    m = m * m\n    m.c1 = m * m.c1\n    q := quat(0.0, 0.0, 1.0, 0.0)\n    q = q * q\n    m.c2.z += 1.0\n    return m.c0.x, q.w, m.c2.z\n}\n"},
        {"R4: every default of a quat and a matrix the identity (06's table, 08-2)", "failure :: enum { bad }\n\nspot :: struct { turn quat, frame mat3 }\n\nwrap :: enum { held(turn quat, frame mat4), empty }\n\noutcome :: quat or failure\n\nspin :: distinct quat\n\nmain :: function() (float, float, float, float, float, float, float, float) {\n    s := spot{}\n    corners := [4]quat{}\n    frames := [2]mat4{}\n    w := wrap{}\n    held := match w {\n        .held(turn, frame) => turn.w + frame.c3.w\n        .empty => -1.0\n    }\n    o := outcome{}\n    ok := match o {\n        .ok(turn) => turn.w\n        .failed(_) => -1.0\n    }\n    d := quat(spin{})\n    return s.turn.w, s.frame.c1.y, corners[3].w, frames[1].c2.z, held, ok, d.w, s.frame.c0.y\n}\n"},
        {"no multiply and add fused in m * v (R17, 08-2)", "transform :: function(m mat3, v vec3) vec3 {\n    return m * v\n}\n\nA :: 1.000244140625\nC :: 1.00048828125\nM :: mat3(vec3(A, 0.0, 0.0), vec3(-C, 0.0, 0.0), vec3(0.0))\nV :: vec3(A, 1.0, 0.0)\nFOLDED :: M * V\n\nmain :: function() (float, float) {\n    r := transform(M, V)\n    return r.x, FOLDED.x\n}\n"},
        {"a vector its own swizzle's source (R11)", "main :: function() (float, float, int) {\n    v := vec3(1.0, 2.0, 3.0)\n    v = v.zyx\n    w := ivec2(5, 7)\n    w = w.yx\n    w.yx = w\n    return v.x, v.z, w.x * 10 + w.y\n}\n"},
        {"division by zero in a component", "main :: function() int {\n    d := ivec2(4, 0)\n    q := ivec2(8, 8) / d\n    return q.x\n}\n"},
        {"the operators",
         "main :: function() (float, float, float, int) {\n    a := vec3(1.0, 2.0, 3.0)\n    b := vec3(4.0, 5.0, 6.0)\n    c := a + b * 2.0 - a / 2.0\n    d := 2.0 / a\n    i := ivec3(7, 8, 9) % 4\n    return c.x, c.z, d.x, i.x + i.y + i.z\n}\n"},
        {"`==` by IEEE",
         "main :: function() (bool, bool, bool, bool) {\n    zero := vec2(0.0, 1.0)\n    negative := vec2(-0.0, 1.0)\n    empty := 0.0\n    nan := vec2(empty / empty, 1.0)\n    return zero == negative, nan == nan, nan != nan, ivec2(1, 2) != ivec2(1, 3)\n}\n"},
        {"a vector in a struct and an array",
         "particle :: struct { position vec3, velocity vec3 }\n\nmain :: function() float {\n    items := [particle { .position = vec3(0.0, 0.0, 0.0), .velocity = vec3(1.0, 2.0, 3.0) }]\n    for &mutable p in items {\n        p.position += p.velocity * 2.0\n    }\n    items[0].position.y += 1.0\n    return items[0].position.x + items[0].position.y + items[0].position.z\n}\n"},
    };
    for (const _vector_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}

void vector_constants_read_in_place_run_alike(test::context_t *context)
{
    // AQ286: a vector constant read in place, at the optimized level a host gets (its plain forms given), as a copy's
    // source, each operand of a row, R23's splat, a map's key and an array method's argument; each program's one
    // vector constant its last, so a read past its place meets no neighbour's bytes. Each reads it by
    // `constant_address`, so the in-place read is what runs.
    static const _vector_program_t PROGRAMS[] = {
        {"a vec2 by value", "take :: function(v vec2) float {\n    return v.x + v.y * 10.0\n}\n\nmain :: function() float {\n    return take(vec2(1.5, 2.5))\n}\n"},
        {"a vec3 by value", "take :: function(v vec3) float {\n    return v.x + v.y * 10.0 + v.z * 100.0\n}\n\nmain :: function() float {\n    return take(vec3(1.5, 2.5, 3.5))\n}\n"},
        {"a vec4 by value", "take :: function(v vec4) float {\n    return v.x + v.y * 10.0 + v.z * 100.0 + v.w * 1000.0\n}\n\nmain :: function() float {\n    return take(vec4(1.5, 2.5, 3.5, 4.5))\n}\n"},
        {"an ivec3 by value", "take :: function(v ivec3) int {\n    return v.x + v.y * 10 + v.z * 100\n}\n\nmain :: function() int {\n    return take(ivec3(1, 2, 3))\n}\n"},
        {"a vec3 a row's second operand", "shift :: function(a vec3) vec3 {\n    return a + vec3(1.0, 2.0, 3.0)\n}\n\nmain :: function() (float, float, float) {\n    x := 0.5\n    r := shift(vec3(x, x, x))\n    return r.x, r.y, r.z\n}\n"},
        {"a vec4 a row's first operand", "shift :: function(a vec4) vec4 {\n    return vec4(1.0, 2.0, 3.0, 4.0) - a\n}\n\nmain :: function() (float, float) {\n    x := 0.5\n    r := shift(vec4(x, x, x, x))\n    return r.x, r.w\n}\n"},
        {"an ivec3 a row's either operand", "scale :: function(a ivec3) ivec3 {\n    return a * ivec3(2, 3, 4) + ivec3(2, 3, 4) % a\n}\n\nmain :: function() (int, int, int) {\n    x := 3\n    r := scale(ivec3(x, x, x))\n    return r.x, r.y, r.z\n}\n"},
        {"a vec2 a clamp's bounds", "bound :: function(a vec2) vec2 {\n    return clamp(a, vec2(-1.0, -2.0), vec2(1.0, 2.0))\n}\n\nmain :: function() (float, float) {\n    x := 5.0\n    r := bound(vec2(x, -x))\n    return r.x, r.y\n}\n"},
        {"a vec3 splat in min", "low :: function(a vec3) vec3 {\n    return min(a, 0.5)\n}\n\nmain :: function() (float, float, float) {\n    x := 0.25\n    r := low(vec3(x, 2.0 * x + 1.0, x))\n    return r.x, r.y, r.z\n}\n"},
        {"a vec4 splat in max", "high :: function(a vec4) vec4 {\n    return max(a, 0.5)\n}\n\nmain :: function() (float, float) {\n    x := 0.25\n    r := high(vec4(x, 4.0 * x, x, x))\n    return r.x, r.y\n}\n"},
        {"an ivec3 splat in clamp", "bound :: function(a ivec3) ivec3 {\n    return clamp(a, -1, 1)\n}\n\nmain :: function() (int, int, int) {\n    x := 5\n    r := bound(ivec3(x, -x, 0))\n    return r.x, r.y, r.z\n}\n"},
        {"an ivec3 a map's key", "main :: function() (int, int) {\n    seen := [ivec3: int]{}\n    x := 4\n    seen[ivec3(x, 1, 2)] = 3\n    return seen[ivec3(4, 1, 2)] ?? 7, seen.length()\n}\n"},
        {"a vec3 an array method's argument", "main :: function() (float, int) {\n    items := []vec3{}\n    items.push(vec3(1.5, 2.5, 3.5))\n    return items[0].y + items[0].z, items.length()\n}\n"},
    };
    for (const _vector_program_t &program : PROGRAMS)
    {
        uint32_t reads = opcodes_in(context, program.text, true, bytecode::opcode_t::constant_address);
        if (reads == 0)
        {
            printf("%s: no constant read in place\n", program.name);
        }
        PYCO_SCRIPT_CHECK(context, reads > 0);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}

void constructions_read_through_a_selector_run_alike(test::context_t *context)
{
    // AQ294: a construction read through a selector, an index or a swizzle before it is held, its type the
    // construction's and not the selector's, on the three engines at both levels: each form of the sweep's table.
    static const _vector_program_t PROGRAMS[] = {
        {"a vector from scalars and smaller vectors", "main :: function() (float, float, float) {\n    x := 1.5\n    xy := vec2(x, 2.5)\n    return vec4(x, x, x, 4.0).w, vec3(xy, 3.5).z, vec4(xy, xy).zw.y\n}\n"},
        {"a vector from another, converted and copied", "main :: function() (int, float, int) {\n    v := vec2(2.5, -1.5)\n    i := ivec3(1, 2, 3)\n    return ivec2(v).y, vec2(v).x, ivec3(i).zy.x\n}\n"},
        {"a built-in's vector and its swizzle", "main :: function() (float, int, float) {\n    a := vec3(1.0, -2.0, 3.0)\n    b := vec3(0.5, 0.5, 0.5)\n    return min(a, b).y, abs(ivec2(-3, 4)).x, clamp(a, 0.0, 1.0).zy.x\n}\n"},
        {"a distinct vector's and a distinct struct's", "speed :: distinct vec2\n\npoint :: struct { x int, y int }\n\nspot :: distinct point\n\nmain :: function() (float, int) {\n    a := vec2(1.0, 2.0)\n    p := point { .x = 1, .y = 9 }\n    return speed(a).y, spot(p).y\n}\n"},
        {"a quat's and a matrix's, and a column", "turn :: distinct quat\n\nmain :: function() (float, float, float, float) {\n    q := quat(0.0, 0.0, 1.0, 0.5)\n    m := mat3 { .c1 = vec3(7.0, 8.0, 9.0) }\n    big := mat4{}\n    return quat(q).w, turn(q).z, mat3(m).c1.y, mat3(big).c2.z\n}\n"},
        {"a literal indexed and a struct literal's field", "point :: struct { x int, y int }\n\nmain :: function() (int, int, int, float) {\n    i := 1\n    k := 2\n    a := 4.0\n    return [4, 5, 6][i], [2: 7, 3: 8][k] ?? 0, point { .x = i, .y = 2 }.y, vec3 { .y = a }.y\n}\n"},
    };
    for (const _vector_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}

void a_math_literals_live_components_leave_the_identity(test::context_t *context)
{
    // 15 (AQ666): `quat { .x = o }` has `w` 1 and `mat3 { .c0 = ... }` the identity's other columns when a value it
    // gives is known only as it runs, as when each is constant. Every subset of the components of each type, by a
    // function's call and by a constant's run, against the whole value written by its constructor; `main` returns how
    // many differ and which was the last, its type's count first.
    struct _shape_t
    {
        const char *name;
        uint32_t parts;   // its components, or its columns
        uint32_t letters; // a column's components, 0 for a `quat`
    };
    static const _shape_t SHAPES[] = {{"quat", 4, 0}, {"mat3", 3, 3}, {"mat4", 4, 4}};
    static const char LETTERS[] = "xyzw";
    for (const _shape_t &shape : SHAPES)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t main = {.bytes = {.allocator = context->allocator}};
        bool made = core::append(&main, core::text("main :: function() (int, int) {\n    wrong := 0\n    last := -1\n"));
        char line[256];
        for (uint32_t subset = 0; subset < (1u << shape.parts); subset++)
        {
            snprintf(line, sizeof(line), "made%u :: function(o float) %s {\n    return %s {", subset, shape.name, shape.name);
            made = made && core::append(&text, core::text(line));
            snprintf(line, sizeof(line), "    if made%u(1.0) != WHOLE%u || RUN%u != WHOLE%u {\n        wrong += 1\n        last = %u\n    }\n", subset, subset, subset, subset, subset);
            made = made && core::append(&main, core::text(line));
            core::string_builder_t whole = {.bytes = {.allocator = context->allocator}};
            snprintf(line, sizeof(line), "WHOLE%u :: %s(", subset, shape.name);
            made = made && core::append(&whole, core::text(line));
            bool first = true;
            for (uint32_t part = 0; part < shape.parts; part++)
            {
                bool given = (subset & (1u << part)) != 0;
                if (given && shape.letters == 0)
                {
                    snprintf(line, sizeof(line), "%s .%c = o * %u.0", first ? "" : ",", LETTERS[part], part + 2);
                    made = made && core::append(&text, core::text(line));
                }
                else if (given)
                {
                    snprintf(line, sizeof(line), "%s .c%u = vec%u(o * %u.5)", first ? "" : ",", part, shape.letters, part + 2);
                    made = made && core::append(&text, core::text(line));
                }
                first = first && !given;
                made = made && core::append(&whole, core::text(part == 0 ? "" : ", "));
                if (shape.letters == 0)
                {
                    snprintf(line, sizeof(line), "%u.0", given ? part + 2 : part == 3 ? 1u : 0u);
                    made = made && core::append(&whole, core::text(line));
                    continue;
                }
                snprintf(line, sizeof(line), "vec%u(", shape.letters);
                made = made && core::append(&whole, core::text(line));
                for (uint32_t letter = 0; letter < shape.letters; letter++)
                {
                    snprintf(line, sizeof(line), "%s%u.%u", letter == 0 ? "" : ", ", given ? part + 2 : letter == part ? 1u : 0u, given ? 5u : 0u);
                    made = made && core::append(&whole, core::text(line));
                }
                made = made && core::append(&whole, core::text(")"));
            }
            snprintf(line, sizeof(line), "%s}\n}\n\nRUN%u :: made%u(1.0)\n", subset == 0 ? "" : " ", subset, subset);
            made = made && core::append(&text, core::text(line)) && core::append(&text, core::view(&whole)) && core::append(&text, core::text(")\n\n"));
            core::destroy(&whole.bytes);
        }
        made = made && core::append(&text, core::view(&main)) && core::append(&text, core::text("    return wrong, last\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_CHECK(context, made && runs_as(context, text.bytes.data, "returned 0, -1", shape.name));
        PYCO_SCRIPT_CHECK(context, made && runs_alike(context, text.bytes.data, shape.name));
        core::destroy(&main.bytes);
        core::destroy(&text.bytes);
    }
    // A literal whose values read the place it is written to, in a variable, a field and an element (04: each value is
    // read before the place is written).
    const char *const OWN = "spot :: struct { turn quat, frame mat3 }\n\nmain :: function() (float, float, float, float, float, float, float, float) {\n"
                            "    q := quat(1.0, 2.0, 3.0, 4.0)\n    q = quat { .x = q.y, .y = q.x }\n"
                            "    s := spot { .turn = quat(1.0, 2.0, 3.0, 4.0), .frame = mat3(vec3(1.0), vec3(2.0), vec3(3.0)) }\n"
                            "    s.turn = quat { .z = s.turn.y }\n    s.frame = mat3 { .c0 = s.frame.c1, .c1 = s.frame.c0 }\n"
                            "    items := [quat(5.0, 6.0, 7.0, 8.0)]\n    items[0] = quat { .y = items[0].w }\n"
                            "    return q.x * 10.0 + q.y, q.z * 10.0 + q.w, s.turn.y * 10.0 + s.turn.z, s.turn.w, s.frame.c0.z * 10.0 + s.frame.c1.z,\n"
                            "        s.frame.c2.x * 10.0 + s.frame.c2.z, items[0].y, items[0].x * 10.0 + items[0].w\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, OWN, "returned 21.0, 1.0, 2.0, 1.0, 21.0, 1.0, 8.0, 1.0", "a literal's values reading its own place"));
    PYCO_SCRIPT_CHECK(context, runs_alike(context, OWN, "a literal's values reading its own place"));
}

void compound_writes_through_an_element_run_alike(test::context_t *context)
{
    // AQ282: the IR suite's compound writes through an element, each run alike on the three engines.
    const _vector_program_t PROGRAMS[] = {
        {"fields through an element, the value reading its array", "inner :: struct { value int }\n\nbody :: struct { count int, other int, name string, held inner, items []int }\n\nmain :: function() (int, int, string, int, int, int) {\n    bodies := [body { .count = 1, .other = 2, .name = \"a\", .held = inner { .value = 4 }, .items = [5, 6] }, body { .held = inner { .value = 10 } }]\n    bodies[0].count += bodies[0].other\n    bodies[1].count += bodies.length()\n    bodies[0].name += bodies[0].name\n    bodies[0].held.value += bodies[1].held.value\n    bodies[0].items[1] += bodies[0].items[0]\n    fixed := [2]body{}\n    fixed[1].count = 5\n    fixed[0].count += fixed[1].count\n    return bodies[0].count, bodies[1].count, bodies[0].name, bodies[0].held.value, bodies[0].items[1], fixed[0].count\n}\n"},
        {"vectors, a component and a swizzle through an element", "particle :: struct { position vec3, velocity vec3 }\n\nholder :: struct { cells [2]ivec3 }\n\nmain :: function() (float, float, float, float, int, int) {\n    items := [particle { .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(10.0, 20.0, 30.0) }, particle { .position = vec3(100.0, 200.0, 300.0) }]\n    items[0].position += items[0].velocity\n    items[1].position -= items[0].position\n    items[0].position.x += items[1].position.y\n    held := [holder{}, holder{}]\n    held[1].cells[0] = ivec3(1, 2, 3)\n    held[1].cells[1] = ivec3(4, 5, 6)\n    held[1].cells[0].yz += held[1].cells[1].xz\n    return items[0].position.x, items[0].position.z, items[1].position.x, items[1].position.z, held[1].cells[0].y, held[1].cells[0].z\n}\n"},
        {"the value's call growing the array", "body :: struct { count int }\n\ngrow :: function(&mutable items []body) int {\n    items.push(body { .count = 100 })\n    return 7\n}\n\nmain :: function() (int, int) {\n    bodies := [body { .count = 1 }]\n    bodies[0].count += grow(&mutable bodies)\n    return bodies[0].count, bodies.length()\n}\n"},
        {"the value's call shrinking the array, trapping at the write", "body :: struct { count int }\n\nshrink :: function(&mutable items []body) int {\n    _ = items.pop()\n    return 7\n}\n\nmain :: function() int {\n    bodies := [body { .count = 1 }]\n    bodies[0].count += shrink(&mutable bodies)\n    return bodies[0].count\n}\n"},
    };
    for (const _vector_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}

void a_constant_splat_costs_no_row(test::context_t *context)
{
    // R23: a constant scalar standing for a vector in `min`, `max` and `clamp` is a program constant's address, so
    // `clamp(color, 0.0, 1.0)` is its row and the two addresses, optimized: no zero and no component stores.
    const char *const TEXT = "shade :: function(color vec3) vec3 {\n    return clamp(color, 0.0, 1.0)\n}\n\nmain :: function() (float, float, float) {\n"
                             "    c := shade(vec3(2.0, -1.0, 0.5))\n    return c.x, c.y, c.z\n}\n";
    // `shade`: the two bounds' addresses, read in place, and the clamp; `main`'s constant argument read in place too.
    const char *const LISTING = R"text(record 0: vector of float32, float32, float32
struct constant 0: record 0, 00 00 00 00 00 00 00 00 00 00 00 00
struct constant 1: record 0, 00 00 80 3f 00 00 80 3f 00 00 80 3f
struct constant 2: record 0, 00 00 00 40 00 00 80 bf 00 00 00 3f
text form 0: scalar, float32
text form 1: vector vec3, record 0: form 0, form 0, form 0
callable main: forms 0, 0, 0
callable shade: forms 1, 1
function 0 shade (address, address) -> (), frame 5, memory 12
  slot 0: memory, record 0 at 0
  slot 1: parameter 0, record 0
  slot 2: result 0, record 0
     0  address_of r2, [frame + 0]
     2  constant_address r3, struct constant 0 in place
     4  constant_address r4, struct constant 1 in place
     6  vector_clamp r2, r0, r3, r4, n 3
     8  address_of r2, [frame + 0]
    10  copy r1, r2, record 0
    12  return_values r0, 0
function 1 main () -> (float32, float32, float32), frame 3, memory 24
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 12
     0  address_of r0, [frame + 0]
     2  constant_address r1, struct constant 2 in place
     4  copy r0, r1, record 0
     6  address_of r0, [frame + 0]
     8  address_of r1, [frame + 12]
    10  call 0 shade, r0, 2 in, 0 out
    12  load_frame r0, float32 [frame + 12]
    14  load_frame r1, float32 [frame + 16]
    16  load_frame r2, float32 [frame + 20]
    18  return_values r0, 3
)text";
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, TEXT, true, LISTING, "clamp(color, 0.0, 1.0)"));
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "clamp(color, 0.0, 1.0)"));
}
