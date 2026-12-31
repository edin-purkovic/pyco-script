// tests/api/word_tests.cpp - what a host's function takes and gives a word at a time (plans/008-speed 04 U8, U9): every
// number, enum and handle by C++'s own types and by hand, its bytes a register's lowest and the register widened by its
// type; each written to memory and read back by every row that does; a struct as small as a handle beside one; what a
// value given back is held to; and a type that a name alone says, held to its size at each call.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct ticket_t // a handle, 8 bytes, as is `pair_t`
    {
        uint64_t bits;
    };

    struct pair_t
    {
        int32_t x, y;
    };

    struct tiny_t
    {
        uint8_t only;
    };

    struct wide_t
    {
        float64_t at[5];
    };

    enum class mood_t : uint8_t
    {
        calm = 0,
        loud = 200,
    };

    struct flagged_t // a byte that not every value is one of, in a struct that counts nothing
    {
        int32_t number;
        mood_t mood;
    };

    struct note_t
    {
        string_t text;
        int32_t number;
    };

    // Named as the host's `pair` is, and larger, which nobody but a call can tell.
    struct misnamed_t
    {
        int32_t at[64];
    };

    template <typename type> struct edge_of
    {
        static constexpr bool SIGNED = static_cast<type>(-1) < static_cast<type>(1);
        static constexpr type MOST = static_cast<type>(~uint64_t{0} >> (64 - sizeof(type) * 8 + (SIGNED ? 1 : 0)));
        enum class own : type
        {
            zero = 0,
            least = SIGNED ? static_cast<type>(-MOST - 1) : static_cast<type>(1),
            most = MOST,
        };
    };
} // namespace

template <> struct pyco_script::script_type<misnamed_t>
{
    static constexpr const char *NAME = "scene.pair";
    static bool has_layout(const layout_check_t &)
    {
        return true;
    }
};

// ---- numbers --------------------------------------------------------------------------------------------------------

// Six values of a type, its ends among them, by the number of each.
template <typename type> static type _made(int32_t which)
{
    if constexpr (typed::number<type>() == value_type_t::float32 || typed::number<type>() == value_type_t::float64)
    {
        const float64_t FROM[] = {0.0, 1.5, -0.0, 1.0 / 1024, -3.0e38, 1.0e-40};
        return static_cast<type>(FROM[which % 6]);
    }
    else if constexpr (typed::same_t<type, bool>::SAME)
    {
        return which % 2 == 1;
    }
    else
    {
        const uint64_t TOP = uint64_t{1} << (sizeof(type) * 8 - 1);
        const uint64_t FROM[] = {0, 1, ~uint64_t{0}, TOP, TOP - 1, 0x5a5a5a5a5a5a5a5a};
        return static_cast<type>(FROM[which % 6]);
    }
}

// What a script's widening of the value gives, worked out by C++.
template <typename type, typename wide> static wide _widened(int32_t which)
{
    const type value = _made<type>(which);
    if constexpr (typed::number<type>() == value_type_t::float32 || typed::number<type>() == value_type_t::float64)
    {
        static_assert(sizeof(type) == sizeof(wide), "a real's bits");
        wide bits = 0;
        memcpy(&bits, &value, sizeof(value));
        return bits;
    }
    else
    {
        return static_cast<wide>(value);
    }
}

template <typename type> static type _same(type value)
{
    return value;
}

template <typename type> static type _seen(const type &value)
{
    return value;
}

template <typename type> static values_t<type, type> _swapped(type one, type other)
{
    return {.first = other, .second = one};
}

template <typename type> static values_t<type, type, type, type> _four(type one, const type &other)
{
    return {.first = one, .second = other, .third = one, .fourth = other};
}

// Over a value that came as the script had it, the one of the other end.
template <typename type> static bool _turned(type &value, int32_t which)
{
    const type was = _made<type>(which);
    const bool came = memcmp(&value, &was, sizeof(type)) == 0;
    value = _made<type>(5 - which);
    return came;
}

// The same by hand: read by its type, and by its bytes; given by its type, and by its bytes; and written.
static void _by_hand(host_call_t *call, void *function_data)
{
    const value_type_t kind = *static_cast<const value_type_t *>(function_data);
    const uint32_t SIZES[] = {0, 1, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};
    const value_t value = {.type = kind, .as = argument(call, 0, kind)};
    unsigned char bytes[8] = {};
    const bool copied = copy_argument(call, 0, bytes, SIZES[static_cast<uint32_t>(kind)]);
    give(call, 0, value);
    give_bytes(call, 1, bytes, copied ? SIZES[static_cast<uint32_t>(kind)] : 0);
    write(call, 1, value);
}

// `text` with each `@` the type's name in a script, each `~` its wide one's, and each `#` what widens an `x`.
static void _write_text(char *to, size_t size, const char *text, const char *name, const char *wide, const char *widens)
{
    size_t count = 0;
    for (const char *from = text; *from != 0; from++)
    {
        const char put[2] = {*from, 0};
        const char *part = *from == '@' ? name : *from == '~' ? wide : *from == '#' ? widens : put;
        const size_t length = strlen(part);
        if (count + length < size)
        {
            memcpy(to + count, part, length);
            count += length;
        }
    }
    to[count] = 0;
}

static const char NUMBERS[] = R"(import scene

widened :: function(x @) ~ { return # }

export run :: function() int {
    for which in 0 ..< 6 {
        given := scene.made(which)
        wide := scene.wide(which)
        far := scene.made(5 - which)
        if widened(given) != wide { return which * 10 + 1 }
        if widened(scene.same(given)) != wide || scene.same(given) != given { return which * 10 + 2 }
        if widened(scene.seen(given)) != wide { return which * 10 + 3 }
        first, second := scene.swapped(given, far)
        if widened(first) != scene.wide(5 - which) || widened(second) != wide { return which * 10 + 4 }
        one, two, three, four := scene.four(given, far)
        if one != given || two != far || three != given || widened(four) != scene.wide(5 - which) { return which * 10 + 5 }
        turned := given
        if !scene.turned(&mutable turned, which) || widened(turned) != scene.wide(5 - which) { return which * 10 + 6 }
        written := far
        by_type, by_bytes := scene.by_hand(given, &mutable written)
        if widened(by_type) != wide || widened(by_bytes) != wide || widened(written) != wide { return which * 10 + 7 }
    }
    return 0
}
)";

// How `run` ends of `text` compiled for `host`, and what it gives; the host is gone before it runs.
static call_status_t _runs(test::context_t *context, host_t *host, const char *text, int32_t *gives, const char *message = "")
{
    *gives = -1;
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_CHECK(context, is_valid(host));
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    const compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, {.host = host}, &program);
    const text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    destroy(host);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    call_status_t status = call_status_t::mismatched;
    if (compiled == compiled_t::compiled)
    {
        context_t *running = create_context({.allocator = context->allocator});
        status = call(running, find_entry<int32_t()>(program, "run"), gives);
        const text_t said = trap_message(running);
        bool holds = message[0] == 0;
        for (uint32_t at = 0; at + strlen(message) <= said.length && !holds; at++)
        {
            holds = memcmp(said.data + at, message, strlen(message)) == 0;
        }
        if (!holds)
        {
            printf("it said \"%.*s\", not \"%s\"\n", static_cast<int>(said.length), said.data, message);
        }
        PYCO_SCRIPT_CHECK(context, holds);
        destroy(running);
    }
    destroy(program);
    destroy(compiler);
    return status;
}

static function_row_t _row(const char *name, const char *signature, void (*called)(host_call_t *, void *), const void *data = nullptr)
{
    return {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = called, .function_data = const_cast<void *>(data), .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
}

template <typename type, typename wide> static void _hold_number(test::context_t *context, const char *name, const char *wide_name, const char *widens)
{
    host_t *host = create_host(context->allocator);
    const module_t scene = add_module(host, "scene");
    static const value_type_t KIND = typed::number<type>();
    char signature[128] = {};
    _write_text(signature, sizeof(signature), "function(value @, &mutable written @) (@, @)", name, wide_name, widens);
    const function_row_t by_hand = _row("by_hand", signature, _by_hand, &KIND);
    PYCO_SCRIPT_CHECK(context, add_function(scene, "made", _made<type>) && add_function(scene, "wide", _widened<type, wide>) && add_function(scene, "same", _same<type>) && add_function(scene, "seen", _seen<type>) &&
                                   add_function(scene, "swapped", _swapped<type>) && add_function(scene, "four", _four<type>) && add_function(scene, "turned", _turned<type>) && add_function(scene, &by_hand));
    char text[4096] = {};
    _write_text(text, sizeof(text), NUMBERS, name, wide_name, widens);
    int32_t gives = 0;
    const call_status_t status = _runs(context, host, text, &gives);
    if (status != call_status_t::returned || gives != 0)
    {
        printf("%s: ended %u, %d\n", name, static_cast<uint32_t>(status), gives); // the value's number, then what was asked of it
    }
    PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gives == 0);
}

// An enum over the type, its cases the type's ends.
static const char EDGES[] = R"(import scene

widened :: function(x scene.edge) ~ { return ~(@(x)) }

export run :: function() int {
    for edge in [scene.edge.zero, scene.edge.least, scene.edge.most] {
        wide := widened(edge)
        if scene.same(edge) != edge || widened(scene.same(edge)) != wide { return 1 }
        if scene.seen(edge) != edge || widened(scene.seen(edge)) != wide { return 2 }
        first, second := scene.swapped(edge, scene.edge.most)
        if first != scene.edge.most || widened(second) != wide { return 3 }
        turned := edge
        scene.set(&mutable turned)
        if turned != scene.edge.least { return 4 }
    }
    return 0
}
)";

template <typename type> static void _set_least(type &value)
{
    value = type::least;
}

template <typename type> static void _hold_edges(test::context_t *context, const char *name, const char *wide_name)
{
    using edge_t = typename edge_of<type>::own;
    host_t *host = create_host(context->allocator);
    const module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_enum<edge_t>(scene, "edge", {{"zero", edge_t::zero}, {"least", edge_t::least}, {"most", edge_t::most}}) && add_function(scene, "same", _same<edge_t>) && add_function(scene, "seen", _seen<edge_t>) &&
                                   add_function(scene, "swapped", _swapped<edge_t>) && add_function(scene, "set", _set_least<edge_t>));
    char text[4096] = {};
    _write_text(text, sizeof(text), EDGES, name, wide_name, "");
    int32_t gives = 0;
    const call_status_t status = _runs(context, host, text, &gives);
    if (status != call_status_t::returned || gives != 0)
    {
        printf("an enum of %s: ended %u, %d\n", name, static_cast<uint32_t>(status), gives);
    }
    PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gives == 0);
}

void every_number_comes_and_goes_as_it_is(test::context_t *context)
{
    static const char BITS32[] = "bit_cast[uint32](x)";
    static const char BITS64[] = "bit_cast[uint64](x)";
    _hold_number<bool, int64_t>(context, "bool", "int64", "if x then int64(1) else int64(0)");
    _hold_number<int8_t, int64_t>(context, "int8", "int64", "int64(x)");
    _hold_number<int16_t, int64_t>(context, "int16", "int64", "int64(x)");
    _hold_number<int32_t, int64_t>(context, "int", "int64", "int64(x)");
    _hold_number<int64_t, int64_t>(context, "int64", "int64", "x");
    _hold_number<uint8_t, uint64_t>(context, "uint8", "uint64", "uint64(x)");
    _hold_number<uint16_t, uint64_t>(context, "uint16", "uint64", "uint64(x)");
    _hold_number<uint32_t, uint64_t>(context, "uint32", "uint64", "uint64(x)");
    _hold_number<uint64_t, uint64_t>(context, "uint64", "uint64", "x");
    _hold_number<float32_t, uint32_t>(context, "float", "uint32", BITS32);
    _hold_number<float64_t, uint64_t>(context, "float64", "uint64", BITS64);
    _hold_edges<int8_t>(context, "int8", "int64");
    _hold_edges<int16_t>(context, "int16", "int64");
    _hold_edges<int32_t>(context, "int", "int64");
    _hold_edges<int64_t>(context, "int64", "int64");
    _hold_edges<uint8_t>(context, "uint8", "uint64");
    _hold_edges<uint16_t>(context, "uint16", "uint64");
    _hold_edges<uint32_t>(context, "uint32", "uint64");
    _hold_edges<uint64_t>(context, "uint64", "uint64");
}

static const char MEMORY[] = R"(import scene

holder :: struct { before uint8, value @, after uint8 }
several :: enum { nothing, one(value @, after uint8) }

widened :: function(x @) ~ { return # }

held_in :: function(&holds holder, turns int) @ {
    value := scene.made(0)
    for _ in 0 ..< turns { value = holds.value }
    return value
}

put_in :: function(&mutable holds holder, value @, turns int) {
    for _ in 0 ..< turns { holds.value = value }
}

export run :: function() int {
    items := []@{}
    grid := [7]@{}
    holds := holder { .before = uint8(7), .after = uint8(9) }
    for which in 0 ..< 6 {
        given := scene.made(which)
        wide := scene.wide(which)
        items.push(given)
        grid[which] = given
        holds.value = given
        if widened(holds.value) != wide || holds.before != uint8(7) || holds.after != uint8(9) { return which * 10 + 1 }
        put_in(&mutable holds, scene.made(5 - which), 2)
        if widened(held_in(holds, 2)) != scene.wide(5 - which) || holds.before != uint8(7) || holds.after != uint8(9) { return which * 10 + 2 }
        kept := several.one(given, uint8(5))
        match kept {
            .one(value, after) => { if widened(value) != wide || after != uint8(5) { return which * 10 + 3 } }
            .nothing => { return 4 }
        }
    }
    items[2] = scene.made(3)
    grid[2] = scene.made(3)
    shared := items
    items[4] = scene.made(1)
    for which in 0 ..< 6 {
        from := if which == 2 then 3 else which
        if widened(shared[which]) != scene.wide(from) || widened(grid[which]) != scene.wide(from) { return which * 10 + 5 }
        if widened(items[which]) != scene.wide(if which == 4 then 1 else from) { return which * 10 + 6 }
    }
    for value in shared { items.push(value) }
    for which in 0 ..< 6 {
        if widened(items.pop()) != scene.wide(if which == 3 then 3 else 5 - which) { return which * 10 + 7 }
    }
    return if items.length() == 6 && shared.length() == 6 then 0 else 8
}
)";

template <typename type, typename wide> static void _hold_in_memory(test::context_t *context, const char *name, const char *wide_name, const char *widens)
{
    host_t *host = create_host(context->allocator);
    const module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_function(scene, "made", _made<type>) && add_function(scene, "wide", _widened<type, wide>));
    char text[4096] = {};
    _write_text(text, sizeof(text), MEMORY, name, wide_name, widens);
    int32_t gives = 0;
    const call_status_t status = _runs(context, host, text, &gives);
    if (status != call_status_t::returned || gives != 0)
    {
        printf("%s in memory: ended %u, %d\n", name, static_cast<uint32_t>(status), gives); // the value's number, then where it lay
    }
    PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gives == 0);
}

void every_number_lies_in_memory_as_it_is(test::context_t *context)
{
    _hold_in_memory<bool, int64_t>(context, "bool", "int64", "if x then int64(1) else int64(0)");
    _hold_in_memory<int8_t, int64_t>(context, "int8", "int64", "int64(x)");
    _hold_in_memory<int16_t, int64_t>(context, "int16", "int64", "int64(x)");
    _hold_in_memory<int32_t, int64_t>(context, "int", "int64", "int64(x)");
    _hold_in_memory<int64_t, int64_t>(context, "int64", "int64", "x");
    _hold_in_memory<uint8_t, uint64_t>(context, "uint8", "uint64", "uint64(x)");
    _hold_in_memory<uint16_t, uint64_t>(context, "uint16", "uint64", "uint64(x)");
    _hold_in_memory<uint32_t, uint64_t>(context, "uint32", "uint64", "uint64(x)");
    _hold_in_memory<uint64_t, uint64_t>(context, "uint64", "uint64", "x");
    _hold_in_memory<float32_t, uint32_t>(context, "float", "uint32", "bit_cast[uint32](x)");
    _hold_in_memory<float64_t, uint64_t>(context, "float64", "uint64", "bit_cast[uint64](x)");
}

// ---- a remainder by a constant --------------------------------------------------------------------------------------

// Every remainder worked out apart (plans/008-speed 04 U12), its signs and its ends among them; one by -1, which the
// row doesn't take, and one by a 0 that no constant is.
void a_remainder_by_a_constant_is_the_dividends(test::context_t *context)
{
    static const char TEXT[] =
        "by_0 :: function(x int) int {\n"
        "    return x % 1\n"
        "}\n"
        "\n"
        "by_1 :: function(x int) int {\n"
        "    return x % 2\n"
        "}\n"
        "\n"
        "by_2 :: function(x int) int {\n"
        "    return x % 3\n"
        "}\n"
        "\n"
        "by_3 :: function(x int) int {\n"
        "    return x % 7\n"
        "}\n"
        "\n"
        "by_4 :: function(x int) int {\n"
        "    return x % 8\n"
        "}\n"
        "\n"
        "by_5 :: function(x int) int {\n"
        "    return x % 10\n"
        "}\n"
        "\n"
        "by_6 :: function(x int) int {\n"
        "    return x % 97\n"
        "}\n"
        "\n"
        "by_7 :: function(x int) int {\n"
        "    return x % 65536\n"
        "}\n"
        "\n"
        "by_8 :: function(x int) int {\n"
        "    return x % 1000003\n"
        "}\n"
        "\n"
        "by_9 :: function(x int) int {\n"
        "    return x % 2147483647\n"
        "}\n"
        "\n"
        "by_10 :: function(x int) int {\n"
        "    return x % (-2)\n"
        "}\n"
        "\n"
        "by_11 :: function(x int) int {\n"
        "    return x % (-3)\n"
        "}\n"
        "\n"
        "by_12 :: function(x int) int {\n"
        "    return x % (-10)\n"
        "}\n"
        "\n"
        "by_13 :: function(x int) int {\n"
        "    return x % (-2147483647)\n"
        "}\n"
        "\n"
        "export run :: function() int {\n"
        "    wrong := 0\n"
        "    xs := [0, 1, (-1), 2, 6, 7, (-7), 1000, (-1000), 2147483647, (-2147483647), -2147483647 - 1]\n"
        "    of := [\n"
        "        [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],\n"
        "    [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],\n"
        "    [0, (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1)],\n"
        "    [0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 0, 2, 2, 2],\n"
        "    [0, 0, 0, 6, 6, 6, 6, 6, 6, 6, 0, 0, 6, 6],\n"
        "    [0, 1, 1, 0, 7, 7, 7, 7, 7, 7, 1, 1, 7, 7],\n"
        "    [0, (-1), (-1), 0, (-7), (-7), (-7), (-7), (-7), (-7), (-1), (-1), (-7), (-7)],\n"
        "    [0, 0, 1, 6, 0, 0, 30, 1000, 1000, 1000, 0, 1, 0, 1000],\n"
        "    [0, 0, (-1), (-6), 0, 0, (-30), (-1000), (-1000), (-1000), 0, (-1), 0, (-1000)],\n"
        "    [0, 1, 1, 1, 7, 7, 65, 65535, 477206, 0, 1, 1, 7, 0],\n"
        "    [0, (-1), (-1), (-1), (-7), (-7), (-65), (-65535), (-477206), 0, (-1), (-1), (-7), 0],\n"
        "    [0, 0, (-2), (-2), 0, (-8), (-66), 0, (-477207), (-1), 0, (-2), (-8), (-1)],\n"
        "    ]\n"
        "    for index in 0 ..< xs.length() {\n"
        "        x := xs[index]\n"
        "        if by_0(x) != of[index][0] { wrong += 1 }\n"
        "        if by_1(x) != of[index][1] { wrong += 1 }\n"
        "        if by_2(x) != of[index][2] { wrong += 1 }\n"
        "        if by_3(x) != of[index][3] { wrong += 1 }\n"
        "        if by_4(x) != of[index][4] { wrong += 1 }\n"
        "        if by_5(x) != of[index][5] { wrong += 1 }\n"
        "        if by_6(x) != of[index][6] { wrong += 1 }\n"
        "        if by_7(x) != of[index][7] { wrong += 1 }\n"
        "        if by_8(x) != of[index][8] { wrong += 1 }\n"
        "        if by_9(x) != of[index][9] { wrong += 1 }\n"
        "        if by_10(x) != of[index][10] { wrong += 1 }\n"
        "        if by_11(x) != of[index][11] { wrong += 1 }\n"
        "        if by_12(x) != of[index][12] { wrong += 1 }\n"
        "        if by_13(x) != of[index][13] { wrong += 1 }\n"
        "    }\n"
        "    return wrong\n"
        "}\n"
        "\n"
        "export zero :: function(x int) int {\n"
        "    d := x - x\n"
        "    return x % d\n"
        "}\n"
        "\n"
        "export less :: function(x int) int {\n"
        "    return x % (-1)\n"
        "}\n";
    for (uint32_t level = 0; level < 2; level++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {};
        options.unoptimized = level == 1;
        const compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program);
        const text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
        PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
        context_t *running = create_context({.allocator = context->allocator});
        int32_t gives = -1;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "run"), &gives) == call_status_t::returned && gives == 0);
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "less"), &gives, INT32_MIN + 1) == call_status_t::returned && gives == 0);
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "zero"), &gives, 5) == call_status_t::trapped && trap(running).kind == trap_kind_t::division_by_zero);
        destroy(running);
        destroy(program);
        destroy(compiler);
    }
}

// ---- structs and handles --------------------------------------------------------------------------------------------

static ticket_t _ticket(int32_t number)
{
    return {.bits = 0xa000000000000000 + static_cast<uint64_t>(number)};
}

static bool _is_ticket(const ticket_t &ticket, int32_t number)
{
    return ticket.bits == _ticket(number).bits;
}

template <typename type> static void _swap(type &one, type &other)
{
    const type held = one;
    one = other;
    other = held;
}

static optional_t<pair_t> _paired(bool any, pair_t pair)
{
    return {.held = pair, .present = any};
}

static int32_t _summed(ticket_t ticket, pair_t pair, tiny_t tiny, wide_t wide, const pair_t &other, const tiny_t &less, const wide_t &more)
{
    return static_cast<int32_t>(ticket.bits & 0xff) + pair.x * 10 + pair.y * 100 + tiny.only + static_cast<int32_t>(wide.at[4]) + other.y + less.only + static_cast<int32_t>(more.at[0]);
}

// 70 parameters, a handle and a struct of its size in turn, and the other way about past the 64 that one word tells
// apart.
#define TWO ticket_t, pair_t
#define TEN TWO, TWO, TWO, TWO, TWO
static int32_t _past(TEN, TEN, TEN, TEN, TEN, TEN, TWO, TWO, pair_t pair, ticket_t ticket, pair_t, ticket_t, const pair_t &other, ticket_t last)
{
    return _is_ticket(ticket, 9) && _is_ticket(last, 9) ? pair.x * 10 + other.y : -1;
}
#undef TEN
#undef TWO

static const char STRUCTS[] = R"(import scene

export run :: function() int {
    ticket := scene.ticket(7)
    pair := scene.pair { .x = -3, .y = 4 }
    tiny := scene.tiny { .only = uint8(200) }
    wide := scene.wide{}
    wide.at[0] = float64(5.0)
    wide.at[4] = float64(6.0)
    if !scene.is_ticket(ticket, 7) || scene.same_ticket(ticket) != ticket { return 1 }
    if scene.same_pair(pair) != pair || scene.seen_pair(pair) != pair { return 2 }
    if scene.same_tiny(tiny) != tiny || scene.same_wide(wide) != wide { return 3 }
    one, other := scene.swapped_tickets(ticket, scene.ticket(8))
    if !scene.is_ticket(one, 8) || !scene.is_ticket(other, 7) { return 4 }
    first, second := scene.swapped_pairs(pair, scene.pair { .x = 1, .y = 2 })
    if first.y != 2 || second != pair { return 5 }
    scene.swap_tickets(&mutable one, &mutable other)
    scene.swap_pairs(&mutable first, &mutable second)
    if !scene.is_ticket(one, 7) || first != pair || second.x != 1 { return 6 }
    if scene.summed(ticket, pair, tiny, wide, pair, tiny, wide) != 7 - 30 + 400 + 200 + 6 + 4 + 200 + 5 { return 7 }
    held := scene.paired(true, pair) ?? scene.pair{}
    if held != pair || scene.paired(false, pair) != none { return 8 }
    nine := scene.ticket(9)
    if scene.past(PAST) != -26 { return 9 }
    return 0
}
)";

void a_struct_as_small_as_a_handle_is_read_where_it_stands(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    const module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_handle<ticket_t>(scene, "ticket_id") && add_type(scene, "pair", {field("x", &pair_t::x), field("y", &pair_t::y)}) && add_type(scene, "tiny", {field("only", &tiny_t::only)}) && add_type(scene, "wide", {field("at", &wide_t::at)}));
    PYCO_SCRIPT_CHECK(context, add_function(scene, "ticket", _ticket) && add_function(scene, "is_ticket", _is_ticket) && add_function(scene, "same_ticket", _same<ticket_t>) && add_function(scene, "same_pair", _same<pair_t>) && add_function(scene, "seen_pair", _seen<pair_t>) &&
                                   add_function(scene, "same_tiny", _same<tiny_t>) && add_function(scene, "same_wide", _seen<wide_t>) && add_function(scene, "swapped_tickets", _swapped<ticket_t>) && add_function(scene, "swapped_pairs", _swapped<pair_t>) &&
                                   add_function(scene, "swap_tickets", _swap<ticket_t>) && add_function(scene, "swap_pairs", _swap<pair_t>) && add_function(scene, "summed", _summed) && add_function(scene, "paired", _paired) && add_function(scene, "past", _past));
    char text[4096] = {};
    const char *at = strstr(STRUCTS, "PAST");
    memcpy(text, STRUCTS, static_cast<size_t>(at - STRUCTS));
    for (uint32_t pairs = 0; pairs < 35; pairs++)
    {
        strcat(text, pairs == 0 ? "nine, pair" : pairs < 32 ? ", nine, pair" : ", pair, nine");
    }
    strcat(text, at + 4);
    int32_t gives = -1;
    const call_status_t status = _runs(context, host, text, &gives);
    printf("structs and handles: %d\n", gives);
    PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gives == 0);
}

// ---- what is given back ---------------------------------------------------------------------------------------------

template <uint8_t bits> static mood_t _mood()
{
    return static_cast<mood_t>(bits); // 3 is no case of its
}

template <uint8_t bits> static values_t<int32_t, mood_t> _number_and_mood()
{
    return {.first = 5, .second = static_cast<mood_t>(bits)};
}

template <uint8_t bits> static flagged_t _flagged()
{
    return {.number = 5, .mood = static_cast<mood_t>(bits)};
}

template <uint8_t bits> static void _write_mood(mood_t &mood)
{
    mood = static_cast<mood_t>(bits);
}

template <uint8_t bits> static void _write_flagged(flagged_t &flagged)
{
    flagged.mood = static_cast<mood_t>(bits);
}

static note_t _note(host_call_t *call, int32_t number)
{
    note_t made = {.text = {}, .number = number};
    static_cast<void>(!make_text(call, {.data = "a note", .length = 6}, &made.text) && (raise_out_of_memory(call), true));
    return made;
}

static text_t _word(int32_t which)
{
    static const char *const WORDS[] = {"", "ash", "a word past what a register or two would hold", "h\xC3\xA9llo"};
    const char *word = WORDS[which & 3];
    return {.data = word, .length = static_cast<uint32_t>(strlen(word))};
}

// Results given twice, by hand: the last stands, and the text before it is let go.
static void _twice(host_call_t *call, void *)
{
    give_text(call, 0, {.data = "the first", .length = 9});
    give_text(call, 0, {.data = "last", .length = 4});
    const flagged_t flagged[] = {{.number = 1, .mood = mood_t::loud}, {.number = 2, .mood = mood_t::calm}};
    give_bytes(call, 1, &flagged[0], sizeof(flagged_t));
    give_bytes(call, 1, &flagged[1], sizeof(flagged_t));
    give(call, 2, {.type = value_type_t::int32, .as = {.int32 = 1}});
    give(call, 2, {.type = value_type_t::int32, .as = {.int32 = 7}});
}

// Two results of three, the enum's among them.
static void _all_but_one(host_call_t *call, void *)
{
    const uint8_t calm = 0;
    give_bytes(call, 0, &calm, 1);
    give(call, 2, {.type = value_type_t::int32, .as = {.int32 = 7}});
}

// The first of two numbers.
static void _all_but_the_last(host_call_t *call, void *)
{
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = 7}});
}

template <uint8_t bits> static bool _offer_moods(module_t scene)
{
    const function_row_t twice = _row("twice", "function() (string, scene.flagged, int)", _twice);
    const function_row_t all_but_the_last = _row("all_but_the_last", "function() (int, int)", _all_but_the_last);
    const function_row_t all_but_one = _row("all_but_one", "function() (scene.mood, int, int)", _all_but_one);
    return add_enum<mood_t>(scene, "mood", {{"calm", mood_t::calm}, {"loud", mood_t::loud}}) && add_type(scene, "flagged", {field("number", &flagged_t::number), field("mood", &flagged_t::mood)}) &&
           add_type(scene, "note", {field("text", &note_t::text), field("number", &note_t::number)}) && add_function(scene, "mood_of", _mood<bits>) && add_function(scene, "number_and_mood", _number_and_mood<bits>) &&
           add_function(scene, "flagged_of", _flagged<bits>) && add_function(scene, "write_mood", _write_mood<bits>) && add_function(scene, "write_flagged", _write_flagged<bits>) && add_function(scene, "note_of", _note) && add_function(scene, "word", _word) &&
           add_function(scene, &twice) && add_function(scene, &all_but_one) && add_function(scene, &all_but_the_last);
}

void what_a_host_gives_is_held_to_its_type(test::context_t *context)
{
    // Every value one of its type's.
    static const char HOLDS[] = R"(import scene

export run :: function() int {
    mood := scene.mood.calm
    flagged := scene.flagged{}
    if scene.mood_of() != scene.mood.loud { return 1 }
    number, other := scene.number_and_mood()
    if number != 5 || other != scene.mood.loud { return 2 }
    if scene.flagged_of().mood != scene.mood.loud || scene.flagged_of().number != 5 { return 3 }
    scene.write_mood(&mutable mood)
    scene.write_flagged(&mutable flagged)
    if mood != scene.mood.loud || flagged.mood != scene.mood.loud { return 4 }
    length := 0
    word := ""
    notes := []scene.note{}
    for which in 0 ..< 40 {
        word = scene.word(which)
        length += word.length()
        notes.push(scene.note_of(which))
    }
    if length != 10 * (3 + 45 + 6) || word != "héllo" || notes[7].text != "a note" || notes[7].number != 7 { return 5 }
    text, last, seven := scene.twice()
    if text != "last" || last.number != 2 || seven != 7 { return 6 }
    return 0
}
)";
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, _offer_moods<200>(add_module(host, "scene")));
    int32_t gives = -1;
    call_status_t status = _runs(context, host, HOLDS, &gives);
    printf("what a host gives: %d\n", gives);
    PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gives == 0);
    // And each that isn't.
    struct broken_t
    {
        const char *text;
        const char *message;
    };
    const broken_t BROKEN[] = {
        {"import scene\n\nexport run :: function() int { return if scene.mood_of() == scene.mood.calm then 1 else 0 }\n", "gave a value its type doesn't have as result 0"},
        {"import scene\n\nexport run :: function() int {\n    number, mood := scene.number_and_mood()\n    return if mood == scene.mood.calm then number else 0\n}\n", "gave a value its type doesn't have as result 1"},
        {"import scene\n\nexport run :: function() int { return scene.flagged_of().number }\n", "gave a value its type doesn't have as result 0"},
        {"import scene\n\nexport run :: function() int {\n    mood := scene.mood.calm\n    scene.write_mood(&mutable mood)\n    return if mood == scene.mood.calm then 1 else 0\n}\n", "left a value its type doesn't have in argument 0"},
        {"import scene\n\nexport run :: function() int {\n    flagged := scene.flagged{}\n    scene.write_flagged(&mutable flagged)\n    return flagged.number\n}\n", "left a value its type doesn't have in argument 0"},
        {"import scene\n\nexport run :: function() int {\n    one, other := scene.all_but_the_last()\n    return one + other\n}\n", "returned without giving result 1"},
        {"import scene\n\nexport run :: function() int {\n    mood, one, other := scene.all_but_one()\n    return if mood == scene.mood.calm then one + other else 0\n}\n", "returned without giving result 1"},
    };
    for (const broken_t &broken : BROKEN)
    {
        host = create_host(context->allocator);
        PYCO_SCRIPT_CHECK(context, _offer_moods<3>(add_module(host, "scene")));
        status = _runs(context, host, broken.text, &gives, broken.message);
        PYCO_SCRIPT_CHECK(context, status == call_status_t::broken_promise);
    }
}

// ---- a type that a name alone says ----------------------------------------------------------------------------------

static int32_t _by_value(misnamed_t given)
{
    return given.at[63];
}

static int32_t _by_reference(const misnamed_t &given)
{
    return given.at[63];
}

static void _written_over(misnamed_t &given)
{
    given.at[63] = 1;
}

static int32_t _in_optional(const optional_t<misnamed_t> &given)
{
    return given.held.at[63];
}

static misnamed_t _given_back()
{
    return {};
}

void a_types_size_is_held_where_a_name_alone_says_it(test::context_t *context)
{
    static const char *const TEXTS[] = {
        "import scene\n\nexport run :: function() int { return scene.by_value(scene.pair{}) }\n",
        "import scene\n\nexport run :: function() int { return scene.by_reference(scene.pair{}) }\n",
        "import scene\n\nexport run :: function() int {\n    pair := scene.pair{}\n    scene.written_over(&mutable pair)\n    return pair.x\n}\n",
        "import scene\n\nexport run :: function() int { return scene.in_optional(scene.pair{}) }\n",
        "import scene\n\nexport run :: function() int { return scene.given_back().x }\n",
    };
    for (const char *text : TEXTS)
    {
        host_t *host = create_host(context->allocator);
        const module_t scene = add_module(host, "scene");
        PYCO_SCRIPT_CHECK(context, add_type(scene, "pair", {field("x", &pair_t::x), field("y", &pair_t::y)}) && add_function(scene, "by_value", _by_value) && add_function(scene, "by_reference", _by_reference) && add_function(scene, "written_over", _written_over) &&
                                       add_function(scene, "in_optional", _in_optional) && add_function(scene, "given_back", _given_back));
        int32_t gives = -1;
        const call_status_t status = _runs(context, host, text, &gives, "as another type than its own");
        PYCO_SCRIPT_CHECK(context, status == call_status_t::broken_promise);
    }
}
