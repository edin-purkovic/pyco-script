// tests/semantic/generic_tests.cpp - generics in the checker (14, plans/006-abstraction 03): type parameters and their
// constraints (R2, R6, R8), the body checked once against them (R2, R4, R15), inference and written type arguments
// (R5), instances (R3) and the limits on them (R12), generic types, their methods and what holds them (R8, R13), each
// diagnostic at its place. The examples of 14 are the spec suite's; these hold what no example shows.

#include "cases.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void generic_definitions_are_collected(test::context_t *context)
{
    // R6: a constraint that is none, one named twice, and two interfaces with a member of one name and different
    // signatures are E1408 at the name; R8: type parameters on a definition that takes none are E1409 at them; a
    // parameter's name is a constant's (E0206) and under the shadowing ban (E0201).
    const program_case_t PROGRAMS[] = {
        _one("a generic function", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\nmain :: function() int {\n    return largest(2, 3)\n}\n", ""),
        _one("a constraint that is no constraint", "pick :: function[T: int](value T) T {\n    return value\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1408 main.pyco:1 `int`\n  note a constraint is one of the seven built-in ones (`comparable`, `ordered`, `numeric`, `integer`, `hashable`, `defaulted`, `printable`) or an interface\n"),
        _one("a constraint named twice", "pick :: function[T: ordered + ordered](value T) T {\n    return value\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1408 main.pyco:1 `ordered`\n  note the type parameter names it twice\n"),
        _one("two interfaces whose members disagree",
             "sized :: interface {\n    size :: function() int,\n}\n\nmeasured :: interface {\n    size :: function() float,\n}\n\npick :: function[T: sized + measured](value T) T {\n    return value\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1408 main.pyco:9 `measured`\n  note two of the type parameter's interfaces have a member of one name with different signatures, so a call of it would have no one meaning\n"),
        _one("an alias with type parameters", "pair[T] :: [2]T\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:1 `[T]`\n  note a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version\n"),
        _one("a function type with type parameters", "mapper :: function[T](T) T\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:1 `[T]`\n  note a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version\n"),
        _one("a distinct type with type parameters", "meters[T] :: distinct T\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:1 `[T]`\n  note a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version\n"),
        _one("an interface with type parameters", "holder[T] :: interface {\n    get :: function() int,\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:1 `[T]`\n  note a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version\n"),
        _one("a constant with type parameters", "LIMIT[T] :: 3\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:1 `[T]`\n  note a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version\n"),
        _one("a method's own type parameters", "point :: struct { x int }\n\npoint.scaled :: function[T](factor T) int {\n    return this.x\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1409 main.pyco:3 `[T]`\n  note a method takes its type's type parameters, and has none of its own in this version\n"),
        _one("a type parameter in lower case", "pick :: function[t](value t) t {\n    return value\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0206 main.pyco:1 `t`\n"),
        _one("a type parameter that shadows", "LIMIT :: 3\n\npick :: function[LIMIT](value LIMIT) LIMIT {\n    return value\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0201 main.pyco:3 `LIMIT`\n  label main.pyco:1 `LIMIT` declared here first\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_generic_body_is_checked_against_its_constraints(test::context_t *context)
{
    // R2, R7, R15: each operation a body asks of a `T`, and of a type that mentions one, needs the constraint that
    // gives it, E1404 with its fix otherwise; a conversion has none (R4).
    const program_case_t PROGRAMS[] = {
        _one("== without comparable", "same :: function[T](first T, second T) bool {\n    return first == second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `first == second`\n  note `T` needs `comparable`\n"),
        _one("< without ordered", "less :: function[T: comparable](first T, second T) bool {\n    return first < second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `first < second`\n  note `T` needs `ordered`\n"),
        _one("+ without numeric", "sum :: function[T: ordered](first T, second T) T {\n    return first + second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `first + second`\n  note `T` needs `numeric`\n"),
        _one("% without integer", "rest :: function[T: numeric](first T, second T) T {\n    return first % second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `first % second`\n  note `T` needs `integer`\n"),
        _one("++ without numeric", "step :: function[T: ordered](first T) T {\n    next := first\n    next++\n    return next\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:3 `next++`\n  note `T` needs `numeric`\n"),
        _one("T{} without defaulted", "fresh :: function[T]() T {\n    return T{}\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `T{}`\n  note `T` needs `defaulted`\n"),
        _one("[2]T{} without defaulted", "pair :: function[T](value T) [2]T {\n    return [2]T{}\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `[2]T{}`\n  note `T` needs `defaulted`\n"),
        _one("[]T{} needs nothing", "export none_yet :: function[T](value T) []T {\n    items := []T{}\n    items.push(value)\n    return items\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("== of []T without comparable", "same :: function[T](first []T, second []T) bool {\n    return first == second\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `first == second`\n  note `T` needs `comparable`\n"),
        _one("a ?T against none needs nothing", "export absent :: function[T](value ?T) bool {\n    return value == none\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("a map keyed by T without hashable", "count :: function[T](keys []T) int {\n    seen := [T: int]{}\n    return seen.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `T`\n  note `T` needs `hashable`\n"),
        _one("an interpolation without printable", "show :: function[T](value T) string {\n    return \"{value}\"\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `value`\n  note `T` needs `printable`\n"),
        _one("a method without an interface constraint", "area_of :: function[T](value T) int {\n    return value.area()\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `area`\n  note a type parameter has the methods of its interface constraints alone, and none of them has this one\n"),
        _one("a conversion of a T", "widen :: function[T: numeric](value T) int64 {\n    return int64(value)\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `int64(value)`\n  note no constraint gives a type parameter a conversion: a value of another type can't be made a `T`, nor a `T` another type's, in this version\n"),
        _one("a limit without numeric", "most :: function[T: ordered](value T) T {\n    return T.MAXIMUM\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `T.MAXIMUM`\n  note `T` needs `numeric`\n"),
        _one("what each constraint gives",
             "export shape :: interface {\n    area :: function() int,\n}\n\n"
             "export all :: function[T: integer + hashable + defaulted + printable, S: shape](first T, second T, item S) int {\n"
             "    seen := [T: int]{}\n    total := first + second * first / second % second\n    total++\n    seen[total] = 1\n    text := \"{first}\"\n"
             "    least := min(first, T.MINIMUM)\n    fresh := T{}\n    held := shape(item)\n"
             "    return seen.length() + item.area() + held.area() + text.length() + (if least < fresh || first == second then 1 else 0)\n}\n\n"
             "main :: function() int {\n    return 0\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_constant_given_to_a_type_parameter_takes_every_type_it_admits(test::context_t *context)
{
    // R4: at the generic, an integer constant from 0 to 127 under `numeric` or `integer`, no float constant, a constant
    // zero divisor E0306 and a constant shift of 8 or more E0307; under no numeric constraint, none (E1404).
    // Constants that wait for a type, the arms of an `if` and of a `match` and a shift's left operand, are given alike
    // (AQ683).
    const program_case_t PROGRAMS[] = {
        _one("127 fits", "export step :: function[T: numeric](value T) T {\n    return value + 127\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("128 does not", "step :: function[T: numeric](value T) T {\n    return value + 128\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0304 main.pyco:2 `128`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a negative constant does not", "step :: function[T: numeric](value T) T {\n    return value + T(0) - 1 + -1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0304 main.pyco:2 `-1`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a float constant does not", "step :: function[T: numeric](value T) T {\n    return value * 1.5\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0305 main.pyco:2 `1.5`\n  note the type parameter admits integer types, so a float constant can't be given to it\n"),
        _one("a constant zero divisor", "part :: function[T: numeric](value T) T {\n    return value / 0\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0306 main.pyco:2 `0`\n"),
        _one("a shift of 8", "moved :: function[T: integer](value T) T {\n    return value << 8\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0307 main.pyco:2 `8`\n  note a count given to a type parameter's shift is below the narrowest width `integer` admits, 8\n"),
        _one("a shift of 7", "export moved :: function[T: integer](value T) T {\n    return value << 7\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("no numeric constraint", "step :: function[T: ordered](value T) bool {\n    return value == 3\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `3`\n  note `T` needs `numeric`\n"),
        _one("an arm that does not fit (AQ683)",
             "step :: function[T: numeric](more bool) T {\n    return if more then 1 else 128\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0304 main.pyco:2 `128`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a float arm",
             "step :: function[T: numeric](more bool) T {\n    return if more then 1.5 else 2\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0305 main.pyco:2 `1.5`\n  note the type parameter admits integer types, so a float constant can't be given to it\n"),
        _one("arms of constants without numeric, once",
             "step :: function[T](more bool, first T) T {\n    if more {\n        return first\n    }\n    return if more then 1 else 2\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:5 `if more then 1 else 2`\n  note `T` needs `numeric`\n"),
        _one("a `match`'s arms without numeric, once",
             "step :: function[T](more bool) ?T {\n    return match more {\n        true => 1\n        false => 2\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `match more {\n        true => 1\n        false => 2\n    }`\n  note `T` needs `numeric`\n"),
        _one("a constant shifted by a T without integer",
             "step :: function[T: numeric](count T) T {\n    return 1 << count\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `1 << count`\n  note `T` needs `integer`\n"),
        _one("a division of what waits without integer (AQ686)",
             "half :: function[T: numeric](more bool) T {\n    return (if more then 7 else 3) / 2\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `(if more then 7 else 3) / 2`\n  note `T` needs `integer`\n"),
        _one("bits of what waits without integer",
             "low :: function[T: numeric](more bool) T {\n    return ~(if more then 7 else 3) + (if more then 7 else 3) * 2\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `~(if more then 7 else 3)`\n  note `T` needs `integer`\n"),
        _one("a constant shifted by an int where a T is given",
             "step :: function[T: integer](count int) T {\n    return T(1) + (1 << count)\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0301 main.pyco:2 `1 << count`\n  label main.pyco:2 `1` this is `T`\n  label main.pyco:2 `count` this is `int`\n  note a type parameter's shift takes a count of its own type or a constant from 0 to 7, since a distinct type `integer` admits takes no other (16)\n"),
        _one("elements after a constant that take none",
             "step :: function[T: ordered](first T) []T {\n    listed := [1, first]\n    return listed\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0903 main.pyco:2 `first`\n"),
        _one("T(7) is the giving", "seven :: function[T: numeric]() T {\n    return T(7)\n}\n\nmain :: function() int {\n    return seven[int]()\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void type_arguments_are_inferred_or_written(test::context_t *context)
{
    // R5: exactly from the arguments, an untyped constant by its kind's default; E1401 where nothing gives one, E1402
    // where two give two, E1403 where an argument does not meet a constraint (R6), all or none written (E1405).
    const char *LARGEST = "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\n";
    char inferred[512];
    char disagree[512];
    char unmet[512];
    char written[512];
    char too_many[512];
    snprintf(inferred, sizeof inferred, "%smain :: function() int {\n    small := int8(3)\n    return int(largest(small, 4)) + largest(1, 2)\n}\n", LARGEST);
    snprintf(disagree, sizeof disagree, "%smain :: function() int {\n    count := 3\n    ratio := 2.5\n    return largest(count, ratio)\n}\n", LARGEST);
    snprintf(unmet, sizeof unmet, "%spoint :: struct { x int }\n\nmain :: function() int {\n    return largest(point{}, point{}).x\n}\n", LARGEST);
    snprintf(written, sizeof written, "%smain :: function() int {\n    return int(largest[int64](1, 2))\n}\n", LARGEST);
    snprintf(too_many, sizeof too_many, "%smain :: function() int {\n    return largest[int, int](1, 2)\n}\n", LARGEST);
    const program_case_t PROGRAMS[] = {
        _one("inferred", inferred, ""),
        _one("two types", disagree, "E1402 main.pyco:8 `ratio`\n  note inferred as `int` before, and as `float` here\n"),
        // Several results, each against its own (14: matched exactly): a function value's, and a result's successes.
        _one("from a function value's several results",
             "apply :: function[T](make function(int) (T, bool)) T {\n    value, _ := make(3)\n    return value\n}\n\npair :: function(n int) (string, bool) {\n    return \"a\", n > 2\n}\n\nmain :: function() string {\n    return apply(pair)\n}\n", ""),
        _one("from a result's several success values",
             "fault :: enum { worse, bad(code int) }\n\nholds :: function[T](make function(int) (T, int) or fault) bool {\n    made := make(3)\n    return made is .ok(_, _)\n}\n\nboth :: function(n int) (string, int) or fault {\n    if n > 5 {\n        fail fault.worse\n    }\n    return \"a\", n\n}\n\nmain :: function() bool {\n    return holds(both)\n}\n", ""),
        _one("two types among several results",
             "apply :: function[T](make function(int) (T, T)) T {\n    value, _ := make(3)\n    return value\n}\n\npair :: function(n int) (string, bool) {\n    return \"a\", n > 2\n}\n\nmain :: function() string {\n    return apply(pair)\n}\n",
             "E1402 main.pyco:11 `pair`\n  note inferred as `string` before, and as `bool` here\n"),
        _one("two types for the second parameter, after the first in the same argument (AQ546)",
             "apply :: function[S, T](make function(S, T, T) int) int {\n    return 1\n}\n\nsum :: function(a string, b int, c bool) int {\n    return b\n}\n\nmain :: function() int {\n    return apply(sum)\n}\n",
             "E1402 main.pyco:10 `sum`\n  note inferred as `int` before, and as `bool` here\n"),
        _one("a constraint unmet by the second parameter an argument binds (AQ546)",
             "total :: function[K: hashable, V: numeric](given [K: V]) int {\n    return given.length()\n}\n\nmain :: function() int {\n    names := [1: \"a\"]\n    return total(names)\n}\n",
             "E1403 main.pyco:7 `names`\n  note `string` is not `numeric`, which `V` asks for\n"),
        _one("a constraint unmet", unmet, "E1403 main.pyco:8 `point{}`\n  note `point` is not `ordered`, which `T` asks for\n"),
        _one("written", written, ""),
        _one("too many written", too_many, "E1405 main.pyco:6 `largest[int, int]`\n"),
        _one("too many written on a value", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\nmain :: function() int {\n    pick := largest[int, int]\n    return 0\n}\n",
             "E1405 main.pyco:6 `largest[int, int]`\n"),
        _one("nothing gives it", "fresh :: function[T: defaulted]() T {\n    return T{}\n}\n\nmain :: function() int {\n    value := fresh()\n    return 0\n}\n", "E1401 main.pyco:6 `fresh()`\n  note no argument's type gives it, so the type arguments are written after the function's name\n"),
        _one("an instance named as a value", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\napply :: function(pick function(int, int) int) int {\n    return pick(1, 2)\n}\n\nmain :: function() int {\n    return apply(largest[int])\n}\n", ""),
        _one("a bare generic as a value", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\napply :: function(pick function(int, int) int) int {\n    return pick(1, 2)\n}\n\nmain :: function() int {\n    return apply(largest)\n}\n", "E1401 main.pyco:10 `largest`\n  note no argument's type gives it, so the type arguments are written after the function's name\n"),
        _one("a value's written argument unmet", "largest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\npoint :: struct { x int }\n\nmain :: function() int {\n    pick := largest[point]\n    return 0\n}\n", "E1403 main.pyco:8 `point`\n  note `point` is not `ordered`, which `T` asks for\n"),
        _one("a distinct type meets its base's constraints (U1)", "meters :: distinct int\n\nlargest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\nmain :: function() int {\n    return int(largest(meters(1), meters(2)))\n}\n", ""),
        _one("an enum is not ordered (U1)", "color :: enum { red, green }\n\nlargest :: function[T: ordered](first T, second T) T {\n    return if first > second then first else second\n}\n\nmain :: function() int {\n    picked := largest(color.red, color.green)\n    return 0\n}\n", "E1403 main.pyco:8 `color.red`\n  note `color` is not `ordered`, which `T` asks for\n"),
        _one("a function value is no type argument (R6)", "same :: function[T](value T) T {\n    return value\n}\n\none :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    held := same(one)\n    return 0\n}\n", "E1103 main.pyco:10 `one`\n  note a type argument may be stored, and a span or a function value can't be\n"),
        // AQ449: an inline function is written with its whole signature (12), so it binds as a named function does,
        // before the argument it shares a parameter with and after it.
        _one("an inline function binds", "apply :: function[T, U](value T, change function(T) U) U {\n    return change(value)\n}\n\nmain :: function() int {\n    return apply(7, function(value int) string {\n        return \"{value}{value}\"\n    }).length()\n}\n", ""),
        _one("an inline function binds first", "apply :: function[T, U](change function(T) U, value T) U {\n    return change(value)\n}\n\nmain :: function() int {\n    return apply(function(value int) string {\n        return \"{value}\"\n    }, 7).length()\n}\n", ""),
        _one("a span is no type argument", "first :: function[T](&items span[T]) int {\n    return items.length()\n}\n\nmain :: function() int {\n    return first([1, 2])\n}\n", ""),
        // AQ691: a literal is a `[2]T` where one is asked for, whatever its elements are, and a typed one gives `T`.
        _one("a literal of another count for a [2]T",
             "last :: function[T](items [2]T) T {\n    return items[1]\n}\n\nmain :: function() int {\n    seen := 3\n    return last([seen, 4]) + last([seen])\n}\n", "E0902 main.pyco:7 `[seen]`\n"),
        _one("two types, one a literal's element",
             "kept :: function[T](items [2]T, item T) T {\n    return item\n}\n\nmain :: function() int {\n    seen := 3\n    return int(kept([seen, 4], int8(5)))\n}\n",
             "E1402 main.pyco:7 `int8(5)`\n  note inferred as `int` before, and as `int8` here\n"),
        // AQ694: an argument of the wrong type is told what the parameter's `T` is in this call, inferred or written.
        _one("an inferred T in the label",
             "c :: function[T](g T, m T) int {\n    return 1\n}\n\nmain :: function() int {\n    v := 3\n    return c([v], v)\n}\n", "E0506 main.pyco:7 `[v]`\n  label main.pyco:1 `g` this parameter takes `T`, here `int`\n"),
        _one("a type that holds two written ones in the label",
             "c :: function[K: hashable, V](held [K: []V]) int {\n    return 1\n}\n\nmain :: function() int {\n    named := 3\n    return c[string, bool](named)\n}\n",
             "E0506 main.pyco:7 `named`\n  label main.pyco:1 `held` this parameter takes `[K: []V]`, here `[string: []bool]`\n"),
        _one("a written type and an argument's",
             "c :: function[T](g T, m T) int {\n    return 1\n}\n\nmain :: function() int {\n    named := \"a\"\n    return c[int64](1, named)\n}\n", "E1402 main.pyco:7 `named`\n  note written as `int64`, and inferred as `string` here\n"),
        _one("a parameter of a generic that names no T",
             "c :: function[T](g T, count int) int {\n    return count\n}\n\nmain :: function() int {\n    named := \"a\"\n    return c(1, named)\n}\n", "E0506 main.pyco:7 `named`\n  label main.pyco:1 `count` this parameter takes `int`\n"),
        _one("a generic type's method",
             "stack[T] :: struct { items []T }\n\nstack[T].push :: mutable function(item T) {\n    this.items.push(item)\n}\n\nmain :: function() int {\n    held := stack[int]{}\n    named := \"a\"\n    held.push(named)\n    return 0\n}\n",
             "E0506 main.pyco:10 `named`\n  label main.pyco:3 `item` this parameter takes `T`, here `int`\n"),
        _one("a generic enum's case",
             "maybe[T] :: enum { nothing, some(value T) }\n\nmain :: function() int {\n    named := \"a\"\n    held := maybe[int].some(named)\n    return 0\n}\n",
             "E0506 main.pyco:5 `named`\n  label main.pyco:1 `value` this parameter takes `T`, here `int`\n"),
        _one("the caller's own T, spelled alike",
             "c :: function[T](g T, m T) int {\n    return 1\n}\n\nouter :: function[T](value T) int {\n    return c([value], value)\n}\n\nmain :: function() int {\n    return outer(1)\n}\n",
             "E0506 main.pyco:6 `[value]`\n  label main.pyco:1 `g` this parameter takes `T`\n"),
        _one("the caller's own U",
             "c :: function[T](g T, m T) int {\n    return 1\n}\n\nouter :: function[U](value U) int {\n    return c([value], value)\n}\n\nmain :: function() int {\n    return outer(1)\n}\n",
             "E0506 main.pyco:6 `[value]`\n  label main.pyco:1 `g` this parameter takes `T`, here `U`\n"),
        _one("a generic calls a generic with its own T",
             "smaller :: function[T: ordered](first T, second T) T {\n    return if first < second then first else second\n}\n\n"
             "least :: function[T: numeric](first T, second T) T {\n    return smaller(first, second)\n}\n\nmain :: function() int {\n    return least(3, 4)\n}\n",
             ""),
        _one("a generic calls a generic its T does not meet",
             "smaller :: function[T: ordered](first T, second T) T {\n    return if first < second then first else second\n}\n\n"
             "least :: function[T: comparable](first T, second T) T {\n    return smaller(first, second)\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1403 main.pyco:6 `first`\n  note the type parameter given here has no `ordered` constraint, which the call asks for\n"),
        // AQ450: a type argument that mentions a parameter meets `printable` by the parameter's own `printable`, never
        // its `comparable`.
        _one("a []T meets printable by T's",
             "show :: function[U: printable](value U) string {\n    return \"{value}\"\n}\n\nall :: function[T: printable](values []T) string {\n    return show(values)\n}\n\nmain :: function() int {\n    return all([1, 2]).length()\n}\n", ""),
        _one("a []T does not meet printable by T's comparable",
             "show :: function[U: printable](value U) string {\n    return \"{value}\"\n}\n\nall :: function[T: comparable](values []T) string {\n    return show(values)\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1403 main.pyco:6 `values`\n  note `[]T` is not `printable`, which `U` asks for\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // R18: E1401's fix is `manual`, since the compiler cannot know the types it could not infer: its edit writes every
    // type parameter's name in order after the function's, each a placeholder the author replaces.
    const program_file_t files[] = {{"main.pyco", "make :: function[K: defaulted, V: defaulted]() int {\n    return 0\n}\n\nmain :: function() int {\n    return make()\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::e1401 && fixed_text(&compiled, 0, &out) &&
                 same_text(core::view(&out), "manual `write the type arguments`\nmake :: function[K: defaulted, V: defaulted]() int {\n    return 0\n}\n\nmain :: function() int {\n    return make[K, V]()\n}\n");
    if (!right)
    {
        printf("E1401's fix is: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, right);
    core::destroy(&out);
    destroy_program(&compiled);
}

void an_inline_function_names_its_generics_parameters(test::context_t *context)
{
    // AQ458: a type parameter is visible in the whole body (14, R2), an inline function's signature and body among it,
    // whether the inline function is given to a built-in, to another generic, or returns a `T`; AQ457: a key's result
    // that is a parameter is ordered under `ordered`, E1404 at `sort_by` else.
    const program_case_t PROGRAMS[] = {
        _one("given to a built-in",
             "arranged :: function[T](values []T) []T {\n    copy := values\n    copy.sort_by(function(_item T) int {\n        return 0\n    })\n    return copy\n}\n\n"
             "main :: function() int {\n    return arranged([1, 3, 2])[1] + arranged([\"a\"]).length()\n}\n",
             ""),
        _one("given to another generic",
             "each :: function[T](values []T, visit function(T) int) int {\n    total := 0\n    for value in values {\n        total += visit(value)\n    }\n    return total\n}\n\n"
             "doubled :: function[T: numeric](values []T, weight int) int {\n    return each(values, function(_item T) int {\n        return weight * 2\n    })\n}\n\n"
             "main :: function() int {\n    return doubled([1.5, 2.5], 3) + doubled([1, 2], 1)\n}\n",
             ""),
        _one("returning a T",
             "apply_first :: function[T](values []T, change function(T) T) T {\n    return change(values[0])\n}\n\n"
             "shifted :: function[T: numeric](values []T, step T) T {\n    return apply_first(values, function(item T) T {\n        return item + step\n    })\n}\n\n"
             "main :: function() int {\n    return shifted([1, 2], 5) + int(shifted([1.5], 1.0))\n}\n",
             ""),
        _one("a key of an ordered K",
             "arranged :: function[T, K: ordered](values []T, key function(T) K) []T {\n    copy := values\n    copy.sort_by(key)\n    return copy\n}\n\n"
             "main :: function() int {\n    return arranged([3, 1], function(value int) int {\n        return value\n    })[0]\n}\n",
             ""),
        _one("a key of an unconstrained K",
             "arranged :: function[T, K](values []T, key function(T) K) []T {\n    copy := values\n    copy.sort_by(key)\n    return copy\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:3 `sort_by`\n  note `K` needs `ordered`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void what_every_admitted_type_takes_by_hand(test::context_t *context)
{
    // R21: an operation is a `T`'s only where every type its constraint admits takes it in code written by hand, a
    // distinct type over each admitted base (U1) and a float under `numeric` among them. A shift's count is a `T` or a
    // constant from 0 to 7 (AQ459, 16: a distinct integer's count is its own type); a constant pattern needs
    // `integer`, since a float takes none (R19, AQ454, 07); a specifier is no `T`'s, since a distinct value takes none
    // (AQ455, 10).
    const program_case_t PROGRAMS[] = {
        _one("a shift by a count of its own type", "export moved :: function[T: integer](value T, count T) T {\n    return value << count\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("a shift by a count of int", "moved :: function[T: integer](value T, count int) T {\n    return value << count\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0301 main.pyco:2 `value << count`\n  label main.pyco:2 `value` this is `T`\n  label main.pyco:2 `count` this is `int`\n"
             "  note a type parameter's shift takes a count of its own type or a constant from 0 to 7, since a distinct type `integer` admits takes no other (16)\n"),
        _one("a T as an int's count", "moved :: function[T: integer](value int, count T) int {\n    return value << count\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0301 main.pyco:2 `value << count`\n  label main.pyco:2 `value` this is `int`\n  label main.pyco:2 `count` this is `T`\n"
             "  note a type parameter's shift takes a count of its own type or a constant from 0 to 7, since a distinct type `integer` admits takes no other (16)\n"),
        _one("constant patterns under integer", "export picked :: function[T: integer](value T) int {\n    return match value {\n        0 => 10\n        1 ..= 5 => 20\n        _ => 30\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("constant patterns without their _", "picked :: function[T: integer](value T) int {\n    return match value {\n        0 => 10\n        1 ..= 5 => 20\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0704 main.pyco:2 `match`\n  note missing: `6 ..= 127`, every other value of the type parameter\n"),
        _one("a constant pattern under numeric", "picked :: function[T: numeric](value T) int {\n    return match value {\n        0 => 10\n        _ => 30\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:3 `0`\n  note `T` needs `integer`\n"),
        _one("a constant pattern past 127", "picked :: function[T: integer](value T) int {\n    return match value {\n        200 => 10\n        _ => 30\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0304 main.pyco:3 `200`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a bool pattern", "picked :: function[T: integer](value T) int {\n    return match value {\n        true => 10\n        _ => 30\n    }\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0706 main.pyco:3 `true`\n"),
        _one("a specifier on a T", "show :: function[T: numeric + printable](value T) string {\n    return \"{value:5}\"\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `5`\n  note a format specifier is an integer's or a float's, and a type parameter may be a distinct type, whose value takes none (10, 16)\n"),
        _one("a specifier on a []T", "show :: function[T: integer + printable](values []T) string {\n    return \"{values:x}\"\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1404 main.pyco:2 `x`\n  note a format specifier is an integer's or a float's, and a type parameter may be a distinct type, whose value takes none (10, 16)\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void what_an_instance_calls_is_used(test::context_t *context)
{
    // AQ448: an instance's call of the argument's method, through an interface constraint, is a use of that method
    // where the instance is used, so the method is no W0203; one nothing reaches still is.
    const char *TOTAL = "weighted :: interface {\n    weight :: function() int,\n}\n\ncrate :: struct { mass int }\n\ncrate.weight :: function() int {\n    return this.mass\n}\n\n"
                        "total_weight :: function[T: weighted](&items []T) int {\n    sum := 0\n    for item in items {\n        sum += item.weight()\n    }\n    return sum\n}\n\n";
    char used[1024];
    char unused[1024];
    snprintf(used, sizeof used, "%smain :: function() int {\n    crates := [crate{ .mass = 2 }]\n    return total_weight(crates)\n}\n", TOTAL);
    snprintf(unused, sizeof unused, "%sweigh :: function() int {\n    crates := [crate{ .mass = 2 }]\n    return total_weight(crates)\n}\n\nmain :: function() int {\n    return 0\n}\n", TOTAL);
    const program_case_t PROGRAMS[] = {
        _one("a method called through a constraint", used, ""),
        _one("a method called through a constraint from an unused function", unused, "W0203 main.pyco:5 `crate`\nW0203 main.pyco:7 `weight`\nW0203 main.pyco:11 `total_weight`\nW0203 main.pyco:19 `weigh`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void generic_entries_and_faces_are_checked(test::context_t *context)
{
    // 20's E2007 at a generic entry (R13); a private interface as an exported generic's constraint is E1709 (R9).
    const program_case_t PROGRAMS[] = {
        _one("a generic entry", "main :: function[T]() int {\n    return 1\n}\n", "E2007 main.pyco:1 `main`\n  note the host registered `main :: function()`, with any results, async or not\n"),
        _one("a private constraint", "shape :: interface {\n    area :: function() int,\n}\n\nexport measure :: function[T: shape](item T) int {\n    return item.area()\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1709 main.pyco:5 `shape`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// `count` parameters of type `T` for `export wide`, a generic nothing calls, each named unused on purpose.
static void _wide_generic(char *text, size_t size, uint32_t count)
{
    size_t at = static_cast<size_t>(snprintf(text, size, "export wide :: function[T](_p0 T"));
    for (uint32_t index = 1; index < count && at < size; index++)
    {
        at += static_cast<size_t>(snprintf(text + at, size - at, ", _p%u T", index));
    }
    snprintf(text + at, size - at, ") int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n");
}

void a_generics_parameters_are_its_definitions_limit(test::context_t *context)
{
    // AQ463: a generic's parameters are as many in every instance, so E9910 past 255 is its definition's, at its name,
    // reported once though nothing calls it; 255 compile.
    static char at_limit[8192];
    static char past_limit[8192];
    _wide_generic(at_limit, sizeof at_limit, 255);
    _wide_generic(past_limit, sizeof past_limit, 256);
    const program_case_t PROGRAMS[] = {
        _one("255 parameters", at_limit, ""),
        _one("256 parameters", past_limit, "E9910 main.pyco:1 `wide`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void generic_types_take_their_arguments(test::context_t *context)
{
    // R8, R13: a generic struct's or enum's name takes its type arguments wherever it is a type, E1405 for another
    // count and E1406 bare, at the name with them; `optional[T]` is `?T` under both; a type or a function of none given
    // them is E1405; E1403 at an argument a constraint refuses; a method's head restates the parameters, their names
    // alone (E1407, its fix the type's own), and takes none of its own (E1409).
    const program_case_t PROGRAMS[] = {
        _one("too few", "pair[K, V] :: struct { key K, value V }\n\nmain :: function() int {\n    held := pair[int]{}\n    return 0\n}\n", "E1405 main.pyco:4 `pair[int]`\n"),
        _one("bare as a parameter's type", "stack[T] :: struct { items []T }\n\nexport count :: function(held stack) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1406 main.pyco:3 `stack`\n"),
        _one("bare enum as a result", "outcome[T] :: enum { done(value T), failed }\n\nexport made :: function() outcome {\n    return outcome[int].failed\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1406 main.pyco:3 `outcome`\n"),
        _one("a struct of none given them", "point :: struct { x int }\n\nmain :: function() int {\n    held := point[int]{}\n    return 0\n}\n", "E1405 main.pyco:4 `point[int]`\n"),
        _one("a function of none given them", "one :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return one[int]()\n}\n", "E1405 main.pyco:6 `one[int]`\n"),
        _one("an argument a constraint refuses", "sorted[T: ordered] :: struct { items []T }\n\npoint :: struct { x int }\n\nmain :: function() int {\n    held := sorted[point]{}\n    return 0\n}\n",
             "E1403 main.pyco:6 `point`\n  note `point` is not `ordered`, which `T` asks for\n"),
        _one("an argument a constraint refuses, in a type", "sorted[T: ordered] :: struct { items []T }\n\npoint :: struct { x int }\n\nexport count :: function(held sorted[point]) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1403 main.pyco:5 `point`\n  note `point` is not `ordered`, which `T` asks for\n"),
        _one("optional with two", "main :: function() int {\n    held := optional[int, int]{}\n    return 1\n}\n", "E1405 main.pyco:2 `optional[int, int]`\n"),
        _one("optional bare", "main :: function() int {\n    held := optional{}\n    return 1\n}\n", "E1406 main.pyco:2 `optional`\n"),
        _one("optional is ?T", "main :: function() int {\n    held := optional[int]{}\n    other := ?int{}\n    other = held\n    return other ?? 5\n}\n", ""),
        _one("a generic type as a value", "stack[T] :: struct { items []T }\n\nmain :: function() int {\n    held := stack\n    return 0\n}\n", "E0607 main.pyco:4 `stack`\n"),
        _one("an enum's method without its parameters",
             "outcome[T] :: enum { done(value T), failed }\n\noutcome.finished :: function() bool {\n    return true\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1407 main.pyco:3 `outcome.finished`\n"),
        _one("a head of another count", "stack[T] :: struct { items []T }\n\nstack[T, U].size :: function() int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1407 main.pyco:3 `stack[T, U].size`\n"),
        _one("a head with a constraint", "stack[T] :: struct { items []T }\n\nstack[T: ordered].size :: function() int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1407 main.pyco:3 `stack[T: ordered].size`\n"),
        _one("a head on a type of none", "point :: struct { x int }\n\npoint[T].scaled :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1409 main.pyco:3 `[T]`\n  note a method's head restates its type's type parameters, and this type has none\n"),
        _one("a method's own", "stack[T] :: struct { items []T }\n\nstack[T].mapped :: function[U](change function(T) U) int {\n    return this.items.length()\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E1409 main.pyco:3 `[U]`\n  note a method takes its type's type parameters, and has none of its own in this version\n"),
        // AQ467: an instance satisfies an interface by its methods' instances, whose signatures name its arguments.
        _one("an instance's method's signature at its arguments", "valued :: interface {\n    value :: function() int,\n}\n\nbox[T] :: struct { held T }\n\nbox[T].value :: function() T {\n    return this.held\n}\n\n"
             "main :: function() int {\n    one := valued(box[string]{ .held = \"x\" })\n    return 0\n}\n",
             "E1301 main.pyco:12 `box[string]{ .held = \"x\" }`\n  label main.pyco:12 `box[string]{ .held = \"x\" }` this is `box[string]`, which does not satisfy `valued`\n"
             "  note `box[string].value` is `function() string`, and the member is `function() int`\n"),
        _one("restated by other names",
             "stack[T] :: struct { items []T }\n\nstack[U].push :: mutable function(item U) {\n    this.items.push(item)\n}\n\nmain :: function() int {\n    held := stack[int]{}\n    held.push(3)\n    return held.items[0]\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // E1407's fix is a machine one: it restates the type's own parameters on the head.
    const program_file_t files[] = {{"main.pyco", "pair[K, V] :: struct { key K, value V }\n\npair.first :: function() K {\n    return this.key\n}\n\nmain :: function() int {\n    return 0\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) >= 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == diagnostics::code_t::e1407 && fixed_text(&compiled, 0, &out) &&
                 same_text(core::view(&out), "machine `restate the type's parameters`\npair[K, V] :: struct { key K, value V }\n\npair[K, V].first :: function() K {\n    return this.key\n}\n\nmain :: function() int {\n    return 0\n}\n");
    if (!right)
    {
        printf("E1407's fix is: %.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, right);
    core::destroy(&out);
    destroy_program(&compiled);
}

void generic_types_ask_what_their_parameters_give(test::context_t *context)
{
    // R2, R7, R10, R15: an operation on a type that mentions a parameter asks the parameter's constraint, as on the
    // parameter (E1404 with its fix); a field of a parameter's type has its instance's type's default, and an
    // instance whose field's type has none is E0615 where a literal leaves it out.
    const char *BOX = "box[T] :: struct { value T, tag int = 2 }\n\n";
    char unconstrained[512];
    char compared[512];
    char keyed[512];
    char shown[512];
    char lacking[512];
    char defaulted[512];
    snprintf(unconstrained, sizeof unconstrained, "%sfresh_box :: function[T]() box[T] {\n    return box[T]{}\n}\n\nmain :: function() int {\n    return 0\n}\n", BOX);
    snprintf(compared, sizeof compared, "%ssame :: function[T](first box[T], second box[T]) bool {\n    return first == second\n}\n\nmain :: function() int {\n    return 0\n}\n", BOX);
    snprintf(keyed, sizeof keyed, "%scount :: function[T](items []box[T]) int {\n    seen := [box[T]: int]{}\n    return seen.length()\n}\n\nmain :: function() int {\n    return 0\n}\n", BOX);
    snprintf(shown, sizeof shown, "%sshow :: function[T](held box[T]) string {\n    return \"{held}\"\n}\n\nmain :: function() int {\n    return 0\n}\n", BOX);
    snprintf(lacking, sizeof lacking, "weighted :: interface {\n    weight :: function() int,\n}\n\n%smain :: function() int {\n    held := box[weighted]{}\n    return held.tag\n}\n", BOX);
    snprintf(defaulted, sizeof defaulted, "%sfresh_box :: function[T: defaulted]() box[T] {\n    return box[T]{}\n}\n\nmain :: function() int {\n    return fresh_box[int]().value + fresh_box[string]().tag\n}\n", BOX);
    const program_case_t PROGRAMS[] = {
        _one("a default without defaulted", unconstrained, "E1404 main.pyco:4 `box[T]{}`\n  note `T` needs `defaulted`\n"),
        _one("== without comparable", compared, "E1404 main.pyco:4 `first == second`\n  note `T` needs `comparable`\n"),
        _one("a key without hashable", keyed, "E1404 main.pyco:4 `box[T]`\n  note `T` needs `hashable`\n"),
        _one("an interpolation without printable", shown, "E1404 main.pyco:4 `held`\n  note `T` needs `printable`\n"),
        _one("a field whose type has no default", lacking,
             "E0615 main.pyco:8 `box[weighted]{}`\n  label main.pyco:8 `box[weighted]{}` a default value is needed here\n  note `box[weighted].value` is `weighted`, an interface, which has no default value\n"),
        _one("with defaulted", defaulted, ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void generic_types_are_held_by_value(test::context_t *context)
{
    // R8 and 06 R1: a struct holds an instance by value as it holds a struct, and the instance holds its arguments by
    // value where its fields do, so a cycle through one is E0603 at the first field on it; a generic that holds
    // itself by value at any arguments has no instance of a finite size, E0603 at its field. Through a dynamic array
    // there is none (06 R25).
    const program_case_t PROGRAMS[] = {
        _one("a struct through an instance", "box[T] :: struct { value T }\n\nnode :: struct { inner box[node] }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:3 `box[node]`\n"),
        _one("a struct through an enum's instance", "maybe[T] :: enum { some(value T), nothing }\n\nnode :: struct { next maybe[node] }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:3 `maybe[node]`\n"),
        _one("a generic holding itself", "bad[T] :: struct { value T, inner bad[T] }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `bad[T]`\n"),
        _one("the same with no parameter in its brackets, their error alone (AQ599)", "grow[] :: struct { value T, inner grow[[]T] }\n\nmain :: function() int {\n    return 0\n}\n", "E0121 main.pyco:1 `]`\n"),
        _one("a generic holding itself at a larger type", "grow[T] :: struct { value T, inner grow[[]T] }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:1 `grow[[]T]`\n"),
        // R12: through a dynamic array a type may ask for itself at an ever larger type, each instance finite, until
        // E9923 at the type that asked.
        _one("a type asking for itself at a larger type", "wide[T] :: struct { value T, next []wide[[]T] }\n\nmain :: function() int {\n    held := wide[int]{ .value = 1 }\n    return held.value\n}\n",
             "E9923 main.pyco:1 `wide[[]T]`\n  label main.pyco:1 `wide[[]T]` the chain began at this use\n"
             "  note `wide[[][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][][]T]` would be 65 deep: each instance asked for by an instance's own code is one deeper than it, and one asked for by code in no instance is at depth 1\n"),
        _one("a generic holding itself, used", "bad[T] :: struct { value T, inner bad[T] }\n\nholder :: struct { b bad[int] }\n\nmain :: function() int {\n    held := bad[int]{}\n    return holder{}.b.value\n}\n",
             "E0603 main.pyco:1 `bad[T]`\n"),
        _one("two generics holding each other", "first[T] :: struct { value T, other second[T] }\n\nsecond[T] :: struct { back first[T] }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `second[T]`\n  label main.pyco:3 `first[T]` in the cycle\n"),
        _one("through a dynamic array", "list[T] :: struct { items []T }\n\nnode :: struct { kids list[node], size int }\n\nmain :: function() int {\n    root := node{ .size = 1 }\n    root.kids.items.push(node{ .size = 2 })\n    return root.kids.items[0].size\n}\n",
             ""),
        // Laid out after what it holds, an argument declared later among it (06 R12): E9915 at the instance a struct
        // holds, two of an argument under the limit passing it.
        _one("an instance past E9915 by an argument declared after", "box[T] :: struct { value T, other T }\n\nholder :: struct { b box[half], tag int }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 0\n}\n",
             "E9915 main.pyco:3 `box[half]`\n  note the instance `box[half]` reaches 2^31 bytes\n"),
        _one("an instance of an instance", "pair[T] :: struct { first T, second T }\n\nholder :: struct { q pair[pair[int]], tag ?pair[int] }\n\nmain :: function() int {\n    held := holder{}\n    return held.q.first.second\n}\n", ""),
        _one("a constant through an instance's default",
             "box[T] :: struct { value T }\n\nholder :: struct { cells [N]int }\n\nN :: box[holder]{}.value.cells.length()\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `value`\n  label main.pyco:3 `cells` in the cycle\n  label main.pyco:5 `N` in the cycle\n"),
        // An instance's defaults: the definition's written ones, and its types' where none is written, with the
        // records they name declared later.
        _one("defaults of an instance a struct holds",
             "box[T] :: struct { value T, tag int = 2 }\n\nholder :: struct { b box[point] }\n\npoint :: struct { x int = 1 }\n\nmain :: function() int {\n    held := holder{}\n    return held.b.value.x * 10 + held.b.tag\n}\n",
             ""),
        _one("a default in error, of an instance a struct holds", "box[T] :: struct { value T, tag int = \"x\" }\n\nholder :: struct { b box[int] }\n\nmain :: function() int {\n    return holder{}.b.tag\n}\n",
             "E0316 main.pyco:1 `\"x\"`\n"),
        _one("an instance's default in a length", "box[T] :: struct { value T, tag int = 2 }\n\nholder :: struct { cells [N]int }\n\nN :: box[int]{}.tag\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instances_defaults_are_made_by_need(test::context_t *context)
{
    // AQ540: an instance's defaults and cases are nodes of the walk, as a declared type's are, so a cycle through one
    // is E0210 where the type written out has it, and there alone.
    const program_case_t PROGRAMS[] = {
        _one("a true cycle through an instance's default (AQ540)", "pair[T] :: struct { first T, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := pair[size]{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n",
             "E0210 main.pyco:1 `first`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("the same written out (AQ540)", "pair :: struct { first size, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\ncount :: function() int {\n    made := pair{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n",
             "E0210 main.pyco:1 `first`\n  label main.pyco:3 `width` in the cycle\n  label main.pyco:5 `count` in the cycle\n"),
        _one("through three instances (AQ540)", "outer[T] :: struct { held middle[T], n int = 5 }\n\nmiddle[T] :: struct { inner leaf[T] }\n\nleaf[T] :: struct { value T }\n\nsize :: struct { width int = one(), height int }\n\none :: function() int {\n    made := outer[size]{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n",
             "E0210 main.pyco:1 `held`\n  label main.pyco:3 `inner` in the cycle\n  label main.pyco:5 `value` in the cycle\n  label main.pyco:7 `width` in the cycle\n  label main.pyco:9 `one` in the cycle\n"),
        _one("the same written out (AQ540)", "outer :: struct { held middle, n int = 5 }\n\nmiddle :: struct { inner leaf }\n\nleaf :: struct { value size }\n\nsize :: struct { width int = one(), height int }\n\none :: function() int {\n    made := outer{}\n    return made.n\n}\n\nmain :: function() int {\n    return size{}.width\n}\n",
             "E0210 main.pyco:1 `held`\n  label main.pyco:3 `inner` in the cycle\n  label main.pyco:5 `value` in the cycle\n  label main.pyco:7 `width` in the cycle\n  label main.pyco:9 `one` in the cycle\n"),
        _one("met first inside a generic function's instance (AQ540)", "holder[T] :: struct { first T, n int = 9 }\n\nmake :: function[T: defaulted](given int) int {\n    made := holder[T]{}\n    return made.n\n}\n\nsize :: struct { width int, height int = make[size](3) }\n\nX :: make[size](1)\n\nmain :: function() int {\n    return X\n}\n",
             "E0210 main.pyco:1 `first`\n  label main.pyco:3 `make` in the cycle\n  label main.pyco:8 `height` in the cycle\n"),
        _one("a written default in error, needed first inside one (AQ540)", "holder[T] :: struct { first T, n int = \"x\" }\n\nmake :: function[T](given T) int {\n    made := holder[T]{ .first = given }\n    return made.n\n}\n\nX :: make(true) + make(2.0)\n\nmain :: function() int {\n    return X\n}\n",
             "E0316 main.pyco:1 `\"x\"`\n"),
        _one("an instance's default through a plain struct a length needs (AQ540)", "row :: struct { cells [N]int }\n\nN :: COUNT.n + COUNT.held.tag\n\nCOUNT :: whole{}\n\nwhole :: struct { held box[size], n int = 4 }\n\nbox[T] :: struct { value T, tag int = 2 }\n\nsize :: struct { width int = 2, height int }\n\nmain :: function() int {\n    return row{}.cells.length()\n}\n",
             ""),
        _one("a written default in error, needed first through a type parameter by two instances (AQ540)", "make :: function[T: defaulted]() T {\n    return T{}\n}\n\nX :: make[holder[int]]().n + make[holder[string]]().n\n\nholder[T] :: struct { first T, n int = \"x\" }\n\nmain :: function() int {\n    return X\n}\n",
             "E0316 main.pyco:7 `\"x\"`\n"),
        _one("an instance's default in a field's length, its generic below it (AQ540)", "row :: struct { cells [pair[size]{}.n]int }\n\npair[T] :: struct { first T, n int = 4 }\n\nsize :: struct { width int = 2, height int }\n\nmain :: function() int {\n    return row{}.cells.length()\n}\n",
             ""),
        _one("a length needing the default of the instance that holds it (AQ540)", "grid[T: defaulted] :: struct { cells [grid[T]{}.n]T, n int = 3 }\n\nmain :: function() int {\n    return grid[int]{}.n\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("the same written out (AQ540)", "grid :: struct { cells [grid{}.n]int, n int = 3 }\n\nmain :: function() int {\n    return grid{}.n\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("an instance of an interface, its default needed once (AQ540)", "shape :: interface { area :: function() int }\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\npair[T] :: struct { first T, n int = 4 }\n\nmain :: function() int {\n    given := pair[shape]{ .first = square{ .side = 3 } }\n    bare := pair[shape]{}\n    return given.n + bare.n\n}\n",
             "E0615 main.pyco:13 `pair[shape]{}`\n  label main.pyco:13 `pair[shape]{}` a default value is needed here\n"
             "  note `pair[shape].first` is `shape`, an interface, which has no default value\n"),
        _one("a written default needing itself through two of its instances (AQ540)", "pair[T] :: struct { first T, n int = count() }\n\ncount :: function() int {\n    made := pair[int]{}\n    other := pair[string]{}\n    return made.n + other.n\n}\n\nmain :: function() int {\n    return pair[int]{}.n\n}\n",
             "E0210 main.pyco:1 `n`\n  label main.pyco:3 `count` in the cycle\n"),
        _one("the same written out (AQ540)", "pair :: struct { first int, n int = count() }\n\ncount :: function() int {\n    made := pair{}\n    return made.n\n}\n\nmain :: function() int {\n    return pair{}.n\n}\n",
             "E0210 main.pyco:1 `n`\n  label main.pyco:3 `count` in the cycle\n"),
        _one("a cycle while a call taking an instance's optional is checked, `none` its own type still (AQ540)", "count :: function() int {\n    return kept(none, 6) + pair[size]{}.n\n}\n\nkept :: function(given ?pair[size], other int) int {\n    return if given == none then other else 5\n}\n\npair[T] :: struct { first T, n int = 4 }\n\nsize :: struct { width int = count(), height int }\n\nmain :: function() int {\n    return size{}.width\n}\n",
             "E0210 main.pyco:9 `first`\n  label main.pyco:1 `count` in the cycle\n  label main.pyco:11 `width` in the cycle\n"),
        _one("a case that names another of its enum by an instance of it, no cycle (AQ540, 006/04 R21)", "level[T] :: enum { low = 3, high = int(level[int].low) + 4 }\n\nmain :: function() int {\n    return int(level[int].high)\n}\n",
             ""),
        _one("an enum's instance only named, its cases read by a match (AQ540)", "level[T] :: enum { low = 3, high = 9 }\n\nrank :: function(given level[int]) int {\n    return match given {\n        .low => 1\n        .high => 2\n    }\n}\n\nmain :: function() int {\n    return rank(level[int].low)\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void what_a_length_makes_is_judged_once(test::context_t *context)
{
    // AQ547: an alias's or a distinct type's length is worked out before the module's functions are signed and its
    // enums and exports are judged, and a function or an instance its run asks for is made then: none of them is
    // signed again, its parameters declared twice, and none judged beside its generic.
    const program_case_t PROGRAMS[] = {
        _one("an inline function in an alias's length (AQ547)", "twice :: function(f function(int) int) int {\n    return f(f(1))\n}\n\nrow :: [twice(function(x int) int { return x + 1 })]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             ""),
        _one("a generic function's instance in an alias's length (AQ547)", "same :: function[T](held T) T {\n    return held\n}\n\nrow :: [same(3)]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             ""),
        _one("one named as a value in it (AQ547)", "same :: function[T](held T) T {\n    return held\n}\n\ntwice :: function(f function(int) int) int {\n    return f(f(1))\n}\n\nrow :: [twice(same[int])]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             ""),
        _one("a generic function given an inline one (AQ547)", "apply :: function[T](f function(T) T, first T) T {\n    return f(f(first))\n}\n\nrow :: [apply(function(x int) int { return x + 1 }, 1)]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             ""),
        _one("a generic type's method (AQ547)", "pair[T] :: struct { held T }\n\npair[T].count :: function(more int) int {\n    return 3 + more\n}\n\nrow :: [pair[int]{}.count(1)]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             ""),
        _one("a distinct type's length (AQ547)", "way :: distinct [twice(function(x int) int { return x + 1 })]int\n\ntwice :: function(f function(int) int) int {\n    return f(f(1))\n}\n\nmain :: function() int {\n    held := way{}\n    return if held == way{} then 3 else 4\n}\n",
             ""),
        _one("a function in no place of its own, reached by the length's run (AQ547)", "row :: [count(1)]int\n\ncount :: function(more int) int {\n    inner :: function(x int) int {\n        return x\n    }\n    return inner(2) + more\n}\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             "E0212 main.pyco:4 `inner`\n"),
        _one("a function's name for a length, given its type (AQ547)", "same :: function[T](held T) T {\n    return held\n}\n\nrow :: [same[int]]int\n\nmain :: function() int {\n    return same(1)\n}\n",
             "E0913 main.pyco:5 `same[int]`\n"),
        _one("a generic enum's repeated value, at its generic alone (AQ547)", "code[T] :: enum { first = 1, second = 1 }\n\nrow :: [value(code[int].first)]int\n\nvalue :: function(given code[int]) int {\n    return 3\n}\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             "E0703 main.pyco:1 `1`\n  label main.pyco:1 `first` this case has the value first\n"),
        _one("a private type an exported generic returns, at its generic alone (AQ547)", "hidden :: struct { n int }\n\nexport seen :: function[T](given T) hidden {\n    return hidden{ .n = 3 }\n}\n\nrow :: [seen(1).n]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             "E1709 main.pyco:3 `hidden`\n"),
        _one("a private type in an exported generic's field, at its generic alone (AQ547)", "hidden :: struct { n int }\n\nexport box[T] :: struct { held T, inside hidden }\n\nrow :: [box[int]{ .inside = hidden{ .n = 4 } }.inside.n]int\n\nmain :: function() int {\n    held := row{}\n    return held.length()\n}\n",
             "E1709 main.pyco:3 `hidden`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instance_asks_for_its_arguments_layout_by_need(test::context_t *context)
{
    // AQ549 (06, 14): a generic type's argument is no value of its own, so an instance needs its argument's layout only
    // where it holds one by value: a type may stand in an instance its own length reads, as in that instance written
    // out, and a cycle through what the instance holds is one still. The same of a case the instance is written before
    // (AQ575), whose brackets hold types and no values.
    const program_case_t PROGRAMS[] = {
        _one("an instance held apart, in the length its argument stands in (AQ549)", "box[T] :: struct { row []T, n int = 3 }\n\ngrid :: struct { cells [box[grid]{}.n]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("an array of instances there, no value of one made (AQ549)", "box[T] :: struct { held T }\n\ngrid :: struct { cells [[]box[grid]{}.length() + 3]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("the same, by a default the length reads (AQ549)", "box[T] :: struct { held T }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = []box[grid]{}.length() + 3 }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("the same, through an alias (AQ549)", "box[T] :: struct { row []T, n int = 3 }\n\ngrids :: box[grid]\n\ngrid :: struct { cells [grids{}.n]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("an instance at an enum, in a value of its cases (AQ549)", "box[T] :: struct { row []T, n int = 3 }\n\nway :: enum { low = box[way]{}.n, high = 9 }\n\nmain :: function() int {\n    return int(way.low)\n}\n",
             ""),
        _one("a case of an instance at the struct whose length reads it (AQ549)", "kind[T] :: enum { low = 3, high = 4 }\n\ngrid :: struct { cells [int(kind[grid].low)]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a case of an instance whose argument holds an instance apart (AQ575)", "box[T] :: struct { held T, n int = 3 }\n\nrow[T] :: struct { items []T, n int = 3 }\n\nstate[T] :: enum { ready, some(held T) }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = (if state[row[box[grid]]].ready == state[row[box[grid]]].ready then 2 else 3) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n", ""),
        _one("the same at an array and a map (AQ575)", "box[T] :: struct { held T, n int = 3 }\n\nstate[T] :: enum { ready, some(held T) }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = (if state[[]box[grid]].ready is .ready && state[[string: box[grid]]].ready is .ready then 2 else 3) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n", ""),
        _one("the same at a fixed array, an optional and a result (AQ575)", "box[T] :: struct { held T, n int = 3 }\n\nrow[T] :: struct { items []T, n int = 3 }\n\nstate[T] :: enum { ready, some(held T) }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = (if state[[2]row[box[grid]]].ready is .ready && state[?row[box[grid]]].ready is .ready && state[int or row[box[grid]]].ready is .ready then 2 else 3) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n", ""),
        _one("the same with a payload, and an instance of the enum in itself (AQ575)", "box[T] :: struct { held T, n int = 3 }\n\nrow[T] :: struct { items []T, n int = 3 }\n\nstate[T] :: enum { ready, some(held T) }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = (if state[state[row[box[grid]]]].some(state[row[box[grid]]].ready) is .ready then 2 else 3) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n", ""),
        _one("a case of an instance that holds it by value, a cycle still (AQ575)", "box[T] :: struct { held T, n int = 3 }\n\nrow[T] :: struct { items []T, n int = 3 }\n\nstate[T] :: enum { ready, some(held T) }\n\ngrid :: struct { cells [step{}.n]int }\n\nstep :: struct { n int = (if state[box[grid]].ready is .ready then 2 else 3) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n", "E0210 main.pyco:7 `cells`\n  label main.pyco:9 `n` in the cycle\n"),
        _one("an optional in an instance's length, its value's size owed as everywhere (AQ578)", "outer :: struct { cells [held{}.n + 1]int }\n\nrow[T] :: struct { n int = 2, cells [[]box[?inner]{}.length() + 3]int }\n\ninner :: struct { cells [box[outer]{}.n]int }\n\nheld :: row[int]\n\nbox[T] :: struct { given T, n int = 4 }\n\nmain :: function() int {\n    return outer{}.cells.length() + inner{}.cells.length()\n}\n",
             ""),
        _one("the same in an instance's default (AQ578)", "outer :: struct { cells [held{}.n + 1]int }\n\nrow[T] :: struct { n int = []box[?inner]{}.length() + 2 }\n\ninner :: struct { cells [box[outer]{}.n]int }\n\nheld :: row[int]\n\nbox[T] :: struct { given T, n int = 4 }\n\nmain :: function() int {\n    return outer{}.cells.length() + inner{}.cells.length()\n}\n",
             ""),
        _one("an instance that holds it, a cycle still (AQ549)", "box[T] :: struct { held T, n int = 3 }\n\ngrid :: struct { cells [box[grid]{}.n]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             "E0210 main.pyco:1 `held`\n  label main.pyco:3 `cells` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instance_in_error_ends_as_what_it_is_written_from(test::context_t *context)
{
    // An instance of a generic in a cycle, met before the cycle is reported or after it. One made after it takes its
    // field's marks whole, a field in error by its default alone still typed, so a run past a limit that only names the
    // instance's type is said (AQ579). A call of a function's instance already in error is quiet in error, as a plain
    // function's is: gone on with, its run was built from that instance and broke (AQ577), which the model says
    // whatever is reported beside it.
    const program_case_t PROGRAMS[] = {
        _one("a run that names an instance's type, its default in a cycle (AQ579)", "row[T] :: struct { m int = count() }\n\ncount :: function() int {\n    return [row[int]{}].length()\n}\n\nagain :: function(given int) int {\n    return again([]row[string]{}.length())\n}\n\nN :: again(1)\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `m`\n  label main.pyco:3 `count` in the cycle\nE9903 main.pyco:11 `again(1)`\n"),
        _one("the same written out (AQ579)", "row :: struct { m int = count() }\n\nother :: struct { m int = count() }\n\ncount :: function() int {\n    return [row{}].length()\n}\n\nagain :: function(given int) int {\n    return again([]other{}.length())\n}\n\nN :: again(1)\n\nmain :: function() int {\n    return N\n}\n",
             "E0210 main.pyco:1 `m`\n  label main.pyco:5 `count` in the cycle\nE9903 main.pyco:13 `again(1)`\n"),
        _one("a call of an instance in a reported cycle (AQ577)", "fb :: function[T: defaulted](given T) int {\n    return [given].length()\n}\n\nc2 :: function() int {\n    return fb[s3](fa[s3]())\n}\n\ngc[T] :: struct { inner ga[T] }\n\ns3 :: struct { n int = c2(), f []gb[?s3] }\n\nfa :: function[T: defaulted]() T {\n    return T{}\n}\n\ngb[T] :: struct { row []T }\n\ns2 :: struct { n int = fb[s3](fa[s3]()), f ea[s3] }\n\nea[T] :: enum { none_of }\n\nga[T] :: struct { held T }\n\nmain :: function() int {\n    return [gc[[]s3]{}].length() + s2{}.n\n}\n",
             "E0210 main.pyco:11 `n`\n  label main.pyco:5 `c2` in the cycle\n  label main.pyco:13 `fa` in the cycle\n"),
        _one("the same written out (AQ577)", "fb :: function(given s3) int {\n    return [given].length()\n}\n\nc2 :: function() int {\n    return fb(fa())\n}\n\ngc :: struct { inner ga }\n\ns3 :: struct { n int = c2(), f []gb }\n\nfa :: function() s3 {\n    return s3{}\n}\n\ngb :: struct { row []?s3 }\n\ns2 :: struct { n int = fb(fa()), f ea }\n\nea :: enum { none_of }\n\nga :: struct { held []s3 }\n\nmain :: function() int {\n    return [gc{}].length() + s2{}.n\n}\n",
             "E0210 main.pyco:11 `n`\n  label main.pyco:5 `c2` in the cycle\n  label main.pyco:13 `fa` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void what_a_length_asks_of_a_type_is_by_need(test::context_t *context)
{
    // AQ551 to AQ560 (06, 09, 14): before the records are laid out a type is asked for what a length reads of it and no
    // more. A written optional asks nothing of its value, and is held to its limits once they are; an instance is only
    // named, its members typed by whoever reads them; a cycle through a layout is E0210 though it names no value, and
    // one among an instance's copies is reported once; and each report is the user's, whichever instance's check met
    // it first.
    const program_case_t PROGRAMS[] = {
        _one("an optional of a type declared later, an instance's argument in a length (AQ551)", "holds[T] :: struct { inner box[T], n int = 3 }\n\ngrid :: struct { cells [holds[?item]{}.n]int }\n\nbox[T] :: struct { held T }\n\nitem :: struct { n int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("an array of optionals of the struct its length stands in (AQ551)", "grid :: struct { cells [N]int }\n\nN :: []?grid{}.length() + 3\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("the same, held apart in an instance (AQ551)", "grid :: struct { cells [N]int }\n\nN :: if ?rows[?grid]{} == none then 2 else 3\n\nrows[T] :: struct { all []T }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a fixed array past 2^31 bytes in an array, a field's (AQ552)", "half :: struct { cells [300000000]int }\n\nholder :: struct { rows [][2]half }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\n"),
        _one("the same in an alias", "half :: struct { cells [300000000]int }\n\npairs :: [][2]half\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\n"),
        _one("the same in a constant that folds", "half :: struct { cells [300000000]int }\n\nN :: [][2]half{}.length()\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\n"),
        _one("the same in a constant that runs", "half :: struct { cells [300000000]int }\n\nN :: count([][2]half{})\n\ncount :: function(rows [][2]half) int {\n    return rows.length()\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\nE9915 main.pyco:5 `[2]half`\n"),
        _one("the same as an instance's argument, reported at the instance alone", "box[T] :: struct { held T }\n\nholder :: struct { rows []box[[2]half] }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `box[[2]half]`\n  note the instance `box[[2]half]` reaches 2^31 bytes\n"),
        _one("a map of one inside another instance's argument", "rows[T] :: struct { all []T }\n\nholder :: struct { inside rows[[int: [2]half]] }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\n"),
        _one("a field of an instance past it at its argument alone", "twice[T] :: struct { all [][2]T }\n\nsmall :: struct { inside twice[int] }\n\nholder :: struct { inside twice[half] }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:5 `twice[half]`\n  note in its instance `twice[half]`, `[2]half` reaches 2^31 bytes\n"),
        _one("a length that asks for the layout it stands in (AQ553)", "grid :: struct { cells [(if ?grid{} == none then 2 else 3)]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("the same through an instance that holds it", "grid :: struct { cells [(if ?box[grid]{} == none then 2 else 3)]int }\n\nbox[T] :: struct { inside held[T] }\n\nheld[T] :: struct { value T }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("the same through an alias of an array", "row :: [(if ?box{} == none then 2 else 3)]int\n\nbox :: struct { inside row }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `row`\n  label main.pyco:3 `inside` in the cycle\n"),
        _one("the same through two structs, one in an optional", "grid :: struct { cells [(if ?outer{} == none then 2 else 3)]int }\n\nmiddle :: struct { held grid }\n\nouter :: struct { inside ?middle }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("a layout that holds it apart, no cycle", "grid :: struct { cells [(if ?rows{} == none then 2 else 3)]int }\n\nrows :: struct { all []grid }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a cycle through an instance's layout, none at its generic (AQ554)", "box[T] :: struct { cells [(if ?box[int]{} == none then 2 else 3)]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("the same, met by two instances, once", "box[T] :: struct { cells [box[int]{}.n]int, n int = 3 }\n\nmain :: function() int {\n    return box[int]{}.cells.length() + box[bool]{}.cells.length()\n}\n",
             "E0210 main.pyco:1 `cells`\n"),
        _one("a cycle the generic has too, once", "box[T] :: struct { n int = box[int]{}.n }\n\nmain :: function() int {\n    return box[int]{}.n + box[bool]{}.n\n}\n",
             "E0210 main.pyco:1 `n`\n"),
        _one("two such cycles, one of a struct, one of an instance", "grid :: struct { cells [(if ?grid{} == none then 2 else 3)]int }\n\nbox[T] :: struct { cells [(if ?box[int]{} == none then 2 else 3)]int }\n\nmain :: function() int {\n    return grid{}.cells.length() + box[bool]{}.cells.length()\n}\n",
             "E0210 main.pyco:1 `cells`\nE0210 main.pyco:3 `cells`\n"),
        _one("an alias of an instance whose length stands further down (AQ555, AQ558)", "row :: box[size]\n\nstep :: struct { n int = 3 }\n\nbox[T] :: struct { n int, cells [step{}.n]int }\n\nsize :: struct { n int }\n\nmain :: function() int {\n    return row{}.cells.length()\n}\n",
             ""),
        _one("an alias of one that names it back, no alias cycle (AQ555)", "row :: outer[int]\n\nbox[T] :: struct { all []T, back []row }\n\nouter[T] :: struct { inner box[T], n int = 3 }\n\nmain :: function() int {\n    return row{}.n\n}\n",
             ""),
        _one("a length's cycle through an alias of an instance", "row :: outer[int]\n\nbox[T] :: struct { cells [step{}.n]int }\n\nouter[T] :: struct { inner box[T] }\n\nstep :: struct { held row, n int = 3 }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:3 `cells`\n  label main.pyco:5 `inner` in the cycle\n  label main.pyco:7 `held` in the cycle\n"),
        _one("the same, written out", "row :: outer_int\n\nbox_int :: struct { cells [step{}.n]int }\n\nouter_int :: struct { inner box_int }\n\nstep :: struct { held row, n int = 3 }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:3 `cells`\n  label main.pyco:5 `inner` in the cycle\n  label main.pyco:7 `held` in the cycle\n"),
        _one("a cycle met first inside an instance another's check needed (AQ556)", "grid :: struct { cells [made[first]().n]int }\n\nfirst :: struct { n int = made[second]().n }\n\nsecond :: struct { n int = second{}.n }\n\nmade :: function[T: defaulted]() T {\n    return T{}\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:5 `n`\n"),
        _one("an optional's `none` compared in an instance's body, its record declared later (AQ557)", "grid :: struct { cells [empty[item]()]int }\n\nempty :: function[T: defaulted]() int {\n    return if ?T{} == none then 2 else 3\n}\n\nitem :: struct { n int, more note }\n\nnote :: struct { at float }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a method's length read of an instance's own fields, declared after it (AQ557)", "grid :: struct { cells [table[step]{}.many()]int }\n\ntable[T] :: struct { m int = 3, held []T }\n\ntable[T].many :: function() int {\n    return this.m\n}\n\nstep :: struct { n int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a field read of what an instance's body made", "grid :: struct { cells [made[item]().more.n]int }\n\nmade :: function[T: defaulted]() T {\n    return T{}\n}\n\nitem :: struct { more note }\n\nnote :: struct { n int = 3 }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             ""),
        _one("a default given a type whose length it is in, the cycle alone (AQ559)", "record :: struct { n [record{}.n.length()]int = [1] }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `n`\n  label main.pyco:1 `record{}.n.length()` in the cycle\n"),
        _one("the same through a constant", "N :: record{}.n.length()\n\nrecord :: struct { n [N]int = [1] }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `N`\n  label main.pyco:3 `n` in the cycle\n"),
        _one("a length read from another field's default, the default sound", "record :: struct { n [record{}.m]int = [1], m int = 1 }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `n`\n"),
        _one("a field in error by its default, its struct's array still a value (AQ560)", "one :: struct { n int = two{}.n }\n\ntwo :: struct { n int = one{}.n }\n\ndeep :: function() int {\n    return deep()\n}\n\nlast :: struct { n int = count([]one{}) }\n\ncount :: function(given []one) int {\n    return deep()\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `n`\n  label main.pyco:3 `n` in the cycle\nE9903 main.pyco:9 `count([]one{})`\n"),
        _one("a case that names another of its generic's, of an instance", "level[T] :: enum { low = int(level[int].high) + 1, high = 4 }\n\nmain :: function() int {\n    return int(level[int].low)\n}\n",
             ""),
        _one("a case that names itself so", "level[T] :: enum { low = int(level[int].low), high = 4 }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0210 main.pyco:1 `low`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_type_past_its_limits_is_reported_once(test::context_t *context)
{
    // AQ564, AQ569 (06, 09, 14): a type past 64 levels (E9918) or 2^31 bytes (E9915) is reported where it stands, once:
    // a type made of it, a name of it, and a struct that holds it say nothing of their own.
    const program_case_t PROGRAMS[] = {
        _one("results each of the one before twice, the first past 64 levels alone (AQ564)", "fault :: struct { code int }\n\nr0 :: ???????????????????????????????int or fault\n\nr1 :: r0 or r0\n\nr2 :: r1 or r1\n\nr3 :: r2 or r2\n\ntake :: function(given r3) (r3, r2) or fault {\n    fail fault{}\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:5 `r0 or r0`\n"),
        _one("aliases of optionals, past it the same", "a :: ???????????????????????????????int\n\nb :: ?a\n\nc :: ?b\n\nd :: ?c\n\ne :: []d\n\nf :: [2]d\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:5 `?b`\n"),
        _one("the levels a record's, whose fields alone count them", "record :: struct { held ???????????????????????????????int }\n\na :: ?record\n\nb :: ?a\n\nc :: [2]b\n\nd :: []c\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:3 `?record`\n"),
        _one("written in one type", "a :: ?????????????????????????????????int\n\nb :: []a\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:1 `?????????????????????????????????int`\n"),
        _one("a parameter's, a result's and a local's", "a :: ????????????????????????????????int\n\ntake :: function(given ?a) ?a {\n    held := ?a{}\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:3 `?a`\nE9918 main.pyco:3 `?a`\nE9918 main.pyco:4 `?a`\n"),
        _one("a field's, at its struct alone", "record :: struct { held ???????????????????????????????int }\n\nmiddle :: struct { held ?record, more ??record }\n\nouter :: struct { held middle }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:3 `middle`\n"),
        _one("a size past 2^31 bytes, what holds it reported at none", "half :: struct { cells [300000000]int }\n\na :: [2]half\n\nb :: [2]a\n\nc :: ?b\n\nd :: a or half\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `[2]half`\n"),
        _one("an optional in a generic, past it at the argument that makes it so", "box[T] :: struct { held ?T }\n\na :: ???????????????????????????????int\n\nholder :: struct { held box[a] }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:5 `box[a]`\n  note the instance `box[???????????????????????????????int]` nests more than 64 deep\n"),
        _one("the same, held by the struct that asks for it and by another, at the instance alone (AQ569)", "box[T] :: struct { held ?T }\n\na :: ???????????????????????????????int\n\nholder :: struct { n int, held box[a] }\n\nouter :: struct { held ?holder }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:5 `box[a]`\n  note the instance `box[???????????????????????????????int]` nests more than 64 deep\n"),
        _one("an alias past it that a struct holds, at the alias alone (AQ569)", "a :: ?????????????????????????????????int\n\nholder :: struct { held a }\n\nrecord :: struct { held ???????????????????????????????int }\n\nb :: ?record\n\nother :: struct { held b }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:1 `?????????????????????????????????int`\nE9918 main.pyco:7 `?record`\n"),
        _one("a distinct type past it, the same (AQ569)", "a :: distinct ?????????????????????????????????int\n\nholder :: struct { held a }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:1 `?????????????????????????????????int`\n"),
        _one("an alias within it that a struct takes past it, at the struct (AQ569)", "a :: ????????????????????????????????int\n\nholder :: struct { held a }\n\nouter :: struct { held holder }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9918 main.pyco:3 `holder`\n"),
        _one("the same, the later one's record held by the earlier one's", "box[T] :: struct { n int, held T }\n\nfirst :: struct { held second, other box[[2]half] }\n\nsecond :: struct { held box[[3]half] }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:3 `box[[2]half]`\n  note the instance `box[[2]half]` reaches 2^31 bytes\nE9915 main.pyco:5 `box[[3]half]`\n  note the instance `box[[3]half]` reaches 2^31 bytes\n"),
        _one("instances past a limit, the later made first, by a run, and `[2]half` inside the earlier (AQ552)",
             "box[T] :: struct { n int = 3, held T }\n\nfirst :: struct { cells [size()]int }\n\nnear :: box[[2]half]\n\nsize :: function() int {\n    return second{}.n\n}\n\nsecond :: struct { n int = 3, held box[[3]half] }\n\nhalf :: struct { cells [300000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:5 `box[[2]half]`\n  note the instance `box[[2]half]` reaches 2^31 bytes\nE9915 main.pyco:11 `box[[3]half]`\n  note the instance `box[[3]half]` reaches 2^31 bytes\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_field_in_error_by_its_default_keeps_its_type(test::context_t *context)
{
    // AQ584 (06): a field whose default alone is in error was taken as one with no type wherever its default had been
    // judged by then, so its record had no size and its reads no type. Each says the same with nothing asking for the
    // default early and with a length asking for it.
    const program_case_t PROGRAMS[] = {
        _one("its record past 2^31 bytes", "pair :: struct { k int = missing, more [1200000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:1 `pair`\nE0202 main.pyco:1 `missing`\n"),
        _one("the same, a length asking for the default (AQ584)", "pair :: struct { k int = missing, more [1200000000]int }\n\ngrid :: struct { cells [pair{}.k]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:1 `pair`\nE0202 main.pyco:1 `missing`\n"),
        _one("its holder past them (AQ584)", "pair :: struct { k int = missing, more [100]int }\n\ngrid :: struct { cells [pair{}.k]int }\n\nholder :: struct { held pair, big [1200000000]int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0202 main.pyco:1 `missing`\nE9915 main.pyco:5 `holder`\n"),
        _one("its holder past them, what it holds declared after (AQ584)", "holder :: struct { k int = 1, held rest = missing, big [1200000000]int }\n\ngrid :: struct { cells [holder{}.k]int }\n\nrest :: struct { n int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:1 `holder`\nE0202 main.pyco:1 `missing`\n"),
        _one("the same through an instance (AQ584)", "holder :: struct { held box[int], big [1200000000]int }\n\nbox[T] :: struct { k int = 1, more T, held rest = missing }\n\ngrid :: struct { cells [box[int]{}.k]int }\n\nrest :: struct { n int }\n\nmain :: function() int {\n    return 1\n}\n",
             "E9915 main.pyco:1 `holder`\nE0202 main.pyco:3 `missing`\n"),
        _one("its read of another type (AQ584)", "pair :: struct { k int = missing }\n\ngrid :: struct { cells [pair{}.k]int }\n\ntaken :: function(given pair) string {\n    return given.k\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0202 main.pyco:1 `missing`\nE0316 main.pyco:6 `given.k`\n"),
        _one("in a record that holds itself, its defaults quiet", "pair :: struct { k int = missing, held rest }\n\nrest :: struct { back ?pair, n int = pair{}.k }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0603 main.pyco:1 `rest`\n  label main.pyco:3 `?pair` in the cycle\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instance_laid_out_early_counts_in_its_holder(test::context_t *context)
{
    // AQ582 (06, 14): a length's run is checked before the records are laid out, and an instance its body names in an
    // optional is laid out then. Its layout stayed in the array containment replaces, so a record holding it had none
    // and was past 2^31 bytes with nothing reported. One laid out as none then, 66 records down, is laid out again.
    static char chain[4096];
    size_t at = static_cast<size_t>(snprintf(chain, sizeof chain, "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    return []?r71{}.length() + 3\n}\n\nbox[T] :: struct { rows [3]T }\n\nholder :: struct { b box[r4], big [1200000000]int }\n\n"
                                                              "main :: function() int {\n    return grid{}.cells.length()\n}\n\nr1 :: struct { held int }\n\nr6 :: struct { held box[r4] }\n"));
    for (uint32_t record = 2; record <= 71 && at < sizeof chain; record++)
    {
        if (record != 5 && record != 6)
        {
            at += static_cast<size_t>(snprintf(chain + at, sizeof chain - at, "\nr%u :: struct { held r%u }\n", record, record - 1));
        }
    }
    const program_case_t PROGRAMS[] = {
        _one("a holder past 2^31 bytes with it (AQ582)", "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    return []?box[int]{}.length() + 3\n}\n\nbox[T] :: struct { rows [3]T }\n\nholder :: struct { b box[int], big [1200000000]int }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             "E9915 main.pyco:9 `holder`\n"),
        _one("the same in an enum's payload (AQ582)", "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    return []?box[int]{}.length() + 3\n}\n\nbox[T] :: struct { rows [3]T }\n\nholder :: enum { none_of, some(b box[int], big [1200000000]int) }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             "E9915 main.pyco:9 `holder`\n"),
        _one("the instance past them itself, said once", "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    return []?box[int]{}.length() + 3\n}\n\nbox[T] :: struct { big [700000000]T }\n\nholder :: struct { b box[int] }\n\nmain :: function() int {\n    return grid{}.cells.length()\n}\n",
             "E9915 main.pyco:4 `box[int]`\n  note the instance `box[int]` reaches 2^31 bytes\n"),
        _one("laid out as none for a record met too deep, then again (AQ582)", chain, "E9915 main.pyco:9 `holder`\nE9918 main.pyco:139 `r64`\n"),
        _one("a holder within them", "grid :: struct { cells [size()]int }\n\nsize :: function() int {\n    return []?box[int]{}.length() + 3\n}\n\nbox[T] :: struct { rows [3]T }\n\nholder :: struct { b box[int], n int }\n\nmain :: function() int {\n    return grid{}.cells.length() + holder{}.b.rows[0]\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_length_in_a_generic_names_no_type_parameter(test::context_t *context)
{
    // AQ542 (14, 006/04 U5): a length without a call was folded where it stands, and one a type parameter leaves open
    // came back with no value and nothing reported, so the compile ended faulted.
    const program_case_t PROGRAMS[] = {
        _one("an instance's default at the parameter (AQ542)", "grid[T: defaulted] :: struct { cells [pair[T]{}.n]int }\n\npair[T] :: struct { first T, n int = 3 }\n\nmain :: function() int {\n    return grid[int]{}.cells.length()\n}\n",
             "E0209 main.pyco:1 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in a generic nothing asks for (AQ542)", "grid[T: defaulted] :: struct { cells [pair[T]{}.n]int }\n\npair[T] :: struct { first T, n int = 3 }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:1 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in a function's body (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ncells :: function[T: defaulted](given T) int {\n    made := [pair[T]{}.n]int{}\n    return made.length()\n}\n\nmain :: function() int {\n    return cells(1)\n}\n",
             "E0209 main.pyco:4 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("no field of the parameter's type, so one value for all (AQ542)", "pair[T] :: struct { n int = 3, m int }\n\ngrid[T] :: struct { cells [pair[T]{}.n]int }\n\nmain :: function() int {\n    return grid[int]{}.cells.length()\n}\n",
             "E0209 main.pyco:3 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("a literal's own value (AQ542)", "pair[T] :: struct { n int = 3, m int }\n\ngrid[T] :: struct { cells [pair[T]{ .n = 4 }.n]int }\n\nmain :: function() int {\n    return grid[int]{}.cells.length()\n}\n",
             "E0209 main.pyco:3 `pair[T]{ .n = 4 }.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("a case of an enum's instance at the parameter (AQ542)",
             "way[T] :: enum { none_of, some(held T) }\n\ngrid[T: defaulted] :: struct { cells [way[T].none_of]int, n int }\n\nmain :: function() int {\n    return grid[int]{}.n\n}\n",
             "E0209 main.pyco:3 `way[T].none_of`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("a limit of the parameter (AQ542)", "grid[T: integer] :: struct { cells [T.MAXIMUM]int }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:1 `T.MAXIMUM`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in a function's signature (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\nmany :: function[T: defaulted](given [pair[T]{}.n]int) int {\n    return given.length()\n}\n\nmain :: function() int {\n    return many[int]([1, 2, 3])\n}\n",
             "E0209 main.pyco:3 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in a default's expression, once (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ngrid[T: defaulted] :: struct { count int = [pair[T]{}.n]int{}.length() }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:3 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in a constant's, once (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\nmany :: function[T: defaulted](given T) int {\n    COUNT :: [pair[T]{}.n]int{}.length()\n    return COUNT\n}\n\nmain :: function() int {\n    return many(1)\n}\n",
             "E0209 main.pyco:4 `pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("in another length's, once (AQ542)", "pair[T] :: struct { first T, cells [2]int }\n\ngrid[T: defaulted] :: struct { cells [[pair[T]{}.cells[0]]int{}.length()]int }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:3 `pair[T]{}.cells[0]`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("two lengths, each its first parameter (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ngrid[T: defaulted, S: defaulted] :: struct { cells [pair[T]{}.n + pair[S]{}.n]int, more [pair[S]{}.n]T }\n\nmain :: function() int {\n    return grid[int, string]{}.cells.length()\n}\n",
             "E0209 main.pyco:3 `pair[T]{}.n + pair[S]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\nE0209 main.pyco:3 `pair[S]{}.n`\n  note it names the type parameter `S`, so its value would differ by instance: a length in a generic names none\n"),
        _one("behind an optional, an array and a fixed array (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ngrid[T: defaulted] :: struct { cells [pair[?T]{}.n]int, more [pair[[]T]{}.n]int, rest [pair[[2]T]{}.n]int }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:3 `pair[?T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\nE0209 main.pyco:3 `pair[[]T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\nE0209 main.pyco:3 `pair[[2]T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a length in a generic names none\n"),
        _one("a default naming it after a length that names none (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ngrid[T: defaulted] :: struct { count int = [2]int{}.length() + pair[T]{}.n }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0209 main.pyco:3 `[2]int{}.length() + pair[T]{}.n`\n  note it names the type parameter `T`, so its value would differ by instance: a default in a generic names none\n"),
        _one("an argument that names none, in a generic (AQ542)", "pair[T] :: struct { first T, n int = 3 }\n\ngrid[T] :: struct { cells [pair[int]{}.n]T, more [pair[string]{}.n + 1]T }\n\nmain :: function() int {\n    return grid[int]{}.cells.length() + grid[string]{}.more.length()\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// `name` nested `levels` times around `int`: `box[box[int]]` for 2.
static void _nested(char *text, size_t size, const char *name, uint32_t levels)
{
    size_t at = 0;
    for (uint32_t level = 0; level < levels && at < size; level++)
    {
        at += static_cast<size_t>(snprintf(text + at, size - at, "%s[", name));
    }
    at += static_cast<size_t>(snprintf(text + at, size - at, "int"));
    for (uint32_t level = 0; level < levels && at < size; level++)
    {
        at += static_cast<size_t>(snprintf(text + at, size - at, "]"));
    }
}

void an_instance_is_judged_where_it_is_asked_for(test::context_t *context)
{
    // AQ468 (R4, AQ453): an instance's depth and size are its own, judged where it is asked for, E9918 past 64 levels
    // and E9915 at 2^31 bytes, whether a record holds it or a body, a signature or a type argument names it alone, or
    // a constant a type needs made it before the records were laid out. Each beside its edge that compiles.
    static char deep[1024];
    static char deeper[1024];
    static char wide[1024];
    static char wider[1024];
    _nested(deep, sizeof deep, "box", 64);
    _nested(deeper, sizeof deeper, "box", 65);
    _nested(wide, sizeof wide, "quad", 14);
    _nested(wider, sizeof wider, "quad", 15);
    const char *BOX = "box[T] :: struct { held T, size int = 1 }\n\n";
    const char *QUAD = "quad[T] :: struct { a T, b T, c T, d T }\n\n";
    static char texts[8][4096];
    static char listings[8][4096];
    char note_deep[1200];
    char note_wide[1200];
    snprintf(note_deep, sizeof note_deep, "  note the instance `%s` nests more than 64 deep\n", deeper);
    snprintf(note_wide, sizeof note_wide, "  note the instance `%s` reaches 2^31 bytes\n", wider);
    snprintf(texts[0], sizeof texts[0], "%smain :: function() int {\n    held := %s{}\n    return held.size\n}\n", BOX, deep);
    snprintf(listings[0], sizeof listings[0], "%s", "");
    snprintf(texts[1], sizeof texts[1], "%smain :: function() int {\n    held := %s{}\n    return held.size\n}\n", BOX, deeper);
    snprintf(listings[1], sizeof listings[1], "E9918 main.pyco:4 `%s`\n%s", deeper, note_deep);
    snprintf(texts[2], sizeof texts[2], "%sexport unused :: function() int {\n    _held := %s{}\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", QUAD, wide);
    snprintf(listings[2], sizeof listings[2], "%s", "");
    snprintf(texts[3], sizeof texts[3], "%sexport unused :: function() int {\n    _held := %s{}\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", QUAD, wider);
    snprintf(listings[3], sizeof listings[3], "E9915 main.pyco:4 `%s`\n%s", wider, note_wide);
    snprintf(texts[4], sizeof texts[4], "%stake :: function(item %s) int {\n    return item.size\n}\n\nmain :: function() int {\n    return 0\n}\n", BOX, deeper);
    snprintf(listings[4], sizeof listings[4], "E9918 main.pyco:3 `%s`\n%s", deeper, note_deep);
    snprintf(texts[5], sizeof texts[5], "%sidentity :: function[T](value T) T {\n    return value\n}\n\nmain :: function() int {\n    return identity[%s](%s{}).size\n}\n", BOX, deeper, deeper);
    snprintf(listings[5], sizeof listings[5], "E9918 main.pyco:8 `%s`\n%s", deeper, note_deep);
    snprintf(texts[6], sizeof texts[6], "%sholder :: struct { cells [N]int }\n\nN :: %s{}.size\n\nmain :: function() int {\n    return holder{}.cells.length()\n}\n", BOX, deeper);
    snprintf(listings[6], sizeof listings[6], "E9918 main.pyco:5 `%s`\n%s", deeper, note_deep);
    snprintf(texts[7], sizeof texts[7], "%smade :: function() []%s {\n    return []%s{}\n}\n\nmain :: function() int {\n    return made().length()\n}\n", BOX, deeper, deeper);
    snprintf(listings[7], sizeof listings[7], "E9918 main.pyco:3 `%s`\n%s", deeper, note_deep);
    const program_case_t PROGRAMS[] = {
        _one("64 deep in a body", texts[0], listings[0]),
        _one("65 deep in a body", texts[1], listings[1]),
        _one("under 2^31 bytes in a body", texts[2], listings[2]),
        _one("at 2^31 bytes in a body", texts[3], listings[3]),
        _one("65 deep as a parameter's type", texts[4], listings[4]),
        _one("65 deep as a type argument", texts[5], listings[5]),
        _one("65 deep in a constant a type needs", texts[6], listings[6]),
        _one("65 deep as an element", texts[7], listings[7]),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_generic_enums_case_is_a_constant(test::context_t *context)
{
    // AQ520: a generic type's instance alone on the right is an alias (02 R8); followed by a case, or by a case's call,
    // it is a value, so the definition is a constant, at the module level and in a body, by its name's case (E0206).
    static const program_case_t PROGRAMS[] = {
        _one("a case, with a payload and without, and one in a body",
             "outcome[T] :: enum { done(value T), failed(message string), waiting }\n\nDONE :: outcome[int].done(3)\n\nWAITING :: outcome[string].waiting\n\nmain :: function() (bool, bool) {\n"
             "    FAILED :: outcome[int].failed(\"no\")\n    STILL :: outcome[int].waiting\n    return DONE == FAILED || DONE == STILL, WAITING is .waiting\n}\n",
             ""),
        _one("an instance's case holding an instance's case",
             "maybe[T] :: enum { some(value T), nothing }\n\nBOTH :: maybe[maybe[int]].some(maybe[int].nothing)\n\nmain :: function() bool {\n    return BOTH == maybe[maybe[int]].nothing\n}\n", ""),
        _one("a generic enum of no payload", "flag[T] :: enum { on, off }\n\nOFF :: flag[int].off\n\nmain :: function() bool {\n    return OFF == flag[int].off\n}\n", ""),
        _one("a case through an alias of the instance",
             "maybe[T] :: enum { some(value T), nothing }\n\nint_maybe :: maybe[int]\n\nGONE :: int_maybe.nothing\n\nis_gone :: function(held int_maybe) bool {\n    return GONE == held\n}\n\n"
             "main :: function() (bool, bool) {\n    return is_gone(int_maybe.some(4)), is_gone(maybe[int].nothing)\n}\n",
             ""),
        {.name = "a case of a module's generic enum, by its qualified name",
         .files = {{"main.pyco", "import choice\n\nGONE :: choice.maybe[int].nothing\n\nKEPT :: choice.maybe[string].some(\"a\")\n\nkind :: choice.maybe[int]\n\nis_gone :: function(held kind) bool {\n    return GONE == held\n}\n\n"
                                  "main :: function() (bool, bool) {\n    return is_gone(kind.nothing), KEPT == choice.maybe[string].nothing\n}\n"},
                   {"choice.pyco", "export maybe[T] :: enum { some(value T), nothing }\n"}},
         .count = 2,
         .listing = ""},
        _one("a case under a type's name", "maybe[T] :: enum { some(value T), nothing }\n\ngone :: maybe[int].nothing\n\nmain :: function() bool {\n    return gone is .nothing\n}\n", "E0206 main.pyco:3 `gone`\n"),
        _one("an instance alone, an alias still", "maybe[T] :: enum { some(value T), nothing }\n\nMAYBE_INT :: maybe[int]\n\nmain :: function() bool {\n    held := MAYBE_INT.nothing\n    return held is .nothing\n}\n",
             "E0207 main.pyco:3 `MAYBE_INT`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_alias_before_its_enum_has_its_cases(test::context_t *context)
{
    // AQ521: an alias's type depended on its enum's cases, so one written above its enum, or in a file before it, asked
    // for the cases before the enum had a type: each was in error with nothing reported. A type names no enum's cases;
    // a length may name one, whose enum's type is then made first.
    static const program_case_t PROGRAMS[] = {
        _one("a plain enum's, with payloads",
             "kind :: plain\n\nplain :: enum { some(value int), nothing }\n\nmain :: function() (bool, bool) {\n    held := kind.nothing\n    return held is .nothing, kind.some(3) == held\n}\n", ""),
        _one("a plain enum's, of an underlying type by an alias after it",
             "kind :: level\n\nlevel :: enum small { low = 3, high = 9 }\n\nsmall :: uint8\n\nmain :: function() uint8 {\n    return uint8(kind.high)\n}\n", ""),
        _one("a generic enum's instance", "kind :: maybe[int]\n\nGONE :: kind.nothing\n\nmaybe[T] :: enum { some(value T), nothing }\n\nmain :: function() bool {\n    return GONE == maybe[int].nothing\n}\n", ""),
        _one("a generic enum's instance, of integers", "kind :: level[int]\n\nlevel[T] :: enum uint8 { low = 3, high = 9 }\n\nmain :: function() uint8 {\n    return uint8(kind.high)\n}\n", ""),
        _one("a case in error still reported once", "kind :: level\n\nlevel :: enum uint8 { low = 300 }\n\nmain :: function() uint8 {\n    return uint8(kind.low)\n}\n", "E0703 main.pyco:3 `300`\n"),
        _one("an enum whose underlying type is the alias itself", "kind :: level\n\nlevel :: enum kind { low }\n\nmain :: function() int {\n    return 0\n}\n",
             "E1601 main.pyco:1 `kind`\n  label main.pyco:3 `level` in the cycle\n"),
        _one("a length by a case of an enum after it",
             "row :: [int(level.high)]int\n\nlevel :: enum { low, mid, high }\n\nmain :: function() int {\n    return row{}.length()\n}\n", ""),
        _one("a case's value by a struct that holds its enum in an array",
             "level :: enum uint8 { low = uint8(box{}.count), high = 9 }\n\nbox :: struct { all []level, count int = 3 }\n\nmain :: function() uint8 {\n    return uint8(level.low)\n}\n", ""),
        _one("a case's value by a struct that holds its enum, a cycle still",
             "level :: enum uint8 { low = uint8(box{}.count), high = 9 }\n\nbox :: struct { one level, count int = 3 }\n\nmain :: function() uint8 {\n    return uint8(level.low)\n}\n",
             "E0210 main.pyco:1 `low`\n  label main.pyco:3 `one` in the cycle\n"),
        // A pattern reads its enum's cases, so one whose value the match's own run gives is a cycle; the alias, a type,
        // is no part of it.
        _one("a case's value by a match on it, through an alias",
             "held :: ?level\n\nX :: read(none)\n\nread :: function(value held) int {\n    if found := value {\n        return match found {\n            .low => 1\n            .high => 2\n        }\n    }\n    return 7\n}\n\n"
             "level :: enum { low = X, high }\n\nmain :: function() int {\n    return X\n}\n",
             "E0210 main.pyco:3 `X`\n  label main.pyco:5 `read` in the cycle\n  label main.pyco:15 `low` in the cycle\n"),
        {.name = "a module's enum, in a file after it",
         .files = {{"main.pyco", "import choice\n\nkind :: choice.plain\n\nmain :: function() bool {\n    return kind.some(3) == kind.nothing\n}\n"},
                   {"choice.pyco", "export plain :: enum { some(value int), nothing }\n"}},
         .count = 2,
         .listing = ""},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_payload_enums_case_has_its_value_unasked(test::context_t *context)
{
    // AQ528: a type asks for no case of its enum (AQ521), so a value made from the enum's first case, a written
    // `none`'s or a default's inside, makes that case's own value: with a payload its tag, with none a record of it.
    // Read before anything made it, the first held itself and the second ended the compile with nothing reported. The
    // enum above its use and below it, since order never matters (02); a value written on a case is reported still,
    // though nothing names it.
    static const program_case_t PROGRAMS[] = {
        _one("a generic's field, the enum above it, its first case with none",
             "kind :: enum { empty, one(x int) }\n\nholder[T] :: struct { x T, y ?kind }\n\nmake :: function(seed int) holder[int] {\n    return holder[int]{ .x = seed, .y = none }\n}\n\nmain :: function() int {\n    return make(4).x\n}\n", ""),
        _one("the same below it",
             "holder[T] :: struct { x T, y ?kind }\n\nmake :: function(seed int) holder[int] {\n    return holder[int]{ .x = seed, .y = none }\n}\n\nmain :: function() int {\n    return make(4).x\n}\n\nkind :: enum { empty, one(x int) }\n", ""),
        _one("the enum above it, its first case with one",
             "kind :: enum { one(x int), empty }\n\nholder[T] :: struct { x T, y ?kind }\n\nmake :: function(seed int) holder[int] {\n    return holder[int]{ .x = seed, .y = none }\n}\n\nmain :: function() int {\n    return make(4).x\n}\n", ""),
        _one("the same below it, with one",
             "holder[T] :: struct { x T, y ?kind }\n\nmake :: function(seed int) holder[int] {\n    return holder[int]{ .x = seed, .y = none }\n}\n\nmain :: function() int {\n    return make(4).x\n}\n\nkind :: enum { one(x int), empty }\n", ""),
        _one("a struct's default holding a result of its optional, below it, its first case with one",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r ?problem or problem, n int }\n\nproblem :: enum { bad(code int), worse }\n", ""),
        _one("a struct's default holding a result of its optional, below it, its first case with none",
             "main :: function() int {\n    made := holder{}\n    return made.n\n}\n\nholder :: struct { r ?problem or problem, n int }\n\nproblem :: enum { worse, bad(code int) }\n", ""),
        _one("a value after `=`, on a case nothing names",
             "holder[T] :: struct { x T, y ?kind }\n\nmake :: function(seed int) holder[int] {\n    return holder[int]{ .x = seed, .y = none }\n}\n\nmain :: function() int {\n    return make(4).x\n}\n\nkind :: enum { one(x int), empty = 4 }\n", "E0703 main.pyco:11 `4`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_type_argument_may_be_a_map_type(test::context_t *context)
{
    // AQ529 (14 "Type arguments"): `[int: int]` alone in a bracket fits a map literal and a map type, and the parser
    // cannot tell an index from a type argument, so after a generic's name the checker reads the type, by its shape, at
    // any depth, as `box[[int: int]]{}` was read already. An index of a value stays one, and a literal that is no
    // type's shape is E0315 whole. Through an alias its level counts in a record's depth, as written at the field.
    static const program_case_t PROGRAMS[] = {
        _one("a call's",
             "count :: function[T](_value T) int {\n    return 1\n}\n\nmain :: function() int {\n    return count[[int: int]]([1: 2])\n}\n", ""),
        _one("a function value's",
             "count :: function[T](_value T) int {\n    return 1\n}\n\napply :: function(values [int: int], measured function([int: int]) int) int {\n    return measured(values)\n}\n\nmain :: function() int {\n    return apply([1: 2], count[[int: int]])\n}\n", ""),
        _one("an enum's case's",
             "pick[T] :: enum { empty, one(held T) }\n\nmain :: function() int {\n    made := pick[[int: int]].one([1: 2])\n    return match made {\n        .empty => 0\n        .one(held) => held.length()\n    }\n}\n", ""),
        _one("a constant's call's",
             "count :: function[T](_value T) int {\n    return 1\n}\n\nN :: count[[int: [2]int]]([1: [2, 3]])\n\nmain :: function() int {\n    return N\n}\n", ""),
        _one("an alias's",
             "box[T] :: struct { size int, held T }\n\ncounts :: box[[int: int]]\n\nmain :: function() int {\n    made := counts{ .size = 1, .held = [1: 2] }\n    return made.held.length() + made.size\n}\n", ""),
        _one("`optional`'s",
             "main :: function() bool {\n    made := optional[[int: int]]{}\n    return made == none\n}\n", ""),
        _one("any depth and every form a key's or a value's type has",
             "point :: struct { x int, y int }\n\nkind :: enum { first, second }\n\nparse_error :: enum { bad, empty }\n\nnone_of :: function[T]() ?T {\n    return none\n}\n\nmain :: function() (bool, bool, bool, bool, bool, bool, bool) {\n    return none_of[[int: [int: int]]]() == none, none_of[[string: []int]]() == none, none_of[[kind: ?point]]() == none, none_of[[string: [3]int]]() == none,\n           none_of[[kind: vec3]]() == none, none_of[[parse_error: optional[[int: point]]]]() == none, none_of[[string: int or parse_error]]() == none\n}\n", ""),
        {.name = "a module's type as its value",
         .files = {{"main.pyco", "import geometry\n\nnone_of :: function[T]() ?T {\n    return none\n}\n\nmain :: function() bool {\n    return none_of[[string: geometry.point]]() == none\n}\n"},
                   {"geometry.pyco", "export point :: struct { x int, y int }\n"}},
         .count = 2,
         .listing = ""},
        _one("a value that is a type but none it may be",
             "none_of :: function[T]() ?T {\n    return none\n}\n\nmain :: function() bool {\n    return none_of[[string: function(int) int]]() == none\n}\n", "E1103 main.pyco:6 `function(int) int`\n  label main.pyco:6 `function(int) int` a function type is written only as a parameter's own type\n"),
        _one("a key that is a type but none it may be",
             "none_of :: function[T]() ?T {\n    return none\n}\n\nmain :: function() bool {\n    return none_of[[[int: int]: int]]() == none\n}\n", "E0904 main.pyco:6 `[int: int]`\n  note a container is not hashable: its hash and its comparison would cost its whole length at every lookup\n"),
        _one("a key whose name is no type's",
             "none_of :: function[T]() ?T {\n    return none\n}\n\nmain :: function() bool {\n    at := 1\n    return none_of[[at: int]]() == none\n}\n", "E0315 main.pyco:7 `at`\n"),
        _one("two entries",
             "count :: function[T](_value T) int {\n    return 1\n}\n\nmain :: function() int {\n    return count[[int: int, string: int]]([1: 2])\n}\n", "E0315 main.pyco:6 `[int: int, string: int]`\n"),
        _one("a key or a value with no type's shape",
             "count :: function[T](_value T) int {\n    return 1\n}\n\nmain :: function() int {\n    return count[[1: int]]([1: 2]) + count[[int: 2]]([1: 2])\n}\n", "E0315 main.pyco:6 `[1: int]`\nE0315 main.pyco:6 `[int: 2]`\n"),
        _one("an index of a map by a map",
             "main :: function() int {\n    values := [1: 2]\n    return values[[1: 2]]\n}\n", "E0316 main.pyco:3 `[1: 2]`\n"),
        _one("an index by a literal of types, a value still",
             "main :: function() int {\n    values := [1: 2]\n    return values[[int: int]]\n}\n", "E0607 main.pyco:3 `int`\nE0607 main.pyco:3 `int`\n"),
        _one("64 levels through an alias, the map's own one of them",
             "box[T] :: struct { size int, held T }\n\ndeep :: box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[[int: int]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]\n\nholder :: struct { one deep }\n\nmain :: function() int {\n    return holder{}.one.size\n}\n", ""),
        _one("65 levels through an alias",
             "box[T] :: struct { size int, held T }\n\ndeep :: box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[box[[int: int]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]\n\nholder :: struct { one deep }\n\nmain :: function() int {\n    return holder{}.one.size\n}\n", "E9918 main.pyco:5 `holder`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void generic_types_are_used_by_their_uses(test::context_t *context)
{
    // W0203 (05 R5): a generic type is used where an instance of it is written, its fields' uses its own, so a type
    // only an instance's fields name is used; a method nothing calls is unused, as any method.
    const program_case_t PROGRAMS[] = {
        _one("used through another generic's field", "box[T] :: struct { value T }\n\npair[T] :: struct { first box[T], second T }\n\nmain :: function() int {\n    held := pair[int]{}\n    return held.second\n}\n", ""),
        _one("unused with its method", "stack[T] :: struct { items []T }\n\nstack[T].size :: function() int {\n    return this.items.length()\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "W0203 main.pyco:1 `stack`\nW0203 main.pyco:3 `size`\n"),
        _one("a method unused", "stack[T] :: struct { items []T }\n\nstack[T].size :: function() int {\n    return this.items.length()\n}\n\nmain :: function() int {\n    return stack[int]{}.items.length()\n}\n",
             "W0203 main.pyco:3 `size`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// A chain of `count` generics, each one's body asking for the next at its own `T`, the last asking for none: the
// instance of `g<n>` is asked for `n + 1` deep.
static void _chain(char *text, size_t size, uint32_t count)
{
    uint32_t at = 0;
    for (uint32_t index = 0; index < count && at + 256 < size; index++)
    {
        if (index + 1 < count)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "g%u :: function[T](values []T) int {\n    return g%u(values)\n}\n\n", index, index + 1));
        }
        else
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "g%u :: function[T](values []T) int {\n    return values.length()\n}\n\n", index));
        }
    }
    snprintf(text + at, size - at, "main :: function() int {\n    return g0([1])\n}\n");
}

// A fan of `levels` generics, each one's body asking for the next at its `T` and at `[]T`, so level `n` has 2^n
// instances; the last asks for none.
static void _fan(char *text, size_t size, uint32_t levels)
{
    uint32_t at = 0;
    for (uint32_t index = 0; index < levels && at + 256 < size; index++)
    {
        if (index + 1 < levels)
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "f%u :: function[T](values []T) int {\n    return f%u([values]) + f%u([values.last()])\n}\n\n", index, index + 1, index + 1));
        }
        else
        {
            at += static_cast<uint32_t>(snprintf(text + at, size - at, "f%u :: function[T](values []T) int {\n    return values.length()\n}\n\n", index));
        }
    }
    snprintf(text + at, size - at, "main :: function() int {\n    return f0([1])\n}\n");
}

// A result held twice a step, its text 24 x 2^N - 12 bytes: `r15`'s 786,420, `r16`'s 1,572,852.
#define HELD_TWICE_IN                                                                                                                                                                                                                                                  \
    "fault :: enum { bad }\nbox[T] :: struct { held []T, n int }\nr0 :: int or fault\nr1 :: []r0 or []r0\nr2 :: []r1 or []r1\nr3 :: []r2 or []r2\nr4 :: []r3 or []r3\nr5 :: []r4 or []r4\nr6 :: []r5 or []r5\nr7 :: []r6 or []r6\n"                                              \
    "r8 :: []r7 or []r7\nr9 :: []r8 or []r8\nr10 :: []r9 or []r9\nr11 :: []r10 or []r10\nr12 :: []r11 or []r11\nr13 :: []r12 or []r12\nr14 :: []r13 or []r13\nr15 :: []r14 or []r14\n"

void instances_are_bounded(test::context_t *context)
{
    // R12: an instance asked for more than 64 deep is E9923 at the call that asked; a program's instances charged past
    // 1,048,576 bytes and 256 for each byte of its source are E9924 there. Each at its edge.
    static char deep_enough[16384];
    static char too_deep[16384];
    static char fan_small[4096];
    static char fan_large[4096];
    _chain(deep_enough, sizeof deep_enough, 64);
    _chain(too_deep, sizeof too_deep, 65);
    _fan(fan_small, sizeof fan_small, 10);
    _fan(fan_large, sizeof fan_large, 18);
    const program_case_t PROGRAMS[] = {
        _one("64 deep", deep_enough, ""),
        _one("65 deep", too_deep,
             "E9923 main.pyco:254 `g64(values)`\n  label main.pyco:262 `g0([1])` the chain began at this use\n"
             "  note `g64[int]` would be 65 deep: each instance asked for by an instance's own code is one deeper than it, and one asked for by code in no instance is at depth 1\n"),
        _one("a fan within the bound", fan_small, ""),
        _one("a fan past it", fan_large,
             "E9924 main.pyco:50 `f13([values])`\n  note the program's 13023 instances are charged their generics' source and their names, and this one passes 1,048,576 bytes and 256 for each byte of the program's source; `f13` has the most, 4832\n"),
        _one("an instance whose name is within the bound (AQ562)", HELD_TWICE_IN "\ntake :: function(given box[r15]) int {\n    return given.n\n}\n\nmain :: function() int {\n    return take(box[r15]{})\n}\n", ""),
        _one("one whose name passes it (AQ562)", HELD_TWICE_IN "r16 :: []r15 or []r15\n\ntake :: function(given box[r16]) int {\n    return given.n\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E9924 main.pyco:21 `box[r16]`\n  note the program's 1 instances are charged their generics' source and their names, and this one passes 1,048,576 bytes and 256 for each byte of the program's source; `box` has the most, 1\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// A generic whose body folds `levels` doublings of a 1,024-byte constant, each fold charged to compile-time
// evaluation's memory as written (18, R38), called at `instances` types, none, one or two; `held`, lines of the body
// before its `return`.
static void _folding(char *text, size_t size, uint32_t levels, uint32_t instances, const char *held)
{
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "grow :: function[T: numeric](values []T) int {\n    A0 :: \""));
    for (uint32_t index = 0; index < 1024; index++)
    {
        text[at++] = 'x';
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "\"\n"));
    for (uint32_t level = 1; level <= levels; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "    A%u :: A%u + A%u\n", level, level - 1, level - 1));
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s    return A%u.length() + values.length()\n}\n\nmain :: function() int {\n    return %s", held, levels, instances == 0 ? "0" : "grow([1])"));
    if (instances == 2)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, " + grow([1.5])"));
    }
    snprintf(text + at, size - at, "\n}\n");
}

// A generic's body that compares `A19 == A19`, 2^20 - 2 of compile-time evaluation's steps (a pair of elements each),
// and `A{last} == A{last}` beside it: A1's 2 pairs fill the limit exactly, A2's 6 pass it. With no instance, one, or
// two of different types.
static void _comparing(char *text, size_t size, uint32_t last, uint32_t instances)
{
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "grow :: function[T: numeric](values []T) int {\n    A1 :: [1, 2]\n"));
    for (uint32_t level = 2; level <= 19; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "    A%u :: [A%u, A%u]\n", level, level - 1, level - 1));
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "    held := A19 == A19\n    again := A%u == A%u\n    _ = held\n    _ = again\n    return values.length()\n}\n\nmain :: function() int {\n    return %s", last, last, instances == 0 ? "0" : "grow([1])"));
    if (instances == 2)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, " + grow([1.5])"));
    }
    snprintf(text + at, size - at, "\n}\n");
}

void a_limit_an_instance_passes_is_reported_at_its_call(test::context_t *context)
{
    // AQ453 (R4): a limit of the language that an instance's arguments alone pass is reported to the user at the call
    // that asked for the instance, its note naming the instance and what passed, never left in the instance's hidden
    // reports: E9918 and E9915 at a written `?T` and `[N]T`, and E9903 where an instance's folds pass compile-time
    // evaluation's memory. Each beside its control under the limit.
    //
    // R21: the generic's constants are its own, computed and charged once, so the number of instances does not move
    // the verdict: the same with one and with two, and past the limit at the generic, once, with no instance named.
    // What an instance alone folds is its own (R22): `an_instance_takes_its_generics_folds`.
    const char *WRAP = "wrap :: function[T](value T) ?T {\n    return value\n}\n\n";
    char deep_enough[1024];
    char too_deep[1024];
    char marks[64] = {};
    for (uint32_t index = 0; index < 31; index++)
    {
        marks[index] = '?';
    }
    snprintf(deep_enough, sizeof deep_enough, "%smain :: function() int {\n    held := %sint{}\n    more := wrap(held)\n    return if more == none then 1 else 0\n}\n", WRAP, marks);
    marks[31] = '?';
    snprintf(too_deep, sizeof too_deep, "%smain :: function() int {\n    held := %sint{}\n    more := wrap(held)\n    return if more == none then 1 else 0\n}\n", WRAP, marks);
#define PYCO_SCRIPT_MANY(count) "big :: struct { cells [1000000]int }\n\nmany :: function[T: defaulted](count int) int {\n    items := [" count "]T{}\n    return count + items.length()\n}\n\nmain :: function() int {\n    return many[big](0)\n}\n"
    const char *small_enough = PYCO_SCRIPT_MANY("500");
    const char *too_large = PYCO_SCRIPT_MANY("600");
#undef PYCO_SCRIPT_MANY
    static char folds[4][8192];
    _folding(folds[0], sizeof folds[0], 14, 1, "");
    _folding(folds[1], sizeof folds[1], 14, 2, "");
    _folding(folds[2], sizeof folds[2], 15, 1, "");
    _folding(folds[3], sizeof folds[3], 15, 2, "");
    char deep_listing[512];
    snprintf(deep_listing, sizeof deep_listing, "E9918 main.pyco:7 `wrap(held)`\n  note in its instance `wrap[%sint]`, `?%sint` nests more than 64 deep\n", marks, marks);
    const program_case_t PROGRAMS[] = {
        _one("?T 64 deep", deep_enough, ""),
        _one("?T 66 deep", too_deep, deep_listing),
        _one("[500]T under 2^31 bytes", small_enough, ""),
        _one("[600]T at 2^31 bytes", too_large, "E9915 main.pyco:9 `many[big](0)`\n  note in its instance `many[big]`, `[600]big` reaches 2^31 bytes\n"),
        _one("the same in an instance whose name is past its bound: cut at its first argument that does not fit (AQ562)",
             HELD_TWICE_IN "\nbig :: struct { cells [1000000]int }\n\nmany :: function[T: defaulted, U, V](count int) int {\n    items := [600]T{}\n    return count + items.length()\n}\n\nmain :: function() int {\n    return many[big, []r7, int](0)\n}\n",
             "E9915 main.pyco:28 `many[big, []r7, int](0)`\n  note in its instance `many[big, ...]`, `[600]big` reaches 2^31 bytes\n"),
        _one("the generic's constants with one instance", folds[0], ""),
        _one("the generic's constants with two instances, charged once", folds[1], ""),
        _one("the generic's constants past the limit, with one instance", folds[2], "E9903 main.pyco:17 `A14 + A14`\n"),
        _one("the generic's constants past the limit, with two instances, once", folds[3], "E9903 main.pyco:17 `A14 + A14`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_instance_never_reports(test::context_t *context)
{
    // R3: a report while an instance is checked is never shown and ends the compile `faulted`; the plant makes the
    // first instance's check report once.
    static const program_file_t FILES[] = {{"main.pyco", "pick :: function[T](value T) T {\n    return value\n}\n\nmain :: function() int {\n    return pick(3)\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, FILES, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, compiled.checked && compiled.model.status == semantic::status_t::compiled);
    destroy_program(&compiled);
    compiled_program_t planted = {};
    compile_planted(context->allocator, FILES, 1, "main", &planted);
    PYCO_SCRIPT_CHECK(context, planted.checked && planted.model.status == semantic::status_t::faulted && diagnostics::count(&planted.diagnostics) == 0);
    destroy_program(&planted);
}



// A node of a generic's own check that folded and its instance's table: the instance holds the generic's value, its
// type alone, and none of the nodes beneath it, which no check of the instance's met (R22). Each instance's table, its
// folded nodes counted and those beneath them that the generic recorded and the instance did not.
static bool _folds_taken(const compiled_program_t *compiled, uint32_t *taken, uint32_t *beneath)
{
    const semantic::file_model_t &own = compiled->model.files.data[0];
    *taken = 0;
    *beneath = 0;
    for (uint32_t index = 0; index < compiled->model.instance_tables.count; index++)
    {
        const semantic::file_model_t &table = compiled->model.instance_tables.data[index];
        for (uint32_t place = 0; place < table.values.count; place++)
        {
            uint32_t node = table.first_node + place;
            semantic::value_t generic = own.values.data[node];
            semantic::value_t instance = table.values.data[place];
            if (generic._value != 0 && instance._value != 0 && generic._value != instance._value)
            {
                return false; // folded again
            }
            *taken += generic._value != 0 && instance._value == generic._value ? 1 : 0;
            *beneath += own.types.data[node]._value != 0 && table.types.data[place]._value == 0 ? 1 : 0;
        }
    }
    return true;
}

void an_instance_takes_its_generics_folds(test::context_t *context)
{
    // R22: what a generic's own check folds is the generic's, computed and charged once, and its instance takes the
    // value with neither a fold nor a charge, so a run-time value's fold at the memory limit's edge has the same
    // verdict with no instance, one or two, and one past it is E9903 at the generic, once, with no instance named.
    // What an instance alone can fold stays its own, charged to it with E9903 at its call: `A14 + "{T.MAXIMUM}"`, a
    // fold over the generic's part, charged for the string the instance makes.
    static char edge[3][8192];
    static char past[3][8192];
    static char own[2][8192];
    for (uint32_t instances = 0; instances < 3; instances++)
    {
        _folding(edge[instances], sizeof edge[instances], 13, instances, "    held := A13 + A13\n    _ = held\n");
        _folding(past[instances], sizeof past[instances], 14, instances, "    held := A14 + A14\n    _ = held\n");
    }
    _folding(own[0], sizeof own[0], 14, 0, "    held := A14 + \"{T.MAXIMUM}\"\n    _ = held\n");
    _folding(own[1], sizeof own[1], 14, 1, "    held := A14 + \"{T.MAXIMUM}\"\n    _ = held\n");
    for (uint32_t index = 0; index < 2; index++)
    {
        // `T: numeric + printable`, whose limit is a value an instance writes.
        char *constraint = strstr(own[index], "numeric");
        char rest[8192];
        snprintf(rest, sizeof rest, "%s", constraint + strlen("numeric"));
        snprintf(constraint, sizeof own[index] - static_cast<size_t>(constraint - own[index]), "numeric + printable%s", rest);
    }
    // The same for the steps a comparison counts (R22), summed over a compile as its memory is: the generic's, once.
    static char steps_edge[3][2048];
    static char steps_past[3][2048];
    for (uint32_t instances = 0; instances < 3; instances++)
    {
        _comparing(steps_edge[instances], sizeof steps_edge[instances], 1, instances);
        _comparing(steps_past[instances], sizeof steps_past[instances], 2, instances);
    }
    const char *UNUSED = "W0203 main.pyco:1 `grow`\n";
    const program_case_t PROGRAMS[] = {
        _one("a comparison's steps at the edge, no instance", steps_edge[0], UNUSED),
        _one("a comparison's steps at the edge, one instance", steps_edge[1], ""),
        _one("a comparison's steps at the edge, two instances", steps_edge[2], ""),
        _one("a comparison's steps past the limit, no instance", steps_past[0], "E9903 main.pyco:22 `A2 == A2`\n"),
        _one("a comparison's steps past the limit, one instance", steps_past[1], "E9903 main.pyco:22 `A2 == A2`\n"),
        _one("a comparison's steps past the limit, two instances", steps_past[2], "E9903 main.pyco:22 `A2 == A2`\n"),
        _one("a run-time fold at the edge, no instance", edge[0], UNUSED),
        _one("a run-time fold at the edge, one instance", edge[1], ""),
        _one("a run-time fold at the edge, two instances", edge[2], ""),
        _one("a run-time fold past the limit, no instance", past[0], "E9903 main.pyco:17 `A14 + A14`\n"),
        _one("a run-time fold past the limit, one instance", past[1], "E9903 main.pyco:17 `A14 + A14`\n"),
        _one("a run-time fold past the limit, two instances", past[2], "E9903 main.pyco:17 `A14 + A14`\n"),
        // Its parts read in the instance's own table, where `T.MAXIMUM` is its argument's (found here: the file's
        // table was read, its `T` a parameter with no value).
        _one("an instance's interpolation of its parameter's limit", "limit_text :: function[T: numeric + printable](_value T) string {\n    return \"{T.MAXIMUM}\"\n}\n\nmain :: function() int {\n    return limit_text(1).length() + limit_text(int8(1)).length()\n}\n", ""),
        _one("a fold only an instance makes, no instance", own[0], UNUSED),
        _one("a fold only an instance makes, past the limit at its call", own[1], "E9903 main.pyco:23 `grow([1])`\n  note in its instance `grow[int]`, a constant's computation passes compile-time evaluation's memory limit\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // Taken, not folded again: each instance's table holds the generic's values, and nothing beneath them.
    const program_file_t files[] = {{"main.pyco", edge[2]}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    uint32_t taken = 0;
    uint32_t beneath = 0;
    bool held = compiled.checked && compiled.model.status == semantic::status_t::compiled && _folds_taken(&compiled, &taken, &beneath);
    if (!held || taken == 0 || beneath == 0)
    {
        printf("two instances' tables: %s, %u nodes taken, %u beneath them unrecorded\n", held ? "each value the generic's" : "a value folded again", taken, beneath);
        test::fail_at(context, __FILE__, __LINE__, "an instance takes its generic's folds");
    }
    destroy_program(&compiled);
}

void a_row_read_after_a_table_grew_is_a_copy(test::context_t *context)
{
    // A row of the checker's tables read again past what may grow its table, on `sanitize`, where every growth moves
    // the storage: a type's across its instance's completion, whose own field's type is a new one (AQ567,
    // `_instances_completed`), once for a struct and once for an enum; and a definition's across the lookup of its
    // name, which adds the capture of a local of that name, before the file's imports are asked for the definition's
    // module (AQ567, `_append_written`).
    const program_case_t PROGRAMS[] = {
        _one("a struct's instance completed for a constraint",
             "box[T] :: struct { value T, rest []T }\n\nheld[T: comparable] :: struct { inner T }\n\nwhole :: struct { given held[box[uint16]] }\n\nmain :: function() int {\n    return whole{}.given.inner.rest.length()\n}\n",
             ""),
        _one("an enum's",
             "either[T] :: enum { one(value T), more(rest []T) }\n\nheld[T: comparable] :: struct { inner T }\n\nwhole :: struct { given held[either[uint16]] = held[either[uint16]]{ .inner = either[uint16].one(2) } }\n\n"
             "main :: function() int {\n    w := whole{}\n    return match w.given.inner {\n        .one(_) => 1\n        .more(rest) => rest.length()\n    }\n}\n",
             ""),
        {.name = "a definition's name found as a local's capture",
         .files = {{"main.pyco", "import levels\n\ntake :: function(given levels.level) int {\n    return int(given)\n}\n\napply :: function(given function() int) int {\n    return given()\n}\n\nmain :: function() int {\n    level := 3\n"
                                 "    return apply(function() int {\n        return take(.high)\n    }) + level\n}\n"},
                   {"levels.pyco", "export level :: enum { low, high }\n"}},
         .count = 2,
         .listing = "E0702 main.pyco:14 `.high`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_generics_arguments_are_held_where_they_stand(test::context_t *context)
{
    // AQ636: a generic call holds each path it passes by reference from where it stands, as a plain call does, so a
    // write of it in a later argument is E0511, whether the parameter's type is inferred from it or written.
    const program_case_t PROGRAMS[] = {
        _one("an inferred argument's path",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return first(b.items, grow(&mutable b.items))\n}\n",
             "E0511 main.pyco:23 `b.items`\n  label main.pyco:23 `b.items` passed by reference here, earlier in the call\n"),
        _one("its type argument written",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return first[int](b.items, grow(&mutable b.items))\n}\n",
             "E0511 main.pyco:23 `b.items`\n  label main.pyco:23 `b.items` passed by reference here, earlier in the call\n"),
        _one("a span's",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return last(b.items, grow(&mutable b.items))\n}\n",
             "E0511 main.pyco:23 `b.items`\n  label main.pyco:23 `b.items` passed by reference here, earlier in the call\n"),
        _one("a part's",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return last(b.items[0 ..< 1], grow(&mutable b.items))\n}\n",
             "E0511 main.pyco:23 `b.items`\n  label main.pyco:23 `b.items[0 ..< 1]` passed by reference here, earlier in the call\n"),
        _one("its holder written",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return first(b.items, b.n + wreck(&mutable b))\n}\n\nwreck :: function(&mutable b bag) int {\n    b.items.push(1)\n    return 0\n}\n",
             "E0511 main.pyco:23 `b`\n  label main.pyco:23 `b.items` passed by reference here, earlier in the call\n"),
        _one("a field beside it",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return first(b.items, count(&mutable b.n))\n}\n",
             ""),
        _one("in parentheses",
             "export grow :: function(&mutable items []int) int {\n    items.push(5)\n    return 0\n}\n\nexport count :: function(&mutable n int) int {\n    n += 1\n    return 0\n}\n\nexport bag :: struct { items []int = [1, 2], n int }\n\nexport first :: function[T](&items []T, i int) T {\n    return items[i]\n}\n\nexport last :: function[T](&items span[T], i int) T {\n    return items[i]\n}\n\nmain :: function() int {\n    b := bag{}\n    return first((b.items), grow(&mutable b.items))\n}\n",
             ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
