// tests/api/own_tests.cpp - values of a script's types in the host's own memory (docs/language/20, "State",
// plans/007-boundary 03-3): copied out of what an entry gave, written over, moved, lent for writing and given back,
// in a drawn order, each held to a model that says what it is by what was done to it; and what each is refused for.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The script's `kept`, as it lies in memory.
    struct kept_t
    {
        string_t name;
        array_t<int32_t> items;
        map_t<string_t, int32_t> seen;
        optional_t<string_t> maybe;
    };

    constexpr uint32_t _SLOTS = 8;
    constexpr uint32_t _STEPS_MOST = 12;

    // What was done to a value since it was empty: `fill` by each of these, one after the other.
    struct history_t
    {
        int32_t steps[_STEPS_MOST];
        uint32_t count;
    };

    struct refused_t
    {
        const char *type;
        uint32_t size;
        const char *why;
    };
} // namespace

static const char *const TEXT = "kept :: struct { name string, items []int, seen [string: int], maybe ?string }\n"
                                "spot :: struct { x float, on bool }\n"
                                "tree :: struct { name string, children []tree }\n\n"
                                "fill :: function(&mutable k kept, n int) {\n    k.items.push(n)\n    k.name += \"x\"\n    k.seen[\"{n}\"] = n\n    k.maybe = \"m{n}\"\n}\n"
                                "filled :: function(k kept, n int) kept {\n    made := k\n    fill(&mutable made, n)\n    return made\n}\n"
                                "show :: function(k kept) string { return \"{k}\" }\n"
                                "moved :: function(s spot) spot { return s }\n"
                                "grown :: function(depth int) tree {\n    if depth == 0 {\n        return tree { .name = \"leaf {depth}\" }\n    }\n    return tree { .name = \"at {depth}\", .children = [grown(depth - 1), grown(depth - 1)] }\n}\n"
                                "names :: function(t tree) string {\n    all := t.name\n    for child in t.children {\n        all += \", \" + names(child)\n    }\n    return all\n}\n";

template <typename T> static argument_t _of(const T *value, argument_kind_t kind = argument_kind_t::value)
{
    return {.address = value, .size = sizeof(T), .kind = kind};
}

static text_t _said(const reason_t &why)
{
    return {.data = why.text, .length = why.length};
}

static program_t *_compiled(test::context_t *context, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program);
    if (compiled != compiled_t::compiled)
    {
        text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

static bool _written(core::string_builder_t *out, const char *text, int32_t number)
{
    bool negative = number < 0;
    return core::append(out, core::text(text)) && (!negative || core::append_byte(out, '-')) && core::append_unsigned(out, negative ? 0u - static_cast<uint32_t>(number) : static_cast<uint32_t>(number));
}

// The text a script gives a `kept` with this history, worked out here.
static bool _expected(core::string_builder_t *out, const history_t &history)
{
    core::clear(out);
    bool kept = core::append(out, core::text("kept { .name = \""));
    for (uint32_t at = 0; at < history.count && kept; at++)
    {
        kept = core::append_byte(out, 'x');
    }
    kept = kept && core::append(out, core::text(history.count == 0 ? "\", .items = []int{}, .seen = [string: int]{}, .maybe = none }" : "\", .items = ["));
    for (uint32_t at = 0; at < history.count && kept; at++)
    {
        kept = _written(out, at == 0 ? "" : ", ", history.steps[at]);
    }
    if (history.count == 0)
    {
        return kept;
    }
    kept = kept && core::append(out, core::text("], .seen = ["));
    uint32_t listed = 0;
    for (uint32_t at = 0; at < history.count && kept; at++)
    {
        bool before = false;
        for (uint32_t earlier = 0; earlier < at; earlier++)
        {
            before = before || history.steps[earlier] == history.steps[at];
        }
        if (!before) // a key stands where it was first put
        {
            kept = _written(out, listed++ == 0 ? "\"" : ", \"", history.steps[at]) && _written(out, "\": ", history.steps[at]);
        }
    }
    return kept && _written(out, "], .maybe = \"m", history.steps[history.count - 1]) && core::append(out, core::text("\" }"));
}

void a_hosts_own_values_are_what_was_done_to_them(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    program_t *program = _compiled(context, test::below(&random, 2) == 0);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const host_type_t type = type_spelled("main.kept");
    PYCO_SCRIPT_CHECK(context, layout_of(program, type).size == sizeof(kept_t) && layout_of(program, type).alignment == alignof(kept_t));
    function_t fill = find(program, "fill", "function(&mutable k kept, n int)");
    function_t filled = find(program, "filled", "function(k kept, n int) kept");
    function_t show = find(program, "show", "function(k kept) string");
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    uint32_t refused = 0;
    for (uint32_t turn = 0; turn < 40; turn++)
    {
        // Every fourth run with one of its allocations refused, which leaves each value as it was.
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = turn % 4 == 3 ? 10 + test::below(&random, 200) : 0};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        kept_t own[_SLOTS] = {};
        history_t histories[_SLOTS] = {};
        bool right = running != nullptr;
        for (uint32_t step = 0; step < 150 && right; step++)
        {
            uint32_t at = test::below(&random, _SLOTS);
            uint32_t other = test::below(&random, _SLOTS);
            const int32_t n = static_cast<int32_t>(test::below(&random, 7)) - 2;
            history_t next = histories[at];
            bool done = false;
            switch (test::below(&random, 6))
            {
            case 0: // written by the script where it stands
            {
                if (next.count == _STEPS_MOST)
                {
                    break;
                }
                next.steps[next.count++] = n;
                const argument_t values[] = {_of(&own[at], argument_kind_t::owned), _of(&n)};
                call_status_t status = call(running, fill, values, 2);
                // A trap between two of its writes leaves a value of its type, and no more is said of which.
                if (status == call_status_t::trapped)
                {
                    right = trap(running).kind == trap_kind_t::out_of_memory && destroy(running, program, type, &own[at], sizeof(kept_t));
                    next = {};
                }
                done = right;
                break;
            }
            case 1: // kept from what an entry gave, in memory that holds nothing
            {
                if (histories[other].count == _STEPS_MOST || !destroy(running, program, type, &own[at], sizeof(kept_t)))
                {
                    break;
                }
                histories[at] = {};
                next = {};
                kept_t given = {};
                const argument_t values[] = {_of(&own[other]), _of(&n), _of(&given)};
                if (call(running, filled, values, 3) == call_status_t::returned)
                {
                    next = histories[other];
                    next.steps[next.count++] = n;
                    right = copy(running, program, type, &own[at], &given, sizeof(kept_t));
                }
                done = true;
                break;
            }
            case 2: // written over by another, or by itself
                done = assign(running, program, type, &own[at], &own[other], sizeof(kept_t));
                next = histories[other];
                break;
            case 3: // written over by what an entry gave
            {
                kept_t given = {};
                const argument_t values[] = {_of(&own[other]), _of(&n), _of(&given)};
                if (histories[other].count < _STEPS_MOST && call(running, filled, values, 3) == call_status_t::returned)
                {
                    next = histories[other];
                    next.steps[next.count++] = n;
                    done = assign(running, program, type, &own[at], &given, sizeof(kept_t));
                }
                break;
            }
            case 4: // moved into a gap
                if (at != other)
                {
                    right = destroy(running, program, type, &own[at], sizeof(kept_t));
                    take(&own[at], &own[other], sizeof(kept_t));
                    next = histories[other];
                    histories[other] = {};
                    done = true;
                }
                break;
            default:
                right = destroy(running, program, type, &own[at], sizeof(kept_t));
                next = {};
                done = true;
                break;
            }
            histories[at] = done ? next : histories[at];
            // Read after each, by an entry that may itself find no memory.
            string_t text = {};
            const argument_t showing[] = {_of(&own[at]), _of(&text)};
            call_status_t status = right ? call(running, show, showing, 2) : call_status_t::none;
            right = right && _expected(&expected, histories[at]) && (status == call_status_t::trapped ? core::refused_count(&tracking) > 0 : same_text(text_of(text), core::c_string(&expected)));
            if (!right)
            {
                printf("turn %u, step %u: status %u, slot %u reads `%.*s`, not `%s`\n", turn, step, static_cast<uint32_t>(status), at, static_cast<int>(text_of(text).length), text_of(text).data, core::c_string(&expected));
            }
        }
        for (uint32_t slot = 0; slot < _SLOTS && running != nullptr; slot++)
        {
            right = destroy(running, program, type, &own[slot], sizeof(kept_t)) && right;
        }
        refused += core::refused_count(&tracking) > 0 ? 1 : 0;
        destroy(running);
        right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&tracking);
        if (!right)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, refused > 0);
    core::destroy(&expected);
    destroy(program);
}

// The program of `text` at a level; null, what the compiler said printed, when there is none.
static program_t *_made_of(test::context_t *context, const char *text, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
    if (compiled != compiled_t::compiled)
    {
        text_t said = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(said.length), said.data);
    }
    destroy(compiler);
    return program;
}

void a_hosts_own_value_begins_as_its_fields_do(test::context_t *context)
{
    // A default of a field's own, of each kind of type, beside a field of the same type without one; one that is zero
    // where its type's isn't; and one struct's over another's. Each the script's `T{}`, as the script writes it.
    static const char *const DEFAULTED = "level :: enum { low = 4, mid = 9, high = 7 }\n"
                                         "wide :: enum uint64 { least, most = 18000000000000000000 }\n"
                                         "meters :: distinct float\n"
                                         "note :: enum { empty, said(text string), placed(at vec3, on bool) }\n"
                                         "fault :: enum { bad, told(text string) }\n"
                                         "cell :: struct { health int = 100, kind int, name string = \"cell\" }\n"
                                         "label :: distinct cell\n"
                                         "late :: enum { first = 5, zero = 0 }\n"
                                         "inner :: struct { a int = 5, b bool = true }\n"
                                         "row :: struct { cells [5]cell, one cell = cell { .kind = 3 }, spin quat }\n\n"
                                         "digit :: function(n int) int or fault {\n    if n < 0 {\n        fail fault.told(\"below {n}\")\n    }\n    return n\n}\n\n"
                                         "all :: struct {\n"
                                         "    on bool = true, off bool, small int8 = -5, large uint64 = 18000000000000000000, x float = -0.0, y float64 = 2.5,\n"
                                         "    text string = \"a text\", none_of_it string, how level = level.high, first level, far wide = wide.most, near wide,\n"
                                         "    long meters = meters(1.5), short meters, said note = note.placed(vec3(1.0, 2.0, 3.0), true), silent note,\n"
                                         "    gives int or fault = digit(5), fails int or fault = digit(-1), rests int or fault,\n"
                                         "    maybe ?string = \"m\", never ?string, items []int = [1, 2, 3], bare []int, seen [string: int] = [\"a\": 1], blank [string: int],\n"
                                         "    at vec3 = vec3(1.0, 0.0, 2.0), here vec3, turn quat = quat{ .x = 1.0 }, still quat, place mat4,\n"
                                         "    mine cell = cell { .health = 0 }, its cell, named label = label(cell { .name = \"\" }), plain label,\n"
                                         "    four [4]int = [4, 3, 2, 1], none_yet [4]int, rows [3]row, levels [2]level = [level.mid, level.low], lows [2]level,\n"
                                         "    nought inner = inner { .a = 0, .b = false }, five inner, unturned quat = quat(0.0, 0.0, 0.0, 0.0), zeroed late = late.zero, begun late,\n"
                                         "    noughts [2]inner = [inner { .a = 0, .b = false }, inner { .a = 0, .b = false }], fives [2]inner\n"
                                         "}\n\n"
                                         "show :: function(&v all) string { return \"{v}\" }\n"
                                         "own :: function() string { return \"{all{}}\" }\n";
    for (uint32_t level = 0; level < 2; level++)
    {
        program_t *program = _made_of(context, DEFAULTED, level == 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        reason_t why = {};
        const host_type_t type = type_spelled("main.all");
        const layout_t layout = layout_of(program, type);
        uint8_t *value = static_cast<uint8_t *>(core::allocate(context->allocator, layout.size, MAXIMUM_ALIGNMENT));
        memset(value, 0xEE, layout.size);
        string_t own = {};
        string_t shown = {};
        const argument_t showing[] = {{.address = value, .size = layout.size, .kind = argument_kind_t::value}, _of(&shown)};
        const argument_t owning[] = {_of(&own)};
        char kept[4096] = {};
        PYCO_SCRIPT_REQUIRE(context, initialize(program, type, value, layout.size, &why) && call(running, find(program, "own", "function() string"), owning, 1) == call_status_t::returned);
        const text_t wanted = {.data = kept, .length = text_of(own).length};
        PYCO_SCRIPT_REQUIRE(context, wanted.length > 1000 && wanted.length < sizeof(kept));
        memcpy(kept, text_of(own).data, wanted.length);
        PYCO_SCRIPT_REQUIRE(context, call(running, find(program, "show", "function(&v main.all) string"), showing, 2) == call_status_t::returned);
        bool same = text_of(shown).length == wanted.length && memcmp(text_of(shown).data, wanted.data, wanted.length) == 0;
        if (!same)
        {
            printf("begins as `%.*s`\nand `all{}` is `%.*s`\n", static_cast<int>(text_of(shown).length), text_of(shown).data, static_cast<int>(wanted.length), wanted.data);
        }
        PYCO_SCRIPT_CHECK(context, same);
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type, value, layout.size, &why));
        core::free(context->allocator, value, layout.size, MAXIMUM_ALIGNMENT);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
}

void a_types_default_takes_its_sources_room(test::context_t *context)
{
    // A struct's default holds what the struct's own text gives, so a program takes no more bytes for a longer array of
    // cells that have one (AQ725); and a value of it begins with each cell at its default.
    uint32_t sizes[2] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        char text[512];
        const uint32_t cells = which == 0 ? 1000 : 1000000;
        snprintf(text, sizeof(text), "cell :: struct { health int = 100, kind int }\nworld :: struct { cells [%u]cell, speed float = 2.0 }\n\nstep :: function(&mutable w world) { w.speed += 1.0 }\n", cells);
        program_t *program = _made_of(context, text, false);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        sizes[which] = bytecode::program(&program->verified)->size;
        const uint32_t size = 8 * cells + 4;
        int32_t *world = static_cast<int32_t *>(core::allocate(context->allocator, size, MAXIMUM_ALIGNMENT));
        reason_t why = {};
        bool right = world != nullptr && initialize(program, type_spelled("main.world"), world, size, &why);
        for (uint32_t cell = 0; cell < cells && right; cell++)
        {
            right = world[2 * cell] == 100 && world[2 * cell + 1] == 0;
        }
        if (!right)
        {
            printf("%u cells: `%.*s`, the first %d, %d\n", cells, static_cast<int>(why.length), why.text, world == nullptr ? -1 : world[0], world == nullptr ? -1 : world[1]);
        }
        const float32_t speed = 2.0f;
        PYCO_SCRIPT_CHECK(context, right && memcmp(world + 2 * cells, &speed, sizeof(speed)) == 0);
        core::free(context->allocator, world, size, MAXIMUM_ALIGNMENT);
        destroy(program);
    }
    if (sizes[0] != sizes[1])
    {
        printf("%u bytes for 1,000 cells, %u for 1,000,000\n", sizes[0], sizes[1]);
    }
    PYCO_SCRIPT_CHECK(context, sizes[0] == sizes[1]);
}

void a_hosts_own_value_is_written_over_by_its_own_part(test::context_t *context)
{
    // `from` stands in what `to` alone holds: the old value is let go once the new one is counted.
    program_t *program = _compiled(context, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    struct tree_t
    {
        string_t name;
        array_t<tree_t> children;
    };
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    const host_type_t type = type_spelled("tree");
    tree_t given = {};
    tree_t own = {};
    const int32_t three = 3;
    const argument_t growing[] = {_of(&three), _of(&given)};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "grown", "function(depth int) tree"), growing, 2) == call_status_t::returned && copy(running, program, type, &own, &given, sizeof(tree_t)));
    release_results(running);
    string_t names = {};
    const argument_t naming[] = {_of(&own), _of(&names)};
    function_t named = find(program, "names", "function(t tree) string");
    const char *const WANTED[] = {"at 2, at 1, leaf 0, leaf 0, at 1, leaf 0, leaf 0", "at 1, leaf 0, leaf 0", "leaf 0"};
    for (const char *wanted : WANTED)
    {
        PYCO_SCRIPT_CHECK(context, assign(running, program, type, &own, &elements_of(own.children).first[1], sizeof(tree_t)));
        PYCO_SCRIPT_CHECK(context, call(running, named, naming, 2) == call_status_t::returned && same_text(text_of(names), wanted));
    }
    PYCO_SCRIPT_CHECK(context, assign(running, &own.name, {.data = "renamed", .length = 7}) && same_text(text_of(own.name), "renamed") && assign(running, &own.name, {}) && text_of(own.name).length == 0);
    PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &own, sizeof(tree_t)));
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
}

void a_hosts_own_value_is_held_to_its_type(test::context_t *context)
{
    program_t *program = _compiled(context, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = create_context({.allocator = context->allocator});
    alignas(8) uint8_t to[64] = {9};
    alignas(8) uint8_t from[64] = {};
    from[4] = 2; // a spot's `on`
    const char *const UNKNOWN = "no function that the program calls, nor one a host can call, takes, gives or holds a value of the type given";
    const refused_t REFUSED[] = {
        {"main.kept", 8, "`kept` takes 40 bytes, and was given 8"},
        {"spot", 12, "`spot` takes 8 bytes, and was given 12"},
        {"bool", 4, "`bool` takes 1 byte, and was given 4"},
        {"other.spot", 8, UNKNOWN},
        {"uint16", 2, UNKNOWN},
        {"spot", 8, "the value, its field `on` holds 2, and a `bool` is 0 or 1"},
    };
    for (const refused_t &row : REFUSED)
    {
        reason_t why = {};
        bool right = !copy(running, program, type_spelled(row.type), to, from, row.size, &why) && same_text(_said(why), row.why) && to[0] == 9;
        why = {};
        right = right && !destroy(running, program, type_spelled(row.type), from, row.size, &why) && same_text(_said(why), row.why) && from[4] == 2;
        if (!right)
        {
            printf("`%s`: `%.*s`\n", row.type, static_cast<int>(why.length), why.text);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    reason_t why = {};
    alignas(8) uint8_t zero[64] = {};
    PYCO_SCRIPT_CHECK(context, !assign(running, program, type_spelled("spot"), from, zero, 8, &why) && same_text(_said(why), "the value written over, its field `on` holds 2, and a `bool` is 0 or 1"));
    PYCO_SCRIPT_CHECK(context, !assign(running, program, type_spelled("spot"), zero, from, 8, &why) && same_text(_said(why), "the value given, its field `on` holds 2, and a `bool` is 0 or 1"));
    PYCO_SCRIPT_CHECK(context, !copy(running, nullptr, type_spelled("spot"), to, zero, 8, &why) && same_text(_said(why), "there is no program: the compile gave none"));
    PYCO_SCRIPT_CHECK(context, layout_of(program, type_spelled("other.spot")).size == 0 && layout_of(nullptr, type_spelled("spot")).size == 0 && layout_of(program, type_spelled("?string")).size == 16);
    PYCO_SCRIPT_CHECK(context, !assign(running, reinterpret_cast<string_t *>(zero), {.data = "\xFF", .length = 1}, &why) && same_text(_said(why), "the text is no UTF-8"));
    destroy(running);
    destroy(program);
}

namespace
{
    // A host's own struct for the script's `mover`, its members in an order of its own naming.
    struct mover_t
    {
        float32_t speed;
        owned_t<string_t> name;
        owned_t<array_t<int32_t>> targets;
        vector3_t at;
        owned_t<map_t<string_t, int32_t>> seen;
        owned_t<optional_t<string_t>> maybe;
        bool awake;
    };

    struct wrong_t
    {
        float64_t speed;
        owned_t<string_t> name;
        owned_t<array_t<int32_t>> targets;
        vector3_t at;
        owned_t<map_t<string_t, int32_t>> seen;
        owned_t<optional_t<string_t>> maybe;
        bool awake;
    };
} // namespace

static_assert(__is_standard_layout(mover_t) && __is_aggregate(mover_t), "a struct with an `owned_t` stays one whose layout C++ gives and whose fields are named");
static_assert(!__is_constructible(mover_t, const mover_t &) && !__is_constructible(mover_t, mover_t &&) && !__is_assignable(mover_t &, const mover_t &) && !__is_trivially_copyable(mover_t), "and is never copied by C++");

static const char *const MOVERS = "mover :: struct {\n    speed float = 2.5,\n    name string = \"new\",\n    targets []int = [1, 2],\n    at vec3,\n    seen [string: int],\n    maybe ?string,\n    awake bool = true,\n}\n"
                                  "mover.update :: mutable function(dt float) int {\n    this.at.x += this.speed * dt\n    this.targets.push(this.targets.length() + 1)\n    this.name += \"!\"\n    return this.targets.length()\n}\n"
                                  "shown :: function(&m mover) string { return \"{m}\" }\n"
                                  "sized :: interface { size :: function() int }\nlacking :: struct { x int = 3, what sized }\nkind :: enum { first = 5, second }\n"
                                  "tagged :: struct { x int }\nlacks :: function(l lacking, k kind, t tagged) int { return l.x + t.x }\n"
                                  "targets_of :: function(n int) []int { return [n, n, n] }\n";

void a_hosts_struct_stands_for_a_scripts(test::context_t *context)
{
    // T13: the host's own C++ struct for a type a script declares, held to it once, whose plain fields C++ writes and
    // whose strings, arrays and maps the API does.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, {.data = MOVERS, .length = static_cast<uint32_t>(strlen(MOVERS))}, {}, &program);
    if (compiled != compiled_t::compiled)
    {
        text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
    }
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
    reason_t why = {};
    bool same = has_layout(program, "main.mover",
                           {field("awake", &mover_t::awake), field("speed", &mover_t::speed), field("name", &mover_t::name), field("targets", &mover_t::targets), field("at", &mover_t::at), field("seen", &mover_t::seen), field("maybe", &mover_t::maybe)}, &why);
    PYCO_SCRIPT_CHECK(context, same && why.length == 0);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    const host_type_t type = type_spelled("main.mover");
    {
        mover_t movers[3] = {};
        PYCO_SCRIPT_CHECK(context, initialize(program, type, &movers[0], sizeof(mover_t)) && movers[0].speed == 2.5f && movers[0].awake && same_text(text_of(movers[0].name), "new") && elements_of(movers[0].targets.value()).count == 2);
        movers[0].speed = 4.0f;
        const float32_t dt = 0.5f;
        int32_t gave = 0;
        const argument_t updating[] = {_of(&movers[0], argument_kind_t::owned), _of(&dt), _of(&gave)};
        function_t update = find(program, "mover.update", "function(&mutable this mover, dt float) int");
        PYCO_SCRIPT_CHECK(context, call(running, update, updating, 3) == call_status_t::returned && gave == 3 && movers[0].at.x == 2.0f && same_text(text_of(movers[0].name), "new!"));
        // One member kept from a result, one from a text, and a whole state moved into a gap.
        array_t<int32_t> targets = {};
        const int32_t nine = 9;
        const argument_t asking[] = {_of(&nine), _of(&targets)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "targets_of", "function(n int) []int"), asking, 2) == call_status_t::returned && assign(running, program, &movers[0].targets, targets, &why) && assign(running, &movers[0].name, {.data = "named", .length = 5}));
        take(&movers[1], &movers[0]);
        string_t text = {};
        const argument_t showing[] = {_of(&movers[1]), _of(&text)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "shown", "function(&m mover) string"), showing, 2) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, same_text(text_of(text), "mover { .speed = 4.0, .name = \"named\", .targets = [9, 9, 9], .at = vec3(2.0, 0.0, 0.0), .seen = [string: int]{}, .maybe = none, .awake = true }"));
        PYCO_SCRIPT_CHECK(context, text_of(movers[0].name).length == 0 && !movers[0].awake && copy(running, program, &movers[2].targets, movers[1].targets.value()) && destroy(running, program, &movers[2].targets));
        for (mover_t &mover : movers)
        {
            PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &mover, sizeof(mover_t)));
        }
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);

    // Each way a struct can differ, the sentence whole.
    PYCO_SCRIPT_CHECK(context, !has_layout(program, "main.mover", {field("speed", &mover_t::speed), field("name", &mover_t::name)}, &why) && same_text(_said(why), "`main.mover`: the script's field `targets` is not among the host's"));
    PYCO_SCRIPT_CHECK(context, !has_layout(program, "mover",
                                           {field("speed", &wrong_t::speed), field("name", &wrong_t::name), field("targets", &wrong_t::targets), field("at", &wrong_t::at), field("seen", &wrong_t::seen), field("maybe", &wrong_t::maybe), field("awake", &wrong_t::awake)}, &why) &&
                                   same_text(_said(why), "`mover`: `speed` is `float` in the script, and in the host's `float64`"));
    PYCO_SCRIPT_CHECK(context, !has_layout(program, "mover",
                                           {field("speed", &mover_t::speed), field("name", &mover_t::name), field("targets", &mover_t::targets), field("at", &mover_t::at), field("seen", &mover_t::seen), field("maybe", &mover_t::name), field("awake", &mover_t::awake)}, &why) &&
                                   same_text(_said(why), "`mover`: `maybe` is `?string` in the script, and in the host's `string`"));
    field_row_t rows[] = {{"x", {.text = "int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr}, 4, 4}, {"y", {.text = "int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr}, 0, 4}};
    type_row_t row = {.name = "lacking", .size = 24, .alignment = 8, .fields = rows, .field_count = 1, .identity = nullptr, .spelling = nullptr};
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`lacking`: `x` stands at 0 in the script, and at 4 in the host's"));
    // `tagged` is `x` alone: a field more, one twice, and a struct that is larger or aligned otherwise.
    row = {.name = "tagged", .size = 4, .alignment = 4, .fields = rows, .field_count = 2, .identity = nullptr, .spelling = nullptr};
    rows[0].offset = 0;
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`tagged`: the host's field `y` is not among the script's"));
    rows[1].name = "x";
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`tagged`: the host's field `x` is not among the script's"));
    row.field_count = 1;
    PYCO_SCRIPT_CHECK(context, has_layout(program, &row, &why) && why.length == 0);
    row.size = 8;
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`tagged`: it takes 4 bytes in the script, and 8 in the host's"));
    row.size = 4;
    row.alignment = 2;
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`tagged`: it stands at a multiple of 4 in the script, and of 2 in the host's"));
    row.name = "string";
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "`string`: it is no struct"));
    row.name = "nowhere";
    PYCO_SCRIPT_CHECK(context, !has_layout(program, &row, &why) && same_text(_said(why), "no function that the program calls, nor one a host can call, takes, gives or holds a value of the type given, `nowhere`"));

    // What has no default says why, and an enum's is its first case, whatever its value.
    uint64_t lacking[3] = {};
    int32_t kind = 0;
    PYCO_SCRIPT_CHECK(context, !initialize(program, type_spelled("lacking"), lacking, sizeof(lacking), &why) && same_text(_said(why), "`lacking` has no default: it holds a value of the interface `sized`"));
    PYCO_SCRIPT_CHECK(context, initialize(program, type_spelled("kind"), &kind, sizeof(kind), &why) && kind == 5);
    // A type by its parts, and by a text of other spaces and numbers' names.
    const char *const WRITTEN[][2] = {{"[ string:int32 ]", "[string: int]"}, {"[] ((int32))", "[]int"}, {"?( string )", "?string"}, {"( [string : (int)] )", "[string: int]"}, {"int or string", nullptr}, {"[int", nullptr}, {"[]int or", nullptr}, {"", nullptr}};
    const char *const NONE[] = {"no function that the program calls, nor one a host can call, takes, gives or holds a `int or string`", "`[int` is no type", "`[]int or` is no type", "`` is no type"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(WRITTEN); index++)
    {
        const shared_type_t written = {.text = WRITTEN[index][0], .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
        const char *name = WRITTEN[index][1];
        why = {};
        bool right = type_of(program, &written, &why)._name == (name == nullptr ? 0 : type_spelled(name)._name) && same_text(_said(why), name == nullptr ? NONE[index - 4] : "");
        if (!right)
        {
            printf("`%s`: `%.*s`\n", WRITTEN[index][0], static_cast<int>(why.length), why.text);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    PYCO_SCRIPT_CHECK(context, type_of<array_t<int32_t>>(program)._name == type_spelled("[]int")._name);
    PYCO_SCRIPT_CHECK(context, type_of<array_t<mover_t>>(program, &why)._name == 0 && why.length > 0);
    destroy(program);
}

namespace
{
    // What a host's function does with its own string beside: let go, shared with the script or not, or written over.
    enum class giving_t : uint32_t
    {
        nothing = 0,
        unshared,
        shared,
        text,
    };

    // What a host's function keeps of what the script that called it lent, and what it was told where it couldn't.
    struct keeping_t
    {
        const program_t *program;
        array_t<string_t> own;
        string_t name;
        reason_t why;
        bool named;
        giving_t giving;
    };
} // namespace

static void _keeps_names(host_call_t *call, void *data)
{
    keeping_t *keeping = static_cast<keeping_t *>(data);
    if (keeping->giving != giving_t::nothing)
    {
        // Its own name, given to the script or not, and then let go or written over while the entry runs (AQ730).
        const string_t none = {};
        give_bytes(call, 0, keeping->giving == giving_t::unshared ? &none : &keeping->name, sizeof(none));
        keeping->named = keeping->giving == giving_t::text ? assign(context_of(call), &keeping->name, {.data = "another", .length = 7}, &keeping->why) : destroy(context_of(call), keeping->program, type_spelled("string"), &keeping->name, sizeof(keeping->name), &keeping->why);
        return;
    }
    const void *lent = argument_bytes(call, 0, sizeof(array_t<string_t>));
    bool kept = assign(context_of(call), keeping->program, type_spelled("[]string"), &keeping->own, lent, sizeof(keeping->own), &keeping->why);
    give(call, 0, {.type = value_type_t::boolean, .as = {.boolean = kept}});
    keeping->named = assign(context_of(call), &keeping->name, {.data = "a text", .length = 6});
}

void a_hosts_own_value_is_its_programs_and_its_contexts(test::context_t *context)
{
    // T1: inside an entry that has an allocator of its own nothing it made is kept past it, and a text is, copied. T3:
    // a value of another program's isn't kept as one of this program's, and is once it is made again.
    keeping_t keeping = {};
    host_t *host = create_host(context->allocator);
    const function_row_t keeps = {.name = "keeps", .signature = "function(names []string) bool", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _keeps_names, .function_data = &keeping, .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
    const function_row_t owns = {.name = "own", .signature = "function() string", .called = _keeps_names, .function_data = &keeping, .effect = effect_t::writes};
    module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_function(scene, &keeps) && add_function(scene, &owns) && is_valid(host));
    static const char SCRIPT[] = "import scene\n\nholds :: function() int {\n    held := scene.own()\n    return held.length()\n}\nkeeps :: function(n int) bool { return scene.keeps([\"n{n}\", \"b\"]) }\nwords :: function() []string { return [\"first\", \"second\"] }\n";
    program_t *programs[2] = {};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (program_t *&program : programs)
    {
        compile_options_t options = {.host = host};
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, options, &program) == compiled_t::compiled);
    }
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, programs[0] != nullptr && programs[1] != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    keeping.program = programs[0];
    const host_type_t type = type_spelled("[]string");
    function_t inside = find(programs[0], "keeps", "function(n int) bool");
    const int32_t seven = 7;
    static const char APART[] = "the entry that runs has an allocator of its own: let it go, or write it over, once the entry has returned";
    for (uint32_t own = 0; own < 2; own++)
    {
        bool kept = own == 0;
        const argument_t giving[] = {_of(&seven), _of(&kept)};
        const call_options_t options = {.run_allocator = own == 0 ? context->allocator : nullptr, .step_budget = 0};
        PYCO_SCRIPT_CHECK(context, call(running, inside, giving, 2, options) == call_status_t::returned && kept == (own == 1) && keeping.named == (own == 1) && same_text(text_of(keeping.name), own == 1 ? "a text" : ""));
        PYCO_SCRIPT_CHECK(context, same_text(_said(keeping.why), own == 0 ? APART : ""));
    }
    release_results(running);
    PYCO_SCRIPT_CHECK(context, elements_of(keeping.own).count == 2 && same_text(text_of(elements_of(keeping.own).first[0]), "n7"));

    // The host's own let go, or written over, inside an entry: what nobody else holds, what the script took a count of,
    // and by a text. Refused whole where the entry has an allocator of its own, to which the script's count would give
    // the host's block; right where it has the context's, and once it has returned.
    for (uint32_t turn = 0; turn < 6; turn++)
    {
        int32_t length = 0;
        const argument_t values[] = {_of(&length)};
        const call_options_t options = {.run_allocator = turn < 3 ? context->allocator : nullptr, .step_budget = 0};
        keeping.giving = static_cast<giving_t>(1 + turn % 3);
        keeping.why = {};
        PYCO_SCRIPT_CHECK(context, assign(running, &keeping.name, {.data = "a text", .length = 6}) && call(running, find(programs[0], "holds", "function() int"), values, 1, options) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, length == (keeping.giving == giving_t::unshared ? 0 : 6) && keeping.named == (turn >= 3) && same_text(_said(keeping.why), turn < 3 ? APART : ""));
        PYCO_SCRIPT_CHECK(context, turn >= 3 || (same_text(text_of(keeping.name), "a text") && destroy(running, programs[0], type_spelled("string"), &keeping.name, sizeof(keeping.name))));
    }
    keeping.giving = giving_t::nothing;

    array_t<string_t> words = {};
    const argument_t asking[] = {_of(&words)};
    PYCO_SCRIPT_CHECK(context, call(running, find(programs[1], "words", "function() []string"), asking, 1) == call_status_t::returned);
    reason_t why = {};
    static const char ANOTHERS[] = " is of another program's, or holds what is: make it one of this program's";
    array_t<string_t> kept = {};
    PYCO_SCRIPT_CHECK(context, !copy(running, programs[0], type, &kept, &words, sizeof(words), &why) && why.length > 9 && same_text({.data = why.text + 9, .length = why.length - 9}, ANOTHERS) && elements_of(kept).count == 0);
    PYCO_SCRIPT_CHECK(context, !assign(running, programs[0], type, &keeping.own, &words, sizeof(words), &why) && elements_of(keeping.own).count == 2);
    string_t remade[2] = {};
    for (uint32_t index = 0; index < 2; index++)
    {
        PYCO_SCRIPT_CHECK(context, make_text(running, text_of(elements_of(words).first[index]), &remade[index]));
    }
    array_t<string_t> made = {};
    PYCO_SCRIPT_CHECK(context, make_array(running, programs[0], type, remade, 2, sizeof(string_t), &made) && copy(running, programs[0], type, &kept, &made, sizeof(made), &why));
    release_results(running);
    destroy(programs[1]);
    PYCO_SCRIPT_CHECK(context, elements_of(kept).count == 2 && same_text(text_of(elements_of(kept).first[1]), "second"));
    PYCO_SCRIPT_CHECK(context, destroy(running, programs[0], type, &kept, sizeof(kept)) && destroy(running, programs[0], type, &keeping.own, sizeof(keeping.own)) && assign(running, &keeping.name, {}));
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(programs[0]);
    destroy(host);
}

namespace
{
    // The script's `state`, as it lies in memory.
    struct state_t
    {
        string_t name;
        array_t<string_t> tags;
        int32_t turns;
    };

    // What a host's function does to one of its states while an entry runs, and what it was told.
    enum class act_t : uint32_t
    {
        destroy_state = 0,
        assign_state,
        destroy_field,
        assign_field,
        assign_text,
        assign_number,
        assign_element, // looked for by a build with asserts alone
        destroy_element,
    };
    struct acting_t
    {
        const program_t *program;
        state_t *state;       // what it acts on
        const state_t *given; // what it writes there
        const state_t *inner; // lent by `&` to an entry it starts first, which calls it again; or null
        act_t act;
        bool done;
        reason_t why;
        bool ran; // that entry
    };
} // namespace

static bool _acted(context_t *context, acting_t *acting)
{
    const program_t *program = acting->program;
    state_t *state = acting->state;
    const host_type_t type = type_spelled("main.state");
    const string_t other = acting->given->name;
    const int32_t nine = 9;
    string_t *element = const_cast<string_t *>(elements_of(state->tags).first);
    switch (acting->act)
    {
    case act_t::destroy_state:
        return destroy(context, program, type, state, sizeof(*state), &acting->why);
    case act_t::assign_state:
        return assign(context, program, type, state, acting->given, sizeof(*state), &acting->why);
    case act_t::destroy_field:
        return destroy(context, program, type_spelled("[]string"), &state->tags, sizeof(state->tags), &acting->why);
    case act_t::assign_field:
        return assign(context, program, type_spelled("string"), &state->name, &other, sizeof(other), &acting->why);
    case act_t::assign_text:
        return assign(context, &state->name, {.data = "written", .length = 7}, &acting->why);
    case act_t::assign_number:
        return assign(context, program, type_spelled("int"), &state->turns, &nine, sizeof(nine), &acting->why);
    case act_t::assign_element:
        return assign(context, element, {.data = "written", .length = 7}, &acting->why);
    case act_t::destroy_element:
        return destroy(context, program, type_spelled("string"), element, sizeof(*element), &acting->why);
    }
    return false;
}

static void _acts(host_call_t *call, void *data)
{
    acting_t *acting = static_cast<acting_t *>(data);
    if (acting->inner != nullptr)
    {
        string_t text = {};
        const argument_t values[] = {_of(acting->inner), _of(&text)};
        acting->inner = nullptr;
        acting->ran = pyco_script::call(context_of(call), find(acting->program, "read", "function(&s main.state) string"), values, 2) == call_status_t::returned;
        return;
    }
    acting->done = _acted(context_of(call), acting);
}

void a_state_that_an_entry_was_lent_stays_until_it_returns(test::context_t *context)
{
    // A script that runs on a state calls the host's function that lets it go, or writes it over (AQ726): refused, the
    // reason naming the entry, for the whole of it, a field, and an element where the build looks; from an entry
    // inside it too. What the entry was given by value is its own, so there each is done, as on another state, and on
    // the same one once the entry has ended.
    static const char SCRIPT[] = "import scene\n\nstate :: struct { name string, tags []string, turns int }\n\n"
                                 "made :: function(n int) state { return state { .name = \"state {n}\", .tags = [\"a {n}\", \"b {n}\"], .turns = n } }\n"
                                 "update :: function(&mutable s state) string {\n    before := \"{s}\"\n    scene.act()\n    return if before == \"{s}\" then before else \"changed\"\n}\n"
                                 "read :: function(&s state) string {\n    before := \"{s}\"\n    scene.act()\n    return if before == \"{s}\" then before else \"changed\"\n}\n"
                                 "given :: function(s state) string {\n    before := \"{s}\"\n    scene.act()\n    return if before == \"{s}\" then before else \"changed\"\n}\n";
    static const char *const ENTRIES[][2] = {{"update", "function(&mutable s main.state) string"}, {"read", "function(&s main.state) string"}, {"given", "function(s main.state) string"}};
    enum class place_t : uint32_t
    {
        itself = 0,
        inside, // by the function of an entry inside it
        another,
        afterwards,
    };
    acting_t acting = {};
    host_t *host = create_host(context->allocator);
    const function_row_t acts = {.name = "act", .signature = "function()", .called = _acts, .function_data = &acting, .effect = effect_t::may_call_script};
    PYCO_SCRIPT_CHECK(context, add_function(add_module(host, "scene"), &acts) && is_valid(host));
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    compiled_t compiled = compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, options, &program);
    if (compiled != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    acting.program = program;
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    const host_type_t type = type_spelled("main.state");
    const uint32_t acted = PYCO_SCRIPT_ASSERTS != 0 ? 8 : 6;
    for (uint32_t turn = 0; turn < 3 * 4 * acted; turn++)
    {
        const char *const *entry = ENTRIES[turn % 3];
        const place_t place = static_cast<place_t>(turn / 3 % 4);
        acting.act = static_cast<act_t>(turn / 12);
        state_t states[4] = {}; // the one that runs, another, one to write, and an inner entry's
        bool right = true;
        for (int32_t index = 0; index < 4; index++)
        {
            state_t made = {};
            const argument_t making[] = {_of(&index), _of(&made)};
            right = right && call(running, find(program, "made", "function(n int) main.state"), making, 2) == call_status_t::returned && copy(running, program, type, &states[index], &made, sizeof(made));
        }
        release_results(running);
        acting.state = place == place_t::another ? &states[1] : &states[0];
        acting.given = &states[2];
        acting.inner = place == place_t::inside ? &states[3] : nullptr;
        acting.done = false;
        acting.ran = place != place_t::inside;
        acting.why = {};
        bool element = acting.act == act_t::assign_element || acting.act == act_t::destroy_element; // whose array the entry's own copy shares
        bool free = (turn % 3 == 2 && !element) || place == place_t::another;
        string_t text = {};
        const argument_t values[] = {_of(&states[0], turn % 3 == 0 ? argument_kind_t::owned : argument_kind_t::value), _of(&text)};
        if (place == place_t::afterwards)
        {
            free = true;
            acting.done = _acted(running, &acting);
        }
        else
        {
            right = right && call(running, find(program, entry[0], entry[1]), values, 2) == call_status_t::returned && same_text(text_of(text), "state { .name = \"state 0\", .tags = [\"a 0\", \"b 0\"], .turns = 0 }");
        }
        bool destroying = acting.act == act_t::destroy_state || acting.act == act_t::destroy_field || acting.act == act_t::destroy_element;
        char wanted[160] = {};
        if (!free)
        {
            snprintf(wanted, sizeof(wanted), "it is lent to `%s`, which still runs: %s once that has returned", entry[0], destroying ? "let it go" : "write it over");
        }
        right = right && acting.ran && acting.done == free && same_text(_said(acting.why), wanted);
        if (!right)
        {
            printf("`%s`, place %u, act %u: %s, `%.*s`, `%.*s`\n", entry[0], static_cast<uint32_t>(place), static_cast<uint32_t>(acting.act), acting.done ? "done" : "refused", static_cast<int>(acting.why.length), acting.why.text,
                   static_cast<int>(text_of(text).length), text_of(text).data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        for (state_t &state : states)
        {
            PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &state, sizeof(state)));
        }
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}

namespace
{
    // A host's struct with one of each that is counted.
    struct pack_t
    {
        string_t name;
        array_t<int32_t> items;
        map_t<string_t, int32_t> seen;
    };

    enum class written_t : uint32_t
    {
        once = 0,
        twice,
        from_gone, // from a value of the host's own that goes before the function returns
        let_go,
        after, // let go, then written
        by_text, // a string alone
    };
    struct writing_t
    {
        const program_t *program;
        host_trap_t lost;
        pack_t own[2];
        written_t how;
        bool raises;
        bool done;
    };
} // namespace

// Which of a pack's parts a function is lent, or all of it.
static string_t *_part(pack_t *pack, const string_t *)
{
    return &pack->name;
}
static array_t<int32_t> *_part(pack_t *pack, const array_t<int32_t> *)
{
    return &pack->items;
}
static map_t<string_t, int32_t> *_part(pack_t *pack, const map_t<string_t, int32_t> *)
{
    return &pack->seen;
}
static pack_t *_part(pack_t *pack, const pack_t *)
{
    return pack;
}

template <typename type> static bool _is_written(host_call_t *call, writing_t *writing, type *value, const char *name)
{
    context_t *context = context_of(call);
    const host_type_t own = type_spelled(name);
    const uint32_t size = static_cast<uint32_t>(sizeof(type));
    type *first = _part(&writing->own[0], value);
    const type *second = _part(&writing->own[1], value);
    switch (writing->how)
    {
    case written_t::once:
        return assign(context, writing->program, own, value, second, size);
    case written_t::twice:
        return assign(context, writing->program, own, value, first, size) && assign(context, writing->program, own, value, second, size);
    case written_t::from_gone:
        return assign(context, writing->program, own, value, second, size) && destroy(context, writing->program, own, const_cast<type *>(second), size);
    case written_t::let_go:
        return destroy(context, writing->program, own, value, size);
    case written_t::after:
        return destroy(context, writing->program, own, value, size) && assign(context, writing->program, own, value, second, size);
    case written_t::by_text:
        return assign(context, reinterpret_cast<string_t *>(value), {.data = "two and more", .length = 12});
    }
    return false;
}

template <typename type> static void _writes(host_call_t *call, type &value)
{
    writing_t *writing = static_cast<writing_t *>(user_data(call));
    const char *name = _part(&writing->own[0], &value) == static_cast<void *>(&writing->own[0].items) ? "[]int" : _part(&writing->own[0], &value) == static_cast<void *>(&writing->own[0].seen) ? "[string: int]" : sizeof(type) == sizeof(pack_t) ? "scene.pack" : "string";
    writing->done = _is_written(call, writing, &value, name);
    if (writing->raises)
    {
        raise(call, writing->lost);
    }
}

void a_functions_own_copy_is_written_as_its_hosts_values_are(test::context_t *context)
{
    // `T &` is a copy whose counts are the script's (AQ728): `assign` and `destroy` do there what they say, once and
    // twice, from a value gone before the function returns, and where a trap leaves the script's variable as it was.
    static const char SCRIPT[] = "import scene\n\n"
                                 "filled :: function(n int) scene.pack { return scene.pack { .name = \"own {n}\", .items = [n, n + 1], .seen = [\"at {n}\": n] } }\n"
                                 "strings :: function() string {\n    v := \"first {1}\"\n    w := v\n    scene.write_string(&mutable v)\n    return \"{v} {w}\"\n}\n"
                                 "arrays :: function() string {\n    v := [7, 8]\n    v.push(9)\n    w := v\n    scene.write_array(&mutable v)\n    return \"{v} {w}\"\n}\n"
                                 "maps :: function() string {\n    v := [\"m\": 5]\n    v[\"k\"] = 6\n    w := v\n    scene.write_map(&mutable v)\n    return \"{v} {w}\"\n}\n"
                                 "packs :: function() string {\n    v := filled(5)\n    w := v\n    scene.write_pack(&mutable v)\n    return \"{v} {w}\"\n}\n";
    static const char *const FUNCTIONS[] = {"strings", "arrays", "maps", "packs"};
    // What each kept beside it, then what it is by each way of writing: the second own value's, empty, and a text's.
    static const char *const BESIDE[] = {"first 1", "[7, 8, 9]", "[\"m\": 5, \"k\": 6]", "scene.pack { .name = \"own 5\", .items = [5, 6], .seen = [\"at 5\": 5] }"};
    static const char *const SECOND[] = {"own 2", "[2, 3]", "[\"at 2\": 2]", "scene.pack { .name = \"own 2\", .items = [2, 3], .seen = [\"at 2\": 2] }"};
    static const char *const EMPTY[] = {"", "[]int{}", "[string: int]{}", "scene.pack { .name = \"\", .items = []int{}, .seen = [string: int]{} }"};
    writing_t writing = {};
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    writing.lost = add_trap(scene, "lost");
    const function_options_t options = {.effect = effect_t::writes, .traps = {.first = &writing.lost, .count = 1, .stride = 0}};
    bool offered = add_type(scene, "pack", {field("name", &pack_t::name), field("items", &pack_t::items), field("seen", &pack_t::seen)}) && add_function(scene, "write_string", _writes<string_t>, options) && add_function(scene, "write_array", _writes<array_t<int32_t>>, options) &&
                   add_function(scene, "write_map", _writes<map_t<string_t, int32_t>>, options) && add_function(scene, "write_pack", _writes<pack_t>, options);
    printf("%.*s", static_cast<int>(host_errors(host).length), host_errors(host).data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t compiling = {.host = host};
    if (compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, compiling, &program) != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    writing.program = program;
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_options_t running_options = {.allocator = core::allocator_of(&tracking)};
    running_options.user_data = &writing;
    context_t *running = create_context(running_options);
    const host_type_t type = type_spelled("scene.pack");
    for (uint32_t turn = 0; turn < 4 * 6 * 2; turn++)
    {
        const uint32_t kind = turn % 4;
        writing.how = static_cast<written_t>(turn / 4 % 6);
        writing.raises = turn / 24 == 1;
        writing.done = false;
        if (writing.how == written_t::by_text && kind != 0)
        {
            continue;
        }
        bool right = true;
        for (int32_t index = 0; index < 2; index++)
        {
            pack_t made = {};
            const int32_t n = index + 1;
            const argument_t filling[] = {_of(&n), _of(&made)};
            right = right && call(running, find(program, "filled", "function(n int) scene.pack"), filling, 2) == call_status_t::returned && copy(running, program, type, &writing.own[index], &made, sizeof(made));
        }
        release_results(running); // so the host's own values alone hold what the function may let go
        string_t text = {};
        const argument_t values[] = {_of(&text)};
        const call_status_t status = call(running, find(program, FUNCTIONS[kind], "function() string"), values, 1);
        char wanted[256];
        snprintf(wanted, sizeof(wanted), "%s %s", writing.how == written_t::let_go ? EMPTY[kind] : writing.how == written_t::by_text ? "two and more" : SECOND[kind], BESIDE[kind]);
        right = right && writing.done && status == (writing.raises ? call_status_t::trapped : call_status_t::returned) && (writing.raises || same_text(text_of(text), wanted));
        if (!right)
        {
            printf("`%s`, way %u%s: %s, status %u, `%.*s`, not `%s`\n", FUNCTIONS[kind], static_cast<uint32_t>(writing.how), writing.raises ? ", raising" : "", writing.done ? "done" : "refused", static_cast<uint32_t>(status), static_cast<int>(text_of(text).length), text_of(text).data, wanted);
        }
        PYCO_SCRIPT_CHECK(context, right);
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &writing.own[0], sizeof(pack_t)) && destroy(running, program, type, &writing.own[1], sizeof(pack_t)));
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}

void what_the_context_holds_is_not_its_hosts_to_let_go(test::context_t *context)
{
    // A result is the context's, which gives it back (AQ729): `destroy` and `assign` refuse it, and what is read out of
    // one where the build looks; a copy of it is the host's own, beside the result and after it.
    static const char HOLDS[] = "the context holds it and gives it back: `copy` it into memory of your own first, or leave it";
    static const char *const SCRIPT = "names :: function(n int) []string { return [\"name {n}\", \"other {n}\"] }\none :: function(n int) string { return \"one of {n}\" }\n";
    program_t *program = _made_of(context, SCRIPT, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    const host_type_t list = type_spelled("[]string");
    const host_type_t string = type_spelled("string");
    const int32_t three = 3;
    array_t<string_t> names = {};
    string_t one = {};
    const array_t<string_t> none = {};
    reason_t why = {};
    const argument_t naming[] = {_of(&three), _of(&names)};
    PYCO_SCRIPT_REQUIRE(context, call(running, find(program, "names", "function(n int) []string"), naming, 2) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, !destroy(running, program, list, &names, sizeof(names), &why) && same_text(_said(why), HOLDS));
    PYCO_SCRIPT_CHECK(context, !assign(running, program, list, &names, &none, sizeof(names), &why) && same_text(_said(why), HOLDS));
    string_t word = elements_of(names).first[1];
    PYCO_SCRIPT_CHECK(context, PYCO_SCRIPT_ASSERTS == 0 || (!destroy(running, program, string, &word, sizeof(word), &why) && same_text(_said(why), HOLDS)));
    PYCO_SCRIPT_CHECK(context, PYCO_SCRIPT_ASSERTS == 0 || (!assign(running, &word, {.data = "mine", .length = 4}, &why) && same_text(_said(why), HOLDS)));
    array_t<string_t> own[2] = {};
    PYCO_SCRIPT_CHECK(context, copy(running, program, list, &own[0], &names, sizeof(names)) && copy(running, program, list, &own[1], &names, sizeof(names)) && destroy(running, program, list, &own[0], sizeof(names), &why) && why.length == 0);
    const argument_t saying[] = {_of(&three), _of(&one)};
    PYCO_SCRIPT_REQUIRE(context, call(running, find(program, "one", "function(n int) string"), saying, 2) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, !assign(running, &one, {.data = "mine", .length = 4}, &why) && same_text(_said(why), HOLDS) && same_text(text_of(one), "one of 3"));
    PYCO_SCRIPT_CHECK(context, same_text(text_of(elements_of(own[1]).first[1]), "other 3") && destroy(running, program, list, &own[1], sizeof(names), &why) && why.length == 0);
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
}
