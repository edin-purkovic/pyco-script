// tests/bytecode/host_tests.cpp - what a program keeps of its host (plans/007-boundary 01 Y3, D18): which of a block's
// types must be listed as a host's, and the block's record held against a host's declarations (host::held_against), one
// difference at a time and each by its sentence.

#include "cases.h"

#include "pyco-script/src/host/host.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::text_kind_t;
using bytecode::type_t;

namespace
{
    constexpr uint32_t INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint32_t R = bytecode::RECORD_BASE;

    const instruction_t NOTHING[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t LONE[1] = {{.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NOTHING, 1}, .name_range = {}}};

    // ---- the types a block lists ----
    //
    // A host's struct holding an enum each way a type holds another: `test.a` in an optional, `test.b` in an array,
    // `test.c` in a fixed array, `test.d` a map's key and `test.e` its value, `test.f` itself, and `test.g` under a
    // distinct type. Records: 0 the payload { int32 } of 1 ?int32, 2 []int32, 3 [2]int32, 4 [int32: int32], 5 the
    // struct, 6 a script's own { int32 }. Forms: 0 to 6 the enums a to g, 7 ?a, 8 []b, 9 [2]c, 10 [d: e], 11 own_g, 12
    // the struct, 13 int32, 14 the script's own, 15 another of the struct's record.
    const uint32_t ONE_FIELD[] = {INT32};
    const uint32_t OPTIONAL_FIELDS[] = {R + 0};
    const uint32_t MAP_FIELDS[] = {INT32, INT32};
    const uint32_t HOLDER_FIELDS[] = {R + 1, R + 2, R + 3, R + 4, INT32, INT32};
    const uint32_t HOLDER_LAYOUT[] = {40, 8, 0, 8, 16, 24, 32, 36};
    const hand_record_t LISTED_RECORDS[] = {{{ONE_FIELD, 1}},
                                            {{OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional},
                                            {{ONE_FIELD, 1}, bytecode::record_kind_t::array},
                                            {{ONE_FIELD, 1}, bytecode::record_kind_t::fixed, 2},
                                            {{MAP_FIELDS, 2}, bytecode::record_kind_t::map},
                                            {.fields = {HOLDER_FIELDS, 6}, .layout = {HOLDER_LAYOUT, 8}},
                                            {{ONE_FIELD, 1}}};
    const bytecode::text_child_input_t ZERO_CASE[] = {{core::text("zero"), 0, 0}};
    const bytecode::text_child_input_t OF_A[] = {{{}, 0, 0}};
    const bytecode::text_child_input_t OF_B[] = {{{}, 1, 0}};
    const bytecode::text_child_input_t OF_C[] = {{{}, 2, 0}};
    const bytecode::text_child_input_t OF_D_AND_E[] = {{{}, 3, 0}, {{}, 4, 0}};
    const bytecode::text_child_input_t HOLDER_CHILDREN[] = {{core::text("a"), 7, 0}, {core::text("b"), 8, 0}, {core::text("c"), 9, 0}, {core::text("d"), 10, 0}, {core::text("f"), 5, 0}, {core::text("g"), 11, 0}};
    const bytecode::text_child_input_t OWN_CHILDREN[] = {{core::text("x"), 13, 0}};
    const hand_text_form_t LISTED_FORMS[] = {
        {text_kind_t::enumeration, core::text("test.a"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.b"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.c"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.d"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.e"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.f"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::enumeration, core::text("test.g"), INT32, {ZERO_CASE, 1}},
        {text_kind_t::optional, {}, 1, {OF_A, 1}},
        {text_kind_t::array, core::text("[]test.b"), 2, {OF_B, 1}},
        {text_kind_t::fixed, core::text("[2]test.c"), 3, {OF_C, 1}},
        {text_kind_t::map, core::text("[test.d: test.e]"), 4, {OF_D_AND_E, 2}},
        {text_kind_t::distinct, core::text("own_g"), 6, {}},
        {text_kind_t::structure, core::text("test.holder"), 5, {HOLDER_CHILDREN, 6}},
        {text_kind_t::scalar, {}, INT32, {}},
        {text_kind_t::structure, core::text("own"), 6, {OWN_CHILDREN, 1}},
        {text_kind_t::structure, core::text("test.other"), 5, {HOLDER_CHILDREN, 6}},
    };

    struct listed_t
    {
        const char *name;
        uint32_t types[10];
        uint32_t count;
        uint32_t forms;
        bool accepted;
    };
    const listed_t LISTED[] = {
        {"every type of the host's listed", {0, 1, 2, 3, 4, 5, 6, 12}, 8, 15, true},
        {"an optional's enum unlisted", {1, 2, 3, 4, 5, 6, 12}, 7, 15, false},
        {"an array's enum unlisted", {0, 2, 3, 4, 5, 6, 12}, 7, 15, false},
        {"a fixed array's enum unlisted", {0, 1, 3, 4, 5, 6, 12}, 7, 15, false},
        {"a map's key's enum unlisted", {0, 1, 2, 4, 5, 6, 12}, 7, 15, false},
        {"a map's value's enum unlisted", {0, 1, 2, 3, 5, 6, 12}, 7, 15, false},
        {"a field's enum unlisted", {0, 1, 2, 3, 4, 6, 12}, 7, 15, false},
        {"a distinct type's enum unlisted", {0, 1, 2, 3, 4, 5, 12}, 7, 15, false},
        {"the struct unlisted", {0, 1, 2, 3, 4, 5, 6}, 7, 15, false},
        {"no type listed", {}, 0, 15, false},
        {"a declared record no form names, beside a type that is listed", {0}, 1, 7, false},
        {"an optional listed", {0, 1, 2, 3, 4, 5, 6, 7, 12}, 9, 15, false},
        {"an array listed", {0, 1, 2, 3, 4, 5, 6, 8, 12}, 9, 15, false},
        {"a script's struct listed", {0, 1, 2, 3, 4, 5, 6, 12, 14}, 9, 15, false},
        {"a declared record of two types, both listed", {0, 1, 2, 3, 4, 5, 6, 12, 15}, 9, 16, false},
        {"a declared record of two types, one listed", {0, 1, 2, 3, 4, 5, 6, 12}, 8, 16, false},
    };
} // namespace

static bool _verdict_is(test::context_t *context, const hand_memory_t *memory, const char *name, bool accepted, bytecode::rule_t rule)
{
    bytecode::program_t program = {};
    bytecode::rejection_t rejection = {};
    bytecode::verified_t verified = bytecode::verified_t::refused;
    if (build_unverified(context->allocator, LONE, 1, false, &program, memory))
    {
        verified = bytecode::verify(context->allocator, &program, &rejection);
        bytecode::destroy(&program);
    }
    bool held = accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == rule && rejection.function == bytecode::NO_FUNCTION;
    if (!held)
    {
        core::string_view_t said = bytecode::rule_name(rejection.rule);
        printf("%s: verified %u, %.*s\n", name, static_cast<uint32_t>(verified), static_cast<int>(said.length), said.data);
    }
    return held;
}

void a_block_lists_the_types_of_its_host(test::context_t *context)
{
    for (const listed_t &listed : LISTED)
    {
        const hand_memory_t memory = {.records = {LISTED_RECORDS, 7}, .constants = {}, .strings = {}, .text_forms = {LISTED_FORMS, listed.forms}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {}, .host_types = {listed.types, listed.count}};
        PYCO_SCRIPT_CHECK(context, _verdict_is(context, &memory, listed.name, listed.accepted, bytecode::rule_t::host_type));
    }
    // An enum with no struct that holds it may be a script's, listed or not; and two constants of one name are one too
    // many, however alike.
    const uint32_t first[] = {0};
    const bytecode::host_constant_t constants[] = {{core::text("test.LIMIT"), 0, 0}, {core::text("test.LIMIT"), 0, 0}};
    for (uint32_t count = 0; count < 2; count++)
    {
        const hand_memory_t alone = {.records = {LISTED_RECORDS, 5}, .constants = {}, .strings = {}, .text_forms = {LISTED_FORMS, 12}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {}, .host_types = {first, count}};
        PYCO_SCRIPT_CHECK(context, _verdict_is(context, &alone, "enums no host's struct holds", true, bytecode::rule_t::host_type));
        const hand_memory_t twice = {.records = {}, .constants = {}, .strings = {}, .text_forms = {LISTED_FORMS, 1}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {}, .host_types = {}, .host_constants = {constants, count + 1}};
        PYCO_SCRIPT_CHECK(context, _verdict_is(context, &twice, "a constant's name once, then twice", count == 0, bytecode::rule_t::host_constant));
    }
}

// ---- a program against a host ---------------------------------------------------------------------------------------

namespace
{
    // The host HOST_MEMORY's program was compiled against (programs.cpp), its rows in an array a case may change.
    constexpr uint32_t TYPE_ROWS = 18;
    struct described_t
    {
        host::type_t types[TYPE_ROWS];
        host::field_t fields[13];
        host::case_t cases[4];
        host::constant_t constants[7];
        uint32_t constant_count;
        uint8_t origin[16];
        uint8_t start[96];
        uint8_t up[12];
        char name[80];
        host::names_t type_names;
        host::names_t constant_names;
    };
    // The types' rows.
    enum row_t : uint32_t
    {
        ROW_INT = 0,
        ROW_FLOAT,
        ROW_VEC3,
        ROW_STRING,
        ROW_BOOL,
        ROW_SPOT,
        ROW_OBJECT,
        ROW_MAYBE_OBJECT,
        ROW_MARKS,
        ROW_SPOTS,
        ROW_LEVEL,
        ROW_PARTICLE,
        ROW_HOLDER,
        ROW_VEC4, // from here on none of the program's
        ROW_THREE,
        ROW_INTS,
        ROW_MAP,
        ROW_TOP,
    };
} // namespace

static host::type_t _row(host::type_kind_t kind, const char *name, uint32_t element = 0, uint32_t length = 0)
{
    return {.kind = kind, .name = core::text(name), .scalar = type_t::int32, .element = element, .value = 0, .length = length, .first = 0, .count = 0, .size = 0, .alignment = 0, .module = host::NO_MODULE};
}

static void _declare(described_t *host)
{
    *host = {};
    host->types[ROW_INT] = _row(host::type_kind_t::scalar, "int");
    host->types[ROW_FLOAT] = _row(host::type_kind_t::scalar, "float");
    host->types[ROW_FLOAT].scalar = type_t::float32;
    host->types[ROW_VEC3] = _row(host::type_kind_t::vector, "vec3");
    host->types[ROW_STRING] = _row(host::type_kind_t::string, "string");
    host->types[ROW_BOOL] = _row(host::type_kind_t::scalar, "bool");
    host->types[ROW_BOOL].scalar = type_t::boolean;
    host->types[ROW_SPOT] = _row(host::type_kind_t::structure, "test.spot");
    host->types[ROW_OBJECT] = _row(host::type_kind_t::handle, "test.object");
    host->types[ROW_MAYBE_OBJECT] = _row(host::type_kind_t::optional, "?test.object", ROW_OBJECT);
    host->types[ROW_MARKS] = _row(host::type_kind_t::fixed, "[2]int", ROW_INT, 2);
    host->types[ROW_SPOTS] = _row(host::type_kind_t::array, "[]test.spot", ROW_SPOT);
    host->types[ROW_LEVEL] = _row(host::type_kind_t::enumeration, "test.level");
    host->types[ROW_PARTICLE] = _row(host::type_kind_t::structure, "test.particle");
    host->types[ROW_HOLDER] = _row(host::type_kind_t::structure, "test.holder");
    host->types[ROW_VEC4] = _row(host::type_kind_t::vector, "vec4");
    host->types[ROW_THREE] = _row(host::type_kind_t::fixed, "[3]int", ROW_INT, 3);
    host->types[ROW_INTS] = _row(host::type_kind_t::array, "[]int", ROW_INT);
    host->types[ROW_MAP] = _row(host::type_kind_t::map, "[int: string]", ROW_INT);
    host->types[ROW_MAP].value = ROW_STRING;
    host->types[ROW_TOP] = _row(host::type_kind_t::handle, "test.top");
    const uint32_t shapes[][5] = {{ROW_SPOT, 0, 2, 16, 4}, {ROW_PARTICLE, 2, 9, 96, 16}, {ROW_HOLDER, 11, 2, 40, 8}, {ROW_LEVEL, 0, 3, 0, 0}};
    for (const uint32_t *shape : shapes)
    {
        host->types[shape[0]].first = shape[1];
        host->types[shape[0]].count = shape[2];
        host->types[shape[0]].size = shape[3];
        host->types[shape[0]].alignment = shape[4];
    }
    const uint32_t declared_rows[] = {ROW_HOLDER, ROW_LEVEL, ROW_OBJECT, ROW_PARTICLE, ROW_SPOT};
    for (uint32_t declared : declared_rows)
    {
        host->types[declared].module = 0;
    }
    const host::field_t fields[] = {{core::text("x"), ROW_INT, 0},          {core::text("y"), ROW_INT, 12},     {core::text("position"), ROW_VEC3, 0}, {core::text("velocity"), ROW_VEC3, 16}, {core::text("life"), ROW_FLOAT, 28},
                                    {core::text("rank"), ROW_LEVEL, 32},    {core::text("name"), ROW_STRING, 40}, {core::text("marks"), ROW_MARKS, 48},  {core::text("spots"), ROW_SPOTS, 56},   {core::text("home"), ROW_SPOT, 64},
                                    {core::text("active"), ROW_BOOL, 80},   {core::text("owner"), ROW_MAYBE_OBJECT, 0}, {core::text("self"), ROW_OBJECT, 24}};
    const host::case_t cases[] = {{core::text("low"), 10}, {core::text("medium"), 20}, {core::text("high"), 30}, {core::text("top"), 40}};
    memcpy(host->fields, fields, sizeof(fields));
    memcpy(host->cases, cases, sizeof(cases));
    memcpy(host->origin, HOST_MEMORY.constants.data[0].bytes.data, sizeof(host->origin));
    memcpy(host->start, HOST_MEMORY.constants.data[1].bytes.data, sizeof(host->start));
    memcpy(host->up, HOST_MEMORY.constants.data[2].bytes.data, sizeof(host->up));
    host->constants[0] = {.name = core::text("test.LIMIT"), .type = ROW_INT, .bits = 100, .text = {}, .bytes = {}};
    host->constants[1] = {.name = core::text("test.NAME"), .type = ROW_STRING, .bits = 0, .text = core::text("boss"), .bytes = {}};
    host->constants[2] = {.name = core::text("test.ORIGIN"), .type = ROW_SPOT, .bits = 0, .text = {}, .bytes = {host->origin, 16}};
    host->constants[3] = {.name = core::text("test.START"), .type = ROW_PARTICLE, .bits = 0, .text = {}, .bytes = {host->start, 96}};
    host->constants[4] = {.name = core::text("test.UP"), .type = ROW_VEC3, .bits = 0, .text = {}, .bytes = {host->up, 12}};
    host->constants[5] = {.name = core::text("test.WARNING"), .type = ROW_LEVEL, .bits = 20, .text = {}, .bytes = {}};
    host->constant_count = 6;
}

// Each row by its name, as a registry keeps them.
static bool _named(const allocator_t *allocator, core::view_t<const host::type_t> types, core::view_t<const host::constant_t> constants, host::names_t *type_names, host::names_t *constant_names)
{
    *type_names = {.allocator = allocator};
    *constant_names = {.allocator = allocator};
    bool kept = true;
    for (uint32_t index = 0; index < types.count && kept; index++)
    {
        kept = core::insert(type_names, types.data[index].name, index);
    }
    for (uint32_t index = 0; index < constants.count && kept; index++)
    {
        kept = core::insert(constant_names, constants.data[index].name, index);
    }
    return kept;
}

static bool _view(const allocator_t *allocator, described_t *host, host::declarations_t *declarations)
{
    *declarations = {.types = {host->types, TYPE_ROWS}, .fields = {host->fields, 13}, .cases = {host->cases, 4}, .constants = {host->constants, host->constant_count}, .type_names = &host->type_names, .constant_names = &host->constant_names};
    return _named(allocator, declarations->types, declarations->constants, &host->type_names, &host->constant_names);
}

// ---- what a host declares otherwise ----

static void _alike(described_t *)
{
}

static void _more(described_t *host) // what the program never used
{
    host->types[ROW_TOP].module = 0;
    host->constants[6] = {.name = core::text("test.ZERO"), .type = ROW_INT, .bits = 0, .text = {}, .bytes = {}};
    host->constant_count = 7;
}

static void _no_limit(described_t *host)
{
    host->constants[0].name = core::text("test.LIMITS");
}

static void _limit_higher(described_t *host)
{
    host->constants[0].bits = 200;
}

static void _limit_below_zero(described_t *host)
{
    host->constants[0].bits = static_cast<uint64_t>(int64_t{-5});
}

static void _limit_a_float(described_t *host)
{
    host->constants[0].type = ROW_FLOAT;
}

static void _limit_a_map(described_t *host)
{
    host->constants[0].type = ROW_MAP;
}

static void _name_another(described_t *host)
{
    host->constants[1].text = core::text("a\"b\n");
}

static void _name_long(described_t *host) // 63 letters, a letter of two bytes over the most shown, then one more
{
    memset(host->name, 'a', 63);
    memcpy(host->name + 63, "\xC3\xA9z", 3);
    host->constants[1].text = {.data = host->name, .length = 66};
}

static void _name_at_the_most(described_t *host)
{
    memset(host->name, 'b', 64);
    host->constants[1].text = {.data = host->name, .length = 64};
}

static void _origin_elsewhere(described_t *host)
{
    host->origin[12] = 6;
}

static void _origin_a_particle(described_t *host)
{
    host->constants[2].type = ROW_PARTICLE;
}

static void _start_faster(described_t *host)
{
    host->start[26] = 0xC0; // 0.5 to 1.5
}

static void _start_of_another_rank(described_t *host)
{
    host->start[32] = 30;
}

static void _start_of_no_rank(described_t *host)
{
    host->start[32] = 31;
}

static void _start_marked(described_t *host)
{
    host->start[52] = 9;
}

static void _start_unnamed(described_t *host)
{
    host->start[40] = 0;
}

static void _start_idle(described_t *host)
{
    host->start[80] = 0;
}

static void _start_at_home(described_t *host)
{
    memset(host->start + 76, 0xFF, 4); // home.y -1
}

static void _up_is_down(described_t *host)
{
    host->up[7] = 0xBF;
}

static void _warning_higher(described_t *host)
{
    host->constants[5].bits = 30;
}

static void _no_level(described_t *host)
{
    host->types[ROW_LEVEL].module = host::NO_MODULE;
}

static void _object_an_enum(described_t *host)
{
    host->types[ROW_OBJECT].kind = host::type_kind_t::enumeration;
}

static void _level_a_struct(described_t *host)
{
    host->types[ROW_LEVEL].kind = host::type_kind_t::structure;
}

static void _level_of_bytes(described_t *host)
{
    host->types[ROW_LEVEL].scalar = type_t::uint8;
}

static void _medium_higher(described_t *host)
{
    host->cases[1].value = 25;
}

static void _no_medium(described_t *host)
{
    host->cases[1].name = core::text("middle");
}

static void _no_high(described_t *host)
{
    host->types[ROW_LEVEL].count = 2;
}

static void _a_top_level(described_t *host)
{
    host->types[ROW_LEVEL].count = 4;
}

static void _a_level_before_low(described_t *host)
{
    memmove(host->cases + 1, host->cases, 3 * sizeof(host::case_t));
    host->cases[0] = {core::text("none"), 0};
    host->types[ROW_LEVEL].count = 4;
}

static void _high_before_medium(described_t *host)
{
    host::case_t medium = host->cases[1];
    host->cases[1] = host->cases[2];
    host->cases[2] = medium;
}

static void _no_self(described_t *host)
{
    host->fields[12].name = core::text("own");
}

static void _spot_of_floats(described_t *host)
{
    host->fields[0].type = ROW_FLOAT;
}

static void _velocity_closer(described_t *host)
{
    host->fields[3].offset = 12;
}

static void _velocity_farther(described_t *host)
{
    host->fields[3].offset = 20;
}

static void _velocity_of_four(described_t *host)
{
    host->fields[3].type = ROW_VEC4;
}

static void _three_marks(described_t *host)
{
    host->fields[7].type = ROW_THREE;
}

static void _spots_ints(described_t *host)
{
    host->fields[8].type = ROW_INTS;
}

static void _owner_always(described_t *host)
{
    host->fields[11].type = ROW_OBJECT;
}

static void _spot_longer(described_t *host)
{
    host->types[ROW_SPOT].size = 20;
}

static void _spot_aligned(described_t *host)
{
    host->types[ROW_SPOT].alignment = 8;
}

namespace
{
    struct difference_t
    {
        void (*change)(described_t *host);
        const char *said; // empty where the two are alike
    };
    const difference_t DIFFERENCES[] = {
        {_alike, ""},
        {_more, ""},
        {_no_limit, "test.LIMIT: this host declares no such constant"},
        {_limit_higher, "test.LIMIT: 100, and 200 in this host"},
        {_limit_below_zero, "test.LIMIT: 100, and -5 in this host"},
        {_limit_a_float, "test.LIMIT: its type is int, and float in this host"},
        {_limit_a_map, "test.LIMIT: its type is int, and [int: string] in this host"},
        {_name_another, "test.NAME: \"boss\", and \"a\\\"b\\n\" in this host"},
        {_name_long, "test.NAME: \"boss\", and \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa...\" in this host"},
        {_name_at_the_most, "test.NAME: \"boss\", and \"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\" in this host"},
        {_origin_elsewhere, "test.ORIGIN: y is 4, and 6 in this host"},
        {_origin_a_particle, "test.ORIGIN: its type is test.spot, and test.particle in this host"},
        {_start_faster, "test.START: velocity.z is 0.5, and 1.5 in this host"},
        {_start_of_another_rank, "test.START: rank is .medium, and .high in this host"},
        {_start_of_no_rank, "test.START: rank is .medium, and 31 in this host"},
        {_start_marked, "test.START: marks[1] is 8, and 9 in this host"},
        {_start_unnamed, "test.START: name is another in this host"},
        {_start_idle, "test.START: active is true, and false in this host"},
        {_start_at_home, "test.START: home.y is 4, and -1 in this host"},
        {_up_is_down, "test.UP: y is 1.0, and -1.0 in this host"},
        {_warning_higher, "test.WARNING: .medium, and .high in this host"},
        {_no_level, "test.level: this host declares no such type"},
        {_object_an_enum, "test.object: a handle, and an enum in this host"},
        {_level_a_struct, "test.level: an enum, and a struct in this host"},
        {_level_of_bytes, "test.level: its cases are int32, and uint8 in this host"},
        {_medium_higher, "test.level: medium is 20, and 25 in this host"},
        {_no_medium, "test.level: this host has no case `medium`"},
        {_no_high, "test.level: this host has no case `high`"},
        {_a_top_level, "test.level: this host has a case more, `top`"},
        {_a_level_before_low, "test.level: this host has a case more, `none`"},
        {_high_before_medium, "test.level: medium is its case 2, and 3 in this host"},
        {_no_self, "test.holder: this host has no field `self`"},
        {_spot_of_floats, "test.spot: x's type is int, and float in this host"},
        {_velocity_closer, "test.particle: velocity stands at 16, and at 12 in this host"},
        {_velocity_farther, "test.particle: velocity stands at 16, and at 20 in this host"},
        {_velocity_of_four, "test.particle: velocity's type is vec3, and vec4 in this host"},
        {_three_marks, "test.particle: marks's type is [2]int, and [3]int in this host"},
        {_spots_ints, "test.particle: spots's type is []test.spot, and []int in this host"},
        {_owner_always, "test.holder: owner's type is ?test.object, and test.object in this host"},
        {_spot_longer, "test.spot: it takes 16 bytes, and 20 bytes in this host"},
        {_spot_aligned, "test.spot: it is aligned to 4, and to 8 in this host"},
    };
} // namespace

static bool _held_is(test::context_t *context, const bytecode::verified_program_t *program, const host::declarations_t *declarations, const char *said)
{
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    host::held_t held = host::held_against(program, declarations, context->allocator, &difference);
    bool same = held == (said[0] == '\0' ? host::held_t::alike : host::held_t::different) && core::equal(core::view(&difference), core::text(said));
    if (!same)
    {
        printf("held %u: `%.*s`\n where it is `%s`\n", static_cast<uint32_t>(held), static_cast<int>(difference.bytes.count), difference.bytes.data, said);
    }
    core::destroy(&difference);
    return same;
}

static bool _verify_hand(test::context_t *context, const hand_function_t *functions, const hand_memory_t *memory, bytecode::verified_program_t *program)
{
    bytecode::program_t built = {};
    bytecode::rejection_t rejection = {};
    return build_hand(context->allocator, functions, 1, false, &built, memory) && bytecode::verify(context->allocator, &built, &rejection, program) == bytecode::verified_t::accepted;
}

void a_program_is_held_against_a_host(test::context_t *context)
{
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _verify_hand(context, HOST_FUNCTIONS, &HOST_MEMORY, &program));
    static described_t host;
    for (const difference_t &difference : DIFFERENCES)
    {
        _declare(&host);
        difference.change(&host);
        host::declarations_t declarations = {};
        PYCO_SCRIPT_REQUIRE(context, _view(context->allocator, &host, &declarations));
        PYCO_SCRIPT_CHECK(context, _held_is(context, &program, &declarations, difference.said));
        // An allocator that refuses at any place: said so, whatever is written by then, and nothing kept.
        bool clean = true;
        for (uint64_t refused = 1; refused < 1000 && clean; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
            core::string_builder_t out = {.bytes = {.allocator = core::allocator_of(&tracking)}};
            host::held_t held = host::held_against(&program, &declarations, core::allocator_of(&tracking), &out);
            bool reached = tracking.fail_at <= core::allocation_count(&tracking);
            core::destroy(&out);
            clean = (reached ? held == host::held_t::refused : held != host::held_t::refused) && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
            core::destroy(&tracking);
            if (!reached)
            {
                break;
            }
        }
        PYCO_SCRIPT_CHECK(context, clean);
        core::destroy(&host.type_names);
        core::destroy(&host.constant_names);
    }
    // A program with nothing of a host's is every host's, one that declares nothing among them.
    bytecode::verified_program_t plain = {};
    PYCO_SCRIPT_REQUIRE(context, _verify_hand(context, TEXT_FUNCTIONS, &TEXT_MEMORY, &plain));
    const host::declarations_t none = {};
    PYCO_SCRIPT_CHECK(context, _held_is(context, &plain, &none, ""));
    PYCO_SCRIPT_CHECK(context, _held_is(context, &program, &none, "test.spot: this host declares no such type"));
    bytecode::destroy(&plain);
    bytecode::destroy(&program);
}

void a_constant_held_apart_is_held_against_a_host(test::context_t *context)
{
    // A constant whose large fields are nodes of their own (005/06 R36), one inside another, and one all zero a run of
    // them: read whole, the gaps of its declared layout included. Records: 0 [300]int32, 1,200 bytes; 1 the payload of
    // 2 ?[300]int32, 1,204 bytes; 3 big { int32 head at 0, [300]int32 body at 8, ?[300]int32 rest at 1216, spare at
    // 2424, int32 tail at 3632 }, 3,640 bytes. Constants: 0 the body, its 250th 7; 1 some of it, the rest; 2 the whole,
    // head 1, no spare and tail 2.
    static const uint32_t payload[] = {R + 0};
    static const uint32_t optional[] = {R + 1};
    static const uint32_t big[] = {INT32, R + 0, R + 2, R + 2, INT32};
    static const uint32_t layout[] = {3640, 8, 0, 8, 1216, 2424, 3632};
    const hand_record_t records[] = {{{ONE_FIELD, 1}, bytecode::record_kind_t::fixed, 300}, {{payload, 1}}, {{optional, 1}, bytecode::record_kind_t::optional}, {.fields = {big, 5}, .layout = {layout, 7}}};
    static uint8_t body[1200] = {};
    body[1000] = 7;
    static const uint8_t present[4] = {1, 0, 0, 0};
    static const uint32_t rest_references[] = {0, 0, 0};
    static uint8_t own[8 + 8 + 4 + 12] = {};
    own[0] = 1;  // head
    own[24] = 2; // tail: 8 bytes up to the body, 8 up to the rest, 4 up to the spare, 4 up to it
    static const uint32_t references[] = {8, 0, 0, 1216, 1, 2, 2424, bytecode::MEMORY_CONSTANT_ZERO, 1204};
    const hand_constant_t constants[] = {{0, {body, 1200}, {}}, {2, {present, 4}, {rest_references, 3}}, {3, {own, 32}, {references, 9}}};
    const bytecode::text_child_input_t of_int[] = {{{}, 0, 0}};
    const bytecode::text_child_input_t of_body[] = {{{}, 1, 0}};
    const bytecode::text_child_input_t of_big[] = {{core::text("head"), 0, 0}, {core::text("body"), 1, 0}, {core::text("rest"), 2, 0}, {core::text("spare"), 2, 0}, {core::text("tail"), 0, 0}};
    const hand_text_form_t forms[] = {{text_kind_t::scalar, {}, INT32, {}}, {text_kind_t::fixed, core::text("[300]int"), 0, {of_int, 1}}, {text_kind_t::optional, {}, 2, {of_body, 1}}, {text_kind_t::structure, core::text("test.big"), 3, {of_big, 5}}};
    const uint32_t types[] = {3};
    const bytecode::host_constant_t named[] = {{core::text("test.BIG"), 3, 2}};
    const hand_memory_t memory = {.records = {records, 4}, .constants = {constants, 3}, .strings = {}, .text_forms = {forms, 4}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {}, .host_types = {types, 1}, .host_constants = {named, 1}};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _verify_hand(context, LONE, &memory, &program));

    host::type_t rows[] = {_row(host::type_kind_t::scalar, "int"), _row(host::type_kind_t::fixed, "[300]int", 0, 300), _row(host::type_kind_t::optional, "?[300]int", 1), _row(host::type_kind_t::structure, "test.big")};
    rows[3].count = 5;
    rows[3].size = 3640;
    rows[3].alignment = 8;
    rows[3].module = 0;
    const host::field_t fields[] = {{core::text("head"), 0, 0}, {core::text("body"), 1, 8}, {core::text("rest"), 2, 1216}, {core::text("spare"), 2, 2424}, {core::text("tail"), 0, 3632}};
    struct change_t
    {
        uint32_t at;
        uint8_t byte;
        const char *said;
    };
    const change_t changes[] = {{0, 1, ""},
                                {0, 3, "test.BIG: head is 1, and 3 in this host"},
                                {1008, 8, "test.BIG: body[250] is 7, and 8 in this host"},
                                {1204, 5, "test.BIG: body[299] is 0, and 5 in this host"},
                                {2216, 9, "test.BIG: rest is another in this host"},
                                {2416, 0, "test.BIG: rest is another in this host"},
                                {2424, 1, "test.BIG: spare is another in this host"},
                                {3632, 3, "test.BIG: tail is 2, and 3 in this host"}};
    for (const change_t &change : changes)
    {
        static uint8_t whole[3640];
        memset(whole, 0, sizeof(whole));
        whole[0] = 1;
        whole[1008] = 7;
        whole[2216] = 7;
        whole[2416] = 1;
        whole[3632] = 2;
        whole[change.at] = change.byte;
        const host::constant_t constant[] = {{.name = core::text("test.BIG"), .type = 3, .bits = 0, .text = {}, .bytes = {whole, 3640}}};
        host::names_t type_names = {};
        host::names_t constant_names = {};
        PYCO_SCRIPT_REQUIRE(context, _named(context->allocator, {rows, 4}, {constant, 1}, &type_names, &constant_names));
        const host::declarations_t declarations = {.types = {rows, 4}, .fields = {fields, 5}, .cases = {}, .constants = {constant, 1}, .type_names = &type_names, .constant_names = &constant_names};
        PYCO_SCRIPT_CHECK(context, _held_is(context, &program, &declarations, change.said));
        core::destroy(&type_names);
        core::destroy(&constant_names);
    }
    bytecode::destroy(&program);
}

// ---- the functions a block calls of its host (plans/007-boundary 02 B1, N1, N9) -------------------------------------

namespace
{
    // Over the types above: `test.holder.grow`, (&holder); `test.first`, (int32) int32; and `test.pick`, (int32,
    // &mutable holder) (int32, ?test.a) with two traps. Each signature's own rows, so an edit reaches one alone.
    constexpr uint32_t HOLDER_FORM = 12;
    constexpr uint32_t INT_FORM = 13;
    constexpr uint32_t MAYBE_FORM = 7;

    struct called_t
    {
        type_t types[5][4];
        bytecode::parameter_mode_t modes[5][4];
        type_t results[5][2];
        bytecode::slot_t slots[5][2];
        bytecode::signature_t signatures[5];
        uint32_t forms[4][5];
        uint32_t traps[4];
        bytecode::host_function_t functions[4];
        uint32_t function_count;
        bytecode::host_trap_t raised[2];
        uint32_t types_listed[9];
        uint32_t type_count;
        instruction_t code[2];
    };

    constexpr bytecode::parameter_mode_t BY_VALUE = bytecode::parameter_mode_t::value;
    constexpr bytecode::parameter_mode_t BY_REFERENCE = bytecode::parameter_mode_t::reference;
    constexpr bytecode::parameter_mode_t TO_WRITE = bytecode::parameter_mode_t::mutable_reference;
} // namespace

static void _call_rows(called_t *called)
{
    const type_t ADDRESS = type_t::address;
    const type_t INT = type_t::int32;
    *called = {
        .types = {{ADDRESS}, {INT}, {INT, ADDRESS, ADDRESS}, {INT}, {ADDRESS, INT}},
        .modes = {{BY_REFERENCE}, {BY_VALUE}, {BY_VALUE, TO_WRITE, BY_VALUE}, {TO_WRITE}, {BY_VALUE, BY_VALUE}},
        .results = {{}, {INT}, {INT}, {INT}, {}},
        .slots = {{{bytecode::slot_kind_t::parameter, 5, 0}}, {}, {{bytecode::slot_kind_t::parameter, 5, 0}, {bytecode::slot_kind_t::result, 1, 0}}, {}, {{bytecode::slot_kind_t::result, 1, 0}}},
        .signatures = {},
        .forms = {{HOLDER_FORM}, {INT_FORM, INT_FORM}, {INT_FORM, HOLDER_FORM, INT_FORM, MAYBE_FORM}, {}},
        .traps = {0, 1},
        .functions = {},
        .function_count = 3,
        .raised = {{.module = core::text("test"), .name = core::text("lost"), .whole = {}}, {.module = core::text("test"), .name = core::text("refused"), .whole = {}}},
        .types_listed = {0, 1, 2, 3, 4, 5, 6, HOLDER_FORM},
        .type_count = 8,
        .code = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}},
    };
    const uint32_t parameters[] = {1, 1, 3, 1, 2};
    const uint32_t results[] = {0, 1, 1, 1, 0};
    const uint32_t backs[] = {0, 0, 0, 1, 0};
    const uint32_t slots[] = {1, 0, 2, 0, 1};
    for (uint32_t index = 0; index < 5; index++)
    {
        called->signatures[index] = {.parameters = {called->types[index], parameters[index]}, .modes = {called->modes[index], parameters[index]}, .results = {called->results[index], results[index]}, .write_back_count = backs[index], .slots = {called->slots[index], slots[index]}};
    }
    called->functions[0] = {.module = {}, .type_form = HOLDER_FORM, .name = core::text("grow"), .signature = 0, .effect = bytecode::host_effect_t::reads, .forms = {called->forms[0], 1}, .traps = {}};
    called->functions[1] = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("first"), .signature = 1, .effect = bytecode::host_effect_t::pure, .forms = {called->forms[1], 2}, .traps = {}};
    called->functions[2] = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("pick"), .signature = 2, .effect = bytecode::host_effect_t::writes, .forms = {called->forms[2], 4}, .traps = {called->traps, 2}};
}

namespace
{
    enum class spoiled_t : uint32_t
    {
        nothing = 0,
        a_result_before_another,
        a_name_of_no_utf8,
        no_name,
        a_module_and_a_type,
        no_module_and_no_type,
        two_functions_of_one_name,
        functions_out_of_order,
        a_type_no_method_has,
        a_type_past_the_forms,
        another_types_receiver,
        no_receiver,
        a_signature_past_the_last,
        an_effect_past_the_last,
        a_pure_function_that_writes,
        a_reading_function_that_writes_a_scalar,
        a_form_too_few,
        a_form_too_many,
        a_form_past_the_last,
        another_scalars_form,
        a_scalars_form_for_a_record,
        a_result_of_another_record,
        a_results_place_before_an_argument,
        a_result_of_an_unlisted_enum,
        a_trap_past_the_last,
        traps_out_of_order,
        a_trap_twice,
        a_trap_of_no_module,
        trap_rows_out_of_order,
        a_trap_name_of_no_utf8,
        a_call_of_no_function,
        a_call_with_an_argument_too_few,
        an_event,
        an_event_that_gives_a_number,
        an_event_that_gives_a_record,
        an_event_that_takes_a_reference,
        an_event_of_a_type,
        an_event_that_raises,
    };

    struct spoiling_t
    {
        const char *name;
        spoiled_t what;
        bytecode::rule_t rule; // `block_size` for one that is accepted
    };
    const spoiling_t SPOILINGS[] = {
        {"nothing", spoiled_t::nothing, bytecode::rule_t::block_size},
        {"a record's result declared before a scalar's", spoiled_t::a_result_before_another, bytecode::rule_t::block_size},
        {"an event", spoiled_t::an_event, bytecode::rule_t::block_size},
        {"an event that gives a number back", spoiled_t::an_event_that_gives_a_number, bytecode::rule_t::host_function},
        {"an event that gives a record back", spoiled_t::an_event_that_gives_a_record, bytecode::rule_t::host_function},
        {"an event that takes a reference", spoiled_t::an_event_that_takes_a_reference, bytecode::rule_t::host_function},
        {"an event of a type", spoiled_t::an_event_of_a_type, bytecode::rule_t::host_function},
        {"an event that names a trap", spoiled_t::an_event_that_raises, bytecode::rule_t::host_function},
        {"a name of no UTF-8", spoiled_t::a_name_of_no_utf8, bytecode::rule_t::host_function},
        {"no name", spoiled_t::no_name, bytecode::rule_t::host_function},
        {"a module and a type", spoiled_t::a_module_and_a_type, bytecode::rule_t::host_function},
        {"no module and no type", spoiled_t::no_module_and_no_type, bytecode::rule_t::host_function},
        {"two functions of one name", spoiled_t::two_functions_of_one_name, bytecode::rule_t::host_function},
        {"functions out of order", spoiled_t::functions_out_of_order, bytecode::rule_t::host_function},
        {"a method of an optional", spoiled_t::a_type_no_method_has, bytecode::rule_t::host_function},
        {"a method of a type past the forms", spoiled_t::a_type_past_the_forms, bytecode::rule_t::host_function},
        {"a method whose first parameter is no value of its type", spoiled_t::another_types_receiver, bytecode::rule_t::host_function},
        {"a method that takes nothing and gives its type", spoiled_t::no_receiver, bytecode::rule_t::host_function},
        {"a signature past the last", spoiled_t::a_signature_past_the_last, bytecode::rule_t::host_function},
        {"an effect past the last", spoiled_t::an_effect_past_the_last, bytecode::rule_t::host_function},
        {"a `pure` function that writes its argument", spoiled_t::a_pure_function_that_writes, bytecode::rule_t::host_function},
        {"a `reads` function that writes its scalar argument", spoiled_t::a_reading_function_that_writes_a_scalar, bytecode::rule_t::host_function},
        {"a form too few", spoiled_t::a_form_too_few, bytecode::rule_t::host_function_form},
        {"a form too many", spoiled_t::a_form_too_many, bytecode::rule_t::host_function_form},
        {"a form past the last", spoiled_t::a_form_past_the_last, bytecode::rule_t::host_function_form},
        {"another scalar's form", spoiled_t::another_scalars_form, bytecode::rule_t::host_function_form},
        {"a scalar's form for a record", spoiled_t::a_scalars_form_for_a_record, bytecode::rule_t::host_function_form},
        {"a result of another record", spoiled_t::a_result_of_another_record, bytecode::rule_t::host_function_form},
        {"a result's place before an argument", spoiled_t::a_results_place_before_an_argument, bytecode::rule_t::host_function_form},
        {"a result of an enum that is not listed", spoiled_t::a_result_of_an_unlisted_enum, bytecode::rule_t::host_type},
        {"a trap past the last", spoiled_t::a_trap_past_the_last, bytecode::rule_t::host_trap},
        {"a function's traps out of order", spoiled_t::traps_out_of_order, bytecode::rule_t::host_trap},
        {"a function's trap twice", spoiled_t::a_trap_twice, bytecode::rule_t::host_trap},
        {"a trap of no module", spoiled_t::a_trap_of_no_module, bytecode::rule_t::host_trap},
        {"the traps out of order", spoiled_t::trap_rows_out_of_order, bytecode::rule_t::host_trap},
        {"a trap's name of no UTF-8", spoiled_t::a_trap_name_of_no_utf8, bytecode::rule_t::host_trap},
        {"a call of no function", spoiled_t::a_call_of_no_function, bytecode::rule_t::host_callee},
        {"a call with an argument too few", spoiled_t::a_call_with_an_argument_too_few, bytecode::rule_t::call_counts},
    };
} // namespace

static void _spoil(called_t *called, spoiled_t what)
{
    bytecode::host_function_t *functions = called->functions;
    switch (what)
    {
    case spoiled_t::nothing:
        break;
    case spoiled_t::a_result_before_another:
        called->forms[2][2] = MAYBE_FORM;
        called->forms[2][3] = INT_FORM;
        break;
    case spoiled_t::a_name_of_no_utf8:
        functions[1].name = core::text("fir\xFFst");
        break;
    case spoiled_t::no_name:
        functions[1].name = {};
        break;
    case spoiled_t::a_module_and_a_type:
        functions[0].module = core::text("test");
        break;
    case spoiled_t::no_module_and_no_type:
        functions[0].type_form = bytecode::NO_TYPE_FORM;
        break;
    case spoiled_t::two_functions_of_one_name:
        functions[2].name = core::text("first");
        break;
    case spoiled_t::functions_out_of_order:
        functions[1].name = core::text("quiet");
        break;
    case spoiled_t::a_type_no_method_has:
        functions[0].type_form = MAYBE_FORM;
        break;
    case spoiled_t::a_type_past_the_forms:
        functions[0].type_form = 99;
        break;
    case spoiled_t::another_types_receiver:
        functions[0].signature = 1;
        functions[0].forms = {called->forms[1], 2};
        break;
    case spoiled_t::no_receiver:
        called->slots[0][0].kind = bytecode::slot_kind_t::result; // whose form is its type's, as a receiver's would be
        called->modes[0][0] = BY_VALUE;
        break;
    case spoiled_t::a_signature_past_the_last:
        functions[1].signature = 9;
        break;
    case spoiled_t::an_effect_past_the_last:
        functions[1].effect = static_cast<bytecode::host_effect_t>(bytecode::HOST_EFFECT_COUNT);
        break;
    case spoiled_t::a_pure_function_that_writes:
        functions[2].effect = bytecode::host_effect_t::pure;
        break;
    case spoiled_t::a_reading_function_that_writes_a_scalar:
        functions[1].signature = 3;
        functions[1].forms = {called->forms[1], 1};
        functions[1].effect = bytecode::host_effect_t::reads;
        break;
    case spoiled_t::a_form_too_few:
        functions[2].forms.count = 3;
        break;
    case spoiled_t::a_form_too_many:
        functions[2].forms.count = 5;
        called->forms[2][4] = INT_FORM;
        break;
    case spoiled_t::a_form_past_the_last:
        called->forms[1][1] = 99;
        break;
    case spoiled_t::another_scalars_form:
        called->types[1][0] = type_t::uint32;
        break;
    case spoiled_t::a_scalars_form_for_a_record:
        called->forms[2][1] = INT_FORM;
        break;
    case spoiled_t::a_result_of_another_record:
        called->slots[2][1].record = 2;
        break;
    case spoiled_t::a_results_place_before_an_argument:
        functions[1].signature = 4;
        called->forms[1][0] = INT_FORM;
        called->forms[1][1] = MAYBE_FORM;
        break;
    case spoiled_t::a_result_of_an_unlisted_enum:
        // Every other type goes too, so the walk begins at the functions' forms alone.
        called->function_count = 2;
        functions[0] = functions[1];
        functions[0].signature = 1;
        called->forms[1][1] = 14 + 1; // an enum over int32 no type lists
        functions[1] = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("second"), .signature = 1, .effect = bytecode::host_effect_t::pure, .forms = {called->forms[1], 2}, .traps = {}};
        break;
    case spoiled_t::a_trap_past_the_last:
        called->traps[1] = 2;
        break;
    case spoiled_t::traps_out_of_order:
        called->traps[0] = 1;
        called->traps[1] = 0;
        break;
    case spoiled_t::a_trap_twice:
        called->traps[1] = 0;
        break;
    case spoiled_t::a_trap_of_no_module:
        called->raised[0].module = {};
        break;
    case spoiled_t::trap_rows_out_of_order:
        called->raised[0].name = core::text("untold");
        break;
    case spoiled_t::a_trap_name_of_no_utf8:
        called->raised[1].name = core::text("ref\xC3");
        break;
    case spoiled_t::a_call_of_no_function:
        called->code[0] = {.opcode = opcode_t::host_call, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3};
        break;
    case spoiled_t::a_call_with_an_argument_too_few:
        called->code[0] = {.opcode = opcode_t::host_call, .a = 0, .b = 0, .c = 1, .d = 0, .word = 1};
        break;
    case spoiled_t::an_event:
    case spoiled_t::an_event_that_raises:
        called->signatures[1].results.count = 0;
        functions[1].forms.count = 1;
        functions[1].effect = bytecode::host_effect_t::event;
        functions[1].traps.data = called->traps;
        functions[1].traps.count = what == spoiled_t::an_event ? 0 : 1;
        break;
    case spoiled_t::an_event_that_gives_a_number:
        functions[1].effect = bytecode::host_effect_t::event;
        break;
    case spoiled_t::an_event_that_gives_a_record:
        called->modes[2][1] = BY_VALUE;
        called->signatures[2].results.count = 0;
        called->forms[2][2] = MAYBE_FORM;
        functions[2].forms.count = 3;
        functions[2].effect = bytecode::host_effect_t::event;
        functions[2].traps.count = 0;
        break;
    case spoiled_t::an_event_that_takes_a_reference:
        functions[1].signature = 0;
        functions[1].forms = {called->forms[0], 1};
        functions[1].effect = bytecode::host_effect_t::event;
        break;
    case spoiled_t::an_event_of_a_type:
        called->modes[0][0] = BY_VALUE;
        functions[0].effect = bytecode::host_effect_t::event;
        break;
    }
}

void a_block_holds_what_it_calls_of_its_host(test::context_t *context)
{
    // One thing wrong at a time, each refused by its rule, and the block as it stands accepted; then it is read back
    // and written out. What no builder can write, a name or a run that stands elsewhere, the rules' table does
    // (verifier_tests.cpp).
    bytecode::text_child_input_t unlisted_case[] = {{core::text("zero"), 0, 0}};
    hand_text_form_t forms[16] = {};
    for (uint32_t index = 0; index < 15; index++)
    {
        forms[index] = LISTED_FORMS[index];
    }
    forms[15] = {text_kind_t::enumeration, core::text("test.unlisted"), INT32, {unlisted_case, 1}};
    for (const spoiling_t &spoiling : SPOILINGS)
    {
        static called_t called;
        _call_rows(&called);
        _spoil(&called, spoiling.what);
        bool calls = called.code[0].opcode == opcode_t::host_call;
        const hand_memory_t memory = {.records = {LISTED_RECORDS, PYCO_SCRIPT_COUNT_OF(LISTED_RECORDS)}, .constants = {}, .strings = {}, .text_forms = {forms, spoiling.what == spoiled_t::a_result_of_an_unlisted_enum ? 16u : 15u},
                                      .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {called.signatures, 5}, .method_tables = {}, .host_types = {called.types_listed, called.type_count}, .host_constants = {},
                                      .host_functions = {called.functions, called.function_count}, .host_traps = {called.raised, 2}};
        called.code[1] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
        const hand_function_t caller = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = calls ? 1u : 0u, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                        .code = {called.code, calls ? 2u : 1u}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
        bytecode::program_t program = {};
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verified_t::refused;
        bool built = build_unverified(context->allocator, &caller, 1, false, &program, &memory);
        verified = built ? bytecode::verify(context->allocator, &program, &rejection) : verified;
        bool accepted = spoiling.rule == bytecode::rule_t::block_size;
        bool right = accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == spoiling.rule;
        if (!right)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("%s: built %u, verified %u, %.*s\n", spoiling.name, built ? 1u : 0u, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        if (spoiling.what == spoiled_t::nothing && right)
        {
            const bytecode::host_function_t grow = bytecode::host_function(&program, 0);
            const bytecode::host_function_t pick = bytecode::host_function(&program, 2);
            PYCO_SCRIPT_CHECK(context, bytecode::host_function_count(&program) == 3 && grow.module.length == 0 && grow.type_form == HOLDER_FORM && core::equal(grow.name, core::text("grow")) && grow.effect == bytecode::host_effect_t::reads);
            PYCO_SCRIPT_CHECK(context, core::equal(pick.module, core::text("test")) && pick.type_form == bytecode::NO_TYPE_FORM && core::equal(pick.name, core::text("pick")) && pick.signature == 2 && pick.forms.count == 4 && pick.forms.data[3] == MAYBE_FORM &&
                                           pick.traps.count == 2 && pick.traps.data[1] == 1);
            PYCO_SCRIPT_CHECK(context, bytecode::host_trap_count(&program) == 2 && core::equal(bytecode::host_trap(&program, 1).whole, core::text("test.refused")) && core::equal(bytecode::host_trap(&program, 1).name, core::text("refused")));
            core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_CHECK(context, bytecode::disassemble(&program, nullptr, &listing));
            const char *const LINES[] = {"host function test.holder.grow: signature 0, reads, forms 12\n", "host function test.first: signature 1, pure, forms 13, 13\n",
                                         "host function test.pick: signature 2, writes, forms 13, 12, 13, 7, traps test.lost, test.refused\n", "host trap test.lost\nhost trap test.refused\n"};
            for (const char *line : LINES)
            {
                bool listed = false;
                uint32_t length = static_cast<uint32_t>(strlen(line));
                for (uint32_t at = 0; at + length <= listing.bytes.count && !listed; at++)
                {
                    listed = memcmp(listing.bytes.data + at, line, length) == 0;
                }
                if (!listed)
                {
                    printf("not listed: %s", line);
                }
                PYCO_SCRIPT_CHECK(context, listed);
            }
            core::destroy(&listing.bytes);
        }
        if (built)
        {
            bytecode::destroy(&program);
        }
    }
}

// ---- a function that a script gives its host (plans/007-boundary 04-3) ----------------------------------------------

namespace
{
    // `test.apply(change function(int32, &mutable string) (int32, string), int32) int32`. Records: 0 the string, 1 the
    // function's, of signature 0. Forms: 0 int32, 1 uint32, 2 the string, 3 the function's, and 4 a second of its kind.
    constexpr uint32_t VALUE = static_cast<uint32_t>(bytecode::parameter_mode_t::value);
    constexpr uint32_t REFERENCE = static_cast<uint32_t>(bytecode::parameter_mode_t::reference);
    constexpr uint32_t WRITES = static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference);
    constexpr uint32_t RESULT = bytecode::FUNCTION_RESULT;

    struct formed_t
    {
        const char *name;
        uint32_t children[5][2]; // each a form and how it is passed
        uint32_t count;
        uint32_t record;
        bytecode::parameter_mode_t passed;
        bytecode::host_effect_t effect;
        bool shown; // as text, by a format
        bytecode::rule_t rule; // `block_size` for one that is accepted
    };
    constexpr bytecode::host_effect_t ENTERS = bytecode::host_effect_t::may_call_script;
    const formed_t FORMED[] = {
        {"as it is", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::block_size},
        {"a result too few", {{0, VALUE}, {2, WRITES}, {0, RESULT}}, 3, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a result too many", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}, {0, RESULT}}, 5, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"no child", {}, 0, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a parameter of another scalar", {{1, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a string for a scalar", {{2, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a result of another scalar", {{0, VALUE}, {2, WRITES}, {1, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a written parameter said to be read", {{0, VALUE}, {2, REFERENCE}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a written parameter said to be a copy", {{0, VALUE}, {2, VALUE}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a copy said to be written", {{0, WRITES}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a parameter said to be a result", {{0, RESULT}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a result said to be a parameter", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, VALUE}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a child passed in no way there is", {{0, RESULT + 1}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::text_form_child},
        {"a child past the forms", {{9, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::text_form_child},
        {"a function for a scalar", {{3, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, false, bytecode::rule_t::function_form},
        {"a record of no function", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 0, BY_VALUE, ENTERS, false, bytecode::rule_t::text_form_operand},
        {"a host's function that runs no script", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, bytecode::host_effect_t::writes, false, bytecode::rule_t::host_function_form},
        {"a function by `&`", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_REFERENCE, ENTERS, false, bytecode::rule_t::host_function_form},
        {"a function shown as text", {{0, VALUE}, {2, WRITES}, {0, RESULT}, {2, RESULT}}, 4, 1, BY_VALUE, ENTERS, true, bytecode::rule_t::text_format},
    };
} // namespace

void a_functions_form_says_what_it_takes_and_how(test::context_t *context)
{
    const hand_record_t records[] = {{{}, bytecode::record_kind_t::string}, {{}, bytecode::record_kind_t::function, 0}};
    const bytecode::text_child_input_t right[] = {{{}, 0, VALUE}, {{}, 2, WRITES}, {{}, 0, RESULT}, {{}, 2, RESULT}};
    const type_t types[] = {type_t::int32, type_t::address, type_t::address};
    const type_t host_types[] = {type_t::address, type_t::int32};
    const type_t results[] = {type_t::int32};
    const bytecode::parameter_mode_t modes[] = {BY_VALUE, TO_WRITE, BY_VALUE};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::parameter, 0, 0}, {bytecode::slot_kind_t::result, 0, 0}};
    const bytecode::slot_t host_slots[] = {{bytecode::slot_kind_t::parameter, 1, 0}};
    for (const formed_t &formed : FORMED)
    {
        bytecode::text_child_input_t children[5] = {};
        for (uint32_t at = 0; at < formed.count; at++)
        {
            children[at] = {{}, formed.children[at][0], formed.children[at][1]};
        }
        // The one a case spoils stands last, after a right one where it names that.
        const hand_text_form_t forms[] = {{text_kind_t::scalar, {}, INT32, {}}, {text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::uint32), {}}, {text_kind_t::string, {}, 0, {}}, {text_kind_t::function, {}, 1, {right, 4}}, {text_kind_t::function, {}, formed.record, {children, formed.count}}};
        const hand_text_format_t shown[] = {{4, {}}};
        const bytecode::parameter_mode_t host_modes[] = {formed.passed, BY_VALUE};
        const bytecode::signature_t signatures[] = {{.parameters = {types, 3}, .modes = {modes, 3}, .results = {results, 1}, .write_back_count = 0, .slots = {slots, 2}}, {.parameters = {host_types, 2}, .modes = {host_modes, 2}, .results = {results, 1}, .write_back_count = 0, .slots = {host_slots, 1}}};
        const uint32_t host_forms[] = {4, 0, 0};
        const bytecode::host_function_t functions[] = {{.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("apply"), .signature = 1, .effect = formed.effect, .forms = {host_forms, 3}, .traps = {}}};
        const hand_memory_t memory = {.records = {records, 2}, .constants = {}, .strings = {}, .text_forms = {forms, 5}, .text_formats = {shown, formed.shown ? 1u : 0u}, .arrays = {}, .maps = {}, .signatures = {signatures, 2}, .host_functions = {functions, 1}};
        PYCO_SCRIPT_CHECK(context, _verdict_is(context, &memory, formed.name, formed.rule == bytecode::rule_t::block_size, formed.rule));
        if (formed.rule != bytecode::rule_t::block_size)
        {
            continue;
        }
        // And read back in a listing.
        static const char LINE[] = "text form 4: function, record 1: form 0, &mutable form 2, gives form 0, gives form 2\n";
        bytecode::program_t program = {};
        core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
        bool listed = false;
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, LONE, 1, false, &program, &memory) && bytecode::disassemble(&program, nullptr, &listing));
        for (uint32_t at = 0; at + sizeof(LINE) - 1 <= listing.bytes.count && !listed; at++)
        {
            listed = memcmp(listing.bytes.data + at, LINE, sizeof(LINE) - 1) == 0;
        }
        PYCO_SCRIPT_CHECK(context, listed);
        core::destroy(&listing.bytes);
        bytecode::destroy(&program);
    }
    // A function that takes the first, record 2 of signature 1: a form of the program's, and no host's function takes
    // it.
    const hand_record_t deeper_records[] = {records[0], records[1], {{}, bytecode::record_kind_t::function, 1}};
    const bytecode::text_child_input_t takes[] = {{{}, 3, VALUE}};
    const hand_text_form_t forms[] = {{text_kind_t::scalar, {}, INT32, {}}, {text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::uint32), {}}, {text_kind_t::string, {}, 0, {}}, {text_kind_t::function, {}, 1, {right, 4}}, {text_kind_t::function, {}, 2, {takes, 1}}};
    const bytecode::parameter_mode_t by_value[] = {BY_VALUE, BY_VALUE};
    for (uint32_t given = 1; given <= 2; given++)
    {
        const bytecode::slot_t given_slots[] = {{bytecode::slot_kind_t::parameter, given, 0}};
        const bytecode::signature_t signatures[] = {{.parameters = {types, 3}, .modes = {modes, 3}, .results = {results, 1}, .write_back_count = 0, .slots = {slots, 2}},
                                                    {.parameters = {host_types, 1}, .modes = {by_value, 1}, .results = {}, .write_back_count = 0, .slots = {host_slots, 1}},
                                                    {.parameters = {host_types, 2}, .modes = {by_value, 2}, .results = {results, 1}, .write_back_count = 0, .slots = {given_slots, 1}}};
        const uint32_t host_forms[] = {2 + given, 0, 0};
        const bytecode::host_function_t functions[] = {{.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("apply"), .signature = 2, .effect = ENTERS, .forms = {host_forms, 3}, .traps = {}}};
        const hand_memory_t memory = {.records = {deeper_records, 3}, .constants = {}, .strings = {}, .text_forms = {forms, 5}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {signatures, 3}, .host_functions = {functions, 1}};
        PYCO_SCRIPT_CHECK(context, _verdict_is(context, &memory, "a function that takes a function", given == 1, given == 1 ? bytecode::rule_t::block_size : bytecode::rule_t::host_function_form));
    }
}
