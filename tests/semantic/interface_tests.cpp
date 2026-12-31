// tests/semantic/interface_tests.cpp - interfaces in the checker (13, plans/006-abstraction 02): definitions and their
// members (R9), and what the layers below the checker do not build yet ending a program with no error `unsupported`
// while an error example is judged by its own codes. The examples of 13 are the spec suite's; these hold what no
// example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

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

void interface_programs_compile_with_their_conversions(test::context_t *context)
{
    // A program with no error that uses an interface compiles (plans/006-abstraction 02-2), with no diagnostic from a
    // conversion or a member call, and the methods a conversion's table calls used; one with an error ends `failed` by
    // that error alone. The interface's name is a type wherever a type goes: a parameter's, a result's, a field's, an
    // element's and an optional's.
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
    // AQ426: the conversion written out, `shape(held)` (R9), and an `if` and a `match` expression whose arms are two
    // types that satisfy the interface its place expects (R19), each converted, never E0607, E0418 or E0708.
    char written[1536];
    char arms[1536];
    char matched[1536];
    snprintf(written, sizeof written, "%sexport main :: function() int {\n    held := square { .side = 2.0 }\n    item := shape(held)\n    return if item.area() > 3.0 then 1 else 0\n}\n", SHAPES);
    snprintf(arms, sizeof arms,
             "%sexport line :: struct { length float }\n\nline.area :: function() float {\n    return 0.0\n}\n\nline.grow :: mutable function(factor float) {\n    this.length *= factor\n}\n\n"
             "export pick :: function(wide bool) shape {\n    return if wide then square { .side = 2.0 } else line { .length = 1.0 }\n}\n\n"
             "export main :: function() int {\n    return if pick(true).area() > 3.0 then 1 else 0\n}\n",
             SHAPES);
    snprintf(matched, sizeof matched,
             "%sexport line :: struct { length float }\n\nline.area :: function() float {\n    return 0.0\n}\n\nline.grow :: mutable function(factor float) {\n    this.length *= factor\n}\n\n"
             "export pick :: function(k int) shape {\n    return match k {\n        0 => square { .side = 2.0 }\n        _ => line { .length = 1.0 }\n    }\n}\n\n"
             "export main :: function() int {\n    return if pick(0).area() > 3.0 then 1 else 0\n}\n",
             SHAPES);
    const case_t CASES[] = {
        {"a conversion and a member call", valid, "", semantic::status_t::compiled},
        {"the conversion written out (AQ426)", written, "", semantic::status_t::compiled},
        {"an `if` expression's arms of two types converted (AQ426)", arms, "", semantic::status_t::compiled},
        {"a `match` expression's arms of two types converted (AQ426)", matched, "", semantic::status_t::compiled},
        {"a part beside an error", failed, "E0202 main.pyco:22 `missing`\n", semantic::status_t::failed},
        // `square` is converted nowhere, so its methods are W0203's: only a conversion uses what satisfies a member.
        {"an interface as a type", typed, "W0203 main.pyco:8 `area`\nW0203 main.pyco:12 `grow`\nW0201 main.pyco:24 `kept`\n", semantic::status_t::compiled},
    };
    for (const case_t &one : CASES)
    {
        const program_file_t files[] = {{"main.pyco", one.text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        bool listed = lists_as(context, &compiled, one.listing, one.name);
        bool status = compiled.model.status == one.status;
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
    // quietly and compiles.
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

// The interface and its satisfying struct the cases below share, then `holder`, which holds one in a field.
static const char *const _MEASURED = "export measured :: interface {\n    size :: function() int,\n}\n\n"
                                     "export line :: struct { length int }\n\n"
                                     "line.size :: function() int {\n    return this.length\n}\n\n"
                                     "export holder :: struct { item measured, tag int }\n\n";

void a_type_holding_an_interface_has_no_default(test::context_t *context)
{
    // R10 (AQ428): a struct holding an interface value in a field compiles where a literal gives that field; `T{}` of
    // it, a literal that leaves the field out, `[N]T{}` of it, an interface's own `T{}`, a distinct type of it and an
    // enum whose first case's payload holds one are E0615, labelled at the place, its note naming the field; a local
    // declared with the type alone is E0205 with no fix and a note. `[]T{}`, `?T{}` and a map keep their defaults.
    struct body_case_t
    {
        const char *name;
        const char *body;
        const char *listing;
    };
    const body_case_t CASES[] = {
        {"a literal that gives the field", "    held := holder{ .item = line{ .length = 3 }, .tag = 1 }\n    return held.item.size() + held.tag\n", ""},
        {"`T{}` of it", "    held := holder{}\n    return held.tag\n",
         "E0615 main.pyco:14 `holder{}`\n  label main.pyco:14 `holder{}` a default value is needed here\n  note `holder.item` is `measured`, an interface, which has no default value\n"},
        {"a literal that leaves the field out", "    held := holder{ .tag = 1 }\n    return held.tag\n",
         "E0615 main.pyco:14 `holder{ .tag = 1 }`\n  label main.pyco:14 `holder{ .tag = 1 }` a default value is needed here\n"
         "  note `holder.item` is `measured`, an interface, which has no default value\n"},
        {"`[N]T{}` of it", "    held := [2]holder{}\n    return held.length()\n",
         "E0615 main.pyco:14 `[2]holder{}`\n  label main.pyco:14 `[2]holder{}` a default value is needed here\n"
         "  note `[2]holder[_].item` is `measured`, an interface, which has no default value\n"},
        {"an interface's `T{}`", "    held := measured{}\n    return held.size()\n",
         "E0615 main.pyco:14 `measured{}`\n  label main.pyco:14 `measured{}` a default value is needed here\n  note `measured` is an interface, which has no default value: a value converts to it\n"},
        {"a local declared with its type alone", "    held: holder\n    return 1\n", "E0205 main.pyco:14 `held: holder`\n  note `holder` has no default value, so the local is declared with one: `held := value`\n"},
        // `maybe == none` asks whether it is empty (08), which any optional answers (R20).
        {"its containers keep their defaults", "    many := []holder{}\n    maybe := ?holder{}\n    keyed := [string: holder]{}\n    return many.length() + keyed.length() + (if maybe == none then 1 else 0)\n",
         "W0203 main.pyco:7 `size`\n"},
    };
    for (const body_case_t &one : CASES)
    {
        char text[2048];
        snprintf(text, sizeof text, "%sexport main :: function() int {\n%s}\n", _MEASURED, one.body);
        const program_case_t PROGRAMS[] = {_one(one.name, text, one.listing)};
        run_programs(context, PROGRAMS, 1, "main", __FILE__, __LINE__);
    }
    char distinct[2048];
    char enumeration[2048];
    snprintf(distinct, sizeof distinct, "%sexport kept :: distinct holder\n\nexport main :: function() int {\n    held := kept{}\n    return held.tag\n}\n", _MEASURED);
    snprintf(enumeration, sizeof enumeration,
             "%sexport first_held :: enum {\n    some(item measured),\n    nothing,\n}\n\nexport main :: function() int {\n    held := first_held{}\n    return if held is .nothing then 1 else 0\n}\n", _MEASURED);
    const program_case_t PROGRAMS[] = {
        _one("a distinct type of it", distinct, "E0615 main.pyco:16 `kept{}`\n  label main.pyco:16 `kept{}` a default value is needed here\n  note `kept.item` is `measured`, an interface, which has no default value\n"),
        _one("an enum whose first case holds one", enumeration,
             "E0615 main.pyco:19 `first_held{}`\n  label main.pyco:19 `first_held{}` a default value is needed here\n  note `first_held.some.item` is `measured`, an interface, which has no default value\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_value_holding_an_interface_has_no_equality_or_text(test::context_t *context)
{
    // R20 (AQ431): `==` and `!=` of a type that is or holds an interface value are E0302, an array's `contains` and
    // `index_of` of such elements E0302 at the method, and an interpolation of one E1004, each note naming the place it
    // holds one; a constant or a field default holding one is E1803 (AQ436).
    struct body_case_t
    {
        const char *name;
        const char *body;
        const char *listing;
    };
    const body_case_t CASES[] = {
        {"`==` of a struct that holds one", "    one := holder{ .item = line{ .length = 1 }, .tag = 1 }\n    return if one == one then 1 else 0\n",
         "E0302 main.pyco:15 `one == one`\n  note `holder` holds `measured` at `.item`, and an interface value has no `==`\n"},
        {"`!=` of arrays of them", "    items := []measured{}\n    other := items\n    return if items != other then 1 else 0\n",
         "E0302 main.pyco:16 `items != other`\n  note `[]measured` holds `measured` at `[_]`, and an interface value has no `==`\n"},
        {"`contains` of such elements", "    items := []holder{}\n    one := holder{ .item = line{ .length = 1 }, .tag = 1 }\n    return if items.contains(one) then 1 else 0\n",
         "E0302 main.pyco:16 `contains`\n  note `holder` holds `measured` at `.item`, and an interface value has no `==`\n"},
        {"an interface value interpolated", "    item := measured(line{ .length = 1 })\n    text := \"{item}\"\n    return text.length()\n",
         "E1004 main.pyco:15 `item`\n  note `measured` is an interface value, which has no text form\n"},
        {"a struct holding one interpolated", "    one := holder{ .item = line{ .length = 1 }, .tag = 1 }\n    text := \"{one}\"\n    return text.length()\n",
         "E1004 main.pyco:15 `one`\n  note `holder` holds `measured` at `.item`, and an interface value has no text form\n"},
    };
    for (const body_case_t &one : CASES)
    {
        char text[2048];
        snprintf(text, sizeof text, "%sexport main :: function() int {\n%s}\n", _MEASURED, one.body);
        const program_case_t PROGRAMS[] = {_one(one.name, text, one.listing)};
        run_programs(context, PROGRAMS, 1, "main", __FILE__, __LINE__);
    }
    char constant[2048];
    char field_default[2048];
    snprintf(constant, sizeof constant, "%sHELD :: measured(line{ .length = 1 })\n\nexport main :: function() int {\n    return HELD.size()\n}\n", _MEASURED);
    snprintf(field_default, sizeof field_default,
             "%sexport kept :: struct { item measured = line{ .length = 1 }, tag int }\n\nexport main :: function() int {\n    held := kept{ .item = line{ .length = 2 }, .tag = 1 }\n    return held.tag\n}\n", _MEASURED);
    const program_case_t PROGRAMS[] = {
        _one("a constant of one", constant, "E1803 main.pyco:13 `measured(line{ .length = 1 })`\n  note `measured` is an interface value, which has no constant form\n"),
        _one("a field default of one", field_default, "E1803 main.pyco:13 `line{ .length = 1 }`\n  note `measured` is an interface value, which has no constant form\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void distinct_interfaces_and_written_conversions_convert_by_their_rules(test::context_t *context)
{
    // R9, R21 (AQ430, AQ432): a distinct type of an interface converts to its base by its written conversion, also
    // where its own methods satisfy the base, and given where the base is expected is E1301 with the conversion's note;
    // toward another interface its own methods satisfy, it converts as any type does. A written conversion of what
    // converts to nothing, an untyped constant, an optional or a result, is E1301 at the argument (AQ433).
    const char *const HANDLE = "export handle :: distinct measured\n\n"
                               "handle.size :: function() int {\n    return 7\n}\n\n"
                               "export sized :: interface {\n    size :: function() int,\n}\n\n"
                               "export made :: function() line or string {\n    return line{ .length = 2 }\n}\n\n";
    struct body_case_t
    {
        const char *name;
        const char *body;
        const char *listing;
    };
    const body_case_t CASES[] = {
        // The handle's own `size` satisfies no interface it is defined over, so the first program calls none.
        {"to its base, written", "    held := handle(measured(line{ .length = 3 }))\n    back := measured(held)\n    return back.size()\n", "W0203 main.pyco:15 `size`\n"},
        {"to its base, unwritten", "    held := handle(measured(line{ .length = 3 }))\n    items := [measured(line{ .length = 1 }), held]\n    return items.length()\n",
         "E1301 main.pyco:29 `held`\n  label main.pyco:29 `held` this is `handle`, which does not satisfy `measured`\n"
         "  note `handle` is defined over `measured` and becomes one by its conversion, `measured(value)`\n"},
        {"to another interface", "    held := handle(measured(line{ .length = 3 }))\n    other := sized(held)\n    return other.size()\n", ""},
        {"an untyped constant written as one", "    held := measured(5)\n    return held.size()\n",
         "E1301 main.pyco:28 `5`\n  label main.pyco:28 `5` this is `int`, which does not satisfy `measured`\n  note `int` has no method `size`, which is `function() int`\n"},
        {"an optional written as one", "    maybe := ?line{}\n    held := measured(maybe)\n    return held.size()\n",
         "E1301 main.pyco:29 `maybe`\n  label main.pyco:29 `maybe` this is `?line`, which does not satisfy `measured`\n  note `?line` has no method `size`, which is `function() int`\n"},
        {"a result written as one", "    held := measured(made())\n    return held.size()\n",
         "E1301 main.pyco:28 `made()`\n  label main.pyco:28 `made()` this is `line or string`, which does not satisfy `measured`\n"
         "  note `line or string` has no method `size`, which is `function() int`\n"},
    };
    for (const body_case_t &one : CASES)
    {
        char text[2048];
        snprintf(text, sizeof text, "%s%sexport main :: function() int {\n%s}\n", _MEASURED, HANDLE, one.body);
        const program_case_t PROGRAMS[] = {_one(one.name, text, one.listing)};
        run_programs(context, PROGRAMS, 1, "main", __FILE__, __LINE__);
    }
}

void an_interface_value_is_laid_out_as_two_words(test::context_t *context)
{
    // AQ439: an interface value is two words at alignment 8, one level deep whatever it holds, as the block lays its
    // record out, so E9915 judges a fixed array of them by their bytes, bare and inside an optional (the checker laid
    // one out in no bytes), and E9918 counts its level: a chain of 64 structs whose first holds one is 65 deep.
    char chain[8192] = "export measured :: interface {\n    size :: function() int,\n}\n\ns0 :: struct { item measured, x int }\n";
    for (uint32_t index = 1; index < 64; index++)
    {
        char link[64];
        snprintf(link, sizeof link, "s%u :: struct { held s%u, y int }\n", index, index - 1);
        strncat(chain, link, sizeof chain - strlen(chain) - 1);
    }
    strncat(chain, "\nexport main :: function() int {\n    return 0\n}\n", sizeof chain - strlen(chain) - 1);
    const program_case_t PROGRAMS[] = {
        _one("a fixed array of them in an optional", "export measured :: interface {\n    size :: function() int,\n}\n\nexport holder :: struct { items [100000000]?measured, tag int }\n\nexport main :: function() int {\n    return 0\n}\n",
             "E9915 main.pyco:5 `holder`\n"),
        _one("a fixed array of them", "export measured :: interface {\n    size :: function() int,\n}\n\nexport holder :: struct { items [140000000]measured, tag int }\n\nexport main :: function() int {\n    return 0\n}\n",
             "E9915 main.pyco:5 `holder`\n"),
        _one("a chain whose first holds one", chain, "E9918 main.pyco:68 `s63`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void built_in_methods_are_judged_as_members(test::context_t *context)
{
    // R16 (U1): a built-in type's method meets a member by its signature, the form the member's types choose (an index
    // of any integer type), `mutable` exactly where it writes, and what it needs: E1301's note gives the method's
    // signature beside the member's, or what it needs of its elements (`contains`'s `==`, `sort`'s order). A distinct
    // array keeps no methods (16); a vector has none; a span and a function value are E1103, since converting one
    // would store it.
    struct body_case_t
    {
        const char *name;
        const char *interface;
        const char *body;
        const char *listing;
    };
    const body_case_t CASES[] = {
        {"another index type than the member's", "has :: interface {\n    contains :: function(value int64) bool,\n}\n\n", "    item := has([1, 2])\n    return if item.contains(1) then 1 else 0\n",
         "E1301 main.pyco:18 `[1, 2]`\n  label main.pyco:18 `[1, 2]` this is `[]int`, which does not satisfy `has`\n  note `[]int.contains` is `function(int) bool`, and the member is `function(int64) bool`\n"},
        {"`contains` of elements with no `==`", "has :: interface {\n    contains :: function(value measured) bool,\n}\n\n",
         "    items := []measured{}\n    item := has(items)\n    return items.length()\n",
         "E1301 main.pyco:19 `items`\n  label main.pyco:19 `items` this is `[]measured`, which does not satisfy `has`\n  note `[]measured.contains` is `function(measured) bool`, which needs its elements' `==`\n"},
        {"`sort` of elements no order holds", "sorts :: interface {\n    sort :: mutable function(),\n}\n\n", "    item := sorts([true, false])\n    return 1\n",
         "E1301 main.pyco:18 `[true, false]`\n  label main.pyco:18 `[true, false]` this is `[]bool`, which does not satisfy `sorts`\n  note `[]bool.sort` is `mutable function()`, which needs its elements or its keys ordered\n"},
        {"`sum` of elements `+` doesn't add", "adds :: interface {\n    sum :: function() string,\n}\n\n", "    item := adds([\"a\"])\n    return item.sum().length()\n",
         "E1301 main.pyco:18 `[\"a\"]`\n  label main.pyco:18 `[\"a\"]` this is `[]string`, which does not satisfy `adds`\n  note `[]string.sum` is `function() string`, which needs elements that `+` adds\n"},
        {"`min` of elements `min(a, b)` doesn't take", "least :: interface {\n    min :: function() ?bool,\n}\n\n", "    item := least([2]bool{})\n    return 1\n",
         "E1301 main.pyco:18 `[2]bool{}`\n  label main.pyco:18 `[2]bool{}` this is `[2]bool`, which does not satisfy `least`\n  note `[2]bool.min` is `function() ?bool`, which needs elements that `min(a, b)` takes\n"},
        {"`max` of no optional", "most :: interface {\n    max :: function() int,\n}\n\n", "    item := most([1])\n    return item.max()\n",
         "E1301 main.pyco:18 `[1]`\n  label main.pyco:18 `[1]` this is `[]int`, which does not satisfy `most`\n  note `[]int.max` is `function() ?int`, and the member is `function() int`\n"},
        {"`fill` where the member is not `mutable`", "fills :: interface {\n    fill :: function(value int),\n}\n\n", "    item := fills([1])\n    return 1\n",
         "E1301 main.pyco:18 `[1]`\n  label main.pyco:18 `[1]` this is `[]int`, which does not satisfy `fills`\n  note `[]int.fill` is `mutable function(int)`, and the member is `function(int)`\n"},
        {"`push` where the member is not `mutable`", "pushes :: interface {\n    push :: function(value int),\n}\n\n", "    item := pushes([1])\n    return 1\n",
         "E1301 main.pyco:18 `[1]`\n  label main.pyco:18 `[1]` this is `[]int`, which does not satisfy `pushes`\n  note `[]int.push` is `mutable function(int)`, and the member is `function(int)`\n"},
        {"`last` of an array of results", "fault :: enum { worse }\n\ntail :: interface {\n    last :: function() ?int,\n}\n\n",
         "    rows := [](int or fault){}\n    item := tail(rows)\n    return item.last() ?? 0\n",
         "E1301 main.pyco:21 `rows`\n  label main.pyco:21 `rows` this is `[](int or fault)`, which does not satisfy `tail`\n  note `[](int or fault).last` is `function() ?(int or fault)`, and the member is `function() ?int`\n"},
        {"a distinct array's", "sized :: interface {\n    length :: function() int,\n}\n\nrow :: distinct []int\n\n", "    item := sized(row([1]))\n    return item.length()\n",
         "E1301 main.pyco:20 `row([1])`\n  label main.pyco:20 `row([1])` this is `row`, which does not satisfy `sized`\n  note `row` has no method `length`, which is `function() int`\n"},
        {"a vector's", "sized :: interface {\n    length :: function() int,\n}\n\n", "    item := sized(vec3(1.0, 2.0, 3.0))\n    return item.length()\n",
         "E1301 main.pyco:18 `vec3(1.0, 2.0, 3.0)`\n  label main.pyco:18 `vec3(1.0, 2.0, 3.0)` this is `vec3`, which does not satisfy `sized`\n  note `vec3` has no method `length`, which is `function() int`\n"},
        {"an index of any integer type", "removes :: interface {\n    remove :: mutable function(index uint16) int,\n}\n\n", "    item := removes([1, 2])\n    return item.remove(0)\n", "W0203 main.pyco:7 `size`\n"},
    };
    for (const body_case_t &one : CASES)
    {
        char text[2048];
        snprintf(text, sizeof text, "%s%sexport main :: function() int {\n%s}\n", _MEASURED, one.interface, one.body);
        const program_case_t PROGRAMS[] = {_one(one.name, text, one.listing)};
        run_programs(context, PROGRAMS, 1, "main", __FILE__, __LINE__);
    }
    char span[2048];
    char function_value[2048];
    snprintf(span, sizeof span, "%ssized :: interface {\n    length :: function() int,\n}\n\nexport count :: function(&items span[int]) int {\n    item := sized(items)\n    return item.length()\n}\n\n"
             "export main :: function() int {\n    return count([1, 2])\n}\n", _MEASURED);
    snprintf(function_value, sizeof function_value, "%ssized :: interface {\n    length :: function() int,\n}\n\nexport main :: function() int {\n    item := sized(function() int { return 1 })\n    return item.length()\n}\n", _MEASURED);
    const program_case_t PROGRAMS[] = {
        _one("a span", span, "E1103 main.pyco:18 `items`\n  label main.pyco:18 `items` converted to an interface\n"),
        _one("a function value", function_value,
             "E1103 main.pyco:18 `function() int { return 1 }`\n  label main.pyco:18 `function() int { return 1 }` an inline function stands only as an argument of a function type\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_interface_reference_parameter_takes_its_value_by_its_mode(test::context_t *context)
{
    // R18 (U3): a `&mutable` parameter of an interface type takes an interface path alone, a value of a type that
    // satisfies it E0506 as a `T` given to a `&mutable ?T` is; a `&` parameter takes the conversion's temporary, as a
    // by-value parameter takes the conversion.
    char reading[2048];
    char writing[2048];
    snprintf(reading, sizeof reading, "%sexport measure :: function(&item measured) int {\n    return item.size()\n}\n\nexport main :: function() int {\n    held := line{ .length = 4 }\n    return measure(held)\n}\n", _MEASURED);
    snprintf(writing, sizeof writing,
             "%sexport replace :: function(&mutable item measured) int {\n    item = line{ .length = 9 }\n    return item.size()\n}\n\n"
             "export main :: function() int {\n    held := line{ .length = 4 }\n    kept := measured(held)\n    return replace(&mutable held) + replace(&mutable kept)\n}\n",
             _MEASURED);
    const program_case_t PROGRAMS[] = {
        _one("a `&` parameter given a value that satisfies it", reading, ""),
        _one("a `&mutable` parameter given one", writing,
             "E0506 main.pyco:21 `held`\n  label main.pyco:13 `item` this parameter takes `measured`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}
