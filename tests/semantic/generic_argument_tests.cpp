// tests/semantic/generic_argument_tests.cpp - a generic's body checked as its instances are (14): each argument of a
// generic's call in another generic's body (AQ611), and each conversion of a type that mentions a type parameter
// (AQ609). The oracle is the same call in a plain body, a struct in the parameter's place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char *const DEFINITIONS = "export bx[T] :: struct { item T, n int = 4 }\n\nexport lv[T] :: enum { low = 1, high = 3 }\n\nexport thing :: struct { x int }\n\n"
                                       "export same_one :: function[T](a T) T { return a }\n\nexport pair_one :: function[T](_a T, b T) T { return b }\n\n"
                                       "export opt_one :: function[T](a T) ?T { return a }\n\nexport count_one :: function[T](_a T) int { return 6 }\n\n";

// The generic called. `returns` is its result where that is the parameter's own type, `@`, else an int.
struct called_t
{
    const char *text;
    const char *constraint; // what the callee's parameter asks, given to the caller's too
    bool returns;
    bool two; // of two type parameters
};

static const called_t CALLED[] = {
    {"c :: function[T](g []T, _m T) int { return g.length() }", "", false, false},
    {"c :: function[T](g ?T, _m T) int { return if g == none then 1 else 2 }", "", false, false},
    {"c :: function[T: comparable](g ?T, m T) int { return if g == m then 1 else 2 }", ": comparable", false, false},
    {"c :: function[T](_g T, _m T) int { return 3 }", "", false, false},
    {"c :: function[T](g [2]T, _m T) int { return g.length() }", "", false, false},
    {"c :: function[T](g [string: T], _m T) int { return g.length() }", "", false, false},
    {"c :: function[T](&g span[T], _m T) int { return g.length() }", "", false, false},
    {"c :: function[T](g function(T) T, m T) T { return g(m) }", "", true, false},
    {"c :: function[T](g function(T, T) T, m T) T { return g(m, m) }", "", true, false},
    {"c :: function[T](g function(T) ?T, m T) int { return if g(m) == none then 1 else 2 }", "", false, false},
    {"c :: function[T](g function(T) int, m T) int { return g(m) }", "", false, false},
    {"c :: function[T](g bx[T], _m T) int { return g.n }", "", false, false},
    {"c :: function[T](g lv[T], _m T) int { return if g == lv[T].high then 3 else 1 }", "", false, false},
    {"c :: function[T](g [][]T, _m T) int { return g.length() }", "", false, false},
    {"c :: function[T](g ?[]T, _m T) int { return if g == none then 1 else 2 }", "", false, false},
    {"c :: function[T, V](_g T, _m V) int { return 8 }", "", false, true},
    {"c :: function[T, V](g []T, _m V) int { return g.length() }", "", false, true},
};

// The arguments, `@` the caller's own type parameter or, in the plain body, the struct.
static const char *const ARGUMENTS[] = {
    "[]", "none", "[v]", "[v, v]", "[[v]]", "[[]]", "[]@{}", "?@{}", "v", "0", "0.5", "\"a\"", "max", "min", "abs", "must", "checked_neg", "assert", "same_one", "same_one[@]", "same_one[int]", "pair_one", "pair_one[@]",
    "opt_one", "opt_one[@]", "count_one[@]", "function(a @) @ { return a }", "function(a @) ?@ { return a }", "function(_a @, b @) @ { return b }", "bx[@]{ .item = v }", "bx[int]{ .item = 1 }", "lv[@].high", "lv[int].high", "[\"a\": v]", "[string: @]{}",
    "[[v], []]", "same_one(v)", "same_one[@](v)", "[same_one(v)]", "opt_one(v)", "[:]", "function(a @) int { return 2 }",
};

// The type arguments written at the call, and those of a callee of two.
static const char *const TAKEN[][2] = {{"", ""}, {"[@]", "[@, @]"}, {"[[]@]", "[[]@, @]"}, {"[int]", "[int, @]"}};

// `text` with each `@` written as `type`.
static void _written(char *out, size_t size, const char *text, const char *type)
{
    size_t at = 0;
    for (const char *from = text; *from != 0 && at + strlen(type) + 1 < size; from++)
    {
        if (*from == '@')
        {
            memcpy(out + at, type, strlen(type));
            at += strlen(type);
        }
        else
        {
            out[at++] = *from;
        }
    }
    out[at] = 0;
}

// A code kept as 1 + it, 0 for none.
static const char *_code(uint32_t kept)
{
    return kept == 0 ? "no error" : reinterpret_cast<const char *>(diagnostics::code_text(static_cast<diagnostics::code_t>(kept - 1)).data);
}

enum class caller_t : uint32_t
{
    plain,    // no generic: the struct written
    idle,     // a generic no call makes
    instance, // a generic made at the struct
};

// The code of the program's first error, 0 for none; an error on another line than the call's fails the case.
static uint32_t _first_error(test::context_t *context, const called_t &called, const char *argument, const char *taken, caller_t caller)
{
    char text[2048];
    char call[256];
    char body[256];
    const char *type = caller == caller_t::plain ? "thing" : "U";
    snprintf(body, sizeof body, "c%s(%s, v)", taken, argument);
    _written(call, sizeof call, body, type);
    int used = snprintf(text, sizeof text, "%s%s\n\nexport gg :: function%s%s%s(v %s) %s {\n    return %s\n}\n\nmain :: function() int {\n    return %s\n}\n", DEFINITIONS, called.text, caller == caller_t::plain ? "" : "[U", caller == caller_t::plain ? "" : called.constraint,
                        caller == caller_t::plain ? "" : "]", type, called.returns ? type : "int", call, caller != caller_t::instance ? "0" : called.returns ? "gg(thing{}).x" : "gg(thing{})");
    PYCO_SCRIPT_CHECK(context, used > 0 && used < static_cast<int>(sizeof text));
    program_file_t file = {"main.pyco", text};
    compiled_program_t compiled;
    compile_program(context->allocator, context->allocator, &file, 1, "main", &compiled);
    uint32_t code = 0;
    uint32_t line = 0;
    for (uint32_t index = 0; index < diagnostics::count(&compiled.diagnostics) && code == 0; index++)
    {
        diagnostics::diagnostic_t found = diagnostics::diagnostic(&compiled.diagnostics, index);
        if (found.severity == diagnostics::severity_t::error)
        {
            code = 1 + static_cast<uint32_t>(found.code);
            line = source::position(&compiled.registry, found.range.start).line;
        }
    }
    uint32_t expected = 1;
    for (const char *at = text; at < strstr(text, "    return c"); at++)
    {
        expected += *at == '\n';
    }
    if (code != 0 && line != expected)
    {
        printf("an error on line %u, not the call's %u, of:\n%s\n", line, expected, text);
    }
    PYCO_SCRIPT_CHECK(context, code == 0 || line == expected);
    destroy_program(&compiled);
    return code;
}

void a_call_in_a_generics_body_is_checked_as_in_a_plain_one(test::context_t *context)
{
    // AQ611: the parameters an argument's type leaves open are the callee's own. The caller's are types known in its
    // body, so an argument that can't be its parameter's is refused there, whether or not a call makes the caller, as
    // in a plain body; and what a plain body takes, the generic does, its instance with it. A constant is no `T`'s
    // under no constraint, so there the code is E1404 for the plain body's own.
    uint32_t accepted = 0;
    for (const called_t &called : CALLED)
    {
        uint32_t before = accepted;
        for (const char *argument : ARGUMENTS)
        {
            for (const auto &taken : TAKEN)
            {
                const char *written = taken[called.two ? 1 : 0];
                uint32_t plain = _first_error(context, called, argument, written, caller_t::plain);
                uint32_t idle = _first_error(context, called, argument, written, caller_t::idle);
                uint32_t made = _first_error(context, called, argument, written, caller_t::instance);
                bool alike = plain == idle || (plain != 0 && idle == 1 + static_cast<uint32_t>(diagnostics::code_t::e1404));
                if (!alike || made != idle)
                {
                    printf("c%s(%s, v) of `%s`: %.8s in a plain body, %.8s in a generic's, %.8s in one made\n", written, argument, called.text, _code(plain), _code(idle), _code(made));
                }
                PYCO_SCRIPT_CHECK(context, alike && made == idle);
                accepted += idle == 0;
            }
        }
        PYCO_SCRIPT_CHECK(context, accepted > before); // each callee is given an argument it takes
    }
}

// ---- conversions of a type that mentions a type parameter ----

struct conversion_t
{
    const char *body; // of `gg :: function[U: comparable](v U, other U, n int) int`
    const char *listing;
};

void a_type_that_mentions_a_parameter_converts_once_for_every_instance(test::context_t *context)
{
    // AQ609: `lv[U]` has the cases of every instance, so it converts in the generic as they do, judged there alone: a
    // constant no case has is E0304 at the generic, made or not. A `U` itself has no conversion, by any of the four.
#define NONE_GIVEN "\n  note no constraint gives a type parameter a conversion: a value of another type can't be made a `T`, nor a `T` another type's, in this version\n"
    const conversion_t CONVERSIONS[] = {
        {"int(lv[U](n))", ""},
        {"int(lv[U](3))", ""},
        {"int(lv[U](lv[U].high))", ""},
        {"int(uint8(lv[U].high))", ""},
        {"int(checked_convert[lv[U]](n) ?? lv[U].low)", ""},
        {"if checked_convert[lv[U]](2) == none then 1 else 0", ""},
        {"int(app[U](checked_convert[lv[U]], n) ?? lv[U].low)", ""},
        {"int(lv[U](2))", "E0304 main.pyco:9 `lv[U](2)`\n"},
        {"int(saturating_convert[lv[U]](n))", "E0310 main.pyco:9 `saturating_convert[lv[U]](n)`\n"},
        {"int(lv[U](v))", "E1404 main.pyco:9 `lv[U](v)`" NONE_GIVEN},
        {"if U(lv[U].high) == v then 1 else 0", "E1404 main.pyco:9 `U(lv[U].high)`" NONE_GIVEN},
        {"int(v)", "E1404 main.pyco:9 `int(v)`" NONE_GIVEN},
        {"if U(n) == v then 1 else 0", "E1404 main.pyco:9 `U(n)`" NONE_GIVEN},
        {"checked_convert[int](v) ?? 0", "E1404 main.pyco:9 `checked_convert[int](v)`" NONE_GIVEN},
        {"if checked_convert[U](n) == none then 1 else 0", "E1404 main.pyco:9 `checked_convert[U](n)`" NONE_GIVEN},
        {"saturating_convert[int](v)", "E1404 main.pyco:9 `saturating_convert[int](v)`" NONE_GIVEN},
        {"if saturating_convert[U](n) == v then 1 else 0", "E1404 main.pyco:9 `saturating_convert[U](n)`" NONE_GIVEN},
        {"wrapping_convert[int](v)", "E1404 main.pyco:9 `wrapping_convert[int](v)`" NONE_GIVEN},
        {"if wrapping_convert[U](n) == v then 1 else 0", "E1404 main.pyco:9 `wrapping_convert[U](n)`" NONE_GIVEN},
        {"bit_cast[int](v)", "E1404 main.pyco:9 `bit_cast[int](v)`" NONE_GIVEN},
        {"if bit_cast[U](n) == v then 1 else 0", "E1404 main.pyco:9 `bit_cast[U](n)`" NONE_GIVEN},
    };
#undef NONE_GIVEN
    const char *const MADE[] = {"0", "gg(true, false, 3) + gg(\"s\", \"t\", 1)"};
    for (const conversion_t &conversion : CONVERSIONS)
    {
        for (const char *made : MADE)
        {
            char text[1024];
            snprintf(text, sizeof text,
                     "export lv[T] :: enum { low = 1, high = 3 }\n\nexport app :: function[T](f function(int) ?lv[T], n int) ?lv[T] { return f(n) }\n\nexport gg :: function[U: comparable](v U, other U, n int) int {\n    if v == other {\n        return n\n    }\n    return %s\n}\n\nmain :: function() int {\n    return %s\n}\n",
                     conversion.body, made);
            program_file_t file = {"main.pyco", text};
            compiled_program_t compiled;
            compile_program(context->allocator, context->allocator, &file, 1, "main", &compiled);
            PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, conversion.listing, conversion.body));
            destroy_program(&compiled);
        }
    }
}

void an_argument_takes_its_type_in_a_generics_body(test::context_t *context)
{
    // AQ611 with 01 R21: a built-in's form at the caller's own `U` is what `U`'s constraint gives, and no form is where
    // it gives none; a generic calling itself gives its own `T`, open in the call and known in the body; and a literal
    // given where the callee's own parameter is still open takes its type from its parts and gives the parameter.
    const char *RUNS = "export runs :: function[T](f function(T) T, v T) T { return f(v) }\n\nexport of_two :: function[T](f function(T, T) T, v T) T { return f(v, v) }\n\n"
                       "export bx[T] :: struct { item T }\n\nexport maybe :: function[T](f function(T) ?T, v T) ?T { return f(v) }\n\nexport mapped :: function[T, R](f function(T) R, v T) R { return f(v) }\n\n"
                       "export settled :: function[T, R](f function(T) R, v T, _r R) R { return f(v) }\n\n"
                       "export only :: function[T](_f function(T) int) int { return 1 }\n\nexport boxes :: function[T](given []bx[T], _more T) int { return given.length() }\n\n"
                       "export maps :: function[T](given [string: T], _more T) int { return given.length() }\n\n";
    struct
    {
        const char *name;
        const char *generic;
        const char *main;
        const char *listing;
    } PROGRAMS[] = {
        {"abs under numeric", "export g :: function[U: numeric](v U) U { return runs[U](abs, v) }", "g(2) + int(g(2.5))", ""},
        {"abs inferred", "export g :: function[U: numeric](v U) U { return runs(abs, v) }", "g(2) + int(g(2.5))", ""},
        {"max under numeric", "export g :: function[U: numeric](v U) U { return of_two(max, v) }", "g(2) + int(g(2.5))", ""},
        {"abs under none", "export g :: function[U](v U) U { return runs[U](abs, v) }", "g(2)", "E0506 main.pyco:19 `abs`\n  note `abs` takes a number or a vector, by value, and `function(U) U` is none of its forms\n"},
        {"max of one", "export g :: function[U: numeric](v U) U { return runs[U](max, v) }", "g(2)", "E0506 main.pyco:19 `max`\n  note `max` takes values of one number type, or of one vector type, a scalar of its component standing for one, by value, and `function(U) U` is none of its forms\n"},
        {"a form whose result is another", "export g :: function[U: numeric](v U) bool { return maybe[U](abs, v) == none }", "if g(2) then 1 else 0", "E0506 main.pyco:19 `abs`\n  note `abs` takes a number or a vector, by value, and `function(U) ?U` is none of its forms\n"},
        {"a form that gives the result's type", "export g :: function[U: numeric](v U) U { return mapped(abs, v) }", "g(2) + int(g(2.5))", ""},
        {"a form beside another type of the result", "export g :: function[U: numeric, W](v U, w W) W { return settled(abs, v, w) }", "g(2, 3)", "E0506 main.pyco:19 `abs`\n  note `abs` takes a number or a vector, by value, and `function(U) W` is none of its forms\n"},
        {"a form no argument gives a type", "export g :: function[U: numeric](_v U) int { return only(abs) }", "g(2)", "E1401 main.pyco:19 `only(abs)`\n  note no argument's type gives it, so the type arguments are written after the function's name\n"},
        {"a literal of instances, inferred", "export g :: function[U](v U) int { return boxes([bx[U]{ .item = v }], v) }", "g(2) + g(\"a\")", ""},
        {"a map of values, inferred", "export g :: function[U](v U) int { return maps([\"a\": v], v) }", "g(2) + g(\"a\")", ""},
        {"a generic calling itself", "export g :: function[U](v []U, more U, n int) int { return if n == 0 then v.length() else g([more, more], more, n - 1) }", "g([1], 2, 1)", ""},
        {"calling itself with none", "export g :: function[U](v ?U, more U, n int) int { return if n == 0 then (if v == none then 1 else 2) else g[U](none, more, n - 1) }", "g(1, 2, 1)", ""},
        {"calling itself with another's", "export g :: function[U](v []U, more U, n int) int { return if n == 0 then v.length() else g[U](none, more, n - 1) }", "g([1], 2, 1)",
         "E0801 main.pyco:19 `none`\n"},
        {"calling itself, two turned about", "export g :: function[U, W](v U, w W, n int) int { return if n == 0 then 1 else g(w, v, 0) }", "g(1, \"a\", 1)", ""},
    };
    for (const auto &program : PROGRAMS)
    {
        char text[1024];
        snprintf(text, sizeof text, "%s%s\n\nmain :: function() int {\n    return %s\n}\n", RUNS, program.generic, program.main);
        const program_case_t one = {.name = program.name, .files = {{"main.pyco", text}}, .count = 1, .listing = program.listing};
        run_programs(context, &one, 1, "main", __FILE__, __LINE__);
    }
}
