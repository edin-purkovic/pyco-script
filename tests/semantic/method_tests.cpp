// tests/semantic/method_tests.cpp - methods in the checker (plans/005-data 02, R1-R3, R8, R11, R13): where a method
// may be defined and what it may be named, `this` and what may change it, a receiver's exclusivity, calls and their
// chains, and a method's warnings. The examples of 06 and 17 are the spec suite's; these hold what no example shows,
// each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void method_definitions_are_checked(test::context_t *context)
{
    // R1: a method may stand before its type and in another file of the module; E0610 at the method, wherever the
    // field stands, and at the later of two methods; E0611 for a built-in type, a name that is no type and a type of
    // another module; E0202 for a type nothing declares; E1708 for an exported method of a private type; a method in a
    // body E0212 alone.
    const program_case_t PROGRAMS[] = {
        _one("before its type", "point.sum :: function() int {\n    return this.x + this.y\n}\n\npoint :: struct { x int, y int }\n\nmain :: function() int {\n    return point { .x = 1, .y = 2 }.sum()\n}\n", ""),
        _one("named like a field after it", "point :: struct { x int }\n\npoint.x :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return point{}.x\n}\n",
             "E0610 main.pyco:3 `x`\n  label main.pyco:1 `x` the field\n"),
        _one("named like a field before it", "point.x :: function() int {\n    return 1\n}\n\npoint :: struct { x int }\n\nmain :: function() int {\n    return point{}.x\n}\n",
             "E0610 main.pyco:1 `x`\n  label main.pyco:5 `x` the field\n"),
        _one("two of one name", "point :: struct { x int }\n\npoint.get :: function() int {\n    return 1\n}\n\npoint.get :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return point{}.get()\n}\n",
             "E0610 main.pyco:7 `get`\n  label main.pyco:3 `get` the method defined first\n"),
        // A distinct type's method against what the type keeps of its base (16, AQ639): each kind of it, a generic
        // struct's instance and a distinct type over a distinct one among them; and names it keeps nothing by.
        _one("a base's field", "point :: struct { x int }\n\npose :: distinct point\n\nfurther :: distinct pose\n\npose.x :: function() int {\n    return 1\n}\n\nfurther.x :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0610 main.pyco:7 `x`\n  label main.pyco:1 `x` the field its base has\nE0610 main.pyco:11 `x`\n  label main.pyco:1 `x` the field its base has\n"),
        _one("a base instance's field", "pose.held :: function() int {\n    return 1\n}\n\npose :: distinct box[int]\n\nbox[T] :: struct { held T }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0610 main.pyco:1 `held`\n  label main.pyco:7 `held` the field its base has\n"),
        _one("a base's case", "color :: enum { red, green }\n\nhue :: distinct color\n\nhue.red :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0610 main.pyco:5 `red`\n  label main.pyco:1 `red` the case its base has\n"),
        _one("a string's method", "name :: distinct string\n\nlabel :: distinct name\n\nname.trim :: function() int {\n    return 1\n}\n\nlabel.length :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return name(\"a\").trim()\n}\n",
             "E0610 main.pyco:5 `trim`\n  note a distinct string keeps a string's own methods\nE0610 main.pyco:9 `length`\n  note a distinct string keeps a string's own methods\n"),
        _one("a component, a swizzle and a column", "tint :: distinct vec4\n\nturn :: distinct quat\n\ngrid :: distinct mat3\n\ntint.bar :: function() int {\n    return 1\n}\n\nturn.w :: function() int {\n    return 1\n}\n\ngrid.c2 :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0610 main.pyco:7 `bar`\n  note a distinct type over a vector, a `quat` or a matrix keeps its components, columns and swizzles\n"
             "E0610 main.pyco:11 `w`\n  note a distinct type over a vector, a `quat` or a matrix keeps its components, columns and swizzles\n"
             "E0610 main.pyco:15 `c2`\n  note a distinct type over a vector, a `quat` or a matrix keeps its components, columns and swizzles\n"),
        _one("names it keeps nothing by",
             "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\npose :: distinct point\n\nspot :: distinct vec3\n\nturn :: distinct quat\n\ngrid :: distinct mat3\n\nids :: distinct []int\n\ntable :: distinct [string: int]\n\n"
             "pose.get :: function() int {\n    return 1\n}\n\nspot.bar :: function() int {\n    return 1\n}\n\nspot.xr :: function() int {\n    return 1\n}\n\nturn.r :: function() int {\n    return 1\n}\n\ngrid.c3 :: function() int {\n    return 1\n}\n\nids.length :: function() int {\n    return 1\n}\n\ntable.keys :: function() int {\n    return 1\n}\n\n"
             "main :: function() int {\n    return point{}.get() + pose{}.get() + spot{}.bar() + spot{}.xr() + turn{}.r() + grid{}.c3() + ids([1]).length() + table([\"a\": 1]).keys()\n}\n",
             ""),
        _one("on a built-in type", "int.doubled :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return 1\n}\n", "E0611 main.pyco:1 `int`\n  note a built-in type has no methods a script defines\n"),
        _one("on a function", "helper :: function() int {\n    return 1\n}\n\nhelper.twice :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return helper()\n}\n",
             "E0611 main.pyco:5 `helper`\n  note a method is defined on a type\n"),
        _one("on a name nothing declares", "shape.area :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n", "E0202 main.pyco:1 `shape`\n"),
        _one("an exported method of a private type", "point :: struct { x int }\n\nexport point.get :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    return point{}.get()\n}\n",
             "E1708 main.pyco:3 `point.get`\n"),
        _one("in a body", "point :: struct { x int }\n\nmain :: function() int {\n    point.get :: function() int {\n        return 1\n    }\n    return 0\n}\n", "E0212 main.pyco:4 `point`\n"),
        _one("a method's value", "point :: struct { x int }\n\npoint.get :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    step := point{}.get\n    return 0\n}\n", "E1202 main.pyco:8 `point{}.get`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // In another file of the module, and on another module's type (17's note).
    const program_case_t MODULES[] = {
        {.name = "in another file", .files = {{"main.pyco", "import shapes\n\nmain :: function() int {\n    return shapes.make().area()\n}\n"}, {"shapes/a.pyco", "export rectangle.area :: function() int {\n    return this.width * 2\n}\n"},
                                               {"shapes/b.pyco", "export rectangle :: struct { width int }\n\nexport make :: function() rectangle {\n    return rectangle { .width = 3 }\n}\n"}},
         .count = 3, .listing = ""},
        {.name = "on an imported type", .files = {{"main.pyco", "import shapes { rectangle }\n\nrectangle.double :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return rectangle{}.width\n}\n"}, {"shapes.pyco", "export rectangle :: struct { width int }\n"}},
         .count = 2, .listing = "E0611 main.pyco:3 `rectangle.double`\n  note a method is defined in the module that defines its type\n"},
    };
    run_programs(context, MODULES, PYCO_SCRIPT_COUNT_OF(MODULES), "main", __FILE__, __LINE__);
}

void this_is_checked_where_it_stands(test::context_t *context)
{
    // R13: `this` outside a method is E0613, in a field default and a module constant too; in a constant inside a
    // method it is E0209, since it is no constant expression. A plain method's `this` can't be changed (E0608, at the
    // whole target), whole or through a field, by `=`, `op=` or `++`; nor passed `&mutable` (E0510).
    const program_case_t PROGRAMS[] = {
        _one("in a function", "half :: function() int {\n    return this.value\n}\n\nmain :: function() int {\n    return half()\n}\n", "E0613 main.pyco:2 `this`\n"),
        _one("in a field default", "point :: struct { x int = this.y, y int }\n\nmain :: function() int {\n    return point{}.y\n}\n", "E0613 main.pyco:1 `this`\n"),
        _one("in a module constant", "X :: this\n\nmain :: function() int {\n    return 1\n}\n", "E0613 main.pyco:1 `this`\n"),
        _one("in a constant in a method", "point :: struct { x int }\n\npoint.get :: function() int {\n    LIMIT :: this.x\n    return LIMIT\n}\n\nmain :: function() int {\n    return point{}.get()\n}\n",
             "E0209 main.pyco:4 `this`\n"),
        _one("a field written in a plain method", "point :: struct { x int }\n\npoint.reset :: function() {\n    this.x = 0\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.reset()\n    return spot.x\n}\n",
             "E0608 main.pyco:4 `this.x`\n"),
        _one("itself written in a plain method", "point :: struct { x int }\n\npoint.reset :: function() {\n    this = point{}\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.reset()\n    return spot.x\n}\n",
             "E0608 main.pyco:4 `this`\n"),
        _one("a field added to in a plain method", "point :: struct { x int }\n\npoint.grow :: function() {\n    this.x += 1\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.grow()\n    return spot.x\n}\n",
             "E0608 main.pyco:4 `this.x`\n"),
        _one("passed &mutable from a plain method", "point :: struct { x int }\n\nbump :: function(&mutable value int) {\n    value += 1\n}\n\npoint.grow :: function() {\n    bump(&mutable this.x)\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.grow()\n    return spot.x\n}\n",
             "E0510 main.pyco:8 `this.x`\n"),
        _one("everything a mutable method may do", "point :: struct { x int }\n\nbump :: function(&mutable value int) {\n    value += 1\n}\n\npoint.grow :: mutable function() {\n    this.x += 1\n    this.x++\n    bump(&mutable this.x)\n    this = point { .x = this.x }\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.grow()\n    return spot.x\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // E0608's machine fix makes the method `mutable function`.
    const program_file_t files[] = {{"main.pyco", "point :: struct { x int }\n\npoint.reset :: function() {\n    this.x = 0\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.reset()\n    return spot.x\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, fixed_text(&compiled, 0, &out) && same_text(core::view(&out), "machine `make the method `mutable function``\npoint :: struct { x int }\n\npoint.reset :: mutable function() {\n    this.x = 0\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.reset()\n    return spot.x\n}\n"));
    core::destroy(&out.bytes);
    destroy_program(&compiled);
}

void receivers_and_members_are_checked(test::context_t *context)
{
    // R2: a mutable method's receiver must be assignable (E0609 at the receiver): no `&` or by-value parameter, no
    // constant, loop variable or temporary, and no plain method's `this`; a field path of a local is. A bare name is
    // never a member (E0202, noted), a local never takes one's name (E0614, its fix for one name), a parameter may.
    // `T.name()` is E0607 with its note and no fix (R1). A call's arguments are counted and typed as a function's,
    // labelled at the method's parameter; E0604's nearest member may be a method.
    const char *const COUNTER = "counter :: struct { value int }\n\ncounter.advance :: mutable function() {\n    this.value += 1\n}\n\ncounter.next :: function() int {\n    return this.value + 1\n}\n\n";
    char texts[16][512];
    const char *const BODIES[] = {
        "run :: function(&ticks counter) int {\n    ticks.advance()\n    return ticks.value\n}\n\nmain :: function() int {\n    return run(counter{})\n}\n",
        "LIMIT :: counter{}\n\nmain :: function() int {\n    LIMIT.advance()\n    return 0\n}\n",
        "main :: function() int {\n    for index in 0 ..< 3 {\n        _ = index\n    }\n    counter{}.advance()\n    return 0\n}\n",
        "counter.twice :: function() {\n    this.advance()\n}\n\nmain :: function() int {\n    ticks := counter{}\n    ticks.twice()\n    return ticks.value\n}\n",
        "holder :: struct { held counter }\n\nmain :: function() int {\n    box := holder{}\n    box.held.advance()\n    return box.held.next()\n}\n",
        "counter.reset :: mutable function() {\n    value = 0\n}\n\nmain :: function() int {\n    ticks := counter{}\n    ticks.reset()\n    return ticks.value\n}\n",
        "counter.reset :: mutable function() {\n    value := 0\n    this.value = value\n}\n\nmain :: function() int {\n    ticks := counter{}\n    ticks.reset()\n    return ticks.value\n}\n",
        "counter.reset :: mutable function() {\n    next, other := 1, 2\n    this.value = next + other\n}\n\nmain :: function() int {\n    ticks := counter{}\n    ticks.reset()\n    return ticks.value\n}\n",
        "counter.set :: mutable function(value int) {\n    this.value = value\n}\n\nmain :: function() int {\n    ticks := counter{}\n    ticks.set(3)\n    return ticks.value\n}\n",
        "main :: function() int {\n    return counter.next()\n}\n",
        "main :: function() int {\n    return counter{}.next(1)\n}\n",
        "counter.add :: function(amount int) int {\n    return this.value + amount\n}\n\nmain :: function() int {\n    return counter{}.add(true)\n}\n",
        "main :: function() int {\n    return counter{}.nxt()\n}\n",
    };
    const char *const NAMES[] = {"a & parameter's", "a constant's", "a temporary's", "a plain method's this", "a field path's", "a bare member", "a local of a member's name",
                                 "a member's name among several", "a parameter of a field's name", "a type's function", "too many arguments", "an argument of another type", "a method misspelled"};
    const char *const LISTINGS[] = {
        "E0609 main.pyco:12 `ticks`\n",
        "E0609 main.pyco:14 `LIMIT`\n",
        "E0609 main.pyco:15 `counter{}`\n",
        "E0609 main.pyco:12 `this`\n",
        "",
        "E0202 main.pyco:12 `value`\n  note did you mean `this.value`?\n",
        "E0614 main.pyco:12 `value`\n",
        "E0614 main.pyco:12 `next`\n",
        "W0203 main.pyco:3 `advance`\nW0203 main.pyco:7 `next`\n",
        "E0607 main.pyco:12 `counter`\n  note a type has no functions of its own in this version: a plain function does that\n",
        "E0505 main.pyco:12 `counter{}.next(1)`\n  label main.pyco:7 `next` defined here\n",
        "E0506 main.pyco:16 `true`\n  label main.pyco:11 `amount` this parameter takes `int`\n",
        "E0604 main.pyco:12 `nxt`\n  note the nearest method is `next`\n",
    };
    program_case_t programs[PYCO_SCRIPT_COUNT_OF(BODIES)];
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(BODIES); index++)
    {
        snprintf(texts[index], sizeof(texts[index]), "%s%s", COUNTER, BODIES[index]);
        programs[index] = _one(NAMES[index], texts[index], LISTINGS[index]);
    }
    run_programs(context, programs, PYCO_SCRIPT_COUNT_OF(programs), "main", __FILE__, __LINE__);
    // E0614's machine fix writes the member, for a declaration of one name.
    const program_file_t files[] = {{"main.pyco", texts[6]}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    uint32_t at = 0;
    PYCO_SCRIPT_CHECK(context, fixed_text(&compiled, 0, &out) && core::find(core::view(&out), core::text("    this.value = 0\n    this.value = value\n"), &at));
    core::destroy(&out.bytes);
    destroy_program(&compiled);
}

void receivers_are_exclusive(test::context_t *context)
{
    // R3's five: a mutable receiver is held as `&mutable`, a plain one as `&`, for E0511 within the call; a mutable
    // receiver inside a later argument is a write under the earlier reference (AQ60's B); a plain one is a read.
    const char *const SPOT = "spot :: struct { x int }\n\nspot.move :: mutable function(&mutable amount int) {\n    this.x += amount\n}\n\nspot.length_with :: function(&mutable extra int) int {\n    extra += 1\n    return this.x + extra\n}\n\n"
                             "spot.advance :: mutable function() int {\n    this.x += 1\n    return this.x\n}\n\nspot.length :: function() int {\n    return this.x\n}\n\n"
                             "spot.advance_by :: mutable function(amount int) {\n    this.x += amount\n}\n\ntake :: function(&mutable first spot, second int) int {\n    return first.x + second\n}\n\n";
    char texts[5][1024];
    const char *const BODIES[] = {
        "main :: function() int {\n    v := spot{}\n    v.move(&mutable v.x)\n    return v.x\n}\n",
        "main :: function() int {\n    v := spot{}\n    return v.length_with(&mutable v.x)\n}\n",
        "main :: function() int {\n    v := spot{}\n    return take(&mutable v, v.advance())\n}\n",
        "main :: function() int {\n    v := spot{}\n    return take(&mutable v, v.length())\n}\n",
        "main :: function() int {\n    v := spot{}\n    v.advance_by(v.length())\n    return v.x\n}\n",
    };
    const char *const NAMES[] = {"a mutable receiver and a &mutable field", "a plain receiver and a &mutable field", "a mutable receiver under a &mutable argument", "a plain receiver under a &mutable argument",
                                 "a plain receiver in a mutable call's argument"};
    const char *const LISTINGS[] = {
        "E0511 main.pyco:31 `v.x`\n  label main.pyco:31 `v` passed here too\n",
        "E0511 main.pyco:31 `v.x`\n  label main.pyco:31 `v` passed here too\n",
        "E0511 main.pyco:31 `v`\n  label main.pyco:31 `v` passed by reference here, earlier in the call\n",
        "W0203 main.pyco:3 `move`\nW0203 main.pyco:7 `length_with`\nW0203 main.pyco:12 `advance`\nW0203 main.pyco:21 `advance_by`\n",
        "W0203 main.pyco:3 `move`\nW0203 main.pyco:7 `length_with`\nW0203 main.pyco:12 `advance`\nW0203 main.pyco:25 `take`\n",
    };
    program_case_t programs[PYCO_SCRIPT_COUNT_OF(BODIES)];
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(BODIES); index++)
    {
        snprintf(texts[index], sizeof(texts[index]), "%s%s", SPOT, BODIES[index]);
        programs[index] = _one(NAMES[index], texts[index], LISTINGS[index]);
    }
    run_programs(context, programs, PYCO_SCRIPT_COUNT_OF(programs), "main", __FILE__, __LINE__);
}

void method_warnings_follow_r8(test::context_t *context)
{
    // R8: W0203 for a private method nothing calls, never for an exported one; W0501 for a method's unused parameter,
    // never for `this`. A declared method's call uses its receiver, mutable or not, as a `&mutable` argument does
    // (AQ261, which replaced R8's W0202 for a local only changed through mutable methods).
    const program_case_t PROGRAMS[] = {
        _one("an unused method", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    return point{}.x\n}\n", "W0203 main.pyco:3 `get`\n"),
        _one("an unused parameter", "point :: struct { x int }\n\npoint.get :: function(scale int) int {\n    return 1\n}\n\nmain :: function() int {\n    return point{}.get(2)\n}\n", "W0501 main.pyco:3 `scale`\n"),
        _one("a local only advanced", "point :: struct { x int }\n\npoint.grow :: mutable function() {\n    this.x += 1\n}\n\nmain :: function() int {\n    spot := point{}\n    spot.grow()\n    return 0\n}\n", ""),
        _one("a local used only as a mutable method's receiver, its results read (AQ261)", "counter :: struct { at int }\n\ncounter.next :: mutable function() int {\n    this.at += 1\n    return this.at\n}\n\nmain :: function() int {\n    ids := counter {}\n    first := ids.next()\n    return first + ids.next()\n}\n", ""),
        _one("a local read through a plain method", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    spot := point{}\n    return spot.get()\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_mutable_receiver_is_written(test::context_t *context)
{
    // AQ261: a mutable method's call reads its receiver and writes it, as a `&mutable` argument is read and written. No
    // warning tells the write apart now (the read stays, so W0201 and W0202 never meet a receiver), so the model's
    // count is held where it shows, the dump's row: `ids`, the receiver of two calls, used 2 and written 2.
    const program_file_t files[] = {{"main.pyco", "counter :: struct { at int }\n\ncounter.next :: mutable function() int {\n    this.at += 1\n    return this.at\n}\n\n"
                                                  "main :: function() int {\n    ids := counter {}\n    first := ids.next()\n    return first + ids.next()\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    uint32_t at = 0;
    bool found = core::find(core::view(&out), core::text(" local ids main.pyco 9:5-9:8 : counter used 2 written 2\n"), &at);
    if (!found)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, found);
    core::destroy(&out);
    destroy_program(&compiled);
}
