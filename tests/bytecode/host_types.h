#pragma once
// bytecode/host_types.h - the types the hand-built programs that call a host's functions are made of
// (plans/007-boundary 02): programs.cpp's, which the bytecode fuzz mutates too, and the VM suite's (vm/host_tests.cpp).

#include "cases.h"

namespace host_types
{
    using pyco_script::bytecode::record_kind_t;
    using pyco_script::bytecode::text_kind_t;
    using pyco_script::bytecode::type_t;
    namespace bytecode = pyco_script::bytecode;
    namespace core = pyco_script::core;

    constexpr uint32_t R = bytecode::RECORD_BASE;
    constexpr uint32_t BOOLEAN = static_cast<uint32_t>(type_t::boolean);
    constexpr uint32_t INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint32_t UINT8 = static_cast<uint32_t>(type_t::uint8);
    constexpr uint32_t UINT64 = static_cast<uint32_t>(type_t::uint64);
    constexpr uint32_t FLOAT32 = static_cast<uint32_t>(type_t::float32);

    // ---- the types ----
    //
    // Of a host's module `test`: `level`, an enum { one = 1, two = 2, five = 5 } over uint8; `object`, a handle; `spot`
    // { on bool at 0, level at 1, count int32 at 4, maybe ?level at 8 }, 12 bytes, four of them no field's; `named`
    // { name string at 0, level at 8, maybe ?level at 9 }, 16 bytes.
    const uint32_t LEVEL_FIELD[] = {UINT8};
    const uint32_t MAYBE_LEVEL[] = {R + 1};
    const uint32_t BOOL_FIELD[] = {BOOLEAN};
    const uint32_t LEVELS_BY_NAME[] = {R + 0, UINT8};
    const uint32_t SPOT_FIELDS[] = {BOOLEAN, UINT8, INT32, R + 2};
    const uint32_t SPOT_LAYOUT[] = {12, 4, 0, 1, 4, 8};
    const uint32_t NAMED_FIELDS[] = {R + 0, UINT8, R + 2};
    const uint32_t NAMED_LAYOUT[] = {16, 8, 0, 8, 9};
    const uint32_t INT_FIELD[] = {INT32};
    const uint32_t INT_OR_LEVEL[] = {R + 8, R + 9};
    const uint32_t SPOT_FIELD[] = {R + 6};
    const uint32_t VEC3_FIELDS[] = {FLOAT32, FLOAT32, FLOAT32};
    const uint32_t STRING_FIELD[] = {R + 0};
    const uint32_t STRING_OR_LEVEL[] = {R + 16, R + 17};
    const hand_record_t RECORDS[] = {
        {{}, record_kind_t::string},                                        // 0 string
        {{LEVEL_FIELD, 1}},                                                 // 1 ?level's payload
        {{MAYBE_LEVEL, 1}, record_kind_t::optional},                        // 2 ?level
        {{BOOL_FIELD, 1}, record_kind_t::fixed, 3},                         // 3 [3]bool
        {{LEVEL_FIELD, 1}, record_kind_t::array},                           // 4 []level
        {{LEVELS_BY_NAME, 2}, record_kind_t::map},                          // 5 [string: level]
        {.fields = {SPOT_FIELDS, 4}, .layout = {SPOT_LAYOUT, 6}},           // 6 spot
        {.fields = {NAMED_FIELDS, 3}, .layout = {NAMED_LAYOUT, 5}},         // 7 named
        {{INT_FIELD, 1}},                                                   // 8 ok(int32)
        {{LEVEL_FIELD, 1}},                                                 // 9 failed(level)
        {{INT_OR_LEVEL, 2}, record_kind_t::enumeration},                    // 10 int or level
        {{BOOL_FIELD, 1}, record_kind_t::span},                             // 11 span[bool]
        {{SPOT_FIELD, 1}, record_kind_t::span},                             // 12 span[spot]
        {{VEC3_FIELDS, 3}, record_kind_t::vector},                          // 13 vec3
        {{SPOT_FIELD, 1}, record_kind_t::array},                            // 14 []spot
        {{STRING_FIELD, 1}, record_kind_t::array},                          // 15 []string
        {{STRING_FIELD, 1}},                                                // 16 ok(string)
        {{LEVEL_FIELD, 1}},                                                 // 17 failed(level)
        {{STRING_OR_LEVEL, 2}, record_kind_t::enumeration},                 // 18 string or level
    };

    // The scalars' forms are their types' numbers.
    enum form_t : uint32_t
    {
        LEVEL = bytecode::TYPE_COUNT,
        OBJECT,
        STRING,
        MAYBE,
        FLAGS,
        LEVELS,
        BY_NAME,
        SPOT,
        NAMED,
        _OK_INT,
        _FAILED_INT,
        INT_OR,
        BOOL_SPAN,
        SPOT_SPAN,
        VEC3,
        SPOTS,
        STRINGS,
        _OK_STRING,
        _FAILED_STRING,
        STRING_OR,
        FORM_COUNT,
    };
    const bytecode::text_child_input_t LEVEL_CASES[] = {{core::text("one"), 0, 1}, {core::text("two"), 0, 2}, {core::text("five"), 0, 5}};
    const bytecode::text_child_input_t OF_LEVEL[] = {{{}, LEVEL, 0}};
    const bytecode::text_child_input_t OF_BOOL[] = {{{}, BOOLEAN, 0}};
    const bytecode::text_child_input_t OF_INT[] = {{{}, INT32, 0}};
    const bytecode::text_child_input_t OF_STRING[] = {{{}, STRING, 0}};
    const bytecode::text_child_input_t OF_SPOT[] = {{{}, SPOT, 0}};
    const bytecode::text_child_input_t OF_NAME_AND_LEVEL[] = {{{}, STRING, 0}, {{}, LEVEL, 0}};
    const bytecode::text_child_input_t SPOT_CHILDREN[] = {{core::text("on"), BOOLEAN, 0}, {core::text("level"), LEVEL, 0}, {core::text("count"), INT32, 0}, {core::text("maybe"), MAYBE, 0}};
    const bytecode::text_child_input_t NAMED_CHILDREN[] = {{core::text("name"), STRING, 0}, {core::text("level"), LEVEL, 0}, {core::text("maybe"), MAYBE, 0}};
    const bytecode::text_child_input_t INT_OR_CHILDREN[] = {{{}, _OK_INT, 0}, {{}, _FAILED_INT, 0}};
    const bytecode::text_child_input_t STRING_OR_CHILDREN[] = {{{}, _OK_STRING, 0}, {{}, _FAILED_STRING, 0}};
    const bytecode::text_child_input_t COMPONENTS[] = {{{}, FLOAT32, 0}, {{}, FLOAT32, 0}, {{}, FLOAT32, 0}};
    const hand_text_form_t FORMS[] = {
        {text_kind_t::scalar, {}, 0, {}},
        {text_kind_t::scalar, {}, 1, {}},
        {text_kind_t::scalar, {}, 2, {}},
        {text_kind_t::scalar, {}, 3, {}},
        {text_kind_t::scalar, {}, 4, {}},
        {text_kind_t::scalar, {}, 5, {}},
        {text_kind_t::scalar, {}, 6, {}},
        {text_kind_t::scalar, {}, 7, {}},
        {text_kind_t::scalar, {}, 8, {}},
        {text_kind_t::scalar, {}, 9, {}},
        {text_kind_t::scalar, {}, 10, {}},
        {text_kind_t::enumeration, core::text("test.level"), UINT8, {LEVEL_CASES, 3}},
        {text_kind_t::handle, core::text("test.object"), UINT64, {}},
        {text_kind_t::string, {}, 0, {}},
        {text_kind_t::optional, {}, 2, {OF_LEVEL, 1}},
        {text_kind_t::fixed, core::text("[3]bool"), 3, {OF_BOOL, 1}},
        {text_kind_t::array, core::text("[]test.level"), 4, {OF_LEVEL, 1}},
        {text_kind_t::map, core::text("[string: test.level]"), 5, {OF_NAME_AND_LEVEL, 2}},
        {text_kind_t::structure, core::text("test.spot"), 6, {SPOT_CHILDREN, 4}},
        {text_kind_t::structure, core::text("test.named"), 7, {NAMED_CHILDREN, 3}},
        {text_kind_t::payload, {}, 8, {OF_INT, 1}},
        {text_kind_t::payload, {}, 9, {OF_LEVEL, 1}},
        {text_kind_t::result, {}, 10, {INT_OR_CHILDREN, 2}},
        {text_kind_t::span, core::text("span[bool]"), 11, {OF_BOOL, 1}},
        {text_kind_t::span, core::text("span[test.spot]"), 12, {OF_SPOT, 1}},
        {text_kind_t::vector, core::text("vec3"), 13, {COMPONENTS, 3}},
        {text_kind_t::array, core::text("[]test.spot"), 14, {OF_SPOT, 1}},
        {text_kind_t::array, core::text("[]string"), 15, {OF_STRING, 1}},
        {text_kind_t::payload, {}, 16, {OF_STRING, 1}},
        {text_kind_t::payload, {}, 17, {OF_LEVEL, 1}},
        {text_kind_t::result, {}, 18, {STRING_OR_CHILDREN, 2}},
    };
    static_assert(PYCO_SCRIPT_COUNT_OF(FORMS) == FORM_COUNT, "a row for each form");
    const uint32_t HOST_TYPES[] = {LEVEL, OBJECT, SPOT, NAMED};
} // namespace host_types
