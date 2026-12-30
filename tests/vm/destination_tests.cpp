// tests/vm/destination_tests.cpp - a row whose destination is one of its operands (plans/008-speed 02 M6, S9): `s = s +
// x` written where `s` stands. Each operation that the IR's table calls `shared` that a script can write so, its row's
// destination read out of the code as the operand's own place: what it gives, and under a refusal of each request the
// old value whole and nothing left allocated.

#include "cases.h"
#include "ir/programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // One program of a row that asks for memory: how the value `s` of `type` begins, the row, and what it is before and
    // after. `x` is "cd".
    struct made_t
    {
        const char *type;
        const char *start;
        const char *row;
        const char *before;
        const char *after;
        bytecode::opcode_t opcode;
        bool left;  // the destination is its first operand
        bool right; // and its second, or a call's third
    };

    // One of a vector's rows: the types of `v`, which it writes, and of `w`, and the row.
    struct vector_row_t
    {
        const char *type;
        const char *other;
        const char *row;
    };
} // namespace

// How many rows of the function `name` have their destination's register as the operands asked for, of `opcode` or of
// any vector's. A place that a row names twice has one register (codegen's `_named_before`).
static uint32_t _rows_onto(const bytecode::verified_program_t *program, const char *name, const bytecode::opcode_t *opcode, bool left, bool right)
{
    const uint32_t entry = function_named(program, name);
    if (entry == UINT32_MAX)
    {
        return 0;
    }
    const bytecode::function_t function = bytecode::function(bytecode::program(program), entry);
    uint32_t rows = 0;
    uint32_t words = 0;
    for (uint32_t offset = 0; offset < function.code.count; offset += words)
    {
        bytecode::instruction_t row = {};
        if (!bytecode::decode(function.code.data, function.code.count, offset, &row, &words) || words == 0)
        {
            return 0;
        }
        const bool named = opcode == nullptr || row.opcode == *opcode;
        const bool called = row.opcode == bytecode::opcode_t::string_call;
        const uint8_t third = called ? static_cast<uint8_t>(row.word >> 8) : row.c;
        const bool onto = opcode == nullptr ? row.a == row.b || row.a == row.c || row.a == static_cast<uint8_t>(row.word >> 16) : (!left || row.a == row.b) && (!right || row.a == third);
        rows += named && onto && bytecode::opcode_info(row.opcode).format != bytecode::format_t::call ? 1 : 0;
    }
    return rows;
}

static vm::ran_t _run(vm::context_t *machine, const bytecode::verified_program_t *program, const char *name, core::view_t<const uint64_t> arguments, uint64_t *result, core::tracking_allocator_t *tracking)
{
    const uint32_t function = function_named(program, name);
    return function == UINT32_MAX ? vm::ran_t::refused : vm::run(machine, program, function, arguments, result, core::allocator_of(tracking));
}

void a_row_writes_what_it_reads(test::context_t *context)
{
    using bytecode::opcode_t;
    static const char LETTERS[] = "s = \"ab{n}\"";
    static const char THREE[] = "s = [n, n + 1, n + 2]";
    static const char NAMES[] = "s = [\"a{n}\", \"b{n}\", \"c{n}\"]";
    static const made_t MADE[] = {
        {"string", LETTERS, "s = s + x", "s == \"ab7\"", "s == \"ab7cd\"", opcode_t::string_join, true, false},
        {"string", LETTERS, "s = x + s", "s == \"ab7\"", "s == \"cdab7\"", opcode_t::string_join, false, true},
        {"string", LETTERS, "s = s + s", "s == \"ab7\"", "s == \"ab7ab7\"", opcode_t::string_join, true, true},
        {"string", LETTERS, "s = s[1 ..< 3]", "s == \"ab7\"", "s == \"b7\"", opcode_t::string_slice, true, false},
        {"string", "s = \" ab{n} \"", "s = s.trim()", "s == \" ab7 \"", "s == \"ab7\"", opcode_t::string_call, true, false},
        {"string", LETTERS, "s = strings.to_upper(s)", "s == \"ab7\"", "s == \"AB7\"", opcode_t::string_call, true, false},
        {"string", "s = \"AB{n}\"", "s = strings.to_lower(s)", "s == \"AB7\"", "s == \"ab7\"", opcode_t::string_call, true, false},
        {"string", LETTERS, "s = strings.repeat(s, 3)", "s == \"ab7\"", "s == \"ab7ab7ab7\"", opcode_t::string_call, true, false},
        {"string", LETTERS, "s = strings.pad_left(s, 5, '.')", "s == \"ab7\"", "s == \"..ab7\"", opcode_t::string_call, true, false},
        {"string", LETTERS, "s = strings.pad_right(s, 5, '.')", "s == \"ab7\"", "s == \"ab7..\"", opcode_t::string_call, true, false},
        {"string", LETTERS, "s = strings.join([x, x], s)", "s == \"ab7\"", "s == \"cdab7cd\"", opcode_t::string_call, false, true},
        {"[]int", THREE, "s = s[1 ..< 3]", "s.length() == 3 && s[0] == 7 && s[2] == 9", "s.length() == 2 && s[0] == 8 && s[1] == 9", opcode_t::array_slice, true, false},
        {"[]string", NAMES, "s = s[1 ..< 3]", "s.length() == 3 && s[0] == \"a7\" && s[2] == \"c7\"", "s.length() == 2 && s[0] == \"b7\" && s[1] == \"c7\"", opcode_t::array_slice, true, false},
    };
    uint32_t refusals = 0;
    for (const made_t &made : MADE)
    {
        const char *const empty = made.type[0] != '[' ? "\"\"" : made.type[2] == 'i' ? "[]int{}" : "[]string{}";
        char text[1024] = {};
        snprintf(text, sizeof(text),
                 "import strings\n\nstart :: function(&mutable s %s, n int) {\n    %s\n}\n\nf :: function(&mutable s %s, x string) {\n    %s\n}\n\nbefore :: function(&s %s) bool {\n    return %s\n}\n\nafter :: function(&s %s) bool {\n    return %s\n}\n\n"
                 "clear :: function(&mutable s %s) {\n    s = %s\n}\n\nname :: function(&mutable x string) {\n    n := 3\n    x = if n == 3 then \"cd\" else \"{n}\"\n}\n\nunname :: function(&mutable x string) {\n    x = \"\"\n}\n\nmain :: function() bool {\n    s := %s\n    start(&mutable s, 7)\n    old := before(s)\n    x := \"\"\n    name(&mutable x)\n    f(&mutable s, x)\n    unname(&mutable x)\n    new := after(s)\n    clear(&mutable s)\n    return old && new && strings.repeat(\"a\", 1) == \"a\"\n}\n",
                 made.type, made.start, made.type, made.row, made.type, made.before, made.type, made.after, made.type, empty, empty);
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
        const uint32_t onto = _rows_onto(&program, "f", &made.opcode, made.left, made.right);
        bool right = onto == 1;
        bool whole = false;
        for (uint64_t refused = 0; refused < 100 && right && !whole; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            uint64_t slot = 0;
            const uint64_t starting[] = {reinterpret_cast<uintptr_t>(&slot), 7};
            uint64_t held = 0;
            right = _run(&machine, &program, "start", {starting, 2}, &held, &tracking) == vm::ran_t::returned;
            uint64_t given = 0; // `x`, "cd", made by the run as `s` is
            const uint64_t naming[] = {reinterpret_cast<uintptr_t>(&given)};
            right = right && _run(&machine, &program, "name", {naming, 1}, &held, &tracking) == vm::ran_t::returned;
            tracking.fail_at = refused == 0 ? 0 : core::allocation_count(&tracking) + refused;
            const uint64_t running[] = {reinterpret_cast<uintptr_t>(&slot), reinterpret_cast<uintptr_t>(&given)};
            const vm::ran_t ran = right ? _run(&machine, &program, "f", {running, 2}, &held, &tracking) : vm::ran_t::refused;
            const bool reached = refused > 0 && tracking.fail_at <= core::allocation_count(&tracking);
            tracking.fail_at = 0;
            right = right && (reached ? ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory : ran == vm::ran_t::returned);
            const uint64_t asking[] = {reinterpret_cast<uintptr_t>(&slot)};
            held = 0;
            right = right && _run(&machine, &program, reached ? "before" : "after", {asking, 1}, &held, &tracking) == vm::ran_t::returned && held == 1;
            right = right && _run(&machine, &program, "clear", {asking, 1}, &held, &tracking) == vm::ran_t::returned && _run(&machine, &program, "unname", {naming, 1}, &held, &tracking) == vm::ran_t::returned && core::live_count(&tracking) == 0;
            if (!right)
            {
                printf("%s of a %s, request %llu refused: ran %u, trap %u, %u left allocated\n", made.row, made.type, static_cast<unsigned long long>(refused), static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), core::live_count(&tracking));
            }
            whole = refused > 0 && !reached;
            refusals += reached ? 1 : 0;
            vm::destroy(&machine);
            core::destroy(&tracking);
        }
        if (onto != 1)
        {
            printf("%s of a %s: %u rows onto what they read\n", made.row, made.type, onto);
        }
        PYCO_SCRIPT_CHECK(context, right && whole);
        bytecode::destroy(&program);
        destroy(&built);
    }
    printf("pyco-script-vm-tests: %u rows onto what they read, %u requests of theirs refused\n", PYCO_SCRIPT_COUNT_OF(MADE), refusals);
    PYCO_SCRIPT_CHECK(context, refusals >= PYCO_SCRIPT_COUNT_OF(MADE));
}

void a_vectors_row_writes_what_it_reads(test::context_t *context)
{
    // A vector's row reads each operand whole before it writes, so onto either it gives what it gives beside them: the
    // bytes that the plain form writes, which has a temporary for each.
    static const vector_row_t ROWS[] = {
        {"vec3", "vec3", "v = v + w"}, {"vec3", "vec3", "v = w - v"}, {"vec3", "vec3", "v = v * v"}, {"vec3", "vec3", "v = w / v"}, {"vec3", "vec3", "v = v * 1.5"}, {"vec3", "vec3", "v = v / 1.5"}, {"vec3", "vec3", "v = 1.5 / v"},
        {"vec3", "vec3", "v = -v"}, {"vec3", "vec3", "v = abs(v)"}, {"vec3", "vec3", "v = min(v, w)"}, {"vec3", "vec3", "v = max(w, v)"}, {"vec3", "vec3", "v = clamp(v, w, v)"}, {"vec3", "vec3", "v = v.zxy"}, {"vec4", "vec4", "v = v.wwxy"},
        {"vec3", "vec3", "v = math.normalize(v)"}, {"vec3", "vec3", "v = math.cross(v, w)"}, {"vec3", "vec3", "v = math.cross(w, v)"}, {"vec3", "vec3", "v = math.floor(v)"}, {"vec3", "vec3", "v = math.mix(v, w, v)"},
        {"ivec3", "ivec3", "v = v + w"}, {"ivec3", "ivec3", "v = w * v"}, {"ivec3", "ivec3", "v = v / w"}, {"ivec3", "ivec3", "v = v % w"}, {"ivec3", "ivec3", "v = v * 3"}, {"ivec3", "ivec3", "v = v % 5"}, {"ivec3", "ivec3", "v = 60 / v"}, {"ivec3", "ivec3", "v = -v"}, {"ivec3", "ivec3", "v = v.yzx"},
        {"quat", "quat", "v = v * w"}, {"quat", "quat", "v = w * v"}, {"vec3", "quat", "v = w * v"}, {"mat3", "mat3", "v = v * w"}, {"mat4", "mat4", "v = w * v"}, {"mat4", "mat4", "v = v * v"}, {"vec4", "mat4", "v = w * v"}, {"mat4", "mat4", "v = math.transpose(v)"}, {"mat4", "mat4", "v = math.inverse(v)"},
    };
    for (const vector_row_t &row : ROWS)
    {
        char text[1024] = {};
        snprintf(text, sizeof(text), "import math\n\nf :: function(&mutable v %s, &w %s) {\n    %s\n}\n\nmain :: function() bool {\n    v := %s{}\n    w := %s{}\n    if v == v { return math.floor(1.0) == 1.0 }\n    f(&mutable v, w)\n    return v == v\n}\n", row.type, row.other, row.row, row.type, row.other);
        // Numbers, each unlike the others, as the type has them.
        const bool whole = row.type[0] == 'i';
        alignas(16) uint8_t values[2][2][64] = {};
        for (uint32_t level = 0; level < 2; level++)
        {
            for (uint32_t which = 0; which < 32; which++)
            {
                const int32_t integer = static_cast<int32_t>(which * 7 % 11 + 2);
                const float32_t number = static_cast<float32_t>(which * 7 % 11) * 0.75f + 0.5f;
                memcpy(values[level][which / 16] + which % 16 * 4, whole ? static_cast<const void *>(&integer) : &number, 4);
            }
        }
        bool right = true;
        uint32_t onto = 0;
        for (uint32_t level = 0; level < 2 && right; level++)
        {
            built_program_t built = {};
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, level == 1, false, &built, &program));
            onto = level == 1 ? _rows_onto(&program, "f", nullptr, false, false) : 0;
            vm::context_t machine = {};
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            const uint64_t running[] = {reinterpret_cast<uintptr_t>(values[level][0]), reinterpret_cast<uintptr_t>(values[level][1])};
            uint64_t held = 0;
            right = _run(&machine, &program, "f", {running, 2}, &held, &tracking) == vm::ran_t::returned;
            vm::destroy(&machine);
            core::destroy(&tracking);
            bytecode::destroy(&program);
            destroy(&built);
        }
        right = right && memcmp(values[0], values[1], sizeof(values[0])) == 0;
        if (!right || onto == 0)
        {
            printf("%s of a %s and a %s: %s, %u rows onto what they read\n", row.row, row.type, row.other, right ? "alike" : "not alike", onto);
        }
        PYCO_SCRIPT_CHECK(context, right && onto > 0);
    }
}
