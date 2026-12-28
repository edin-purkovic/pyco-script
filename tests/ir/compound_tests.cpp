// tests/ir/compound_tests.cpp - a compound assignment against its own value, by every type and kind of target (04,
// AQ679).

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

namespace
{
    // A type of a compound operator: a value, what the value's call writes over it, what the call gives, and the value
    // and what was given under the operator, worked out by hand.
    struct typed_row_t
    {
        const char *type;
        const char *start;
        const char *written;
        const char *given;
        const char *compound;
        const char *result;
    };

    const typed_row_t TYPES[] = {
        {"int", "5", "90", "3", "+=", "8"},
        {"uint8", "uint8(5)", "uint8(90)", "uint8(3)", "-=", "uint8(2)"},
        {"float", "1.5", "9.0", "2.0", "*=", "3.0"},
        {"string", "\"a\"", "\"z\"", "\"b\"", "+=", "\"ab\""},
        {"vec3", "vec3(1.0, 2.0, 3.0)", "vec3(9.0, 9.0, 9.0)", "vec3(1.0, 1.0, 1.0)", "+=", "vec3(2.0, 3.0, 4.0)"},
        {"ivec2", "ivec2(1, 2)", "ivec2(9, 9)", "ivec2(1, 1)", "-=", "ivec2(0, 1)"},
        {"mat3", "mat3(vec3(1.0, 1.0, 1.0), vec3(2.0, 2.0, 2.0), vec3(3.0, 3.0, 3.0))", "mat3(vec3(9.0, 9.0, 9.0), vec3(9.0, 9.0, 9.0), vec3(9.0, 9.0, 9.0))",
         "mat3(vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0))", "+=", "mat3(vec3(2.0, 2.0, 2.0), vec3(3.0, 3.0, 3.0), vec3(4.0, 4.0, 4.0))"},
    };

    // A kind of target: the type of the variable it stands in and that variable's value, `T` the type and `S` its
    // start; the path to it; and what the call does beside writing it, so that an array it is reached through grows.
    struct target_row_t
    {
        const char *name;
        const char *root;
        const char *made;
        const char *path;
        const char *grown;
        const char *element; // a reference loop's over the variable, and the path from it; null where it is no array
        const char *element_path;
    };

#define INNER "inner { .at = S }"
#define OUTER "outer { .held = " INNER ", .list = [S, S], .rows = [" INNER ", " INNER "], .fixed = [S, S] }"
#define OUTER_GROWN "    root.list.push(root.list[0])\n    root.rows.push(root.rows[0])\n"
    const target_row_t TARGETS[] = {
        {"a variable", "T", "S", "", "", nullptr, nullptr},
        {"a field", "inner", INNER, ".at", "", nullptr, nullptr},
        {"a nested field", "outer", OUTER, ".held.at", OUTER_GROWN, nullptr, nullptr},
        {"an element", "[]T", "[S, S]", "[1]", "    root.push(root[0])\n", "T", ""},
        {"a fixed array's element", "[2]T", "[2]T{}", "[1]", "", "T", ""},
        {"a field of an element", "[]inner", "[" INNER ", " INNER "]", "[1].at", "    root.push(root[0])\n", "inner", ".at"},
        {"an element of a field", "outer", OUTER, ".list[1]", OUTER_GROWN, nullptr, nullptr},
        {"a field of an element of a field", "outer", OUTER, ".rows[1].at", OUTER_GROWN, nullptr, nullptr},
        {"a fixed array's element, a field", "outer", OUTER, ".fixed[1]", OUTER_GROWN, nullptr, nullptr},
        {"an element of an element", "[][]T", "[[S, S], [S, S]]", "[1][1]", "    root.push(root[0])\n", "[]T", "[1]"},
    };
#undef INNER
#undef OUTER
#undef OUTER_GROWN

    // How the target's variable is named where the write stands, and by what the value writes it.
    enum class way_t : uint32_t
    {
        local = 0,
        parameter,
        loop,
        method,
        count,
    };

    const char *const WAYS[] = {"by a local", "by a parameter", "by a reference loop", "by `this`"};
    static_assert(PYCO_SCRIPT_COUNT_OF(WAYS) == static_cast<uint32_t>(way_t::count), "a name for each way");

    // What a mark in a piece of a program stands for, or null for a character that is its own: `@` the target's path
    // and `$` the loop's element's, and, standing alone, `T`, `S`, `W`, `G`, `O` and `R` the type's row, `V` and `M`
    // the variable's type and value, `X` what the call does beside, and `E` the loop's element's type.
    const char *_mark(char mark, bool alone, const typed_row_t &type, const target_row_t &target)
    {
        switch (alone || mark == '@' || mark == '$' ? mark : '\0')
        {
        case '@': return target.path;
        case '$': return target.element_path;
        case 'T': return type.type;
        case 'S': return type.start;
        case 'W': return type.written;
        case 'G': return type.given;
        case 'O': return type.compound;
        case 'R': return type.result;
        case 'V': return target.root;
        case 'M': return target.made;
        case 'X': return target.grown;
        case 'E': return target.element;
        default: return nullptr;
        }
    }

    bool _in_word(char byte)
    {
        return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
    }

    // `text` with each mark written as what it stands for, whose own marks are written so too, and `#` as the case's
    // number.
    bool _write(core::string_builder_t *out, const char *text, const typed_row_t &type, const target_row_t &target, uint32_t number)
    {
        bool written = true;
        for (const char *at = text; *at != '\0' && written; at++)
        {
            const char *meant = _mark(*at, (at == text || !_in_word(at[-1])) && !_in_word(at[1]), type, target);
            written = *at == '#' ? core::append_unsigned(out, number) : meant != nullptr ? _write(out, meant, type, target, number) : core::append_byte(out, *at);
        }
        return written;
    }

    const char *const CHANGE = "change_# :: function(&mutable root V) T {\n    root@ = W\nX    return G\n}\n\n";
    const char *const CASES[] = {
        "case_# :: function() bool {\n    root := M\n    root@ = S\n    root@ O change_#(&mutable root)\n    return root@ == R\n}\n\n",
        "by_# :: function(&mutable root V) {\n    root@ O change_#(&mutable root)\n}\n\ncase_# :: function() bool {\n    root := M\n    root@ = S\n    by_#(&mutable root)\n    return root@ == R\n}\n\n",
        "item_# :: function(&mutable item E) T {\n    item$ = W\n    return G\n}\n\ncase_# :: function() bool {\n    root := M\n    for &mutable item in root {\n        item$ = S\n        item$ O item_#(&mutable item)\n    }\n    return root@ == R\n}\n\n",
        ("holder_# :: struct { root V }\n\nholder_#.next :: mutable function() T {\n    this.root@ = W\n    return G\n}\n\nholder_#.run :: mutable function() {\n    this.root@ O this.next()\n}\n\n"
        "case_# :: function() bool {\n    held := holder_# { .root = M }\n    held.root@ = S\n    held.run()\n    return held.root@ == R\n}\n\n"),
    };
}

void a_compound_write_reads_its_target_before_its_value(test::context_t *context)
{
    // 04's order, by every type a compound operator takes and every kind of target, however its variable is named: the
    // target as it was before the value's call wrote it, and grew what it stands in, and the result written after. The
    // expected values are 04's sentence worked out by hand, since every level, the interpreter and the evaluator run
    // what one builder makes and agree on an order it has wrong (AQ679).
    uint32_t cases = 0;
    for (const typed_row_t &type : TYPES)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t main = {.bytes = {.allocator = context->allocator}};
        bool written = _write(&text, "inner :: struct { other int, at T }\n\nouter :: struct { other int, held inner, list []T, rows []inner, fixed [2]T }\n\n", type, TARGETS[0], 0) &&
                       core::append(&main, core::text("main :: function() int {\n"));
        uint32_t first = cases;
        for (uint32_t target = 0; target < PYCO_SCRIPT_COUNT_OF(TARGETS); target++)
        {
            for (uint32_t way = 0; way < static_cast<uint32_t>(way_t::count); way++)
            {
                bool loop = way == static_cast<uint32_t>(way_t::loop);
                if (loop && TARGETS[target].element == nullptr)
                {
                    continue;
                }
                bool changed = way == static_cast<uint32_t>(way_t::local) || way == static_cast<uint32_t>(way_t::parameter);
                written = written && (!changed || _write(&text, CHANGE, type, TARGETS[target], cases)) && _write(&text, CASES[way], type, TARGETS[target], cases) &&
                          _write(&main, "    if !case_#() {\n        return #\n    }\n", type, TARGETS[target], cases);
                cases++;
            }
        }
        written = written && core::append(&main, core::text("    return -1\n}\n")) && core::append(&text, core::view(&main)) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        bool right = runs_as(context, text.bytes.data, "returned -1", type.type);
        if (!right)
        {
            printf("%s: the case's number is counted from %u, %u ways a target: %s, %s, %s, %s\n", type.type, first, static_cast<uint32_t>(way_t::count), WAYS[0], WAYS[1], WAYS[2], WAYS[3]);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&main.bytes);
        core::destroy(&text.bytes);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, cases, 238u);
}

void a_generics_constants_are_its_instances(test::context_t *context)
{
    // AQ682: an instance reads each constant of its generic's body as the generic's own check found it, before a use
    // gave it a type, so a distinct integer's shift and rotation take a constant count there as they do anywhere (16):
    // each form of one, on two bases, in a function and in a method.
    const char *COUNTS = "apples :: distinct int8\n"
                          "pears :: distinct uint64\n"
                          "TWO :: 2\n"
                          "\n"
                          "crate[T] :: struct { tag apples, held T, l []pears }\n"
                          "\n"
                          "crate[T].moved :: mutable function() {\n"
                          "    this.tag <<= 1\n"
                          "    this.l[0] >>= TWO\n"
                          "    this.tag = this.tag >> (1 + 2)\n"
                          "}\n"
                          "\n"
                          "shifted :: function[T](_x T) bool {\n"
                          "    small := apples(40)\n"
                          "    large := pears(3)\n"
                          "    if small >> 3 != 5 || small >> TWO != 10 || small >> (1 + 2) != 5 || small >> (if TWO == 2 then 1 else 3) != 20 || small << (1 << 1) != apples(-96) {\n"
                          "        return false\n"
                          "    }\n"
                          "    if large << 40 != 3298534883328 || large << (TWO + 40) != 13194139533312 || rotate_right(large, 1) != pears(9223372036854775809) || rotate_left(small, TWO) != apples(-96) {\n"
                          "        return false\n"
                          "    }\n"
                          "    small <<= 1\n"
                          "    small >>= TWO\n"
                          "    large <<= (8 - 5)\n"
                          "    return small == 20 && large == 24\n"
                          "}\n"
                          "\n"
                          "main :: function() int {\n"
                          "    held := crate[string] { .tag = 40, .held = \"a\", .l = [pears(9)] }\n"
                          "    held.moved()\n"
                          "    if held.tag != 10 || held.l[0] != 2 {\n"
                          "        return 1\n"
                          "    }\n"
                          "    if !shifted(\"a\") || !shifted(2.5) {\n"
                          "        return 2\n"
                          "    }\n"
                          "    return -1\n"
                          "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, COUNTS, "returned -1", "a distinct integer's constant counts"));
    // AQ683: constants that wait for a type, an `if` expression's and a `match`'s arms and a shift's left operand, take
    // `T` from each place that is one, and a literal's elements that of a `T` after them (03, 14); a `?T` and a result
    // give them the type of the value they wrap, in a generic or out of one.
    const char *WAITING = "apples :: distinct int8\n"
                          "fault :: enum { worse }\n"
                          "\n"
                          "box[T] :: struct { v T, l []T }\n"
                          "\n"
                          "given :: function[T: numeric](x T, y T) T {\n"
                          "    return if x > y then 4 else 5\n"
                          "}\n"
                          "\n"
                          "picked :: function[T: integer](k int, x T) T {\n"
                          "    return match k {\n"
                          "        1 => 4\n"
                          "        _ => 1 << x\n"
                          "    }\n"
                          "}\n"
                          "\n"
                          "last :: function[T](_first T, second T) T {\n"
                          "    return second\n"
                          "}\n"
                          "\n"
                          "perhaps :: function[T: integer](x T, full bool) ?T {\n"
                          "    return if full then 1 << x else none\n"
                          "}\n"
                          "\n"
                          "checked :: function[T: integer](x T, full bool) T or fault {\n"
                          "    if !full {\n"
                          "        fail fault.worse\n"
                          "    }\n"
                          "    return if x > 1 then 7 else 6\n"
                          "}\n"
                          "\n"
                          "placed :: function[T: integer](x T, y T) bool {\n"
                          "    held := x\n"
                          "    held = if x > y then 4 else 5\n"
                          "    more, other := x, y\n"
                          "    more, other = 1 << x, if x > y then 2 else 3\n"
                          "    boxed := box[T] { .v = if x > y then 4 else 6, .l = [if x > y then 1 else 2] }\n"
                          "    boxed.l.push(1 << x)\n"
                          "    boxed.l[0] = match x {\n"
                          "        3 => 9\n"
                          "        _ => 8\n"
                          "    }\n"
                          "    mixed := [1, x, 7]\n"
                          "    named := [\"a\": 1, \"b\": x]\n"
                          "    named[\"c\"] = if x > y then 4 else 5\n"
                          "    chained := x\n"
                          "    chained = x + (if x > y then 4 else 5) - x\n"
                          "    if chained != 5 || held != 5 || more != 8 || other != 3 || boxed.v != 6 || boxed.l != [T(9), 8] || mixed != [T(1), x, T(7)] {\n"
                          "        return false\n"
                          "    }\n"
                          "    if (named[\"a\"] ?? x) != 1 || (named[\"c\"] ?? x) != 5 || last(x, if x > y then 4 else 5) != 5 {\n"
                          "        return false\n"
                          "    }\n"
                          "    return given(x, y) == 5 && picked(1, x) == 4 && picked(2, x) == 8 && (perhaps(x, true) ?? x) == 8 && perhaps(x, false) == none && (checked(x, true) ?? x) == 7\n"
                          "}\n"
                          "\n"
                          "wrapped :: function(full bool, n uint8) (?uint8, ?uint8, uint8 or fault) {\n"
                          "    return if full then 4 else 5, 1 << n, if full then 6 else 7\n"
                          "}\n"
                          "\n"
                          "main :: function() int {\n"
                          "    if !placed(3, 4) || !placed(int8(3), int8(4)) || !placed(uint64(3), uint64(4)) || !placed(apples(3), apples(4)) {\n"
                          "        return 1\n"
                          "    }\n"
                          "    if given(1.5, 0.5) != 4.0 || given(float64(0.5), float64(1.5)) != 5.0 {\n"
                          "        return 2\n"
                          "    }\n"
                          "    first, second, third := wrapped(true, 3)\n"
                          "    if first != 4 || second != 8 || (third ?? 0) != 6 {\n"
                          "        return 3\n"
                          "    }\n"
                          "    return -1\n"
                          "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, WAITING, "returned -1", "constants that wait for a type"));
}

void a_generics_increment_is_its_instances(test::context_t *context)
{
    // `x++` and `x--` where `x` is of a type parameter that `numeric` or `integer` constrains, at each kind of target,
    // for an instance of every numeric type and of a distinct one: `x += 1` and `x -= 1` (04, AQ681).
    const char *PROGRAM = "meters :: distinct float\napples :: distinct int8\n\n"
                          "box[T: numeric] :: struct { v T, l []T }\n\n"
                          "box[T].step :: mutable function() {\n    this.v++\n    this.l[1]--\n}\n\n"
                          "bump :: function[T: integer](&mutable at T) {\n    at++\n}\n\n"
                          "two :: function[T](first T, second T) [2]T {\n    return [first, second]\n}\n\n"
                          "stepped :: function[T: numeric](x T) bool {\n"
                          "    held := x\n    held++\n    held++\n    held--\n"
                          "    boxes := [box[T] { .v = x, .l = [x, x] }]\n    boxes[0].v++\n    boxes[0].l[1]++\n    boxes[0].step()\n"
                          "    pair := two(x, x)\n    pair[1]--\n"
                          "    named := [\"a\": x]\n    if &mutable at := named[\"a\"] {\n        at++\n    }\n"
                          "    for &mutable item in boxes[0].l {\n        item++\n    }\n"
                          "    return held == x + 1 && boxes[0].v == x + 2 && boxes[0].l == [x + 1, x + 1] && pair[1] == x - 1 && (named[\"a\"] ?? x) == x + 1\n}\n\n"
                          "whole :: function[T: integer](x T) bool {\n    held := x\n    held--\n    bump(&mutable held)\n    bump(&mutable held)\n    return held == x + 1\n}\n\n"
                          "main :: function() int {\n"
                          "    if !stepped(5) || !stepped(int8(5)) || !stepped(int16(5)) || !stepped(int64(5)) {\n        return 1\n    }\n"
                          "    if !stepped(uint8(5)) || !stepped(uint16(5)) || !stepped(uint32(5)) || !stepped(uint64(5)) {\n        return 2\n    }\n"
                          "    if !stepped(1.5) || !stepped(float64(1.5)) || !stepped(meters(1.5)) || !stepped(apples(5)) {\n        return 3\n    }\n"
                          "    if !whole(5) || !whole(int8(5)) || !whole(uint64(5)) || !whole(apples(5)) {\n        return 4\n    }\n"
                          "    return -1\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, PROGRAM, "returned -1", "each numeric type"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, "next :: function[T: numeric](x T) T {\n    held := x\n    held++\n    return held\n}\n\nmain :: function() int8 {\n    return next(int8.MAXIMUM)\n}\n", "trapped with integer_overflow at 3:9", "past an instance's own width"));
}
