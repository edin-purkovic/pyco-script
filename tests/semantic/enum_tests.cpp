// tests/semantic/enum_tests.cpp - enums without payloads, `match` and `is` in the checker (plans/005-data 03, R1,
// R3-R8, R13, R14): an enum's cases and their values, E0701, E0703 and E0710; its cases named through it, E0505, E0604,
// E0607 and E0702; its conversions and equality; methods on it, an alias and a distinct enum; another module's enum and
// the warnings and public faces; then patterns against each subject, the cover (E0704, W0701), `match` as an
// expression, its flow, and `is`. The examples of 07 are the spec suite's; these hold what no example shows, each
// diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void enums_are_their_cases(test::context_t *context)
{
    // R1: cases in the member table, their values folded in the constants' walk, a case named through its enum, its
    // default the first case; E0701, E0703 in the reading's order and for a repeated value, E0710; E0505 for a case
    // given a payload, E0604 with the nearest case, E0607 for a method through the type or the enum where a value goes,
    // E0702 without its enum's name.
    const program_case_t PROGRAMS[] = {
        _one("cases and values", "priority :: enum { low = 1, normal = 5, high = 10 }\n\nmain :: function() int {\n    return int(priority.high) + int(priority.low) + int(priority{})\n}\n", ""),
        _one("positions", "layer :: enum uint8 { ground, water = 4, air }\n\nmain :: function() uint8 {\n    return uint8(layer.ground) + uint8(layer.air)\n}\n", ""),
        _one("two cases of one name", "color :: enum { red, red }\n\nmain :: function() int {\n    return 1\n}\n", "E0701 main.pyco:1 `red`\n  label main.pyco:1 `red` declared here first\n"),
        // An enum of no case is the parser's E0121, its definition dropped (AQ107); the checker, which may still meet
        // one, reads no first case for it (AQ106). Its uses are no further report.
        _one("an enum of no case, declared last", "main :: function() int {\n    return 1\n}\n\nnothing :: enum {}\n", "E0121 main.pyco:5 `}`\n"),
        _one("an enum of no case, declared first", "nothing :: enum {}\n\nmain :: function() int {\n    return 1\n}\n", "E0121 main.pyco:1 `}`\n"),
        _one("an enum of no case, its default", "nothing :: enum { }\n\nmain :: function() int {\n    value := nothing{}\n    return 1\n}\n", "E0121 main.pyco:1 `}`\n"),
        _one("an enum of no case, a field of it", "nothing :: enum { }\nholder :: struct { inside nothing }\n\nmain :: function() int {\n    h := holder{}\n    return 1\n}\n", "E0121 main.pyco:1 `}`\n"),
        // A match of no arm (AQ108): E0704, every case missing.
        _one("a match of no arm, as an expression", "color :: enum { red, green }\n\nmain :: function() int {\n    c := color.red\n    return match c { }\n}\n", "E0704 main.pyco:5 `match`\n  note missing: `.red`, `.green`\n"),
        _one("a match of no arm, as a statement", "color :: enum { red, green }\n\nmain :: function() int {\n    c := color.red\n    match c { }\n    return 1\n}\n", "E0704 main.pyco:5 `match`\n  note missing: `.red`, `.green`\n"),
        _one("a value that is no integer", "priority :: enum { low = 1.5 }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:1 `1.5`\n"),
        _one("a value past its type", "layer :: enum uint8 { ground, deep = 300 }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:1 `300`\n"),
        _one("a value of another integer type", "BASE :: int64(3)\npriority :: enum { low = BASE }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:2 `BASE`\n"),
        _one("values that repeat", "priority :: enum { low = 1, high = 1 }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:1 `1`\n  label main.pyco:1 `low` this case has the value first\n"),
        _one("a position an earlier value has", "priority :: enum { low = 1, high }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:1 `high`\n  label main.pyco:1 `low` this case has the value first\n"),
        _one("an underlying type that is no integer", "priority :: enum float { low }\n\nmain :: function() int {\n    return 1\n}\n", "E0710 main.pyco:1 `float`\n"),
        _one("an underlying alias", "byte :: uint8\nlayer :: enum byte { ground, sky = 200 }\n\nmain :: function() uint8 {\n    return uint8(layer.sky)\n}\n", ""),
        _one("values naming constants", "BASE :: 4\npriority :: enum { low = BASE, high = BASE + 1 }\nDEFAULT :: priority.high\n\nmain :: function() int {\n    return int(DEFAULT)\n}\n", ""),
        _one("a cycle through a case", "priority :: enum { low = LIMIT }\nLIMIT :: int(priority.low)\n\nmain :: function() int {\n    return LIMIT\n}\n",
             "E0210 main.pyco:1 `low`\n  label main.pyco:2 `LIMIT` in the cycle\n"),
        _one("a field's default", "priority :: enum { low = 1, high = 2 }\nplan :: struct { level priority, other priority = priority.high }\n\nmain :: function() int {\n    p := plan{}\n    return int(p.level) + int(p.other)\n}\n", ""),
        _one("a case given a payload", "priority :: enum { low, high }\n\nmain :: function() int {\n    return int(priority.low())\n}\n",
             "E0505 main.pyco:4 `priority.low()`\n  label main.pyco:1 `low` the case is declared here\n  note the case `low` takes no payload\n"),
        _one("a name no case has", "priority :: enum { low, high }\n\nmain :: function() int {\n    return int(priority.lw)\n}\n", "E0604 main.pyco:4 `lw`\n  note the nearest case is `low`\n"),
        _one("a method through the type", "priority :: enum { low, high }\n\npriority.rank :: function() int {\n    return int(this)\n}\n\nmain :: function() int {\n    return priority.rank()\n}\n",
             "E0607 main.pyco:8 `priority`\n  note a type has no functions of its own in this version: a plain function does that\n"),
        _one("the enum where a value goes", "priority :: enum { low, high }\n\nmain :: function() int {\n    level := priority\n    return 0\n}\n", "E0607 main.pyco:4 `priority`\n"),
        _one("a case without its enum's name", "priority :: enum { low, high }\n\nmain :: function() priority {\n    return .low\n}\n", "E0702 main.pyco:4 `.low`\n"),
        _one("one in an inline function, whose text for the enum captures a local of its name (AQ567)", "import math\n\nway :: enum { low, high }\n\ntake :: function(given way) int {\n    return int(given)\n}\n\napply :: function(given function() int) int {\n    return given()\n}\n\nmain :: function() int {\n    way := int(math.floor(3.5))\n    return apply(function() int {\n        return take(.high)\n    }) + way\n}\n",
             "E0201 main.pyco:14 `way`\n  label main.pyco:3 `way` declared here first\nE0702 main.pyco:16 `.high`\n"),
        _one("an enum in a body", "main :: function() int {\n    level :: enum { low }\n    return 1\n}\n", "E0212 main.pyco:2 `level`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void enums_convert_and_compare(test::context_t *context)
{
    // R3: to an integer type its underlying integer's conversion, checked as that one is; from an integer a constant
    // to its case or E0304, any other at run time; E0310 for a float's, a `bool`'s, another enum's and every deliberate
    // conversion. R1: `==` and `!=` alone, by case; E0301 beside an untyped constant.
    const program_case_t PROGRAMS[] = {
        _one("to integers and back", "priority :: enum uint8 { low = 1, high = 200 }\n\nmain :: function() int {\n    n := 200\n    p := priority(n)\n    return int(p) + int(uint16(priority.low)) + int(priority(1))\n}\n", ""),
        _one("a constant no case has", "priority :: enum { low = 1, high = 10 }\n\nmain :: function() int {\n    return int(priority(7))\n}\n", "E0304 main.pyco:4 `priority(7)`\n"),
        _one("to a float", "priority :: enum { low, high }\n\nmain :: function() float {\n    return float(priority.low)\n}\n", "E0310 main.pyco:4 `float(priority.low)`\n"),
        _one("to a bool", "priority :: enum { low, high }\n\nmain :: function() bool {\n    return bool(priority.low)\n}\n", "E0310 main.pyco:4 `bool(priority.low)`\n"),
        _one("from a float", "priority :: enum { low, high }\n\nmain :: function() int {\n    return int(priority(1.0))\n}\n", "E0310 main.pyco:4 `priority(1.0)`\n"),
        _one("to another enum", "priority :: enum { low, high }\nlayer :: enum { ground }\n\nmain :: function() int {\n    return int(layer(priority.low))\n}\n", "E0310 main.pyco:5 `layer(priority.low)`\n"),
        _one("a deliberate conversion", "priority :: enum { low, high }\n\nmain :: function() int {\n    return saturating_convert[int](priority.low)\n}\n", "E0310 main.pyco:4 `saturating_convert[int](priority.low)`\n"),
        _one("equality", "priority :: enum { low, high }\n\nmain :: function() bool {\n    p := priority.low\n    return p == priority.low && p != priority.high\n}\n", ""),
        _one("an order", "priority :: enum { low, high }\n\nmain :: function() bool {\n    return priority.low < priority.high\n}\n", "E0302 main.pyco:4 `priority.low < priority.high`\n"),
        _one("beside an integer", "priority :: enum { low, high }\n\nmain :: function() bool {\n    return priority.low == 0\n}\n",
             "E0301 main.pyco:4 `priority.low == 0`\n  label main.pyco:4 `priority.low` this is `priority`\n  label main.pyco:4 `0` this is `untyped integer`\n"),
        _one("an arithmetic operator", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.low\n    return int(p + p)\n}\n", "E0302 main.pyco:5 `p + p`\n"),
        _one("a range's bound", "priority :: enum { low, high }\n\nmain :: function() int {\n    total := 0\n    for index in priority.low ..< 3 {\n        total += index\n    }\n    return total\n}\n", "E0409 main.pyco:5 `priority.low ..< 3`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void enums_have_methods_and_names(test::context_t *context)
{
    // R8: methods on an enum, plain and mutable; an alias of one; a distinct enum's cases through its own name, its
    // conversions through its base. 17: another module's enum, qualified and selective; W0203 for one nothing uses,
    // E1709 for a private one in a public face.
    const program_case_t PROGRAMS[] = {
        _one("methods", "priority :: enum { low, high }\n\npriority.rank :: function() int {\n    return int(this) * 10\n}\n\npriority.raise :: mutable function() {\n    this = priority.high\n}\n\nmain :: function() int {\n    p := priority.low\n    p.raise()\n    return p.rank() + priority.low.rank()\n}\n", ""),
        _one("an alias", "priority :: enum { low, high }\nlevel :: priority\n\nmain :: function() int {\n    l := level.high\n    return int(l)\n}\n", ""),
        _one("a distinct enum", "priority :: enum { low, high }\nrank :: distinct priority\n\nrank.twice :: function() int {\n    return int(priority(this)) * 2\n}\n\nmain :: function() int {\n    r := rank.high\n    return r.twice() + int(priority(rank(priority.low)))\n}\n", ""),
        _one("a distinct enum to an integer", "priority :: enum { low, high }\nrank :: distinct priority\n\nmain :: function() int {\n    return int(rank.low)\n}\n",
             "E0310 main.pyco:5 `int(rank.low)`\n  note `rank` converts to and from `priority` alone: convert through it\n"),
        {.name = "another module's enum", .files = {{"main.pyco", "import shapes\nimport shapes { kind }\n\nmain :: function() int {\n    return int(shapes.kind.round) + int(kind.square)\n}\n"},
                                                    {"shapes.pyco", "export kind :: enum { square, round }\n"}},
         .count = 2, .listing = ""},
        _one("unused", "priority :: enum { low }\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `priority`\n"),
        _one("a private enum in a public face", "priority :: enum { low }\n\nexport rank :: function(p priority) int {\n    return int(p)\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `priority`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void matches_cover_their_subjects(test::context_t *context)
{
    // R4: patterns against an enum, a `bool` and an integer, E0706 for one that can't match, E0304 for a constant past
    // the subject's type, E0705 for bindings a case has not; the cover exact at both ends of `int64` and `uint64`;
    // E0704 listing what is missing; W0701 for each kind of arm no value reaches. R5: as an expression, typed as the
    // ternary, E0708 for an arm of another type or no value.
    const program_case_t PROGRAMS[] = {
        _one("every case", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.high\n    return match p {\n        .low => 1\n        .high => 2\n    }\n}\n", ""),
        _one("a case missing", "priority :: enum { low, normal, high }\n\nmain :: function() int {\n    p := priority.high\n    return match p {\n        .normal => 1\n    }\n}\n",
             "E0704 main.pyco:5 `match`\n  note missing: `.low`, `.high`\n"),
        _one("`_` after every case", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.high\n    return match p {\n        .low => 1\n        .high => 2\n        _ => 3\n    }\n}\n",
             "W0701 main.pyco:8 `_ =>`\n"),
        _one("a case twice", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.high\n    return match p {\n        .low => 1\n        .low => 2\n        _ => 3\n    }\n}\n",
             "W0701 main.pyco:7 `.low =>`\n"),
        _one("both bools", "main :: function() int {\n    b := true\n    return match b {\n        true => 1\n        false => 2\n    }\n}\n", ""),
        _one("a bool missing", "main :: function() int {\n    b := true\n    return match b {\n        true => 1\n    }\n}\n", "E0704 main.pyco:3 `match`\n  note missing: `false`\n"),
        _one("an integer's ranges", "main :: function() int {\n    n := uint8(7)\n    return match n {\n        0 ..< 128 => 1\n        128 ..= 255 => 2\n    }\n}\n", ""),
        _one("int8's whole range", "main :: function() int {\n    n := int8(7)\n    return match n {\n        -128 ..= -1 => 1\n        0 ..= 127 => 2\n    }\n}\n", ""),
        _one("int64's whole range", "main :: function() int {\n    n := int64(7)\n    return match n {\n        -9223372036854775808 ..= -1 => 1\n        0 ..= 9223372036854775807 => 2\n    }\n}\n", ""),
        _one("uint64's whole range", "main :: function() int {\n    n := uint64(7)\n    return match n {\n        0 ..< 1 => 1\n        1 ..= 18446744073709551615 => 2\n    }\n}\n", ""),
        _one("an integer's gaps", "main :: function() int {\n    n := 7\n    return match n {\n        0 => 1\n        5 => 2\n    }\n}\n",
             "E0704 main.pyco:3 `match`\n  note missing: `-2147483648 ..= -1`, `1 ..= 4`, `6 ..= 2147483647`\n"),
        _one("more gaps than three", "main :: function() int {\n    n := uint8(7)\n    return match n {\n        1 => 1\n        3 => 2\n        5 => 3\n        7 => 4\n    }\n}\n",
             "E0704 main.pyco:3 `match`\n  note missing: `0`, `2`, `4` and 2 more\n"),
        _one("a constant past the type", "main :: function() int {\n    n := uint8(7)\n    return match n {\n        300 => 1\n        _ => 2\n    }\n}\n", "E0304 main.pyco:4 `300`\n"),
        _one("a negative constant for an unsigned type", "main :: function() int {\n    n := uint8(7)\n    return match n {\n        -1 => 1\n        _ => 2\n    }\n}\n", "E0304 main.pyco:4 `-1`\n"),
        _one("an empty range", "main :: function() int {\n    n := 7\n    return match n {\n        5 ..= 3 => 1\n        _ => 2\n    }\n}\n", "W0701 main.pyco:4 `5 ..= 3 =>`\n  note the range is empty\n"),
        _one("an empty exclusive range", "main :: function() int {\n    n := 7\n    return match n {\n        3 ..< 3 => 1\n        _ => 2\n    }\n}\n", "W0701 main.pyco:4 `3 ..< 3 =>`\n  note the range is empty\n"),
        _one("a range covered already", "main :: function() int {\n    n := 7\n    return match n {\n        0 ..= 9 => 1\n        2 ..= 4 => 2\n        _ => 3\n    }\n}\n", "W0701 main.pyco:5 `2 ..= 4 =>`\n"),
        _one("a case against an integer", "main :: function() int {\n    n := 7\n    return match n {\n        .low => 1\n        _ => 2\n    }\n}\n", "E0706 main.pyco:4 `.low`\n"),
        _one("an integer against an enum", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.low\n    return match p {\n        0 => 1\n        _ => 2\n    }\n}\n", "E0706 main.pyco:6 `0`\n"),
        _one("a bool against an integer", "main :: function() int {\n    n := 7\n    return match n {\n        true => 1\n        _ => 2\n    }\n}\n", "E0706 main.pyco:4 `true`\n"),
        _one("a constant against a float", "main :: function() int {\n    x := 1.0\n    return match x {\n        1 => 1\n        _ => 2\n    }\n}\n", "E0706 main.pyco:4 `1`\n"),
        _one("`_` alone against a float", "main :: function() int {\n    x := 1.0\n    return match x {\n        _ => 2\n    }\n}\n", ""),
        _one("bindings a case has not", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.low\n    return match p {\n        .low(level) => 1\n        _ => 2\n    }\n}\n", "E0705 main.pyco:6 `.low(level)`\n  label main.pyco:1 `low` the case is declared here\n"),
        _one("arms of two types", "main :: function() int {\n    n := 7\n    return match n {\n        0 => 1\n        _ => true\n    }\n}\n", "E0708 main.pyco:4 `1`\n"),
        _one("a block arm in an expression", "main :: function() int {\n    n := 7\n    return match n {\n        0 => 1\n        _ => {\n            n += 1\n        }\n    }\n}\n", "E0708 main.pyco:5 `{\n            n += 1\n        }`\n"),
        _one("untyped arms take the expected type", "main :: function() int64 {\n    n := 7\n    return match n {\n        0 => 1\n        _ => 2\n    }\n}\n", ""),
        _one("a constant match", "X :: match 2 {\n    2 => 10\n    _ => 20\n}\n\nmain :: function() int {\n    return X\n}\n", ""),
        _one("a distinct integer", "tile :: distinct int\n\nmain :: function() int {\n    t := tile(3)\n    return match t {\n        0 => 1\n        1 ..= 9 => 2\n        _ => 3\n    }\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void alternatives_join_patterns(test::context_t *context)
{
    // plans/005-data 04 R15: an arm's patterns joined by `|`, its cover their union; W0701 at an alternative an earlier
    // arm or alternative covers, `_` included, at the alternative alone; E0706 for each alternative alone; E0712 where
    // the alternatives bind other names, or a name of other types, at the first that differs, labelled at the first;
    // and `is`'s alternatives, E0711 for names bound outside an `if`'s or a `while`'s whole condition.
    static const char SHAPE[] = "shape :: enum { circle(r float), square(r float), count(r int), empty }\n\n";
    char texts[12][512] = {};
    const char *bodies[] = {
        "main :: function() int {\n    s := shape.empty\n    return match s {\n        .circle(_) | .square(_) => 1\n        .count(_) | .empty => 2\n    }\n}\n",
        "main :: function() int {\n    s := shape.empty\n    return match s {\n        .empty => 1\n        .circle(_) | .empty => 2\n        _ => 3\n    }\n}\n",
        "main :: function() int {\n    n := 7\n    return match n {\n        0 ..= 9 | 3 => 1\n        _ => 2\n    }\n}\n",
        "main :: function() int {\n    b := true\n    return match b {\n        true | false | _ => 1\n    }\n}\n",
        "main :: function() float {\n    s := shape.empty\n    return match s {\n        .circle(r) | .square(q) => 1.0\n        _ => 2.0\n    }\n}\n",
        "main :: function() float {\n    s := shape.empty\n    return match s {\n        .circle(r) | .count(r) => 1.0\n        _ => 2.0\n    }\n}\n",
        "main :: function() float {\n    s := shape.empty\n    return match s {\n        .circle(r) | .empty => r\n        _ => 2.0\n    }\n}\n",
        "main :: function() float {\n    s := shape.square(2.0)\n    return match s {\n        .circle(r) | .square(r) => r\n        _ => 0.0\n    }\n}\n",
        "main :: function() bool {\n    s := shape.empty\n    b := s is .circle(r) | .square(r)\n    return b\n}\n",
        "main :: function() bool {\n    n := 7\n    return n is 1 | _\n}\n",
        "main :: function() int {\n    n := 7\n    return match n {\n        0 | .empty => 1\n        _ => 2\n    }\n}\n",
        "main :: function() float {\n    s := shape.square(2.0)\n    if s is .circle(r) | .square(r) {\n        return r\n    }\n    return 0.0\n}\n",
    };
    const char *listings[] = {
        "",
        "W0701 main.pyco:7 `.empty`\n",
        "W0701 main.pyco:4 `3`\n",
        "W0701 main.pyco:4 `_`\n",
        "E0712 main.pyco:6 `.square(q)`\n  label main.pyco:6 `.circle(r)` the first alternative, whose names and types each other alternative binds\n",
        "E0712 main.pyco:6 `.count(r)`\n  label main.pyco:6 `.circle(r)` the first alternative, whose names and types each other alternative binds\n",
        "E0712 main.pyco:6 `.empty`\n  label main.pyco:6 `.circle(r)` the first alternative, whose names and types each other alternative binds\n",
        "",
        "E0711 main.pyco:5 `r`\n",
        "W0701 main.pyco:3 `1 | _`\n  note the pattern matches every value, so `is` is always true\n",
        "E0706 main.pyco:6 `.empty`\n",
        "",
    };
    const char *names[] = {"alternatives covering the cases", "an alternative an earlier arm covers", "an alternative an earlier alternative covers", "`_` among alternatives covering already",
                           "alternatives binding other names", "alternatives binding a name of other types", "an alternative binding nothing beside one binding a name", "alternatives binding one name",
                           "an `is`'s alternatives binding outside a condition", "an `is` whose alternative matches every value", "an alternative that can't match", "an `if`'s `is` of alternatives binding a name"};
    program_case_t programs[12] = {};
    for (uint32_t index = 0; index < 12; index++)
    {
        bool shaped = index != 2 && index != 3 && index != 9;
        snprintf(texts[index], sizeof(texts[index]), "%s%s", shaped ? SHAPE : "", bodies[index]);
        programs[index] = _one(names[index], texts[index], listings[index]);
    }
    run_programs(context, programs, 12, "main", __FILE__, __LINE__);
}

void matches_claim_their_arms_flow(test::context_t *context)
{
    // R6 (owed by 003/05): a `match` statement's end is reached exactly when some arm's is; every arm returning makes
    // what follows unreachable (W0401) and needs no `return` after it (E0501). Each way: every arm returns, one falls
    // through, one breaks out of a loop, and an arm's block returns on both of its `if`'s paths. A match in error
    // claims nothing.
    const program_case_t PROGRAMS[] = {
        _one("every arm returns", "main :: function() int {\n    n := 7\n    match n {\n        0 => return 1\n        _ => return 2\n    }\n    n += 1\n}\n", "W0401 main.pyco:7 `n += 1`\n"),
        _one("an arm falls through", "main :: function() int {\n    n := 7\n    match n {\n        0 => return 1\n        _ => n += 1\n    }\n}\n", "E0501 main.pyco:7 `}`\n"),
        _one("an arm breaks", "main :: function() int {\n    total := 0\n    for index in 0 ..< 4 {\n        match index {\n            2 => break\n            _ => total += 1\n        }\n    }\n    return total\n}\n", ""),
        _one("an arm's block returns on both paths", "main :: function() int {\n    n := 7\n    match n {\n        0 => {\n            if n > 3 {\n                return 1\n            } else {\n                return 2\n            }\n        }\n        _ => return 3\n    }\n}\n", ""),
        _one("a declaration ends with its arm", "main :: function() int {\n    n := 7\n    match n {\n        0 => n = 1\n        _ => {\n            m := n * 2\n            n = m\n        }\n    }\n    return n\n}\n", ""),
        _one("a match in error claims nothing", "main :: function() int {\n    n := 7\n    match n {\n        0 => return 1\n    }\n}\n", "E0704 main.pyco:3 `match`\n  note missing: `-2147483648 ..= -1`, `1 ..= 2147483647`\n"),
        // An arm that falls through, in a match in error: no E0501 follows from it.
        _one("a match in error ends what follows quietly", "main :: function() int {\n    n := 7\n    match n {\n        0 => n += 1\n    }\n}\n", "E0704 main.pyco:3 `match`\n  note missing: `-2147483648 ..= -1`, `1 ..= 2147483647`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void is_tests_one_pattern(test::context_t *context)
{
    // R7: `is` by each pattern kind, a `bool` at the comparisons' level; W0701 for a pattern that always matches; E0311
    // for a chain, in both orders (the parser's).
    const program_case_t PROGRAMS[] = {
        _one("each pattern", "priority :: enum { low, high }\n\nmain :: function() bool {\n    count := 2\n    ready := true\n    p := priority.low\n    return count is 1 ..= 3 && ready is true && p is .low && !(count is 9)\n}\n", ""),
        _one("as a condition", "priority :: enum { low, high }\n\nmain :: function() int {\n    p := priority.low\n    if p is .high {\n        return 1\n    }\n    while p is .low {\n        p = priority.high\n    }\n    return 0\n}\n", ""),
        _one("always true", "main :: function() bool {\n    count := 2\n    return count is _\n}\n", "W0701 main.pyco:3 `_`\n  note the pattern matches every value, so `is` is always true\n"),
        _one("a case against a bool", "main :: function() bool {\n    ready := true\n    return ready is .low\n}\n", "E0706 main.pyco:3 `.low`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void payloads_are_checked(test::context_t *context)
{
    // 03-2, R1, R2, R5, R7 and R9's checker side: payload fields after the cases, E0201 for two of one name in a case,
    // E0603 through an enum, E0703 and E0710 on an enum with payloads; a value's payload positional and all required
    // (E0505, E0506 labelled at the field), and `T{}` the first case with its payload's defaults; patterns' bindings,
    // read-only copies of the fields (E0705, E0408, W0201 with its `_` fix, E0614 in a method, E0201), `_` for a field
    // not read; `is` binding only as the whole condition of an `if` or a `while`, parentheses kept whole (U8), and
    // E0711 elsewhere; equality by case and payload; and E1709 for an exported enum's payload field of a private type.
    const program_case_t PROGRAMS[] = {
        _one("a value and its match", "shape :: enum { circle(radius float), rectangle(width float, height float), empty }\n\nmain :: function() float {\n    s := shape.rectangle(2.0, 3.0)\n    match s {\n        .circle(radius) => return radius\n        .rectangle(width, height) => return width * height\n        .empty => return 0.0\n    }\n}\n", ""),
        _one("a field not read", "shape :: enum { rectangle(width float, height float), empty }\n\nmain :: function() float {\n    s := shape.rectangle(2.0, 3.0)\n    return match s {\n        .rectangle(width, _) => width\n        .empty => 0.0\n    }\n}\n", ""),
        _one("two fields of one name", "shape :: enum { rectangle(side float, side float) }\n\nmain :: function() int {\n    return 1\n}\n", "E0201 main.pyco:1 `side`\n  label main.pyco:1 `side` declared here first\n"),
        // R16 C1: a field named like another case's field, a case, a method or a module definition stands.
        _one("fields named like other names", "area :: function() int {\n    return 1\n}\n\nshape :: enum { circle(radius float), ring(radius float, circle float, area float), empty }\n\nshape.radius :: function() float {\n    return 0.0\n}\n\nmain :: function() float {\n    return shape.ring(1.0, 2.0, 3.0).radius() + float(area())\n}\n", ""),
        _one("an enum holding itself", "tree :: enum { leaf, branch(left tree, right tree) }\n\nmain :: function() int {\n    return 1\n}\n", "E0603 main.pyco:1 `tree`\n"),
        _one("a value on an enum with payloads", "shape :: enum { circle(radius float) = 1, empty }\n\nmain :: function() int {\n    return 1\n}\n", "E0703 main.pyco:1 `1`\n"),
        _one("an underlying type on an enum with payloads", "shape :: enum uint8 { circle(radius float), empty }\n\nmain :: function() int {\n    return 1\n}\n", "E0710 main.pyco:1 `uint8`\n"),
        _one("a payload left out", "shape :: enum { circle(radius float), empty }\n\nmain :: function() shape {\n    return shape.circle\n}\n",
             "E0505 main.pyco:4 `shape.circle`\n  label main.pyco:1 `circle` the case is declared here\n  note the case `circle` takes 1 value\n"),
        _one("a payload of another count", "shape :: enum { circle(radius float), empty }\n\nmain :: function() shape {\n    return shape.circle(1.0, 2.0)\n}\n",
             "E0505 main.pyco:4 `shape.circle(1.0, 2.0)`\n  label main.pyco:1 `circle` the case is declared here\n  note the case `circle` takes 1 value\n"),
        _one("a payload of another type", "shape :: enum { circle(radius float), empty }\n\nmain :: function() shape {\n    return shape.circle(true)\n}\n",
             "E0506 main.pyco:4 `true`\n  label main.pyco:1 `radius` this parameter takes `float`\n"),
        _one("the default's payload", "shape :: enum { circle(radius float), empty }\n\nmain :: function() bool {\n    return shape{} == shape.circle(0.0)\n}\n", ""),
        _one("bindings of another count", "shape :: enum { circle(radius float), empty }\n\nmain :: function() float {\n    s := shape.empty\n    return match s {\n        .circle(radius, extra) => radius\n        .empty => 0.0\n    }\n}\n",
             "E0705 main.pyco:6 `.circle(radius, extra)`\n  label main.pyco:1 `circle` the case is declared here\n"),
        _one("a binding assigned", "shape :: enum { circle(radius float), empty }\n\nmain :: function() float {\n    s := shape.empty\n    match s {\n        .circle(radius) => {\n            radius = 2.0\n            return radius\n        }\n        .empty => return 0.0\n    }\n}\n",
             "E0408 main.pyco:7 `radius`\n"),
        _one("a binding never read", "shape :: enum { circle(radius float), empty }\n\nmain :: function() int {\n    s := shape.empty\n    match s {\n        .circle(radius) => return 1\n        .empty => return 0\n    }\n}\n",
             "W0201 main.pyco:6 `radius`\n"),
        _one("a binding named like a member", "shape :: enum { circle(radius float), empty }\nbox :: struct { radius float }\n\nbox.grow :: mutable function(s shape) {\n    match s {\n        .circle(radius) => this.radius = radius\n        .empty => {}\n    }\n}\n\nmain :: function() float {\n    b := box{}\n    b.grow(shape.circle(1.0))\n    return b.radius\n}\n",
             "E0614 main.pyco:6 `radius`\n"),
        _one("a binding as a condition", "event :: enum { key(code int), closed }\n\nmain :: function() int {\n    e := event.key(7)\n    if e is .key(code) {\n        return code\n    }\n    if (e is .key(again)) {\n        return again\n    }\n    while e is .key(next) {\n        e = event.key(next - 1)\n    }\n    return 0\n}\n", ""),
        _one("a binding elsewhere", "event :: enum { key(code int), closed }\n\nmain :: function() bool {\n    e := event.key(7)\n    return e is .key(code)\n}\n",
             "E0711 main.pyco:5 `code`\n"),
        _one("payloads compared", "shape :: enum { circle(radius float), empty }\n\nmain :: function() bool {\n    a := shape.circle(1.0)\n    b := shape.empty\n    return a == b || a != shape.circle(2.0)\n}\n", ""),
        _one("a payload of a private type", "size :: struct { side float }\nexport outline :: enum { boxed(of size), empty }\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:2 `size`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // An unused binding's W0201 writes `_` for it, a machine fix.
    const program_file_t files[] = {{"main.pyco", "shape :: enum { circle(radius float), empty }\n\nmain :: function() int {\n    s := shape.empty\n    match s {\n        .circle(radius) => return 1\n        .empty => return 0\n    }\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::w0201 && fixed_text(&compiled, 0, &out) &&
                 same_text(core::view(&out), "machine `write `_` for a field the arm does not read`\nshape :: enum { circle(radius float), empty }\n\nmain :: function() int {\n    s := shape.empty\n    match s {\n        .circle(_) => return 1\n        .empty => return 0\n    }\n}\n");
    if (!right)
    {
        printf("the binding's fix is: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, right);
    core::destroy(&out);
    destroy_program(&compiled);
}
