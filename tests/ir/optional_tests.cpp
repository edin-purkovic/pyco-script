// tests/ir/optional_tests.cpp - optionals in the IR (plans/005-data 04, R2, R3, R5, R7): what each form computes, by
// the interpreter and again optimized (runs_as), each expected outcome what docs/language/08 says the program does;
// and the verifier's rule that only a whole write writes an optional, each way into one broken alone.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

struct _row_t
{
    const char *name;
    const char *text;
    const char *expected;
};

void optionals_run_as_values(test::context_t *context)
{
    // 08's examples (a string's made an int's, which stage 05 brings), and R2's wrappings: a `T` returned, assigned,
    // passed, compared and given as a ternary's arm; `none`, `?T{}` and a field's default; `==` by presence, then
    // value, a NaN's never equal; a nested optional; `??`, `?.` on fields and methods, one level, in a chain and on a
    // mutable method; `if :=` and `else if :=`, the guard, `must` and `try`, through a defer chain.
    const _row_t ROWS[] = {
        {"08's find_index",
         "find_index :: function(target int) ?int {\n    for index in 0 ..< 10 {\n        if index * index == target {\n            return index\n        }\n    }\n    return none\n}\n\n"
         "main :: function() (int, int, bool, ?int) {\n    root := find_index(49) ?? -1\n    missing := find_index(50) ?? -1\n    found := false\n    if value := find_index(16) {\n        found = value == 4\n    }\n"
         "    return root, missing, found, find_index(81)\n}\n",
         "returned 7, -1, true, ?int { 9, true }"},
        {"08's ?. and a chain of ??",
         "player :: struct { health int = 100 }\n\nfind :: function(id int) ?player {\n    if id == 1 {\n        return player{}\n    }\n    return none\n}\n\n"
         "main :: function() (?int, ?int, int) {\n    first := ?int{}\n    second := ?int{}\n    second = 3\n    return find(1)?.health, find(2)?.health, first ?? second ?? 0\n}\n",
         "returned ?int { 100, true }, ?int { 0, false }, 3"},
        {"08's guard",
         "find_index :: function(target int) ?int {\n    for index in 0 ..< 10 {\n        if index * index == target {\n            return index\n        }\n    }\n    return none\n}\n\n"
         "scaled :: function(target int) int {\n    root := find_index(target) else {\n        return 0\n    }\n    return root * 10\n}\n\nmain :: function() (int, int) {\n    return scaled(36), scaled(37)\n}\n",
         "returned 60, 0"},
        {"08's guard with break",
         "take :: function(&mutable left int) ?int {\n    if left == 0 {\n        return none\n    }\n    left--\n    return left\n}\n\n"
         "main :: function() int {\n    left := 3\n    total := 0\n    while {\n        next := take(&mutable left) else {\n            break\n        }\n        total += next\n    }\n    return total\n}\n",
         "returned 3"},
        {"08's mutable ?.",
         "counter :: struct { value int }\n\ncounter.advance :: mutable function() {\n    this.value += 1\n}\n\n"
         "main :: function() int {\n    maybe := ?counter{}\n    maybe?.advance()\n    maybe = counter{}\n    maybe?.advance()\n    maybe?.advance()\n    return maybe?.value ?? 0\n}\n",
         "returned 2"},
        {"must, present and empty", "main :: function() (int, int) {\n    full := ?int{}\n    full = 4\n    empty := ?int{}\n    return must(full), must(empty)\n}\n", "trapped with none_unwrapped at 5:24"},
        {"try, and through a defer chain",
         "half :: function(value int) ?int {\n    if value % 2 != 0 {\n        return none\n    }\n    return value / 2\n}\n\n"
         "quarter :: function(value int) ?int {\n    h := try half(value)\n    return try half(h)\n}\n\n"
         "step :: function(&mutable count int, value ?int) ?int {\n    defer {\n        count += 10\n    }\n    v := try value\n    count += 1\n    return v * 2\n}\n\n"
         "main :: function() (?int, ?int, ?int, int, ?int, ?int) {\n    count := 0\n    first := step(&mutable count, 4)\n    second := step(&mutable count, none)\n    return quarter(8), quarter(6), quarter(5), count, first, second\n}\n",
         "returned ?int { 2, true }, ?int { 0, false }, ?int { 0, false }, 21, ?int { 8, true }, ?int { 0, false }"},
        {"if := and else if :=, a struct's and a scalar's",
         "point :: struct { x int, y int }\n\npick :: function(first ?point, second ?int) int {\n    if p := first {\n        return p.x + p.y\n    } else if n := second {\n        return n\n    } else {\n        return -1\n    }\n}\n\n"
         "main :: function() (int, int, int) {\n    return pick(point { .x = 1, .y = 2 }, none), pick(none, 7), pick(none, none)\n}\n",
         "returned 3, 7, -1"},
        {"== by presence, then value",
         "main :: function() (bool, bool, bool, bool, bool, bool) {\n    a := ?int{}\n    b := ?int{}\n    a = 5\n    zero := 0.0\n    f := ?float{}\n    f = zero / zero\n"
         "    return a == 5, a == b, b == none, a != none, f == f, 5 == a\n}\n",
         "returned true, false, true, true, false, true"},
        {"a nested optional",
         "main :: function() (??int, ??int, ??int, int) {\n    inner := ?int{}\n    outer := ??int{}\n    outer = inner\n    x := ?int{}\n    x = 3\n    y := ??int{}\n    y = x\n"
         "    return outer, ??int{}, y, (y ?? ?int{}) ?? 0\n}\n",
         "returned ??int { ?int { 0, false }, true }, ??int { ?int { 0, false }, false }, ??int { ?int { 3, true }, true }, 3"},
        {"a field's default and a constant",
         "config :: struct { limit ?int, scale ?int = 4 }\nLIMIT :: checked_mul(64, 1024)\n\n"
         "main :: function() (config, ?int, int) {\n    c := config{}\n    return c, LIMIT, (c.scale ?? 0) + (c.limit ?? 1)\n}\n",
         "returned config { ?int { 0, false }, ?int { 4, true } }, ?int { 65536, true }, 5"},
        // An optional of an enum with payloads (AQ120): `none`, `?E{}`, a field's default, a constant, an argument, and
        // a present value read back by `if :=` and a match; an enum whose first case has no payload, its zero value
        // that case.
        {"an optional of an enum with payloads",
         "shape :: enum { a(x int), b }\nlater :: enum { empty, full(n int) }\nholder :: struct { s ?shape, t ?shape = shape.b }\nNOTHING :: ?shape{}\n\n"
         "take :: function(s ?shape) int {\n    if v := s {\n        return match v {\n            .a(x) => x\n            .b => -1\n        }\n    }\n    return -2\n}\n\n"
         "main :: function() (?shape, ?shape, int, int, int, holder, ?later, later) {\n    n := 5\n    p := ?shape{}\n    p = shape.a(n)\n"
         "    return none, NOTHING, take(p), take(none), take(shape.b), holder{}, ?later{}, later{}\n}\n",
         "returned ?shape { shape { 0, a { 0 }, b {} }, false }, ?shape { shape { 0, a { 0 }, b {} }, false }, 5, -2, -1, holder { ?shape { shape { 0, a { 0 }, b {} }, false }, "
         "?shape { shape { 1, a { 0 }, b {} }, true } }, ?later { later { 0, empty {}, full { 0 } }, false }, later { 0, empty {}, full { 0 } }"},
        {"a ternary's arms wrapped",
         "pick :: function(flag bool, n int) ?int {\n    a := ?int{}\n    a = if flag then n else none\n    return a\n}\n\n"
         "main :: function() (?int, ?int) {\n    return pick(true, 3), pick(false, 3)\n}\n",
         "returned ?int { 3, true }, ?int { 0, false }"},
        // A struct literal whose field does not fold, built into a place that is a path: a case's payload's field, and
        // a wrapping's value, its arms nested (005/04-1's generator found the second).
        {"a literal built into a path",
         "point :: struct { x int, y int }\ntoken :: enum { pair(at point, scale int), nothing }\n\n"
         "main :: function() (token, ?point, int) {\n    n := 4\n    t := token.pair(point { .x = n, .y = 2 }, 7)\n    maybe := ?point{}\n    maybe = point { .y = n }\n"
         "    nested := (if false then ??point{} else (if false then ?point{} else point { .x = n })) ?? ?point{}\n    return t, maybe, nested?.x ?? -1\n}\n",
         "returned token { 0, pair { point { 4, 2 }, 7 }, nothing {} }, ?point { point { 0, 4 }, true }, 4"},
        {"?. on methods, and a chain of steps",
         "point :: struct { x int, y int }\n\npoint.sum :: function() int {\n    return this.x + this.y\n}\n\npoint.half :: function() ?int {\n    if this.x % 2 == 0 {\n        return this.x / 2\n    }\n    return none\n}\n\n"
         "inner :: struct { value ?int, depth int }\nouter :: struct { inside inner }\n\n"
         "main :: function() (?int, ?int, ?int, ?int, ?int, ?int) {\n    p := ?point{}\n    a := p?.sum()\n    p = point { .x = 4, .y = 5 }\n"
         "    o := ?outer{}\n    o = outer { .inside = inner { .value = 7, .depth = 2 } }\n    return a, p?.sum(), p?.half(), p?.x, o?.inside?.value, o?.inside?.depth\n}\n",
         "returned ?int { 0, false }, ?int { 9, true }, ?int { 2, true }, ?int { 4, true }, ?int { 7, true }, ?int { 2, true }"},
        // A call's struct result wrapped, alone and as a ternary's arm: copied into the payload's field, never written
        // there by the call (bytecode's field_result; 005/04-1's generator found the arm).
        {"a call's struct wrapped",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\n"
         "main :: function() (?point, ?point, ?point) {\n    a := ?point{}\n    a = make(3)\n    n := 5\n    b := if n > 4 then make(n) else ?point{}\n    c := if n > 9 then make(n) else ?point{}\n    return a, b, c\n}\n",
         "returned ?point { point { 3, 6 }, true }, ?point { point { 5, 10 }, true }, ?point { point { 0, 0 }, false }"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void results_run_as_values(test::context_t *context)
{
    // plans/005-data 04 R2, R4 and R5 by the interpreter: a result as R9's enum record of `ok` and `failed`; a value
    // wrapped into `ok` where a result is expected; `fail` making `failed` and returning, as `return` does; a success
    // of several values, `return a, b` made into `ok` whole, and a result forwarded; R3's `if :=` and guard on `ok`,
    // the error discarded, each of one value and of several; `??`, `try` passing a failure up and `must`, each of one
    // value and of several, and `must`'s trap `failure_unwrapped`; a success holding a struct, and an error with a
    // payload passed up; `match` and `is` on a result, `.ok` of one value and of several, `.failed`'s error matched;
    // R6's equality, by case, then payload, a value beside a result wrapped; R8's constants and defaults, `T{}` of a
    // result its `ok` of `T{}` (R2).
    static const char PARSE[] = "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
                                "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n";
    static const char SPLIT[] = "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\nforward :: function(n int) (int, int) or parse_error {\n    return split(n)\n}\n\n";
    static const char LOCATE[] = "point :: struct { x int, y int }\nproblem :: enum { far(d int), lost }\n\n"
                                 "locate :: function(n int) (point, int) or problem {\n    if n > 100 {\n        fail problem.far(n)\n    }\n    if n < 0 {\n        fail problem.lost\n    }\n"
                                 "    return point { .x = n, .y = -n }, n * 3\n}\n\n"
                                 "moved :: function(n int) (int, point) or problem {\n    p, k := try locate(n)\n    return k, p\n}\n\n";
    char texts[10][2048] = {};
    snprintf(texts[0], sizeof(texts[0]), "%smain :: function() (int or parse_error, int or parse_error, int or parse_error) {\n    return parse(21), parse(-3), parse(0)\n}\n", PARSE);
    snprintf(texts[1], sizeof(texts[1]), "%s%smain :: function() (int, int) or parse_error {\n    return forward(42)\n}\n", PARSE, SPLIT);
    snprintf(texts[2], sizeof(texts[2]),
             "%s%sone :: function(n int) int {\n    if value := parse(n) {\n        return value\n    }\n    return -1\n}\n\n"
             "both :: function(n int) int {\n    if tens, ones := split(n) {\n        return tens * 100 + ones\n    }\n    return -1\n}\n\n"
             "guarded :: function(n int) int {\n    tens, _ := split(n) else {\n        return -2\n    }\n    value := parse(n) else {\n        return -3\n    }\n    return tens + value\n}\n\n"
             "main :: function() (int, int, int, int, int, int, int) {\n    return one(4), one(0), both(57), both(-1), guarded(30), guarded(-5), guarded(0)\n}\n",
             PARSE, SPLIT);
    snprintf(texts[3], sizeof(texts[3]),
             "%s%snumber :: function(a int, b int) int or parse_error {\n    x := try parse(a)\n    y := try parse(b)\n    return x + y\n}\n\n"
             "pair :: function(n int) int or parse_error {\n    tens, ones := try split(n)\n    return tens * 10 + ones + 1\n}\n\n"
             "sure :: function(n int) int {\n    tens, ones := must(split(n))\n    return must(parse(n)) + tens + ones\n}\n\n"
             "main :: function() (int, int, int, int or parse_error, int, int, int or parse_error, int) {\n"
             "    return parse(5) ?? -1, parse(0) ?? -1, parse(-1) ?? parse(3) ?? 0, number(1, -4), number(2, 3) ?? -1, pair(57) ?? -1, pair(-5), sure(12)\n}\n",
             PARSE, SPLIT);
    snprintf(texts[4], sizeof(texts[4]), "%smain :: function() int {\n    return must(parse(4)) + must(parse(0))\n}\n", PARSE);
    snprintf(texts[5], sizeof(texts[5]),
             "%sscore :: function(n int) int {\n    k, p := moved(n) else {\n        return -1\n    }\n    return k * 1000 + p.x * 10 + p.y\n}\n\n"
             "main :: function() (int, int, int, int) {\n    q, r := must(locate(7))\n    return score(4), score(500), score(-3), q.x + q.y + r\n}\n",
             LOCATE);
    snprintf(texts[6], sizeof(texts[6]), "%smain :: function() (int, point) or problem {\n    return moved(500)\n}\n", LOCATE);
    snprintf(texts[7], sizeof(texts[7]),
             "%s%skind :: function(n int) int {\n    return match parse(n) {\n        .ok(value) => value\n        .failed(error) => match error {\n            .bad_digit(at) => -100 + at\n            .empty => -1\n        }\n    }\n}\n\n"
             "tens :: function(n int) int {\n    return match split(n) {\n        .ok(t, _) => t\n        .failed(_) => -1\n    }\n}\n\n"
             "main :: function() (int, int, int, int, int, bool, bool, bool) {\n    return kind(4), kind(-3), kind(0), tens(57), tens(-1), parse(0) is .failed(_), parse(2) is .ok(_), split(-1) is .ok(_, _)\n}\n",
             PARSE, SPLIT);
    snprintf(texts[8], sizeof(texts[8]),
             "%s%smain :: function() (bool, bool, bool, bool, bool, bool, bool, bool) {\n"
             "    return parse(2) == parse(2), parse(2) == parse(3), parse(-1) == parse(-1), parse(-1) == parse(-2), parse(-1) != parse(0), parse(2) == 4, 4 != parse(2), split(42) == split(42)\n}\n",
             PARSE, SPLIT);
    snprintf(texts[9], sizeof(texts[9]),
             "%spoint :: struct { x int = 3, y int }\noutcome :: int or parse_error\nplace :: point or parse_error\nholder :: struct { r int or parse_error = 7, s outcome, p place }\n"
             "START :: outcome{}\nSEVEN :: holder{}.r\n\nmain :: function() (outcome, int or parse_error, holder, bool, bool, bool) {\n    return START, SEVEN, holder{}, START != parse(0), SEVEN == holder{}.r, START == SEVEN\n}\n",
             PARSE);
    const _row_t ROWS[] = {
        {"08's fail and the wrapping", texts[0],
         "returned int or parse_error { 0, ok { 42 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }, int or parse_error { 1, ok { 0 }, failed { parse_error { 0, bad_digit { -3 }, empty {} } } }, "
         "int or parse_error { 1, ok { 0 }, failed { parse_error { 1, bad_digit { 0 }, empty {} } } }"},
        {"a success of several values, forwarded", texts[1], "returned (int, int) or parse_error { 0, ok { 4, 2 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }"},
        {"if := and the guard on a result", texts[2], "returned 8, -1, 507, -1, 63, -2, -3"},
        {"??, try and must on a result", texts[3],
         "returned 10, -1, 6, int or parse_error { 1, ok { 0 }, failed { parse_error { 0, bad_digit { -4 }, empty {} } } }, 10, 58, int or parse_error { 1, ok { 0 }, failed { parse_error { 1, bad_digit { 0 }, empty {} } } }, 27"},
        {"must on a failed result", texts[4], "trapped with failure_unwrapped at 14:29"},
        {"constants and defaults", texts[9],
         "returned int or parse_error { 0, ok { 0 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }, int or parse_error { 0, ok { 7 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }, "
         "holder { int or parse_error { 0, ok { 7 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }, int or parse_error { 0, ok { 0 }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } }, "
         "point or parse_error { 0, ok { point { 3, 0 } }, failed { parse_error { 0, bad_digit { 0 }, empty {} } } } }, true, true, false"},
        {"equality", texts[8], "returned true, false, true, false, true, true, false, true"},
        {"match and is on a result", texts[7], "returned 8, -103, -1, 5, -1, true, true, false"},
        {"a success holding a struct", texts[5], "returned 12036, -1, -1, 21"},
        {"an error with a payload passed up", texts[6], "returned (int, point) or problem { 1, ok { 0, point { 0, 0 } }, failed { problem { 0, far { 500 }, lost {} } } }"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void checked_functions_run_as_values(test::context_t *context)
{
    // 03's `checked_*` at run time (R7): `none` exactly where the operation would trap, by core's evaluator, at each
    // type's edges; `checked_neg` of an unsigned `0 - x`; `checked_convert[T]` where `T(x)` would trap, a float's
    // range and NaN included, and into an enum's cases, dense and sparse.
    const _row_t ROWS[] = {
        {"arithmetic at int8's edges",
         "check :: function(a int8, b int8) (?int8, ?int8, ?int8, ?int8) {\n    return checked_add(a, b), checked_sub(a, b), checked_mul(a, b), checked_neg(a)\n}\n\n"
         "main :: function() (?int8, ?int8, ?int8, ?int8, ?int8, ?int8, ?int8, ?int8) {\n    w, x, y, z := check(int8(100), int8(27))\n    a, b, c, d := check(int8(-128), int8(1))\n    return w, x, y, z, a, b, c, d\n}\n",
         "returned ?int8 { 127, true }, ?int8 { 73, true }, ?int8 { 0, false }, ?int8 { -100, true }, ?int8 { -127, true }, ?int8 { 0, false }, ?int8 { -128, true }, ?int8 { 0, false }"},
        {"unsigned and 64 bits",
         "check :: function(u uint8, big int64, wide uint64) (?uint8, ?uint8, ?uint8, ?int64, ?uint64) {\n    return checked_neg(u), checked_sub(u, 1), checked_add(u, 255), checked_mul(big, 2), checked_add(wide, 1)\n}\n\n"
         "main :: function() (?uint8, ?uint8, ?uint8, ?int64, ?uint64, ?uint8, ?uint8, ?uint8, ?int64, ?uint64) {\n"
         "    a, b, c, d, e := check(uint8(0), int64.MAXIMUM, uint64.MAXIMUM)\n    f, g, h, i, j := check(uint8(5), int64(-7), uint64(7))\n    return a, b, c, d, e, f, g, h, i, j\n}\n",
         "returned ?uint8 { 0, true }, ?uint8 { 0, false }, ?uint8 { 255, true }, ?int64 { 0, false }, ?uint64 { 0, false }, ?uint8 { 0, false }, ?uint8 { 4, true }, ?uint8 { 0, false }, ?int64 { -14, true }, "
         "?uint64 { 8, true }"},
        {"conversions",
         "check :: function(w int, f float64) (?int8, ?int8, ?uint16, ?int, ?int64) {\n    return checked_convert[int8](w), checked_convert[int8](w + 1000), checked_convert[uint16](w), checked_convert[int](f), checked_convert[int64](w)\n}\n\n"
         "main :: function() (?int8, ?int8, ?uint16, ?int, ?int64, ?int8, ?int8, ?uint16, ?int, ?int64) {\n    zero := 0.0\n"
         "    a, b, c, d, e := check(50, float64(3.75))\n    f, g, h, i, j := check(-1, float64(zero / zero))\n    return a, b, c, d, e, f, g, h, i, j\n}\n",
         "returned ?int8 { 50, true }, ?int8 { 0, false }, ?uint16 { 50, true }, ?int { 3, true }, ?int64 { 50, true }, ?int8 { -1, true }, ?int8 { 0, false }, ?uint16 { 0, false }, ?int { 0, false }, "
         "?int64 { -1, true }"},
        {"into an enum's cases",
         "priority :: enum { low = 1, normal = 5, high = 10 }\nlayer :: enum uint8 { ground, water, air }\n\n"
         "check :: function(n int, k uint8) (?priority, ?layer) {\n    return checked_convert[priority](n), checked_convert[layer](k)\n}\n\n"
         "main :: function() (?priority, ?layer, ?priority, ?layer) {\n    a, b := check(5, uint8(2))\n    c, d := check(7, uint8(3))\n    return a, b, c, d\n}\n",
         "returned ?priority { 5, true }, ?layer { 2, true }, ?priority { 0, false }, ?layer { 0, false }"},
        // An empty optional of an enum is all zero though no case is 0, a constant's too, folded (R5).
        {"an enum's empty optional, a constant",
         "priority :: enum { low = 1, normal = 5, high = 10 }\nNOTHING :: checked_convert[priority](7)\n\nmain :: function() (?priority, ?priority, priority) {\n    return ?priority{}, NOTHING, NOTHING ?? priority.high\n}\n",
         "returned ?priority { 0, false }, ?priority { 0, false }, 10"},
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

// One function of each form, as its golden dump: an optional's record and its payload's, the wrapping's `make_case`
// from a zeroed payload, `??`'s branches, a `?.` step, the guard, `must`'s trap block, `try`'s return of `none`, and
// `checked_add`'s overflow test.
static const char FORMS_PROGRAM[] = "point :: struct { x int }\n\n"
                                    "wrap :: function(n int) ?int {\n    return n\n}\n\n"
                                    "fall :: function(a ?int, b ?int) int {\n    return a ?? b ?? 0\n}\n\n"
                                    "step :: function(p ?point) ?int {\n    return p?.x\n}\n\n"
                                    "guard :: function(a ?int) int {\n    v := a else {\n        return -1\n    }\n    return must(a) + v\n}\n\n"
                                    "pass :: function(a ?int) ?int {\n    v := try a\n    return checked_add(v, 1)\n}\n";

static const char FORMS_DUMP[] = "function 0 wrap (int32) -> (?int) @3:1\n"
                                   "  region 0 function, header b0\n"
                                   "  slot s1 result ?int 0\n"
                                   "  slot s2 temporary ?int\n"
                                   "  slot s3 temporary ?int.some\n"
                                   "  b0(%1 int32) in 0:\n"
                                   "    zero s3\n"
                                   "    store s3.0, %1\n"
                                   "    make_case s2, s3, case 1\n"
                                   "    copy s1, s2\n"
                                   "    return\n"
                                   "function 1 fall (?int, ?int) -> (int32) @7:1\n"
                                   "  region 0 function, header b0\n"
                                   "  region 1 selection in 0, header b0, merge b3\n"
                                   "  slot s1 parameter ?int 0\n"
                                   "  slot s2 parameter ?int 1\n"
                                   "  b0 in 0:\n"
                                   "    %1 bool = load s1.1\n"
                                   "    branch %1, b1, b2\n"
                                   "  b1 in 1:\n"
                                   "    %2 int32 = load s1.0.0\n"
                                   "    jump b3(%2)\n"
                                   "  b2 in 1:\n"
                                   "    %3 bool = load s2.1\n"
                                   "    branch %3, b4, b5\n"
                                   "  b3(%6 int32) in 0:\n"
                                   "    return %6\n"
                                   "  b4 in 1:\n"
                                   "    %4 int32 = load s2.0.0\n"
                                   "    jump b3(%4)\n"
                                   "  b5 in 1:\n"
                                   "    jump b3(int32 0)\n"
                                   "function 2 step (?point) -> (?int) @11:1\n"
                                   "  region 0 function, header b0\n"
                                   "  region 1 selection in 0, header b0, merge b2\n"
                                   "  slot s1 result ?int 0\n"
                                   "  slot s2 parameter ?point 0\n"
                                   "  slot s3 temporary ?int\n"
                                   "  slot s4 temporary ?int.some\n"
                                   "  b0 in 0:\n"
                                   "    zero s3\n"
                                   "    %1 bool = load s2.1\n"
                                   "    branch %1, b1, b2\n"
                                   "  b1 in 1:\n"
                                   "    %2 int32 = load s2.0.0.0\n"
                                   "    zero s4\n"
                                   "    store s4.0, %2\n"
                                   "    make_case s3, s4, case 1\n"
                                   "    jump b2\n"
                                   "  b2 in 0:\n"
                                   "    copy s1, s3\n"
                                   "    return\n"
                                   "function 3 guard (?int) -> (int32) @15:1\n"
                                   "  region 0 function, header b0\n"
                                   "  region 1 selection in 0, header b0, merge b2, exits return\n"
                                   "  region 2 selection in 0, header b2, merge b4\n"
                                   "  slot s1 parameter ?int 0\n"
                                   "  b0 in 0:\n"
                                   "    %1 bool = load s1.1\n"
                                   "    branch %1, b2, b1\n"
                                   "  b1 in 1:\n"
                                   "    return int32 -1\n"
                                   "  b2 in 0:\n"
                                   "    %3 int32 = load s1.0.0\n"
                                   "    %4 bool = load s1.1\n"
                                   "    branch %4, b4, b3\n"
                                   "  b3 in 2:\n"
                                   "    trap none_unwrapped @19:12\n"
                                   "  b4 in 0:\n"
                                   "    %5 int32 = load s1.0.0\n"
                                   "    %6 int32 = add %5, %3 @19:20\n"
                                   "    return %6\n"
                                   "function 4 pass (?int) -> (?int) @22:1\n"
                                   "  region 0 function, header b0\n"
                                   "  region 1 selection in 0, header b0, merge b2, exits return\n"
                                   "  region 2 selection in 0, header b2, merge b4\n"
                                   "  slot s1 result ?int 0\n"
                                   "  slot s2 parameter ?int 0\n"
                                   "  slot s3 temporary ?int\n"
                                   "  slot s4 temporary ?int.some\n"
                                   "  b0 in 0:\n"
                                   "    %1 bool = load s2.1\n"
                                   "    branch %1, b2, b1\n"
                                   "  b1 in 1:\n"
                                   "    zero s1\n"
                                   "    return\n"
                                   "  b2 in 0:\n"
                                   "    %2 int32 = load s2.0.0\n"
                                   "    zero s3\n"
                                   "    %4 bool = add_overflows %2, int32 1\n"
                                   "    branch %4, b4, b3\n"
                                   "  b3 in 2:\n"
                                   "    %5 int32 = wrapping_add %2, int32 1\n"
                                   "    zero s4\n"
                                   "    store s4.0, %5\n"
                                   "    make_case s3, s4, case 1\n"
                                   "    jump b4\n"
                                   "  b4 in 0:\n"
                                   "    copy s1, s3\n"
                                   "    return\n";

void the_dump_shows_optionals(test::context_t *context)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", FORMS_PROGRAM};
    build_program(context->allocator, &file, 1, false, &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, FORMS_DUMP, "the optional forms"));
    destroy(&built);
}

// A program with an optional of a struct, and every way of writing a struct or a scalar that could be pointed into one:
// a store, a copy, a zeroing and a constant's copy, `make_case`, a `&mutable` argument and a call's result; a call's
// result into a field, no optional's (bytecode's field_result); and a fit and an overflow test.
static const char WRITES_PROGRAM[] = "point :: struct { x int = 5 }\n\n"
                                     "grow :: function(&mutable p point) {\n    p.x += 1\n}\n\n"
                                     "make :: function() point {\n    return point { .x = 2 }\n}\n\n"
                                     "main :: function() (?point, ?int, ?int, ?int8) {\n    maybe := ?point{}\n    maybe = point { .x = 1 }\n    value := point { .x = 3 }\n    grow(&mutable value)\n"
                                     "    other := make()\n    maybe = make()\n    n := ?int{}\n    n = 4\n    count := 300\n    return maybe, n, checked_add(count, 1), checked_convert[int8](count)\n}\n";

enum class _broken_optional_t : uint32_t
{
    store = 0,
    copy,
    zero,
    copy_constant,
    some_case,
    some_payload,
    unpacked,
    mutable_argument,
    call_result,
    field_result,
    fits,
    overflow,
};

static uint32_t _nth(const ir::function_t *function, ir::opcode_t opcode, uint32_t nth)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode && nth-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// The first slot of `kind`'s and `type`'s, or of any type for TYPE_NONE.
static uint32_t _slot(const ir::function_t *function, ir::slot_kind_t kind, ir::type_t type)
{
    for (uint32_t slot = 1; slot < function->slots.count; slot++)
    {
        if (function->slots.data[slot].kind == kind && (ir::same(type, ir::TYPE_NONE) || ir::same(function->slots.data[slot].type, type)))
        {
            return slot;
        }
    }
    return UINT32_MAX;
}

// An instruction's access at `index` pointed at `slot` through `count` field indices, appended to the path.
static bool _point(ir::function_t *function, uint32_t instruction, uint32_t index, uint32_t slot, const uint32_t *path, uint32_t count)
{
    ir::access_t &access = function->accesses.data[function->instructions.data[instruction].first_access + index];
    access.slot = slot;
    access.first_index = function->path.count;
    access.index_count = count;
    bool kept = true;
    for (uint32_t at = 0; at < count && kept; at++)
    {
        kept = core::push(&function->path, path[at]);
    }
    return kept;
}

// Breaks `main` in one way; false when it lacks what that needs. `maybe` is the local `?point`.
static bool _break_optional(ir::program_t *program, _broken_optional_t broken)
{
    ir::function_t *main = &program->functions.data[2];
    uint32_t maybe = UINT32_MAX;
    for (uint32_t slot = 1; slot < main->slots.count && maybe == UINT32_MAX; slot++)
    {
        const ir::slot_t &row = main->slots.data[slot];
        maybe = row.kind == ir::slot_kind_t::local && ir::is_optional(program, row.type) && ir::is_structure(ir::optional_value(program, row.type)) ? slot : UINT32_MAX;
    }
    if (maybe == UINT32_MAX)
    {
        return false;
    }
    const uint32_t value[] = {ir::OPTIONAL_PAYLOAD, 0};
    const uint32_t field[] = {ir::OPTIONAL_PAYLOAD, 0, 0};
    ir::type_t point = ir::optional_value(program, main->slots.data[maybe].type);
    uint32_t found = UINT32_MAX;
    switch (broken)
    {
    case _broken_optional_t::store:
        found = _nth(main, ir::opcode_t::store, 0);
        return found != UINT32_MAX && _point(main, found, 0, maybe, field, 3);
    case _broken_optional_t::copy:
    {
        // A point copied into the optional's value from `value`'s slot.
        found = _nth(main, ir::opcode_t::copy, 0);
        uint32_t local = _slot(main, ir::slot_kind_t::local, point);
        return found != UINT32_MAX && local != UINT32_MAX && _point(main, found, 0, maybe, value, 2) && _point(main, found, 1, local, nullptr, 0);
    }
    case _broken_optional_t::zero:
        found = _nth(main, ir::opcode_t::zero, 0);
        return found != UINT32_MAX && _point(main, found, 0, maybe, value, 2);
    case _broken_optional_t::copy_constant:
        // The point literal's default copied into the optional's value.
        for (uint32_t nth = 0; found == UINT32_MAX; nth++)
        {
            uint32_t at = _nth(main, ir::opcode_t::copy_constant, nth);
            if (at == UINT32_MAX)
            {
                return false;
            }
            found = ir::same(program->constants.data[main->instructions.data[at].immediate].type, point) ? at : UINT32_MAX;
        }
        return _point(main, found, 0, maybe, value, 2);
    case _broken_optional_t::some_case:
        found = _nth(main, ir::opcode_t::make_case, 0);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].immediate = 0;
        }
        return found != UINT32_MAX;
    case _broken_optional_t::some_payload:
    {
        // `?point`'s `some` made from `?int`'s payload.
        uint32_t first = _nth(main, ir::opcode_t::make_case, 0);
        uint32_t second = _nth(main, ir::opcode_t::make_case, 1);
        if (first == UINT32_MAX || second == UINT32_MAX)
        {
            return false;
        }
        ir::access_t *a = &main->accesses.data[main->instructions.data[first].first_access + 1];
        ir::access_t *b = &main->accesses.data[main->instructions.data[second].first_access + 1];
        ir::access_t held = *a;
        *a = *b;
        *b = held;
        return true;
    }
    case _broken_optional_t::unpacked:
    {
        // A `make_case` turned to unpack the optional's value into its payload.
        found = _nth(main, ir::opcode_t::make_case, 0);
        if (found == UINT32_MAX)
        {
            return false;
        }
        main->instructions.data[found].opcode = ir::opcode_t::unpack_case;
        ir::access_t *accesses = &main->accesses.data[main->instructions.data[found].first_access];
        ir::access_t held = accesses[0];
        accesses[0] = accesses[1];
        accesses[1] = held;
        return true;
    }
    case _broken_optional_t::mutable_argument:
        found = _nth(main, ir::opcode_t::call, 0);
        return found != UINT32_MAX && _point(main, found, 0, maybe, value, 2);
    case _broken_optional_t::call_result:
        found = _nth(main, ir::opcode_t::call, 1);
        return found != UINT32_MAX && _point(main, found, 0, maybe, value, 2);
    case _broken_optional_t::field_result:
    {
        // `other`'s `make()` result written into the field of `maybe = make()`'s `some` payload, no optional.
        found = _nth(main, ir::opcode_t::call, 1);
        uint32_t some = _slot(main, ir::slot_kind_t::temporary, ir::optional_payload(main->slots.data[maybe].type));
        const uint32_t first[] = {0};
        return found != UINT32_MAX && some != UINT32_MAX && _point(main, found, 0, some, first, 1);
    }
    case _broken_optional_t::fits:
        // A fit test of a conversion that holds every value.
        found = _nth(main, ir::opcode_t::convert_fits, 0);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].immediate = ir::TYPE_INT64._value;
        }
        return found != UINT32_MAX;
    case _broken_optional_t::overflow:
    {
        // An overflow test of an int and an int8, the checked conversion's.
        found = _nth(main, ir::opcode_t::add_overflows, 0);
        uint32_t narrow = _nth(main, ir::opcode_t::convert_checked, 0);
        if (found == UINT32_MAX || narrow == UINT32_MAX)
        {
            return false;
        }
        main->operands.data[main->instructions.data[found].first_operand + 1] = {main->instructions.data[narrow].first_result};
        return true;
    }
    }
    return false;
}

void the_verifier_refuses_writes_into_an_optional(test::context_t *context)
{
    // R5's rule, W3's for presence: a write into any part of an optional, or a reference a call may write through,
    // could leave an empty one's value not zero, so only whole writes and `make_case`'s `some` from its own payload
    // write one; and R7's tests' types. Each broken alone in the program the builder made, the first violation naming
    // its rule; the program itself verifies, its loads into the optional included.
    struct row_t
    {
        _broken_optional_t broken;
        const char *rule;
    };
    const row_t ROWS[] = {
        {_broken_optional_t::store, "a store writes into an optional, which only its whole writes do"},
        {_broken_optional_t::copy, "a copy writes into an optional, which only its whole writes do"},
        {_broken_optional_t::zero, "a zeroing writes into an optional, which only its whole writes do"},
        {_broken_optional_t::copy_constant, "a constant's copy writes into an optional, which only its whole writes do"},
        {_broken_optional_t::some_case, "it makes no `some` of an optional slot from its payload"},
        {_broken_optional_t::some_payload, "it makes no `some` of an optional slot from its payload"},
        {_broken_optional_t::unpacked, "it unpacks no case of an enum slot into that case's payload"},
        {_broken_optional_t::mutable_argument, "it lets its callee write into an optional, which only whole writes do"},
        {_broken_optional_t::call_result, "it lets its callee write into an optional, which only whole writes do"},
        {_broken_optional_t::field_result, "a struct result is a field, not a whole slot"},
        {_broken_optional_t::fits, "a fit test is of no conversion that may fail, or its result is no bool"},
        {_broken_optional_t::overflow, "an overflow test's operands are not of one integer type, or its result is no bool"},
    };
    built_program_t built = {};
    build_text(context->allocator, WRITES_PROGRAM, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 3);
    destroy(&built);
    for (const row_t &row : ROWS)
    {
        build_text(context->allocator, WRITES_PROGRAM, &built);
        bool broken = built.built && _break_optional(&built.ir, row.broken);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool passed = ir::verify(&built.ir, 2, &message) == ir::verified_t::held;
        uint32_t at = 0;
        bool named = !passed && core::find(core::view(&message), core::text(row.rule), &at);
        if (!broken || !named)
        {
            printf("optional rule %u (%s): %s%.*s\n", static_cast<uint32_t>(row.broken), row.rule, broken ? "" : "not broken; ", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, broken && named);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}
