// tests/codegen/dispatch_tests.cpp - AQ330 (plans/005-data 10-2): the rows the coverage run's fuzzes may not draw, each
// named by a program that holds it in its bytecode and dispatches it on the VM, run three ways and alike. The coverage
// run runs this case (cmake/pyco_script_coverage.cmake), and fails on any row no process dispatched, so a row is never
// undispatched by the generator's draws alone (stage 08's ten and 09-4's ten, six alike, the draws moving between).

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

namespace
{
    struct _dispatched_t
    {
        const char *name;
        const char *text;
        bytecode::opcode_t opcodes[6];
        uint32_t opcode_count;
    };
} // namespace

// `[7, 7, ...]` as a `[260]int`, 1040 bytes, past CONSTANT_INLINE_BYTES: one constant repeated, so `fixed_fill`.
static void _fixed_program(char *text, size_t size)
{
    int length = snprintf(text, size, "filled :: function() [260]int {\n    return [");
    for (int index = 0; index < 260 && length > 0 && static_cast<size_t>(length) < size; index++)
    {
        length += snprintf(text + length, size - static_cast<size_t>(length), index == 0 ? "7" : ", 7");
    }
    if (length > 0 && static_cast<size_t>(length) < size)
    {
        snprintf(text + length, size - static_cast<size_t>(length), "]\n}\n\nmain :: function() int {\n    cells := filled()\n    return cells[0] + cells[259]\n}\n");
    }
}

void the_rows_the_fuzzes_miss_are_dispatched(test::context_t *context)
{
    // Stage 08's and 09-4's undispatched rows by name (AQ330), each operand a parameter so nothing folds.
    static char fixed[4096];
    _fixed_program(fixed, sizeof(fixed));
    const _dispatched_t PROGRAMS[] = {
        {"the float conversions that trap",
         "convert :: function(x float32, y float64) (uint16, int8, uint16, uint32, uint16) {\n    return uint16(x), int8(y), uint16(y), uint32(y), saturating_convert[uint16](y)\n}\n\n"
         "main :: function() (uint16, int8, uint16, uint32, uint16) {\n    return convert(300.5, 100.25)\n}\n",
         {bytecode::opcode_t::convert_checked_float32_to_uint16, bytecode::opcode_t::convert_checked_float64_to_int8, bytecode::opcode_t::convert_checked_float64_to_uint16,
          bytecode::opcode_t::convert_checked_float64_to_uint32, bytecode::opcode_t::saturating_float64_to_uint16},
         5},
        {"a fixed array filled from one constant", fixed, {bytecode::opcode_t::fixed_fill}, 1},
        {"a map's values", "main :: function() []int {\n    scores := [\"ana\": 3, \"bo\": 5]\n    scores[\"cy\"] = 8\n    return scores.values()\n}\n", {bytecode::opcode_t::map_values}, 1},
        {"a float vector's products and quotients",
         "scale :: function(a vec3, b vec3, s float) (vec3, vec3, vec3) {\n    return a * b, a / b, s / a\n}\n\nmain :: function() (vec3, vec3, vec3) {\n    return scale(vec3(1.0, 2.0, 4.0), vec3(2.0, 4.0, 8.0), 2.0)\n}\n",
         {bytecode::opcode_t::vector_multiply, bytecode::opcode_t::vector_divide, bytecode::opcode_t::vector_scalar_divide},
         3},
        {"an int vector's scalar quotient and remainders",
         "parts :: function(v ivec3, s int) (ivec3, ivec3, ivec3) {\n    return s / v, v % s, s % v\n}\n\nmain :: function() (ivec3, ivec3, ivec3) {\n    return parts(ivec3(3, 5, 7), 17)\n}\n",
         {bytecode::opcode_t::ivector_scalar_divide, bytecode::opcode_t::ivector_remainder_scalar, bytecode::opcode_t::ivector_scalar_remainder},
         3},
    };
    for (const _dispatched_t &program : PROGRAMS)
    {
        for (uint32_t index = 0; index < program.opcode_count; index++)
        {
            uint32_t held = opcodes_in(context, program.text, false, program.opcodes[index]);
            bool named = held != UINT32_MAX && held > 0;
            if (!named)
            {
                core::string_view_t name = bytecode::opcode_info(program.opcodes[index]).name;
                printf("    %s: its bytecode at O0 holds no %.*s\n", program.name, static_cast<int>(name.length), name.data);
            }
            PYCO_SCRIPT_CHECK(context, named);
        }
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}
