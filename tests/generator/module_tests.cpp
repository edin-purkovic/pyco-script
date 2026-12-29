// tests/generator/module_tests.cpp - the module a program's host is drawn with (generator/host_module.h,
// plans/007-boundary 07-4): every kind of its functions called in every form that fits it; a module that does one thing
// otherwise than its table said found by the program; and a table written as text and read back.

#include "cases.h"

#include "differential/offered_module.h"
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

// The arrays a module's functions are lent by `&mutable`, not as a span, and write more than once, into `several`, and
// those of them written by their elements and no other way, into `alone`.
static void _count_by_elements(const drawn_module::table_t &table, uint32_t *several, uint32_t *alone)
{
    for (uint32_t index = 0; index < table.function_count; index++)
    {
        const drawn_module::function_t &function = table.functions[index];
        for (uint32_t parameter = 0; parameter < function.parameter_count; parameter++)
        {
            const drawn_module::parameter_t &lent = function.parameters[parameter];
            uint32_t elements = 0;
            uint32_t writes = 0;
            for (uint32_t at = function.first; at < function.first + function.count; at++)
            {
                const drawn_module::statement_t &statement = table.statements[at];
                const bool into = statement.step != drawn_module::step_t::raise && statement.parameter == parameter;
                writes += into ? 1 : 0;
                elements += into && statement.step == drawn_module::step_t::write_element ? 1 : 0;
            }
            const bool counted = table.types[lent.type].kind == drawn_module::kind_t::array && !lent.span && writes > 1;
            *several += counted ? 1 : 0;
            *alone += counted && elements == writes ? 1 : 0;
        }
    }
}

void a_lent_value_is_written_in_every_way(test::context_t *context)
{
    // AQ775: that a write into a block another variable shares goes into a copy of it is seen only where one is made,
    // so what the drawn functions wrote is counted: elements of arrays that have some, where they stand and one by one.
    // 80 programs wrote 6 to 62 of the first over nine seeds, and more of the second.
    test::random_t random = {.state = test::seed(context)};
    const generator::options_t options = _hosted_alone();
    const uint32_t array = static_cast<uint32_t>(drawn_module::kind_t::array);
    const uint32_t in_place = static_cast<uint32_t>(drawn_module::writing_t::in_place);
    const uint32_t by_element = static_cast<uint32_t>(drawn_module::writing_t::by_element);
    drawn_module::writings_t wrote = {};
    uint32_t input = 0;
    for (; input < 500 && (wrote.count[in_place][array] < 20 || wrote.count[by_element][array] < 20); input++)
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
        for (uint32_t kind = 0; kind < drawn_module::KIND_COUNT; kind++)
        {
            for (uint32_t writing = 0; writing < drawn_module::WRITING_COUNT; writing++)
            {
                wrote.count[writing][kind] += report.wrote.count[writing][kind];
            }
        }
        destroy(&report);
        generator::destroy(&program);
    }
    static const char *const WRITINGS[] = {"whole", "where it stands", "by element"};
    static_assert(PYCO_SCRIPT_COUNT_OF(WRITINGS) == drawn_module::WRITING_COUNT, "a name for each way of writing");
    for (uint32_t writing = 0; writing < drawn_module::WRITING_COUNT; writing++)
    {
        printf("pyco-script-generator-tests: written %s:", WRITINGS[writing]);
        for (uint32_t kind = 0; kind < drawn_module::KIND_COUNT; kind++)
        {
            printf(" %u", wrote.count[writing][kind]);
        }
        printf(", %u of arrays, in %u programs\n", wrote.count[writing][array], input);
    }
    PYCO_SCRIPT_CHECK(context, wrote.count[in_place][array] >= 20 && wrote.count[by_element][array] >= 20);
    // A push or a whole write before it gives the array a block of its own, and then nothing is shared when an element
    // is written: half of the arrays drawn are written by their elements alone, however often, where one in sixteen of
    // those written twice would be by chance. Over programs that are drawn and not run.
    uint32_t several = 0;
    uint32_t alone = 0;
    for (input = 0; input < 2000 && several < 200; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        _count_by_elements(program.module.data[0], &several, &alone);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: of %u arrays written more than once, %u by their elements alone, in %u programs\n", several, alone, input);
    PYCO_SCRIPT_CHECK(context, several >= 200 && alone * 4 > several);
}

void a_module_refused_memory_ends_its_entry(test::context_t *context)
{
    // AQ777: the call of a program with a module, compiled and run as a host does it, one allocation of the call
    // refused, spread over all it makes: what its functions make, what a write into a shared array copies, what a
    // function of the script's that one of them calls makes. Each ends the entry with `out_of_memory`, or is the copy
    // of a trap's message, and nothing leaks.
    test::random_t random = {.state = test::seed(context)};
    const generator::options_t options = _hosted_alone();
    const uint32_t programs = test::iterations(context, 8);
    uint32_t ran_out = 0;
    bool clean = true;
    for (uint32_t input = 0; input < programs && clean; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program) && program.module.count == 1);
        core::string_builder_t words = {.bytes = {.allocator = context->allocator}};
        differential::offered_module_t offered;
        PYCO_SCRIPT_REQUIRE(context, differential::make_offered_module(context->allocator, program.module.data, false, &offered, &words));
        core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
        for (uint32_t file = 0; file < program.files.count; file++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&files, {.path = generator::path(&program, file), .text = generator::text(&program, file)}));
        }
        differential::hosted_input_t hosted = {.files = {.data = files.data, .count = files.count}, .calls = true, .results = {}, .result_count = program.main_result_count, .judged = false, .trap = {}, .result_bits = {}, .host = offered.offered.host, .hosted = &offered.hosted, .compiles = true};
        for (uint32_t result = 0; result < program.main_result_count; result++)
        {
            hosted.results[result] = program.main_results[result];
        }
        // A draw of 2 mod 3 refuses one of the call's own; 40 of them, the steps apart that a call's count is not a
        // multiple of.
        for (uint64_t at = 0; at < 40 && clean; at++)
        {
            differential::refusal_report_t refusal = {};
            clean = differential::refuses_cleanly(context->allocator, &hosted, 2 + 3 * (at * 7919), &refusal);
            if (!clean)
            {
                printf("input %u: allocation %llu of %llu refused: %s (compiled %u, called %u)\n", input, static_cast<unsigned long long>(refusal.refused_at), static_cast<unsigned long long>(refusal.allocations), refusal.ended, refusal.compiled, refusal.status);
                print_program(&program);
            }
            ran_out += clean && strcmp(refusal.ended, "out_of_memory") == 0 ? 1 : 0;
        }
        core::destroy(&files);
        differential::destroy(&offered);
        core::destroy(&words.bytes);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %u programs with a module, %u of their calls refused memory\n", programs, ran_out);
    PYCO_SCRIPT_CHECK(context, clean && ran_out >= programs);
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

void no_constant_reaches_the_host(test::context_t *context)
{
    // AQ781: a constant is given no function that calls the host's, whatever stands between them, the pressure
    // function's helper among it: programs of these parts alone, each of which compiles and is judged alike. With the
    // helper's call not noted, 16 of 300 did not compile.
    test::random_t random = {.state = test::seed(context)};
    generator::options_t options = _hosted_alone();
    options.features |= generator::FEATURE_CALLS | generator::FEATURE_CONSTANTS | generator::FEATURE_PRESSURE;
    options.byte_budget = generator::HOSTED_OPTIONS.byte_budget;
    options.pressure_most = 4;
    uint64_t constants = 0;
    bool right = true;
    for (uint32_t input = 0; input < 300 && right; input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, options, &program));
        oracle_report_t report = {};
        judge(context->allocator, &program, &report);
        right = report.check == oracle_check_t::none;
        if (!right)
        {
            printf("input %u: %s: %.*s\n", input, oracle_check_name(report.check), static_cast<int>(report.detail.bytes.count), report.detail.bytes.data);
            print_program(&program);
        }
        constants += program.constructs[static_cast<uint32_t>(generator::construct_t::constant_run)];
        destroy(&report);
        generator::destroy(&program);
    }
    printf("pyco-script-generator-tests: %llu constants run beside a host, none of which reaches it\n", static_cast<unsigned long long>(constants));
    PYCO_SCRIPT_CHECK(context, right && constants > 0);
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
