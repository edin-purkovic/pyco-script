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
        *context = {.allocator = allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = allocator}}};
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
        if (context && context->machine.running)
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

    void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget)
    {
        vm::set_limits(&context->machine, recursion_limit, step_budget);
    }

    void interrupt(context_t *context)
    {
        vm::interrupt(&context->machine);
    }

    // What the last entry's breach was, as the trap's message, `test.square returned without giving result 0`, a value
    // counted from 0 as the call's functions count it: the context's until its next entry. Refused by the allocator,
    // the breach stands with no message.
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
        kept = kept && core::append(&said, core::text(before)) && (after == nullptr || (core::append_unsigned(&said, machine.breach_value) && core::append(&said, core::text(after))));
        if (kept)
        {
            kept = vm::set_message(&machine, core::view(&said));
        }
        core::destroy(&said.bytes);
    }

    call_status_t call(context_t *context, function_t function, const value_t *arguments, uint32_t argument_count, value_t *results, uint32_t result_count, const allocator_t *run_allocator)
    {
        // The boundary (V8): the handle a function a host can call, an argument for each parameter of its type, and
        // room for each result and write-back. Anything else is the host's error, and nothing runs (R6). A mismatched
        // call is the last call, so the last trap is cleared, and the context holds no program a host may since have
        // destroyed.
        //
        // First of all, a call made by a function of the host's while the context runs an entry, before a word of that
        // entry's is touched (plans/007-boundary 02 B5).
        if (context->machine.running)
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
        if (vm::run(&context->machine, &function._program->verified, function._index, {bits, argument_count}, returned, run_allocator) == vm::ran_t::trapped)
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
        uint32_t function = machine.frames[frame].function;
        bool innermost = frame + 1 == machine.frame_count;
        uint32_t offset = innermost ? machine.trap_offset : vm::call_offset(&machine, frame + 1);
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
        return context->program && context->machine.trap != bytecode::trap_t::none ? context->machine.frame_count : 0;
    }

    trap_t trap_frame(const context_t *context, uint32_t index)
    {
        // A host's index past the frames is its error, a value (V8): no frame.
        if (index >= trap_frame_count(context))
        {
            return {};
        }
        return _frame_of(context, context->machine.frame_count - 1 - index);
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
