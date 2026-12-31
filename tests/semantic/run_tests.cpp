// tests/semantic/run_tests.cpp - pyco-script-semantic-tests: the checker (pyco-script/src/semantic/, plans/003 04).
// This file holds the table, the type table's cases and the feature list's; the checker's own are in checker_tests.cpp
// (cases.h).

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

static bool _named(test::context_t *context, const semantic::type_table_t *table, semantic::type_t type, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool same = semantic::append_type_name(&out, table, type) && _is(core::view(&out), expected);
    if (!same)
    {
        printf("the type is written `%.*s`\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

static void _destroy(semantic::type_table_t *table)
{
    core::destroy(&table->rows);
    core::destroy(&table->operands);
    core::destroy(&table->_by_hash);
    core::destroy(&table->_same_hash);
    core::destroy(&table->names);
}

static void built_in_types_have_fixed_handles(test::context_t *context)
{
    // A built-in's handle is its kind (04 R1), `int` and `float` are written so in diagnostics (03), and the predicates
    // 03's rules ask come from the handle alone.
    semantic::type_table_t table = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, semantic::add_built_in_types(&table));
    PYCO_SCRIPT_CHECK_EQUAL(context, table.rows.count, semantic::BUILT_IN_TYPE_COUNT + 9);
    for (uint32_t handle = 0; handle < semantic::BUILT_IN_TYPE_COUNT; handle++)
    {
        PYCO_SCRIPT_CHECK(context, static_cast<uint32_t>(semantic::kind_of(&table, {handle})) == handle);
    }
    // The six vectors right after them, in 15's order, each found again by its component and count (005/08 R2).
    static const char *const VECTORS[] = {"vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4"};
    for (uint32_t index = 0; index < 6; index++)
    {
        semantic::type_t vector = {semantic::TYPE_VEC2._value + index};
        semantic::type_t component = index < 3 ? semantic::TYPE_FLOAT32 : semantic::TYPE_INT32;
        PYCO_SCRIPT_CHECK(context, semantic::is_vector(&table, vector) && semantic::same(semantic::vector_component(&table, vector), component));
        PYCO_SCRIPT_CHECK(context, semantic::vector_count(&table, vector) == 2 + index % 3 && semantic::same(semantic::vector_of(component, 2 + index % 3), vector));
        PYCO_SCRIPT_CHECK(context, _named(context, &table, vector, VECTORS[index]));
    }
    PYCO_SCRIPT_CHECK(context, !semantic::is_vector(&table, semantic::TYPE_FLOAT32) && !semantic::is_scalar(&table, semantic::TYPE_VEC3));
    // `quat`, `mat3` and `mat4` after them (005/08-2), each with its scalar components and its members.
    semantic::type_t component = semantic::TYPE_NONE;
    PYCO_SCRIPT_CHECK(context, semantic::is_quaternion(&table, semantic::TYPE_QUAT) && _named(context, &table, semantic::TYPE_QUAT, "quat"));
    PYCO_SCRIPT_CHECK(context, semantic::math_components(&table, semantic::TYPE_QUAT, &component) == 4 && semantic::same(component, semantic::TYPE_FLOAT32));
    PYCO_SCRIPT_CHECK(context, semantic::is_matrix(&table, semantic::TYPE_MAT3) && semantic::matrix_count(&table, semantic::TYPE_MAT3) == 3 && _named(context, &table, semantic::TYPE_MAT3, "mat3"));
    PYCO_SCRIPT_CHECK(context, semantic::is_matrix(&table, semantic::TYPE_MAT4) && semantic::same(semantic::matrix_column(&table, semantic::TYPE_MAT4), semantic::TYPE_VEC4) && _named(context, &table, semantic::TYPE_MAT4, "mat4"));
    PYCO_SCRIPT_CHECK(context, semantic::math_components(&table, semantic::TYPE_MAT4, &component) == 16 && semantic::math_members(&table, semantic::TYPE_MAT4) == 4);
    PYCO_SCRIPT_CHECK(context, !semantic::is_vector(&table, semantic::TYPE_QUAT) && semantic::is_math_type(&table, semantic::TYPE_MAT3) && !semantic::is_math_type(&table, semantic::TYPE_STRING));
    PYCO_SCRIPT_CHECK(context, _named(context, &table, semantic::TYPE_INT32, "int") && _named(context, &table, semantic::TYPE_FLOAT32, "float"));
    PYCO_SCRIPT_CHECK(context, _named(context, &table, semantic::TYPE_FLOAT64, "float64") && _named(context, &table, semantic::TYPE_UNTYPED_INTEGER, "untyped integer"));
    PYCO_SCRIPT_CHECK(context, semantic::is_integer(&table, semantic::TYPE_UINT64) && !semantic::is_signed(&table, semantic::TYPE_UINT8) && semantic::is_signed(&table, semantic::TYPE_INT64));
    PYCO_SCRIPT_CHECK(context, semantic::is_float(&table, semantic::TYPE_FLOAT64) && !semantic::is_numeric(&table, semantic::TYPE_BOOL) && semantic::is_scalar(&table, semantic::TYPE_BOOL));
    PYCO_SCRIPT_CHECK(context, semantic::is_untyped(&table, semantic::TYPE_UNTYPED_FLOAT) && !semantic::is_scalar(&table, semantic::TYPE_UNTYPED_INTEGER) && !semantic::is_integer(&table, semantic::TYPE_ERROR));
    PYCO_SCRIPT_CHECK_EQUAL(context, semantic::bit_width(&table, semantic::TYPE_INT16), 16u);
    PYCO_SCRIPT_CHECK_EQUAL(context, semantic::bit_width(&table, semantic::TYPE_FLOAT64), 64u);
    _destroy(&table);
}

static void distinct_types_are_nominal_over_their_representation(test::context_t *context)
{
    // A distinct type is one type per definition, named by it, over its base; its representation follows the bases to
    // a built-in or a struct, through a distinct of a distinct (005/02 R4). The predicates are never asked of it.
    semantic::type_table_t table = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, semantic::add_built_in_types(&table));
    semantic::type_t meters = {0};
    semantic::type_t again = {0};
    semantic::type_t seconds = {0};
    semantic::type_t steps = {0};
    semantic::type_t point = {0};
    semantic::type_t pose = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_distinct(&table, 20, semantic::TYPE_FLOAT32, core::text("meters"), &meters));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_distinct(&table, 20, semantic::TYPE_FLOAT32, core::text("meters"), &again));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_distinct(&table, 21, semantic::TYPE_FLOAT32, core::text("seconds"), &seconds));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_distinct(&table, 22, meters, core::text("steps"), &steps));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_structure(&table, 23, core::text("point"), &point));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_distinct(&table, 24, point, core::text("pose"), &pose));
    PYCO_SCRIPT_CHECK(context, semantic::same(meters, again) && !semantic::same(meters, seconds) && !semantic::same(meters, semantic::TYPE_FLOAT32));
    PYCO_SCRIPT_CHECK(context, semantic::is_distinct(&table, meters) && !semantic::is_distinct(&table, point) && !semantic::is_distinct(&table, semantic::TYPE_FLOAT32));
    PYCO_SCRIPT_CHECK(context, semantic::distinct_symbol(&table, steps) == 22 && semantic::same(semantic::distinct_base(&table, steps), meters));
    PYCO_SCRIPT_CHECK(context, semantic::same(semantic::representation(&table, steps), semantic::TYPE_FLOAT32) && semantic::same(semantic::representation(&table, pose), point));
    PYCO_SCRIPT_CHECK(context, semantic::same(semantic::representation(&table, semantic::TYPE_INT8), semantic::TYPE_INT8) && semantic::same(semantic::representation(&table, point), point));
    PYCO_SCRIPT_CHECK(context, _named(context, &table, meters, "meters") && _named(context, &table, steps, "steps") && _named(context, &table, pose, "pose"));
    PYCO_SCRIPT_CHECK(context, !semantic::is_untyped(&table, meters) && semantic::is_float(&table, semantic::representation(&table, steps)));
    _destroy(&table);
}

static void composite_types_are_interned_once(test::context_t *context)
{
    // The same signature written twice is one handle, a different mode or result is another, and results of none, one
    // and several are distinct types: the empty list is a call with no value (E0514).
    semantic::type_table_t table = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, semantic::add_built_in_types(&table));
    semantic::type_t parameters[] = {semantic::TYPE_INT32, semantic::TYPE_FLOAT32};
    semantic::parameter_mode_t values[] = {semantic::parameter_mode_t::value, semantic::parameter_mode_t::value};
    semantic::parameter_mode_t mutable_first[] = {semantic::parameter_mode_t::mutable_reference, semantic::parameter_mode_t::value};
    semantic::type_t first = {0};
    semantic::type_t again = {0};
    semantic::type_t moded = {0};
    semantic::type_t returning = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = parameters, .count = 2}, {.data = values, .count = 2}, semantic::TYPE_BOOL, &first));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = parameters, .count = 2}, {.data = values, .count = 2}, semantic::TYPE_BOOL, &again));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = parameters, .count = 2}, {.data = mutable_first, .count = 2}, semantic::TYPE_BOOL, &moded));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = parameters, .count = 2}, {.data = values, .count = 2}, semantic::TYPE_INT8, &returning));
    PYCO_SCRIPT_CHECK(context, semantic::same(first, again) && !semantic::same(first, moded) && !semantic::same(first, returning) && !semantic::same(moded, returning));
    PYCO_SCRIPT_CHECK(context, first._value == semantic::TYPE_MAT4._value + 1); // handles in first-use order, after 15's types'
    semantic::type_t none = {0};
    semantic::type_t pair = {0};
    semantic::type_t pair_again = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_results(&table, {.data = nullptr, .count = 0}, &none));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_results(&table, {.data = parameters, .count = 2}, &pair) && semantic::intern_results(&table, {.data = parameters, .count = 2}, &pair_again));
    PYCO_SCRIPT_CHECK(context, semantic::same(pair, pair_again) && !semantic::same(none, pair) && !semantic::same(none, semantic::TYPE_NONE));
    PYCO_SCRIPT_CHECK(context, semantic::result_count(&table, none) == 0 && semantic::result_count(&table, pair) == 2 && semantic::same(semantic::result_at(&table, pair, 1), semantic::TYPE_FLOAT32));
    semantic::type_t full = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = parameters, .count = 2}, {.data = mutable_first, .count = 2}, pair, &full));
    PYCO_SCRIPT_CHECK(context, _named(context, &table, full, "function(&mutable int, float) (int, float)"));
    PYCO_SCRIPT_CHECK(context, semantic::parameter_count(&table, full) == 2 && semantic::same(semantic::parameter_type(&table, full, 1), semantic::TYPE_FLOAT32) && semantic::same(semantic::result_type(&table, full), pair));
    semantic::type_t nothing = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = nullptr, .count = 0}, {.data = nullptr, .count = 0}, none, &nothing));
    PYCO_SCRIPT_CHECK(context, _named(context, &table, nothing, "function()") && _named(context, &table, none, "()") && _named(context, &table, pair, "(int, float)"));
    // A long signature takes its operands beyond the inline buffer.
    semantic::type_t many[40] = {};
    semantic::parameter_mode_t modes[40] = {};
    for (uint32_t index = 0; index < 40; index++)
    {
        many[index] = index % 2 ? semantic::TYPE_INT64 : semantic::TYPE_UINT8;
    }
    semantic::type_t long_one = {0};
    semantic::type_t long_again = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = many, .count = 40}, {.data = modes, .count = 40}, semantic::TYPE_BOOL, &long_one));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&table, {.data = many, .count = 40}, {.data = modes, .count = 40}, semantic::TYPE_BOOL, &long_again));
    PYCO_SCRIPT_CHECK(context, semantic::same(long_one, long_again) && semantic::parameter_count(&table, long_one) == 40);
    _destroy(&table);
}

static void features_follow_the_roadmap(test::context_t *context)
{
    // Each feature named once, with its chapter and the roadmap's milestone by its name there (04 R5, 005's N18): M4a
    // for the data (06-11, 15, 16, 21, 22), M4b for function values, interfaces, generics and compile-time calls (12,
    // 13, 14, 18), M5 for the host and annotations (19, 20), M7 for coroutines (23). Nothing a supported milestone
    // built is listed, since the checker supports it.
    uint32_t count = semantic::feature_count();
    PYCO_SCRIPT_CHECK(context, count > 0); // while a chapter's feature waits: 23's are the last
    for (uint32_t index = 0; index < count; index++)
    {
        semantic::feature_t feature = semantic::feature_at(index);
        semantic::feature_t found = semantic::feature_t::none;
        core::string_view_t milestone = semantic::feature_milestone(feature);
        uint32_t chapter = semantic::feature_chapter(feature);
        PYCO_SCRIPT_CHECK(context, semantic::feature_from_name(semantic::feature_name(feature), &found) && found == feature);
        PYCO_SCRIPT_CHECK(context, chapter >= 6 && chapter <= 23);
        bool abstraction = chapter == 12 || chapter == 13 || chapter == 14 || chapter == 18;
        bool host = chapter == 19 || chapter == 20;
        const char *expected = chapter == 23 ? "M7" : (host ? "M5" : (abstraction ? "M4b" : "M4a"));
        PYCO_SCRIPT_CHECK(context, core::equal(milestone, core::text(expected)));
        for (uint32_t other = 0; other < index; other++)
        {
            PYCO_SCRIPT_CHECK(context, !core::equal(semantic::feature_name(feature), semantic::feature_name(semantic::feature_at(other))));
        }
    }
    semantic::feature_t feature = semantic::feature_t::none;
    PYCO_SCRIPT_CHECK(context, !semantic::feature_from_name(core::text("modules"), &feature)); // M3's since 003/04 R6
    // M4a's built so far, which the checker supports: 06's and 16's (005/01, 02), 07's (005/03 U9, C8), 08's (005/04
    // R12); and of M5's, a host's modules (007/01), its functions (007/02, a batch's kernel 007/04), its events
    // and annotations (007/05).
    const char *const built[] = {"structs", "methods", "type_definitions", "enums", "match", "optionals", "results", "host_modules", "host_functions", "events", "annotations"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(built); index++)
    {
        PYCO_SCRIPT_CHECK(context, !semantic::feature_from_name(core::text(built[index]), &feature));
    }
    PYCO_SCRIPT_CHECK(context, semantic::feature_from_name(core::text("coroutines"), &feature) && core::equal(semantic::feature_milestone(feature), core::text("M7")));
    const char *const data[] = {"arrays", "vectors", "math_module", "strings_module"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(data); index++)
    {
        PYCO_SCRIPT_CHECK(context, semantic::feature_from_name(core::text(data[index]), &feature) && core::equal(semantic::feature_milestone(feature), core::text("M4a")));
    }
    const char *const abstraction[] = {"function_values", "interfaces", "generics", "compile_time_calls"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(abstraction); index++)
    {
        PYCO_SCRIPT_CHECK(context, semantic::feature_from_name(core::text(abstraction[index]), &feature) && core::equal(semantic::feature_milestone(feature), core::text("M4b")));
    }
}

static const test::case_t CASES[] = {
    {"built_in_types_have_fixed_handles", built_in_types_have_fixed_handles},
    {"composite_types_are_interned_once", composite_types_are_interned_once},
    {"distinct_types_are_nominal_over_their_representation", distinct_types_are_nominal_over_their_representation},
    {"features_follow_the_roadmap", features_follow_the_roadmap},
    {"constants_fold_to_03s_values", constants_fold_to_03s_values},
    {"module_level_diagnostics_stand_where_they_must", module_level_diagnostics_stand_where_they_must},
    {"diagnostics_carry_their_fixes", diagnostics_carry_their_fixes},
    {"cycles_are_one_report_per_component", cycles_are_one_report_per_component},
    {"untyped_floats_are_computed_in_each_type", untyped_floats_are_computed_in_each_type},
    {"unsupported_names_the_first_feature_met", unsupported_names_the_first_feature_met},
    {"unsupported_compilations_report_what_they_check", unsupported_compilations_report_what_they_check},
    {"definitions_are_order_independent_across_files", definitions_are_order_independent_across_files},
    {"signatures_resolve_with_their_modes", signatures_resolve_with_their_modes},
    {"the_dump_shows_the_model", the_dump_shows_the_model},
    {"long_chains_resolve_on_their_own_stack", long_chains_resolve_on_their_own_stack},
    {"checking_is_deterministic", checking_is_deterministic},
    {"checker_refusal_is_reported", checker_refusal_is_reported},
    {"resolver_finds_modules_by_17s_rules", resolver_finds_modules_by_17s_rules},
    {"files_are_registered_in_their_program_modules", files_are_registered_in_their_program_modules},
    {"paths_that_name_nothing_are_reported", paths_that_name_nothing_are_reported},
    {"import_cycles_are_one_report_per_component", import_cycles_are_one_report_per_component},
    {"imports_follow_the_shadowing_ban", imports_follow_the_shadowing_ban},
    {"exports_are_checked_where_they_are_reached", exports_are_checked_where_they_are_reached},
    {"repeated_imports_bind_their_names", repeated_imports_bind_their_names},
    {"repeated_imports_are_fixed_as_17_says", repeated_imports_are_fixed_as_17_says},
    {"imports_reach_constants_across_modules", imports_reach_constants_across_modules},
    {"unsupported_modules_end_the_compilation", unsupported_modules_end_the_compilation},
    {"the_required_entry_point_is_checked", the_required_entry_point_is_checked},
    {"the_model_names_its_entry", the_model_names_its_entry},
    {"the_dump_shows_imports", the_dump_shows_imports},
    {"a_name_bound_once_records_the_first_import", a_name_bound_once_records_the_first_import},
    {"unused_imports_are_removed", unused_imports_are_removed},
    {"undefined_names_note_a_directorys_other_files", undefined_names_note_a_directorys_other_files},
    {"siblings_are_read_only_for_a_note", siblings_are_read_only_for_a_note},
    {"renames_scale_linearly", renames_scale_linearly, true},
    {"repeated_imports_scale_linearly", repeated_imports_scale_linearly, true},
    {"unused_names_scale_linearly", unused_names_scale_linearly, true},
    {"repeated_lists_scale_linearly", repeated_lists_scale_linearly, true},
    {"imports_of_many_modules_scale_linearly", imports_of_many_modules_scale_linearly, true},
    {"a_directory_of_many_files_scales_linearly", a_directory_of_many_files_scales_linearly, true},
    {"import_cycles_scale_linearly", import_cycles_scale_linearly, true},
    {"parameters_scale_linearly", parameters_scale_linearly, true},
    {"references_scale_linearly", references_scale_linearly, true},
    {"undefined_names_scale_linearly", undefined_names_scale_linearly, true},
    {"bodies_after_a_large_one_scale_linearly", bodies_after_a_large_one_scale_linearly, true},
    {"signatures_on_one_line_scale_linearly", signatures_on_one_line_scale_linearly, true},
    {"imports_on_one_line_scale_linearly", imports_on_one_line_scale_linearly, true},
    {"a_rename_of_many_uses_scales_linearly", a_rename_of_many_uses_scales_linearly, true},
    {"rendering_scales_linearly", rendering_scales_linearly, true},
    {"struct_fields_scale_linearly", struct_fields_scale_linearly, true},
    {"text_forms_of_many_types_scale_linearly", text_forms_of_many_types_scale_linearly, true},
    {"type_chains_scale_linearly", type_chains_scale_linearly, true},
    {"lengths_through_structs_scale_linearly", lengths_through_structs_scale_linearly, true},
    {"map_keys_of_one_hash_meet_as_neighbours", map_keys_of_one_hash_meet_as_neighbours, false},
    {"map_literal_keys_scale_linearly", map_literal_keys_scale_linearly, true},
    {"struct_chains_scale_linearly", struct_chains_scale_linearly, true},
    {"fallback_chains_scale_linearly", fallback_chains_scale_linearly, true},
    {"what_waits_scales_linearly", what_waits_scales_linearly, true},
    {"optional_cycles_scale_linearly", optional_cycles_scale_linearly, true},
    {"struct_cycles_scale_linearly", struct_cycles_scale_linearly, true},
    {"enum_cases_scale_linearly", enum_cases_scale_linearly, true},
    {"an_enum_past_its_limit_is_e9919", an_enum_past_its_limit_is_e9919},
    {"an_interface_past_its_limits_is_e9922", an_interface_past_its_limits_is_e9922},
    {"match_arms_scale_linearly", match_arms_scale_linearly, true},
    {"methods_scale_linearly", methods_scale_linearly, true},
    {"interface_conversions_scale_linearly", interface_conversions_scale_linearly, true},
    {"generic_instances_scale_linearly", generic_instances_scale_linearly, true},
    {"instance_chains_scale_linearly", instance_chains_scale_linearly, true},
    {"instance_defaults_scale_linearly", instance_defaults_scale_linearly, true},
    {"chains_through_instances_compile", chains_through_instances_compile},
    {"a_chain_of_instances_takes_no_more_stack", a_chain_of_instances_takes_no_more_stack},
    {"constant_runs_scale_linearly", constant_runs_scale_linearly, true},
    {"layouts_asked_for_scale_linearly", layouts_asked_for_scale_linearly, true},
    {"shared_parts_scale_linearly", shared_parts_scale_linearly, true},
    {"long_reports_scale_linearly", long_reports_scale_linearly, true},
    {"renames_reach_other_modules", renames_reach_other_modules},
    {"long_import_chains_resolve_on_their_own_stack", long_import_chains_resolve_on_their_own_stack},
    {"resolver_refusal_is_reported", resolver_refusal_is_reported},
    {"checker_stack_at_the_nesting_limit", checker_stack_at_the_nesting_limit},
    {"nested_checks_share_the_nesting_limit", nested_checks_share_the_nesting_limit},
    {"bodies_report_each_statements_mistakes", bodies_report_each_statements_mistakes},
    {"forms_of_other_languages_note_what_to_write", forms_of_other_languages_note_what_to_write},
    {"bodies_resolve_names_in_their_scopes", bodies_resolve_names_in_their_scopes},
    {"calls_follow_their_signatures", calls_follow_their_signatures},
    {"body_fixes_say_what_was_meant", body_fixes_say_what_was_meant},
    {"bodies_go_on_past_what_m3_lacks", bodies_go_on_past_what_m3_lacks},
    {"an_operator_after_a_dropped_prefix_is_read_as_written", an_operator_after_a_dropped_prefix_is_read_as_written},
    {"local_constants_fold_and_untyped_floats_wait_for_every_use", local_constants_fold_and_untyped_floats_wait_for_every_use},
    {"long_bodies_cost_no_stack", long_bodies_cost_no_stack},
    {"the_dump_shows_a_body", the_dump_shows_a_body},
    {"the_model_holds_every_value_the_ir_builder_reads", the_model_holds_every_value_the_ir_builder_reads},
    {"flow_follows_04s_and_05s_rules", flow_follows_04s_and_05s_rules},
    {"warnings_follow_02_04_05_17", warnings_follow_02_04_05_17},
    {"renames_reach_every_use", renames_reach_every_use},
    {"no_fix_writes_a_name_with_an_invalid_byte", no_fix_writes_a_name_with_an_invalid_byte},
    {"scalar_default_values_are_constants", scalar_default_values_are_constants},
    {"struct_definitions_are_checked", struct_definitions_are_checked},
    {"struct_literals_and_fields_are_checked", struct_literals_and_fields_are_checked},
    {"fields_are_written_to_any_depth", fields_are_written_to_any_depth},
    {"defaults_and_constants_resolve_together", defaults_and_constants_resolve_together},
    {"exclusivity_holds_for_field_paths", exclusivity_holds_for_field_paths},
    {"fields_are_written_not_read", fields_are_written_not_read},
    {"public_faces_hold_exported_structs", public_faces_hold_exported_structs},
    {"a_public_face_names_no_private_type", a_public_face_names_no_private_type},
    {"struct_limits_are_reported", struct_limits_are_reported},
    {"zero_and_default_values_are_shared", zero_and_default_values_are_shared},
    {"method_definitions_are_checked", method_definitions_are_checked},
    {"this_is_checked_where_it_stands", this_is_checked_where_it_stands},
    {"receivers_and_members_are_checked", receivers_and_members_are_checked},
    {"receivers_are_exclusive", receivers_are_exclusive},
    {"method_warnings_follow_r8", method_warnings_follow_r8},
    {"a_mutable_receiver_is_written", a_mutable_receiver_is_written},
    {"aliases_are_their_targets", aliases_are_their_targets},
    {"distinct_types_are_their_own", distinct_types_are_their_own},
    {"enums_are_their_cases", enums_are_their_cases},
    {"optionals_are_types_of_their_own", optionals_are_types_of_their_own},
    {"optionals_compare_and_need_their_values", optionals_compare_and_need_their_values},
    {"optionals_give_their_values", optionals_give_their_values},
    {"a_none_in_a_place_in_error_is_quiet", a_none_in_a_place_in_error_is_quiet},
    {"an_optionals_constant_dumps", an_optionals_constant_dumps},
    {"results_are_types_of_their_own", results_are_types_of_their_own},
    {"results_give_their_values", results_give_their_values},
    {"strings_are_values_of_their_own", strings_are_values_of_their_own},
    {"array_literals_take_one_element_type", array_literals_take_one_element_type},
    {"array_methods_hold_their_rules", array_methods_hold_their_rules},
    {"whole_array_methods_give_their_elements_types", whole_array_methods_give_their_elements_types},
    {"whole_array_methods_hold_their_rules", whole_array_methods_hold_their_rules},
    {"array_elements_and_slices_are_checked", array_elements_and_slices_are_checked},
    {"array_methods_and_loops_are_checked", array_methods_and_loops_are_checked},
    {"arrays_are_fields_of_structs", arrays_are_fields_of_structs},
    {"types_may_hold_arrays_of_themselves", types_may_hold_arrays_of_themselves},
    {"fixed_arrays_are_checked", fixed_arrays_are_checked},
    {"cycles_through_composed_types_are_e0210", cycles_through_composed_types_are_e0210},
    {"fixed_lengths_resolve_across_modules_and_chains", fixed_lengths_resolve_across_modules_and_chains},
    {"alias_roads_count_at_their_depth", alias_roads_count_at_their_depth},
    {"values_without_elements_are_e0914", values_without_elements_are_e0914},
    {"folds_are_held_to_compile_time_limits", folds_are_held_to_compile_time_limits},
    {"map_literals_take_their_types", map_literals_take_their_types},
    {"map_keys_are_hashable_and_written_once", map_keys_are_hashable_and_written_once},
    {"map_values_are_read_and_written", map_values_are_read_and_written},
    {"map_methods_loops_and_equality_are_checked", map_methods_loops_and_equality_are_checked},
    {"map_reference_bindings_are_checked", map_reference_bindings_are_checked},
    {"span_types_are_parameters_alone", span_types_are_parameters_alone},
    {"spans_bind_and_never_escape", spans_bind_and_never_escape},
    {"spans_are_read_and_written_as_arrays", spans_are_read_and_written_as_arrays},
    {"a_part_of_a_span_is_an_argument_alone", a_part_of_a_span_is_an_argument_alone},
    {"a_span_in_parentheses_escapes", a_span_in_parentheses_escapes},
    {"an_index_that_reads_a_span_writes_none_of_it", an_index_that_reads_a_span_writes_none_of_it},
    {"span_loops_and_parts_hold_their_paths", span_loops_and_parts_hold_their_paths},
    {"map_constants_fold", map_constants_fold},
    {"vectors_are_made_by_one_rule", vectors_are_made_by_one_rule},
    {"vector_components_and_swizzles_are_read", vector_components_and_swizzles_are_read},
    {"vector_operators_are_the_tables", vector_operators_are_the_tables},
    {"vector_functions_and_keys", vector_functions_and_keys},
    {"vector_components_and_swizzles_are_written", vector_components_and_swizzles_are_written},
    {"vector_literals_defaults_and_constants", vector_literals_defaults_and_constants},
    {"vector_optionals_compile_whole", vector_optionals_compile_whole},
    {"a_bit_cast_of_no_scalar_is_e0318", a_bit_cast_of_no_scalar_is_e0318},
    {"quaternions_and_matrices_check_as_15_says", quaternions_and_matrices_check_as_15_says},
    {"the_math_module_is_reached_by_its_imports", the_math_module_is_reached_by_its_imports},
    {"the_math_functions_take_their_shapes", the_math_functions_take_their_shapes},
    {"math_calls_run_in_a_default", math_calls_run_in_a_default},
    {"the_strings_module_is_reached_by_its_imports", the_strings_module_is_reached_by_its_imports},
    {"the_strings_functions_take_their_signatures", the_strings_functions_take_their_signatures},
    {"the_strings_type_arguments_take_their_forms", the_strings_type_arguments_take_their_forms},
    {"strings_calls_run_in_a_default", strings_calls_run_in_a_default},
    {"function_types_stand_only_as_parameters", function_types_stand_only_as_parameters},
    {"function_values_never_escape", function_values_never_escape},
    {"captures_are_copies_read_only", captures_are_copies_read_only},
    {"a_function_parameter_is_passed_by_value", a_function_parameter_is_passed_by_value},
    {"a_capture_reads_its_variable_where_it_is_made", a_capture_reads_its_variable_where_it_is_made},
    {"built_ins_take_their_form_from_the_type", built_ins_take_their_form_from_the_type},
    {"conversions_cover_every_pair", conversions_cover_every_pair},
    {"strings_give_their_bytes_and_characters", strings_give_their_bytes_and_characters},
    {"joined_strings_stay_below_their_limit", joined_strings_stay_below_their_limit},
    {"interpolations_check_their_parts", interpolations_check_their_parts},
    {"interpolations_fold_to_text_forms", interpolations_fold_to_text_forms},
    {"text_forms_are_held_to_their_limit", text_forms_are_held_to_their_limit},
    {"enums_convert_and_compare", enums_convert_and_compare},
    {"enums_have_methods_and_names", enums_have_methods_and_names},
    {"matches_cover_their_subjects", matches_cover_their_subjects},
    {"alternatives_join_patterns", alternatives_join_patterns},
    {"matches_claim_their_arms_flow", matches_claim_their_arms_flow},
    {"is_tests_one_pattern", is_tests_one_pattern},
    {"payloads_are_checked", payloads_are_checked},
    {"interface_definitions_are_checked", interface_definitions_are_checked},
    {"interface_programs_compile_with_their_conversions", interface_programs_compile_with_their_conversions},
    {"satisfaction_is_checked_where_a_value_converts", satisfaction_is_checked_where_a_value_converts},
    {"member_calls_are_checked_as_method_calls", member_calls_are_checked_as_method_calls},
    {"a_type_holding_an_interface_has_no_default", a_type_holding_an_interface_has_no_default},
    {"generic_definitions_are_collected", generic_definitions_are_collected},
    {"a_generic_body_is_checked_against_its_constraints", a_generic_body_is_checked_against_its_constraints},
    {"a_constant_given_to_a_type_parameter_takes_every_type_it_admits", a_constant_given_to_a_type_parameter_takes_every_type_it_admits},
    {"what_waits_is_refused_where_its_type_refuses_it", what_waits_is_refused_where_its_type_refuses_it},
    {"integers_that_wait_are_no_floats_division", integers_that_wait_are_no_floats_division},
    {"what_waits_meets_its_own_kind_alone", what_waits_meets_its_own_kind_alone},
    {"a_literals_length_waits", a_literals_length_waits},
    {"type_arguments_are_inferred_or_written", type_arguments_are_inferred_or_written},
    {"an_inline_function_names_its_generics_parameters", an_inline_function_names_its_generics_parameters},
    {"what_every_admitted_type_takes_by_hand", what_every_admitted_type_takes_by_hand},
    {"a_call_in_a_generics_body_is_checked_as_in_a_plain_one", a_call_in_a_generics_body_is_checked_as_in_a_plain_one},
    {"a_type_that_mentions_a_parameter_converts_once_for_every_instance", a_type_that_mentions_a_parameter_converts_once_for_every_instance},
    {"a_containers_step_is_refused_as_its_method_is", a_containers_step_is_refused_as_its_method_is},
    {"a_receiver_is_held_while_its_arguments_are_checked", a_receiver_is_held_while_its_arguments_are_checked},
    {"an_erroneous_calls_arguments_are_judged_by_their_own_errors", an_erroneous_calls_arguments_are_judged_by_their_own_errors},
    {"an_argument_takes_its_type_in_a_generics_body", an_argument_takes_its_type_in_a_generics_body},
    {"what_an_instance_calls_is_used", what_an_instance_calls_is_used},
    {"generic_entries_and_faces_are_checked", generic_entries_and_faces_are_checked},
    {"a_generics_parameters_are_its_definitions_limit", a_generics_parameters_are_its_definitions_limit},
    {"generic_types_take_their_arguments", generic_types_take_their_arguments},
    {"generic_types_ask_what_their_parameters_give", generic_types_ask_what_their_parameters_give},
    {"a_row_read_after_a_table_grew_is_a_copy", a_row_read_after_a_table_grew_is_a_copy},
    {"a_generics_arguments_are_held_where_they_stand", a_generics_arguments_are_held_where_they_stand},
    {"generic_types_are_held_by_value", generic_types_are_held_by_value},
    {"an_instances_defaults_are_made_by_need", an_instances_defaults_are_made_by_need},
    {"what_a_length_makes_is_judged_once", what_a_length_makes_is_judged_once},
    {"an_instance_asks_for_its_arguments_layout_by_need", an_instance_asks_for_its_arguments_layout_by_need},
    {"a_field_in_error_by_its_default_keeps_its_type", a_field_in_error_by_its_default_keeps_its_type},
    {"an_instance_laid_out_early_counts_in_its_holder", an_instance_laid_out_early_counts_in_its_holder},
    {"an_instance_in_error_ends_as_what_it_is_written_from", an_instance_in_error_ends_as_what_it_is_written_from},
    {"what_a_length_asks_of_a_type_is_by_need", what_a_length_asks_of_a_type_is_by_need},
    {"a_type_past_its_limits_is_reported_once", a_type_past_its_limits_is_reported_once},
    {"a_type_past_its_bound_is_cut", a_type_past_its_bound_is_cut},
    {"a_fix_never_writes_a_cut_type", a_fix_never_writes_a_cut_type},
    {"a_length_in_a_generic_names_no_type_parameter", a_length_in_a_generic_names_no_type_parameter},
    {"an_instance_is_judged_where_it_is_asked_for", an_instance_is_judged_where_it_is_asked_for},
    {"early_checks_are_judged_as_late_ones", early_checks_are_judged_as_late_ones},
    {"an_instance_in_a_cycle_is_e0210", an_instance_in_a_cycle_is_e0210},
    {"module_constants_run_their_calls", module_constants_run_their_calls},
    {"a_growth_in_the_blocks_room_names_what_it_adds", a_growth_in_the_blocks_room_names_what_it_adds},
    {"a_growth_not_whole_spends_the_compile_time_program", a_growth_not_whole_spends_the_compile_time_program},
    {"a_member_past_the_figure_in_a_growth_is_e9913", a_member_past_the_figure_in_a_growth_is_e9913},
    {"a_constants_expression_meets_a_functions_limits", a_constants_expression_meets_a_functions_limits},
    {"runs_end_at_their_limits", runs_end_at_their_limits},
    {"a_run_reads_a_name_with_an_invalid_byte", a_run_reads_a_name_with_an_invalid_byte},
    {"a_traps_label_stands_at_its_own_row", a_traps_label_stands_at_its_own_row},
    {"an_enums_instance_is_a_constant_as_an_enum_is", an_enums_instance_is_a_constant_as_an_enum_is},
    {"a_built_in_method_runs_in_a_constant", a_built_in_method_runs_in_a_constant},
    {"a_run_reaches_the_optional_a_step_takes_apart", a_run_reaches_the_optional_a_step_takes_apart},
    {"a_conversion_is_a_value_that_takes_what_its_call_takes", a_conversion_is_a_value_that_takes_what_its_call_takes},
    {"a_step_follows_a_conversion", a_step_follows_a_conversion},
    {"a_call_not_taken_leaves_its_expression_to_the_run", a_call_not_taken_leaves_its_expression_to_the_run},
    {"every_string_method_goes_through_an_optional_step", every_string_method_goes_through_an_optional_step},
    {"each_kind_of_work_reaches_the_step_limit", each_kind_of_work_reaches_the_step_limit},
    {"the_step_option_at_the_languages_limit_is_the_language", the_step_option_at_the_languages_limit_is_the_language},
    {"every_row_has_its_kind_or_its_reason", every_row_has_its_kind_or_its_reason},
    {"body_constants_run_at_their_place", body_constants_run_at_their_place},
    {"cycles_label_each_definition_once_in_program_order", cycles_label_each_definition_once_in_program_order},
    {"generic_constants_are_computed_once", generic_constants_are_computed_once},
    {"a_signature_in_its_cycle_is_read_quietly", a_signature_in_its_cycle_is_read_quietly},
    {"a_generic_types_defaults_and_cases_are_its_own", a_generic_types_defaults_and_cases_are_its_own},
    {"fixed_array_lengths_run_their_calls", fixed_array_lengths_run_their_calls},
    {"a_run_reaches_types_declared_later", a_run_reaches_types_declared_later},
    {"an_instance_takes_its_generics_folds", an_instance_takes_its_generics_folds},
    {"an_untyped_part_beside_a_parameter_is_each_instances", an_untyped_part_beside_a_parameter_is_each_instances},
    {"a_trap_labels_its_stack", a_trap_labels_its_stack},
    {"each_place_ends_at_each_limit", each_place_ends_at_each_limit},
    {"unwrapping_forms_run_to_their_values", unwrapping_forms_run_to_their_values},
    {"a_runs_literals_start_from_their_defaults", a_runs_literals_start_from_their_defaults},
    {"constant_matches_bind_their_parts", constant_matches_bind_their_parts},
    {"a_function_with_a_syntax_error_is_never_run", a_function_with_a_syntax_error_is_never_run},
    {"a_run_reaches_no_type_in_error", a_run_reaches_no_type_in_error},
    {"defaults_and_cases_run_their_calls", defaults_and_cases_run_their_calls},
    {"a_run_gives_what_a_written_constant_may_hold", a_run_gives_what_a_written_constant_may_hold},
    {"instances_are_complete_where_they_are_read", instances_are_complete_where_they_are_read},
    {"exported_constants_are_places", exported_constants_are_places},
    {"a_generic_enums_case_is_a_constant", a_generic_enums_case_is_a_constant},
    {"an_alias_before_its_enum_has_its_cases", an_alias_before_its_enum_has_its_cases},
    {"a_payload_enums_case_has_its_value_unasked", a_payload_enums_case_has_its_value_unasked},
    {"a_default_is_made_of_a_results_success", a_default_is_made_of_a_results_success},
    {"a_type_argument_may_be_a_map_type", a_type_argument_may_be_a_map_type},
    {"generic_types_are_used_by_their_uses", generic_types_are_used_by_their_uses},
    {"instances_are_bounded", instances_are_bounded},
    {"a_limit_an_instance_passes_is_reported_at_its_call", a_limit_an_instance_passes_is_reported_at_its_call},
    {"an_instance_never_reports", an_instance_never_reports},
    {"a_value_holding_an_interface_has_no_equality_or_text", a_value_holding_an_interface_has_no_equality_or_text},
    {"distinct_interfaces_and_written_conversions_convert_by_their_rules", distinct_interfaces_and_written_conversions_convert_by_their_rules},
    {"an_interface_value_is_laid_out_as_two_words", an_interface_value_is_laid_out_as_two_words},
    {"built_in_methods_are_judged_as_members", built_in_methods_are_judged_as_members},
    {"an_interface_reference_parameter_takes_its_value_by_its_mode", an_interface_reference_parameter_takes_its_value_by_its_mode},
    {"a_hosts_functions_are_called_as_a_scripts_are", a_hosts_functions_are_called_as_a_scripts_are},
    {"a_property_is_no_variable", a_property_is_no_variable},
    {"an_event_is_emitted_and_nothing_else", an_event_is_emitted_and_nothing_else},
    {"an_annotation_goes_where_its_host_says", an_annotation_goes_where_its_host_says},
    {"an_annotations_arguments_are_held_to_its_parameters", an_annotations_arguments_are_held_to_its_parameters},
    {"an_annotations_mistakes_are_each_told_once", an_annotations_mistakes_are_each_told_once},
    {"a_constant_calls_no_host", a_constant_calls_no_host},
    {"a_property_lends_nothing", a_property_lends_nothing},
    {"a_private_method_is_its_modules", a_private_method_is_its_modules},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
