// tests/api/holder_tests.cpp - a value that nothing reads any more holds nothing back (docs/language/11, "When values
// are destroyed", plans/007-boundary 07-8, AQ784): a loop that grows an array, a map or a text costs its growth, in
// the bytes it asks its context's allocator for, whatever reads of it stand beside the growth. The programs are drawn
// from the tables below, each a use beside a growth in one of a loop's shapes, and each says itself whether what its
// uses read was right, since a use counts on what the growth has made so far.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// The marks of a row's text: `$X` the container's place, `$L` how many elements it has, a variable of the program's,
// `$K` its kind, which names the helpers, `$V` a name of the use's or the shape's own, `$T` the type; and in a shape, a
// line alone, `$U` the use's lines and `$G` the growth's, each at that line's indent.
struct _kind_t
{
    const char *name;
    const char *type;
    const char *filled; // the value of `n` elements, from `$K_filled(n)`
    const char *few;    // `other`, of two elements
    const char *grows;
    int32_t elements; // of 32 KB or more, a table's entries among them
};

static const _kind_t KINDS[] = {
    {"list", "[]int", "    held := []int{}\n    for at in 0 ..< n {\n        held.push(at)\n    }\n    return held\n", "[7, 8]", "$X.push($L)\n$L += 1", 8192},
    {"names", "[]string", "    held := []string{}\n    for at in 0 ..< n {\n        held.push(\"v\")\n    }\n    return held\n", "[\"a\", \"b\"]", "$X.push(\"v\")\n$L += 1", 8192},
    {"text", "string", "    held := \"\"\n    for at in 0 ..< n {\n        held += \"a\"\n    }\n    return held\n", "\"zz\"", "$X += \"a\"\n$L += 1", 32768},
    {"table", "[int: int]", "    held := [int: int]{}\n    for at in 0 ..< n {\n        held[at] = at\n    }\n    return held\n", "[-1: 5, -2: 6]", "$X[$L] = $L\n$X[$L - 1] = $L - 1\n$L += 1", 8192},
};

constexpr uint32_t LIST = 1u << 0;
constexpr uint32_t NAMES = 1u << 1;
constexpr uint32_t TEXT = 1u << 2;
constexpr uint32_t TABLE = 1u << 3;
constexpr uint32_t ALL = LIST | NAMES | TEXT | TABLE;

// What each kind's uses and shapes call: `$K_more` grows its container, a call then the turn's one row that can tell a
// holder. `sized` is satisfied by every kind.
static const char HELPERS[] = R"($K_filled :: function(n int) $T {
$F}

$K_same :: function(held $T) $T { return held }

$K_size :: function(held $T) int { return held.length() }

$K_maybe :: function(held $T, on bool) ?$T { return if on then held else none }

$K_box :: struct { held $T, spare int }

$K_box.size :: function() int { return this.held.length() }

$K_box.read :: function(&mutable by_way int) int {
    by_way += 1
    return this.held.length() + by_way
}

$K_choice :: enum { many(held $T), nothing }

$K_wrapped :: function(held $T, on bool) $K_choice { return if on then $K_choice.many(held) else $K_choice.nothing }

$K_both :: function(held $T, other $T) ($T, $T) { return held, other }

$K_read :: function(held $T, &mutable by_way int) int {
    by_way += 1
    return held.length() + by_way
}

$K_more :: function(&mutable held $T, &mutable length int) {
    $G
}

)";

static const char SHARED[] = R"(sized :: interface { length :: function() int }

size_of :: function(value sized) int { return value.length() }

called :: function(work function() int) int { return work() }

total :: function(&values span[int]) int {
    sum := 0
    for value in values { sum += value }
    return sum
}

at_place :: function(held []int, place int) int { return held[place] }

)";

// A use: an expression that reads the container and leaves a second holder of it with nothing left to read, and the
// int it gives; or, with no `gives`, lines that add to `t` and to `e`.
struct _use_t
{
    uint32_t kinds;
    const char *text;
    const char *gives;
};

static const _use_t USES[] = {
    {LIST, "$X[$X.length() - 1]", "$L - 1"},
    {LIST, "$X[min(3, $L - 1)]", "3"},
    {LIST, "$X[at_place($X, 2)]", "2"},
    {LIST, "$K_same($X)[2]", "2"},
    {LIST, "$X.last() ?? -1", "$L - 1"},
    {LIST, "$X[1 ..< 4][1]", "2"},
    {LIST, "total($X[0 ..< 3])", "3"},
    {LIST, "total($X[0 ..< $K_size($X) - $L + 3])", "3"},
    {LIST, "[$X, other][0][1]", "1"},
    {LIST | NAMES | TEXT, "$X[$X.length() - 2 ..< $X.length()].length()", "2"},
    {LIST | NAMES, "[$X, other].length()", "2"},
    {NAMES, "$X[$X.length() - 1].length()", "1"},
    {NAMES, "$X[min(3, $L - 1)].length()", "1"},
    {TEXT, "int($X.byte($X.length() - 1))", "97"},
    {TEXT, "($X[0 ..< min(2, $L)] + other).length()", "4"},
    {TEXT, "(if $X < other then 1 else 0)", "1"},
    {TABLE, "$X[$X.length() - 1] ?? -1", "$L - 1"},
    {TABLE, "(if $X.contains($K_size($X) - 1) then 1 else 0)", "1"},
    {ALL, "$K_size($X)", "$L"},
    {ALL, "$K_same($X).length()", "$L"},
    {ALL, "$K_same($K_same($X)).length()", "$L"},
    {ALL, "(if i % 2 == 0 then $X else other).length()", "(if i % 2 == 0 then $L else 2)"},
    {ALL, "$K_box { .held = $X }.size()", "$L"},
    {ALL, "($K_maybe($X, i % 3 != 0) ?? other).length()", "(if i % 3 != 0 then $L else 2)"},
    {ALL, "must($K_maybe($X, true)).length()", "$L"},
    {ALL, "(if $X == other then 1 else 0)", "0"},
    {ALL, "(if $K_same($X) != other then 1 else 0)", "1"},
    {ALL, "size_of($X)", "$L"},
    {ALL, "$K_read($X, &mutable spare) - spare", "$L"},
    {ALL, "$K_box { .held = $X }.read(&mutable spare) - spare", "$L"},
    {ALL, "$V := $X\nt += $V.length()\ne += $L", nullptr},
    {ALL, "$V := $K_box { .held = $X }\nt += $V.held.length()\ne += $L", nullptr},
    {ALL, "$V, $V_other := $X, other\nt += $V.length() + $V_other.length()\ne += $L + 2", nullptr},
    {ALL, "$V, $V_other := $K_both($X, other)\nt += $V.length() + $V_other.length()\ne += $L + 2", nullptr},
    {ALL, "if $V := $K_maybe($X, i % 3 == 0) {\n    t += $V.length()\n    e += $L\n}", nullptr},
    {ALL, "$V := called(function() int { return other.length() })\nt += $V + $K_size($X)\ne += $L + 2", nullptr},
    {ALL, "$V := $X\nt += called(function() int { return $V.length() })\ne += $L", nullptr},
    {ALL, "match $K_wrapped($X, i % 3 == 0) {\n    .many($V) => {\n        t += $V.length()\n        e += $L\n    }\n    .nothing => { t += 0 }\n}", nullptr},
    {LIST, "for $V in $X {\n    t += $V + 1\n    e += 1\n    break\n}", nullptr},
    {TEXT, "for $V in $X {\n    t += int($V)\n    e += 97\n    break\n}", nullptr},
    {LIST, "for $V in $X[0 ..< 3] {\n    t += $V\n    e += 1\n}", nullptr},
};

// Where the use and the growth stand in a turn.
static const char *const SHAPES[] = {
    "$U\n$G\n",
    "$G\n$U\n",
    "if i % 2 == 0 {\n    $U\n} else {\n    $U\n}\n$G\n",
    "if i % 3 == 0 {\n    $U\n    $G\n    continue\n}\n$U\n$G\n",
    "for $V in 0 ..< 3 {\n    $U\n    if $V == i % 3 { break }\n    $G\n}\n$G\n",
    "defer {\n    $G\n}\n$U\n",
    "$V := $X\nif i % 2 == 0 {\n    t += $V.length()\n    e += $L\n} else {\n    $G\n}\n$U\n",
    "$V := $X\nmatch i % 3 {\n    0 => {\n        t += $V.length()\n        e += $L\n    }\n    1 => {\n        $G\n    }\n    _ => {\n        $U\n        $G\n    }\n}\n",
    "$V := $X\n$V_length := $L\nif i % 7 == 0 {\n    $X = $V\n    $L = $V_length\n} else {\n    $G\n    $U\n}\n",
    "$V := $X\nif i % 2 == 0 {\n    t += $V.length()\n    e += $L\n} else {\n    for $V_j in 0 ..< 2 {\n        $G\n    }\n}\n$U\n",
    "match i % 3 {\n    0 => {\n        $U\n    }\n    1 => { t += 0 }\n    _ => {\n        $U\n        $G\n    }\n}\n$G\n",
    "$U\n$K_more(&mutable $X, &mutable $L)\n",
    "$V := $X\nif i % 2 == 0 {\n    t += $V.length()\n    e += $L\n} else {\n    $K_more(&mutable $X, &mutable $L)\n}\n$U\n",
};

// What stands before the loop, and the container's place in it.
struct _place_t
{
    const char *declared;
    const char *place;
    const char *parameters; // of the function that holds the loop, called by the entry with what `declared` made
};

static const _place_t PLACES[] = {
    {"held := $K_filled(n)", "held"},
    {"box := $K_box { .held = $K_filled(n) }", "box.held"},
    {"rows := [2]$T{}\nrows[1] = $K_filled(n)", "rows[1]"},
    {"rows := [other, $K_filled(n)]", "rows[1]"},
    {"boxes := [$K_box { .held = other }, $K_box { .held = $K_filled(n) }]", "boxes[1].held"},
};

constexpr int32_t TURNS = 96;
constexpr uint64_t WHOLE = 32768;    // the least a container's elements take
constexpr uint32_t DRAWN = 24;       // the loops of a program whose uses and shapes stand within one another
constexpr uint32_t WITHIN = UINT32_MAX; // a use to be drawn

struct _asked_t
{
    const allocator_t *from;
    uint64_t bytes;
};

static void *_take(void *user_data, size_t size, size_t alignment)
{
    _asked_t *asked = static_cast<_asked_t *>(user_data);
    asked->bytes += size;
    return asked->from->allocate(asked->from->user_data, size, alignment);
}

static void *_take_again(void *user_data, void *memory, size_t old_size, size_t size, size_t alignment)
{
    _asked_t *asked = static_cast<_asked_t *>(user_data);
    asked->bytes += size;
    return asked->from->reallocate(asked->from->user_data, memory, old_size, size, alignment);
}

static void _give(void *user_data, void *memory, size_t size, size_t alignment)
{
    _asked_t *asked = static_cast<_asked_t *>(user_data);
    asked->from->free(asked->from->user_data, memory, size, alignment);
}

// A program being written, and what its marks stand for.
struct _writing_t
{
    core::string_builder_t *out;
    const _kind_t *kind;
    uint32_t bit; // the kind's, among a use's
    const char *place;
    test::random_t *random;
    uint32_t names;  // the names its uses and its shapes took
    uint32_t name;   // the one `$V` stands for
    uint32_t within; // the shapes the line being written stands in
    bool kept;
};

static void _put(_writing_t *writing, const char *text, uint32_t length)
{
    writing->kept = writing->kept && core::append(writing->out, core::string_view_t{.data = text, .length = length});
}

static void _write(_writing_t *writing, const char *text, uint32_t indent, uint32_t use);

static void _new_line(_writing_t *writing, uint32_t indent)
{
    _put(writing, "\n", 1);
    for (uint32_t at = 0; at < indent; at++)
    {
        _put(writing, "    ", 4);
    }
}

// A use's lines: its own, or its expression added to `t` and what it gives to `e`.
static void _write_use(_writing_t *writing, uint32_t indent, uint32_t row)
{
    const _use_t &use = USES[row];
    const uint32_t outer = writing->name;
    writing->name = writing->names++;
    if (use.gives != nullptr)
    {
        _put(writing, "t += ", 5);
        _write(writing, use.text, indent, WITHIN);
        _new_line(writing, indent);
        _put(writing, "e += ", 5);
        _write(writing, use.gives, indent, WITHIN);
    }
    else
    {
        _write(writing, use.text, indent, WITHIN);
    }
    writing->name = outer;
}

static void _write_shape(_writing_t *writing, uint32_t indent, uint32_t shape, uint32_t use)
{
    const uint32_t outer = writing->name;
    writing->name = writing->names++;
    writing->within++;
    _write(writing, SHAPES[shape], indent, use);
    writing->within--;
    writing->name = outer;
}

// One to three uses, a shape of more in place of one in three while they stand in fewer than three.
static void _write_drawn(_writing_t *writing, uint32_t indent)
{
    const uint32_t count = 1 + test::below(writing->random, 3);
    for (uint32_t at = 0; at < count && writing->kept; at++)
    {
        if (at > 0)
        {
            _new_line(writing, indent);
        }
        if (writing->within < 3 && test::below(writing->random, 3) == 0)
        {
            _write_shape(writing, indent, test::below(writing->random, PYCO_SCRIPT_COUNT_OF(SHAPES)), WITHIN);
            continue;
        }
        uint32_t use = test::below(writing->random, PYCO_SCRIPT_COUNT_OF(USES));
        while ((USES[use].kinds & writing->bit) == 0)
        {
            use = test::below(writing->random, PYCO_SCRIPT_COUNT_OF(USES));
        }
        _write_use(writing, indent, use);
    }
}

// `text` with its marks replaced, its further lines at `indent`; `use` the row its `$U` stands for, or WITHIN.
static void _write(_writing_t *writing, const char *text, uint32_t indent, uint32_t use)
{
    uint32_t within = 0; // four blanks a step, of the line being written
    bool leading = true;
    for (const char *at = text; *at != 0; at++)
    {
        if (*at == '\n')
        {
            if (at[1] != 0)
            {
                _new_line(writing, indent);
            }
            leading = true;
            within = 0;
            continue;
        }
        if (leading && strncmp(at, "    ", 4) == 0)
        {
            within++;
            _put(writing, at, 4);
            at += 3;
            continue;
        }
        leading = false;
        if (*at != '$')
        {
            _put(writing, at, 1);
            continue;
        }
        at++;
        char number[16] = {};
        switch (*at)
        {
        case 'X':
            _write(writing, writing->place, indent, WITHIN);
            break;
        case 'L':
            _put(writing, "length", 6);
            break;
        case 'K':
            _put(writing, writing->kind->name, static_cast<uint32_t>(strlen(writing->kind->name)));
            break;
        case 'T':
            _put(writing, writing->kind->type, static_cast<uint32_t>(strlen(writing->kind->type)));
            break;
        case 'F':
            _put(writing, writing->kind->filled, static_cast<uint32_t>(strlen(writing->kind->filled)));
            break;
        case 'V':
            _put(writing, number, static_cast<uint32_t>(snprintf(number, sizeof(number), "v%u", writing->name)));
            break;
        case 'U':
            if (use == WITHIN)
            {
                _write_drawn(writing, indent + within);
            }
            else
            {
                _write_use(writing, indent + within, use);
            }
            break;
        case 'G':
            _write(writing, writing->kind->grows, indent + within, WITHIN);
            break;
        default:
            writing->kept = false;
            break;
        }
    }
}

// A function `loop_<n>`: its container at a place drawn, and `shape` around `use`, or uses drawn.
static void _write_loop(_writing_t *writing, uint32_t number, uint32_t shape, uint32_t use)
{
    const _place_t &place = PLACES[test::below(writing->random, PYCO_SCRIPT_COUNT_OF(PLACES))];
    char line[96] = {};
    _put(writing, line, static_cast<uint32_t>(snprintf(line, sizeof(line), "export loop_%u :: function(n int, turns int) int {\n    length := n\n    spare := 0\n    other := ", number)));
    _write(writing, writing->kind->few, 0, WITHIN);
    _new_line(writing, 1);
    _write(writing, place.declared, 1, WITHIN);
    writing->place = place.place;
    writing->names = 0;
    writing->within = 0;
    const char BEFORE[] = "\n    t := 0\n    e := 0\n    for i in 0 ..< turns {\n        spare = spare & 7\n        ";
    _put(writing, BEFORE, static_cast<uint32_t>(sizeof(BEFORE) - 1));
    _write_shape(writing, 2, shape, use);
    _write(writing, "\n    }\n    return if t == e && $X.length() == length then length else -1\n}\n\n", 0, WITHIN);
}

// A program of one kind: each use in each shape by turns, a round's a step on from the last's, then DRAWN loops of
// more within one another; the count of its loops, each one's use in `uses`.
static uint32_t _write_program(core::string_builder_t *out, uint32_t kind, test::random_t *random, uint32_t rounds, core::array_t<uint32_t> *uses)
{
    _writing_t writing = {.out = out, .kind = &KINDS[kind], .bit = 1u << kind, .place = "", .random = random, .names = 0, .name = 0, .within = 0, .kept = true};
    _put(&writing, SHARED, static_cast<uint32_t>(sizeof(SHARED) - 1));
    writing.place = "held"; // the parameter `$K_more` grows
    _write(&writing, HELPERS, 0, WITHIN);
    for (uint32_t round = 0; round < rounds; round++)
    {
        for (uint32_t use = 0; use < PYCO_SCRIPT_COUNT_OF(USES) && writing.kept; use++)
        {
            if ((USES[use].kinds & writing.bit) != 0)
            {
                _write_loop(&writing, uses->count, (use + round) % PYCO_SCRIPT_COUNT_OF(SHAPES), use);
                writing.kept = writing.kept && core::push(uses, use);
            }
        }
    }
    for (uint32_t drawn = 0; drawn < DRAWN && writing.kept; drawn++)
    {
        _write_loop(&writing, uses->count, test::below(random, PYCO_SCRIPT_COUNT_OF(SHAPES)), WITHIN);
        writing.kept = writing.kept && core::push(uses, WITHIN);
    }
    return writing.kept ? uses->count : 0;
}

// Each loop of a program run for no turn and for TURNS of them: what the turns asked for beyond that is their growth,
// a block of twice the bytes at most once, and what a use makes for itself. A copy each turn asks for the whole of the
// container each turn, and one a third of the turns is past the bound too.
static void _run_program(test::context_t *context, uint32_t kind, bool unoptimized, test::random_t *random)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::array_t<uint32_t> uses = {.allocator = context->allocator};
    const uint32_t loops = _write_program(&text, kind, random, 2, &uses);
    PYCO_SCRIPT_REQUIRE(context, loops > 0);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    if (compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, options, &program) != compiled_t::compiled)
    {
        const text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length < 1500 ? listed.length : 1500), listed.data);
    }
    destroy(compiler);
    if (program == nullptr)
    {
        printf("%.*s\n", static_cast<int>(text.bytes.count), text.bytes.data);
    }
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    _asked_t asked = {.from = context->allocator, .bytes = 0};
    const allocator_t counting = {.allocate = _take, .reallocate = context->allocator->reallocate != nullptr ? _take_again : nullptr, .free = _give, .user_data = &asked};
    context_options_t running_options = {};
    running_options.allocator = &counting;
    context_t *running = create_context(running_options);
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    uint32_t dear = 0;
    for (uint32_t loop = 0; loop < loops; loop++)
    {
        char name[24] = {};
        snprintf(name, sizeof(name), "loop_%u", loop);
        const entry_t<int32_t(int32_t, int32_t)> entry = find_entry<int32_t(int32_t, int32_t)>(program, name);
        uint64_t bytes[2] = {};
        int32_t gave[2] = {-1, -1};
        const int32_t turns[2] = {0, TURNS};
        bool ran = static_cast<bool>(entry);
        for (uint32_t each = 0; each < 2 && ran; each++)
        {
            asked.bytes = 0;
            ran = call(running, entry, &gave[each], KINDS[kind].elements, turns[each]) == call_status_t::returned && gave[each] >= KINDS[kind].elements;
            bytes[each] = asked.bytes;
        }
        const uint64_t most = bytes[0] + (kind == 3 ? 24 : 6) * WHOLE + uint64_t{TURNS} * 2048;
        if (!ran || bytes[1] > most || gave[1] == gave[0])
        {
            const char *use = uses.data[loop] == WITHIN ? "uses drawn" : USES[uses.data[loop]].text;
            printf("%s, %s: loop_%u %s, %llu bytes asked for of %llu at most: %s\n", KINDS[kind].name, unoptimized ? "unoptimized" : "optimized", loop, ran ? "ran" : "was wrong", static_cast<unsigned long long>(bytes[1]), static_cast<unsigned long long>(most), use);
            dear++;
        }
    }
    PYCO_SCRIPT_CHECK(context, dear == 0);
    if (dear != 0)
    {
        printf("%.*s\n", static_cast<int>(text.bytes.count), text.bytes.data);
    }
    destroy(running);
    destroy(program);
    core::destroy(&uses);
    core::destroy(&text.bytes);
}

void a_value_nothing_reads_holds_nothing_back(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    for (uint32_t kind = 0; kind < PYCO_SCRIPT_COUNT_OF(KINDS); kind++)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            _run_program(context, kind, level == 0, &random);
        }
    }
}

void a_value_that_is_read_later_is_a_holder(test::context_t *context)
{
    // The count's control: a copy that is read after the growth is a second holder, and the growth copies the whole.
    const char *text = "export kept :: function(n int, turns int) int {\n    held := []int{}\n    for at in 0 ..< n { held.push(at) }\n    t := 0\n    for i in 0 ..< turns {\n        before := held\n        held.push(i)\n        t += held.length() - before.length()\n    }\n    return t\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = compile_printed(compiler, text);
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    _asked_t asked = {.from = context->allocator, .bytes = 0};
    const allocator_t counting = {.allocate = _take, .reallocate = context->allocator->reallocate != nullptr ? _take_again : nullptr, .free = _give, .user_data = &asked};
    context_options_t options = {};
    options.allocator = &counting;
    context_t *running = create_context(options);
    int32_t gave = 0;
    PYCO_SCRIPT_CHECK(context, running != nullptr && call(running, find_entry<int32_t(int32_t, int32_t)>(program, "kept"), &gave, 8192, TURNS) == call_status_t::returned && gave == TURNS);
    PYCO_SCRIPT_CHECK(context, asked.bytes > uint64_t{TURNS} * WHOLE);
    destroy(running);
    destroy(program);
}

// A value beside a write of its own variable (07-8): by a later argument, by `&mutable` of the same variable, by a
// `mutable` receiver that takes a field of its own, through a field, an element, a match's binding, a capture, an
// index, a slice's bounds, a comparison, a text, a map, an interface, a vector and a `defer`. Each reads what it was
// where it is written (11), so the builder keeps it, though it keeps no value beside a call that writes another's.
static const char BESIDE[] = R"(bag :: struct { xs []int, name string, n int }

bag.grow :: mutable function() int {
    this.xs.push(100)
    this.name += "!"
    this.n += 1
    return this.n
}

bag.take :: mutable function(more []int, name string) int {
    this.xs.push(7)
    this.name += "?"
    return more.length() * 10 + name.length() + this.xs.length() * 1000
}

bag.both :: mutable function() int { return tell(this.xs, this.name, this.grow()) * 1000 + tell(this.xs, this.name, 0) }

bag.whole :: mutable function() int { return weigh(this, this.grow()) }

weigh :: function(b bag, n int) int { return b.xs.length() * 100 + b.name.length() * 10 + n + b.n }

tell :: function(xs []int, name string, n int) int { return xs.length() * 100 + name.length() * 10 + n }

bump :: function(&mutable xs []int) int {
    xs.push(5)
    xs[0] = 50
    return xs.length()
}

wide :: function(&mutable name string) int {
    name += "abc"
    return name.length()
}

size :: function(xs []int) int { return xs.length() * 100 + xs[0] }

count :: function(xs []int, n int) int { return xs.length() * 100 + xs[0] * 10 + n }

late :: function(xs []int, &mutable ys []int) int {
    ys.push(9)
    ys[0] = 77
    return xs.length() * 1000 + xs[0] * 10 + ys.length()
}

keep :: function(xs []int, n int) []int {
    ys := xs
    ys.push(n)
    return ys
}

same :: function(xs []int) []int { return xs }

pair :: function(a []int, b []int) ([]int, []int) { return a, b }

down :: function(xs []int, n int) int {
    if n == 0 { return xs.length() }
    ys := xs
    ys.push(n)
    return down(ys, n - 1) * 3 + xs.length()
}

grid :: struct { cells [3]int, tag string }

stir :: function(&mutable g grid) int {
    g.cells[1] = 99
    g.tag = "zz"
    return 1
}

look :: function(g grid, n int) int { return g.cells[1] * 100 + g.tag.length() * 10 + n }

look3 :: function(c [3]int, n int) int { return c[1] * 100 + n }

apply :: function(f function() int, &mutable xs []int) int {
    xs.push(1)
    return f() * 10 + xs.length()
}

mode :: enum { many(xs []int, n int), nothing }

turn :: function(&mutable m mode) int {
    m = mode.nothing
    return 3
}

swap_in :: function(a []int, &mutable rows [][]int) int {
    rows[0].push(1)
    rows.push([4])
    return a.length() * 10 + rows.length()
}

reader :: interface { size :: function(more []int) int }

bag.size :: function(more []int) int { return this.xs.length() * 10 + more.length() }

through :: function(r reader, xs []int, n int) int { return r.size(xs) * 10 + n }

export b_later :: function(n int) int {
    xs := [1, 2, 3]
    return count(xs, bump(&mutable xs)) * 100000 + count(xs, n)
}

export b_beside :: function(n int) int {
    xs := [1, 2, 3]
    return late(xs, &mutable xs) * 10000 + size(xs) + n
}

export b_receiver :: function(n int) int {
    b := bag { .xs = [1, 2], .name = "ab", .n = n }
    first := b.take(b.xs, b.name)
    return first * 10 + tell(b.xs, b.name, b.grow())
}

export b_this :: function(n int) int {
    b := bag { .xs = [1, 2], .name = "ab", .n = n }
    return b.both() + b.whole()
}

export b_struct :: function(n int) int {
    b := bag { .xs = [1, 2], .name = "ab", .n = n }
    return weigh(b, b.grow()) * 1000 + weigh(b, 0)
}

export b_field :: function(n int) int {
    b := bag { .xs = [1, 2], .name = "ab", .n = n }
    return tell(b.xs, b.name, bump(&mutable b.xs) + wide(&mutable b.name)) * 1000 + tell(b.xs, b.name, 0)
}

export b_assigned :: function(n int) int {
    xs := [1, 2, 3]
    xs = keep(xs, n)
    xs = same(xs)
    xs = keep(same(keep(xs, 8)), bump(&mutable xs))
    ys := xs
    xs, ys = pair(ys, keep(xs, 4))
    return size(xs) * 1000 + size(ys)
}

export b_down :: function(n int) int { return down([1, 2], n % 5 + 3) }

export b_fixed :: function(n int) int {
    g := grid { .cells = [1, 2, 3], .tag = "a" }
    a := look(g, stir(&mutable g))
    g.cells[1] = 5
    b := look3(g.cells, stir(&mutable g))
    c := look3((g.cells), n)
    return a * 1000000 + b * 1000 + c
}

export b_capture :: function(n int) int {
    xs := [1, 2, 3]
    return apply(function() int { return size(xs) }, &mutable xs) + n
}

export b_matched :: function(n int) int {
    m := mode.many([1, 2, 3], n)
    t := 0
    match m {
        .many(xs, k) => { t += count(xs, turn(&mutable m)) * 10 + k }
        .nothing => { t += 1 }
    }
    match m {
        .many(xs, k) => { t += 1000000 }
        .nothing => { t += 2000000 }
    }
    return t
}

export b_rows :: function(n int) int {
    rows := [[1, 2], [3]]
    a := swap_in(rows[0], &mutable rows)
    b := count(rows[1], bump(&mutable rows[1]))
    for &mutable row in rows { a += count(row, bump(&mutable row)) }
    for row in rows { a += count(row, bump(&mutable rows[0])) }
    return a * 10000 + b + rows[0].length()
}

export b_index :: function(n int) int {
    xs := [1, 2, 3]
    a := xs[bump(&mutable xs) - 4]
    b := xs[1 ..< bump(&mutable xs) - 1].length()
    c := if xs == keep(xs, bump(&mutable xs)) then 1 else 2
    d := if same(xs) == xs then 1 else 2
    e := xs[xs.length() - 1] + xs[size(xs) % 3]
    return a * 100000 + b * 10000 + c * 1000 + d * 100 + e + n
}

export b_text :: function(n int) int {
    s := "ab"
    a := (s + "{wide(&mutable s)}").length()
    b := if s < s[0 ..< wide(&mutable s) - 3] then 1 else 2
    c := s[wide(&mutable s) - 11 ..< 8].length()
    return a * 10000 + b * 1000 + c * 10 + s.length() + n
}

export b_map :: function(n int) int {
    m := [1: [1], 2: [2, 2]]
    a := (m[grown(&mutable m)] ?? [0, 0, 0]).length()
    b := size(m[2] ?? [9])
    return a * 10000 + b + m.length() + n
}

grown :: function(&mutable m [int: []int]) int {
    m[2] = [4, 4, 4, 4]
    m[3] = [1]
    return 2
}

export b_interface :: function(n int) int {
    b := bag { .xs = [1, 2], .name = "ab", .n = n }
    a := through(b, b.xs, b.grow())
    c := through(b, b.xs, bump(&mutable b.xs))
    return a * 100000 + c
}

export b_vector :: function(n int) int {
    v := vec3(1.0, 2.0, 3.0)
    w := v * lifted(&mutable v) + v
    return int(w.x) * 100 + int(w.y) * 10 + n
}

lifted :: function(&mutable v vec3) float {
    v.y = 7.0
    return 2.0
}

export b_defer :: function(n int) int {
    xs := [1, 2, 3]
    a := closing(&mutable xs)
    return a * 1000 + size(xs) + n
}

closing :: function(&mutable xs []int) int {
    defer { xs.push(4) }
    return size(xs)
}
)";

// Each one's answer for 3, worked out apart from the compiler.
struct _answer_t
{
    const char *name;
    int32_t gives;
};

static const _answer_t ANSWERS[] = {
    {"b_later", 31400903},
    {"b_beside", 30140480},
    {"b_receiver", 30554},
    {"b_this", 224669},
    {"b_struct", 227334},
    {"b_field", 228350},
    {"b_assigned", 601701},
    {"b_down", 8201},
    {"b_fixed", 211510903},
    {"b_capture", 3017},
    {"b_matched", 2003133},
    {"b_rows", 36000139},
    {"b_index", 132111},
    {"b_text", 32094},
    {"b_map", 20410},
    {"b_interface", 22400334},
    {"b_vector", 413},
    {"b_defer", 301404},
};

void a_value_beside_a_write_of_its_own_is_what_it_was(test::context_t *context)
{
    for (uint32_t level = 0; level < 2; level++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        compile_options_t options = {};
        options.unoptimized = level == 0;
        program_t *program = compile_printed(compiler, BESIDE, options);
        destroy(compiler);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        context_t *running = create_context({.allocator = context->allocator});
        PYCO_SCRIPT_REQUIRE(context, running != nullptr);
        for (const _answer_t &answer : ANSWERS)
        {
            int32_t gave = 0;
            const bool returned = call(running, find_entry<int32_t(int32_t)>(program, answer.name), &gave, 3) == call_status_t::returned;
            if (!returned || gave != answer.gives)
            {
                printf("%s at level %u: %d, %d expected\n", answer.name, level, gave, answer.gives);
            }
            PYCO_SCRIPT_CHECK(context, returned && gave == answer.gives);
        }
        destroy(running);
        destroy(program);
    }
}
