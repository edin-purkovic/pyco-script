// api/entry_calls.cpp - a host's call of a script's function (pyco-script/pyco_script.h, plans/007-boundary 03-2): a
// function found once by its name and its signature, and called with every value by its address, each held to the
// function's own places (`bytecode::entry_callee_t`) before anything runs. The host's memory is checked here, where it
// is lent, and read without a question after that.

#include "api.h"

#include <pyco-script/src/host/host.h>
#include <pyco-script/src/vm/vm_charging.h>

#include <string.h>

namespace pyco_script
{
    static function_t _find(const program_t *program, core::string_view_t name, core::string_view_t signature, core::string_view_t shown, bool any_results, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        said.length = said.capacity; // the room there is, then what was written of it
        uint32_t index = 0;
        bool found = host::find_entry(program != nullptr ? bytecode::program(&program->verified) : nullptr, name, signature, shown, any_results, said.bytes, why != nullptr ? &said.length : nullptr, &index);
        api::end_reason(why, &said);
        return found ? function_t{._of = program, ._index = index, ._call = 0} : function_t{};
    }

    function_t find(const program_t *program, const char *name, const char *signature, reason_t *why)
    {
        return _find(program, core::text(name), core::text(signature), core::text(signature), false, why);
    }

    // The entry of a name by a row, whose own name it doesn't read.
    static function_t _find_row(const program_t *program, core::string_view_t name, const entry_row_t *entry, reason_t *why)
    {
        if (program == nullptr || (entry != nullptr && entry->signature != nullptr))
        {
            const core::string_view_t signature = core::text(entry != nullptr && entry->signature != nullptr ? entry->signature : "");
            return _find(program, name, signature, signature, entry != nullptr && entry->any_results, why);
        }
        char written[host::SIGNATURE_MOST];
        char unnamed[host::SIGNATURE_MOST];
        core::clipped_t out = {.bytes = written, .capacity = sizeof(written), .length = 0, .cut = false};
        core::clipped_t shown = {.bytes = unnamed, .capacity = sizeof(unnamed), .length = 0, .cut = false};
        core::clipped_t said = api::room_for(why);
        bool rows = entry != nullptr && (entry->parameters != nullptr || entry->parameter_count == 0) && (entry->results != nullptr || entry->result_count == 0);
        core::append(&said, entry == nullptr ? "the row is null" : rows ? "" : "its signature's rows are null");
        bool right = rows && host::write_signature(&out, host::kept_types(&program->verified), *entry, false, &said) && !out.cut && host::write_signature(&shown, host::kept_types(&program->verified), *entry, true, &said);
        core::append(&said, out.cut ? "its signature is longer than 4,096 bytes" : "");
        api::end_reason(why, &said);
        return right ? _find(program, name, {.data = out.bytes, .length = out.length}, {.data = shown.bytes, .length = shown.length}, entry->any_results, why) : function_t{};
    }

    function_t find(const program_t *program, const entry_row_t *entry, reason_t *why)
    {
        return _find_row(program, core::text(entry != nullptr && entry->name != nullptr ? entry->name : ""), entry, why);
    }

    // The name a declaration is called by, or why it isn't: another module's may have the name of one of the root's.
    static bool _called_name(const program_t *program, const declaration_t &declaration, core::string_view_t *name, reason_t *why)
    {
        const bytecode::program_t *block = program == nullptr ? nullptr : bytecode::program(&program->verified);
        const bool declared = block != nullptr && declaration._index != 0 && declaration._index <= bytecode::declaration_count(block);
        const bytecode::declaration_t row = declared ? bytecode::declaration(block, declaration._index - 1) : bytecode::declaration_t{};
        const bool entry = declared && (row.kind == bytecode::declared_kind_t::function || row.kind == bytecode::declared_kind_t::method) && row.held != bytecode::NOT_LISTED;
        core::clipped_t said = api::room_for(why);
        if (declared)
        {
            *name = bytecode::declared_text(block, row.name);
            core::append(&said, entry ? "" : "`");
            core::append(&said, entry ? core::string_view_t{} : *name);
            core::append(&said, entry ? "" : "` is no entry point: a host calls the root module's own functions and methods, and no generic");
        }
        else
        {
            core::append(&said, block == nullptr ? "there is no program: the compile gave none" : "the declaration given is none of the program's");
        }
        api::end_reason(why, &said);
        return entry;
    }

    function_t find(const program_t *program, const declaration_t &declaration, const char *signature, reason_t *why)
    {
        core::string_view_t name = {};
        const core::string_view_t given = core::text(signature == nullptr ? "" : signature);
        return _called_name(program, declaration, &name, why) ? _find(program, name, given, given, false, why) : function_t{};
    }

    function_t find(const program_t *program, const declaration_t &declaration, const entry_row_t *entry, reason_t *why)
    {
        core::string_view_t name = {};
        return _called_name(program, declaration, &name, why) ? _find_row(program, name, entry, why) : function_t{};
    }

    namespace
    {
        // A call being held to its function.
        struct _asked_t
        {
            const context_t *context;
            const bytecode::verified_program_t *program;
            vm::entered_t entered; // what the handle names: its function, by the callee below, and what it captured
            const bytecode::entry_callee_t *callee;
            const argument_t *values; // of a batch's first element
            const batch_value_t *spans; // how far each stands from the next, or null for a call
            uint32_t count;             // the elements
            core::clipped_t why;
        };
    } // namespace

    // The refusal begun with whose call it is, and which of its values, counted from 0 as the signature lists them.
    static void _begin(_asked_t *asked, uint32_t value)
    {
        const bytecode::program_t *program = bytecode::program(asked->program);
        core::append(&asked->why, "`");
        core::append(&asked->why, bytecode::function(program, asked->entered.function).name);
        core::append(&asked->why, "`: ");
        if (value != UINT32_MAX)
        {
            bool result = value >= asked->callee->parameter_count;
            core::append(&asked->why, result ? "result " : "argument ");
            core::append_unsigned(&asked->why, value - (result ? asked->callee->parameter_count : 0));
        }
    }

    static uint32_t _stride(const _asked_t *asked, uint32_t index)
    {
        return asked->spans != nullptr ? asked->spans[index].stride : 0;
    }

    static vm::given_t _given(const _asked_t *asked)
    {
        return {.values = asked->values, .spans = asked->spans, .count = asked->count};
    }

    // What the entry is lent of value `index`, over all of a batch's elements.
    static api::range_t _range(const _asked_t *asked, uint32_t index)
    {
        const argument_t &value = asked->values[index];
        const uint32_t stride = _stride(asked, index);
        return stride != 0 ? api::range_of_elements(asked->callee->places[index], value.address, value.size, stride, asked->count) : api::range_of(asked->program, asked->callee->places[index], value.address, value.size);
    }

    // Whether the values of all elements stand where they may: from one to the next no nearer than their size and at
    // their alignment, within the address space, and nothing in them that a batch gives no element (04).
    static bool _spans(_asked_t *asked, uint32_t index, const bytecode::layout_t &layout)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        const uint32_t stride = _stride(asked, index);
        // Before any range is formed, here or later: none ends past the last address (AQ751).
        const uint64_t length = stride == 0 ? layout.size : asked->count == 0 ? 0 : uint64_t{asked->count - 1} * stride + layout.size;
        if (length > UINTPTR_MAX - reinterpret_cast<uintptr_t>(asked->values[index].address))
        {
            _begin(asked, index);
            core::append(&asked->why, stride == 0 ? " runs past the end of the address space" : " has elements past the end of the address space");
            return false;
        }
        // What the context holds is written in a copy, which its host gets once the entry has returned; an element of a
        // batch that is done has written where its host, or the next element, reads.
        const vm::context_t &machine = asked->context->machine;
        const api::range_t written = _range(asked, index);
        bool copied = asked->spans != nullptr && place.writes && !place.result && place.counted && asked->values[index].kind != argument_kind_t::owned;
        if (copied && !vm::is_lent_on(&machine, machine.program, written.from, static_cast<uint64_t>(written.to - written.from)))
        {
            _begin(asked, index);
            core::append(&asked->why, " holds a string, an array, a map or an interface's value and is written: a batch writes the host's own alone, which `owned` lends");
            return false;
        }
        if (stride == 0)
        {
            if (asked->spans != nullptr && place.result)
            {
                _begin(asked, index);
                core::append(&asked->why, " has one place for every element: give it one each, or have the function write a `&mutable`");
                return false;
            }
            return true;
        }
        if (api::is_span(asked->program, place))
        {
            _begin(asked, index);
            core::append(&asked->why, " is a span for each element, which a batch has none of: give one that is the same for all");
            return false;
        }
        if (stride < layout.size || stride % layout.alignment != 0)
        {
            _begin(asked, index);
            core::append(&asked->why, " has its elements ");
            core::append_unsigned(&asked->why, stride);
            core::append(&asked->why, stride == 1 ? " byte apart, and one takes " : " bytes apart, and one takes ");
            core::append_unsigned(&asked->why, layout.size);
            core::append(&asked->why, " at a multiple of ");
            core::append_unsigned(&asked->why, layout.alignment);
            return false;
        }
        return true;
    }

    // Whether the bytes at `at` are a text, or why they aren't.
    static bool _is_text(_asked_t *asked, uint32_t index, const void *at)
    {
        text_t given = {};
        memcpy(&given, at, sizeof(given));
        bool placed = given.data != nullptr || given.length == 0;
        bool right = placed && core::valid_utf8_length(given.data, given.length) == given.length;
        if (!right)
        {
            _begin(asked, index);
            core::append(&asked->why, placed ? " is a text that is no UTF-8" : " is a text of no address");
        }
        return right;
    }

    // Whether a value is a scalar that its entry reads before it writes anything: it lies over nothing then, no entry
    // holds it, and its size and its place are all that can be wrong (plans/008-speed 03 T15). A batch reads the next
    // element's once it has written this one's.
    static bool _is_read_first(const _asked_t *asked, uint32_t index)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        return place.record == bytecode::NO_RECORD && !place.writes && asked->spans == nullptr;
    }

    // Whether a value stands where one of its type does: its size, its address, a text for a string, a span's elements.
    static bool _stands(_asked_t *asked, uint32_t index)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        const argument_t &value = asked->values[index];
        bool scalar = place.record == bytecode::NO_RECORD;
        bytecode::layout_t layout = {.size = place.size, .alignment = place.alignment, .depth = 0};
        bool text = value.kind == argument_kind_t::text;
        if (scalar && !text && asked->spans == nullptr && value.size == layout.size && value.address != nullptr && reinterpret_cast<uintptr_t>(value.address) % layout.alignment == 0 &&
            reinterpret_cast<uintptr_t>(value.address) <= UINTPTR_MAX - layout.size) [[likely]]
        {
            return true; // a scalar as most are given; what isn't is told below
        }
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
        bool none = asked->count == 0 && _stride(asked, index) != 0; // no element, so no place for one
        if ((address == 0 && !none) || address % layout.alignment != 0)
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
        if (text && !none && !_is_text(asked, index, value.address))
        {
            return false;
        }
        if (api::is_span(asked->program, place))
        {
            bytecode::span_slot_t span = {};
            memcpy(&span, value.address, sizeof(span));
            uint32_t element = bytecode::record(bytecode::program(asked->program), place.record).fields.data[0];
            bytecode::layout_t each = element < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(element)) : bytecode::record_layout(asked->program, element - bytecode::RECORD_BASE);
            bool placed = span.length == 0 || (span.address != nullptr && reinterpret_cast<uintptr_t>(span.address) % each.alignment == 0);
            const bool past = uint64_t{span.length} * span.size > UINTPTR_MAX - reinterpret_cast<uintptr_t>(span.address);
            if (!placed || span.size != each.size || span.length > INT32_MAX || past)
            {
                _begin(asked, index);
                core::append(&asked->why, span.size != each.size ? " is a span whose elements stand further apart than their size" : span.length > INT32_MAX ? " is a span of more elements than an int counts" : placed ? " is a span that runs past the end of the address space" : " is a span whose elements have no address of their alignment");
                return false;
            }
        }
        return _spans(asked, index, layout);
    }

    // Whether nothing the entry writes meets anything else it is lent (T5).
    static bool _is_apart(_asked_t *asked)
    {
        const bytecode::entry_callee_t &callee = *asked->callee;
        if (callee.written_count == 0 || (asked->spans == nullptr && callee.lent_count < 2))
        {
            return true; // no two that could meet, one of them written
        }
        uint32_t count = callee.parameter_count + callee.declared_count;
        for (uint32_t index = 0; index < count; index++)
        {
            if (!callee.places[index].writes)
            {
                continue;
            }
            const api::range_t written = _range(asked, index);
            for (uint32_t other = 0; other < count; other++)
            {
                bool before = other < index && callee.places[other].writes; // that pair is asked already
                if (other != index && !before && !_is_read_first(asked, other) && api::overlaps(written, _range(asked, other)))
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
        const bytecode::entry_callee_t &callee = *asked->callee;
        for (uint32_t index = 0; index < callee.parameter_count + callee.declared_count; index++)
        {
            if (_is_read_first(asked, index))
            {
                continue;
            }
            const api::range_t range = _range(asked, index);
            const api::standing_t standing = api::standing_of(asked->context->machine, range, false);
            switch (standing.how)
            {
            case api::lent_t::none:
            case api::lent_t::on:
                continue;
            case api::lent_t::read:
                _begin(asked, index);
                core::append(&asked->why, " is written, and the script lent it to the host's function by `&`");
                return false;
            case api::lent_t::past:
                _begin(asked, index);
                core::append(&asked->why, " reaches past what the script lent to the host's function");
                return false;
            case api::lent_t::held:
                _begin(asked, index);
                core::append(&asked->why, " is held by `");
                core::append(&asked->why, standing.holder);
                core::append(&asked->why, standing.writes ? "`, which the context still runs, by `&mutable`" : "`, which the context still runs, by `&`");
                core::append(&asked->why, ": start this entry once that one has ended, or have the script lend it to the host's function");
                return false;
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
        for (uint32_t index = 0; index < asked->callee->parameter_count && !api::is_of_context(machine); index++)
        {
            const bytecode::host_place_t &place = asked->callee->places[index];
            const argument_t &value = asked->values[index];
            const api::range_t range = _range(asked, index);
            if (place.writes && place.counted && value.kind == argument_kind_t::owned && !vm::is_lent_on(&machine, machine.program, range.from, static_cast<uint64_t>(range.to - range.from)))
            {
                _begin(asked, index);
                core::append(&asked->why, " is the host's own, and the entry this one would stand inside has an allocator of its own, whose memory it would keep");
                return false;
            }
        }
        uint32_t index = 0;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        vm::held_t held = vm::held_by(&machine, asked->program, *asked->callee, _given(asked), &index, &kind);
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

    // Why a value of another program's, which is or holds one of `kind`, is refused.
    static void _say_anothers(_asked_t *asked, uint32_t index, bytecode::record_kind_t kind)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        bool itself = bytecode::record(bytecode::program(asked->program), place.record).kind == kind;
        bool text = itself && kind == bytecode::record_kind_t::string && !place.writes;
        _begin(asked, index);
        core::append(&asked->why, itself ? " is " : " holds ");
        core::append(&asked->why, _named(kind));
        core::append(&asked->why, text ? " of another program's: give its text, as a `text`" : " of another program's: make it one of this program's by ");
        core::append(&asked->why, text ? "" : kind == bytecode::record_kind_t::string ? "`make_text`" : kind == bytecode::record_kind_t::array ? "`make_array`" : "`insert_entry`");
    }

    // Whether what the entry is given is of its own program, as far as a build tells (T3).
    static bool _is_its_own(_asked_t *asked)
    {
        if (!asked->callee->holds)
        {
            return true;
        }
        uint32_t index = 0;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        bool anothers = vm::is_given_anothers(asked->program, *asked->callee, _given(asked), &index, &kind);
        if (anothers)
        {
            _say_anothers(asked, index, kind);
        }
        return !anothers;
    }

    // Whether what stands `ahead` bytes past the first element's place is a value of its type, or why it isn't.
    static bool _is_right(_asked_t *asked, uint32_t index, uint64_t ahead)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        const uint8_t *at = static_cast<const uint8_t *>(asked->values[index].address) + ahead;
        bool right = !place.checked || bytecode::value_holds(asked->program, place.form, at);
        if (!right)
        {
            _begin(asked, index);
            bytecode::say_wrong_value(asked->program, place.form, at, &asked->why);
        }
        return right;
    }

    // Why the element `ahead` bytes past the first ended its batch.
    static void _say_element(_asked_t *asked, uint32_t index, uint64_t ahead)
    {
        const bytecode::host_place_t &place = asked->callee->places[index];
        const uint8_t *at = static_cast<const uint8_t *>(asked->values[index].address) + ahead;
        bool text = asked->values[index].kind == argument_kind_t::text;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        if (text ? _is_text(asked, index, at) : _is_right(asked, index, ahead) && vm::is_anothers(asked->program, bytecode::RECORD_BASE + place.record, at, &kind))
        {
            _say_anothers(asked, index, kind);
        }
    }

    // The same as the VM asks for it (`refusing_t`), with the element named.
    static void _say_refused(void *at, uint32_t index, uint32_t element)
    {
        _asked_t *asked = static_cast<_asked_t *>(at);
        _say_element(asked, index, uint64_t{element} * _stride(asked, index));
        core::append(&asked->why, ", at element ");
        core::append_unsigned(&asked->why, element);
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
            bool none = asked->count == 0 && _stride(asked, index) != 0;
            if (!none && !_is_right(asked, index, 0))
            {
                core::append(&asked->why, _stride(asked, index) != 0 ? ", at element 0" : "");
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

    // What an entry about to start is held to (plans/007-boundary 06 B4): `own_work` its own budget of work, the
    // context's for one that the host itself starts, 0 for none; and `steps` and `work` what bounds it, the other's
    // for an entry inside another that has none of its own, 0 where nothing does.
    struct _budgets_t
    {
        uint64_t steps;
        uint64_t own_work;
        uint64_t work;
        bool worked_out; // the work passed its budget
    };

    static _budgets_t _budgets_of(const context_t *context, const call_options_t &options)
    {
        const vm::context_t &machine = context->machine;
        const uint64_t own = options.work_budget != 0 || machine.entry != nullptr ? options.work_budget : context->work_budget;
        return {.steps = options.step_budget != 0 ? options.step_budget : machine.step_budget, .own_work = own, .work = own != 0 ? own : machine.counter != nullptr ? machine.counter->work_budget : 0, .worked_out = false};
    }

    // Whether an entry whose work is counted is of a program that says what its code costs, or why it can't run.
    static bool _is_costed(_asked_t *asked, const _budgets_t &budgets)
    {
        const bool costed = budgets.work == 0 || bytecode::has_stretches(asked->program);
        if (!costed)
        {
            _begin(asked, UINT32_MAX);
            core::append(&asked->why, budgets.own_work != 0 ? "it has a work budget" : "it is called inside an entry that has a work budget");
            core::append(&asked->why, ", and its program was compiled without `work_budgets`");
        }
        return costed;
    }

    // The entry by the VM that charges, its work counted from none where it has a budget of its own, and else on in the
    // count of the one it stands in. That one's allocator is the one behind its counter, so a block is counted once.
    // Out of line, so an entry without a budget saves no register for it.
    static PYCO_SCRIPT_NOINLINE vm::ran_t _run_charged(context_t *context, const _asked_t &asked, const call_options_t &options, _budgets_t *budgets, const vm::refusing_t &refusing)
    {
        vm::context_t &machine = context->machine;
        vm::counter_t *outer = machine.counter;
        const allocator_t *standing = machine.run_allocator;
        vm::counter_t counter = vm::entry_counter(budgets->own_work != 0 ? 0 : outer->work, budgets->work, &context->far);
        if (outer == nullptr && context->far != nullptr)
        {
            context->far->fresh = true;
        }
        machine.counter = &counter;
        machine.run_allocator = outer != nullptr ? outer->inner : standing;
        const vm::ran_t ran = asked.spans == nullptr ? vm::charging::enter(&machine, asked.program, asked.entered, asked.values, options.run_allocator, options.step_budget)
                                                     : vm::charging::enter_batch(&machine, asked.program, asked.entered, asked.values, asked.spans, asked.count, options.run_allocator, options.step_budget, refusing);
        machine.counter = outer;
        machine.run_allocator = standing;
        if (budgets->own_work == 0)
        {
            outer->work = counter.work;
            outer->owed = bytecode::saturated_sum(outer->owed, counter.owed); // what its end gave back
        }
        budgets->worked_out = counter.work > counter.work_budget;
        context->work = counter.work; // which the outermost's own end writes last
        return ran;
    }

    // A number with a comma at each thousand.
    static void _append_grouped(core::clipped_t *why, uint64_t number)
    {
        uint64_t unit = 1;
        while (number / unit >= 1000)
        {
            unit *= 1000;
        }
        core::append_unsigned(why, number / unit);
        for (unit /= 1000; unit > 0; unit /= 1000)
        {
            const uint64_t three = number / unit % 1000;
            core::append(why, three < 10 ? ",00" : three < 100 ? ",0" : ",");
            core::append_unsigned(why, three);
        }
    }

    // Which budget ended an entry by `budget_exhausted`, as its trap's message; or that an interrupt did, which stands
    // until the outermost entry has ended (06 B6).
    static PYCO_SCRIPT_NOINLINE void _say_budget(context_t *context, const _budgets_t &budgets)
    {
        const vm::context_t &machine = context->machine;
        const bool interrupted = !budgets.worked_out && (machine.entry != nullptr ? machine.interrupt_met : budgets.steps == 0 || machine.steps <= budgets.steps);
        core::clipped_t said = {.bytes = context->refusal, .capacity = sizeof(context->refusal), .length = 0, .cut = false};
        core::append(&said, interrupted ? "it was interrupted" : budgets.worked_out ? "its work budget of " : "its step budget of ");
        if (!interrupted)
        {
            _append_grouped(&said, budgets.worked_out ? budgets.work : budgets.steps);
            core::append(&said, " ran out");
        }
        context->refusal_length = core::finish(&said);
    }

    // What an entry that began came to.
    static call_status_t _ended(context_t *context, vm::ran_t ran, const _budgets_t &budgets)
    {
        if (ran != vm::ran_t::trapped)
        {
            return call_status_t::returned;
        }
        if (context->machine.trap == bytecode::trap_t::host_breach)
        {
            api::say_breach(context);
            return call_status_t::broken_promise;
        }
        if (context->machine.trap == bytecode::trap_t::budget_exhausted)
        {
            _say_budget(context, budgets);
        }
        return call_status_t::trapped;
    }

    // The refusal said, and the last call's report gone, whose program a host may since have destroyed.
    static call_status_t _mismatched(context_t *context, _asked_t *asked)
    {
        context->refusal_length = core::finish(&asked->why);
        context->program = nullptr;
        vm::forget_report(&context->machine);
        return call_status_t::mismatched;
    }

    // The function a handle names: one of a program that a host found, or one that a call which stands gave it (04-3).
    static bool _find_named(const context_t *context, function_t function, vm::entered_t *entered, const bytecode::verified_program_t **program)
    {
        if (function._call != 0)
        {
            return function._of == context && vm::find_given(&context->machine, uint64_t{function._index >> 8} << 32 | function._call, function._index & 0xFF, entered, program);
        }
        const program_t *found = static_cast<const program_t *>(function._of);
        if (found == nullptr || function._index >= bytecode::callable_count(bytecode::program(&found->verified)))
        {
            return false;
        }
        const bytecode::entry_callee_t &callee = bytecode::entry_callee(&found->verified, function._index);
        *program = &found->verified;
        *entered = {.callee = &callee, .function = callee.function, .captures = nullptr};
        return true;
    }

    // The boundary (V8): the handle of a function a host can call, and a value of its type for each parameter and each
    // result. Anything else is the host's error, said in words, and nothing runs. Such a call is the last call, so the
    // last trap is cleared, and the context holds no program a host may since have destroyed. `spans` are a batch's.
    static call_status_t _entered(context_t *context, function_t function, const argument_t *values, const batch_value_t *spans, uint32_t elements, uint32_t count, const call_options_t &options)
    {
        context->refusal_length = 0;
        _asked_t asked = {.context = context, .program = nullptr, .entered = {}, .callee = nullptr, .values = values, .spans = spans, .count = elements, .why = {.bytes = context->refusal, .capacity = sizeof(context->refusal), .length = 0, .cut = false}};
        _budgets_t budgets = _budgets_of(context, options);
        bool held = _find_named(context, function, &asked.entered, &asked.program);
        if (held)
        {
            asked.callee = asked.entered.callee;
            held = _is_held(&asked, count, options) && _is_costed(&asked, budgets);
        }
        else
        {
            core::append(&asked.why, function._call == 0           ? "the handle names no function: `find` gave none"
                                     : function._of == context ? "the handle is of a function that a script gave a call which has returned: it is good inside that call alone"
                                                                   : "the handle is of a function that a script gave another context's call");
        }
        context->machine.elements_done = 0;
        if (!held)
        {
            return _mismatched(context, &asked);
        }
        context->program = asked.program;
        if (elements == 0)
        {
            vm::forget_report(&context->machine); // a batch of none: no step, and no trap left to read
            return call_status_t::returned;
        }
        // The VM runs the entry in Pyco Script's float environment, and the host's is back once it returns or traps
        // (R7).
        const vm::refusing_t refusing = {.say = _say_refused, .asked = &asked};
        const bool charged = budgets.work != 0; // else by the VM that counts steps alone (06 G2)
        vm::ran_t ran = charged            ? _run_charged(context, asked, options, &budgets, refusing)
                        : spans == nullptr ? vm::enter(&context->machine, asked.program, asked.entered, values, options.run_allocator, options.step_budget)
                                           : vm::enter_batch(&context->machine, asked.program, asked.entered, values, spans, elements, options.run_allocator, options.step_budget, refusing);
        context->work_counted = charged;
        context->program = asked.program; // the last entry's to have ended, whatever others it had inside it
        context->refusal_length = 0;
        if (ran == vm::ran_t::refused)
        {
            return _mismatched(context, &asked);
        }
        return _ended(context, ran, budgets);
    }

    // First of all, a call made by a function of the host's while the context runs an entry, before a word of that
    // entry's is touched (plans/007-boundary 02 B5).
    static bool _is_busy(context_t *context)
    {
        bool busy = !vm::may_enter(&context->machine);
        if (busy)
        {
            vm::breach(&context->machine, vm::breach_t::entry);
        }
        return busy;
    }

    call_status_t call(context_t *context, function_t function, const argument_t *values, uint32_t count, const call_options_t &options)
    {
        return _is_busy(context) ? call_status_t::busy : _entered(context, function, values, nullptr, 1, count, options);
    }

    // One value of a batch as the signature counts it: "argument 1", "result 0".
    static void _append_place(core::clipped_t *why, const context_t *context, function_t function, uint32_t index)
    {
        vm::entered_t entered = {};
        const bytecode::verified_program_t *program = nullptr;
        const uint32_t parameters = _find_named(context, function, &entered, &program) ? entered.callee->parameter_count : UINT32_MAX;
        core::append(why, index < parameters ? "argument " : "result ");
        core::append_unsigned(why, index < parameters ? index : index - parameters);
    }

    // Why an `each` is of no batch with the first: another count, or elements that stand on one another.
    static void _say_uncounted(core::clipped_t *why, const context_t *context, function_t function, const counted_value_t *values, uint32_t index, uint32_t first)
    {
        _append_place(why, context, function, index);
        if (values[index].value.stride == 0)
        {
            core::append(why, " is an `each` whose elements stand 0 bytes apart: give the value itself where it is the same for every element");
            return;
        }
        core::append(why, " has ");
        core::append_unsigned(why, values[index].count);
        core::append(why, values[index].count == 1 ? " element, and " : " elements, and ");
        _append_place(why, context, function, first);
        core::append(why, " has ");
        core::append_unsigned(why, values[first].count);
    }

    call_status_t run_batch(context_t *context, function_t function, uint32_t count, const batch_value_t *values, uint32_t value_count, const call_options_t &options)
    {
        if (_is_busy(context))
        {
            return call_status_t::busy;
        }
        // The first element's values, one after another as a call has them.
        argument_t few[16];
        bool many = value_count > PYCO_SCRIPT_COUNT_OF(few);
        argument_t *first = many ? static_cast<argument_t *>(core::allocate(context->allocator, sizeof(argument_t) * size_t{value_count}, alignof(argument_t))) : few;
        if (first == nullptr || count > INT32_MAX)
        {
            _asked_t asked = {.context = context, .program = nullptr, .entered = {}, .callee = nullptr, .values = nullptr, .spans = values, .count = count, .why = {.bytes = context->refusal, .capacity = sizeof(context->refusal), .length = 0, .cut = false}};
            core::append(&asked.why, first == nullptr ? api::NO_MEMORY : "a batch has at most 2,147,483,647 elements");
            context->machine.elements_done = 0;
            if (many)
            {
                core::free(context->allocator, first, sizeof(argument_t) * size_t{value_count}, alignof(argument_t));
            }
            return _mismatched(context, &asked);
        }
        for (uint32_t index = 0; index < value_count; index++)
        {
            first[index] = values[index].value;
        }
        const batch_value_t none = {}; // a function that takes nothing and gives nothing has no list, and is a batch's too
        call_status_t status = _entered(context, function, first, value_count > 0 ? values : &none, count, value_count, options);
        if (many)
        {
            core::free(context->allocator, first, sizeof(argument_t) * size_t{value_count}, alignof(argument_t));
        }
        return status;
    }

    call_status_t run_counted(context_t *context, function_t function, const counted_value_t *values, uint32_t count, const call_options_t &options)
    {
        if (_is_busy(context))
        {
            return call_status_t::busy;
        }
        // The first that has a count, a result before the arguments where none of those has, and each other held to it.
        uint32_t first = 0;
        while (first < count && values[first].count == SAME_FOR_ALL)
        {
            first++;
        }
        batch_value_t few[16];
        bool many = count > PYCO_SCRIPT_COUNT_OF(few);
        batch_value_t *plain = many ? static_cast<batch_value_t *>(core::allocate(context->allocator, sizeof(batch_value_t) * size_t{count}, alignof(batch_value_t))) : few;
        bool held = plain != nullptr && first < count;
        core::clipped_t why = {.bytes = context->refusal, .capacity = sizeof(context->refusal), .length = 0, .cut = false};
        core::append(&why, held ? "" : plain == nullptr ? api::NO_MEMORY : "no value says how many elements the batch has: give one its count, or the count to `run_batch`");
        for (uint32_t index = 0; index < count && held; index++)
        {
            plain[index] = values[index].value;
            bool each = values[index].count != SAME_FOR_ALL;
            held = !each || (values[index].count == values[first].count && values[index].value.stride != 0);
            if (!held)
            {
                _say_uncounted(&why, context, function, values, index, first);
            }
        }
        call_status_t status = held ? run_batch(context, function, values[first].count, plain, count, options) : call_status_t::mismatched;
        if (!held)
        {
            context->machine.elements_done = 0;
            context->refusal_length = core::finish(&why);
            context->program = nullptr;
            vm::forget_report(&context->machine);
        }
        if (many)
        {
            core::free(context->allocator, plain, sizeof(batch_value_t) * size_t{count}, alignof(batch_value_t));
        }
        return status;
    }

    uint32_t elements_done(const context_t *context)
    {
        return context->machine.elements_done;
    }

    void release_results(context_t *context)
    {
        if (context->machine.entry == nullptr) // an entry's own list is that entry's
        {
            vm::release_results(&context->machine);
        }
    }
} // namespace pyco_script
