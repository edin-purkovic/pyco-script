#pragma once
// scalars/scalars.h - an entry of scalars alone, as most tests call one: found by its values' types and given and read
// back as `value_t`s, over the public header's own forms (plans/007-boundary 03-2), which take a signature's text and
// each value's address. A `&mutable` parameter's value comes back after the results, in the parameters' order.

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

namespace pyco_script
{
    struct parameter_t
    {
        value_type_t type;
        parameter_mode_t mode;
    };

    struct signature_t
    {
        const parameter_t *parameters;
        uint32_t parameter_count;
        const value_type_t *results;
        uint32_t result_count;
    };

    // How a script writes a scalar's type; `nothing` for none of them, which no program has.
    inline const char *scalar_name(value_type_t type)
    {
        static const char *const NAMES[] = {"nothing", "bool", "int8", "int16", "int", "int64", "uint8", "uint16", "uint32", "uint64", "float", "float64"};
        uint32_t index = static_cast<uint32_t>(type);
        return index < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[index] : NAMES[0];
    }

    // A scalar's bytes, as it lies at its address.
    inline uint32_t scalar_size(value_type_t type)
    {
        static const uint32_t SIZES[] = {0, 1, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};
        uint32_t index = static_cast<uint32_t>(type);
        return index < sizeof(SIZES) / sizeof(SIZES[0]) ? SIZES[index] : 0;
    }

    // `signature`'s text, `function(a int, &mutable a float) (int, bool)`.
    inline void append_signature(core::clipped_t *out, const signature_t &signature)
    {
        core::append(out, "function(");
        for (uint32_t index = 0; index < signature.parameter_count; index++)
        {
            const parameter_t &parameter = signature.parameters[index];
            core::append(out, index == 0 ? "" : ", ");
            core::append(out, parameter.mode == parameter_mode_t::value ? "" : parameter.mode == parameter_mode_t::reference ? "&" : "&mutable ");
            core::append(out, "a ");
            core::append(out, scalar_name(parameter.type));
        }
        core::append(out, signature.result_count == 0 ? ")" : signature.result_count == 1 ? ") " : ") (");
        for (uint32_t index = 0; index < signature.result_count; index++)
        {
            core::append(out, index == 0 ? "" : ", ");
            core::append(out, scalar_name(signature.results[index]));
        }
        core::append(out, signature.result_count > 1 ? ")" : "");
    }

    // Its texts stand on the stack, so a search allocates nothing, as the header's; none is found where one doesn't
    // fit.
    [[nodiscard]] inline function_t find(const program_t *program, text_t name, const signature_t &signature)
    {
        char named[1024];
        char written[16 * 1024];
        core::clipped_t of_name = {.bytes = named, .capacity = sizeof(named) - 1, .length = 0, .cut = false};
        core::clipped_t of_signature = {.bytes = written, .capacity = sizeof(written) - 1, .length = 0, .cut = false};
        core::append(&of_name, {.data = name.data, .length = name.length});
        append_signature(&of_signature, signature);
        named[of_name.length] = 0;
        written[of_signature.length] = 0;
        return of_name.cut || of_signature.cut ? function_t{} : find(program, named, written);
    }

    [[nodiscard]] inline call_status_t call(context_t *context, function_t function, const value_t *arguments, uint32_t argument_count, value_t *results, uint32_t result_count, const call_options_t &options = {})
    {
        const program_t *program = static_cast<const program_t *>(function._of); // one that was found
        if (program == nullptr || function._index >= bytecode::callable_count(bytecode::program(&program->verified)))
        {
            return call(context, function, nullptr, 0, options);
        }
        const bytecode::entry_callee_t &callee = bytecode::entry_callee(&program->verified, function._index);
        constexpr uint32_t MOST = bytecode::PARAMETERS_MAXIMUM + bytecode::RESULTS_MAXIMUM;
        value_t passed[bytecode::PARAMETERS_MAXIMUM] = {}; // this call's own, since another may come inside it
        argument_t values[MOST] = {};
        uint32_t count = 0;
        for (uint32_t index = 0; index < argument_count && index < bytecode::PARAMETERS_MAXIMUM; index++)
        {
            passed[index] = arguments[index];
            values[count++] = {.address = &passed[index].as, .size = scalar_size(arguments[index].type), .kind = argument_kind_t::value};
        }
        uint32_t declared = result_count < callee.declared_count ? result_count : callee.declared_count;
        value_t given[bytecode::RESULTS_MAXIMUM] = {};
        for (uint32_t index = 0; index < declared; index++)
        {
            given[index].type = api::value_type(callee.places[callee.parameter_count + index].type);
            values[count++] = {.address = &given[index].as, .size = scalar_size(given[index].type), .kind = argument_kind_t::value};
        }
        uint32_t written = 0;
        for (uint32_t index = 0; index < callee.parameter_count; index++)
        {
            written += callee.places[index].writes ? 1 : 0;
        }
        count += result_count == callee.declared_count + written ? 0 : 1; // room for as many as it gives, or no call
        call_status_t status = call(context, function, values, count, options);
        uint32_t back = declared;
        for (uint32_t index = 0; index < result_count && index < declared && status == call_status_t::returned; index++)
        {
            results[index] = given[index];
        }
        for (uint32_t index = 0; index < callee.parameter_count && status == call_status_t::returned && back < result_count; index++)
        {
            if (callee.places[index].writes)
            {
                results[back++] = passed[index];
            }
        }
        return status;
    }
} // namespace pyco_script
