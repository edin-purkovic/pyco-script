// tests/generator/module_tests.cpp - the module a program's host is drawn with (generator/host_module.h,
// plans/007-boundary 07-4): every kind of its functions called in every form that fits it; a module that does one thing
// otherwise than its table said found by the program; and a table written as text and read back.

#include "cases.h"

#include "generator/generator.h"
#include "oracle.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// Programs of the host family alone, as few of anything else as `main` allows.
static generator::options_t _hosted_alone()
{
    generator::options_t options = generator::HOSTED_OPTIONS;
    options.features = generator::FEATURE_HOST;
    options.byte_budget = 500;
    return options;
}

// Whether some function of the role can be called in the form.
static bool _pair_exists(drawn_module::role_t role, generator::host_form_t form)
{
    switch (role)
    {
    case drawn_module::role_t::function:
        return form != generator::host_form_t::interface;
    case drawn_module::role_t::method:
        return form != generator::host_form_t::valued;
    case drawn_module::role_t::getter:
        return form != generator::host_form_t::valued && form != generator::host_form_t::interface && form != generator::host_form_t::deferred;
    case drawn_module::role_t::event:
        return form == generator::host_form_t::locals || form == generator::host_form_t::fields || form == generator::host_form_t::elements || form == generator::host_form_t::looped;
    case drawn_module::role_t::setter: // called after its getter
    case drawn_module::role_t::raiser: // and these three by the twins and by the values
    case drawn_module::role_t::maker:
    case drawn_module::role_t::reader:
        return false;
    }
    return false;
}

void the_host_family_draws_every_pair(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    const generator::options_t options = _hosted_alone();
    uint64_t pairs[generator::HOST_ROLE_COUNT][generator::HOST_FORM_COUNT] = {};
    constexpr uint32_t PROGRAMS = 4000;
    for (uint32_t input = 0; input < PROGRAMS; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        for (uint32_t role = 0; role < generator::HOST_ROLE_COUNT; role++)
        {
            for (uint32_t form = 0; form < generator::HOST_FORM_COUNT; form++)
            {
                pairs[role][form] += program.host_pairs[role][form];
            }
        }
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: the host family over %u programs:", PROGRAMS);
    for (uint32_t role = 0; role < generator::HOST_ROLE_COUNT; role++)
    {
        for (uint32_t form = 0; form < generator::HOST_FORM_COUNT; form++)
        {
            const bool exists = _pair_exists(static_cast<drawn_module::role_t>(role), static_cast<generator::host_form_t>(form));
            if (exists)
            {
                printf(" %s %s %llu", generator::host_role_name(role), generator::host_form_name(form), static_cast<unsigned long long>(pairs[role][form]));
            }
            PYCO_SCRIPT_CHECK(context, exists == (pairs[role][form] > 0));
        }
    }
    printf("\n");
}

// One step of a function's that the program may reach, changed in the host's table alone: false where none fits.
static bool _changed(test::random_t *random, drawn_module::table_t *table)
{
    for (uint32_t turn = 0; turn < 400; turn++)
    {
        const drawn_module::function_t &function = table->functions[test::below(random, table->function_count)];
        if (function.result_count == 0 || !function.named || function.apart)
        {
            continue;
        }
        drawn_module::expression_t *at = &table->expressions[function.gives[test::below(random, function.result_count)]];
        while (at->count > 0 && test::below(random, 3) > 0)
        {
            at = &table->expressions[at->parts[test::below(random, at->count)]];
        }
        const drawn_module::kind_t kind = table->types[at->type].kind;
        if (at->node == drawn_module::node_t::literal && (kind == drawn_module::kind_t::boolean || kind == drawn_module::kind_t::int32 || kind == drawn_module::kind_t::uint8 || kind == drawn_module::kind_t::int64))
        {
            at->bits ^= 1;
            return true;
        }
        if (at->node == drawn_module::node_t::wrapping_add || at->node == drawn_module::node_t::least)
        {
            at->node = at->node == drawn_module::node_t::least ? drawn_module::node_t::most : drawn_module::node_t::wrapping_subtract;
            return true;
        }
    }
    return false;
}

void a_module_that_does_otherwise_is_found(test::context_t *context)
{
    // The program's text says what the module did when it was drawn, and the module then does one thing otherwise: the
    // twin beside the call says so. A step that no call of the program reaches changes nothing, about half of them.
    test::random_t random = {.state = test::seed(context)};
    const generator::options_t options = _hosted_alone();
    uint32_t planted = 0;
    uint32_t found = 0;
    for (uint32_t input = 0; input < 60; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program) && program.module.count == 1);
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        if (report.check != oracle_check_t::none)
        {
            printf("input %u: %s: %.*s\n", input, oracle_check_name(report.check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
            print_program(&program);
        }
        const bool whole = report.check == oracle_check_t::none;
        destroy(&report);
        PYCO_SCRIPT_CHECK(context, whole);
        if (whole && _changed(&random, program.module.data))
        {
            planted++;
            judge(context->allocator, &program, &report);
            found += report.check == oracle_check_t::holds ? 1 : 0;
            PYCO_SCRIPT_CHECK(context, report.check == oracle_check_t::holds || report.check == oracle_check_t::none);
            destroy(&report);
        }
        generator::destroy(&program);
        if (!whole)
        {
            break;
        }
    }
    printf("pyco-script-generator-tests: a module's step changed in %u programs, found by %u\n", planted, found);
    PYCO_SCRIPT_CHECK(context, planted > 40 && found > 10);
}

void a_call_that_raises_ends_its_program(test::context_t *context)
{
    // The last call of some raises the module's trap, by the module's function or by its twin, which asks the module
    // to: the program ends by that trap, unless one planted in what `main` does before it ends it first.
    test::random_t random = {.state = test::seed(context)};
    generator::options_t options = _hosted_alone();
    options.features |= generator::FEATURE_TRAPS;
    uint32_t raising = 0;
    uint32_t raised = 0;
    for (uint32_t input = 0; input < 400 && raising < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        if (program.host_raises)
        {
            oracle_report_t report = {};
            judge(context->allocator, &program, &report);
            const bool right = report.check == oracle_check_t::none && report.trap != ir::trap_t::none;
            if (!right)
            {
                printf("input %u: %s: %.*s\n", input, oracle_check_name(report.check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
                print_program(&program);
            }
            PYCO_SCRIPT_CHECK(context, right);
            raising++;
            raised += report.trap == ir::trap_t::host_trap ? 1 : 0;
            destroy(&report);
        }
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %u programs whose last call raises the module's trap, %u ended by it\n", raising, raised);
    PYCO_SCRIPT_CHECK(context, raising == 40 && raised > 30);
}

void a_call_let_go_at_one_level_is_found(test::context_t *context)
{
    // AQ768: a call that writes the host, or an event, is made at both levels, and one that a level lets go changes no
    // result, no trap and no step of the program's own. Here the optimized run's telling is forgotten: every program
    // whose host was told something is found out by that alone.
    test::random_t random = {.state = test::seed(context)};
    generator::options_t options = _hosted_alone();
    options.features |= generator::FEATURE_CALLS | generator::FEATURE_DEFER | generator::FEATURE_BRANCHES;
    uint32_t told = 0;
    for (uint32_t input = 0; input < 40; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        if (report.check != oracle_check_t::none)
        {
            printf("input %u: %s: %.*s\n", input, oracle_check_name(report.check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
            print_program(&program);
        }
        PYCO_SCRIPT_CHECK(context, report.check == oracle_check_t::none);
        destroy(&report);
        judge(context->allocator, &program, &report, oracle_fault_t::host_told);
        PYCO_SCRIPT_CHECK(context, report.check == oracle_check_t::none || (report.check == oracle_check_t::optimized && report.detail.bytes.count > 0));
        told += report.check == oracle_check_t::optimized ? 1 : 0;
        destroy(&report);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: of 40 programs, %u tell their host something\n", told);
    PYCO_SCRIPT_CHECK(context, told > 10);
}

// Whether two tables say the same, member by member: by their bytes where a row has no gap in it.
static bool _same_table(const drawn_module::table_t &one, const drawn_module::table_t &other)
{
    static_assert(sizeof(drawn_module::type_t) == 5 * sizeof(uint32_t) && sizeof(drawn_module::statement_t) == (5 + drawn_module::PATH_MOST) * sizeof(uint32_t), "a type's row and a statement's with no gap");
    bool same = one.type_count == other.type_count && one.structure_count == other.structure_count && one.enumeration_count == other.enumeration_count && one.field_count == other.field_count && one.case_count == other.case_count && one.function_count == other.function_count &&
                one.constant_count == other.constant_count && one.expression_count == other.expression_count && one.statement_count == other.statement_count && one.text_count == other.text_count && one.order == other.order;
    same = same && memcmp(one.types, other.types, sizeof(one.types[0]) * one.type_count) == 0 && memcmp(one.structures, other.structures, sizeof(one.structures[0]) * one.structure_count) == 0 &&
           memcmp(one.structure_named, other.structure_named, one.structure_count) == 0 && memcmp(one.enumerations, other.enumerations, sizeof(one.enumerations[0]) * one.enumeration_count) == 0 &&
           memcmp(one.fields, other.fields, sizeof(one.fields[0]) * one.field_count) == 0 && memcmp(one.cases, other.cases, sizeof(one.cases[0]) * one.case_count) == 0 &&
           memcmp(one.statements, other.statements, sizeof(one.statements[0]) * one.statement_count) == 0 && memcmp(one.texts, other.texts, sizeof(one.texts)) == 0;
    for (uint32_t index = 0; index < one.constant_count && same; index++)
    {
        same = one.constants[index].type == other.constants[index].type && one.constants[index].value == other.constants[index].value && one.constants[index].named == other.constants[index].named;
    }
    for (uint32_t index = 0; index < one.expression_count && same; index++)
    {
        const drawn_module::expression_t &left = one.expressions[index];
        const drawn_module::expression_t &right = other.expressions[index];
        same = left.node == right.node && left.type == right.type && left.count == right.count && left.bits == right.bits && memcmp(left.parts, right.parts, sizeof(left.parts[0]) * left.count) == 0;
    }
    for (uint32_t index = 0; index < one.function_count && same; index++)
    {
        const drawn_module::function_t &left = one.functions[index];
        const drawn_module::function_t &right = other.functions[index];
        same = left.role == right.role && left.effect == right.effect && left.raises == right.raises && left.named == right.named && left.apart == right.apart && left.spelled == right.spelled && left.parameter_count == right.parameter_count && left.result_count == right.result_count && left.first == right.first &&
               left.count == right.count && memcmp(left.results, right.results, sizeof(left.results[0]) * left.result_count) == 0 && memcmp(left.gives, right.gives, sizeof(left.gives[0]) * left.result_count) == 0;
        for (uint32_t at = 0; at < left.parameter_count && same; at++)
        {
            const drawn_module::parameter_t &takes = left.parameters[at];
            const drawn_module::parameter_t &taken = right.parameters[at];
            same = takes.type == taken.type && takes.mode == taken.mode && takes.span == taken.span && takes.writing == taken.writing && takes.held == taken.held;
        }
    }
    return same;
}

void a_module_is_written_and_read_whole(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    const generator::options_t options = _hosted_alone();
    for (uint32_t input = 0; input < 200; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program) && program.module.count == 1);
        core::array_t<char> texts[2] = {{.allocator = context->allocator}, {.allocator = context->allocator}};
        generator::program_t drawn = {};
        generator::program_t read = {};
        PYCO_SCRIPT_REQUIRE(context, generator::copy(&program, &drawn));
        PYCO_SCRIPT_REQUIRE(context, text_of_program(&program, &texts[0]) && program_of_text(context->allocator, {.data = texts[0].data, .length = texts[0].count}, &read));
        PYCO_SCRIPT_REQUIRE(context, read.module.count == 1 && text_of_program(&read, &texts[1]));
        PYCO_SCRIPT_CHECK(context, _same_table(drawn.module.data[0], read.module.data[0]));
        PYCO_SCRIPT_CHECK(context, texts[0].count == texts[1].count && memcmp(texts[0].data, texts[1].data, texts[0].count) == 0 && read.host_raises == program.host_raises);
        core::destroy(&texts[0]);
        core::destroy(&texts[1]);
        generator::destroy(&read);
        generator::destroy(&drawn);
        generator::destroy(&program);
    }
}
