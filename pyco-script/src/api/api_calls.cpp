// api/api_calls.cpp - calling a program through the public API (pyco-script/pyco_script.h, plans/003 09 R6, R9): a
// function found once by name and signature, an execution context, and a call by handle with scalar values, checked at
// the boundary (V8) and run by the VM, whose trap is read back with its call stack and positions from the block's debug
// info (R15).

#include "api.h"

#include <pyco-script/src/core/numbers.h>

#include <string.h>

namespace pyco_script
{
    // A value's canonical bits, or false for a bool neither 0 nor 1, which a host's byte could make.
    static bool _bits_of(const value_t &value, uint64_t *bits)
    {
        switch (value.type)
        {
        case value_type_t::boolean:
        {
            uint8_t byte = 0;
            memcpy(&byte, &value.as, sizeof(byte));
            *bits = byte;
            return byte <= 1;
        }
        case value_type_t::int8:
            *bits = core::to_bits<int8_t>(value.as.int8);
            return true;
        case value_type_t::int16:
            *bits = core::to_bits<int16_t>(value.as.int16);
            return true;
        case value_type_t::int32:
            *bits = core::to_bits<int32_t>(value.as.int32);
            return true;
        case value_type_t::int64:
            *bits = core::to_bits<int64_t>(value.as.int64);
            return true;
        case value_type_t::uint8:
            *bits = core::to_bits<uint8_t>(value.as.uint8);
            return true;
        case value_type_t::uint16:
            *bits = core::to_bits<uint16_t>(value.as.uint16);
            return true;
        case value_type_t::uint32:
            *bits = core::to_bits<uint32_t>(value.as.uint32);
            return true;
        case value_type_t::uint64:
            *bits = core::to_bits<uint64_t>(value.as.uint64);
            return true;
        case value_type_t::float32:
            *bits = core::to_bits<float32_t>(value.as.float32);
            return true;
        case value_type_t::float64:
            *bits = core::to_bits<float64_t>(value.as.float64);
            return true;
        default:
            return false;
        }
    }

    // A result's value from its canonical bits.
    static value_t _value_of(bytecode::type_t type, uint64_t bits)
    {
        switch (type)
        {
        case bytecode::type_t::boolean:
            return {.type = value_type_t::boolean, .as = {.boolean = bits != 0}};
        case bytecode::type_t::int8:
            return {.type = value_type_t::int8, .as = {.int8 = core::from_bits<int8_t>(bits)}};
        case bytecode::type_t::int16:
            return {.type = value_type_t::int16, .as = {.int16 = core::from_bits<int16_t>(bits)}};
        case bytecode::type_t::int32:
            return {.type = value_type_t::int32, .as = {.int32 = core::from_bits<int32_t>(bits)}};
        case bytecode::type_t::int64:
            return {.type = value_type_t::int64, .as = {.int64 = core::from_bits<int64_t>(bits)}};
        case bytecode::type_t::uint8:
            return {.type = value_type_t::uint8, .as = {.uint8 = core::from_bits<uint8_t>(bits)}};
        case bytecode::type_t::uint16:
            return {.type = value_type_t::uint16, .as = {.uint16 = core::from_bits<uint16_t>(bits)}};
        case bytecode::type_t::uint32:
            return {.type = value_type_t::uint32, .as = {.uint32 = core::from_bits<uint32_t>(bits)}};
        case bytecode::type_t::uint64:
            return {.type = value_type_t::uint64, .as = {.uint64 = core::from_bits<uint64_t>(bits)}};
        case bytecode::type_t::float32:
            return {.type = value_type_t::float32, .as = {.float32 = core::from_bits<float32_t>(bits)}};
        case bytecode::type_t::float64:
            return {.type = value_type_t::float64, .as = {.float64 = core::from_bits<float64_t>(bits)}};
        case bytecode::type_t::address:
            break; // a function with an address in its signature is never callable (plans/005-data 01 R10)
        }
        return {};
    }

    // The program a handle names and its function there, a function a host can call; false for any other handle. The
    // program says which are callable, a byte each, filled when it was made, so no name is compared (AQ22).
    static bool _callable(function_t function, const bytecode::program_t **block, bytecode::function_t *found)
    {
        const program_t *program = function._program;
        if (!program || function._index >= program->function_count || !program->callable[function._index])
        {
            return false;
        }
        *block = bytecode::program(&program->verified);
        *found = bytecode::function(*block, function._index);
        return true;
    }

    function_t find(const program_t *program, text_t name, const signature_t &signature)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        uint32_t index = 0;
        if (!bytecode::find(block, api::view(name), &index))
        {
            return {};
        }
        // The signature, each parameter's mode included (R14), and the declared results: a write-back follows them
        // for each `&mutable` parameter, which the modes already say.
        bytecode::function_t found = bytecode::function(block, index);
        bool same = found.parameters.count == signature.parameter_count && found.results.count - found.write_back_count == signature.result_count;
        for (uint32_t parameter = 0; parameter < signature.parameter_count && same; parameter++)
        {
            same = api::value_type(found.parameters.data[parameter]) == signature.parameters[parameter].type &&
                   static_cast<uint32_t>(found.modes.data[parameter]) == static_cast<uint32_t>(signature.parameters[parameter].mode);
        }
        for (uint32_t result = 0; result < signature.result_count && same; result++)
        {
            same = api::value_type(found.results.data[result]) == signature.results[result];
        }
        return same ? function_t{._program = program, ._index = index} : function_t{};
    }

    context_t *create_context(const context_options_t &options)
    {
        const allocator_t *allocator = options.allocator;
        context_t *context = static_cast<context_t *>(core::allocate(allocator, sizeof(context_t), alignof(context_t)));
        if (!context)
        {
            return nullptr;
        }
        *context = {.allocator = allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = allocator}}, .user_data = options.user_data};
        vm::options_t machine = {.allocator = allocator, .recursion_limit = options.recursion_limit, .step_budget = options.step_budget, .register_capacity = options.register_capacity, .relocate_at_every_call = false};
        if (!vm::create(machine, &context->machine))
        {
            core::free(allocator, context, sizeof(context_t), alignof(context_t));
            return nullptr;
        }
        return context;
    }

    void destroy(context_t *context)
    {
        // Asked for by a function of the host's while the context runs an entry, nothing is destroyed: the entry stands
        // on it, and ends `broken_promise` (plans/007-boundary 02 B5).
        if (context && context->machine.entry != nullptr)
        {
            vm::breach(&context->machine, vm::breach_t::destroyed_context);
        }
        else if (context)
        {
            vm::destroy(&context->machine);
            core::destroy(&context->rendered.bytes);
            core::free(context->allocator, context, sizeof(context_t), alignof(context_t));
        }
    }

    // ---- inside a call of the host's (plans/007-boundary 02, Y11) ---------------------------------------------------
    //
    // Each finds its value by the program's own record of the function (`bytecode::host_callee_t`), so nothing of the
    // host's memory is read, and what is asked of a value that is no such value is a breach, said once the function
    // has returned.

    // The parameter at `index`, or null, a scalar or a record as `record` asks.
    static const bytecode::host_place_t *_argument_place(const host_call_t *call, uint32_t index, bool record)
    {
        const bytecode::host_callee_t &callee = *call->callee;
        const bytecode::host_place_t *place = index < callee.parameter_count ? &callee.places[index] : nullptr;
        return place != nullptr && (place->record != bytecode::NO_RECORD) == record ? place : nullptr;
    }

    static_assert(sizeof(span_t<uint8_t>) == sizeof(bytecode::span_slot_t) && __builtin_offsetof(span_t<uint8_t>, count) == __builtin_offsetof(bytecode::span_slot_t, length) &&
                      __builtin_offsetof(span_t<uint8_t>, stride) == __builtin_offsetof(bytecode::span_slot_t, size),
                  "a span is given as its slot lies");

    static void _wrong_argument(host_call_t *call, uint32_t index)
    {
        vm::breach(call->context, vm::breach_t::argument, index);
    }

    // A record's address where it takes `size` bytes; null and the breach where it does not.
    static uint8_t *_argument_at(host_call_t *call, uint32_t index, uint32_t size, bool writes)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        bool same = place != nullptr && (place->writes || !writes) && bytecode::record_layout(call->context->program, place->record).size == size;
        if (!same)
        {
            _wrong_argument(call, index);
            return nullptr;
        }
        return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(call)[place->at]));
    }

    scalar_t argument(host_call_t *call, uint32_t index, value_type_t type)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, false);
        if (place == nullptr || api::value_type(place->type) != type)
        {
            _wrong_argument(call, index);
            return {};
        }
        return _value_of(place->type, vm::arguments_of(call)[place->at]).as;
    }

    const void *argument_bytes(host_call_t *call, uint32_t index, uint32_t size)
    {
        return _argument_at(call, index, size, false);
    }

    bool copy_argument(host_call_t *call, uint32_t index, void *to, uint32_t size)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, false);
        if (place == nullptr)
        {
            const uint8_t *at = _argument_at(call, index, size, false);
            if (at != nullptr)
            {
                memcpy(to, at, size);
            }
            return at != nullptr;
        }
        if (bytecode::scalar_layout(place->type).size != size)
        {
            _wrong_argument(call, index);
            return false;
        }
        const scalar_t held = _value_of(place->type, vm::arguments_of(call)[place->at]).as;
        memcpy(to, &held, size);
        return true;
    }

    // A scalar of `type` by its bytes.
    static value_t _scalar_from(bytecode::type_t type, const void *bytes)
    {
        value_t value = {.type = api::value_type(type), .as = {}};
        memcpy(&value.as, bytes, static_cast<size_t>(bytecode::scalar_layout(type).size));
        return value;
    }

    void *lent_bytes(host_call_t *call, uint32_t index, uint32_t size)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        if (place != nullptr && place->writes && bytecode::record_counted(call->context->program, place->record))
        {
            vm::breach(call->context, vm::breach_t::counted_value, index);
            return nullptr;
        }
        return _argument_at(call, index, size, true);
    }

    void write(host_call_t *call, uint32_t index, const value_t &value)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, false);
        uint64_t bits = 0;
        if (place == nullptr || !place->writes || api::value_type(place->type) != value.type)
        {
            _wrong_argument(call, index);
            return;
        }
        PYCO_SCRIPT_UNUSED(_bits_of(value, &bits)); // a `bool` of 2 is found with the rest, once the function returns
        call->results[place->back] = bits;
    }

    void write_bytes(host_call_t *call, uint32_t index, const void *value, uint32_t size)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, false);
        if (place != nullptr && place->writes && bytecode::scalar_layout(place->type).size == size)
        {
            write(call, index, _scalar_from(place->type, value));
            return;
        }
        uint8_t *to = _argument_at(call, index, size, true);
        if (to == nullptr || call->raised != 0)
        {
            return;
        }
        // Any bytes are a value where the type has nothing T6 tests and nothing counted, as a matrix has.
        const bytecode::host_place_t &lent = call->callee->places[index];
        if (!lent.checked && !bytecode::record_counted(call->context->program, lent.record))
        {
            memcpy(to, value, size);
        }
        else if (!vm::store_value(call->context, lent.form, to, static_cast<const uint8_t *>(value)))
        {
            vm::breach(call->context, vm::breach_t::wrong_value, index);
        }
    }

    // The program's text form of a type of its host's that a value is made of; NO_TYPE_FORM, and the breach, for one
    // the program has no form of.
    static uint32_t _form_of(const host_call_t *call, host_type_t type)
    {
        const bytecode::verified_program_t *program = call->context->program;
        uint32_t form = bytecode::host_type_form(program, type._name);
        if (form == bytecode::NO_TYPE_FORM || form == bytecode::TWO_TYPE_FORMS)
        {
            vm::breach(call->context, form == bytecode::TWO_TYPE_FORMS ? vm::breach_t::two_types : vm::breach_t::unused_type, bytecode::asked_type(program, type._name));
        }
        return form == bytecode::TWO_TYPE_FORMS ? bytecode::NO_TYPE_FORM : form;
    }

    // The bytes a value of the form's child takes, an array's element's, a map's key's or its value's.
    static uint64_t _part_size(const host_call_t *call, uint32_t form, uint32_t part)
    {
        const bytecode::verified_program_t *program = call->context->program;
        const bytecode::program_t *block = bytecode::program(program);
        uint32_t type = bytecode::form_type(block, bytecode::text_child(block, bytecode::text_form(block, form).first_child + part).form);
        return type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(program, type - bytecode::RECORD_BASE).size;
    }

    static uint64_t _word_at(const void *value)
    {
        uint64_t word = 0;
        memcpy(&word, value, sizeof(word));
        return word;
    }

    // Whether a value of `form` is of `kind` and made of parts of these sizes; else the breach.
    static bool _made_of(const host_call_t *call, host_type_t type, uint32_t form, bytecode::text_kind_t kind, uint32_t first_size, uint32_t second_size)
    {
        bool same = bytecode::text_form(bytecode::program(call->context->program), form).kind == kind && _part_size(call, form, 0) == first_size && (kind != bytecode::text_kind_t::map || _part_size(call, form, 1) == second_size);
        if (!same)
        {
            vm::breach(call->context, vm::breach_t::wrong_parts, bytecode::asked_type(call->context->program, type._name));
        }
        return same;
    }

    void *lent_elements(host_call_t *call, uint32_t index, uint32_t element_size, uint32_t *count)
    {
        *count = 0;
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        const bytecode::program_t *block = bytecode::program(call->context->program);
        if (place == nullptr || !place->writes || bytecode::text_form(block, place->form).kind != bytecode::text_kind_t::array || _part_size(call, place->form, 0) != element_size)
        {
            _wrong_argument(call, index);
            return nullptr;
        }
        // An element that holds a count, or a byte only some values of which its type has, is not written unseen.
        uint32_t element = bytecode::text_child(block, bytecode::text_form(block, place->form).first_child).form;
        uint32_t type = bytecode::form_type(block, element);
        if (bytecode::form_checked(call->context->program, element) || (type >= bytecode::TYPE_COUNT && bytecode::record_counted(call->context->program, type - bytecode::RECORD_BASE)))
        {
            vm::breach(call->context, vm::breach_t::counted_value, index);
            return nullptr;
        }
        uint8_t *slot = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(call)[place->at]));
        uint8_t *elements = nullptr;
        if (!vm::own_elements(call->context, place->form, slot, &elements))
        {
            raise_out_of_memory(call); // null says an empty array too, and what is written to none is lost
        }
        else if (elements != nullptr)
        {
            elements_of(slot, count);
        }
        return elements;
    }

    void write_element(host_call_t *call, uint32_t index, uint32_t element, const void *value, uint32_t size)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        const bytecode::program_t *block = bytecode::program(call->context->program);
        bytecode::text_kind_t kind = place != nullptr ? bytecode::text_form(block, place->form).kind : bytecode::text_kind_t::string;
        bool parts = kind == bytecode::text_kind_t::span || kind == bytecode::text_kind_t::array || kind == bytecode::text_kind_t::fixed;
        if (!parts || !place->writes || _part_size(call, place->form, 0) != size)
        {
            _wrong_argument(call, index);
            return;
        }
        uint8_t *slot = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(call)[place->at]));
        uint8_t *first = slot;
        uint32_t count = 0;
        if (kind == bytecode::text_kind_t::span)
        {
            span_t<uint8_t> span = {};
            memcpy(&span, slot, sizeof(span));
            first = span.first;
            count = span.count;
        }
        else if (kind == bytecode::text_kind_t::fixed)
        {
            count = bytecode::record(block, place->record).length;
        }
        else
        {
            elements_of(slot, &count);
        }
        if (call->raised != 0)
        {
            return;
        }
        if (element >= count)
        {
            vm::breach(call->context, vm::breach_t::past_the_last, index);
            return;
        }
        if (kind == bytecode::text_kind_t::array && !vm::own_elements(call->context, place->form, slot, &first))
        {
            raise_out_of_memory(call);
            return;
        }
        uint32_t form = bytecode::text_child(block, bytecode::text_form(block, place->form).first_child).form;
        if (!vm::store_value(call->context, form, first + uint64_t{element} * size, static_cast<const uint8_t *>(value)))
        {
            vm::breach(call->context, vm::breach_t::wrong_value, index);
        }
    }

    bool make_text(host_call_t *call, text_t text, string_t *string)
    {
        uint64_t word = 0;
        if (!vm::make_string(call->context, text.data, text.length, &word))
        {
            return false;
        }
        memcpy(string, &word, sizeof(word));
        return true;
    }

    bool make_array(host_call_t *call, host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array)
    {
        uint32_t form = _form_of(call, type);
        uint64_t word = 0;
        if (form == bytecode::NO_TYPE_FORM || !_made_of(call, type, form, bytecode::text_kind_t::array, element_size, 0) || !vm::make_array(call->context, form, static_cast<const uint8_t *>(elements), count, element_size, &word))
        {
            return false;
        }
        memcpy(array, &word, sizeof(word));
        return true;
    }

    bool insert_entry(host_call_t *call, host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map)
    {
        uint32_t form = _form_of(call, type);
        uint64_t word = _word_at(map);
        if (form == bytecode::NO_TYPE_FORM || !_made_of(call, type, form, bytecode::text_kind_t::map, key_size, value_size) || !vm::insert_entry(call->context, form, static_cast<const uint8_t *>(key), static_cast<const uint8_t *>(value), &word))
        {
            return false;
        }
        memcpy(map, &word, sizeof(word));
        return true;
    }

    text_t text_of(const string_t &string)
    {
        const bytecode::string_header_t *text = static_cast<const bytecode::string_header_t *>(string._block);
        return text == nullptr ? text_t{} : text_t{.data = reinterpret_cast<const char *>(text + 1), .length = text->length};
    }

    const void *elements_of(const void *array, uint32_t *count)
    {
        const bytecode::array_header_t *held = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(_word_at(array)));
        *count = held == nullptr ? 0 : held->length;
        return *count == 0 ? nullptr : held->elements;
    }

    uint32_t entry_count(const void *map)
    {
        const bytecode::map_header_t *held = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(_word_at(map)));
        return held == nullptr ? 0 : held->length;
    }

    bool next_entry(const void *map, uint64_t *position, const void **key, const void **value)
    {
        const uint8_t *key_at = nullptr;
        const uint8_t *value_at = nullptr;
        bool found = vm::next_entry(_word_at(map), position, &key_at, &value_at);
        *key = key_at;
        *value = value_at;
        return found;
    }

    void give(host_call_t *call, uint32_t index, const value_t &result)
    {
        const bytecode::host_callee_t &callee = *call->callee;
        const bytecode::host_place_t *place = index < callee.declared_count ? &callee.places[callee.parameter_count + index] : nullptr;
        uint64_t bits = 0;
        if (place == nullptr || place->record != bytecode::NO_RECORD || api::value_type(place->type) != result.type)
        {
            vm::breach(call->context, vm::breach_t::result, index);
            return;
        }
        PYCO_SCRIPT_UNUSED(_bits_of(result, &bits));
        vm::give_scalar(call, index, bits);
    }

    void give_bytes(host_call_t *call, uint32_t index, const void *result, uint32_t size)
    {
        const bytecode::host_callee_t &callee = *call->callee;
        const bytecode::host_place_t *place = index < callee.declared_count ? &callee.places[callee.parameter_count + index] : nullptr;
        if (place != nullptr && place->record == bytecode::NO_RECORD && bytecode::scalar_layout(place->type).size == size)
        {
            give(call, index, _scalar_from(place->type, result));
            return;
        }
        if (place == nullptr || place->record == bytecode::NO_RECORD || bytecode::record_layout(call->context->program, place->record).size != size)
        {
            vm::breach(call->context, vm::breach_t::result, index);
            return;
        }
        vm::give_record(call, index, static_cast<const uint8_t *>(result));
    }

    void raise(host_call_t *call, host_trap_t trap)
    {
        if (call->raised != 0)
        {
            return;
        }
        call->raised = UINT32_MAX; // a trap its declaration doesn't name, unless it does
        for (uint32_t at = 0; at < call->callee->traps.count; at++)
        {
            uint32_t named = call->callee->traps.data[at];
            call->raised = bytecode::host_trap_hash(call->context->program, named) == trap._name ? named + 1 : call->raised;
        }
    }

    void raise_out_of_memory(host_call_t *call)
    {
        call->raised = call->raised == 0 ? vm::RAISED_OUT_OF_MEMORY : call->raised;
    }

    void give_text(host_call_t *call, uint32_t index, text_t text)
    {
        const bytecode::host_callee_t &callee = *call->callee;
        const bytecode::host_place_t *place = index < callee.declared_count ? &callee.places[callee.parameter_count + index] : nullptr;
        if (place == nullptr || bytecode::text_form(bytecode::program(call->context->program), place->form).kind != bytecode::text_kind_t::string)
        {
            vm::breach(call->context, vm::breach_t::result, index);
            return;
        }
        string_t string = {};
        if (make_text(call, text, &string))
        {
            vm::give_record(call, index, reinterpret_cast<const uint8_t *>(&string));
            return;
        }
        if (core::valid_utf8_length(text.data, text.length) != text.length)
        {
            vm::breach(call->context, vm::breach_t::wrong_result, index);
            return;
        }
        raise_out_of_memory(call); // refused, or past the most a string holds, which a script ends by alike
    }

    context_t *context_of(host_call_t *call)
    {
        return reinterpret_cast<context_t *>(reinterpret_cast<uint8_t *>(call->context) - __builtin_offsetof(context_t, machine));
    }

    void *user_data(host_call_t *call)
    {
        return context_of(call)->user_data;
    }

    position_t called_from(host_call_t *call)
    {
        const bytecode::program_t *block = bytecode::program(call->context->program);
        vm::trap_place_t place = vm::host_call_place(call->context);
        bytecode::debug_position_t at = {};
        if (!bytecode::debug_position(block, place.function, place.offset, &at))
        {
            return {};
        }
        return {.file = api::text(bytecode::debug_path(block, at.file)), .line = at.line, .column = at.column, .end_line = at.end_line, .end_column = at.end_column};
    }

    void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget)
    {
        vm::set_limits(&context->machine, recursion_limit, step_budget);
    }

    void interrupt(context_t *context)
    {
        vm::interrupt(&context->machine);
    }

    // An argument's name after its number, where its declaration gives one, before what follows it.
    static bool _say_named(core::string_builder_t *said, const bytecode::verified_program_t *program, const vm::context_t &machine, const char *after)
    {
        bool argument = machine.breach == vm::breach_t::argument || machine.breach == vm::breach_t::wrong_value || machine.breach == vm::breach_t::counted_value || machine.breach == vm::breach_t::past_the_last;
        bool given = argument && machine.breach_value < bytecode::host_callee(program, machine.breach_function).parameter_count;
        core::string_view_t name = given ? bytecode::host_value_name(program, machine.breach_function, machine.breach_value) : core::string_view_t{};
        return name.length == 0 || (core::append(said, core::text(", `")) && core::append(said, name) && core::append(said, core::text(*after == 0 ? "`" : "`,")));
    }

    // What the last entry's breach was, as the trap's message, `test.square returned without giving result 0`, a value
    // counted from 0 as the call's functions count it, and an argument with its name where its declaration gives one,
    // `test.log read argument 0, `text`, as another type than its own`: the context's until its next entry. Refused by
    // the allocator, the breach stands with no message.
    static void _say_breach(context_t *context)
    {
        vm::context_t &machine = context->machine;
        const bytecode::program_t *block = bytecode::program(&context->program->verified);
        const bytecode::host_function_t called = bytecode::host_function(block, machine.breach_function);
        core::string_builder_t said = {.bytes = {.allocator = machine.allocator}};
        const bytecode::text_form_t *type = called.type_form == bytecode::NO_TYPE_FORM ? nullptr : &bytecode::text_form(block, called.type_form);
        core::string_view_t scope = type == nullptr ? called.module : bytecode::text_name(block, type->name_first, type->name_length);
        bool kept = core::append(&said, scope) && core::append_byte(&said, '.') && core::append(&said, called.name);
        const char *before = "";
        const char *after = nullptr;
        const char *typed = nullptr; // after the name of the type its value is the place of, where the host gave it one
        switch (machine.breach)
        {
        case vm::breach_t::none:
            break;
        case vm::breach_t::argument:
            before = " read argument ";
            after = " as another type than its own";
            break;
        case vm::breach_t::result:
            before = " gave result ";
            after = " as another type than its own";
            break;
        case vm::breach_t::missing_result:
            before = " returned without giving result ";
            after = "";
            break;
        case vm::breach_t::wrong_result:
            before = " gave a value its type doesn't have as result ";
            after = "";
            break;
        case vm::breach_t::wrong_value:
            before = " left a value its type doesn't have in argument ";
            after = "";
            break;
        case vm::breach_t::past_the_last:
            before = " wrote past the last element of argument ";
            after = "";
            break;
        case vm::breach_t::counted_value:
            before = " asked to write in place argument ";
            after = " which is written whole, by `write_bytes`";
            break;
        case vm::breach_t::unused_type:
            typed = " a type that no function this program calls takes, gives or holds";
            break;
        case vm::breach_t::two_types:
            typed = " which its own language calls alike: keep a `host_type_t` of the one it makes";
            break;
        case vm::breach_t::wrong_parts:
            typed = " from parts of another type";
            break;
        case vm::breach_t::unnamed_trap:
            before = " raised a trap its declaration doesn't name";
            break;
        case vm::breach_t::entry:
            before = " called a script's function on the context that was running it, and isn't declared to";
            break;
        case vm::breach_t::destroyed_context:
            before = " destroyed the context that was running it";
            break;
        case vm::breach_t::float_environment:
            before = " left the thread's floating-point environment changed";
            break;
        }
        if (typed != nullptr)
        {
            core::string_view_t name = bytecode::asked_type_name(&context->program->verified, machine.breach_value);
            bool after_name = name.length > 0;
            bool alike = machine.breach == vm::breach_t::two_types;
            kept = kept && core::append(&said, core::text(" made a value of ")) && (!after_name || (core::append_byte(&said, '`') && core::append(&said, name) && core::append_byte(&said, '`'))) &&
                   (!alike || (core::append(&said, core::text(" or `")) && core::append(&said, bytecode::asked_type_name(&context->program->verified, machine.breach_value + 1)) && core::append_byte(&said, '`'))) &&
                   core::append(&said, core::text(after_name && machine.breach != vm::breach_t::wrong_parts ? "," : "")) && core::append(&said, core::text(after_name ? typed : typed + 1));
        }
        kept = kept && core::append(&said, core::text(before)) && (after == nullptr || (core::append_unsigned(&said, machine.breach_value) && _say_named(&said, &context->program->verified, machine, after) && core::append(&said, core::text(after))));
        if (kept)
        {
            kept = vm::set_message(&machine, core::view(&said));
        }
        core::destroy(&said.bytes);
    }

    call_status_t call(context_t *context, function_t function, const value_t *arguments, uint32_t argument_count, value_t *results, uint32_t result_count, const call_options_t &options)
    {
        // The boundary (V8): the handle a function a host can call, an argument for each parameter of its type, and
        // room for each result and write-back. Anything else is the host's error, and nothing runs (R6). A mismatched
        // call is the last call, so the last trap is cleared, and the context holds no program a host may since have
        // destroyed.
        //
        // First of all, a call made by a function of the host's while the context runs an entry, before a word of that
        // entry's is touched (plans/007-boundary 02 B5).
        if (!vm::may_enter(&context->machine))
        {
            vm::breach(&context->machine, vm::breach_t::entry);
            return call_status_t::busy;
        }
        context->program = nullptr;
        const bytecode::program_t *block = nullptr;
        bytecode::function_t callee = {};
        if (!_callable(function, &block, &callee) || argument_count != callee.parameters.count || result_count != callee.results.count)
        {
            return call_status_t::mismatched;
        }
        uint64_t bits[bytecode::PARAMETERS_MAXIMUM] = {};
        for (uint32_t index = 0; index < argument_count; index++)
        {
            if (arguments[index].type != api::value_type(callee.parameters.data[index]) || !_bits_of(arguments[index], &bits[index]))
            {
                return call_status_t::mismatched;
            }
        }
        uint64_t returned[bytecode::RESULTS_MAXIMUM] = {};
        context->program = function._program;
        // The VM runs the entry in Pyco Script's float environment, and the host's is back once it returns or traps
        // (R7).
        vm::ran_t ran = vm::run(&context->machine, &function._program->verified, function._index, {bits, argument_count}, returned, options.run_allocator, options.step_budget);
        context->program = function._program; // the last entry's to have ended, whatever others it had inside it
        if (ran == vm::ran_t::trapped)
        {
            if (context->machine.trap == bytecode::trap_t::host_breach)
            {
                _say_breach(context);
                return call_status_t::broken_promise;
            }
            return call_status_t::trapped;
        }
        for (uint32_t index = 0; index < result_count; index++)
        {
            results[index] = _value_of(callee.results.data[index], returned[index]);
        }
        return call_status_t::returned;
    }

    // The last trap's name: one of the host's by its own, `scene.no_parent`.
    static text_t _trap_name(const vm::context_t &machine, const bytecode::program_t *block)
    {
        switch (machine.trap)
        {
        case bytecode::trap_t::host_trap:
            return api::text(bytecode::host_trap(block, machine.host_trap).whole);
        case bytecode::trap_t::host_breach:
            return api::text(core::text("broken_promise"));
        default:
            return api::text(bytecode::trap_name(machine.trap));
        }
    }

    // A trap's kind as the header names it, whose members are the bytecode's by their numbers. `no_host` is none of
    // them: no public call runs a program that lacks a function of its host's.
    static trap_kind_t _kind_of(bytecode::trap_t trap)
    {
        PYCO_SCRIPT_ASSERT(trap != bytecode::trap_t::no_host, "a program run by the API has its host's functions");
        return static_cast<trap_kind_t>(static_cast<uint32_t>(trap));
    }

    // The machine's frame at `frame` of the last trap's stack: its function, the instruction it trapped at or the call
    // it made to the next frame, and that instruction's position, or its name's for a trap at the entry.
    static trap_t _frame_of(const context_t *context, uint32_t frame)
    {
        const vm::context_t &machine = context->machine;
        const bytecode::program_t *block = bytecode::program(&context->program->verified);
        bool innermost = frame + 1 == machine.trap_first + machine.trap_frames;
        uint32_t function = innermost ? machine.trap_function : machine.frames[frame].function; // one that didn't begin has no frame
        uint32_t offset = innermost ? machine.trap_offset : vm::call_offset(&machine, &context->program->verified, frame + 1);
        bytecode::function_t shown = bytecode::function(block, function);
        // A function with no source has no place (006/01 R24): named alone.
        if (shown.no_source)
        {
            return {.kind = _kind_of(machine.trap), .name = _trap_name(machine, block), .function = api::text(shown.name), .offset = 0, .position = {}, .has_source = false};
        }
        bytecode::debug_position_t at = {};
        bool placed = innermost && machine.trap_at_entry ? bytecode::has_debug(block) : bytecode::debug_position(block, function, offset, &at);
        at = innermost && machine.trap_at_entry ? shown.name_position : at;
        position_t position = {};
        if (placed)
        {
            position = {.file = api::text(bytecode::debug_path(block, at.file)), .line = at.line, .column = at.column, .end_line = at.end_line, .end_column = at.end_column};
        }
        return {.kind = _kind_of(machine.trap), .name = _trap_name(machine, block), .function = api::text(shown.name), .offset = offset, .position = position, .has_source = true};
    }

    // The innermost frame with a source (006/01 R24), by the VM's own walk, the one every comparison of the engines
    // reads (AQ394): a run's entry always has one, since no function with no source is a host's to call.
    trap_t trap(const context_t *context)
    {
        return trap_frame_count(context) == 0 ? trap_t{} : _frame_of(context, vm::trap_place(&context->machine).frame);
    }

    uint32_t trap_frame_count(const context_t *context)
    {
        return context->program && context->machine.trap != bytecode::trap_t::none ? context->machine.trap_frames : 0;
    }

    trap_t trap_frame(const context_t *context, uint32_t index)
    {
        // A host's index past the frames is its error, a value (V8): no frame.
        if (index >= trap_frame_count(context))
        {
            return {};
        }
        return _frame_of(context, context->machine.trap_first + context->machine.trap_frames - 1 - index);
    }

    // `main.pyco:7:12`, or `offset 4` without debug info.
    static bool _append_place(core::string_builder_t *out, const trap_t &frame)
    {
        if (frame.position.line == 0)
        {
            return core::append(out, core::text("offset ")) && core::append_unsigned(out, frame.offset);
        }
        return core::append(out, api::view(frame.position.file)) && core::append_byte(out, ':') && core::append_unsigned(out, frame.position.line) && core::append_byte(out, ':') && core::append_unsigned(out, frame.position.column);
    }

    text_t trap_message(const context_t *context)
    {
        const vm::context_t &machine = context->machine;
        bool shown = context->program && machine.trap != bytecode::trap_t::none && machine.has_message;
        return shown ? api::text({.data = machine.message, .length = machine.message_length}) : text_t{};
    }

    bool trap_message_lost(const context_t *context)
    {
        return context->program && context->machine.trap != bytecode::trap_t::none && context->machine.message_lost;
    }

    text_t render_trap(context_t *context)
    {
        core::clear(&context->rendered);
        uint32_t count = trap_frame_count(context);
        bool kept = true;
        for (uint32_t index = 0; index < count && kept; index++)
        {
            trap_t frame = trap_frame(context, index);
            kept = index == 0 ? core::append(&context->rendered, api::view(frame.name)) && core::append(&context->rendered, core::text(" in ")) : core::append(&context->rendered, core::text("  called from "));
            kept = kept && core::append(&context->rendered, api::view(frame.function)) && (!frame.has_source || (core::append(&context->rendered, core::text(" at ")) && _append_place(&context->rendered, frame)));
            if (kept && index == 0 && context->machine.has_message)
            {
                kept = core::append(&context->rendered, core::text(": ")) && core::append(&context->rendered, api::view(trap_message(context)));
            }
            kept = kept && core::append_byte(&context->rendered, '\n');
        }
        return kept ? api::text(core::view(&context->rendered)) : text_t{};
    }
} // namespace pyco_script
