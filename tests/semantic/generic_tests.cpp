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
             "    seen := [T: int]{}\n    total := first + second * first / second % second\n    seen[total] = 1\n    text := \"{first}\"\n"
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
    const program_case_t PROGRAMS[] = {
        _one("127 fits", "export step :: function[T: numeric](value T) T {\n    return value + 127\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("128 does not", "step :: function[T: numeric](value T) T {\n    return value + 128\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0304 main.pyco:2 `128`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a negative constant does not", "step :: function[T: numeric](value T) T {\n    return value + T(0) - 1 + -1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0304 main.pyco:2 `-1`\n  note a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127\n"),
        _one("a float constant does not", "step :: function[T: numeric](value T) T {\n    return value * 1.5\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0305 main.pyco:2 `1.5`\n  note the type parameter admits integer types, so a float constant can't be given to it\n"),
        _one("a constant zero divisor", "part :: function[T: numeric](value T) T {\n    return value / 0\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0306 main.pyco:2 `0`\n"),
        _one("a shift of 8", "moved :: function[T: integer](value T) T {\n    return value << 8\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0307 main.pyco:2 `8`\n  note a count given to a type parameter's shift is below the narrowest width `integer` admits, 8\n"),
        _one("a shift of 7", "export moved :: function[T: integer](value T) T {\n    return value << 7\n}\n\nmain :: function() int {\n    return 0\n}\n", ""),
        _one("no numeric constraint", "step :: function[T: ordered](value T) bool {\n    return value == 3\n}\n\nmain :: function() int {\n    return 0\n}\n", "E1404 main.pyco:2 `3`\n  note `T` needs `numeric`\n"),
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
             "E9924 main.pyco:54 `f14([values.last()])`\n  note the program's 16922 instances are charged their generics' source, and this one passes 1,048,576 bytes and 256 for each byte of the program's source; `f13` has the most, 8192\n"),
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
    _folding(folds[0], sizeof folds[0], 13, 1, "");
    _folding(folds[1], sizeof folds[1], 13, 2, "");
    _folding(folds[2], sizeof folds[2], 14, 1, "");
    _folding(folds[3], sizeof folds[3], 14, 2, "");
    char deep_listing[512];
    snprintf(deep_listing, sizeof deep_listing, "E9918 main.pyco:7 `wrap(held)`\n  note in its instance `wrap[%sint]`, `?%sint` nests more than 64 deep\n", marks, marks);
    const program_case_t PROGRAMS[] = {
        _one("?T 64 deep", deep_enough, ""),
        _one("?T 66 deep", too_deep, deep_listing),
        _one("[500]T under 2^31 bytes", small_enough, ""),
        _one("[600]T at 2^31 bytes", too_large, "E9915 main.pyco:9 `many[big](0)`\n  note in its instance `many[big]`, `[600]big` reaches 2^31 bytes\n"),
        _one("the generic's constants with one instance", folds[0], ""),
        _one("the generic's constants with two instances, charged once", folds[1], ""),
        _one("the generic's constants past the limit, with one instance", folds[2], "E9903 main.pyco:16 `A13 + A13`\n"),
        _one("the generic's constants past the limit, with two instances, once", folds[3], "E9903 main.pyco:16 `A13 + A13`\n"),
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
    // What an instance alone can fold stays its own, charged to it with E9903 at its call: `A13 + "{T.MAXIMUM}"`, a
    // fold over the generic's part, charged for the string the instance makes.
    static char edge[3][8192];
    static char past[3][8192];
    static char own[2][8192];
    for (uint32_t instances = 0; instances < 3; instances++)
    {
        _folding(edge[instances], sizeof edge[instances], 12, instances, "    held := A12 + A12\n    _ = held\n");
        _folding(past[instances], sizeof past[instances], 13, instances, "    held := A13 + A13\n    _ = held\n");
    }
    _folding(own[0], sizeof own[0], 13, 0, "    held := A13 + \"{T.MAXIMUM}\"\n    _ = held\n");
    _folding(own[1], sizeof own[1], 13, 1, "    held := A13 + \"{T.MAXIMUM}\"\n    _ = held\n");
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
        _one("a run-time fold past the limit, no instance", past[0], "E9903 main.pyco:16 `A13 + A13`\n"),
        _one("a run-time fold past the limit, one instance", past[1], "E9903 main.pyco:16 `A13 + A13`\n"),
        _one("a run-time fold past the limit, two instances", past[2], "E9903 main.pyco:16 `A13 + A13`\n"),
        // Its parts read in the instance's own table, where `T.MAXIMUM` is its argument's (found here: the file's
        // table was read, its `T` a parameter with no value).
        _one("an instance's interpolation of its parameter's limit", "limit_text :: function[T: numeric + printable](_value T) string {\n    return \"{T.MAXIMUM}\"\n}\n\nmain :: function() int {\n    return limit_text(1).length() + limit_text(int8(1)).length()\n}\n", ""),
        _one("a fold only an instance makes, no instance", own[0], UNUSED),
        _one("a fold only an instance makes, past the limit at its call", own[1], "E9903 main.pyco:22 `grow([1])`\n  note in its instance `grow[int]`, a constant's computation passes compile-time evaluation's memory limit\n"),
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
