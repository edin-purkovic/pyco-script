// api/own_values.cpp - values of a script's types in a host's own memory (pyco-script/pyco_script.h, plans/007-boundary
// 03-3): what one takes, its default, a copy, one written over, given back and moved. Each names its type by the hash
// of a name, as a maker does, and is held to its size and to T4's walk before a byte of it is trusted, since what
// stands in it is the host's to write.

#include "api.h"

#include <pyco-script/src/host/host.h>

#include <string.h>

namespace pyco_script
{
    namespace
    {
        // A value's type as its program has it: its form, its record where it has one, and its size.
        struct _own_t
        {
            const bytecode::verified_program_t *program;
            uint32_t form;
            uint32_t type; // a scalar's, or RECORD_BASE plus a record
            bytecode::layout_t layout;
        };

        // The longest name of a type a host's row spells.
        constexpr uint32_t _NAME_MOST = 1024;
    } // namespace

    static bool _is_counted(const _own_t &own)
    {
        return own.type >= bytecode::RECORD_BASE && bytecode::record_counted(own.program, own.type - bytecode::RECORD_BASE);
    }

    // The type given found in the program; false, and why, where it isn't there.
    static bool _find(const program_t *program, host_type_t type, _own_t *own, core::clipped_t *said)
    {
        if (program == nullptr)
        {
            core::append(said, "there is no program: the compile gave none");
            return false;
        }
        *own = {.program = &program->verified, .form = bytecode::host_type_form(&program->verified, type._name), .type = 0, .layout = {}};
        if (own->form == bytecode::NO_TYPE_FORM || own->form == bytecode::TWO_TYPE_FORMS)
        {
            api::say_no_type(said, own->program, type);
            return false;
        }
        own->type = bytecode::form_type(bytecode::program(own->program), own->form);
        own->layout = own->type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(own->type)) : bytecode::record_layout(own->program, own->type - bytecode::RECORD_BASE);
        return true;
    }

    // The same, `size` bytes held to it.
    static bool _find_sized(const program_t *program, host_type_t type, uint32_t size, _own_t *own, core::clipped_t *said)
    {
        if (!_find(program, type, own, said))
        {
            return false;
        }
        if (own->layout.size != size)
        {
            core::append(said, "`");
            host::append_type(said, bytecode::program(own->program), own->form);
            core::append(said, "` takes ");
            core::append_unsigned(said, own->layout.size);
            core::append(said, own->layout.size == 1 ? " byte, and was given " : " bytes, and was given ");
            core::append_unsigned(said, size);
        }
        return own->layout.size == size;
    }

    // Whether the value at `at` is one its type has, of this program, or why it isn't, after `what` it is.
    static bool _holds(const _own_t &own, const void *at, const char *what, core::clipped_t *said)
    {
        const uint8_t *value = static_cast<const uint8_t *>(at);
        bool held = bytecode::value_holds(own.program, own.form, value);
        if (!held)
        {
            core::append(said, what);
            bytecode::say_wrong_value(own.program, own.form, value, said);
        }
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        if (held && vm::is_anothers(own.program, own.type, value, &kind)) // T3
        {
            core::append(said, what);
            core::append(said, " is of another program's, or holds what is: make it one of this program's");
            held = false;
        }
        return held;
    }

    // Whether a value of the host's own that holds a count may be written over or let go: not while an entry runs that
    // was given an allocator of its own, whose memory a new value would keep (T1), and to which the script's count of
    // the old one, if it is the last, would give a block that is the context's (AQ730).
    static bool _is_together(const vm::context_t &machine, core::clipped_t *said)
    {
        bool together = api::is_of_context(machine);
        core::append(said, together ? "" : "the entry that runs has an allocator of its own: let it go, or write it over, once the entry has returned");
        return together;
    }

    // Whether the host may write its own memory over, or let go of what stands there: not while an entry runs that was
    // lent it, by `&` or `&mutable` (AQ726), but where the script lent it for writing to the host's function in
    // progress and nothing in it is counted, since the function's argument is a copy whose counts are the script's.
    // What such an entry reaches through an array, a map or an interface's value is looked for by a build with asserts
    // alone, as all of it is walked.
    static bool _is_free(const vm::context_t &machine, const void *at, uint64_t size, bool counted, const char *then, core::clipped_t *said)
    {
        const uint8_t *from = static_cast<const uint8_t *>(at);
        const api::standing_t standing = machine.entry == nullptr ? api::standing_t{} : api::standing_of(machine, {.from = from, .to = from + size, .writes = true, .stride = 0, .size = size}, PYCO_SCRIPT_ASSERTS != 0);
        switch (standing.how)
        {
        case api::lent_t::none:
            return true;
        case api::lent_t::on:
            core::append(said, counted ? "the script lent it to this function, whose argument is the way to write it" : "");
            return !counted;
        case api::lent_t::read:
            core::append(said, "the script lent it to this function to read, by value or by `&`");
            return false;
        case api::lent_t::past:
            core::append(said, "it reaches past what the script lent to this function");
            return false;
        case api::lent_t::held:
            core::append(said, "it is lent to `");
            core::append(said, standing.holder);
            core::append(said, "`, which still runs: ");
            core::append(said, then);
            core::append(said, " once that has returned");
            return false;
        }
        return false;
    }

    // Where the memory a host would write over or let go of stands to the copies that its functions have of what a
    // script lent them (AQ728).
    enum class _copied_t : uint32_t
    {
        none = 0,
        here,  // in a copy of the function in progress, whose counts are the script's: what is written there takes none
        waits, // in one of a function that waits for the entry this one was called from
    };

    static _copied_t _copied(const vm::context_t &machine, const void *at, uint64_t size)
    {
        const uintptr_t from = reinterpret_cast<uintptr_t>(at);
        for (uint32_t index = machine.host_call != nullptr ? machine.made_count : 0; index > 0; index--)
        {
            const vm::made_t &made = machine.made[index - 1];
            if (made.kind == vm::made_kind_t::copy && from >= made.word && from + size <= made.word + made.size)
            {
                return index > machine.host_call->made ? _copied_t::here : _copied_t::waits;
            }
        }
        return _copied_t::none;
    }

    // Whether what stands there is the host's own to let go: none that the context alone holds and gives back, as what
    // an entry gave is, which is asked as it is of an `owned` value (AQ729).
    static bool _is_hosts(vm::held_t held, core::clipped_t *said)
    {
        core::append(said, held == vm::held_t::right ? "" : held == vm::held_t::unknown ? api::NO_MEMORY : "the context holds it and gives it back: `copy` it into memory of your own first, or leave it");
        return held == vm::held_t::right;
    }

    // And no copy that a waiting function has of its argument.
    static bool _is_no_waiting(_copied_t copied, core::clipped_t *said)
    {
        core::append(said, copied == _copied_t::waits ? "it is the argument of a function that waits for this one: write it there" : "");
        return copied != _copied_t::waits;
    }

    static bool _is_own(context_t *context, const _own_t &own, const void *at, _copied_t copied, core::clipped_t *said)
    {
        if (!_is_no_waiting(copied, said) || !_is_counted(own))
        {
            return copied != _copied_t::waits;
        }
        const bytecode::host_place_t place = {.size = own.layout.size, .alignment = own.layout.alignment, .form = own.form, .record = own.type - bytecode::RECORD_BASE, .type = bytecode::type_t::address, .mode = bytecode::parameter_mode_t::mutable_reference, .result = false, .writes = true, .checked = false, .counted = true, .own = false, .at = 0, .back = 0};
        const bytecode::entry_callee_t callee = {.function = 0, .parameter_count = 1, .declared_count = 0, .places = &place, .written_count = 1, .lent_count = 1, .form = own.form, .captures = 0, .plain = true, .writes = true, .counted = true, .holds = true, .own_size = 0};
        const argument_t value = {.address = at, .size = static_cast<uint32_t>(own.layout.size), .kind = argument_kind_t::owned};
        uint32_t index = 0;
        bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
        return _is_together(context->machine, said) && _is_hosts(vm::held_by(&context->machine, own.program, callee, {.values = &value, .spans = nullptr, .count = 1}, &index, &kind), said);
    }

    // The form of a type that has no default in what a value of `form`, which has none, holds by value: an interface's
    // (06, E0615), or a struct's that gives a field more than a program holds whole (AQ749).
    static uint32_t _without_default(const program_t *program, uint32_t form)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::text_form_t *shown = &bytecode::text_form(block, form);
        bool goes = true;
        while (goes)
        {
            uint32_t next = form;
            for (uint32_t child = 0; child < shown->child_count && next == form && shown->kind != bytecode::text_kind_t::distinct; child++)
            {
                const uint32_t held = bytecode::text_child(block, shown->first_child + child).form;
                next = held < program->defaults.count && !api::has_default(program, held) ? held : form;
            }
            next = shown->kind == bytecode::text_kind_t::distinct ? shown->operand : next;
            goes = next != form && shown->kind != bytecode::text_kind_t::interface;
            form = goes ? next : form;
            shown = &bytecode::text_form(block, form);
        }
        return form;
    }

    // Whether a type has a default, or why it hasn't.
    static bool _says_default(const program_t *program, uint32_t form, core::clipped_t *said)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        if (api::has_default(program, form) || bytecode::text_form(block, form).kind == bytecode::text_kind_t::function)
        {
            return true;
        }
        const uint32_t lacking = _without_default(program, form);
        const bool past = bytecode::text_form(block, lacking).kind == bytecode::text_kind_t::structure;
        core::append(said, "`");
        host::append_type(said, block, form);
        core::append(said, past ? "` has no default a host may have: one that `" : "` has no default: it holds a value of the interface `");
        host::append_type(said, block, lacking);
        core::append(said, past ? "` gives a field is more than a program holds whole" : "`");
        return false;
    }

    // What a struct gives one of its fields, of `form`, as its row holds it (`bytecode::type_default_t`).
    static void _write_given(const bytecode::verified_program_t *program, uint32_t form, uint64_t value, uint8_t *at)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const bytecode::text_form_t *shown = &bytecode::text_form(block, form);
        while (shown->kind == bytecode::text_kind_t::distinct)
        {
            shown = &bytecode::text_form(block, shown->operand);
        }
        switch (shown->kind)
        {
        case bytecode::text_kind_t::enumeration:
        {
            const bytecode::text_child_t &given = bytecode::text_child(block, shown->first_child + static_cast<uint32_t>(value));
            value = uint64_t{given.value_high} << 32 | given.value_low;
            memcpy(at, &value, static_cast<size_t>(bytecode::scalar_layout(static_cast<bytecode::type_t>(shown->operand)).size)); // little-endian
            return;
        }
        case bytecode::text_kind_t::scalar:
        case bytecode::text_kind_t::handle:
            memcpy(at, &value, static_cast<size_t>(bytecode::scalar_layout(static_cast<bytecode::type_t>(shown->operand)).size));
            return;
        case bytecode::text_kind_t::string:
        {
            const uint64_t word = reinterpret_cast<uintptr_t>(bytecode::string(program, static_cast<uint32_t>(value)));
            memcpy(at, &word, sizeof(word));
            return;
        }
        case bytecode::text_kind_t::structure:
        case bytecode::text_kind_t::optional:
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::fixed:
        case bytecode::text_kind_t::map:
        case bytecode::text_kind_t::vector:
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::result:
            vm::write_constant(program, static_cast<uint32_t>(value), at);
            return;
        case bytecode::text_kind_t::distinct:
        case bytecode::text_kind_t::payload:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            return; // no field's default is one (type_default)
        }
    }

    // The default of `form` over memory that is zero (06 "Default values"): what isn't zero in it alone.
    static void _write_default(const bytecode::verified_program_t *program, uint32_t form, uint8_t *at)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const bytecode::text_form_t &shown = bytecode::text_form(block, form);
        switch (shown.kind)
        {
        case bytecode::text_kind_t::structure:
        {
            // Each field at what its struct gives it, else at its type's.
            uint32_t next = bytecode::first_type_default(block, form);
            for (uint32_t field = 0; field < shown.child_count; field++)
            {
                uint32_t type = bytecode::text_child(block, shown.first_child + field).form;
                uint8_t *to = at + bytecode::field_offset(program, shown.operand, field);
                const bytecode::type_default_t given = next < bytecode::type_default_count(block) ? bytecode::type_default(block, next) : bytecode::type_default_t{};
                if (next < bytecode::type_default_count(block) && given.form == form && given.field == field)
                {
                    _write_given(program, type, given.value, to);
                    next++;
                }
                else
                {
                    _write_default(program, type, to);
                }
            }
            return;
        }
        case bytecode::text_kind_t::distinct:
            _write_default(program, shown.operand, at);
            return;
        case bytecode::text_kind_t::enumeration:
        {
            const bytecode::text_child_t &first = bytecode::text_child(block, shown.first_child);
            const uint64_t bits = uint64_t{first.value_high} << 32 | first.value_low;
            memcpy(at, &bits, static_cast<size_t>(bytecode::scalar_layout(static_cast<bytecode::type_t>(shown.operand)).size)); // little-endian
            return;
        }
        case bytecode::text_kind_t::vector:
        {
            // A quaternion's and a matrix's is the identity (15).
            bytecode::record_kind_t kind = bytecode::record(block, shown.operand).kind;
            if (kind == bytecode::record_kind_t::quaternion || kind == bytecode::record_kind_t::matrix)
            {
                const float32_t one = 1.0f;
                uint32_t columns = kind == bytecode::record_kind_t::quaternion ? 1 : shown.child_count;
                uint64_t stride = bytecode::record_layout(program, shown.operand).size / columns;
                for (uint32_t column = 0; column < columns; column++)
                {
                    uint32_t row = kind == bytecode::record_kind_t::quaternion ? 3 : column;
                    memcpy(at + column * stride + row * sizeof(one), &one, sizeof(one));
                }
            }
            return;
        }
        case bytecode::text_kind_t::fixed:
        {
            const bytecode::fixed_shape_t shape = bytecode::fixed_shape(program, shown.operand);
            uint32_t element = bytecode::text_child(block, shown.first_child).form;
            if (shape.length > 0)
            {
                _write_default(program, element, at);
            }
            // The others as the first is, twice as many at a time: what it names is the program's, and counts nothing.
            for (uint64_t made = 1; made < shape.length; made *= 2)
            {
                uint64_t count = made < shape.length - made ? made : shape.length - made;
                memcpy(at + made * shape.stride, at, static_cast<size_t>(count * shape.stride));
            }
            return;
        }
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::result:
        case bytecode::text_kind_t::payload:
        {
            // The first case's payload, or the success's, each field at its type's default; its tag is 0.
            bool payload = shown.kind == bytecode::text_kind_t::payload;
            for (uint32_t child = 0; child < (payload ? shown.child_count : 1); child++)
            {
                _write_default(program, bytecode::text_child(block, shown.first_child + child).form, at + bytecode::field_offset(program, shown.operand, child));
            }
            return;
        }
        case bytecode::text_kind_t::scalar:
        case bytecode::text_kind_t::string:
        case bytecode::text_kind_t::optional:
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::map:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::handle:
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function: // no host keeps one
            return;
        }
    }

    // Whether every byte of a struct constant is zero, of the nodes it names too.
    static bool _is_zero_constant(const bytecode::program_t *block, uint32_t index)
    {
        const bytecode::memory_constant_t held = bytecode::memory_constant(block, index);
        bool zero = true;
        for (uint32_t at = 0; at < held.bytes.count && zero; at++)
        {
            zero = held.bytes.data[at] == 0;
        }
        for (uint32_t at = 0; at < held.references.count && zero; at += 3) // where, its node, its record
        {
            zero = held.references.data[at + 1] == bytecode::MEMORY_CONSTANT_ZERO || _is_zero_constant(block, held.references.data[at + 1]);
        }
        return zero;
    }

    // Whether what a struct gives a field of `form`, as `_write_given` writes it, is all zero bytes.
    static bool _is_zero_given(const bytecode::program_t *block, uint32_t form, uint64_t value)
    {
        const bytecode::text_form_t *shown = &bytecode::text_form(block, form);
        while (shown->kind == bytecode::text_kind_t::distinct)
        {
            shown = &bytecode::text_form(block, shown->operand);
        }
        switch (shown->kind)
        {
        case bytecode::text_kind_t::enumeration:
        {
            const bytecode::text_child_t &given = bytecode::text_child(block, shown->first_child + static_cast<uint32_t>(value));
            return given.value_low == 0 && given.value_high == 0;
        }
        case bytecode::text_kind_t::scalar:
        case bytecode::text_kind_t::handle:
            return value == 0;
        case bytecode::text_kind_t::structure:
        case bytecode::text_kind_t::optional:
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::fixed:
        case bytecode::text_kind_t::map:
        case bytecode::text_kind_t::vector:
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::result:
            return _is_zero_constant(block, static_cast<uint32_t>(value));
        case bytecode::text_kind_t::string: // its word is a string's of the program's, an empty one's too
        case bytecode::text_kind_t::distinct:
        case bytecode::text_kind_t::payload:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            return false;
        }
        return false;
    }

    // What `defaults` holds of a type, from those of what it holds by value, which are worked out first. As deep as the
    // type nests; an array, a map and an optional begin empty, so no type comes back to itself.
    static uint8_t _default_of(const bytecode::program_t *block, uint32_t form, uint8_t *known)
    {
        constexpr uint8_t KNOWN = 4;
        if ((known[form] & KNOWN) != 0)
        {
            return known[form];
        }
        const bytecode::text_form_t &shown = bytecode::text_form(block, form);
        uint8_t found = api::HAS_DEFAULT | api::ZERO_DEFAULT;
        switch (shown.kind)
        {
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            found = 0;
            break;
        case bytecode::text_kind_t::distinct:
            found = _default_of(block, shown.operand, known);
            break;
        case bytecode::text_kind_t::structure:
        {
            uint32_t next = bytecode::first_type_default(block, form);
            for (uint32_t field = 0; field < shown.child_count; field++)
            {
                const uint32_t type = bytecode::text_child(block, shown.first_child + field).form;
                const bytecode::type_default_t given = next < bytecode::type_default_count(block) ? bytecode::type_default(block, next) : bytecode::type_default_t{};
                const bool own = next < bytecode::type_default_count(block) && given.form == form && given.field == field;
                uint8_t held = _default_of(block, type, known);
                if (own)
                {
                    const uint8_t zero = !given.past && _is_zero_given(block, type, given.value) ? api::ZERO_DEFAULT : uint8_t{0};
                    held = given.past ? uint8_t{0} : static_cast<uint8_t>((held & api::HAS_DEFAULT) | zero);
                }
                found &= held;
                next += own ? 1 : 0;
            }
            break;
        }
        case bytecode::text_kind_t::payload:
            for (uint32_t child = 0; child < shown.child_count; child++)
            {
                found &= _default_of(block, bytecode::text_child(block, shown.first_child + child).form, known);
            }
            break;
        case bytecode::text_kind_t::cases: // the first case, or the success, whose tag is 0, is the default
        case bytecode::text_kind_t::result:
            found = _default_of(block, bytecode::text_child(block, shown.first_child).form, known);
            break;
        case bytecode::text_kind_t::fixed:
            found = _default_of(block, bytecode::text_child(block, shown.first_child).form, known);
            found |= bytecode::record(block, shown.operand).length == 0 ? api::ZERO_DEFAULT : uint8_t{0};
            break;
        case bytecode::text_kind_t::enumeration:
        {
            const bytecode::text_child_t &first = bytecode::text_child(block, shown.first_child);
            found = first.value_low == 0 && first.value_high == 0 ? found : api::HAS_DEFAULT;
            break;
        }
        case bytecode::text_kind_t::vector:
        {
            const bytecode::record_kind_t kind = bytecode::record(block, shown.operand).kind;
            found = kind != bytecode::record_kind_t::quaternion && kind != bytecode::record_kind_t::matrix ? found : api::HAS_DEFAULT;
            break;
        }
        case bytecode::text_kind_t::scalar:
        case bytecode::text_kind_t::string:
        case bytecode::text_kind_t::optional:
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::map:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::handle:
            break;
        }
        // A default that isn't there is no zero one.
        known[form] = static_cast<uint8_t>(KNOWN | ((found & api::HAS_DEFAULT) != 0 ? found : 0));
        return known[form];
    }

    bool api::read_defaults(const allocator_t *allocator, const bytecode::program_t *block, core::array_t<uint8_t> *defaults)
    {
        *defaults = {.allocator = allocator};
        const uint32_t count = bytecode::text_form_count(block);
        if (!core::resize(defaults, count))
        {
            return false;
        }
        if (count > 0)
        {
            memset(defaults->data, 0, count);
        }
        for (uint32_t form = 0; form < count; form++)
        {
            _default_of(block, form, defaults->data);
        }
        return true;
    }

    bool api::own_type(const program_t *program, host_type_t type, uint32_t size, own_type_t *own, core::clipped_t *said)
    {
        _own_t found = {};
        const bool there = _find_sized(program, type, size, &found, said);
        *own = {.form = found.form, .type = found.type, .layout = found.layout};
        return there;
    }

    bool api::own_holds(const program_t *program, const own_type_t &own, const void *at, const char *what, core::clipped_t *said)
    {
        return _holds({.program = &program->verified, .form = own.form, .type = own.type, .layout = own.layout}, at, what, said);
    }

    bool api::has_own_default(const program_t *program, const own_type_t &own, core::clipped_t *said)
    {
        return _says_default(program, own.form, said);
    }

    bool api::is_together(const vm::context_t &machine, core::clipped_t *said)
    {
        return _is_together(machine, said);
    }

    void api::write_default(const bytecode::verified_program_t *program, uint32_t form, uint8_t *at)
    {
        _write_default(program, form, at);
    }

    bool initialize(const program_t *program, host_type_t type, void *value, uint32_t size, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        _own_t own = {};
        const bool made = _find_sized(program, type, size, &own, &said) && _says_default(program, own.form, &said);
        if (made)
        {
            memset(value, 0, size);
            _write_default(own.program, own.form, static_cast<uint8_t *>(value));
        }
        api::end_reason(why, &said);
        return made;
    }

    layout_t layout_of(const program_t *program, host_type_t type)
    {
        core::clipped_t said = {};
        _own_t own = {};
        return _find(program, type, &own, &said) ? layout_t{.size = static_cast<uint32_t>(own.layout.size), .alignment = static_cast<uint32_t>(own.layout.alignment)} : layout_t{};
    }

    bool copy(context_t *context, const program_t *program, host_type_t type, void *to, const void *from, uint32_t size, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        _own_t own = {};
        bool copied = _find_sized(program, type, size, &own, &said) && _holds(own, from, "the value", &said);
        if (copied)
        {
            memmove(to, from, size);
        }
        if (copied && _is_counted(own))
        {
            const uint32_t record = own.type - bytecode::RECORD_BASE;
            vm::retain_value(own.program, record, static_cast<uint8_t *>(to));
            copied = vm::renew_value(&context->machine, own.program, record, static_cast<uint8_t *>(to));
            if (!copied)
            {
                vm::release_value(&context->machine, own.program, record, static_cast<uint8_t *>(to));
                core::append(&said, api::NO_MEMORY);
            }
        }
        api::end_reason(why, &said);
        return copied;
    }

    bool assign(context_t *context, const program_t *program, host_type_t type, void *to, const void *from, uint32_t size, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        _own_t own = {};
        const _copied_t copied = _copied(context->machine, to, size);
        bool assigned = _find_sized(program, type, size, &own, &said) && _holds(own, from, "the value given", &said);
        if (assigned && copied == _copied_t::here)
        {
            // Written back once the function returns, with counts then; held until it does, whatever becomes of `from`.
            assigned = !_is_counted(own) || vm::hold_counted(&context->machine, own.program, own.type - bytecode::RECORD_BASE, static_cast<const uint8_t *>(from), static_cast<uint8_t *>(to));
            core::append(&said, assigned ? "" : api::NO_MEMORY);
            if (assigned && !_is_counted(own))
            {
                memmove(to, from, size);
            }
            api::end_reason(why, &said);
            return assigned;
        }
        assigned = assigned && _holds(own, to, "the value written over", &said) && _is_free(context->machine, to, size, _is_counted(own), "write it over", &said) && _is_own(context, own, to, copied, &said);
        if (assigned && !_is_counted(own))
        {
            memmove(to, from, size);
        }
        else if (assigned)
        {
            // The old bytes stand aside until the new ones are counted, since `from` may be in what the old ones hold.
            alignas(bytecode::PLACE_ALIGNMENT) uint8_t small[256];
            uint8_t *old = size <= sizeof(small) ? small : static_cast<uint8_t *>(core::allocate(context->allocator, size, bytecode::PLACE_ALIGNMENT));
            assigned = old != nullptr;
            core::append(&said, assigned ? "" : api::NO_MEMORY);
            if (assigned)
            {
                const uint32_t record = own.type - bytecode::RECORD_BASE;
                memcpy(old, to, size);
                memmove(to, from, size);
                vm::retain_value(own.program, record, static_cast<uint8_t *>(to));
                assigned = vm::renew_value(&context->machine, own.program, record, static_cast<uint8_t *>(to));
                vm::release_value(&context->machine, own.program, record, assigned ? old : static_cast<uint8_t *>(to));
                if (!assigned)
                {
                    memcpy(to, old, size);
                    core::append(&said, api::NO_MEMORY);
                }
            }
            if (old != small)
            {
                core::free(context->allocator, old, size, bytecode::PLACE_ALIGNMENT);
            }
        }
        api::end_reason(why, &said);
        return assigned;
    }

    bool assign(context_t *context, string_t *to, text_t text, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        const _copied_t copied = _copied(context->machine, to, sizeof(*to));
        uint64_t old = 0;
        memcpy(&old, to, sizeof(old));
        bool valid = api::is_string(text, &said) && (copied == _copied_t::here || (_is_free(context->machine, to, sizeof(*to), true, "write it over", &said) && _is_no_waiting(copied, &said) && _is_together(context->machine, &said) && _is_hosts(vm::string_held(&context->machine, old), &said)));
        uint64_t made = 0;
        bool assigned = valid;
        if (valid && copied == _copied_t::here)
        {
            assigned = vm::make_string(&context->machine, text.data, text.length, &made); // on the call's list, as `make_text`'s
        }
        else if (valid && text.length > 0)
        {
            made = vm::new_string(&context->machine, text.data, text.length);
            assigned = made != 0;
        }
        core::append(&said, valid && !assigned ? api::NO_MEMORY : "");
        if (assigned)
        {
            memcpy(to, &made, sizeof(made));
            vm::release_string(&context->machine, copied == _copied_t::here ? 0 : old);
        }
        api::end_reason(why, &said);
        return assigned;
    }

    bool destroy(context_t *context, const program_t *program, host_type_t type, void *value, uint32_t size, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        _own_t own = {};
        const _copied_t copied = _copied(context->machine, value, size);
        bool here = copied == _copied_t::here; // left empty, as it is written back
        bool destroyed = _find_sized(program, type, size, &own, &said) && (here || (_holds(own, value, "the value", &said) && _is_free(context->machine, value, size, _is_counted(own), "let it go", &said) && _is_own(context, own, value, copied, &said)));
        if (destroyed && _is_counted(own) && !here)
        {
            vm::release_value(&context->machine, own.program, own.type - bytecode::RECORD_BASE, static_cast<uint8_t *>(value));
        }
        else if (destroyed)
        {
            memset(value, 0, size);
        }
        api::end_reason(why, &said);
        return destroyed;
    }

    void take(void *to, void *from, uint32_t size)
    {
        if (to != from)
        {
            memcpy(to, from, size);
            memset(from, 0, size);
        }
    }

    host_type_t type_of(const program_t *program, const shared_type_t *type, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        char spelled[_NAME_MOST];
        core::clipped_t name = {.bytes = spelled, .capacity = sizeof(spelled), .length = 0, .cut = false};
        host_type_t found = {};
        if (program == nullptr || type == nullptr)
        {
            core::append(&said, program == nullptr ? "there is no program: the compile gave none" : "the type given is none");
        }
        else if (!host::spell_type(&name, &program->verified, *type, &said) || host::find_form(&program->verified, name, &said, &found._name) == bytecode::NO_TYPE_FORM)
        {
            found = {};
        }
        api::end_reason(why, &said);
        return found;
    }

    bool is_one_type(const program_t *program, host_type_t one, host_type_t other)
    {
        const uint32_t form = program != nullptr ? bytecode::host_type_form(&program->verified, one._name) : bytecode::NO_TYPE_FORM;
        return form != bytecode::NO_TYPE_FORM && form != bytecode::TWO_TYPE_FORMS && form == bytecode::host_type_form(&program->verified, other._name);
    }

    // `main.mover`, before what differs of it.
    static void _begin_layout(core::clipped_t *said, const type_row_t &type, const char *what, core::string_view_t field, const char *then)
    {
        core::append(said, "`");
        core::append_shown(said, core::text(type.name != nullptr ? type.name : ""));
        core::append(said, "`: ");
        core::append(said, what);
        core::append(said, field.length > 0 ? "`" : "");
        core::append_shown(said, field);
        core::append(said, field.length > 0 ? "`" : "");
        core::append(said, then);
    }

    // One of the script's fields held to the host's of its name.
    static bool _has_field(core::clipped_t *said, const bytecode::verified_program_t *program, const type_row_t &type, const bytecode::text_form_t &form, uint32_t index)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const bytecode::text_child_t &child = bytecode::text_child(block, form.first_child + index);
        core::string_view_t name = bytecode::text_name(block, child.name_first, child.name_length);
        const field_row_t *own = nullptr;
        for (uint32_t at = 0; at < type.field_count && own == nullptr; at++)
        {
            own = type.fields[at].name != nullptr && core::equal(core::text(type.fields[at].name), name) ? &type.fields[at] : nullptr;
        }
        if (own == nullptr)
        {
            _begin_layout(said, type, "the script's field ", name, " is not among the host's");
            return false;
        }
        char spelled[_NAME_MOST];
        char reason[256];
        core::clipped_t written = {.bytes = spelled, .capacity = sizeof(spelled), .length = 0, .cut = false};
        core::clipped_t lost = {.bytes = reason, .capacity = sizeof(reason), .length = 0, .cut = false};
        bool whole = host::spell_type(&written, program, own->type, &lost);
        uint64_t hash = 0;
        if (!whole || host::find_form(program, written, &lost, &hash) != child.form)
        {
            _begin_layout(said, type, "", name, " is `");
            host::append_type(said, block, child.form);
            core::append(said, "` in the script, and in the host's ");
            const core::clipped_t &shown = whole ? written : lost;
            core::append(said, whole ? "`" : "");
            core::append_shown(said, core::string_view_t{.data = shown.bytes, .length = shown.length});
            core::append(said, whole ? "`" : "");
            return false;
        }
        uint64_t offset = bytecode::field_offset(program, form.operand, index);
        if (own->offset != offset)
        {
            _begin_layout(said, type, "", name, " stands at ");
            core::append_unsigned(said, offset);
            core::append(said, " in the script, and at ");
            core::append_unsigned(said, own->offset);
            core::append(said, " in the host's");
        }
        return own->offset == offset;
    }

    bool has_layout(const program_t *program, const type_row_t *type, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        _own_t own = {};
        const core::string_view_t name = core::text(type != nullptr && type->name != nullptr ? type->name : "");
        bool same = false;
        if (type == nullptr || !_find(program, {._name = bytecode::name_hash(name)}, &own, &said))
        {
            core::append(&said, type == nullptr ? "the row is null" : program != nullptr && name.length > 0 ? ", `" : "");
            core::append_shown(&said, program != nullptr ? name : core::string_view_t{});
            core::append(&said, program != nullptr && name.length > 0 ? "`" : "");
        }
        else
        {
            const bytecode::program_t *block = bytecode::program(own.program);
            const bytecode::text_form_t *form = &bytecode::text_form(block, own.form);
            while (form->kind == bytecode::text_kind_t::distinct)
            {
                form = &bytecode::text_form(block, form->operand);
            }
            same = form->kind == bytecode::text_kind_t::structure;
            if (!same)
            {
                _begin_layout(&said, *type, "", {}, "it is no struct");
            }
            for (uint32_t index = 0; same && index < form->child_count; index++)
            {
                same = _has_field(&said, own.program, *type, *form, index);
            }
            // Each of the script's was found, so one more of the host's is none of them, or one of them twice.
            for (uint32_t at = 0; same && at < type->field_count && type->field_count > form->child_count; at++)
            {
                core::string_view_t given = core::text(type->fields[at].name != nullptr ? type->fields[at].name : "");
                bool known = false;
                for (uint32_t index = 0; index < form->child_count; index++)
                {
                    const bytecode::text_child_t &child = bytecode::text_child(block, form->first_child + index);
                    known = known || core::equal(given, bytecode::text_name(block, child.name_first, child.name_length));
                }
                for (uint32_t before = 0; before < at; before++)
                {
                    known = known && (type->fields[before].name == nullptr || !core::equal(given, core::text(type->fields[before].name)));
                }
                if (!known)
                {
                    _begin_layout(&said, *type, "the host's field ", given, " is not among the script's");
                    same = false;
                }
            }
            if (same && (own.layout.size != type->size || own.layout.alignment != type->alignment))
            {
                bool size = own.layout.size != type->size;
                _begin_layout(&said, *type, "", {}, size ? "it takes " : "it stands at a multiple of ");
                core::append_unsigned(&said, size ? own.layout.size : own.layout.alignment);
                core::append(&said, size ? " bytes in the script, and " : " in the script, and of ");
                core::append_unsigned(&said, size ? type->size : type->alignment);
                core::append(&said, " in the host's");
                same = false;
            }
        }
        api::end_reason(why, &said);
        return same;
    }
} // namespace pyco_script
