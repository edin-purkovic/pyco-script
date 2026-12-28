// tests/ir/waiting_tests.cpp - constants that wait for a type (03, AQ685): every kind of expression that waits, at
// every place that gives a type, in types of each kind, run to values worked out by hand; and what a conversion makes
// of one.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

namespace
{
    // An expression that waits, of a bool `c` and an int `k`: its value in halves for `c` true and `k` 1, then for `c`
    // false and `k` 2.
    struct waiting_row_t
    {
        const char *text;
        bool floating;
        bool integers; // an operation of integers alone, which a float's place refuses
        bool negates;  // `-` of an integer, which an unsigned type refuses
        bool counted;  // a shift by the `int` `k`, which a distinct type's value is not shifted by (16)
        int32_t first;
        int32_t second;
    };

#define ARMS "(if c then 7 else 3)"
#define MATCHED "(match k {\n        1 => 7\n        2 => 5\n        _ => 3\n    })"
    const waiting_row_t WAITING[] = {
        {ARMS, false, false, false, false, 14, 6},
        {"(if c then (if k == 1 then 9 else 2) else 3)", false, false, false, false, 18, 6},
        {MATCHED, false, false, false, false, 14, 10},
        {"(1 << k)", false, true, false, true, 4, 8},
        {"((if c then 60 else 8) >> 2)", false, true, false, false, 30, 4},
        {"(2 + 3 + " ARMS ")", false, false, false, false, 24, 16},
        {"(" ARMS " + " MATCHED " * 2)", false, false, false, false, 42, 26},
        {"(" ARMS " / 2)", false, true, false, false, 6, 2},
        {"(" ARMS " % 4)", false, true, false, false, 6, 6},
        {"((" ARMS " | 8) & 6)", false, true, false, false, 12, 4},
        {"~(~" ARMS ")", false, true, false, false, 14, 6},
        {"-(-" ARMS ")", false, false, true, false, 14, 6},
        {"(if c then " ARMS " / 2 else (1 << k) + 1)", false, true, false, true, 6, 10},
        {"(if c then 2 else 1.5)", true, false, false, false, 4, 3},
        {"(" ARMS " + 0.5)", true, false, false, false, 15, 7},
        {"(" ARMS " / 2.0)", true, false, false, false, 7, 3},
        {"(8.0 - -(if c then 2.5 else 1.5))", true, false, false, false, 21, 19},
    };
#undef MATCHED
#undef ARMS

    // A place that gives a type `T`, in a function of `c`, `k` and a value `x` of the type, 11: `$` stands for what
    // waits, and the function gives it `times` over and `more` halves beside.
    struct place_row_t
    {
        const char *text;
        int32_t times;
        int32_t more;
    };

    const place_row_t PLACES[] = {
        {"    return given($)\n", 1, 0},
        {"    return $\n", 1, 0},
        {"    held := ?T{}\n    held = $\n    return held ?? x\n", 1, 0},
        {"    return perhaps($) ?? x\n", 1, 0},
        {"    held := box { .v = $ }\n    return held.v\n", 1, 0},
        {"    held := x\n    held = $\n    return held\n", 1, 0},
        {"    held := x\n    held += $\n    return held\n", 1, 22},
        {"    return x + $\n", 1, 22},
        {"    return $ + x\n", 1, 22},
        {"    return 1 + 2 + $ + 3 + x + $\n", 2, 34},
        {"    return $ * 2 + x\n", 2, 22},
        {"    return [x, $][1]\n", 1, 0},
        {"    return [$, x][0]\n", 1, 0},
        {"    listed := [[x], [$, $]]\n    return listed[1][1]\n", 1, 0},
        {"    listed := []T{}\n    listed.push($)\n    return listed[0]\n", 1, 0},
        {"    named := [\"a\": x, \"b\": $]\n    return named[\"b\"] ?? x\n", 1, 0},
        {"    return if k < 100 then $ else x\n", 1, 0},
        {"    return if k > 100 then x else $\n", 1, 0},
        {"    return match k {\n        100 => x\n        _ => $\n    }\n", 1, 0},
        {"    held := ?T{}\n    return held ?? $\n", 1, 0},
        {"    return first($, x)\n", 1, 0},
        {"    return second(x, $)\n", 1, 0},
        {"    return if x != $ then $ else x\n", 1, 0},
        {"    listed := [x, $]\n    return if listed == [$, $] || listed != [11, $] then x else $\n", 1, 0},
        {"    listed := [x, x]\n    return if [$, 11] == listed then x else (if c then [$, 5] else listed)[0] - (if c then 0 else 11) + (if c then 0 else $)\n", 1, 0},
        {"    named := [\"a\": $, \"b\": x]\n    return if named == [\"b\": 11, \"a\": $] then $ else x\n", 1, 0},
    };

    // Places that give none, so what waits takes its kind's default.
    const place_row_t DEFAULTS[] = {
        {"    held := $\n    return held\n", 1, 0},
        {"    _ = $\n    listed := [$, $]\n    return listed[1]\n", 1, 0},
        {"    return if $ == $ && [$] == [$] then $ else x\n", 1, 0},
        {"    return first($, $)\n", 1, 0},
        {"    held, other := $, x\n    return held + other - x\n", 1, 0},
    };

    struct typed_row_t
    {
        const char *type;
        bool floating;
        bool is_signed;
        bool distinct;
        int32_t defaults; // the kind whose default the type is: 0 none, 1 an integer's, 2 a float's
    };

    const typed_row_t TYPES[] = {
        {"int", false, true, false, 1}, {"int8", false, true, false, 0}, {"uint8", false, false, false, 0}, {"int64", false, true, false, 0}, {"tile", false, true, true, 0}, {"float", true, true, false, 2}, {"float64", true, true, false, 0}, {"rate", true, true, true, 0},
    };

    bool _in_word(char byte)
    {
        return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
    }

    // `text` with `$` written as `waiting`, a `T` standing alone as `type` and `#` as `number`.
    bool _write(core::string_builder_t *out, const char *text, const char *type, const char *waiting, uint32_t number)
    {
        bool written = true;
        for (const char *at = text; *at != '\0' && written; at++)
        {
            bool alone = *at == 'T' && (at == text || !_in_word(at[-1])) && !_in_word(at[1]);
            written = *at == '#' ? core::append_unsigned(out, number) : *at == '$' ? _write(out, waiting, type, "", number) : alone ? core::append(out, core::text(type)) : core::append_byte(out, *at);
        }
        return written;
    }

    // `halves` as a value of the type, in the type.
    bool _number(core::string_builder_t *out, const typed_row_t &type, int32_t halves)
    {
        return core::append(out, core::text(type.type)) && core::append_byte(out, '(') && core::append_unsigned(out, static_cast<uint32_t>(halves / 2)) && (!type.floating || core::append(out, core::text(halves % 2 != 0 ? ".5" : ".0"))) &&
               core::append_byte(out, ')');
    }

    const char *const HEAD = "tile :: distinct int\nrate :: distinct float\n\nbox :: struct { v T }\n\n"
                             "given :: function(v T) T {\n    return v\n}\n\nperhaps :: function(v ?T) ?T {\n    return v\n}\n\n"
                             "first :: function[A](a A, _b A) A {\n    return a\n}\n\nsecond :: function[A](_a A, b A) A {\n    return b\n}\n\n";

    // One function a place and a waiting expression, and its two calls in `main`.
    bool _place(core::string_builder_t *text, core::string_builder_t *main, const typed_row_t &type, const waiting_row_t &waiting, const place_row_t &place, uint32_t number)
    {
        bool written = _write(text, "at_# :: function(c bool, k int, x T) T {\n", type.type, "", number) && _write(text, place.text, type.type, waiting.text, number) && core::append(text, core::text("}\n\n"));
        written = written && _write(main, "    if at_#(true, 1, 11) != ", type.type, "", number) && _number(main, type, waiting.first * place.times + place.more);
        written = written && _write(main, " || at_#(false, 2, 11) != ", type.type, "", number) && _number(main, type, waiting.second * place.times + place.more);
        return written && _write(main, " {\n        return #\n    }\n", type.type, "", number);
    }
}

void what_waits_takes_its_places_type(test::context_t *context)
{
    // AQ685: a ternary, a `match` and a shift of constants, each operation on one, and a literal of them, take the type
    // a constant would take in their place, on either side of an operator, through a chain, in a literal, as an arm and
    // as an argument a type parameter is inferred from; and where nothing gives one, the default of their kind. A type
    // a program, a function a place: the program gives the number of the first that is wrong.
    uint32_t cases = 0;
    for (const typed_row_t &type : TYPES)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t main = {.bytes = {.allocator = context->allocator}};
        bool written = _write(&text, HEAD, type.type, "", 0) && core::append(&main, core::text("main :: function() int {\n"));
        uint32_t number = 0;
        for (const waiting_row_t &waiting : WAITING)
        {
            bool refused = type.floating ? waiting.integers : waiting.floating || (waiting.negates && !type.is_signed) || (waiting.counted && type.distinct);
            for (uint32_t place = 0; place < PYCO_SCRIPT_COUNT_OF(PLACES) && !refused; place++)
            {
                written = written && _place(&text, &main, type, waiting, PLACES[place], number++);
            }
            for (uint32_t place = 0; place < PYCO_SCRIPT_COUNT_OF(DEFAULTS) && type.defaults == (waiting.floating ? 2 : 1); place++)
            {
                written = written && _place(&text, &main, type, waiting, DEFAULTS[place], number++);
            }
        }
        written = written && core::append(&main, core::text("    return -1\n}\n")) && core::append(&text, core::view(&main)) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        PYCO_SCRIPT_CHECK(context, runs_as(context, text.bytes.data, "returned -1", type.type));
        cases += number;
        core::destroy(&main.bytes);
        core::destroy(&text.bytes);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, cases, 2477u);
}

void a_conversion_reaches_what_waits(test::context_t *context)
{
    // AQ685: a conversion of a ternary or a `match` converts each arm by the constants' rule, a float's exact value
    // truncated; an operation is computed in the conversion's type where that is of its kind, and else in its default
    // type and then converted; a distinct type gives its base's; a deliberate conversion and `bit_cast` take the
    // default first (03). Two that wait compared take the default of the two together, and a shift's count that waits
    // is an `int`, or of the left's distinct type.
    const char *VALUES = "kind :: enum { low, mid, high }\n"
                         "long :: distinct int64\n"
                         "rate :: distinct float\n"
                         "\n"
                         "whole :: function(c bool, k int, n int) int {\n"
                         "    if int(if c then 2.75 else 1.5) != (if c then 2 else 1) || int(((if c then 16_777_217.0 else 0.5))) != (if c then 16_777_217 else 0) {\n"
                         "        return 1\n"
                         "    }\n"
                         "    if float(if c then 16_777_217 else 1) != (if c then 16_777_216.0 else 1.0) || float((if c then 7 else 3) / 2) != (if c then 3.0 else 1.0) {\n"
                         "        return 2\n"
                         "    }\n"
                         "    if float(1 << k) != (if c then 2.0 else 4.0) || int64(1 << n) != 1_099_511_627_776 || int64((1 << n) + 1) != 1_099_511_627_777 {\n"
                         "        return 3\n"
                         "    }\n"
                         "    if uint8((if c then 7 else 3) * 2.0) != (if c then 14 else 6) || int((if c then 7 else 3) * 0.5) != (if c then 3 else 1) {\n"
                         "        return 4\n"
                         "    }\n"
                         "    matched := int8(match k {\n"
                         "        1 => -4.9\n"
                         "        _ => 2\n"
                         "    })\n"
                         "    if matched != (if c then -4 else 2) || int(if c then (if k == 1 then 2.75 else 9.5) else 1.5) != (if c then 2 else 1) {\n"
                         "        return 5\n"
                         "    }\n"
                         "    if int(if c then (if k == 1 then 7 else 3) / 2.0 else 1.5) != (if c then 3 else 1) || float64(if c then (if k == 1 then 7 else 3) / 2 else 2) != (if c then 3.0 else 2.0) {\n"
                         "        return 6\n"
                         "    }\n"
                         "    if kind(if c then 1 else 0) != (if c then kind.mid else kind.low) || kind((if c then 1 else 0) + 1) != (if c then kind.high else kind.mid) {\n"
                         "        return 7\n"
                         "    }\n"
                         "    if long(1 << n) != 1_099_511_627_776 || long(if c then 3_000_000_000 else 5) != (if c then 3_000_000_000 else 5) || rate(if c then 1 else 2.5) != (if c then 1.0 else 2.5) {\n"
                         "        return 8\n"
                         "    }\n"
                         "    if saturating_convert[uint8](if c then 300 else 4) != (if c then 255 else 4) || wrapping_convert[uint8](if c then 257 else 4) != (if c then 1 else 4) {\n"
                         "        return 9\n"
                         "    }\n"
                         "    if (checked_convert[uint8](if c then 300 else 4) ?? 9) != (if c then 9 else 4) || bit_cast[uint32](if c then 1.0 else 2.0) != (if c then 1_065_353_216 else 1_073_741_824) {\n"
                         "        return 10\n"
                         "    }\n"
                         "    if ((if c then 7 else 3) < (if c then 7.5 else 2.5)) != c || ((if c then 1.5 else 2) == (if c then 1 else 2)) == c || ([if c then 1 else 2, 3] == [1.0, 3]) != c {\n"
                         "        return 11\n"
                         "    }\n"
                         "    if long(3) << (if c then 1 else 2) != (if c then 6 else 12) || 3 << (if c then 1 else 2) != (if c then 6 else 12) || uint8(48) >> (1 << k) != (if c then 12 else 3) {\n"
                         "        return 12\n"
                         "    }\n"
                         "    return 0\n"
                         "}\n"
                         "\n"
                         "main :: function() int {\n"
                         "    first := whole(true, 1, 40)\n"
                         "    return if first != 0 then first else whole(false, 2, 40) * 100 - 1\n"
                         "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, VALUES, "returned -1", "conversions of what waits"));
    // What traps does so where it is computed: an operation in the conversion's type, an operation of the other kind at
    // the conversion, and an arm's own at the arm.
    struct trap_row_t
    {
        const char *name;
        const char *value;
        const char *expected;
    };
    const trap_row_t TRAPS[] = {
        {"a product in a uint8", "int(uint8((if c then 7 else 3) * 100))", "trapped with integer_overflow at 4:43"},
        {"a shift past a uint8", "int(uint8(1 << n))", "trapped with shift_out_of_range at 4:24"},
        {"a float past an int", "int((if c then 7 else 3) * 1_000_000_000.0)", "trapped with conversion_out_of_range at 4:12"},
        {"an arm's float past an int8", "int(int8(if c then (if n == 8 then 7 else 3) * 100.0 else 1))", "trapped with conversion_out_of_range at 4:31"},
        {"no case's number", "int(kind(1 << n))", "trapped with conversion_out_of_range at 4:16"},
    };
    for (const trap_row_t &row : TRAPS)
    {
        char text[512];
        snprintf(text, sizeof text, "kind :: enum { low, mid }\n\nat :: function(c bool, n int) int {\n    return %s\n}\n\nmain :: function() int {\n    return at(true, 8)\n}\n", row.value);
        PYCO_SCRIPT_CHECK(context, runs_as(context, text, row.expected, row.name));
    }
}

void a_literal_takes_its_places_type(test::context_t *context)
{
    // AQ690: a literal takes the type an optional's or a result's place wraps, as a constant does: returned, stored, an
    // arm's, an element's and compared. A generic's literal waits wherever its parameter stands, so another argument
    // gives it its type, before it or after; where literals alone give the parameter, it takes their default, a
    // `float` where one of them holds a float.
    const char *LITERALS = "fault :: enum { worse }\n"
                           "\n"
                           "box :: struct { l []uint8, m [string: uint8], o ?[]uint8, f [2]uint8, d ?[string: uint8] }\n"
                           "\n"
                           "listed :: function(a uint8, b uint8) []uint8 {\n"
                           "    return [a, b]\n"
                           "}\n"
                           "\n"
                           "maybe :: function(c bool) ?[]uint8 {\n"
                           "    if c {\n"
                           "        return [9, 8]\n"
                           "    }\n"
                           "    return if c then [9, 8] else none\n"
                           "}\n"
                           "\n"
                           "result :: function(c bool, n int) []uint8 or fault {\n"
                           "    if !c {\n"
                           "        fail fault.worse\n"
                           "    }\n"
                           "    return match n {\n"
                           "        1 => [9, 8]\n"
                           "        _ => [1]\n"
                           "    }\n"
                           "}\n"
                           "\n"
                           "named :: function(c bool) (?[string: uint8], [string: uint8] or fault) {\n"
                           "    return [\"a\": 9], if c then [\"a\": 9] else [\"b\": 1]\n"
                           "}\n"
                           "\n"
                           "first :: function[T](a T, _b T) T {\n"
                           "    return a\n"
                           "}\n"
                           "\n"
                           "count :: function[T: comparable](a []T, b T) int {\n"
                           "    found := 0\n"
                           "    for item in a {\n"
                           "        found += if item == b then 1 else 0\n"
                           "    }\n"
                           "    return found\n"
                           "}\n"
                           "\n"
                           "seen :: function[T: comparable](&a span[T], b T) int {\n"
                           "    found := 0\n"
                           "    for item in a {\n"
                           "        found += if item == b then 1 else 0\n"
                           "    }\n"
                           "    return found\n"
                           "}\n"
                           "\n"
                           "pairs :: function[K: hashable, V: comparable](a [K: V], k K, v V) bool {\n"
                           "    return a[k] == v\n"
                           "}\n"
                           "\n"
                           "both :: function[T: comparable](a []T, &b span[T]) bool {\n"
                           "    return a[0] == b[0]\n"
                           "}\n"
                           "\n"
                           "ends :: function[T: comparable](a [2]T, b T) bool {\n"
                           "    return a[1] == b\n"
                           "}\n"
                           "\n"
                           "one :: function[T](a []T) T {\n"
                           "    return a[0]\n"
                           "}\n"
                           "\n"
                           "values :: function[K: hashable, V](m [K: V]) []V {\n"
                           "    out := []V{}\n"
                           "    for _, value in m {\n"
                           "        out.push(value)\n"
                           "    }\n"
                           "    return out\n"
                           "}\n"
                           "\n"
                           "keyed :: function[K: hashable, V](m [K: V], k K) ?V {\n"
                           "    return m[k]\n"
                           "}\n"
                           "\n"
                           "at :: function(c bool, n int, l []uint8) int {\n"
                           "    if l != ([9, 8]) || (if c then [9, 8] else [1]) != l || (if c then l else [1]) != [9, 8] || [l, [9, 8]] != [[9, 8], l] || [[l], [[9, 8]]][1][0] != l {\n"
                           "        return 1\n"
                           "    }\n"
                           "    if (maybe(c) ?? [1]) != [9, 8] || (maybe(!c) ?? [9, 8]) != l || (result(c, n) ?? [1]) != l || maybe(c) != [9, 8] || maybe(!c) != none {\n"
                           "        return 2\n"
                           "    }\n"
                           "    made := box { .l = [9, 8], .m = [\"a\": 1], .o = if c then [9, 8] else [1], .f = [9, 8], .d = [\"a\": 9] }\n"
                           "    made.o = [9, 8]\n"
                           "    if made.l != l || made.o != l || made.f != [9, 8] || [9, 8] != made.f || (made.d ?? [\"b\": 1]) != [\"a\": l[0]] {\n"
                           "        return 3\n"
                           "    }\n"
                           "    some, other := named(c)\n"
                           "    if (some ?? [\"b\": 1]) != [\"a\": l[0]] || (other ?? [\"b\": 1]) != [\"a\": 9] || [9: \"x\"] != [l[0]: \"x\"] || [\"a\": l, \"b\": [1, 2]][\"b\"] != [1, 2] {\n"
                           "        return 4\n"
                           "    }\n"
                           "    if first(l, [9, 8]) != [9, 8] || first([9, 8], l) != l || count([9, 8, 9], l[0]) != 2 || count(l, 8) != 1 || seen([9, 8, 9], l[0]) != 2 || seen(l, 8) != 1 {\n"
                           "        return 5\n"
                           "    }\n"
                           "    if !pairs([\"a\": 9], \"a\", l[0]) || !pairs([9: \"x\"], l[0], \"x\") || !pairs([1: 2, 3: 4], 3, 4) || !both(l, [9, 7]) || !both([9, 7], l) || !both([1], [1.0]) {\n"
                           "        return 6\n"
                           "    }\n"
                           "    if first([1, 2], [3]) != [1, 2] || count([1, 2.5], 2) != 0 || count([1, 2], 2.0) != 1 || seen([1, 2], 2.0) != 1 || [1, 2] != [1.0, 2] || [[1]] == [[2.5]] || [1: 2] != [1: 2.0] {\n"
                           "        return 7\n"
                           "    }\n"
                           "    if one([3, 2.5]) / 2 != 1.5 || one([3, 2]) / 2 != 1 || values([1: 3, 2: 2.5])[0] / 2 != 1.5 || values([l[0]: 3])[0] / 2 != 1 || one([[3, 2.5]])[0] / 2 != 1.5 {\n"
                           "        return 8\n"
                           "    }\n"
                           "    if keyed([9: 7], l[0]) != 7 || keyed([l[0]: 2.5], 9) != 2.5 || one([l, [3, 2]]) != l || one([[3, 2], l])[0] != l[0] - 6 {\n"
                           "        return 9\n"
                           "    }\n"
                           "    if !ends([9, 8], l[1]) || !ends([1, 2.5], 2.5) || ends([1, 2], 3) || !ends(made.f, 8) {\n"
                           "        return 10\n"
                           "    }\n"
                           "    return -1\n"
                           "}\n"
                           "\n"
                           "main :: function() int {\n"
                           "    n := 1\n"
                           "    return at(n == 1, n, listed(9, 8))\n"
                           "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, LITERALS, "returned -1", "literals in wrapped places and in inference"));
}

void a_literal_is_a_fixed_array_beside_one(test::context_t *context)
{
    // AQ691: a literal with a typed element beside a fixed array, in every place that gives a literal its type and on
    // either side: `==`, an element, a map's value, an arm, a generic's argument, an optional's value. Where nothing
    // gives it a length it is a `[]T`: it grows, and is compared with one.
    const char *LENGTHS = "tile :: distinct int\n"
                          "\n"
                          "box :: struct { p [2]int, q [2][2]int, o ?[2]int, n [2]string, l [][2]int, m [string: [2]int] }\n"
                          "\n"
                          "two :: function(x int, y int) [2]int {\n"
                          "    return [x, y]\n"
                          "}\n"
                          "\n"
                          "four :: function(x int, y int) [2][2]int {\n"
                          "    return [[x, 8], [9, y]]\n"
                          "}\n"
                          "\n"
                          "list :: function(x int, y int) []int {\n"
                          "    return [x, y]\n"
                          "}\n"
                          "\n"
                          "last :: function[T](a [2]T) T {\n"
                          "    return a[1]\n"
                          "}\n"
                          "\n"
                          "first :: function[T](a T, _b T) T {\n"
                          "    return a\n"
                          "}\n"
                          "\n"
                          "second :: function[T](_a T, b T) T {\n"
                          "    return b\n"
                          "}\n"
                          "\n"
                          "held :: function[T](a ?T, b T) T {\n"
                          "    return a ?? b\n"
                          "}\n"
                          "\n"
                          "corner :: function[T](a [2][2]T) T {\n"
                          "    return a[1][0]\n"
                          "}\n"
                          "\n"
                          "sum :: function[T: numeric](a [][2]T) T {\n"
                          "    total := a[0][0]\n"
                          "    for each in a {\n"
                          "        total += each[1]\n"
                          "    }\n"
                          "    return total\n"
                          "}\n"
                          "\n"
                          "ends :: function(&a span[int], b [2]int) int {\n"
                          "    return a[0] * 10 + b[1]\n"
                          "}\n"
                          "\n"
                          "at :: function(c bool, x int, y int, s string) int {\n"
                          "    p := two(x, 8)\n"
                          "    q := four(x, y)\n"
                          "    if p != [x, 8] || [x, 8] != p || !(p == [9, y]) || p == [x, 9] || [y, x] == p || q != [[x, 8], [9, y]] || [[x, 8], [9, y]] != q {\n"
                          "        return 1\n"
                          "    }\n"
                          "    if [s, \"b\"] != [\"a\", \"b\"] || ([2]string{}) == [s, \"b\"] || ([2]string{}) != [\"\", \"\"] || [\"\", s] == ([2]string{}) {\n"
                          "        return 2\n"
                          "    }\n"
                          "    if [p, [x, 8]][1] != p || [[x, 8], p][0] != p || [[p], [[x, 8]]][1][0] != p || [\"a\": p, \"b\": [y, x]][\"b\"] != [y, x] || [\"b\": [y, x], \"a\": p][\"b\"] != two(y, x) {\n"
                          "        return 3\n"
                          "    }\n"
                          "    if (if c then [x, 8] else p) != p || (if !c then p else [y, x]) != [y, x] || p != (if c then [x, 8] else [y, y]) || (if c then (if c then [x, 8] else [y]) else [x]) != [x, y] {\n"
                          "        return 4\n"
                          "    }\n"
                          "    by_match := match y {\n"
                          "        1 => p\n"
                          "        8 => [y, x]\n"
                          "        _ => [x, x]\n"
                          "    }\n"
                          "    if by_match != [y, x] || by_match != two(8, 9) {\n"
                          "        return 5\n"
                          "    }\n"
                          "    if first(p, [x, 9]) != p || second(p, [y, x]) != [y, x] || first([x, 8], p) != p || last([x, y]) != 8 || last([\"a\", s]) != \"a\" || last([x, 5]) != 5 || last(p) != 8 {\n"
                          "        return 6\n"
                          "    }\n"
                          "    if held([x, 8], two(y, y)) != p || corner([[x, y], [7, y]]) != 7 || corner([p, [x, x]]) != 9 || sum([p, [x, x]]) != 26 || sum([[x, 8], p]) != 25 || sum([[x, 8], [x, 9]]) != 26 {\n"
                          "        return 7\n"
                          "    }\n"
                          "    maybe := ?[2]int{}\n"
                          "    if maybe == [x, 8] || [x, 8] == maybe {\n"
                          "        return 8\n"
                          "    }\n"
                          "    maybe = [x, 8]\n"
                          "    if maybe != [x, 8] || (maybe ?? [y, y]) != p || (?[2]int{} ?? [y, x]) != [y, x] {\n"
                          "        return 9\n"
                          "    }\n"
                          "    made := box { .p = [x, 8], .q = [p, [9, y]], .o = [x, 8], .n = [s, \"b\"], .l = [[x, 8], p], .m = [\"a\": [x, 8]] }\n"
                          "    if made.p != p || made.q != q || made.o != p || made.n != [s, \"b\"] || made.l != [p, [x, 8]] || made.m[\"a\"] != [x, 8] {\n"
                          "        return 10\n"
                          "    }\n"
                          "    r := [x, 8]\n"
                          "    r.push(7)\n"
                          "    if r.length() != 3 || r != [x, 8, 7] || [x, y] != list(x, 8) || [[x], [8, y]] != [list(x, y)[0 ..< 1], [8, 8]] || [x, 8].length() != 2 || \"{[x, 8]}\" != \"[9, 8]\" {\n"
                          "        return 11\n"
                          "    }\n"
                          "    t := tile(x)\n"
                          "    if [t, 8] != [tile(9), tile(8)] || ([2]tile{}) == [t, 8] || ends([x, 1], [x, 7]) != 97 {\n"
                          "        return 12\n"
                          "    }\n"
                          "    count := 0\n"
                          "    for each in [x, 8] {\n"
                          "        count += each\n"
                          "    }\n"
                          "    return if count == 17 && ([x, 8] == [9, y]) && [x, 8] != [x] then -1 else 13\n"
                          "}\n"
                          "\n"
                          "main :: function() int {\n"
                          "    y := 8\n"
                          "    return at(y == 8, 9, y, \"a\")\n"
                          "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, LENGTHS, "returned -1", "literals beside fixed arrays"));
}

void a_literal_converts_to_a_distinct_type(test::context_t *context)
{
    // AQ693 (16 "Conversions"): a literal has no type of its own, so a conversion to a distinct type gives it the
    // base's, in parentheses and as an arm too, an array's, a map's, a fixed array's and a chain's; over an optional it
    // is the value held, as a constant is.
    const char *CONVERTED = "pair :: distinct [2]int\n"
                            "\n"
                            "names :: distinct []uint8\n"
                            "\n"
                            "table :: distinct [string: uint8]\n"
                            "\n"
                            "inner :: distinct names\n"
                            "\n"
                            "wide :: ?[2]int\n"
                            "\n"
                            "spot :: distinct wide\n"
                            "\n"
                            "listed :: ?[]uint8\n"
                            "\n"
                            "roll :: distinct listed\n"
                            "\n"
                            "halves :: distinct [2]?int\n"
                            "\n"
                            "counts :: distinct [string: ?int]\n"
                            "\n"
                            "two :: function(x int, y int) [2]int {\n"
                            "    return [x, y]\n"
                            "}\n"
                            "\n"
                            "list :: function(x uint8, y uint8) []uint8 {\n"
                            "    return [x, y]\n"
                            "}\n"
                            "\n"
                            "at :: function(c bool, n int, s uint8) int {\n"
                            "    p := pair(two(n, 8))\n"
                            "    if pair([n, 8]) != p || pair(([n, 8])) != p || pair([9, 8]) != p || pair(if c then [n, 8] else [8, n]) != p || pair((if !c then [n, n] else ([9, 8]))) != p {\n"
                            "        return 1\n"
                            "    }\n"
                            "    chosen := pair(match n {\n"
                            "        9 => [n, 8]\n"
                            "        _ => two(1, 2)\n"
                            "    })\n"
                            "    if chosen != p || pair(if c then two(n, 8) else [n, n]) != p {\n"
                            "        return 2\n"
                            "    }\n"
                            "    l := names(list(s, 8))\n"
                            "    if names([9, 8]) != l || names(([s, 8])) != l || names(if c then [9, 8] else [1]) != l || names(if c then [s, 8] else [1, 2, 3]) != l || inner(names([9, 8])) != inner(l) {\n"
                            "        return 3\n"
                            "    }\n"
                            "    t := table([\"a\": s])\n"
                            "    if table([\"a\": 9]) != t || table(([\"a\": 9])) != t || table(if c then [\"a\": 9] else [\"b\": 8, \"c\": 7]) != t {\n"
                            "        return 4\n"
                            "    }\n"
                            "    if wide(spot([n, 8])) != two(9, 8) || wide(spot(([9, 8]))) != [9, 8] || wide(spot(if c then [n, 8] else [8, n])) != [n, 8] || listed(roll([9, 8])) != [s, 8] || listed(roll(none)) != none {\n"
                            "        return 5\n"
                            "    }\n"
                            "    if halves([n, none]) != halves([9, none]) || halves(([n, none])) == halves([none, 9]) || counts([\"a\": n, \"b\": none]) != counts([\"b\": none, \"a\": 9]) {\n"
                            "        return 6\n"
                            "    }\n"
                            "    return -1\n"
                            "}\n"
                            "\n"
                            "main :: function() int {\n"
                            "    n := 9\n"
                            "    return at(n == 9, n, 9)\n"
                            "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, CONVERTED, "returned -1", "literals converted to distinct types"));
}
