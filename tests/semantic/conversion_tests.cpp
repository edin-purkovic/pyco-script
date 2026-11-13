// tests/semantic/conversion_tests.cpp - every conversion `T(x)` by its target's kind and its operand's (AQ176): each
// pair of conversion_matrix.h compiled, held to its outcome there, compiled with nothing in error (V3) or its one error
// code, and never faulted. A pair held wrong is printed with its program's listing, and the count of pairs is printed.

#include "cases.h"
#include "programs.h"
#include "accounting.h"
#include "conversion_matrix.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

void conversions_cover_every_pair(test::context_t *context)
{
    using namespace conversion_matrix;
    target_t targets[TARGETS_MOST] = {};
    operand_value_t operands[OPERANDS_MOST] = {};
    uint32_t target_count = conversion_matrix::targets(targets);
    uint32_t operand_count = conversion_matrix::operands(operands);
    uint32_t pairs = 0;
    uint32_t wrong = 0;
    for (uint32_t t = 0; t < target_count; t++)
    {
        for (uint32_t o = 0; o < operand_count; o++)
        {
            char text[2048];
            PYCO_SCRIPT_REQUIRE(context, program(targets[t], operands[o], false, text, sizeof(text)));
            const program_file_t files[] = {{"main.pyco", text}};
            compiled_program_t compiled = {};
            compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
            const char *want = expected(targets[t], operands[o]);
            uint32_t errors = 0;
            diagnostics::code_t first = diagnostics::code_t::none;
            for (uint32_t index = 0; compiled.checked && index < diagnostics::count(&compiled.diagnostics); index++)
            {
                diagnostics::diagnostic_t shown = diagnostics::diagnostic(&compiled.diagnostics, index);
                if (shown.severity == diagnostics::severity_t::error)
                {
                    first = errors == 0 ? shown.code : first;
                    errors++;
                }
            }
            bool right = compiled.checked;
            if (want == nullptr)
            {
                right = right && errors == 0 && compiled.model.status == semantic::status_t::compiled && errors_accounted_for(&compiled.model);
            }
            else
            {
                right = right && errors == 1 && core::equal(diagnostics::code_text(first), core::text(want));
            }
            if (!right)
            {
                core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
                PYCO_SCRIPT_UNUSED(program_listing(&compiled, &out));
                char name[64];
                target_name(targets[t], name, sizeof(name));
                printf("conversion %s(%s) from %s: expected %s, got status %u:\n%.*s", name, operands[o].operand == operand_t::typed ? kind_name(operands[o].kind) : "-", operands[o].operand == operand_t::typed ? "a typed value" : text, want ? want : "compiled",
                       static_cast<uint32_t>(compiled.model.status), static_cast<int>(out.bytes.count), out.bytes.data);
                core::destroy(&out.bytes);
                wrong++;
            }
            destroy_program(&compiled);
            pairs++;
        }
    }
    printf("pyco-script-semantic-tests: the conversion matrix: %u pairs, %u of %u targets by %u operands, %u held wrong\n", pairs, target_count, target_count, operand_count, wrong);
    PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
}
