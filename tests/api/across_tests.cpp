// tests/api/across_tests.cpp - a value of the host's own made anew in another program (docs/language/20 "Program
// lifetime", plans/007-boundary 05-4): the old program makes it, the new one shows what it got, in the language's own
// text form. Each rule by a pair of programs, with what is told of what was left; the old program gone before the new
// value is read; the allocator refusing at every request; drawn pairs, the value expected worked out here; and values
// that nest as deep as their data.
#include "cases.h"

#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    // `state` as each program has it, what the old one makes, what the new one shows, and what is told.
    struct carried_t
    {
        const char *name;
        const char *old_types;
        const char *made; // the old program's expression
        const char *new_types;
        const char *shown;
        const char *told; // after "the new program has no place for ", or empty
    };
} // namespace

template <typename T> static argument_t _of(const T *value)
{
    return {.address = value, .size = sizeof(T), .kind = argument_kind_t::value};
}

static program_t *_program_of(test::context_t *context, const char *text, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    if (compile_text(compiler, text_of(text), options, &program) != compiled_t::compiled)
    {
        const text_t said = diagnostics_text(compiler);
        const text_t broke = fault(compiler);
        printf("%s\n%.*s%.*s", text, static_cast<int>(said.length), said.data, static_cast<int>(broke.length), broke.data);
    }
    destroy(compiler);
    return program;
}

namespace
{
    // Both programs, and the old value in memory of the host's own.
    struct pair_t
    {
        program_t *old_program;
        program_t *new_program;
        host_type_t type; // `main.state`, each program's own
        layout_t old_layout;
        layout_t new_layout;
        uint8_t *from;
        uint8_t *to;
    };
} // namespace

static constexpr uint8_t _UNTOUCHED = 0xEE;

// The programs of a case, and the old one's value made and kept. False when either has none, which is said.
static bool _begin(test::context_t *context, context_t *running, const carried_t &carried, bool unoptimized, pair_t *pair)
{
    static char text[2][65536];
    snprintf(text[0], sizeof(text[0]), "%s\n\nmake :: function() state {\n    return %s\n}\n", carried.old_types, carried.made);
    snprintf(text[1], sizeof(text[1]), "%s\n\nshow :: function(&v state) string {\n    return \"{v}\"\n}\nput :: function(&mutable v state) {\n    v = v\n}\n", carried.new_types);
    *pair = {};
    pair->old_program = _program_of(context, text[0], unoptimized);
    pair->new_program = _program_of(context, text[1], unoptimized);
    if (pair->old_program == nullptr || pair->new_program == nullptr)
    {
        return false;
    }
    pair->type = type_spelled("main.state");
    pair->old_layout = layout_of(pair->old_program, pair->type);
    pair->new_layout = layout_of(pair->new_program, pair->type);
    pair->from = static_cast<uint8_t *>(core::allocate(context->allocator, pair->old_layout.size, MAXIMUM_ALIGNMENT));
    pair->to = static_cast<uint8_t *>(core::allocate(context->allocator, pair->new_layout.size, MAXIMUM_ALIGNMENT));
    uint8_t *given = static_cast<uint8_t *>(core::allocate(context->allocator, pair->old_layout.size, MAXIMUM_ALIGNMENT));
    memset(pair->to, _UNTOUCHED, pair->new_layout.size);
    const argument_t making[] = {{.address = given, .size = pair->old_layout.size, .kind = argument_kind_t::value}};
    reason_t why = {};
    const bool made = call(running, find(pair->old_program, "make", "function() main.state"), making, 1) == call_status_t::returned && copy(running, pair->old_program, pair->type, pair->from, given, pair->old_layout.size, &why);
    core::free(context->allocator, given, pair->old_layout.size, MAXIMUM_ALIGNMENT);
    if (!made)
    {
        printf("%s: the old value wasn't made: %.*s\n", carried.name, static_cast<int>(why.length), why.text);
    }
    return made;
}

static void _end(test::context_t *context, pair_t *pair)
{
    core::free(context->allocator, pair->from, pair->old_layout.size, MAXIMUM_ALIGNMENT);
    core::free(context->allocator, pair->to, pair->new_layout.size, MAXIMUM_ALIGNMENT);
    destroy(pair->old_program);
    destroy(pair->new_program);
}

// What the new program shows of the value at `to`, held to the text expected.
static bool _shows(context_t *running, const pair_t &pair, const char *expected, const char *name)
{
    string_t shown = {};
    const argument_t showing[] = {{.address = pair.to, .size = pair.new_layout.size, .kind = argument_kind_t::owned}, _of(&shown)};
    const bool returned = call(running, find(pair.new_program, "show", "function(&v main.state) string"), showing, 2) == call_status_t::returned;
    const bool right = returned && same_text(text_of(shown), expected);
    if (!right)
    {
        printf("%s: it is `%.*s`,\nand not `%s`\n", name, static_cast<int>(text_of(shown).length), text_of(shown).data, expected);
    }
    return right;
}

static const carried_t RULES[] = {
    {"a map's losses in its entries' order", "kind :: enum { a, b }\nitem :: struct { x int, y int }\nstate :: struct { m [kind: item] }", "state { .m = [kind.a: item { .x = 1, .y = 2 }, kind.b: item { .x = 3, .y = 4 }] }",
     "kind :: enum { a }\nitem :: struct { x int }\nstate :: struct { m [kind: item] }", "state { .m = [kind.a: item { .x = 1 }] }", "`m[].y` and 1 other place"},
    {"a map's lost key before its values", "kind :: enum { a, b }\nitem :: struct { x int, y int }\nstate :: struct { m [kind: item], n int }", "state { .m = [kind.b: item { .x = 3, .y = 4 }, kind.a: item { .x = 1, .y = 2 }], .n = 5 }",
     "kind :: enum { a }\nitem :: struct { x int }\nstate :: struct { m [kind: item] }", "state { .m = [kind.a: item { .x = 1 }] }", "`m[]` and 2 other places"},
    {"a map's lost key after all its values", "kind :: enum { a, b, c }\nstate :: struct { m [kind: []kind] }", "state { .m = [kind.a: [kind.a, kind.c], kind.b: [kind.b], kind.c: [kind.a]] }",
     "kind :: enum { b, a }\nstate :: struct { m [kind: []kind] }", "state { .m = [kind.a: [kind.a, kind.b], kind.b: [kind.b]] }", "`m[][]` and 1 other place"},
    {"a map in a map, its first case gone", "kind :: enum { a, b }\nplace :: struct { x int }\nitem :: struct { gone float, y int }\nstate :: struct { deep [kind: [place: item]], none_of [kind: int] }",
     "state { .deep = [kind.b: [place { .x = 1 }: item { .gone = 1.5, .y = 2 }], kind.a: [place: item]{}], .none_of = [kind.a: 0] }",
     "kind :: enum { b }\nplace :: struct { x int }\nitem :: struct { y int }\nstate :: struct { deep [kind: [place: item]], none_of [kind: int] }",
     "state { .deep = [kind.b: [place { .x = 1 }: item { .y = 2 }]], .none_of = [kind: int]{} }", "`deep[][].gone` and 2 other places"},
    {"fields by their names", "state :: struct { a int, b string, c float, d int, gone string, e int }", "state { .a = 1, .b = \"two\", .c = 3.5, .d = 4, .gone = \"left\", .e = 0 }",
     "state :: struct { e int = 9, b string, a int, added int = 7, d string = \"new\", c float }", "state { .e = 0, .b = \"two\", .a = 1, .added = 7, .d = \"new\", .c = 3.5 }", "`d` and 1 other place"},
    {"what held nothing isn't told", "state :: struct { a int, b string, c []int, d ?int, e bool, f [string: int], g float, h vec3, kept int }", "state { .g = -0.0, .kept = 3 }", "state :: struct { kept int, more string = \"x\" }",
     "state { .kept = 3, .more = \"x\" }", ""},
    {"one place gone", "state :: struct { a int, b ?int }", "state { .b = 0 }", "state :: struct { a int }", "state { .a = 0 }", "`b`"},
    {"a struct in a struct, whatever its name", "point :: struct { x int = 1, y int }\nstate :: struct { at point, to point }", "state { .at = point { .x = 5, .y = 6 }, .to = point { .x = 7, .y = 8 } }",
     "place :: struct { y int, z int = 3 }\nstate :: struct { at place, to place = place { .z = 4 } }", "state { .at = place { .y = 6, .z = 3 }, .to = place { .y = 8, .z = 4 } }", "`at.x` and 1 other place"},
    {"numbers to their own types", "state :: struct { a int, b int8, c float, d float64, e uint32, f bool }", "state { .a = 1, .b = 2, .c = 3.0, .d = 4.0, .e = 5, .f = true }",
     "state :: struct { a int64, b int8, c float64 = 0.5, d float64, e int, f bool }", "state { .a = 0, .b = 2, .c = 0.5, .d = 4.0, .e = 0, .f = true }", "`a` and 2 other places"},
    {"distinct types as what they are over", "meters :: distinct float\nstate :: struct { a meters, b float, c meters }", "state { .a = meters(1.5), .b = 2.5, .c = meters(3.5) }",
     "feet :: distinct float\nstate :: struct { a float, b feet, c feet }", "state { .a = 1.5, .b = feet(2.5), .c = feet(3.5) }", ""},
    {"an enum by its cases", "kind :: enum { a, b, c, d }\nstate :: struct { one kind, two kind, three kind, list []kind }", "state { .one = kind.b, .two = kind.c, .three = kind.d, .list = [kind.a, kind.b, kind.c, kind.d] }",
     "kind :: enum { d = 7, c = 2, a = 9 }\nstate :: struct { one kind = kind.a, two kind, three kind, list []kind }", "state { .one = kind.a, .two = kind.c, .three = kind.d, .list = [kind.a, kind.d, kind.c, kind.d] }", "`one` and 1 other place"},
    {"payloads by their names", "shape :: enum { none_yet, circle(radius float, name string), box(w int, h int), dot(at vec2) }\nstate :: struct { a shape, b shape, c shape, d shape }",
     "state { .a = shape.circle(2.0, \"c\"), .b = shape.box(3, 4), .c = shape.dot(vec2(1.0, 2.0)), .d = shape.none_yet }",
     "shape :: enum { box(h int, d int, w int), circle(name string, radius float), dot, none_yet }\nstate :: struct { a shape, b shape, c shape, d shape }",
     "state { .a = shape.circle(\"c\", 2.0), .b = shape.box(4, 0, 3), .c = shape.dot, .d = shape.none_yet }", "`c.dot.at`"},
    {"an enum that gains a payload", "kind :: enum uint8 { a = 3, b = 9 }\nstate :: struct { one kind, two kind }", "state { .one = kind.b, .two = kind.a }", "kind :: enum { b(n int, text string), a }\nstate :: struct { one kind, two kind }",
     "state { .one = kind.b(0, \"\"), .two = kind.a }", ""},
    {"an array's elements", "item :: struct { name string, count int, owner string }\nstate :: struct { items []item, plain []int, changed []int }",
     "state { .items = [item { .name = \"rope\", .count = 2, .owner = \"ana\" }, item { .name = \"lamp\" }], .plain = [1, 2, 3], .changed = [4, 5] }",
     "item :: struct { count int = 1, name string, worn bool = true }\nstate :: struct { items []item, plain []int, changed []float = [0.5] }",
     "state { .items = [item { .count = 2, .name = \"rope\", .worn = true }, item { .count = 0, .name = \"lamp\", .worn = true }], .plain = [1, 2, 3], .changed = [0.5] }", "`items[].owner` and 1 other place"},
    {"arrays of arrays and of nothing", "state :: struct { a [][]string, b []int = [1], c [][]int }", "state { .a = [[\"x\", \"yy\"], []string{}, [\"\"]], .b = []int{}, .c = [][]int{} }", "state :: struct { a [][]string, b []int = [7], c [][]int = [[1]] }",
     "state { .a = [[\"x\", \"yy\"], []string{}, [\"\"]], .b = []int{}, .c = [][]int{} }", ""},
    {"a fixed array as far as both go", "state :: struct { shorter [4]int, longer [2]string, same [2]float }", "state { .shorter = [1, 2, 0, 4], .longer = [\"a\", \"b\"], .same = [1.0, 2.0] }",
     "state :: struct { shorter [2]int, longer [4]string = [\"p\", \"q\", \"r\", \"s\"], same [2]float }", "state { .shorter = [1, 2], .longer = [\"a\", \"b\", \"r\", \"s\"], .same = [1.0, 2.0] }", "`shorter[]`"},
    {"an optional, there or not", "part :: struct { a int, b int }\nstate :: struct { one ?int, two ?int, three ?part, four ?string }", "state { .one = 5, .two = none, .three = part { .a = 1, .b = 2 }, .four = \"t\" }",
     "part :: struct { b int, c int = 6 }\nstate :: struct { one ?int, two ?int = 9, three ?part, four ?int = 4 }", "state { .one = 5, .two = none, .three = part { .b = 2, .c = 6 }, .four = 4 }", "`three.a` and 1 other place"},
    {"a result's two sides", "fault :: enum { bad, worse(text string) }\nstate :: struct { good int or fault, wrong int or fault = failing(), pair float or fault = 2.0 }\nfailing :: function() int or fault { fail fault.worse(\"why\") }", "state { .good = 3 }",
     "fault :: enum { worse(text string), bad }\nstate :: struct { good int or fault, wrong int or fault, pair int or fault }", "state { .good = ok(3), .wrong = failed(fault.worse(\"why\")), .pair = ok(0) }", "`pair`"},
    {"a map's entries, in their order", "row :: struct { n int, gone int }\nstate :: struct { seen [string: int], rows [int: row], changed [string: int] }",
     "state { .seen = [\"b\": 1, \"a\": 2, \"c\": 0], .rows = [3: row { .n = 1, .gone = 0 }, 1: row { .n = 2, .gone = 5 }], .changed = [\"x\": 1] }",
     "row :: struct { more string = \"m\", n int }\nstate :: struct { seen [string: int], rows [int: row], changed [int: int] = [8: 9] }",
     "state { .seen = [\"b\": 1, \"a\": 2, \"c\": 0], .rows = [3: row { .more = \"m\", .n = 1 }, 1: row { .more = \"m\", .n = 2 }], .changed = [8: 9] }", "`rows[].gone` and 1 other place"},
    {"a key that gained a part or a case", "kind :: enum { a, b }\nplace :: struct { x int, y int }\nstate :: struct { stock [kind: int], at [place: string] }",
     "state { .stock = [kind.b: 2, kind.a: 1], .at = [place { .x = 1, .y = 2 }: \"p\", place { .x = 1, .y = 3 }: \"q\"] }",
     "kind :: enum { c, b = 8, a = 9 }\nplace :: struct { z int = 5, y int, x int }\nstate :: struct { stock [kind: int], at [place: string] }",
     "state { .stock = [kind.b: 2, kind.a: 1], .at = [place { .z = 5, .y = 2, .x = 1 }: \"p\", place { .z = 5, .y = 3, .x = 1 }: \"q\"] }", ""},
    {"a key that lost a part", "place :: struct { x int, y int }\nstate :: struct { at [place: string], none_of [place: string] }", "state { .at = [place { .x = 1, .y = 2 }: \"p\"] }",
     "place :: struct { x int }\nstate :: struct { at [place: string] = [place { .x = 4 }: \"new\"], none_of [place: string] }", "state { .at = [place { .x = 4 }: \"new\"], .none_of = [place: string]{} }", "`at`"},
    {"a map whose maps lose a key's part", "place :: struct { x int, y int }\nstate :: struct { deep [string: [place: int]], listed [][place: int], kept [string: [int: int]] }",
     "state { .deep = [\"a\": [place { .x = 1 }: 2]], .listed = [[place{}: 1]], .kept = [\"b\": [3: 4]] }",
     "place :: struct { x int }\nstate :: struct { deep [string: [place: int]], listed [][place: int], kept [string: [int: int]] }",
     "state { .deep = [string: [place: int]]{}, .listed = [][place: int]{}, .kept = [\"b\": [3: 4]] }", "`deep` and 1 other place"},
    {"a key's case that is gone", "kind :: enum { a, b, c }\nstate :: struct { stock [kind: string] }", "state { .stock = [kind.c: \"three\", kind.b: \"two\", kind.a: \"one\"] }", "kind :: enum { a, c }\nstate :: struct { stock [kind: string] }",
     "state { .stock = [kind.c: \"three\", kind.a: \"one\"] }", "`stock[]`"},
    {"keys of several kinds", "tag :: enum { plain, named(text string, at int) }\nplace :: distinct int\nstate :: struct { tags [tag: int], places [place: int], wide [int64: bool], grid [ivec2: string] }",
     "state { .tags = [tag.named(\"x\", 3): 1, tag.plain: 2, tag.named(\"x\", 0): 3], .places = [place(7): 4], .wide = [5: true, 6: false], .grid = [ivec2(1, 2): \"g\"] }",
     "tag :: enum { named(at int, text string), plain }\nstate :: struct { tags [tag: int], places [int: int], wide [int64: bool], grid [ivec2: string] }",
     "state { .tags = [tag.named(3, \"x\"): 1, tag.plain: 2, tag.named(0, \"x\"): 3], .places = [7: 4], .wide = [5: true, 6: false], .grid = [ivec2(1, 2): \"g\"] }", ""},
    {"a key's payload, and a field left of the struct after it", "tag :: enum { plain, named(text string, at int) }\nitem :: struct { x int, y int }\nstate :: struct { tags [tag: int], held item }",
     "state { .tags = [tag.named(\"a\", 1): 2], .held = item { .x = 3, .y = 4 } }", "tag :: enum { plain, named(text string, at int) }\nitem :: struct { x int }\nstate :: struct { tags [tag: int], held item }",
     "state { .tags = [tag.named(\"a\", 1): 2], .held = item { .x = 3 } }", "`held.y`"},
    {"an array's results, a struct on either side", "item :: struct { x int, y int }\nfault :: struct { code int, why string }\nstate :: struct { l [](item or fault) = [item { .x = 1, .y = 2 }, failing()] }\nfailing :: function() item or fault { fail fault { .code = 3, .why = \"w\" } }",
     "state{}", "item :: struct { x int }\nfault :: struct { code int }\nstate :: struct { l [](item or fault) }", "state { .l = [ok(item { .x = 1 }), failed(fault { .code = 3 })] }", "`l[].y` and 1 other place"},
    {"vectors", "state :: struct { a vec3, b quat, c vec2, d mat3, e ivec2 }", "state { .a = vec3(1.0, 2.0, 3.0), .b = quat(0.0, 1.0, 0.0, 0.0), .c = vec2(4.0, 5.0), .e = ivec2(6, 7) }", "state :: struct { a vec3, b quat, c vec3 = vec3(9.0), d mat3, e ivec2 }",
     "state { .a = vec3(1.0, 2.0, 3.0), .b = quat(0.0, 1.0, 0.0, 0.0), .c = vec3(9.0, 9.0, 9.0), .d = mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0)), .e = ivec2(6, 7) }", "`c`"},
    {"a type that holds itself", "node :: struct { name string, kids []node, named [string: node], old int }\nstate :: struct { root node }",
     "state { .root = node { .name = \"r\", .kids = [node { .name = \"k\", .old = 1, .kids = [node { .name = \"g\" }] }], .named = [\"b\": node { .name = \"m\" }] } }",
     "node :: struct { named [string: node], kids []node, name string = \"none\", new int = 2 }\nstate :: struct { root node }",
     "state { .root = node { .named = [\"b\": node { .named = [string: node]{}, .kids = []node{}, .name = \"m\", .new = 2 }], .kids = [node { .named = [string: node]{}, .kids = [node { .named = [string: node]{}, .kids = []node{}, .name = \"g\", .new = 2 }], .name = \"k\", .new = 2 }], .name = \"r\", .new = 2 } }",
     "`root.kids[].old`"},
    {"a generic's instances", "box[T] :: struct { held T, beside []T }\nstate :: struct { a box[int], b box[string] }", "state { .a = box[int] { .held = 1, .beside = [2, 3] }, .b = box[string] { .held = \"x\", .beside = [\"y\"] } }",
     "box[T] :: struct { beside []T, held T, more int = 4 }\nstate :: struct { a box[int], b box[string] }",
     "state { .a = box[int] { .beside = [2, 3], .held = 1, .more = 4 }, .b = box[string] { .beside = [\"y\"], .held = \"x\", .more = 4 } }", ""},
    {"the same type", "state :: struct { a string = \"d\", b []string, c [string: []int] }", "state { .b = [\"1\", \"2\"], .c = [\"k\": [1, 2]] }", "state :: struct { a string = \"d\", b []string, c [string: []int] }",
     "state { .a = \"d\", .b = [\"1\", \"2\"], .c = [\"k\": [1, 2]] }", ""},
};

static bool _is_told(const reason_t &why, const char *told)
{
    char expected[256] = "";
    if (told[0] != 0)
    {
        snprintf(expected, sizeof(expected), "the new program has no place for %s", told);
    }
    return same_text({.data = why.text, .length = why.length}, expected);
}

void a_value_crosses_by_the_names_of_its_parts(test::context_t *context)
{
    for (const carried_t &carried : RULES)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
            pair_t pair = {};
            const bool begun = _begin(context, running, carried, level == 0, &pair);
            PYCO_SCRIPT_CHECK(context, begun);
            reason_t why = {};
            reason_t none = {};
            const bool crossed = begun && copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size, &why);
            const bool told = crossed && _is_told(why, carried.told);
            if (begun && !told)
            {
                printf("%s: crossed %u, told `%.*s`\n", carried.name, crossed ? 1u : 0u, static_cast<int>(why.length), why.text);
            }
            PYCO_SCRIPT_CHECK(context, told);
            // The old value and its program gone, the new one is whole, and is a script's to write over.
            PYCO_SCRIPT_CHECK(context, !begun || destroy(running, pair.old_program, pair.type, pair.from, pair.old_layout.size, &none));
            release_results(running);
            destroy(pair.old_program);
            pair.old_program = nullptr;
            const argument_t putting[] = {{.address = pair.to, .size = pair.new_layout.size, .kind = argument_kind_t::owned}};
            PYCO_SCRIPT_CHECK(context, !crossed || (_shows(running, pair, carried.shown, carried.name) && call(running, find(pair.new_program, "put", "function(&mutable v main.state)"), putting, 1) == call_status_t::returned && _shows(running, pair, carried.shown, carried.name)));
            PYCO_SCRIPT_CHECK(context, !crossed || destroy(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, &none));
            _end(context, &pair);
            destroy(running);
            PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
            core::destroy(&tracking);
        }
    }
}

void a_value_crosses_whole_or_not_at_all(test::context_t *context)
{
    // The allocator refusing one request more each time, until the value crosses: until then the new memory is as it
    // was, the old value is whole, and nothing is left over.
    uint32_t refusals = 0;
    for (const carried_t &carried : RULES)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        pair_t pair = {};
        PYCO_SCRIPT_REQUIRE(context, _begin(context, running, carried, false, &pair));
        release_results(running);
        const uint32_t standing = core::live_count(&tracking);
        bool crossed = false;
        for (uint32_t allowed = 0; !crossed && allowed < 4096; allowed++)
        {
            reason_t why = {};
            tracking.fail_at = tracking._sequence + 1 + allowed;
            crossed = copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size, &why);
            tracking.fail_at = 0;
            bool untouched = true;
            for (uint32_t byte = 0; byte < pair.new_layout.size && !crossed; byte++)
            {
                untouched = untouched && pair.to[byte] == _UNTOUCHED;
            }
            const bool right = crossed || (untouched && why.length > 0 && core::live_count(&tracking) == standing);
            if (!right)
            {
                printf("%s, %u requests allowed: untouched %u, %u blocks where %u stood, `%.*s`\n", carried.name, allowed, untouched ? 1u : 0u, core::live_count(&tracking), standing, static_cast<int>(why.length), why.text);
            }
            PYCO_SCRIPT_CHECK(context, right);
            refusals += crossed ? 0 : 1;
        }
        PYCO_SCRIPT_CHECK(context, crossed && _shows(running, pair, carried.shown, carried.name));
        reason_t none = {};
        PYCO_SCRIPT_CHECK(context, destroy(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, &none) && destroy(running, pair.old_program, pair.type, pair.from, pair.old_layout.size, &none));
        _end(context, &pair);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
    }
    printf("pyco-script-api-tests: a value across: %u requests refused in turn\n", refusals);
    PYCO_SCRIPT_CHECK(context, refusals > 200);
}

// ---- what is refused
// --------------------------------------------------------------------------------------------------

void a_value_that_cannot_cross_says_why(test::context_t *context)
{
    context_t *running = create_context({.allocator = context->allocator});
    static const carried_t PLAIN = {"plain", "state :: struct { a bool, b string }", "state { .a = true, .b = \"x\" }", "sized :: interface { size :: function() int }\nholder :: struct { who sized }\nstate :: struct { a bool }", "", ""};
    pair_t pair = {};
    PYCO_SCRIPT_REQUIRE(context, _begin(context, running, PLAIN, false, &pair));
    reason_t why = {};
    const uint32_t size = pair.new_layout.size;
    const uint32_t old_size = pair.old_layout.size;
    PYCO_SCRIPT_CHECK(context, !copy_across(running, nullptr, pair.type, pair.to, size, pair.old_program, pair.type, pair.from, old_size, &why) && same_text({.data = why.text, .length = why.length}, "there is no program: the compile gave none"));
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, pair.type, pair.to, size, nullptr, pair.type, pair.from, old_size, &why) && why.length > 0);
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, pair.type, pair.to, size + 1, pair.old_program, pair.type, pair.from, old_size, &why) && strstr(why.text, "`state` takes") != nullptr);
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, pair.type, pair.to, size, pair.old_program, pair.type, pair.from, old_size - 1, &why) && strstr(why.text, "`state` takes") != nullptr);
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, type_spelled("main.nowhere"), pair.to, size, pair.old_program, pair.type, pair.from, old_size, &why) && why.length > 0);
    uint8_t held[16] = {};
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, type_spelled("main.holder"), held, sizeof(held), pair.old_program, pair.type, pair.from, old_size, &why) && same_text({.data = why.text, .length = why.length}, "`holder` has no default: it holds a value of the interface `sized`"));
    const uint8_t right = pair.from[0];
    pair.from[0] = 2;
    PYCO_SCRIPT_CHECK(context, !copy_across(running, pair.new_program, pair.type, pair.to, size, pair.old_program, pair.type, pair.from, old_size, &why) && strstr(why.text, "the old value") != nullptr);
    pair.from[0] = right;
    for (uint32_t byte = 0; byte < size; byte++)
    {
        PYCO_SCRIPT_CHECK(context, pair.to[byte] == _UNTOUCHED);
    }
    // A result whose error the new program begins as nothing: it stays as it began, in a field and in an element, and
    // is told; its other side goes as ever (AQ747).
    {
        program_t *programs[] = {_program_of(context, "fault :: struct { why string }\nfailing :: function() int or fault {\n    fail fault { .why = \"w\" }\n}\nstate :: struct { r int or fault, l [](int or fault), good int or fault }\nmake :: function() state {\n    return state { .r = failing(), .l = [failing(), 3], .good = 4 }\n}\n", false),
                                 _program_of(context, "able :: interface { run :: function() }\nfault :: struct { why string, cause able }\nstate :: struct { r int or fault = 5, l [](int or fault), good int or fault }\nsum :: function(&v state) int {\n    return (v.r ?? 1000) + 10 * (v.l[0] ?? 1000) + 100 * (v.l[1] ?? 1000) + 1000 * (v.good ?? 1000)\n}\n", false)};
        const host_type_t state = type_spelled("main.state");
        const uint32_t sizes[] = {layout_of(programs[0], state).size, layout_of(programs[1], state).size};
        void *const values[] = {core::allocate(context->allocator, sizes[0], MAXIMUM_ALIGNMENT), core::allocate(context->allocator, sizes[1], MAXIMUM_ALIGNMENT)};
        const argument_t making[] = {{.address = values[0], .size = sizes[0], .kind = argument_kind_t::value}};
        PYCO_SCRIPT_CHECK(context, call(running, find(programs[0], "make", "function() main.state"), making, 1) == call_status_t::returned);
        const bool crossed = copy_across(running, programs[1], state, values[1], sizes[1], programs[0], state, values[0], sizes[0], &why);
        PYCO_SCRIPT_CHECK(context, crossed && same_text({.data = why.text, .length = why.length}, "the new program has no place for `r` and 1 other place"));
        int32_t sum = 0;
        const argument_t summing[] = {{.address = values[1], .size = sizes[1], .kind = argument_kind_t::owned}, _of(&sum)};
        PYCO_SCRIPT_CHECK(context, call(running, find(programs[1], "sum", "function(&v main.state) int"), summing, 2) == call_status_t::returned && sum == 5 + 0 + 300 + 4000);
        PYCO_SCRIPT_CHECK(context, destroy(running, programs[1], state, values[1], sizes[1]));
        release_results(running);
        for (uint32_t index = 0; index < 2; index++)
        {
            core::free(context->allocator, values[index], sizes[index], MAXIMUM_ALIGNMENT);
            destroy(programs[index]);
        }
    }
    // What is left may be the value itself: a type of another kind, a case that is gone.
    static const char *const WHOLE[][3] = {{"kind :: enum { a, b }\ntake :: function(k kind) {\n}\ngive :: function() kind {\n    return kind.b\n}\n", "kind :: enum { a, c }\ntake :: function(k kind) {\n}\n", "the new program has no place for the value itself"},
                                           {"kind :: enum { a, b }\ntake :: function(k kind) {\n}\ngive :: function() kind {\n    return kind.b\n}\n", "kind :: struct { x int = 4 }\ntake :: function(k kind) {\n}\n", "the new program has no place for the value itself"},
                                           {"kind :: enum { a, b }\ntake :: function(k kind) {\n}\ngive :: function() kind {\n    return kind.a\n}\n", "kind :: struct { x int = 4 }\ntake :: function(k kind) {\n}\n", ""}};
    for (const char *const(&each)[3] : WHOLE)
    {
        program_t *programs[] = {_program_of(context, each[0], false), _program_of(context, each[1], false)};
        const host_type_t kind = type_spelled("main.kind");
        int32_t given = 0;
        int32_t made = -1;
        const argument_t giving[] = {_of(&given)};
        PYCO_SCRIPT_CHECK(context, call(running, find(programs[0], "give", "function() main.kind"), giving, 1) == call_status_t::returned);
        const bool crossed = copy_across(running, programs[1], kind, &made, sizeof(made), programs[0], kind, &given, sizeof(given), &why);
        const bool told = crossed && same_text({.data = why.text, .length = why.length}, each[2]) && made == (strstr(each[1], "struct") != nullptr ? 4 : 0);
        if (!told)
        {
            printf("crossed %u to %d: %.*s\n", crossed ? 1u : 0u, made, static_cast<int>(why.length), why.text);
        }
        PYCO_SCRIPT_CHECK(context, told);
        destroy(programs[0]);
        destroy(programs[1]);
    }
    // A program without its declarations, on either side: a payload's fields have their names nowhere else.
    for (uint32_t side = 0; side < 2; side++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *bare = nullptr;
        compile_options_t options = {};
        options.without_declarations = true;
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of("state :: struct { a bool, b string }\nput :: function(&mutable v state) {\n    v = v\n}\n"), options, &bare) == compiled_t::compiled);
        destroy(compiler);
        const program_t *const programs[] = {side == 0 ? bare : pair.new_program, side == 0 ? pair.old_program : bare};
        PYCO_SCRIPT_CHECK(context, !copy_across(running, programs[0], pair.type, pair.to, side == 0 ? old_size : size, programs[1], pair.type, pair.from, old_size, &why) &&
                                       same_text({.data = why.text, .length = why.length}, side == 0 ? "the new program was compiled without its declarations, which say what its values are" : "the old program was compiled without its declarations, which say what its values are"));
        destroy(bare);
    }
    // One that asks for no reason, and the same program on both sides.
    PYCO_SCRIPT_CHECK(context, copy_across(running, pair.new_program, pair.type, pair.to, size, pair.old_program, pair.type, pair.from, old_size) && _shows(running, pair, "state { .a = true }", "no reason asked"));
    uint8_t *again = static_cast<uint8_t *>(core::allocate(context->allocator, old_size, MAXIMUM_ALIGNMENT));
    PYCO_SCRIPT_CHECK(context, copy_across(running, pair.old_program, pair.type, again, old_size, pair.old_program, pair.type, pair.from, old_size, &why) && why.length == 0 && memcmp(again, pair.from, sizeof(bool)) == 0);
    PYCO_SCRIPT_CHECK(context, destroy(running, pair.old_program, pair.type, again, old_size) && destroy(running, pair.old_program, pair.type, pair.from, old_size));
    core::free(context->allocator, again, old_size, MAXIMUM_ALIGNMENT);
    _end(context, &pair);
    destroy(running);
}

void a_wrong_byte_crosses_nowhere(test::context_t *context)
{
    // One byte at a time of a value with no block of its own made 0xFF: refused where its type has no such value, an
    // optional's `there`, an enum's number, a tag, a result's among them, and a `bool`, and nothing written; crossed
    // anywhere else.
    static const carried_t FLAT = {"flat", "kind :: enum { a, b }\nshape :: enum { dot, circle(radius int) }\nstate :: struct { a ?int, b kind, c shape, d [2]bool, n int, r int or int }", "state { .a = 5, .b = kind.b, .c = shape.circle(3), .d = [true, false], .n = 7, .r = 9 }",
                                   "kind :: enum { b, a }\nshape :: enum { circle(radius int), dot }\nstate :: struct { n int, a ?int, b kind, c shape, d [2]bool, r int or int }", "state { .n = 7, .a = 5, .b = kind.b, .c = shape.circle(3), .d = [true, false], .r = ok(9) }", ""};
    context_t *running = create_context({.allocator = context->allocator});
    pair_t pair = {};
    PYCO_SCRIPT_REQUIRE(context, _begin(context, running, FLAT, false, &pair));
    uint32_t refused = 0;
    for (uint32_t byte = 0; byte < pair.old_layout.size; byte++)
    {
        const uint8_t was = pair.from[byte];
        pair.from[byte] = 0xFF;
        memset(pair.to, _UNTOUCHED, pair.new_layout.size);
        reason_t why = {};
        const bool crossed = copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size, &why);
        bool untouched = true;
        for (uint32_t at = 0; at < pair.new_layout.size; at++)
        {
            untouched = untouched && pair.to[at] == _UNTOUCHED;
        }
        PYCO_SCRIPT_CHECK(context, crossed ? !untouched : untouched && strstr(why.text, "the old value") != nullptr);
        refused += crossed ? 0 : 1;
        pair.from[byte] = was;
    }
    if (refused != 1 + 4 + 4 + 2 + 4)
    {
        printf("%u bytes refused\n", refused);
    }
    PYCO_SCRIPT_CHECK(context, refused == 1 + 4 + 4 + 2 + 4);
    PYCO_SCRIPT_CHECK(context, copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size) && _shows(running, pair, FLAT.shown, FLAT.name));
    _end(context, &pair);
    destroy(running);
}

namespace
{
    // What a host's function gives the call: a value of one program made anew in another, while an entry runs.
    struct reloading_t
    {
        const pair_t *pair;
        reason_t why;
        bool crossed;
    };
} // namespace

static void _reloads(host_call_t *call, void *data)
{
    reloading_t *reloading = static_cast<reloading_t *>(data);
    const pair_t &pair = *reloading->pair;
    reloading->crossed = copy_across(context_of(call), pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size, &reloading->why);
}

void a_value_crosses_inside_an_entry_of_its_context(test::context_t *context)
{
    // W12: a host's function called by an entry makes it too, and where the entry has an allocator of its own, whose
    // memory the value would keep, it is refused.
    static const carried_t TEXTS = {"inside", "state :: struct { a string, b []string }", "state { .a = \"one\", .b = [\"two\"] }", "state :: struct { b []string, a string }", "state { .b = [\"two\"], .a = \"one\" }", ""};
    reloading_t reloading = {};
    host_t *host = create_host(context->allocator);
    const function_row_t reloads = {.name = "reload", .signature = "function()", .called = _reloads, .function_data = &reloading, .effect = effect_t::writes};
    PYCO_SCRIPT_CHECK(context, add_function(add_module(host, "scene"), &reloads) && is_valid(host));
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *calling = nullptr;
    compile_options_t options = {.host = host};
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of("import scene\n\nrun :: function() {\n    scene.reload()\n}\n"), options, &calling) == compiled_t::compiled);
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, calling != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator}; // the context's, and not the entry's
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    pair_t pair = {};
    PYCO_SCRIPT_REQUIRE(context, _begin(context, running, TEXTS, false, &pair));
    reloading.pair = &pair;
    const function_t run = find(calling, "run", "function()");
    const call_options_t apart = {.run_allocator = context->allocator, .step_budget = 0};
    PYCO_SCRIPT_CHECK(context, call(running, run, nullptr, 0, apart) == call_status_t::returned && !reloading.crossed && pair.to[0] == _UNTOUCHED && strstr(reloading.why.text, "has an allocator of its own") != nullptr);
    PYCO_SCRIPT_CHECK(context, call(running, run, nullptr, 0) == call_status_t::returned && reloading.crossed && _shows(running, pair, TEXTS.shown, TEXTS.name));
    PYCO_SCRIPT_CHECK(context, destroy(running, pair.new_program, pair.type, pair.to, pair.new_layout.size) && destroy(running, pair.old_program, pair.type, pair.from, pair.old_layout.size));
    _end(context, &pair);
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(calling);
    destroy(host);
}

void a_value_nests_as_deep_as_its_data(test::context_t *context)
{
    // A list of one inside another, far past what a call for each would leave of the native stack; and as many elements
    // side by side.
    constexpr uint32_t DEPTH = 200000;
    char made[512];
    snprintf(made, sizeof(made), "grown(%u)", DEPTH);
    const carried_t DEEP = {"deep", "node :: struct { n int, kids []node, gone int }\nstate :: struct { root node, wide []node }\ngrown :: function(depth int) state {\n    at := node { .n = 0 }\n    for i in 1 ..= depth {\n        at = node { .n = i, .kids = [at], .gone = 1 }\n    }\n    wide := []node{}\n    for i in 0 ..< depth {\n        wide.push(node { .n = i })\n    }\n    return state { .root = at, .wide = wide }\n}",
                            made,
                            "node :: struct { kids []node, n int, more int8 = 3 }\nstate :: struct { wide []node, root node }\nsummed :: function(&v state) string {\n    total := int64(0)\n    at := v.root\n    while at.kids.length() > 0 {\n        total += int64(at.n) + int64(at.more)\n        at = at.kids[0]\n    }\n    for each in v.wide {\n        total += int64(each.n)\n    }\n    return \"{total}\"\n}",
                            "", ""};
    context_t *running = create_context({.allocator = context->allocator});
    pair_t pair = {};
    PYCO_SCRIPT_REQUIRE(context, _begin(context, running, DEEP, false, &pair));
    PYCO_SCRIPT_CHECK(context, copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size));
    PYCO_SCRIPT_CHECK(context, destroy(running, pair.old_program, pair.type, pair.from, pair.old_layout.size));
    string_t shown = {};
    const argument_t showing[] = {{.address = pair.to, .size = pair.new_layout.size, .kind = argument_kind_t::owned}, _of(&shown)};
    char expected[32];
    snprintf(expected, sizeof(expected), "%llu", static_cast<unsigned long long>(uint64_t{DEPTH} * (DEPTH + 1) / 2 + uint64_t{DEPTH} * 3 + uint64_t{DEPTH} * (DEPTH - 1) / 2));
    PYCO_SCRIPT_CHECK(context, call(running, find(pair.new_program, "summed", "function(&v main.state) string"), showing, 2) == call_status_t::returned && same_text(text_of(shown), expected));
    PYCO_SCRIPT_CHECK(context, destroy(running, pair.new_program, pair.type, pair.to, pair.new_layout.size));
    _end(context, &pair);
    destroy(running);
}

namespace
{
    struct widening_t
    {
        core::string_builder_t text;
        context_t *running;
    };
} // namespace

// `count` cases of an enum, `count` fields of a struct, and an array of as many values, each of the last case: made
// anew in the same program compiled again. The compiles and the old value aren't timed.
static bool _crosses_wide(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    widening_t *widening = static_cast<widening_t *>(user_data);
    core::string_builder_t *text = &widening->text;
    char line[96];
    core::clear(text);
    for (uint32_t kind = 0; kind < 2; kind++)
    {
        PYCO_SCRIPT_UNUSED(core::append(text, core::text(kind == 0 ? "kind :: enum {\n" : "wide :: struct {\n")));
        for (uint32_t part = 0; part < count; part++)
        {
            snprintf(line, sizeof(line), "    m%u%s,\n", part, kind == 0 ? "" : " int8");
            PYCO_SCRIPT_UNUSED(core::append(text, core::text(line)));
        }
        PYCO_SCRIPT_UNUSED(core::append(text, core::text("}\n")));
    }
    snprintf(line, sizeof(line), "    for i in 0 ..< %u {\n        made.list.push(kind.m%u)\n    }\n", count, count - 1);
    PYCO_SCRIPT_UNUSED(core::append(text, core::text("state :: struct { list []kind, one wide }\nmake :: function() state {\n    made := state{}\n")) && core::append(text, core::text(line)) && core::append(text, core::text("    return made\n}\n")));
    program_t *programs[2] = {_program_of(context, core::c_string(text), false), _program_of(context, core::c_string(text), false)};
    const host_type_t type = type_spelled("main.state");
    const uint32_t size = layout_of(programs[0], type).size;
    uint8_t *values[2] = {static_cast<uint8_t *>(core::allocate(context->allocator, size, MAXIMUM_ALIGNMENT)), static_cast<uint8_t *>(core::allocate(context->allocator, size, MAXIMUM_ALIGNMENT))};
    const argument_t making[] = {{.address = values[0], .size = size, .kind = argument_kind_t::value}};
    bool right = call(widening->running, find(programs[0], "make", "function() main.state"), making, 1) == call_status_t::returned;
    const clock_t started = clock();
    right = right && copy_across(widening->running, programs[1], type, values[1], size, programs[0], type, values[0], size);
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    right = right && destroy(widening->running, programs[1], type, values[1], size);
    release_results(widening->running);
    for (uint32_t index = 0; index < 2; index++)
    {
        core::free(context->allocator, values[index], size, MAXIMUM_ALIGNMENT);
        destroy(programs[index]);
    }
    return right;
}

// A chain of `count` nodes, the last alone with what the new program has no place for, told of by its path.
static bool _crosses_deep(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    widening_t *widening = static_cast<widening_t *>(user_data);
    char text[512];
    snprintf(text, sizeof(text), "node :: struct { kids []node, gone int }\nmake :: function() node {\n    at := node { .gone = 1 }\n    for i in 1 ..< %u {\n        at = node { .kids = [at] }\n    }\n    return at\n}\n", count);
    program_t *programs[2] = {_program_of(context, text, false), _program_of(context, "node :: struct { kids []node }\nput :: function(n node) {\n}\n", false)};
    const host_type_t type = type_spelled("main.node");
    struct node_t
    {
        void *kids;
        int32_t gone;
    };
    node_t from = {};
    void *to = nullptr;
    const argument_t making[] = {{.address = &from, .size = sizeof(from), .kind = argument_kind_t::value}};
    bool right = call(widening->running, find(programs[0], "make", "function() main.node"), making, 1) == call_status_t::returned;
    reason_t why = {};
    const clock_t started = clock();
    right = right && copy_across(widening->running, programs[1], type, &to, sizeof(to), programs[0], type, &from, sizeof(from), &why);
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    right = right && strstr(why.text, "no place for `kids[].kids[]") != nullptr && destroy(widening->running, programs[1], type, &to, sizeof(to));
    release_results(widening->running);
    destroy(programs[0]);
    destroy(programs[1]);
    return right;
}

void a_crossing_grows_with_what_it_carries(test::context_t *context)
{
    // The names of two types matched, and a case found by its number, by no walk over the others.
    widening_t widening = {.text = {.bytes = {.allocator = context->allocator}}, .running = create_context({.allocator = context->allocator})};
    static const char *const PHASES[] = {"an array of an enum's values and a struct crossed, as many cases and fields as elements"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, PHASES, 1, _crosses_wide, &widening, 32000));
    // And a path as long as its value is deep, whose words are cut and whose links are each met once (AQ746).
    static const char *const DEEP[] = {"a chain crossed whose last has a field that is gone"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, DEEP, 1, _crosses_deep, &widening, 32000));
    destroy(widening.running);
    core::destroy(&widening.text);
}

// ---- drawn pairs
// --------------------------------------------------------------------------------------------------------

namespace
{
    enum class drawn_t : uint32_t
    {
        integer = 0,
        long_integer,
        decimal,
        boolean,
        text,
        distinct, // over `int`
        structure,
        enumeration, // of numbers, or with payloads
        array,
        fixed,
        optional,
        map,
    };

    constexpr uint32_t PARTS_MOST = 6;
    constexpr uint32_t NO_TYPE = UINT32_MAX;

    // A type of either program. A struct's fields and an enum's cases by name, a case's payload a struct of no name; a
    // map's key first, then its value.
    struct drawn_type_t
    {
        drawn_t kind;
        uint32_t number; // its name's; a fixed array's length
        uint32_t count;
        uint32_t part[PARTS_MOST];  // NO_TYPE for a case with no payload
        uint32_t named[PARTS_MOST]; // `p7`
        uint32_t given[PARTS_MOST]; // a field's initializer, a value, or NO_TYPE
        bool payloads;
    };

    // A value of one: a number, a text's `t7` or nothing for 0, a `true`, an enum's case by its place; its parts, a
    // map's keys beside.
    struct drawn_value_t
    {
        uint32_t number;
        uint32_t count;
        uint32_t part[PARTS_MOST];
        uint32_t key[PARTS_MOST];
    };

    struct pair_drawing_t
    {
        test::random_t random;
        core::array_t<drawn_type_t> types;
        core::array_t<drawn_value_t> values;
        core::string_builder_t source[2]; // the old program's types and the new one's
        core::string_builder_t told[32];  // the places left, in the order the old value has them
        uint32_t told_count;
        uint32_t names;
    };
} // namespace

static uint32_t _below(pair_drawing_t *drawing, uint32_t bound)
{
    return test::below(&drawing->random, bound);
}

static uint32_t _add_type(pair_drawing_t *drawing, const drawn_type_t &type)
{
    PYCO_SCRIPT_UNUSED(core::push(&drawing->types, type));
    return drawing->types.count - 1;
}

static uint32_t _add_value(pair_drawing_t *drawing, const drawn_value_t &value)
{
    PYCO_SCRIPT_UNUSED(core::push(&drawing->values, value));
    return drawing->values.count - 1;
}

static void _add(core::string_builder_t *out, const char *text)
{
    PYCO_SCRIPT_UNUSED(core::append(out, core::text(text)));
}

static void _add_numbered(core::string_builder_t *out, const char *text, uint32_t number)
{
    _add(out, text);
    PYCO_SCRIPT_UNUSED(core::append_unsigned(out, number));
}

static void _spell(const pair_drawing_t *drawing, uint32_t index, core::string_builder_t *out)
{
    const drawn_type_t &type = drawing->types.data[index];
    static const char *const PLAIN[] = {"int", "int64", "float", "bool", "string"};
    switch (type.kind)
    {
    case drawn_t::integer:
    case drawn_t::long_integer:
    case drawn_t::decimal:
    case drawn_t::boolean:
    case drawn_t::text:
        _add(out, PLAIN[static_cast<uint32_t>(type.kind)]);
        break;
    case drawn_t::distinct:
        _add_numbered(out, "d", type.number);
        break;
    case drawn_t::structure:
        if (type.number == 0)
        {
            _add(out, "state");
            break;
        }
        _add_numbered(out, "s", type.number);
        break;
    case drawn_t::enumeration:
        _add_numbered(out, "e", type.number);
        break;
    case drawn_t::array:
        _add(out, "[]");
        _spell(drawing, type.part[0], out);
        break;
    case drawn_t::fixed:
        _add_numbered(out, "[", type.number);
        _add(out, "]");
        _spell(drawing, type.part[0], out);
        break;
    case drawn_t::optional:
        _add(out, "?");
        _spell(drawing, type.part[0], out);
        break;
    case drawn_t::map:
        _add(out, "[");
        _spell(drawing, type.part[0], out);
        _add(out, ": ");
        _spell(drawing, type.part[1], out);
        _add(out, "]");
        break;
    }
}

// A value in the language's text form, which is also how a program writes it.
static void _show(const pair_drawing_t *drawing, uint32_t index, uint32_t held, core::string_builder_t *out)
{
    const drawn_type_t &type = drawing->types.data[index];
    const drawn_value_t &value = drawing->values.data[held];
    switch (type.kind)
    {
    case drawn_t::integer:
    case drawn_t::long_integer:
        _add_numbered(out, "", value.number);
        break;
    case drawn_t::decimal:
        _add_numbered(out, "", value.number);
        _add(out, value.number == 0 ? ".0" : ".5");
        break;
    case drawn_t::boolean:
        _add(out, value.number == 0 ? "false" : "true");
        break;
    case drawn_t::text:
        _add(out, "\"");
        if (value.number != 0)
        {
            _add_numbered(out, "t", value.number);
        }
        _add(out, "\"");
        break;
    case drawn_t::distinct:
        _spell(drawing, index, out);
        _add_numbered(out, "(", value.number);
        _add(out, ")");
        break;
    case drawn_t::structure:
        _spell(drawing, index, out);
        for (uint32_t field = 0; field < type.count; field++)
        {
            _add_numbered(out, field == 0 ? " { .p" : ", .p", type.named[field]);
            _add(out, " = ");
            _show(drawing, type.part[field], value.part[field], out);
        }
        _add(out, " }");
        break;
    case drawn_t::enumeration:
        _spell(drawing, index, out);
        _add_numbered(out, ".p", type.named[value.number]);
        if (type.part[value.number] != NO_TYPE)
        {
            const drawn_type_t &payload = drawing->types.data[type.part[value.number]];
            for (uint32_t field = 0; field < payload.count; field++)
            {
                _add(out, field == 0 ? "(" : ", ");
                _show(drawing, payload.part[field], drawing->values.data[value.part[0]].part[field], out);
            }
            _add(out, ")");
        }
        break;
    case drawn_t::array:
    case drawn_t::map:
        if (value.count == 0)
        {
            _spell(drawing, index, out);
            _add(out, "{}");
            break;
        }
        [[fallthrough]];
    case drawn_t::fixed:
        for (uint32_t each = 0; each < value.count; each++)
        {
            _add(out, each == 0 ? "[" : ", ");
            if (type.kind == drawn_t::map)
            {
                _show(drawing, type.part[0], value.key[each], out);
                _add(out, ": ");
            }
            _show(drawing, type.part[type.kind == drawn_t::map ? 1 : 0], value.part[each], out);
        }
        _add(out, "]");
        break;
    case drawn_t::optional:
        if (value.count == 0)
        {
            _add(out, "none");
            break;
        }
        _show(drawing, type.part[0], value.part[0], out);
        break;
    }
}

static uint32_t _draw_value(pair_drawing_t *drawing, uint32_t index);

// A type declared in its program's text, once what it is made of is.
static uint32_t _declared(pair_drawing_t *drawing, uint32_t side, const drawn_type_t &type)
{
    core::string_builder_t *out = &drawing->source[side];
    const uint32_t made = _add_type(drawing, type);
    _spell(drawing, made, out);
    if (type.kind == drawn_t::distinct)
    {
        _add(out, " :: distinct int\n");
        return made;
    }
    _add(out, type.kind == drawn_t::structure ? " :: struct { " : " :: enum { ");
    for (uint32_t part = 0; part < type.count; part++)
    {
        _add_numbered(out, part == 0 ? "p" : ", p", type.named[part]);
        if (type.kind == drawn_t::structure)
        {
            _add(out, " ");
            _spell(drawing, type.part[part], out);
            if (type.given[part] != NO_TYPE)
            {
                _add(out, " = ");
                _show(drawing, type.part[part], type.given[part], out);
            }
        }
        else if (!type.payloads)
        {
            _add_numbered(out, " = ", type.given[part]);
        }
        else if (type.part[part] != NO_TYPE)
        {
            const drawn_type_t payload = drawing->types.data[type.part[part]];
            for (uint32_t field = 0; field < payload.count; field++)
            {
                _add_numbered(out, field == 0 ? "(p" : ", p", payload.named[field]);
                _add(out, " ");
                _spell(drawing, payload.part[field], out);
            }
            _add(out, ")");
        }
    }
    _add(out, " }\n");
    return made;
}

// A type no other is like, `depth` levels of others in it at most; one that can be a map's key where `keyed`.
static uint32_t _draw_type(pair_drawing_t *drawing, uint32_t side, uint32_t depth, bool keyed);

static uint32_t _draw_kind(pair_drawing_t *drawing, uint32_t side, uint32_t depth, bool keyed, drawn_t kind)
{
    drawn_type_t type = {.kind = kind, .number = ++drawing->names, .count = 1, .part = {}, .named = {}, .given = {}, .payloads = false};
    for (uint32_t part = 0; part < PARTS_MOST; part++)
    {
        type.given[part] = NO_TYPE;
        type.part[part] = NO_TYPE;
    }
    switch (kind)
    {
    case drawn_t::integer:
    case drawn_t::long_integer:
    case drawn_t::decimal:
    case drawn_t::boolean:
    case drawn_t::text:
        return _add_type(drawing, type);
    case drawn_t::distinct:
        break;
    case drawn_t::structure:
        type.count = 1 + _below(drawing, 3);
        for (uint32_t field = 0; field < type.count; field++)
        {
            type.part[field] = _draw_type(drawing, side, depth - 1, keyed);
            type.named[field] = ++drawing->names;
            type.given[field] = _below(drawing, 4) == 0 ? _draw_value(drawing, type.part[field]) : NO_TYPE;
        }
        break;
    case drawn_t::enumeration:
        type.count = 1 + _below(drawing, 4);
        type.payloads = depth > 0 && _below(drawing, 2) == 0;
        for (uint32_t one = 0; one < type.count; one++)
        {
            type.named[one] = ++drawing->names;
            type.given[one] = 10 * one + _below(drawing, 10); // its number, where it has no payload
            if (type.payloads && (one == 0 || _below(drawing, 2) == 0))
            {
                drawn_type_t payload = {.kind = drawn_t::structure, .number = 0, .count = 1 + _below(drawing, 2), .part = {}, .named = {}, .given = {}, .payloads = false};
                for (uint32_t field = 0; field < payload.count; field++)
                {
                    payload.part[field] = _draw_type(drawing, side, depth - 1, keyed);
                    payload.named[field] = ++drawing->names;
                    payload.given[field] = NO_TYPE;
                }
                type.part[one] = _add_type(drawing, payload);
            }
        }
        break;
    case drawn_t::array:
    case drawn_t::fixed:
    case drawn_t::optional:
        type.number = 1 + _below(drawing, 3);
        type.part[0] = _draw_type(drawing, side, depth - 1, keyed);
        while (kind == drawn_t::optional && drawing->types.data[type.part[0]].kind == drawn_t::optional)
        {
            type.part[0] = _draw_type(drawing, side, 0, keyed); // `??T` has one `none` for two
        }
        return _add_type(drawing, type);
    case drawn_t::map:
        type.count = 2;
        type.part[0] = _draw_type(drawing, side, depth - 1, true);
        type.part[1] = _draw_type(drawing, side, depth - 1, keyed);
        return _add_type(drawing, type);
    }
    return _declared(drawing, side, type);
}

static uint32_t _draw_type(pair_drawing_t *drawing, uint32_t side, uint32_t depth, bool keyed)
{
    static const drawn_t KEYS[] = {drawn_t::integer, drawn_t::text, drawn_t::long_integer, drawn_t::enumeration, drawn_t::structure};
    if (keyed)
    {
        return _draw_kind(drawing, side, depth, true, KEYS[_below(drawing, depth == 0 ? 4 : PYCO_SCRIPT_COUNT_OF(KEYS))]);
    }
    const uint32_t kind = _below(drawing, depth == 0 ? 7 : 14);
    return _draw_kind(drawing, side, depth, false, kind < 6 ? static_cast<drawn_t>(kind) : kind == 6 ? drawn_t::enumeration : kind < 13 ? static_cast<drawn_t>(kind - 1) : drawn_t::structure);
}

static uint32_t _draw_value(pair_drawing_t *drawing, uint32_t index)
{
    const drawn_type_t type = drawing->types.data[index];
    drawn_value_t value = {.number = _below(drawing, 3) == 0 ? 0 : 1 + _below(drawing, 99), .count = 0, .part = {}, .key = {}};
    switch (type.kind)
    {
    case drawn_t::integer:
    case drawn_t::long_integer:
    case drawn_t::decimal:
    case drawn_t::text:
    case drawn_t::distinct:
        break;
    case drawn_t::boolean:
        value.number = _below(drawing, 2);
        break;
    case drawn_t::structure:
        value.count = type.count;
        break;
    case drawn_t::enumeration:
        value.number = _below(drawing, type.count);
        value.part[0] = type.part[value.number] == NO_TYPE ? 0 : _draw_value(drawing, type.part[value.number]);
        break;
    case drawn_t::array:
    case drawn_t::map:
        value.count = _below(drawing, 4);
        break;
    case drawn_t::fixed:
        value.count = type.number;
        break;
    case drawn_t::optional:
        value.count = _below(drawing, 2);
        break;
    }
    const uint32_t drawn = value.count;
    value.count = 0;
    for (uint32_t each = 0; each < drawn; each++)
    {
        const uint32_t at = value.count;
        value.part[at] = _draw_value(drawing, type.part[type.kind == drawn_t::structure ? each : type.kind == drawn_t::map ? 1 : 0]);
        bool twice = false;
        if (type.kind == drawn_t::map)
        {
            // No key of a map's stands there twice, by the text each has.
            core::string_builder_t shown[2] = {{.bytes = {.allocator = drawing->types.allocator}}, {.bytes = {.allocator = drawing->types.allocator}}};
            value.key[at] = _draw_value(drawing, type.part[0]);
            _show(drawing, type.part[0], value.key[at], &shown[0]);
            for (uint32_t other = 0; other < at; other++)
            {
                core::clear(&shown[1]);
                _show(drawing, type.part[0], value.key[other], &shown[1]);
                twice = twice || core::equal(core::view(&shown[0]), core::view(&shown[1]));
            }
            core::destroy(&shown[0]);
            core::destroy(&shown[1]);
        }
        value.count += twice ? 0 : 1;
    }
    return _add_value(drawing, value);
}

// ---- a type of the new program, from one of the old
// -----------------------------------------------------------------------

static uint32_t _changed(pair_drawing_t *drawing, uint32_t index, uint32_t depth, bool keyed);

// The named parts of a struct, a payload or an enum: some gone, some renamed, some new, in another order.
static void _change_parts(pair_drawing_t *drawing, drawn_type_t *type, uint32_t depth, bool keyed, bool cases)
{
    drawn_type_t made = *type;
    made.count = 0;
    for (uint32_t part = 0; part < type->count; part++)
    {
        const uint32_t luck = _below(drawing, 12);
        if (luck == 0 && type->count > 1)
        {
            continue;
        }
        made.named[made.count] = luck == 1 ? ++drawing->names : type->named[part];
        made.part[made.count] = type->part[part] == NO_TYPE || cases ? type->part[part] : _changed(drawing, type->part[part], depth, keyed);
        made.count++;
    }
    if (made.count == 0 || (made.count < PARTS_MOST && _below(drawing, 3) == 0))
    {
        made.named[made.count] = ++drawing->names;
        made.part[made.count] = cases ? NO_TYPE : _draw_type(drawing, 1, depth == 0 ? 0 : depth - 1, keyed);
        made.count++;
    }
    for (uint32_t part = made.count - 1; part > 0; part--)
    {
        const uint32_t other = _below(drawing, part + 1);
        const uint32_t named = made.named[part];
        const uint32_t held = made.part[part];
        made.named[part] = made.named[other];
        made.part[part] = made.part[other];
        made.named[other] = named;
        made.part[other] = held;
    }
    *type = made;
}

static uint32_t _changed(pair_drawing_t *drawing, uint32_t index, uint32_t depth, bool keyed)
{
    drawn_type_t type = drawing->types.data[index];
    if (_below(drawing, 12) == 0)
    {
        return _draw_type(drawing, 1, depth, keyed);
    }
    if (type.number != 0 && type.kind != drawn_t::fixed)
    {
        type.number = ++drawing->names;
    }
    switch (type.kind)
    {
    case drawn_t::integer:
    case drawn_t::distinct:
        return keyed ? _add_type(drawing, type) : _draw_kind(drawing, 1, 0, false, _below(drawing, 2) == 0 ? drawn_t::integer : drawn_t::distinct);
    case drawn_t::long_integer:
    case drawn_t::decimal:
    case drawn_t::boolean:
    case drawn_t::text:
        return _add_type(drawing, type);
    case drawn_t::structure:
        _change_parts(drawing, &type, depth, keyed, false);
        for (uint32_t field = 0; field < type.count; field++)
        {
            type.given[field] = _below(drawing, 4) == 0 ? _draw_value(drawing, type.part[field]) : NO_TYPE;
        }
        break;
    case drawn_t::enumeration:
        _change_parts(drawing, &type, depth, keyed, true);
        type.payloads = type.payloads || (depth > 0 && _below(drawing, 4) == 0);
        for (uint32_t one = 0; one < type.count; one++)
        {
            type.given[one] = 90 - 10 * one + _below(drawing, 10);
            const bool had = type.part[one] != NO_TYPE;
            if (had && _below(drawing, 8) != 0)
            {
                drawn_type_t payload = drawing->types.data[type.part[one]];
                _change_parts(drawing, &payload, depth, keyed, false);
                for (uint32_t &given : payload.given)
                {
                    given = NO_TYPE;
                }
                type.part[one] = _add_type(drawing, payload);
                continue;
            }
            type.part[one] = NO_TYPE;
            if (!had && type.payloads && _below(drawing, 4) == 0)
            {
                drawn_type_t payload = {.kind = drawn_t::structure, .number = 0, .count = 1, .part = {_draw_type(drawing, 1, 0, keyed)}, .named = {++drawing->names}, .given = {NO_TYPE}, .payloads = false};
                type.part[one] = _add_type(drawing, payload);
            }
        }
        // An enum with a payload in no case has its numbers written.
        type.payloads = false;
        for (uint32_t one = 0; one < type.count; one++)
        {
            type.payloads = type.payloads || type.part[one] != NO_TYPE;
        }
        break;
    case drawn_t::fixed:
        type.number = _below(drawing, 3) == 0 ? 1 + _below(drawing, 4) : type.number;
        type.part[0] = _changed(drawing, type.part[0], depth, keyed);
        return _add_type(drawing, type);
    case drawn_t::array:
        type.part[0] = _changed(drawing, type.part[0], depth, keyed);
        return _add_type(drawing, type);
    case drawn_t::optional:
        type.part[0] = _changed(drawing, type.part[0], depth, keyed);
        return drawing->types.data[type.part[0]].kind == drawn_t::optional ? type.part[0] : _add_type(drawing, type);
    case drawn_t::map:
        type.part[0] = _changed(drawing, type.part[0], depth, true);
        type.part[1] = _changed(drawing, type.part[1], depth, keyed);
        return _add_type(drawing, type);
    }
    return _declared(drawing, 1, type);
}

// ---- what a value becomes, by the stage's rules alone
// ---------------------------------------------------------------------

static uint32_t _default(pair_drawing_t *drawing, uint32_t index)
{
    const drawn_type_t type = drawing->types.data[index];
    drawn_value_t value = {.number = 0, .count = 0, .part = {}, .key = {}};
    if (type.kind == drawn_t::structure || type.kind == drawn_t::fixed)
    {
        value.count = type.kind == drawn_t::fixed ? type.number : type.count;
        for (uint32_t part = 0; part < value.count; part++)
        {
            const bool given = type.kind == drawn_t::structure && type.given[part] != NO_TYPE;
            value.part[part] = given ? type.given[part] : _default(drawing, type.part[type.kind == drawn_t::fixed ? 0 : part]);
        }
    }
    value.part[0] = type.kind == drawn_t::enumeration && type.part[0] != NO_TYPE ? _default(drawing, type.part[0]) : value.part[0];
    return _add_value(drawing, value);
}

static uint32_t _part_named(const drawn_type_t &type, uint32_t name)
{
    for (uint32_t part = 0; part < type.count; part++)
    {
        if (type.named[part] == name)
        {
            return part;
        }
    }
    return NO_TYPE;
}

static drawn_t _kind_under(const drawn_type_t &type)
{
    return type.kind == drawn_t::distinct ? drawn_t::integer : type.kind;
}

// Whether every part of a key's old type has its place in the new one.
static bool _keeps_keys(const pair_drawing_t *drawing, uint32_t index, uint32_t old_index)
{
    const drawn_type_t &type = drawing->types.data[index];
    const drawn_type_t &old = drawing->types.data[old_index];
    bool kept = _kind_under(type) == _kind_under(old);
    for (uint32_t part = 0; part < old.count && kept && (type.kind == drawn_t::structure || type.kind == drawn_t::enumeration); part++)
    {
        const uint32_t place = _part_named(type, old.named[part]);
        if (type.kind == drawn_t::structure)
        {
            kept = place != NO_TYPE && _keeps_keys(drawing, type.part[place], old.part[part]);
        }
        else if (place != NO_TYPE && old.part[part] != NO_TYPE) // a case that is gone takes its entries with it
        {
            kept = type.part[place] != NO_TYPE && _keeps_keys(drawing, type.part[place], old.part[part]);
        }
    }
    return kept;
}

static bool _goes(const pair_drawing_t *drawing, uint32_t index, uint32_t old_index)
{
    const drawn_type_t &type = drawing->types.data[index];
    const drawn_type_t &old = drawing->types.data[old_index];
    if (_kind_under(type) != _kind_under(old))
    {
        return false;
    }
    if (type.kind == drawn_t::map)
    {
        return _keeps_keys(drawing, type.part[0], old.part[0]) && _goes(drawing, type.part[1], old.part[1]);
    }
    const bool one = type.kind == drawn_t::array || type.kind == drawn_t::fixed || type.kind == drawn_t::optional;
    return !one || _goes(drawing, type.part[0], old.part[0]);
}

static bool _holds_any(const pair_drawing_t *drawing, uint32_t index, uint32_t held)
{
    const drawn_type_t &type = drawing->types.data[index];
    const drawn_value_t &value = drawing->values.data[held];
    bool any = type.kind == drawn_t::array || type.kind == drawn_t::map || type.kind == drawn_t::optional ? value.count > 0 : type.kind != drawn_t::structure && type.kind != drawn_t::fixed && value.number != 0;
    for (uint32_t part = 0; part < value.count && !any; part++)
    {
        any = _holds_any(drawing, type.part[type.kind == drawn_t::structure ? part : 0], value.part[part]);
    }
    return any || (type.kind == drawn_t::enumeration && type.part[value.number] != NO_TYPE && _holds_any(drawing, type.part[value.number], value.part[0]));
}

// A part that nothing takes, told of where it held something.
static void _tell_left(pair_drawing_t *drawing, core::string_view_t path, bool holds = true)
{
    if (!holds)
    {
        return;
    }
    for (uint32_t place = 0; place < drawing->told_count; place++)
    {
        if (core::equal(core::view(&drawing->told[place]), path))
        {
            return;
        }
    }
    if (drawing->told_count < PYCO_SCRIPT_COUNT_OF(drawing->told))
    {
        PYCO_SCRIPT_UNUSED(core::append(&drawing->told[drawing->told_count++], path));
    }
}

// A key's value, whether or not it held a case that is gone.
static bool _has_gone_case(const pair_drawing_t *drawing, uint32_t index, uint32_t old_index, uint32_t held)
{
    const drawn_type_t &type = drawing->types.data[index];
    const drawn_type_t &old = drawing->types.data[old_index];
    const drawn_value_t &value = drawing->values.data[held];
    if (old.kind == drawn_t::enumeration)
    {
        const uint32_t place = _part_named(type, old.named[value.number]);
        return place == NO_TYPE || (old.part[value.number] != NO_TYPE && _has_gone_case(drawing, type.part[place], old.part[value.number], value.part[0]));
    }
    bool gone = false;
    for (uint32_t part = 0; part < value.count && !gone; part++)
    {
        const uint32_t of = old.kind == drawn_t::structure ? part : 0;
        gone = _has_gone_case(drawing, type.part[old.kind == drawn_t::structure ? _part_named(type, old.named[part]) : 0], old.part[of], value.part[part]);
    }
    return gone;
}

static uint32_t _crossed(pair_drawing_t *drawing, uint32_t index, uint32_t old_index, uint32_t begun, uint32_t held, core::string_builder_t *path)
{
    const drawn_type_t type = drawing->types.data[index];
    const drawn_type_t old = drawing->types.data[old_index];
    const drawn_value_t value = drawing->values.data[held];
    if (!_goes(drawing, index, old_index))
    {
        _tell_left(drawing, core::view(path), _holds_any(drawing, old_index, held));
        return begun;
    }
    const uint32_t here = path->bytes.count;
    drawn_value_t made = drawing->values.data[begun];
    switch (type.kind)
    {
    case drawn_t::integer:
    case drawn_t::long_integer:
    case drawn_t::decimal:
    case drawn_t::boolean:
    case drawn_t::text:
    case drawn_t::distinct:
        return held;
    case drawn_t::structure:
        for (uint32_t part = 0; part < old.count; part++)
        {
            _add_numbered(path, here == 0 ? "p" : ".p", old.named[part]);
            const uint32_t place = _part_named(type, old.named[part]);
            if (place != NO_TYPE)
            {
                made.part[place] = _crossed(drawing, type.part[place], old.part[part], made.part[place], value.part[part], path);
            }
            else
            {
                _tell_left(drawing, core::view(path), _holds_any(drawing, old.part[part], value.part[part]));
            }
            path->bytes.count = here;
        }
        break;
    case drawn_t::enumeration:
    {
        const uint32_t place = _part_named(type, old.named[value.number]);
        if (place == NO_TYPE)
        {
            _tell_left(drawing, core::view(path));
            return begun;
        }
        made = {.number = place, .count = 0, .part = {type.part[place] == NO_TYPE ? 0 : _default(drawing, type.part[place])}, .key = {}};
        if (old.part[value.number] != NO_TYPE)
        {
            _add_numbered(path, here == 0 ? "p" : ".p", old.named[value.number]);
            if (type.part[place] != NO_TYPE)
            {
                made.part[0] = _crossed(drawing, type.part[place], old.part[value.number], made.part[0], value.part[0], path);
            }
            else
            {
                const drawn_type_t payload = drawing->types.data[old.part[value.number]];
                const uint32_t inner = path->bytes.count;
                for (uint32_t field = 0; field < payload.count; field++)
                {
                    _add_numbered(path, ".p", payload.named[field]);
                    _tell_left(drawing, core::view(path), _holds_any(drawing, payload.part[field], drawing->values.data[value.part[0]].part[field]));
                    path->bytes.count = inner;
                }
            }
        }
        break;
    }
    case drawn_t::array:
    case drawn_t::fixed:
        _add(path, "[]");
        made.count = type.kind == drawn_t::array ? value.count : type.number;
        for (uint32_t each = 0; each < value.count; each++)
        {
            if (type.kind == drawn_t::fixed && each >= type.number)
            {
                _tell_left(drawing, core::view(path), _holds_any(drawing, old.part[0], value.part[each]));
                continue;
            }
            const uint32_t first = type.kind == drawn_t::array ? _default(drawing, type.part[0]) : made.part[each];
            made.part[each] = _crossed(drawing, type.part[0], old.part[0], first, value.part[each], path);
        }
        break;
    case drawn_t::optional:
        made.count = value.count;
        made.part[0] = value.count == 0 ? 0 : _crossed(drawing, type.part[0], old.part[0], _default(drawing, type.part[0]), value.part[0], path);
        break;
    case drawn_t::map:
        _add(path, "[]");
        made.count = 0;
        for (uint32_t each = 0; each < value.count; each++)
        {
            if (_has_gone_case(drawing, type.part[0], old.part[0], value.key[each]))
            {
                _tell_left(drawing, core::view(path));
                continue;
            }
            // Nothing of a key's is left behind, so nothing of it is told.
            made.key[made.count] = _crossed(drawing, type.part[0], old.part[0], _default(drawing, type.part[0]), value.key[each], path);
            made.part[made.count] = _crossed(drawing, type.part[1], old.part[1], _default(drawing, type.part[1]), value.part[each], path);
            made.count++;
        }
        break;
    }
    path->bytes.count = here;
    return _add_value(drawing, made);
}

void drawn_values_cross_as_the_rules_say(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    const uint32_t pairs = test::iterations(context, 600);
    uint32_t wrong = 0;
    uint32_t whole = 0;
    uint64_t places = 0;
    for (uint32_t index = 0; index < pairs; index++)
    {
        const allocator_t *allocator = context->allocator;
        pair_drawing_t drawing = {};
        drawing.random = {.state = test::next(&random)};
        drawing.types.allocator = drawing.values.allocator = allocator;
        core::string_builder_t made = {.bytes = {.allocator = allocator}};
        core::string_builder_t shown = {.bytes = {.allocator = allocator}};
        core::string_builder_t path = {.bytes = {.allocator = allocator}};
        core::string_builder_t *const all[] = {&drawing.source[0], &drawing.source[1]};
        for (core::string_builder_t *builder : all)
        {
            builder->bytes.allocator = allocator;
        }
        for (core::string_builder_t &told : drawing.told)
        {
            told.bytes.allocator = allocator;
        }
        // `state` as the old program has it, and what the new one makes of it.
        drawn_type_t state = {.kind = drawn_t::structure, .number = 0, .count = 2 + test::below(&drawing.random, 3), .part = {}, .named = {}, .given = {}, .payloads = false};
        for (uint32_t field = 0; field < PARTS_MOST; field++)
        {
            state.part[field] = field < state.count ? _draw_type(&drawing, 0, 3, false) : NO_TYPE;
            state.named[field] = ++drawing.names;
            state.given[field] = NO_TYPE;
        }
        const uint32_t old_type = _declared(&drawing, 0, state);
        const uint32_t held = _draw_value(&drawing, old_type);
        _change_parts(&drawing, &state, 3, false, false);
        for (uint32_t field = 0; field < state.count; field++)
        {
            state.given[field] = test::below(&drawing.random, 4) == 0 ? _draw_value(&drawing, state.part[field]) : NO_TYPE;
        }
        const uint32_t type = _declared(&drawing, 1, state);
        const uint32_t expected = _crossed(&drawing, type, old_type, _default(&drawing, type), held, &path);
        _show(&drawing, old_type, held, &made);
        _show(&drawing, type, expected, &shown);
        whole += drawing.told_count == 0 ? 1 : 0;
        places += drawing.told_count;
        const carried_t carried = {"a drawn pair", core::c_string(&drawing.source[0]), core::c_string(&made), core::c_string(&drawing.source[1]), core::c_string(&shown), ""};
        core::tracking_allocator_t tracking = {.parent = allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        pair_t pair = {};
        reason_t why = {};
        bool right = _begin(context, running, carried, index % 2 == 0, &pair) && copy_across(running, pair.new_program, pair.type, pair.to, pair.new_layout.size, pair.old_program, pair.type, pair.from, pair.old_layout.size, &why);
        if (right)
        {
            right = destroy(running, pair.old_program, pair.type, pair.from, pair.old_layout.size);
            release_results(running);
            destroy(pair.old_program);
            pair.old_program = nullptr;
            right = _shows(running, pair, carried.shown, carried.name) && right;
            char told[320] = "";
            if (drawing.told_count > 0)
            {
                uint32_t length = static_cast<uint32_t>(snprintf(told, sizeof(told), "the new program has no place for `%s`", core::c_string(&drawing.told[0])));
                length += static_cast<uint32_t>(drawing.told_count > 1 ? snprintf(told + length, sizeof(told) - length, " and %u other place%s", drawing.told_count - 1, drawing.told_count == 2 ? "" : "s") : 0);
            }
            const bool told_right = same_text({.data = why.text, .length = why.length}, told);
            if (!told_right)
            {
                printf("it is told `%.*s`,\nand not `%s`\n", static_cast<int>(why.length), why.text, told);
            }
            right = destroy(running, pair.new_program, pair.type, pair.to, pair.new_layout.size) && told_right && right;
        }
        _end(context, &pair);
        destroy(running);
        right = core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0 && right;
        core::destroy(&tracking);
        if (!right && wrong++ < 3)
        {
            printf("pair %u: %.*s\n%s---\n%s\n---\n%s\n", index, static_cast<int>(why.length), why.text, carried.old_types, carried.made, carried.new_types);
        }
        for (core::string_builder_t *builder : all)
        {
            core::destroy(builder);
        }
        for (core::string_builder_t &told : drawing.told)
        {
            core::destroy(&told);
        }
        core::destroy(&made);
        core::destroy(&shown);
        core::destroy(&path);
        core::destroy(&drawing.types);
        core::destroy(&drawing.values);
    }
    printf("pyco-script-api-tests: drawn pairs: %u crossed, %u of them whole, %llu places told, %u wrong\n", pairs, whole, static_cast<unsigned long long>(places), wrong);
    PYCO_SCRIPT_CHECK(context, wrong == 0 && whole > 0 && places > 0);
}
