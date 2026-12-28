// api/entry_calls.cpp - a host's call of a script's function (pyco-script/pyco_script.h, plans/007-boundary 03-2): a
// function found once by its name and its signature, and called with every value by its address, each held to the
// function's own places (`bytecode::entry_callee_t`) before anything runs. The host's memory is checked here, where it
// is lent, and read without a question after that.

#include "api.h"

#include <pyco-script/src/host/host.h>

#include <string.h>

namespace pyco_script
{
    function_t find(const program_t *program, const char *name, const char *signature, reason_t *why)
    {
        uint32_t length = why != nullptr ? static_cast<uint32_t>(sizeof(why->text)) : 0;
        uint32_t index = 0;
        bool found = host::find_entry(program != nullptr ? bytecode::program(&program->verified) : nullptr, core::text(name), core::text(signature), why != nullptr ? why->text : nullptr, why != nullptr ? &length : nullptr, &index);
        if (why != nullptr)
        {
            why->length = length;
        }
        return found ? function_t{._program = program, ._index = index} : function_t{};
    }

    namespace
    {
        // A call being held to its function.
        struct _asked_t
        {
            const context_t *context;
            const bytecode::verified_program_t *program;
            const bytecode::entry_callee_t *callee;
            const argument_t *values;
            core::clipped_t why;
        };

        // Memory lent to an entry, or to a host's function by a script.
        struct _range_t
        {
            const uint8_t *from;
            const uint8_t *to;
            bool writes;
        };
    } // namespace

    // The refusal begun with whose call it is, and which of its values, counted from 0 as the signature lists them.
    static void _begin(_asked_t *asked, uint32_t value)
    {
        const bytecode::program_t *program = bytecode::program(asked->program);
        core::append(&asked->why, "`");
        core::append(&asked->why, bytecode::function(program, asked->callee->function).name);
        core::append(&asked->why, "`: ");
        if (value != UINT32_MAX)
        {
            bool result = value >= asked->callee->parameter_count;
            core::append(&asked->why, result ? "result " : "argument ");
            core::append_unsigned(&asked->why, value - (result ? asked->callee->parameter_count : 0));
        }
    }

    static bool _is_span(const bytecode::verified_program_t *program, const bytecode::host_place_t &place)
    {
        return place.record != bytecode::NO_RECORD && bytecode::record(bytecode::program(program), place.record).kind == bytecode::record_kind_t::span;
    }

    // Whether a value stands where one of its type does: its size, its address, a text for a string, a span's elements.
    static bool _stands(_asked_t *asked, uint32_t index)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        const argument_t &value = asked->values[index];
        bool scalar = place.record == bytecode::NO_RECORD;
        bytecode::layout_t layout = scalar ? bytecode::scalar_layout(place.type) : bytecode::record_layout(asked->program, place.record);
        bool text = value.kind == argument_kind_t::text;
        if (text)
        {
            bool string = !scalar && !place.writes && bytecode::record(bytecode::program(asked->program), place.record).kind == bytecode::record_kind_t::string;
            if (!string)
            {
                _begin(asked, index);
                core::append(&asked->why, " is given as a text, and is no string by value or by `&`");
                return false;
            }
            layout = {.size = sizeof(text_t), .alignment = alignof(text_t)};
        }
        if (value.kind == argument_kind_t::owned && place.result && place.counted)
        {
            _begin(asked, index);
            core::append(&asked->why, " is given as the host's own, and is the context's: copy it into memory of your own once it is given");
            return false;
        }
        if (value.size != layout.size)
        {
            _begin(asked, index);
            core::append(&asked->why, " takes ");
            core::append_unsigned(&asked->why, layout.size);
            core::append(&asked->why, layout.size == 1 ? " byte, and is given " : " bytes, and is given ");
            core::append_unsigned(&asked->why, value.size);
            return false;
        }
        uintptr_t address = reinterpret_cast<uintptr_t>(value.address);
        if (address == 0 || address % layout.alignment != 0)
        {
            _begin(asked, index);
            core::append(&asked->why, address == 0 ? " has no address" : " stands at no multiple of ");
            if (address != 0)
            {
                core::append_unsigned(&asked->why, layout.alignment);
                core::append(&asked->why, ", its type's alignment");
            }
            return false;
        }
        if (text)
        {
            text_t given = {};
            memcpy(&given, value.address, sizeof(given));
            if ((given.data == nullptr && given.length > 0) || core::valid_utf8_length(given.data, given.length) != given.length)
            {
                _begin(asked, index);
                core::append(&asked->why, given.data == nullptr ? " is a text of no address" : " is a text that is no UTF-8");
                return false;
            }
        }
        if (_is_span(asked->program, place))
        {
            bytecode::span_slot_t span = {};
            memcpy(&span, value.address, sizeof(span));
            uint32_t element = bytecode::record(bytecode::program(asked->program), place.record).fields.data[0];
            bytecode::layout_t each = element < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(element)) : bytecode::record_layout(asked->program, element - bytecode::RECORD_BASE);
            bool placed = span.length == 0 || (span.address != nullptr && reinterpret_cast<uintptr_t>(span.address) % each.alignment == 0);
            if (!placed || span.size != each.size || span.length > INT32_MAX)
            {
                _begin(asked, index);
                core::append(&asked->why, span.size != each.size ? " is a span whose elements stand further apart than their size" : span.length > INT32_MAX ? " is a span of more elements than an int counts" : " is a span whose elements have no address of their alignment");
                return false;
            }
        }
        return true;
    }

    // An empty span overlaps nothing, wherever it stands (11 "Exclusivity").
    static bool _overlaps(const _range_t &one, const _range_t &other)
    {
        return one.from != one.to && other.from != other.to && one.from < other.to && other.from < one.to;
    }

    // What the entry is lent of value `index`, or writes: of a by-value one it has a copy of its own, so nothing.
    static _range_t _range_of(const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const void *address, uint64_t size)
    {
        if (!place.writes && place.mode == bytecode::parameter_mode_t::value)
        {
            return {};
        }
        const uint8_t *from = static_cast<const uint8_t *>(address);
        if (_is_span(program, place))
        {
            bytecode::span_slot_t span = {};
            memcpy(&span, address, sizeof(span));
            from = span.address;
            size = uint64_t{span.length} * span.size;
        }
        return {.from = from, .to = from + size, .writes = place.writes};
    }

    static void _say_mode(core::clipped_t *why, bool writes)
    {
        core::append(why, writes ? " by `&mutable`" : " by `&`");
    }

    // Whether nothing the entry writes meets anything else it is lent (T5).
    static bool _is_apart(_asked_t *asked)
    {
        const bytecode::entry_callee_t &callee = *asked->callee;
        uint32_t count = callee.parameter_count + callee.declared_count;
        for (uint32_t index = 0; index < count && callee.written_count > 0; index++)
        {
            if (!callee.places[index].writes)
            {
                continue;
            }
            _range_t written = _range_of(asked->program, callee.places[index], asked->values[index].address, asked->values[index].size);
            for (uint32_t other = 0; other < count; other++)
            {
                bool before = other < index && callee.places[other].writes; // that pair is asked already
                if (other != index && !before && _overlaps(written, _range_of(asked->program, callee.places[other], asked->values[other].address, asked->values[other].size)))
                {
                    _begin(asked, index);
                    core::append(&asked->why, " is written, and lies over ");
                    bool result = other >= callee.parameter_count;
                    core::append(&asked->why, result ? "result " : "argument ");
                    core::append_unsigned(&asked->why, other - (result ? callee.parameter_count : 0));
                    return false;
                }
            }
        }
        return true;
    }

    // Whether what an entry is lent meets nothing that the entries it stands inside hold (T6), but what the script lent
    // to the host's function that starts it: that may be handed on, for writing where it was lent so, and no more of it
    // than was lent.
    static bool _is_free(_asked_t *asked)
    {
        const vm::context_t &machine = asked->context->machine;
        const bytecode::entry_callee_t &callee = *asked->callee;
        const host_call_t *call = machine.host_call;
        for (uint32_t index = 0; index < callee.parameter_count + callee.declared_count; index++)
        {
            const _range_t range = _range_of(asked->program, callee.places[index], asked->values[index].address, asked->values[index].size);
            if (range.from == range.to)
            {
                continue;
            }
            bool lent = false;
            for (uint32_t at = 0; at < call->callee->parameter_count && !lent; at++)
            {
                const bytecode::host_place_t &place = call->callee->places[at];
                if (place.record == bytecode::NO_RECORD)
                {
                    continue;
                }
                const uint8_t *address = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(call)[place.at]));
                _range_t given = {.from = address, .to = address + bytecode::record_layout(machine.program, place.record).size, .writes = place.writes};
                given = _is_span(machine.program, place) ? _range_of(machine.program, place, address, 0) : given;
                if (!_overlaps(range, given))
                {
                    continue;
                }
                bool inside = given.from <= range.from && range.to <= given.to;
                if (!inside || (range.writes && !given.writes))
                {
                    _begin(asked, index);
                    core::append(&asked->why, inside ? " is written, and the script lent it to the host's function" : " reaches past what the script lent to the host's function");
                    if (inside)
                    {
                        _say_mode(&asked->why, false);
                    }
                    return false;
                }
                lent = true;
            }
            for (const vm::entry_t *entry = machine.entry; entry != nullptr && !lent; entry = entry->outer)
            {
                // Each entry's program stands in the record of the one it started, and the innermost's on the context.
                const bytecode::verified_program_t *program = machine.program;
                for (const vm::entry_t *inner = machine.entry; inner != entry; inner = inner->outer)
                {
                    program = inner->program;
                }
                for (uint32_t at = 0; entry->callee != nullptr && at < entry->callee->parameter_count + entry->callee->declared_count; at++)
                {
                    const _range_t held = _range_of(program, entry->callee->places[at], entry->values[at].address, entry->values[at].size);
                    if ((range.writes || held.writes) && _overlaps(range, held))
                    {
                        _begin(asked, index);
                        core::append(&asked->why, " is held by `");
                        core::append(&asked->why, bytecode::function(bytecode::program(program), entry->callee->function).name);
                        core::append(&asked->why, "`, which the context still runs,");
                        _say_mode(&asked->why, held.writes);
                        core::append(&asked->why, ": start this entry once that one has ended, or have the script lend it to the host's function");
                        return false;
                    }
                }
            }
        }
        return true;
    }

    static const char *_named(bytecode::record_kind_t kind)
    {
        return kind == bytecode::record_kind_t::string ? "a string" : kind == bytecode::record_kind_t::array ? "an array" : kind == bytecode::record_kind_t::map ? "a map" : "an interface's value";
    }

    // Whether each string, array and map in what the entry is lent for writing is held as its host says (T11): its own,
    // or the context's.
    static bool _is_counted_right(_asked_t *asked)
    {
        const vm::context_t &machine = asked->context->machine;
        // An entry inside another has that one's allocator, which the host may take back with all it gave once the
        // outermost has ended; what is the host's own outlives them (T1).
        for (uint32_t index = 0; index < asked->callee->parameter_count && machine.entry != nullptr && machine.run_allocator != machine.allocator; index++)
        {
            const bytecode::host_place_t &place = asked->callee->places[index];
            const argument_t &value = asked->values[index];
            const _range_t range = _range_of(asked->program, place, value.address, value.size);
            if (place.writes && place.counted && value.kind == argument_kind_t::owned && !vm::is_lent_on(&machine, machine.program, range.from, static_cast<uint64_t>(range.to - range.from)))
            {
                _begin(asked, index);
                core::append(&asked->why, " is the host's own, and the entry this one would stand inside has an allocator of its own, whose memory it would keep");
                return false;
            }
        }
        uint32_t index = 0;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        vm::held_t held = vm::held_by(&machine, asked->program, *asked->callee, asked->values, &index, &kind);
        if (held == vm::held_t::right)
        {
            return true;
        }
        _begin(asked, index);
        if (held == vm::held_t::unknown)
        {
            core::append(&asked->why, " is lent for writing, and the allocator gave no memory to see who holds what is in it");
            return false;
        }
        core::append(&asked->why, " holds ");
        core::append(&asked->why, _named(kind));
        core::append(&asked->why, held == vm::held_t::borrowed ? " that the context alone holds, and gives back: copy it into memory of your own first" : " this context doesn't hold: `owned` lends what `initialize`, `copy` or `take` gave you");
        return false;
    }

    // Whether what the entry is given is of its own program, as far as a build tells (T3).
    static bool _is_its_own(_asked_t *asked)
    {
        uint32_t index = 0;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        if (!vm::is_given_anothers(asked->program, *asked->callee, asked->values, &index, &kind))
        {
            return true;
        }
        const bytecode::host_place_t &place = asked->callee->places[index];
        bool itself = bytecode::record(bytecode::program(asked->program), place.record).kind == kind;
        bool text = itself && kind == bytecode::record_kind_t::string && !place.writes;
        _begin(asked, index);
        core::append(&asked->why, itself ? " is " : " holds ");
        core::append(&asked->why, _named(kind));
        core::append(&asked->why, text ? " of another program's: give its text, as a `text`" : " of another program's: make it one of this program's by ");
        core::append(&asked->why, text ? "" : kind == bytecode::record_kind_t::string ? "`make_text`" : kind == bytecode::record_kind_t::array ? "`make_array`" : "`insert_entry`");
        return false;
    }

    // Whether the call is one its function takes, or why it isn't, in the order 20 lists.
    static bool _is_held(_asked_t *asked, uint32_t count, const call_options_t &options)
    {
        const bytecode::entry_callee_t &callee = *asked->callee;
        uint32_t wanted = callee.parameter_count + callee.declared_count;
        if (count != wanted)
        {
            _begin(asked, UINT32_MAX);
            core::append(&asked->why, "it takes ");
            core::append_unsigned(&asked->why, callee.parameter_count);
            core::append(&asked->why, callee.parameter_count == 1 ? " argument and gives " : " arguments and gives ");
            core::append_unsigned(&asked->why, callee.declared_count);
            core::append(&asked->why, callee.declared_count == 1 ? " result, and was given " : " results, and was given ");
            core::append_unsigned(&asked->why, count);
            core::append(&asked->why, count == 1 ? " value for them" : " values for them");
            return false;
        }
        for (uint32_t index = 0; index < count; index++)
        {
            if (!_stands(asked, index))
            {
                return false;
            }
        }
        for (uint32_t index = 0; index < callee.parameter_count && !callee.plain; index++)
        {
            const bytecode::host_place_t &place = callee.places[index];
            if (place.checked && !bytecode::value_holds(asked->program, place.form, static_cast<const uint8_t *>(asked->values[index].address)))
            {
                _begin(asked, index);
                bytecode::say_wrong_value(asked->program, place.form, static_cast<const uint8_t *>(asked->values[index].address), &asked->why);
                return false;
            }
        }
        if (options.run_allocator != nullptr && callee.counted)
        {
            _begin(asked, UINT32_MAX);
            core::append(&asked->why, "it leaves its host a string, an array or a map, which may outlive the call: it takes no allocator of its own");
            return false;
        }
        return _is_apart(asked) && (asked->context->machine.entry == nullptr || _is_free(asked)) && _is_its_own(asked) && (!callee.counted || _is_counted_right(asked));
    }

    call_status_t call(context_t *context, function_t function, const argument_t *values, uint32_t count, const call_options_t &options)
    {
        // The boundary (V8): the handle of a function a host can call, and a value of its type for each parameter and
        // each result. Anything else is the host's error, said in words, and nothing runs. Such a call is the last
        // call, so the last trap is cleared, and the context holds no program a host may since have destroyed.
        //
        // First of all, a call made by a function of the host's while the context runs an entry, before a word of that
        // entry's is touched (plans/007-boundary 02 B5).
        if (!vm::may_enter(&context->machine))
        {
            vm::breach(&context->machine, vm::breach_t::entry);
            return call_status_t::busy;
        }
        const program_t *program = function._program;
        context->refusal_length = 0;
        _asked_t asked = {.context = context, .program = nullptr, .callee = nullptr, .values = values, .why = {.bytes = context->refusal, .capacity = sizeof(context->refusal), .length = 0, .cut = false}};
        bool held = program != nullptr && function._index < bytecode::callable_count(bytecode::program(&program->verified));
        if (!held)
        {
            core::append(&asked.why, "the handle names no function: `find` gave none");
        }
        else
        {
            asked.program = &program->verified;
            asked.callee = &bytecode::entry_callee(&program->verified, function._index);
            held = _is_held(&asked, count, options);
        }
        if (!held)
        {
            context->refusal_length = core::finish(&asked.why);
            context->program = nullptr;
            vm::forget_report(&context->machine);
            return call_status_t::mismatched;
        }
        context->program = program;
        // The VM runs the entry in Pyco Script's float environment, and the host's is back once it returns or traps
        // (R7).
        vm::ran_t ran = vm::enter(&context->machine, &program->verified, *asked.callee, values, options.run_allocator, options.step_budget);
        context->program = program; // the last entry's to have ended, whatever others it had inside it
        context->refusal_length = 0;
        if (ran != vm::ran_t::trapped)
        {
            return call_status_t::returned;
        }
        if (context->machine.trap == bytecode::trap_t::host_breach)
        {
            api::say_breach(context);
            return call_status_t::broken_promise;
        }
        return call_status_t::trapped;
    }

    void release_results(context_t *context)
    {
        if (context->machine.entry == nullptr) // an entry's own list is that entry's
        {
            vm::release_results(&context->machine);
        }
    }
} // namespace pyco_script
