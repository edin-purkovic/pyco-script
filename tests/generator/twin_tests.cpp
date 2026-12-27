// tests/generator/twin_tests.cpp - programs with generics held to the same program with every instance written out, and
// to themselves with their declarations in other orders (006/05 R12, 14, 02): the comparison of how two forms of a
// program end, the differences a rule of the specification lets stand, and the two cases that draw programs for it.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// ---- a drawn program's declarations ---------------------------------------------------------------------------------

// A declaration of a program's text: the name it stands under, a method under its type's, and its text, which ends
// where the next begins. The drawn programs write each at the start of a line, and nothing else there but a brace.
struct _declaration_t
{
    core::string_view_t name;
    uint32_t first;
    uint32_t end;
};

static bool _name_byte(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
}

static bool _digit(char byte)
{
    return byte >= '0' && byte <= '9';
}

static bool _declarations_of(core::string_view_t text, core::array_t<_declaration_t> *declarations)
{
    bool kept = true;
    for (uint32_t at = 0; at < text.length && kept; at++)
    {
        if ((at > 0 && text.data[at - 1] != '\n') || !_name_byte(text.data[at]))
        {
            continue;
        }
        uint32_t end = at;
        while (end < text.length && _name_byte(text.data[end]))
        {
            end++;
        }
        if (declarations->count > 0)
        {
            declarations->data[declarations->count - 1].end = at;
        }
        kept = core::push(declarations, _declaration_t{.name = core::slice(text, at, end), .first = at, .end = text.length});
    }
    return kept;
}

// What `name` was before an instance of it was written out: `ga` of `ga_4`, itself for any other.
static core::string_view_t _generic_name(core::string_view_t name)
{
    uint32_t digits = name.length;
    while (digits > 0 && _digit(name.data[digits - 1]))
    {
        digits--;
    }
    return digits < name.length && digits > 1 && name.data[digits - 1] == '_' ? core::slice(name, 0, digits - 1) : name;
}

static bool _written_out(core::string_view_t name)
{
    return _generic_name(name).length != name.length;
}

// One form of a program: its text, how it ended, and its declarations, each marked `in_error` when a report that a
// struct contains itself (E0603) stands in it or names it on the cycle.
struct _form_t
{
    core::string_view_t text;
    const oracle_report_t *report;
    core::array_t<_declaration_t> declarations;
    core::array_t<uint8_t> in_error;
};

static uint32_t _declaration_at(const _form_t &form, uint32_t offset)
{
    uint32_t index = 0;
    while (index < form.declarations.count && offset >= form.declarations.data[index].end)
    {
        index++;
    }
    return index;
}

static bool _form_of(const allocator_t *allocator, core::string_view_t text, const oracle_report_t *report, _form_t *form)
{
    *form = {.text = text, .report = report, .declarations = {.allocator = allocator}, .in_error = {.allocator = allocator}};
    bool kept = _declarations_of(text, &form->declarations) && core::resize(&form->in_error, form->declarations.count);
    for (uint32_t index = 0; index < report->places.count && kept; index++)
    {
        const error_place_t &place = report->places.data[index];
        uint32_t at = _declaration_at(*form, place.offset);
        if (place.code == static_cast<uint32_t>(diagnostics::code_t::e0603) && at < form->in_error.count)
        {
            form->in_error.data[at] = 1;
        }
    }
    return kept;
}

static void _destroy(_form_t *form)
{
    core::destroy(&form->declarations);
    core::destroy(&form->in_error);
}

// Marks each declaration that the one at `from` names, or one it names does, `from` with them. False when refused.
static bool _named_from(const allocator_t *allocator, const _form_t &form, uint32_t from, core::array_t<uint8_t> *marks)
{
    core::array_t<uint32_t> pending = {.allocator = allocator};
    bool kept = core::resize(marks, 0) && core::resize(marks, form.declarations.count) && core::push(&pending, from);
    if (kept)
    {
        marks->data[from] = 1;
    }
    while (pending.count > 0 && kept)
    {
        const _declaration_t &declaration = form.declarations.data[pending.data[--pending.count]];
        for (uint32_t at = declaration.first; at < declaration.end; at++)
        {
            uint32_t end = at;
            while (end < declaration.end && _name_byte(form.text.data[end]))
            {
                end++;
            }
            core::string_view_t name = core::slice(form.text, at, end);
            for (uint32_t index = 0; index < form.declarations.count && kept && name.length > 0; index++)
            {
                if (marks->data[index] == 0 && core::equal(form.declarations.data[index].name, name))
                {
                    marks->data[index] = 1;
                    kept = core::push(&pending, index);
                }
            }
            at = end > at ? end : at;
        }
    }
    core::destroy(&pending);
    return kept;
}

// ---- how two forms compare ------------------------------------------------------------------------------------------

enum class _twin_verdict_t : uint8_t
{
    alike = 0,
    by_rule,     // a rule of the specification lets the two end apart, `differences` says which
    passed_over, // a run its cap ended, or an allocator that refused
    apart,
};

// The differences a rule lets stand. In each but the last both forms report E0603 at the same structs, and what one
// form reports beyond the other is a cycle or what a constant's run ends with, where the rule puts it.
struct _differences_t
{
    // One mistake is reported once (diagnostics.md): an instance whose argument names a struct that contains itself is
    // in error with that struct, and so is what needs the instance. Its twin is a struct of its own, sound or with one
    // field in error, so what the twin's declarations reach through it is judged: a cycle, E0210, or a constant's run,
    // which the form with the instance in error does not make, E9903 or E1802.
    bool cycle_through_instance;
    bool run_through_instance;
    // A generic's own default is its own code, judged once at the generic (14), though each of its instances is in
    // error with a struct that contains itself. Its twin has those instances alone, whose defaults are quiet in error.
    bool own_default;
    // Nothing is made after a limit is passed (18), so an error that shows only with a constant left so waits until
    // E9903 is mended: a cycle closed through a value of it, or the trap of a run not made. Which constants come
    // before the limit follows the order they are met in, so with E9903 in both forms either may lack one (AQ698).
    bool after_limit;
};

static bool _run_ended(uint32_t code)
{
    return code == static_cast<uint32_t>(diagnostics::code_t::e9903) || code == static_cast<uint32_t>(diagnostics::code_t::e1802);
}

static bool _holds_code(const core::array_t<uint32_t> &codes, uint32_t code)
{
    bool held = false;
    for (uint32_t index = 0; index < codes.count && !held; index++)
    {
        held = codes.data[index] == code;
    }
    return held;
}

// Whether `form` reports that a declaration `name` contains itself, an instance written out taken for its generic when
// `instances`, and passed over otherwise.
static bool _in_error(const _form_t &form, core::string_view_t name, bool instances)
{
    bool found = false;
    for (uint32_t index = 0; index < form.in_error.count && !found; index++)
    {
        core::string_view_t own = form.declarations.data[index].name;
        found = form.in_error.data[index] != 0 && _written_out(own) == instances && core::equal(instances ? _generic_name(own) : own, name);
    }
    return found;
}

// Whether both forms report E0603 at the same structs, and at one at least. An instance on a cycle has no declaration
// in the form with generics, which names the plain structs there, so those are compared; a generic named there, one
// that holds an instance of itself, has an instance named in the twin.
static bool _same_structs_in_error(const _form_t &generic, const _form_t &twin)
{
    uint32_t reported = 0;
    bool same = true;
    for (uint32_t index = 0; index < generic.in_error.count && same; index++)
    {
        core::string_view_t name = generic.declarations.data[index].name;
        reported += generic.in_error.data[index] != 0 ? 1 : 0;
        same = generic.in_error.data[index] == 0 || _in_error(twin, name, false) || _in_error(twin, name, true);
    }
    for (uint32_t index = 0; index < twin.in_error.count && same; index++)
    {
        core::string_view_t name = twin.declarations.data[index].name;
        same = twin.in_error.data[index] == 0 || _written_out(name) || _in_error(generic, name, false);
    }
    return same && reported > 0;
}

// Whether `twin`'s declaration at `from` names, itself or through others, an instance written out that so names a
// struct reported to contain itself.
static bool _reaches_instance_in_error(const allocator_t *allocator, const _form_t &twin, uint32_t from)
{
    core::array_t<uint8_t> named = {.allocator = allocator};
    core::array_t<uint8_t> held = {.allocator = allocator};
    bool reaches = false;
    bool kept = from < twin.declarations.count && _named_from(allocator, twin, from, &named);
    for (uint32_t index = 0; index < named.count && kept && !reaches; index++)
    {
        if (named.data[index] != 0 && _written_out(twin.declarations.data[index].name))
        {
            kept = _named_from(allocator, twin, index, &held);
            for (uint32_t other = 0; other < held.count && kept && !reaches; other++)
            {
                reaches = held.data[other] != 0 && twin.in_error.data[other] != 0;
            }
        }
    }
    core::destroy(&named);
    core::destroy(&held);
    return reaches;
}

// Whether `generic`'s declaration at `from` is a generic's, and each of its instances in `twin` names a struct
// reported to contain itself, one at least.
static bool _every_instance_in_error(const allocator_t *allocator, const _form_t &generic, uint32_t from, const _form_t &twin)
{
    if (from >= generic.declarations.count)
    {
        return false;
    }
    const _declaration_t &own = generic.declarations.data[from];
    bool every = own.first + own.name.length < generic.text.length && generic.text.data[own.first + own.name.length] == '[';
    uint32_t instances = 0;
    for (uint32_t index = 0; index < twin.declarations.count && every; index++)
    {
        core::string_view_t name = twin.declarations.data[index].name;
        if (_written_out(name) && core::equal(_generic_name(name), own.name))
        {
            instances++;
            every = _reaches_instance_in_error(allocator, twin, index);
        }
    }
    return every && instances > 0;
}

// How a program with generics and its twin compare.
static _twin_verdict_t _twins_compared(const allocator_t *allocator, const _form_t &generic, const _form_t &twin, _differences_t *differences)
{
    *differences = {};
    const oracle_report_t &first = *generic.report;
    const oracle_report_t &second = *twin.report;
    if (first.check == oracle_check_t::refused || second.check == oracle_check_t::refused)
    {
        return _twin_verdict_t::passed_over;
    }
    if (first.check == oracle_check_t::none && second.check == oracle_check_t::none)
    {
        bool same = first.trap == second.trap && first.results.count == second.results.count;
        for (uint32_t index = 0; index < first.results.count && same; index++)
        {
            same = first.results.data[index] == second.results.data[index];
        }
        return same ? _twin_verdict_t::alike : _twin_verdict_t::apart;
    }
    // A compile that ended with no error reported has code 0: a fault, which no pair may end in.
    if (first.check != oracle_check_t::diagnostic || second.check != oracle_check_t::diagnostic || first.code == 0 || second.code == 0)
    {
        return _twin_verdict_t::apart;
    }
    // Each error of a code the other form has not, held to the rule for its place.
    const _form_t *forms[2] = {&generic, &twin};
    const uint32_t LIMIT = static_cast<uint32_t>(diagnostics::code_t::e9903);
    bool limited = _holds_code(first.codes, LIMIT) && _holds_code(second.codes, LIMIT);
    uint32_t beyond = 0;
    uint32_t after_limit = 0;
    bool ruled = true;
    for (uint32_t form = 0; form < 2; form++)
    {
        for (uint32_t index = 0; index < forms[form]->report->places.count && ruled; index++)
        {
            const error_place_t &place = forms[form]->report->places.data[index];
            if (_holds_code(forms[1 - form]->report->codes, place.code))
            {
                continue;
            }
            beyond++;
            bool cycle = place.code == static_cast<uint32_t>(diagnostics::code_t::e0210);
            if (limited && (cycle || _run_ended(place.code)))
            {
                after_limit++; // E9903 itself is in both, so a run's end here is a trap
                continue;
            }
            uint32_t from = _declaration_at(*forms[form], place.offset);
            ruled = (cycle || _run_ended(place.code)) && (form == 0 ? _every_instance_in_error(allocator, generic, from, twin) : _reaches_instance_in_error(allocator, twin, from));
            differences->own_default = differences->own_default || form == 0;
            differences->cycle_through_instance = differences->cycle_through_instance || (form == 1 && cycle);
            differences->run_through_instance = differences->run_through_instance || (form == 1 && !cycle);
        }
    }
    if (beyond == 0)
    {
        return _twin_verdict_t::alike;
    }
    differences->after_limit = after_limit > 0;
    return ruled && (after_limit == beyond || _same_structs_in_error(generic, twin)) ? _twin_verdict_t::by_rule : _twin_verdict_t::apart;
}

void a_pairs_difference_is_seen(test::context_t *context)
{
    // The comparison of a_program_with_generics_ends_as_its_twin, held to pairs made for it: a value or a trap of its
    // own, a code only one form has, a fault, and the differences a rule lets stand, each beside the same difference
    // where the rule does not put it. An error is made at the declaration its name gives.
    static const char GENERIC[] = "s1 :: struct { held eb[s1] }\n\ns2 :: struct { held eb[s2] }\n\neb[T] :: enum { some(held T), none_of }\n\nbox[T] :: struct { held T, n int = c1() }\n\n"
                                  "row[T] :: struct { held T, n int = c1() }\n\nN1 :: c2()\n\nN2 :: c1()\n\nc1 :: function() int {\n    return N2\n}\n\nc2 :: function() int {\n    return box[s1]{}.n + row[int]{}.n + row[s1]{}.n\n}\n";
    static const char WRITTEN_OUT[] = "s1 :: struct { held eb_0 }\n\ns2 :: struct { held eb_1 }\n\neb_0 :: enum { some(held s1), none_of }\n\neb_1 :: enum { some(held s2), none_of }\n\n"
                                      "box_2 :: struct { held s1, n int = c1() }\n\nrow_3 :: struct { held int, n int = c1() }\n\nrow_4 :: struct { held s1, n int = c1() }\n\n"
                                      "N1 :: c2()\n\nN2 :: c1()\n\nc1 :: function() int {\n    return N2\n}\n\nc2 :: function() int {\n    return box_2{}.n + row_3{}.n + row_4{}.n\n}\n";
    struct error_t
    {
        uint32_t code; // 0 for none
        const char *at;
    };
    struct made_t
    {
        const char *name;
        oracle_check_t checks[2];
        ir::trap_t traps[2];
        uint64_t results[2];
        error_t errors[2][2];
        _twin_verdict_t verdict;
    };
    const oracle_check_t RAN = oracle_check_t::none;
    const oracle_check_t ERRED = oracle_check_t::diagnostic;
    const ir::trap_t NONE = ir::trap_t::none;
    const uint32_t CYCLE = static_cast<uint32_t>(diagnostics::code_t::e0210);
    const uint32_t HOLDS_ITSELF = static_cast<uint32_t>(diagnostics::code_t::e0603);
    const uint32_t MISMATCH = static_cast<uint32_t>(diagnostics::code_t::e0301);
    const uint32_t RUN_ENDED = static_cast<uint32_t>(diagnostics::code_t::e9903);
    const uint32_t RUN_TRAPPED = static_cast<uint32_t>(diagnostics::code_t::e1802);
    const _twin_verdict_t ALIKE = _twin_verdict_t::alike;
    const _twin_verdict_t RULED = _twin_verdict_t::by_rule;
    const _twin_verdict_t APART = _twin_verdict_t::apart;
    const made_t MADE[] = {
        {"one value", {RAN, RAN}, {NONE, NONE}, {7, 7}, {}, ALIKE},
        {"two values", {RAN, RAN}, {NONE, NONE}, {7, 8}, {}, APART},
        {"a trap in one", {RAN, RAN}, {NONE, ir::trap_t::integer_overflow}, {7, 7}, {}, APART},
        {"one refused", {RAN, ERRED}, {NONE, NONE}, {7, 0}, {{}, {{CYCLE, "N2"}}}, APART},
        {"one code", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{CYCLE, "N2"}}, {{CYCLE, "c1"}}}, ALIKE},
        {"two codes in another order", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{CYCLE, "N2"}, {MISMATCH, "c2"}}, {{MISMATCH, "c2"}, {CYCLE, "N2"}}}, ALIKE},
        {"a code the twin has not", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{CYCLE, "N2"}, {MISMATCH, "c2"}}, {{CYCLE, "N2"}}}, APART},
        {"a code the twin alone has, where a run would pass", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}}, {{HOLDS_ITSELF, "s1"}, {MISMATCH, "N1"}}}, APART},
        {"a cycle the twin alone has", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{MISMATCH, "c2"}}, {{MISMATCH, "c2"}, {CYCLE, "box_2"}}}, APART},
        {"the same at an instance of a struct that contains itself", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}}, {{HOLDS_ITSELF, "s1"}, {CYCLE, "box_2"}}}, RULED},
        {"the same at an instance of another type", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}}, {{HOLDS_ITSELF, "s1"}, {CYCLE, "row_3"}}}, APART},
        {"the same, another struct containing itself in each", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s2"}}, {{HOLDS_ITSELF, "s1"}, {CYCLE, "box_2"}}}, APART},
        {"a run's end the twin alone has", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{MISMATCH, "c2"}}, {{MISMATCH, "c2"}, {RUN_ENDED, "N1"}}}, APART},
        {"the same at a constant that reaches such an instance", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}}, {{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "N1"}}}, RULED},
        {"the same, a trap, the instance alone on the twin's cycle", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "eb"}}, {{HOLDS_ITSELF, "eb_0"}, {RUN_TRAPPED, "N1"}}}, RULED},
        {"the same, the generic reported and no instance of it", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "row"}}, {{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "N1"}}}, APART},
        {"the same at a constant that reaches none", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}}, {{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "N2"}}}, APART},
        {"a run's end the generic alone has", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{MISMATCH, "c2"}, {RUN_ENDED, "box"}}, {{MISMATCH, "c2"}}}, APART},
        {"the same at a default, each instance in error", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "box"}}, {{HOLDS_ITSELF, "s1"}}}, RULED},
        {"the same at a default, one instance sound", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "row"}}, {{HOLDS_ITSELF, "s1"}}}, APART},
        {"the same at a constant", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "N1"}}, {{HOLDS_ITSELF, "s1"}}}, APART},
        {"another code there", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}, {MISMATCH, "box"}}, {{HOLDS_ITSELF, "s1"}}}, APART},
        {"a cycle one alone has, a limit passed in both", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{CYCLE, "N2"}, {RUN_ENDED, "N1"}}, {{RUN_ENDED, "N1"}}}, RULED},
        {"the same, a trap", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{RUN_ENDED, "N1"}}, {{RUN_ENDED, "N1"}, {RUN_TRAPPED, "N2"}}}, RULED},
        {"the same, another code", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{MISMATCH, "c2"}, {RUN_ENDED, "N1"}}, {{RUN_ENDED, "N1"}}}, APART},
        {"the same, the limit passed in one alone", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {{{HOLDS_ITSELF, "s1"}, {CYCLE, "N2"}}, {{HOLDS_ITSELF, "s1"}, {RUN_ENDED, "N1"}}}, APART},
        {"two faults", {ERRED, ERRED}, {NONE, NONE}, {0, 0}, {}, APART},
        {"two the checker does not support", {oracle_check_t::unsupported, oracle_check_t::unsupported}, {NONE, NONE}, {0, 0}, {}, APART},
        {"one refused by its allocator", {RAN, oracle_check_t::refused}, {NONE, NONE}, {7, 0}, {}, _twin_verdict_t::passed_over},
    };
    const core::string_view_t TEXTS[2] = {core::text(GENERIC), core::text(WRITTEN_OUT)};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MADE); index++)
    {
        const made_t &made = MADE[index];
        oracle_report_t reports[2] = {empty_report(context->allocator), empty_report(context->allocator)};
        _form_t forms[2] = {};
        for (uint32_t form = 0; form < 2; form++)
        {
            reports[form].check = made.checks[form];
            reports[form].trap = made.traps[form];
            reports[form].code = made.errors[form][0].code;
            PYCO_SCRIPT_REQUIRE(context, made.checks[form] != RAN || core::push(&reports[form].results, made.results[form]));
            _form_t shape = {};
            PYCO_SCRIPT_REQUIRE(context, _form_of(context->allocator, TEXTS[form], &reports[form], &shape));
            for (uint32_t at = 0; at < 2 && made.errors[form][at].code != 0; at++)
            {
                uint32_t place = UINT32_MAX;
                for (uint32_t declared = 0; declared < shape.declarations.count; declared++)
                {
                    place = core::equal(shape.declarations.data[declared].name, core::text(made.errors[form][at].at)) ? shape.declarations.data[declared].first : place;
                }
                PYCO_SCRIPT_REQUIRE(context, place != UINT32_MAX && core::push(&reports[form].codes, made.errors[form][at].code) && core::push(&reports[form].places, error_place_t{.code = made.errors[form][at].code, .offset = place}));
            }
            _destroy(&shape);
            PYCO_SCRIPT_REQUIRE(context, _form_of(context->allocator, TEXTS[form], &reports[form], &forms[form]));
        }
        _differences_t differences = {};
        _twin_verdict_t verdict = _twins_compared(context->allocator, forms[0], forms[1], &differences);
        if (verdict != made.verdict)
        {
            test::fail_at(context, __FILE__, __LINE__, made.name);
        }
        PYCO_SCRIPT_CHECK(context, verdict == made.verdict);
        for (uint32_t form = 0; form < 2; form++)
        {
            _destroy(&forms[form]);
            destroy(&reports[form]);
        }
    }
}

void a_program_with_generics_ends_as_its_twin(test::context_t *context)
{
    // 006, 14 (AQ540, AQ547 to AQ549): a program whose generic types name each other's instances ends as the same
    // program with every instance written out: refused with the same codes, or compiled, every engine alike, to the
    // same value. The codes are compared as a set, since a cycle through two instances is one report at their generic
    // and one at each of the twin's two structs. No drawn program meets a code that only a call of a generic has
    // (E1401 to E1403), nests instances to E9923's or E9924's depth, or prints a type's name, which differ by their
    // own rules. A pair that differs by the limit's rule tells nothing of generics, so a hundredth of them is the most.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 500);
    uint32_t only = test::input(context);
    uint32_t returned = 0;
    uint32_t refused = 0;
    uint32_t by_rule = 0;
    uint32_t cycles = 0;
    uint32_t runs = 0;
    uint32_t own_defaults = 0;
    uint32_t limits = 0;
    uint32_t passed_over = 0;
    uint32_t apart = 0;
    for (uint32_t input = 0; input < count && apart < 8; input++)
    {
        test::random_t drawn = {.state = test::next(&random)};
        if (only != test::NO_INPUT && input != only)
        {
            continue;
        }
        core::array_t<char> texts[2] = {{.allocator = context->allocator}, {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, generator::write_instances(&drawn, context->allocator, &texts[0], &texts[1]));
        generator::program_t programs[2] = {{.allocator = context->allocator}, {.allocator = context->allocator}};
        oracle_report_t reports[2] = {empty_report(context->allocator), empty_report(context->allocator)};
        for (uint32_t form = 0; form < 2; form++)
        {
            PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, {.data = texts[form].data, .length = texts[form].count}, &programs[form]));
            judge(context->allocator, &programs[form], &reports[form]);
        }
        _form_t forms[2] = {};
        for (uint32_t form = 0; form < 2; form++)
        {
            PYCO_SCRIPT_REQUIRE(context, _form_of(context->allocator, {.data = texts[form].data, .length = texts[form].count}, &reports[form], &forms[form]));
        }
        _differences_t differences = {};
        _twin_verdict_t verdict = _twins_compared(context->allocator, forms[0], forms[1], &differences);
        returned += verdict == _twin_verdict_t::alike && reports[0].check == oracle_check_t::none ? 1 : 0;
        refused += verdict == _twin_verdict_t::alike && reports[0].check != oracle_check_t::none ? 1 : 0;
        by_rule += verdict == _twin_verdict_t::by_rule ? 1 : 0;
        cycles += verdict == _twin_verdict_t::by_rule && differences.cycle_through_instance ? 1 : 0;
        runs += verdict == _twin_verdict_t::by_rule && differences.run_through_instance ? 1 : 0;
        own_defaults += verdict == _twin_verdict_t::by_rule && differences.own_default ? 1 : 0;
        limits += verdict == _twin_verdict_t::by_rule && differences.after_limit ? 1 : 0;
        passed_over += verdict == _twin_verdict_t::passed_over ? 1 : 0;
        if (verdict == _twin_verdict_t::apart)
        {
            apart++;
            printf("generics and their twin, seed %llu, input %u (--seed=%llu --input=%u) end apart\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input);
            for (uint32_t form = 0; form < 2; form++)
            {
                printf("%s: %s, trap %u, %u results, the first %llu\n%.*s", form == 0 ? "with generics" : "written out", oracle_check_name(reports[form].check), static_cast<uint32_t>(reports[form].trap), reports[form].results.count,
                       static_cast<unsigned long long>(reports[form].results.count > 0 ? reports[form].results.data[0] : 0), static_cast<int>(reports[form].detail.bytes.count), reports[form].detail.bytes.data);
                print_program(&programs[form]);
            }
            test::fail_at(context, __FILE__, __LINE__, "a program with generics ends as its twin");
        }
        for (uint32_t form = 0; form < 2; form++)
        {
            _destroy(&forms[form]);
            destroy(&reports[form]);
            generator::destroy(&programs[form]);
            core::destroy(&texts[form]);
        }
    }
    printf("pyco-script-generator-tests: generics beside their twins: %u pairs returned alike, %u were refused alike, %u differ by a rule (%u a cycle through an instance in error, %u a run through one, %u a generic's own default, %u an error past a limit), %u passed over, %u end apart\n", returned, refused, by_rule, cycles, runs, own_defaults, limits, passed_over, apart);
    // The draw's mix, over a sample: enough programs that compile, and enough that are refused.
    uint32_t judged = returned + refused + by_rule + apart;
    PYCO_SCRIPT_CHECK(context, judged < 100 || (returned * 8 > judged && refused * 8 > judged && passed_over * 20 < judged));
    PYCO_SCRIPT_CHECK(context, judged < 100 || limits * 100 <= judged);
}

void a_program_ends_alike_in_any_order(test::context_t *context)
{
    // 02 (006/05-1): declarations stand in any order, so a program ends the same with them reversed and shuffled, by
    // the comparison above with no rule's difference but the limit's, at most a hundredth of them. The programs are the
    // pairs' generic ones, whose lengths, defaults and constants need what stands anywhere.
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 300);
    uint32_t only = test::input(context);
    uint32_t returned = 0;
    uint32_t refused = 0;
    uint32_t limits = 0;
    uint32_t passed_over = 0;
    uint32_t apart = 0;
    const char *const ORDERS[3] = {"as written", "reversed", "shuffled"};
    for (uint32_t input = 0; input < count && apart < 8; input++)
    {
        test::random_t drawn = {.state = test::next(&random)};
        if (only != test::NO_INPUT && input != only)
        {
            continue;
        }
        core::array_t<char> twin = {.allocator = context->allocator};
        core::array_t<char> texts[3] = {{.allocator = context->allocator}, {.allocator = context->allocator}, {.allocator = context->allocator}};
        generator::program_t programs[3] = {{.allocator = context->allocator}, {.allocator = context->allocator}, {.allocator = context->allocator}};
        oracle_report_t reports[3] = {empty_report(context->allocator), empty_report(context->allocator), empty_report(context->allocator)};
        PYCO_SCRIPT_REQUIRE(context, generator::write_instances(&drawn, context->allocator, &texts[0], &twin));
        for (uint32_t order = 0; order < 3; order++)
        {
            PYCO_SCRIPT_REQUIRE(context, order == 0 || generator::write_in_order(&drawn, {.data = texts[0].data, .length = texts[0].count}, order == 1, &texts[order]));
            PYCO_SCRIPT_REQUIRE(context, program_of_text(context->allocator, {.data = texts[order].data, .length = texts[order].count}, &programs[order]));
            judge(context->allocator, &programs[order], &reports[order]);
            _form_t forms[2] = {};
            PYCO_SCRIPT_REQUIRE(context, _form_of(context->allocator, {.data = texts[0].data, .length = texts[0].count}, &reports[0], &forms[0]));
            PYCO_SCRIPT_REQUIRE(context, _form_of(context->allocator, {.data = texts[order].data, .length = texts[order].count}, &reports[order], &forms[1]));
            _differences_t differences = {};
            _twin_verdict_t verdict = order == 0 ? _twin_verdict_t::alike : _twins_compared(context->allocator, forms[0], forms[1], &differences);
            _destroy(&forms[0]);
            _destroy(&forms[1]);
            passed_over += verdict == _twin_verdict_t::passed_over ? 1 : 0;
            bool limit = verdict == _twin_verdict_t::by_rule && differences.after_limit && !differences.cycle_through_instance && !differences.run_through_instance && !differences.own_default;
            limits += limit ? 1 : 0;
            if (verdict != _twin_verdict_t::alike && verdict != _twin_verdict_t::passed_over && !limit)
            {
                apart++;
                printf("a program in two orders, seed %llu, input %u (--seed=%llu --input=%u), ends apart\n", static_cast<unsigned long long>(seed), input, static_cast<unsigned long long>(seed), input);
                for (uint32_t shown = 0; shown <= order; shown += order)
                {
                    printf("%s: %s, trap %u, %u results, the first %llu\n%.*s", ORDERS[shown], oracle_check_name(reports[shown].check), static_cast<uint32_t>(reports[shown].trap), reports[shown].results.count,
                           static_cast<unsigned long long>(reports[shown].results.count > 0 ? reports[shown].results.data[0] : 0), static_cast<int>(reports[shown].detail.bytes.count), reports[shown].detail.bytes.data);
                    print_program(&programs[shown]);
                }
                test::fail_at(context, __FILE__, __LINE__, "a program ends alike whatever order its declarations stand in");
                break;
            }
        }
        returned += reports[0].check == oracle_check_t::none ? 1 : 0;
        refused += reports[0].check == oracle_check_t::diagnostic ? 1 : 0;
        for (uint32_t order = 0; order < 3; order++)
        {
            destroy(&reports[order]);
            generator::destroy(&programs[order]);
            core::destroy(&texts[order]);
        }
        core::destroy(&twin);
    }
    printf("pyco-script-generator-tests: programs in three orders: %u returned, %u were refused, %u comparisons differ by an error past a limit, %u passed over, %u end apart\n", returned, refused, limits, passed_over, apart);
    PYCO_SCRIPT_CHECK(context, returned + refused < 100 || (returned * 8 > returned + refused && refused * 8 > returned + refused && passed_over * 20 < returned + refused));
    PYCO_SCRIPT_CHECK(context, returned + refused < 100 || limits * 100 <= returned + refused);
}
