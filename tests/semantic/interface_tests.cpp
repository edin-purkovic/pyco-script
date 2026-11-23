// tests/semantic/interface_tests.cpp - interfaces in the checker (13, plans/006-abstraction 02): definitions and their
// members (R9), and what the layers below the checker do not build yet ending a program with no error `unsupported`
// while an error example is judged by its own codes. The examples of 13 are the spec suite's; these hold what no
// example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void interface_definitions_are_checked(test::context_t *context)
{
    // R9: E1302 at the second member of a name, labelled at the first; E1303 at a field, which gets no symbol; E2312
    // at an async member's `async`, `mutable` or not; E0611 for a method defined on an interface, with its note; two
    // parameters of one name in a member E0201, as a method's are.
    const program_case_t PROGRAMS[] = {
        _one("a member twice", "export shape :: interface {\n    area :: function() float,\n    area :: function() int,\n}\n\nexport main :: function() int {\n    return 1\n}\n",
             "E1302 main.pyco:3 `area`\n  label main.pyco:2 `area` declared here first\n"),
        _one("a field", "export shape :: interface {\n    side float,\n}\n\nexport main :: function() int {\n    return 1\n}\n", "E1303 main.pyco:2 `side float`\n"),
        _one("an async member", "export opener :: interface {\n    open :: async function(),\n    close :: mutable async function(),\n}\n\nexport main :: function() int {\n    return 1\n}\n",
             "E2312 main.pyco:2 `async`\nE2312 main.pyco:3 `async`\n"),
        _one("a method on an interface", "export shape :: interface {\n    area :: function() float,\n}\n\nshape.grow :: function() {\n}\n\nexport main :: function() int {\n    return 1\n}\n",
             "E0611 main.pyco:5 `shape`\n  note an interface has no methods of its own: a method is defined on a type that satisfies it\n"),
        // A private interface named by the entry's body is reached through it, so no W0203 (`_use` counts it).
        _one("a private interface in use", "shape :: interface {\n    area :: function() float,\n}\n\nmain :: function() int {\n    items := []shape{}\n    return items.length()\n}\n", ""),
        _one("a parameter twice in a member", "export shape :: interface {\n    scaled :: function(amount float, amount float) float,\n}\n\nexport main :: function() int {\n    return 1\n}\n",
             "E0201 main.pyco:2 `amount`\n  label main.pyco:2 `amount` declared here first\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void unbuilt_interfaces_end_unsupported_only_without_an_error(test::context_t *context)
{
    // A program with no error that uses an interface ends `unsupported interfaces` until 02-2's IR builder builds it,
    // with no diagnostic from a conversion or a member call; one with an error ends `failed` by that error alone
    // (plans/006-abstraction 02, the auditor's condition of 2026-11-23). The interface's name is a type wherever a type
    // goes: a parameter's, a result's, a field's, an element's and an optional's.
    struct case_t
    {
        const char *name;
        const char *text;
        const char *listing;
        semantic::status_t status;
    };
    const char *const SHAPES = "export shape :: interface {\n    area :: function() float,\n    grow :: mutable function(factor float),\n}\n\n"
                               "export square :: struct { side float }\n\n"
                               "square.area :: function() float {\n    return this.side * this.side\n}\n\n"
                               "square.grow :: mutable function(factor float) {\n    this.side *= factor\n}\n\n";
    char valid[1024];
    char failed[1024];
    char typed[1024];
    snprintf(valid, sizeof valid, "%sexport total :: function(item shape) float {\n    return item.area()\n}\n\nexport main :: function() int {\n    held := square { .side = 2.0 }\n    return if total(held) > 3.0 then 1 else 0\n}\n", SHAPES);
    snprintf(failed, sizeof failed, "%sexport total :: function(item shape) float {\n    return item.area()\n}\n\nexport main :: function() int {\n    held := square { .side = 2.0 }\n    return if total(held) > 3.0 then missing else 0\n}\n", SHAPES);
    snprintf(typed, sizeof typed,
             "%sexport holder :: struct { one ?shape, many []shape }\n\nexport first :: function(given holder) ?shape {\n    return given.one\n}\n\n"
             "export main :: function() int {\n    given := holder{}\n    kept := first(given)\n    return given.many.length()\n}\n",
             SHAPES);
    const case_t CASES[] = {
        {"a conversion and a member call", valid, "", semantic::status_t::unsupported},
        {"an unbuilt part beside an error", failed, "E0202 main.pyco:22 `missing`\n", semantic::status_t::failed},
        // `square` is converted nowhere, so its methods are W0203's: only a conversion uses what satisfies a member.
        {"an interface as a type", typed, "W0203 main.pyco:8 `area`\nW0203 main.pyco:12 `grow`\n", semantic::status_t::unsupported},
    };
    for (const case_t &one : CASES)
    {
        const program_file_t files[] = {{"main.pyco", one.text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        bool listed = lists_as(context, &compiled, one.listing, one.name);
        bool status = compiled.model.status == one.status && (one.status != semantic::status_t::unsupported || same_text(semantic::feature_name(compiled.model.feature), "interfaces"));
        if (!listed || !status)
        {
            printf("    `%s` ends %s%s\n", one.name, compiled.model.status == semantic::status_t::unsupported ? "unsupported " : "otherwise",
                   compiled.model.status == semantic::status_t::unsupported ? semantic::feature_name(compiled.model.feature).data : "");
            test::fail_at(context, __FILE__, __LINE__, one.name);
        }
        destroy_program(&compiled);
    }
}

void satisfaction_is_checked_where_a_value_converts(test::context_t *context)
{
    // R8: one E1301 at the value, labelled with its type, a note for each member its methods do not meet: one missing,
    // one of another signature (both written), one `mutable` where the member is not, or the other way, and one that
    // exists but is not exported where the value converts (17 "Modules together"). A type that satisfies converts
    // quietly; its program ends `unsupported interfaces` until 02-2 builds the conversion.
    const char *const SHAPE = "export shape :: interface {\n    area :: function() float,\n    grow :: mutable function(factor float),\n}\n\n"
                              "export take :: function(item shape) float {\n    return item.area()\n}\n\n";
    char missing[1024];
    char different[1024];
    char mutable_wrong[1024];
    snprintf(missing, sizeof missing,
             "%sexport triangle :: struct { base float }\n\ntriangle.area :: function() float {\n    return this.base\n}\n\n"
             "export main :: function() int {\n    return if take(triangle{}) > 0.0 then 1 else 0\n}\n",
             SHAPE);
    snprintf(different, sizeof different,
             "%sexport triangle :: struct { base float }\n\ntriangle.area :: function() int {\n    return 1\n}\n\n"
             "triangle.grow :: mutable function(factor float) {\n    this.base *= factor\n}\n\n"
             "export main :: function() int {\n    return if take(triangle{}) > 0.0 then 1 else 0\n}\n",
             SHAPE);
    snprintf(mutable_wrong, sizeof mutable_wrong,
             "%sexport triangle :: struct { base float }\n\ntriangle.area :: mutable function() float {\n    return this.base\n}\n\n"
             "triangle.grow :: function(factor float) {\n    assert(factor > 0.0)\n}\n\n"
             "export main :: function() int {\n    return if take(triangle{}) > 0.0 then 1 else 0\n}\n",
             SHAPE);
    const program_case_t PROGRAMS[] = {
        _one("a member missing", missing,
             "E1301 main.pyco:17 `triangle{}`\n  label main.pyco:17 `triangle{}` this is `triangle`, which does not satisfy `shape`\n"
             "  note `triangle` has no method `grow`, which is `mutable function(float)`\n"),
        _one("a member of another signature", different,
             "E1301 main.pyco:21 `triangle{}`\n  label main.pyco:21 `triangle{}` this is `triangle`, which does not satisfy `shape`\n"
             "  note `triangle.area` is `function() int`, and the member is `function() float`\n"),
        _one("`mutable` where the member is not, and not where it is", mutable_wrong,
             "E1301 main.pyco:21 `triangle{}`\n  label main.pyco:21 `triangle{}` this is `triangle`, which does not satisfy `shape`\n"
             "  note `triangle.area` is `mutable function() float`, and the member is `function() float`\n"
             "  note `triangle.grow` is `function(float)`, and the member is `mutable function(float)`\n"),
        {.name = "a method not exported",
         .files = {{"main.pyco", "import shapes { rectangle }\n\nexport measurable :: interface { area :: function() int }\n\nexport take :: function(item measurable) int {\n    return 1\n}\n\n"
                                 "export main :: function() int {\n    return take(rectangle { .width = 2 })\n}\n"},
                   {"shapes.pyco", "export rectangle :: struct { width int }\n\nrectangle.area :: function() int {\n    return this.width\n}\n"}},
         .count = 2,
         .listing = "E1301 main.pyco:10 `rectangle { .width = 2 }`\n  label main.pyco:10 `rectangle { .width = 2 }` this is `rectangle`, which does not satisfy `measurable`\n"
                    "  note `rectangle.area` exists but is not exported\nW0203 shapes.pyco:3 `area`\n"},
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void member_calls_are_checked_as_method_calls(test::context_t *context)
{
    // R6, R8: a member is found by its name (E0604 with the nearest member), its arguments counted (E0505, labelled at
    // the member) and typed (E0506, labelled at its parameter) against its signature, and a `mutable` member called on
    // an assignable value alone (E0609 on a call's result).
    struct member_case_t
    {
        const char *name;
        const char *body;
        const char *listing;
    };
    const member_case_t CASES[] = {
        {"a name it does not have", "    return item.aera()\n", "E0604 main.pyco:8 `aera`\n  note the nearest member is `area`\n"},
        {"an argument too many", "    return item.area(1.0)\n", "E0505 main.pyco:8 `item.area(1.0)`\n  label main.pyco:2 `area` defined here\n"},
        {"an argument of another type", "    return item.scaled(\"two\")\n", "E0506 main.pyco:8 `\"two\"`\n  label main.pyco:4 `factor` this parameter takes `float`\n"},
        {"a `mutable` member on a call's result", "    same(item).grow(2.0)\n    return 1.0\n", "E0609 main.pyco:8 `same(item)`\n"},
        {"a member called rightly", "    return item.scaled(2.0) + item.area()\n", ""},
    };
    for (const member_case_t &one : CASES)
    {
        char text[1024];
        snprintf(text, sizeof text,
                 "export shape :: interface {\n    area :: function() float,\n    grow :: mutable function(factor float),\n    scaled :: function(factor float) float,\n}\n\n"
                 "export use :: function(item shape) float {\n%s}\n\nexport same :: function(item shape) shape {\n    return item\n}\n\nexport main :: function() int {\n    return 1\n}\n",
                 one.body);
        const program_case_t PROGRAMS[] = {_one(one.name, text, one.listing)};
        run_programs(context, PROGRAMS, 1, "main", __FILE__, __LINE__);
    }
}
