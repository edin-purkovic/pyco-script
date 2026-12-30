// api/api_calls.cpp - an execution context of the public API (pyco-script/pyco_script.h, plans/003 09 R6, R9), what a
// host's function calls while a script's call of it is in progress (plans/007-boundary 02), and the last call's trap,
// read back with its call stack and positions from the block's debug info (R15). entry_calls.cpp calls a script.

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

    context_t *create_context(const context_options_t &options)
    {
        const allocator_t *allocator = options.allocator;
        context_t *context = static_cast<context_t *>(core::allocate(allocator, sizeof(context_t), alignof(context_t)));
        if (!context)
        {
            return nullptr;
        }
        *context = {.allocator = allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = allocator}}, .user_data = options.user_data, .refusal = {}, .refusal_length = 0, .work_budget = options.work_budget, .work = 0, .work_counted = false, .far = nullptr};
        vm::options_t machine = {.allocator = allocator, .recursion_limit = options.recursion_limit, .step_budget = options.step_budget, .register_capacity = options.register_capacity, .relocate_at_every_call = false, .map_seed = options.hash_seed};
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
            core::free(context->allocator, context->far, sizeof(vm::far_pages_t), alignof(vm::far_pages_t));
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

    // Whether the parameter at `index` is a function of the script's, which is read by `argument_function` alone.
    static bool _is_given(const host_call_t *call, uint32_t index)
    {
        const bytecode::host_callee_t &callee = *call->callee;
        return callee.takes_function && index < callee.parameter_count && bytecode::text_form(bytecode::program(call->context->program), callee.places[index].form).kind == bytecode::text_kind_t::function;
    }

    // A record's address where it takes `size` bytes; null and the breach where it does not.
    static uint8_t *_argument_at(host_call_t *call, uint32_t index, uint32_t size, bool writes)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        bool same = place != nullptr && !_is_given(call, index) && (place->writes || !writes) && bytecode::record_layout(call->context->program, place->record).size == size;
        if (!same)
        {
            _wrong_argument(call, index);
            return nullptr;
        }
        return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(call)[place->at]));
    }

    function_t argument_function(host_call_t *call, uint32_t index)
    {
        if (!_is_given(call, index))
        {
            _wrong_argument(call, index);
            return {};
        }
        static_assert(bytecode::PARAMETERS_MAXIMUM <= 256, "a parameter's index in 8 bits, beside 24 of the number's");
        return {._of = context_of(call), ._index = static_cast<uint32_t>(call->number >> 32) << 8 | index, ._call = static_cast<uint32_t>(call->number)};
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
        const bytecode::host_place_t *scalar = _argument_place(call, index, false);
        if (scalar != nullptr && scalar->writes)
        {
            vm::breach(call->context, vm::breach_t::scalar_value, index);
            return nullptr;
        }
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

    // What a function would have left in argument `index` is no value of its type, or one of another program's.
    static void _stored(host_call_t *call, uint32_t index, uint32_t form, const void *value, vm::stored_t stored)
    {
        if (stored == vm::stored_t::refused)
        {
            raise_out_of_memory(call);
        }
        if (stored != vm::stored_t::wrong)
        {
            return;
        }
        bool held = bytecode::value_holds(call->context->program, form, static_cast<const uint8_t *>(value));
        vm::breach(call->context, held ? vm::breach_t::anothers_value : vm::breach_t::wrong_value, index);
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
        else
        {
            _stored(call, index, lent.form, value, vm::store_value(call->context, lent.form, to, static_cast<const uint8_t *>(value)));
        }
    }

    // The bytes a value of the form's child takes, an array's element's, a map's key's or its value's.
    static uint64_t _part_size(const bytecode::verified_program_t *program, uint32_t form, uint32_t part)
    {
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

    // The program's text form of a type that a value is made of, where it is of `kind` and its parts have these sizes;
    // else NO_TYPE_FORM, with what is wrong of it.
    static uint32_t _form_of(const bytecode::verified_program_t *program, host_type_t type, bytecode::text_kind_t kind, uint32_t first_size, uint32_t second_size, vm::breach_t *wrong)
    {
        uint32_t form = bytecode::host_type_form(program, type._name);
        bool known = form != bytecode::NO_TYPE_FORM && form != bytecode::TWO_TYPE_FORMS;
        bool same = known && bytecode::text_form(bytecode::program(program), form).kind == kind && _part_size(program, form, 0) == first_size && (kind != bytecode::text_kind_t::map || _part_size(program, form, 1) == second_size);
        *wrong = same ? vm::breach_t::none : known ? vm::breach_t::wrong_parts : form == bytecode::TWO_TYPE_FORMS ? vm::breach_t::two_types : vm::breach_t::unused_type;
        return same ? form : bytecode::NO_TYPE_FORM;
    }

    // The same for a value a function of the host's makes, whose mistake it is.
    static uint32_t _form_of(const host_call_t *call, host_type_t type, bytecode::text_kind_t kind, uint32_t first_size, uint32_t second_size)
    {
        vm::breach_t wrong = vm::breach_t::none;
        uint32_t form = _form_of(call->context->program, type, kind, first_size, second_size, &wrong);
        if (form == bytecode::NO_TYPE_FORM)
        {
            vm::breach(call->context, wrong, bytecode::asked_type(call->context->program, type._name));
        }
        return form;
    }

    void *lent_elements(host_call_t *call, uint32_t index, uint32_t element_size, uint32_t *count)
    {
        *count = 0;
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        const bytecode::program_t *block = bytecode::program(call->context->program);
        if (place == nullptr || !place->writes || bytecode::text_form(block, place->form).kind != bytecode::text_kind_t::array || _part_size(call->context->program, place->form, 0) != element_size)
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
        if (!parts || !place->writes || _part_size(call->context->program, place->form, 0) != size)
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
        _stored(call, index, form, value, vm::store_value(call->context, form, first + uint64_t{element} * size, static_cast<const uint8_t *>(value)));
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
        uint32_t form = _form_of(call, type, bytecode::text_kind_t::array, element_size, 0);
        uint64_t word = 0;
        if (form == bytecode::NO_TYPE_FORM || !vm::make_array(call->context, call->context->program, form, static_cast<const uint8_t *>(elements), count, element_size, &word))
        {
            return false;
        }
        memcpy(array, &word, sizeof(word));
        return true;
    }

    bool insert_entry(host_call_t *call, host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map)
    {
        uint32_t form = _form_of(call, type, bytecode::text_kind_t::map, key_size, value_size);
        uint64_t word = _word_at(map);
        if (form == bytecode::NO_TYPE_FORM || !vm::insert_entry(call->context, call->context->program, form, static_cast<const uint8_t *>(key), static_cast<const uint8_t *>(value), &word))
        {
            return false;
        }
        memcpy(map, &word, sizeof(word));
        return true;
    }

    // ---- a value made for an entry (plans/007-boundary 03 Q2) -------------------------------------------------------

    void api::say_no_type(core::clipped_t *said, const bytecode::verified_program_t *program, host_type_t type)
    {
        core::string_view_t name = bytecode::asked_type_name(program, bytecode::asked_type(program, type._name));
        bool two = bytecode::host_type_form(program, type._name) == bytecode::TWO_TYPE_FORMS;
        core::append(said, type._name == 0 ? "the type given is none" : two ? "two types are called as the one given" : "no function that the program calls, nor one a host can call, takes, gives or holds a value of the type given");
        core::append(said, name.length > 0 ? ", `" : "");
        core::append(said, name);
        core::append(said, name.length > 0 ? "`" : "");
    }

    bool api::is_string(text_t text, core::clipped_t *said)
    {
        bool addressed = text.data != nullptr || text.length == 0;
        const char *wrong = !addressed ? "the text has no address" : text.length > bytecode::STRING_BYTES_MAXIMUM ? "the text is longer than a string can be" : core::valid_utf8_length(text.data, text.length) != text.length ? "the text is no UTF-8" : nullptr;
        core::append(said, wrong != nullptr ? wrong : "");
        return wrong == nullptr;
    }

    // Why no value of `type` is made of `program`'s, of parts of these sizes, a map's second alone.
    static void _say_wrong(core::clipped_t *said, const bytecode::verified_program_t *program, host_type_t type, vm::breach_t wrong, bytecode::text_kind_t kind, uint32_t first_size, uint32_t second_size)
    {
        if (wrong != vm::breach_t::wrong_parts)
        {
            api::say_no_type(said, program, type);
            return;
        }
        uint32_t form = bytecode::host_type_form(program, type._name);
        bool map = kind == bytecode::text_kind_t::map;
        core::append(said, "`");
        host::append_type(said, bytecode::program(program), form);
        if (bytecode::text_form(bytecode::program(program), form).kind != kind)
        {
            core::append(said, map ? "` is no map" : "` is no array");
            return;
        }
        core::append(said, map ? "` takes a key and a value of " : "` takes elements of ");
        core::append_unsigned(said, _part_size(program, form, 0));
        core::append(said, map ? " and " : "");
        if (map)
        {
            core::append_unsigned(said, _part_size(program, form, 1));
        }
        core::append(said, " bytes, and was given ");
        core::append_unsigned(said, first_size);
        if (map)
        {
            core::append(said, " and ");
            core::append_unsigned(said, second_size);
        }
    }

    bool make_text(context_t *context, text_t text, string_t *string, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        uint64_t word = 0;
        bool valid = api::is_string(text, &said);
        bool made = valid && vm::make_string(&context->machine, text.data, text.length, &word);
        if (made)
        {
            memcpy(string, &word, sizeof(word));
        }
        else if (valid)
        {
            core::append(&said, api::NO_MEMORY);
        }
        api::end_reason(why, &said);
        return made;
    }

    bool make_array(context_t *context, const program_t *program, host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        vm::breach_t wrong = vm::breach_t::unused_type;
        uint32_t form = program != nullptr ? _form_of(&program->verified, type, bytecode::text_kind_t::array, element_size, 0, &wrong) : bytecode::NO_TYPE_FORM;
        const uint8_t *given = static_cast<const uint8_t *>(elements);
        uint64_t word = 0;
        bool made = form != bytecode::NO_TYPE_FORM && vm::make_array(&context->machine, &program->verified, form, given, count, element_size, &word);
        if (made)
        {
            memcpy(array, &word, sizeof(word));
        }
        else if (program == nullptr)
        {
            core::append(&said, "there is no program: the compile gave none");
        }
        else if (form == bytecode::NO_TYPE_FORM)
        {
            _say_wrong(&said, &program->verified, type, wrong, bytecode::text_kind_t::array, element_size, 0);
        }
        else
        {
            const bytecode::program_t *block = bytecode::program(&program->verified);
            uint32_t element = bytecode::text_child(block, bytecode::text_form(block, form).first_child).form;
            uint32_t at = 0;
            while (count <= bytecode::ARRAY_LENGTH_MAXIMUM && at < count && bytecode::value_holds(&program->verified, element, given + uint64_t{at} * element_size))
            {
                at++;
            }
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            uint32_t anothers = 0; // the first that is another program's, where each is one its type has
            while (at == count && anothers < count && !vm::is_anothers(&program->verified, bytecode::form_type(block, element), given + uint64_t{anothers} * element_size, &kind))
            {
                anothers++;
            }
            bool foreign = at == count && anothers < count;
            bool memory = at == count && !foreign;
            at = foreign ? anothers : at;
            core::append(&said, memory ? api::NO_MEMORY : count > bytecode::ARRAY_LENGTH_MAXIMUM ? "it is given more elements than an array can have" : "element ");
            if (!memory && count <= bytecode::ARRAY_LENGTH_MAXIMUM)
            {
                core::append_unsigned(&said, at);
                bytecode::say_wrong_value(&program->verified, element, given + uint64_t{at} * element_size, &said);
                core::append(&said, foreign ? " is of another program's, or holds what is" : "");
            }
        }
        api::end_reason(why, &said);
        return made;
    }

    bool insert_entry(context_t *context, const program_t *program, host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        vm::breach_t wrong = vm::breach_t::unused_type;
        uint32_t form = program != nullptr ? _form_of(&program->verified, type, bytecode::text_kind_t::map, key_size, value_size, &wrong) : bytecode::NO_TYPE_FORM;
        uint64_t word = _word_at(map);
        bool made = form != bytecode::NO_TYPE_FORM && vm::insert_entry(&context->machine, &program->verified, form, static_cast<const uint8_t *>(key), static_cast<const uint8_t *>(value), &word);
        if (made)
        {
            memcpy(map, &word, sizeof(word));
        }
        else if (program == nullptr)
        {
            core::append(&said, "there is no program: the compile gave none");
        }
        else if (form == bytecode::NO_TYPE_FORM)
        {
            _say_wrong(&said, &program->verified, type, wrong, bytecode::text_kind_t::map, key_size, value_size);
        }
        else
        {
            const bytecode::program_t *block = bytecode::program(&program->verified);
            const uint8_t *const given[2] = {static_cast<const uint8_t *>(key), static_cast<const uint8_t *>(value)};
            uint32_t part = 0;
            uint32_t of = 0;
            bool anothers = false;
            for (; part < 2; part++)
            {
                of = bytecode::text_child(block, bytecode::text_form(block, form).first_child + part).form;
                bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
                anothers = bytecode::value_holds(&program->verified, of, given[part]) && vm::is_anothers(&program->verified, bytecode::form_type(block, of), given[part], &kind);
                if (anothers || !bytecode::value_holds(&program->verified, of, given[part]))
                {
                    break;
                }
            }
            core::append(&said, part == 2 ? api::NO_MEMORY : part == 0 ? "the key" : "the value");
            if (part < 2)
            {
                bytecode::say_wrong_value(&program->verified, of, given[part], &said);
                core::append(&said, anothers ? " is of another program's, or holds what is" : "");
            }
        }
        api::end_reason(why, &said);
        return made;
    }

    // ---- what a value holds -----------------------------------------------------------------------------------------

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

    bool hold_argument(host_call_t *call, uint32_t index, void *to, uint32_t size)
    {
        const bytecode::host_place_t *place = _argument_place(call, index, true);
        bool held = copy_argument(call, index, to, size);
        if (held && place != nullptr && place->counted && !vm::note_copy(call->context, to, size))
        {
            raise_out_of_memory(call); // so nothing of the copy is written back
        }
        return held;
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

    position_t api::shown_position(const bytecode::program_t *block, const bytecode::debug_position_t &at)
    {
        return at.line == 0 ? position_t{} : position_t{.file = api::text(bytecode::debug_path(block, at.file)), .line = at.line, .column = at.column, .end_line = at.end_line, .end_column = at.end_column};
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

    void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget, uint64_t work_budget)
    {
        vm::set_limits(&context->machine, recursion_limit, step_budget);
        context->work_budget = work_budget; // which an entry reads as it starts, and one inside another never does
    }

    spent_t spent(const context_t *context)
    {
        const vm::context_t &machine = context->machine;
        const bool running = machine.entry != nullptr;
        const bool counted = running ? machine.counter != nullptr : context->work_counted;
        return {.steps = machine.steps, .work = !counted ? 0 : running ? machine.counter->work : context->work, .work_counted = counted};
    }

    void interrupt(context_t *context)
    {
        vm::interrupt(&context->machine);
    }

    // An argument's name after its number, where its declaration gives one, before what follows it.
    static bool _say_named(core::string_builder_t *said, const bytecode::verified_program_t *program, const vm::context_t &machine, const char *after)
    {
        bool argument = machine.breach == vm::breach_t::argument || machine.breach == vm::breach_t::wrong_value || machine.breach == vm::breach_t::anothers_value || machine.breach == vm::breach_t::counted_value || machine.breach == vm::breach_t::past_the_last || machine.breach == vm::breach_t::scalar_value;
        bool given = argument && machine.breach_value < bytecode::host_callee(program, machine.breach_function).parameter_count;
        core::string_view_t name = given ? bytecode::host_value_name(program, machine.breach_function, machine.breach_value) : core::string_view_t{};
        return name.length == 0 || (core::append(said, core::text(", `")) && core::append(said, name) && core::append(said, core::text(*after == 0 ? "`" : "`,")));
    }

    // What the last entry's breach was, as the trap's message, `test.square returned without giving result 0`, a value
    // counted from 0 as the call's functions count it, and an argument with its name where its declaration gives one,
    // `test.log read argument 0, `text`, as another type than its own`: the context's until its next entry. Refused by
    // the allocator, the breach stands with no message.
    void api::say_breach(context_t *context)
    {
        vm::context_t &machine = context->machine;
        const bytecode::program_t *block = bytecode::program(context->program);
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
        case vm::breach_t::anothers_result:
            before = " gave a value of another program's as result ";
            after = "";
            break;
        case vm::breach_t::anothers_value:
            before = " left a value of another program's in argument ";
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
        case vm::breach_t::scalar_value:
            before = " asked to write in place argument ";
            after = " which is written by `write`";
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
            before = called.effect == bytecode::host_effect_t::event ? " called a script's function on the context that was running it, which an event never may" : " called a script's function on the context that was running it, and isn't declared to";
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
            core::string_view_t name = bytecode::asked_type_name(context->program, machine.breach_value);
            bool after_name = name.length > 0;
            bool alike = machine.breach == vm::breach_t::two_types;
            kept = kept && core::append(&said, core::text(" made a value of ")) && (!after_name || (core::append_byte(&said, '`') && core::append(&said, name) && core::append_byte(&said, '`'))) &&
                   (!alike || (core::append(&said, core::text(" or `")) && core::append(&said, bytecode::asked_type_name(context->program, machine.breach_value + 1)) && core::append_byte(&said, '`'))) &&
                   core::append(&said, core::text(after_name && machine.breach != vm::breach_t::wrong_parts ? "," : "")) && core::append(&said, core::text(after_name ? typed : typed + 1));
        }
        kept = kept && core::append(&said, core::text(before)) && (after == nullptr || (core::append_unsigned(&said, machine.breach_value) && _say_named(&said, context->program, machine, after) && core::append(&said, core::text(after))));
        if (kept)
        {
            kept = vm::set_message(&machine, core::view(&said));
        }
        core::destroy(&said.bytes);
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
        const bytecode::program_t *block = bytecode::program(context->program);
        bool innermost = frame + 1 == machine.trap_first + machine.trap_frames;
        uint32_t function = innermost ? machine.trap_function : machine.frames[frame].function; // one that didn't begin has no frame
        uint32_t offset = innermost ? machine.trap_offset : vm::call_offset(&machine, context->program, frame + 1);
        bytecode::function_t shown = bytecode::function(block, function);
        bool entered = frame == machine.trap_first; // the entry's own, which a batch ran for an element (04 Q6)
        // A function with no source has no place (006/01 R24): named alone.
        if (shown.no_source)
        {
            return {.kind = _kind_of(machine.trap), .name = _trap_name(machine, block), .function = api::text(shown.name), .offset = 0, .position = {}, .has_source = false, .has_element = entered && machine.trap_has_element, .element = entered && machine.trap_has_element ? machine.elements_done : 0};
        }
        bytecode::debug_position_t at = {};
        bool placed = innermost && machine.trap_at_entry ? bytecode::has_debug(block) : bytecode::debug_position(block, function, offset, &at);
        at = innermost && machine.trap_at_entry ? shown.name_position : at;
        position_t position = {};
        if (placed)
        {
            position = {.file = api::text(bytecode::debug_path(block, at.file)), .line = at.line, .column = at.column, .end_line = at.end_line, .end_column = at.end_column};
        }
        return {.kind = _kind_of(machine.trap), .name = _trap_name(machine, block), .function = api::text(shown.name), .offset = offset, .position = position, .has_source = true, .has_element = entered && machine.trap_has_element, .element = entered && machine.trap_has_element ? machine.elements_done : 0};
    }

    // The innermost frame with a source (006/01 R24), by the VM's own walk, the one every comparison of the engines
    // reads (AQ394): the entry's own where none has one, a built-in's or a host's function's that a script gave its
    // host.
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
        // Or why the last call ran nothing (03-2), which left no trap, or which budget ended it.
        return shown ? api::text({.data = machine.message, .length = machine.message_length}) : api::text({.data = context->refusal, .length = context->refusal_length});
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
            kept = kept && (!frame.has_element || (core::append(&context->rendered, core::text(", element ")) && core::append_unsigned(&context->rendered, frame.element)));
            const text_t message = index == 0 ? trap_message(context) : text_t{};
            if (kept && message.length > 0)
            {
                kept = core::append(&context->rendered, core::text(": ")) && core::append(&context->rendered, api::view(message));
            }
            kept = kept && core::append_byte(&context->rendered, '\n');
        }
        return kept ? api::text(core::view(&context->rendered)) : text_t{};
    }
} // namespace pyco_script
