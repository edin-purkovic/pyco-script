// tests/bytecode/layout_tests.cpp - the one layout routine (plans/005-data 01 R6, 06 "Layout") against this compiler's
// C++: each scalar's size and alignment, and structs of them, nested and empty, by sizeof, alignof and offsetof, so a
// host that declares the same struct shares its bytes. A size past every limit saturates.

#include "cases.h"

#include <stddef.h>
#include <stdio.h>

using namespace pyco_script;

struct _empty_t
{
};

struct _empty_first_t
{
    _empty_t empty;
    int64_t value;
};

struct _empty_between_t
{
    int32_t first;
    _empty_t empty;
    int32_t second;
};

struct _empty_last_t
{
    int64_t value;
    _empty_t empty;
};

struct _empties_t
{
    _empty_t first;
    _empty_t second;
};

struct _bool_between_t
{
    int64_t first;
    bool flag;
    int64_t second;
};

struct _int8_between_t
{
    int64_t first;
    int8_t small;
    int64_t second;
};

struct _float64_after_t
{
    int32_t first;
    double second;
};

struct _inner_t
{
    int8_t small;
    double wide;
};

// The inner struct's alignment raises its parent's, whose own fields are all narrower.
struct _raised_t
{
    int8_t first;
    _inner_t inner;
    int16_t last;
};

struct _padded_t
{
    int64_t wide;
    int8_t small;
};

// A field after a struct with tail padding goes after the padding, never into it.
struct _after_padding_t
{
    _padded_t padded;
    int8_t small;
};

struct _every_scalar_t
{
    bool flag;
    int16_t a;
    uint8_t b;
    uint32_t c;
    float d;
    uint64_t e;
    int8_t f;
    uint16_t g;
    int32_t h;
    double i;
    int64_t j;
};

struct _deep_t
{
    _raised_t raised;
    _empty_t empty;
    float last;
};

static bytecode::layout_t _scalar(bytecode::type_t type)
{
    return bytecode::scalar_layout(type);
}

// Whether `fields` lay out at `offsets`, `size` bytes aligned to `alignment`, as C++ lays out the same struct; printed
// when not. The struct's layout goes into `layout`, for a struct that holds it.
template <uint32_t N>
static bool _lays_out_as(const char *name, const bytecode::layout_t (&fields)[N], const size_t (&offsets)[N], size_t size, size_t alignment, bytecode::layout_t *layout = nullptr)
{
    uint64_t found[N] = {};
    bytecode::layout_t laid = bytecode::lay_out({fields, N}, found);
    bool same = laid.size == size && laid.alignment == alignment;
    for (uint32_t index = 0; index < N; index++)
    {
        same = same && found[index] == offsets[index];
    }
    if (!same)
    {
        printf("%s: size %llu, alignment %u; C++'s %zu, %zu\n", name, static_cast<unsigned long long>(laid.size), laid.alignment, size, alignment);
        for (uint32_t index = 0; index < N; index++)
        {
            printf("  field %u at %llu; C++'s %zu\n", index, static_cast<unsigned long long>(found[index]), offsets[index]);
        }
    }
    if (layout)
    {
        *layout = laid;
    }
    return same;
}

void layouts_are_cpps(test::context_t *context)
{
    using bytecode::type_t;
    struct scalar_t
    {
        type_t type;
        size_t size;
        size_t alignment;
    };
    const scalar_t SCALARS[] = {
        {type_t::boolean, sizeof(bool), alignof(bool)},
        {type_t::int8, sizeof(int8_t), alignof(int8_t)},
        {type_t::int16, sizeof(int16_t), alignof(int16_t)},
        {type_t::int32, sizeof(int32_t), alignof(int32_t)},
        {type_t::int64, sizeof(int64_t), alignof(int64_t)},
        {type_t::uint8, sizeof(uint8_t), alignof(uint8_t)},
        {type_t::uint16, sizeof(uint16_t), alignof(uint16_t)},
        {type_t::uint32, sizeof(uint32_t), alignof(uint32_t)},
        {type_t::uint64, sizeof(uint64_t), alignof(uint64_t)},
        {type_t::float32, sizeof(float), alignof(float)},
        {type_t::float64, sizeof(double), alignof(double)},
    };
    PYCO_SCRIPT_CHECK(context, PYCO_SCRIPT_COUNT_OF(SCALARS) == bytecode::TYPE_COUNT);
    for (const scalar_t &row : SCALARS)
    {
        bytecode::layout_t layout = _scalar(row.type);
        if (layout.size != row.size || layout.alignment != row.alignment)
        {
            printf("scalar %u: size %llu, alignment %u; C++'s %zu, %zu\n", static_cast<uint32_t>(row.type), static_cast<unsigned long long>(layout.size), layout.alignment, row.size, row.alignment);
        }
        PYCO_SCRIPT_CHECK(context, layout.size == row.size && layout.alignment == row.alignment);
    }

    // A struct of no fields is one byte, as C++'s, and takes its byte as a field: first, between, last, or beside
    // another.
    bytecode::layout_t empty = bytecode::lay_out({nullptr, 0}, nullptr);
    PYCO_SCRIPT_CHECK(context, empty.size == sizeof(_empty_t) && empty.alignment == alignof(_empty_t));
    const bytecode::layout_t INT64 = _scalar(type_t::int64);
    const bytecode::layout_t INT32 = _scalar(type_t::int32);
    PYCO_SCRIPT_CHECK(context, _lays_out_as("an empty struct first", {empty, INT64}, {offsetof(_empty_first_t, empty), offsetof(_empty_first_t, value)}, sizeof(_empty_first_t), alignof(_empty_first_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("an empty struct between", {INT32, empty, INT32}, {offsetof(_empty_between_t, first), offsetof(_empty_between_t, empty), offsetof(_empty_between_t, second)}, sizeof(_empty_between_t),
                                            alignof(_empty_between_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("an empty struct last", {INT64, empty}, {offsetof(_empty_last_t, value), offsetof(_empty_last_t, empty)}, sizeof(_empty_last_t), alignof(_empty_last_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("two empty structs", {empty, empty}, {offsetof(_empties_t, first), offsetof(_empties_t, second)}, sizeof(_empties_t), alignof(_empties_t)));

    // A narrow field between wide ones, and a wide one after a narrower.
    PYCO_SCRIPT_CHECK(context, _lays_out_as("a bool between int64s", {INT64, _scalar(type_t::boolean), INT64}, {offsetof(_bool_between_t, first), offsetof(_bool_between_t, flag), offsetof(_bool_between_t, second)},
                                            sizeof(_bool_between_t), alignof(_bool_between_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("an int8 between int64s", {INT64, _scalar(type_t::int8), INT64}, {offsetof(_int8_between_t, first), offsetof(_int8_between_t, small), offsetof(_int8_between_t, second)},
                                            sizeof(_int8_between_t), alignof(_int8_between_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("a float64 after an int32", {INT32, _scalar(type_t::float64)}, {offsetof(_float64_after_t, first), offsetof(_float64_after_t, second)}, sizeof(_float64_after_t), alignof(_float64_after_t)));

    // Nested structs: an inner alignment raising its parent's, a field after an inner struct's tail padding, and a
    // struct of every scalar, out of order of width.
    bytecode::layout_t inner = {};
    PYCO_SCRIPT_CHECK(context, _lays_out_as("the inner struct", {_scalar(type_t::int8), _scalar(type_t::float64)}, {offsetof(_inner_t, small), offsetof(_inner_t, wide)}, sizeof(_inner_t), alignof(_inner_t), &inner));
    bytecode::layout_t raised = {};
    PYCO_SCRIPT_CHECK(context, _lays_out_as("an alignment raised by a nested struct", {_scalar(type_t::int8), inner, _scalar(type_t::int16)}, {offsetof(_raised_t, first), offsetof(_raised_t, inner), offsetof(_raised_t, last)},
                                            sizeof(_raised_t), alignof(_raised_t), &raised));
    bytecode::layout_t padded = {};
    PYCO_SCRIPT_CHECK(context, _lays_out_as("a struct with tail padding", {INT64, _scalar(type_t::int8)}, {offsetof(_padded_t, wide), offsetof(_padded_t, small)}, sizeof(_padded_t), alignof(_padded_t), &padded));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("a field after tail padding", {padded, _scalar(type_t::int8)}, {offsetof(_after_padding_t, padded), offsetof(_after_padding_t, small)}, sizeof(_after_padding_t), alignof(_after_padding_t)));
    PYCO_SCRIPT_CHECK(context, _lays_out_as("three levels", {raised, empty, _scalar(type_t::float32)}, {offsetof(_deep_t, raised), offsetof(_deep_t, empty), offsetof(_deep_t, last)}, sizeof(_deep_t), alignof(_deep_t)));
    PYCO_SCRIPT_CHECK(context,
                      _lays_out_as("every scalar",
                                   {_scalar(type_t::boolean), _scalar(type_t::int16), _scalar(type_t::uint8), _scalar(type_t::uint32), _scalar(type_t::float32), _scalar(type_t::uint64), _scalar(type_t::int8), _scalar(type_t::uint16),
                                    _scalar(type_t::int32), _scalar(type_t::float64), INT64},
                                   {offsetof(_every_scalar_t, flag), offsetof(_every_scalar_t, a), offsetof(_every_scalar_t, b), offsetof(_every_scalar_t, c), offsetof(_every_scalar_t, d), offsetof(_every_scalar_t, e), offsetof(_every_scalar_t, f),
                                    offsetof(_every_scalar_t, g), offsetof(_every_scalar_t, h), offsetof(_every_scalar_t, i), offsetof(_every_scalar_t, j)},
                                   sizeof(_every_scalar_t), alignof(_every_scalar_t)));

    // A size past every limit saturates at UINT64_MAX, and so does every offset after it, never wrapping.
    const bytecode::layout_t HUGE[] = {{.size = UINT64_MAX - 3, .alignment = 8}, INT64, _scalar(type_t::int8)};
    uint64_t offsets[3] = {};
    bytecode::layout_t huge = bytecode::lay_out({HUGE, 3}, offsets);
    PYCO_SCRIPT_CHECK(context, huge.size == UINT64_MAX && huge.alignment == 8 && offsets[0] == 0 && offsets[1] == UINT64_MAX && offsets[2] == UINT64_MAX);
}

void records_lay_out_as_cpp_and_lay_out_do(test::context_t *context)
{
    // R6's one routine: the structs above as a program's records, the loader's `lay_out_records` giving each record's
    // layout and each field's offset as C++ does, and as `lay_out` does over the same fields' layouts, depth included.
    using bytecode::type_t;
    constexpr uint32_t R = bytecode::RECORD_BASE;
    auto scalar = [](type_t type) { return static_cast<uint32_t>(type); };
    const uint32_t EMPTY_FIRST[] = {R + 0, scalar(type_t::int64)};
    const uint32_t EMPTY_BETWEEN[] = {scalar(type_t::int32), R + 0, scalar(type_t::int32)};
    const uint32_t EMPTY_LAST[] = {scalar(type_t::int64), R + 0};
    const uint32_t EMPTIES[] = {R + 0, R + 0};
    const uint32_t BOOL_BETWEEN[] = {scalar(type_t::int64), scalar(type_t::boolean), scalar(type_t::int64)};
    const uint32_t INT8_BETWEEN[] = {scalar(type_t::int64), scalar(type_t::int8), scalar(type_t::int64)};
    const uint32_t FLOAT64_AFTER[] = {scalar(type_t::int32), scalar(type_t::float64)};
    const uint32_t INNER[] = {scalar(type_t::int8), scalar(type_t::float64)};
    const uint32_t RAISED[] = {scalar(type_t::int8), R + 8, scalar(type_t::int16)};
    const uint32_t PADDED[] = {scalar(type_t::int64), scalar(type_t::int8)};
    const uint32_t AFTER_PADDING[] = {R + 10, scalar(type_t::int8)};
    const uint32_t DEEP[] = {R + 9, R + 0, scalar(type_t::float32)};
    const uint32_t EVERY_SCALAR[] = {scalar(type_t::boolean), scalar(type_t::int16), scalar(type_t::uint8), scalar(type_t::uint32), scalar(type_t::float32), scalar(type_t::uint64),
                                     scalar(type_t::int8),    scalar(type_t::uint16), scalar(type_t::int32), scalar(type_t::float64), scalar(type_t::int64)};
    struct row_t
    {
        const char *name;
        core::view_t<const uint32_t> fields;
        size_t size;
        size_t alignment;
        size_t offsets[11];
    };
    const row_t ROWS[] = {
        {"an empty struct", {nullptr, 0}, sizeof(_empty_t), alignof(_empty_t), {}},
        {"an empty struct first", {EMPTY_FIRST, 2}, sizeof(_empty_first_t), alignof(_empty_first_t), {offsetof(_empty_first_t, empty), offsetof(_empty_first_t, value)}},
        {"an empty struct between", {EMPTY_BETWEEN, 3}, sizeof(_empty_between_t), alignof(_empty_between_t), {offsetof(_empty_between_t, first), offsetof(_empty_between_t, empty), offsetof(_empty_between_t, second)}},
        {"an empty struct last", {EMPTY_LAST, 2}, sizeof(_empty_last_t), alignof(_empty_last_t), {offsetof(_empty_last_t, value), offsetof(_empty_last_t, empty)}},
        {"two empty structs", {EMPTIES, 2}, sizeof(_empties_t), alignof(_empties_t), {offsetof(_empties_t, first), offsetof(_empties_t, second)}},
        {"a bool between int64s", {BOOL_BETWEEN, 3}, sizeof(_bool_between_t), alignof(_bool_between_t), {offsetof(_bool_between_t, first), offsetof(_bool_between_t, flag), offsetof(_bool_between_t, second)}},
        {"an int8 between int64s", {INT8_BETWEEN, 3}, sizeof(_int8_between_t), alignof(_int8_between_t), {offsetof(_int8_between_t, first), offsetof(_int8_between_t, small), offsetof(_int8_between_t, second)}},
        {"a float64 after an int32", {FLOAT64_AFTER, 2}, sizeof(_float64_after_t), alignof(_float64_after_t), {offsetof(_float64_after_t, first), offsetof(_float64_after_t, second)}},
        {"the inner struct", {INNER, 2}, sizeof(_inner_t), alignof(_inner_t), {offsetof(_inner_t, small), offsetof(_inner_t, wide)}},
        {"an alignment raised by a nested struct", {RAISED, 3}, sizeof(_raised_t), alignof(_raised_t), {offsetof(_raised_t, first), offsetof(_raised_t, inner), offsetof(_raised_t, last)}},
        {"a struct with tail padding", {PADDED, 2}, sizeof(_padded_t), alignof(_padded_t), {offsetof(_padded_t, wide), offsetof(_padded_t, small)}},
        {"a field after tail padding", {AFTER_PADDING, 2}, sizeof(_after_padding_t), alignof(_after_padding_t), {offsetof(_after_padding_t, padded), offsetof(_after_padding_t, small)}},
        {"three levels", {DEEP, 3}, sizeof(_deep_t), alignof(_deep_t), {offsetof(_deep_t, raised), offsetof(_deep_t, empty), offsetof(_deep_t, last)}},
        {"every scalar",
         {EVERY_SCALAR, 11},
         sizeof(_every_scalar_t),
         alignof(_every_scalar_t),
         {offsetof(_every_scalar_t, flag), offsetof(_every_scalar_t, a), offsetof(_every_scalar_t, b), offsetof(_every_scalar_t, c), offsetof(_every_scalar_t, d), offsetof(_every_scalar_t, e), offsetof(_every_scalar_t, f),
          offsetof(_every_scalar_t, g), offsetof(_every_scalar_t, h), offsetof(_every_scalar_t, i), offsetof(_every_scalar_t, j)}},
    };
    constexpr uint32_t COUNT = PYCO_SCRIPT_COUNT_OF(ROWS);
    hand_record_t records[COUNT] = {};
    uint32_t fields = 0;
    for (uint32_t index = 0; index < COUNT; index++)
    {
        records[index] = {ROWS[index].fields};
        fields += ROWS[index].fields.count;
    }
    const hand_memory_t memory = {{records, COUNT}, {}};
    const bytecode::instruction_t nothing[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, &lone, 1, false, &program, &memory));
    bytecode::layout_t layouts[COUNT] = {};
    uint64_t offsets[64] = {};
    PYCO_SCRIPT_REQUIRE(context, fields <= PYCO_SCRIPT_COUNT_OF(offsets));
    bytecode::lay_out_records(&program, layouts, offsets);
    uint32_t at = 0;
    for (uint32_t index = 0; index < COUNT; index++)
    {
        const row_t &row = ROWS[index];
        bytecode::layout_t field_layouts[11] = {};
        for (uint32_t field = 0; field < row.fields.count; field++)
        {
            uint32_t type = row.fields.data[field];
            field_layouts[field] = type < bytecode::TYPE_COUNT ? _scalar(static_cast<type_t>(type)) : layouts[type - R];
        }
        uint64_t expected[11] = {};
        bytecode::layout_t laid = bytecode::lay_out({field_layouts, row.fields.count}, expected);
        const bytecode::layout_t &loaded = layouts[index];
        bool same = loaded.size == row.size && loaded.alignment == row.alignment && loaded.size == laid.size && loaded.alignment == laid.alignment && loaded.depth == laid.depth;
        for (uint32_t field = 0; field < row.fields.count; field++)
        {
            same = same && offsets[at + field] == row.offsets[field] && offsets[at + field] == expected[field];
        }
        if (!same)
        {
            printf("%s: loaded size %llu, alignment %u, depth %u; lay_out's %llu, %u, %u; C++'s %zu, %zu\n", row.name, static_cast<unsigned long long>(loaded.size), loaded.alignment, loaded.depth, static_cast<unsigned long long>(laid.size),
                   laid.alignment, laid.depth, row.size, row.alignment);
        }
        PYCO_SCRIPT_CHECK(context, same);
        at += row.fields.count;
    }
    bytecode::destroy(&program);
}
