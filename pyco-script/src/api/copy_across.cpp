// api/copy_across.cpp - a value of the host's own made anew in another program, by the names of its fields and cases
// (20 "Program lifetime", plans/007-boundary 05-4): what a reload does to a state. What each pair of types becomes is
// worked out once, by the types alone; then the value is made from the top down, each block at its type's default and
// filled where it stands, by a list of what waits, so a value nests as deep as its data and no call here does. Whatever
// is made stands on the context's list until the whole is right, and goes back to it when anything is not.

#include "api.h"

#include <string.h>

namespace pyco_script
{
    namespace
    {
        // How a type's value comes from another program's.
        enum class _carried_t : uint32_t
        {
            nothing = 0, // it can't: the whole part stays as it began
            bits,        // the same type, whose bytes hold no block: a scalar, a handle, a vector
            text,
            structure,
            enumeration, // either's cases with payloads or without
            optional,
            result,
            array,
            fixed,
            map,
        };

        // A pair of types, the new one's form and the old one's, each past its distinct types.
        struct _pair_t
        {
            uint32_t form;
            uint32_t old_form;
            _carried_t how;
            uint32_t first; // in `parts`: for each of the old one's fields or cases, the new one's of its name, or NOT_LISTED
            uint32_t count;
            uint32_t payloads; // there too: for each of an old enum's cases, where its payload's fields' stand, or NOT_LISTED
            uint32_t values;   // in `values`: an old enum of numbers' cases, rising by them
        };

        struct _valued_t
        {
            uint64_t bits;
            uint32_t which;
        };

        // A place among the old value's types, `items[].owner`: the one it is in and its own step, a field's or a
        // case's place in its form, or _EACH.
        struct _step_t
        {
            uint32_t in; // 0 for the value itself
            uint32_t form;
            uint32_t part;
            bool told;
        };
        constexpr uint32_t _EACH = UINT32_MAX;

        // What a step is found by: its form too, as two types can stand in one place, a `T or E`'s two sides or a
        // map's key beside the value's own parts.
        struct _taken_t
        {
            uint32_t in;
            uint32_t form;
            uint32_t part;
        };

        bool equal(const _taken_t &first, const _taken_t &second)
        {
            return first.in == second.in && first.form == second.form && first.part == second.part;
        }

        uint64_t hash(const _taken_t &taken, uint64_t seed)
        {
            return core::mix64(core::mix64(taken.form ^ seed) ^ (uint64_t{taken.in} << 32 | taken.part));
        }

        constexpr uint32_t _TAG_SIZE = sizeof(uint32_t); // an enum's with payloads (bytecode::lay_out_enumeration)

        // What waits to be made: `count` values of a pair, or parts of the old value that nothing takes, `lost`.
        struct _waiting_t
        {
            uint32_t pair; // NOT_LISTED for what is lost
            uint32_t old_form;
            uint32_t step;
            uint8_t *to;
            const uint8_t *from;
            uint32_t count;
            uint32_t stride;
            uint32_t old_stride;
            bool gone; // lost with the case that held it, and told of whatever it held
        };

        struct _crossing_t
        {
            context_t *context;
            const program_t *made_for; // the new program, whose block and the old one's follow
            const bytecode::verified_program_t *program;
            const bytecode::verified_program_t *old_program;
            const bytecode::program_t *block;
            const bytecode::program_t *old_block;
            core::array_t<_pair_t> pairs;
            core::hash_map_t<uint64_t, uint32_t> by_forms; // a pair's place, by its new form and its old
            core::hash_map_t<uint64_t, bool> keys;         // whether a key's type loses no part of the old one's
            core::array_t<uint32_t> parts;
            core::array_t<_valued_t> values;
            core::array_t<_step_t> steps; // [0] the value itself
            core::hash_map_t<_taken_t, uint32_t> by_step;
            core::array_t<_waiting_t> waiting; // the next last
            bool telling;                      // the host asks what was left
            uint32_t left;                     // the places told of
            uint32_t first_left;               // the first's step
            bool kept;                         // false once the allocator refused
        };
    } // namespace

    // ---- what the types say -----------------------------------------------------------------------------------------

    static const bytecode::text_form_t &_based(const bytecode::program_t *block, uint32_t *form)
    {
        while (bytecode::text_form(block, *form).kind == bytecode::text_kind_t::distinct)
        {
            *form = bytecode::text_form(block, *form).operand;
        }
        return bytecode::text_form(block, *form);
    }

    static uint32_t _child_form(const bytecode::program_t *block, const bytecode::text_form_t &form, uint32_t child)
    {
        return bytecode::text_child(block, form.first_child + child).form;
    }

    static core::string_view_t _child_name(const bytecode::program_t *block, const bytecode::text_form_t &form, uint32_t child)
    {
        const bytecode::text_child_t &row = bytecode::text_child(block, form.first_child + child);
        return bytecode::text_name(block, row.name_first, row.name_length);
    }

    static core::string_view_t _form_name(const bytecode::program_t *block, const bytecode::text_form_t &form)
    {
        return bytecode::text_name(block, form.name_first, form.name_length);
    }

    static bool _is_enumeration(bytecode::text_kind_t kind)
    {
        return kind == bytecode::text_kind_t::enumeration || kind == bytecode::text_kind_t::cases;
    }

    // The payload's form of an enum's case, or NOT_LISTED for a case of numbers alone.
    static uint32_t _payload_of(const bytecode::program_t *block, const bytecode::text_form_t &form, uint32_t which)
    {
        return form.kind == bytecode::text_kind_t::enumeration ? bytecode::NOT_LISTED : _child_form(block, form, which);
    }

    // The names of a payload's fields, which its form doesn't keep: the declaration of its enum does.
    static core::string_view_t _payload_name(const bytecode::verified_program_t *program, uint32_t form, uint32_t which, uint32_t field)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const uint32_t declared = bytecode::form_type_kept(program, form).declaration;
        if (declared == bytecode::NOT_LISTED)
        {
            return {};
        }
        const bytecode::member_t made = bytecode::member(block, bytecode::declaration(block, declared).first_member + which);
        return bytecode::declared_text(block, bytecode::member(block, made.first_member + field).name);
    }

    static uint64_t _key_of(uint32_t first, uint32_t second)
    {
        return uint64_t{first} << 32 | second;
    }

    static uint64_t _word(const uint8_t *at)
    {
        uint64_t word = 0;
        memcpy(&word, at, sizeof(word));
        return word;
    }

    static uint64_t _bits(const uint8_t *at, uint32_t size)
    {
        uint64_t bits = 0;
        memcpy(&bits, at, size); // little-endian
        return bits;
    }

    static uint32_t _size_of(const bytecode::verified_program_t *program, uint32_t form)
    {
        const uint32_t type = bytecode::form_type(bytecode::program(program), form);
        return static_cast<uint32_t>(type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(program, type - bytecode::RECORD_BASE).size);
    }

    // The number of an enum's case as the bytes of a value of it hold it.
    static uint64_t _number_of(const bytecode::verified_program_t *program, uint32_t form, uint32_t which)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const bytecode::text_child_t &row = bytecode::text_child(block, bytecode::text_form(block, form).first_child + which);
        const uint32_t size = _size_of(program, form);
        const uint64_t mask = size == sizeof(uint64_t) ? UINT64_MAX : (uint64_t{1} << (8 * size)) - 1;
        return (uint64_t{row.value_high} << 32 | row.value_low) & mask;
    }

    // What has the names two types are matched by: a struct's fields and an enum's cases by its form, or one case's
    // payload's fields.
    struct _named_t
    {
        const bytecode::verified_program_t *program;
        uint32_t form;
        uint32_t which; // the case, or NOT_LISTED
        uint32_t count;
    };

    static core::string_view_t _name_at(const _named_t &named, uint32_t part)
    {
        const bytecode::program_t *block = bytecode::program(named.program);
        return named.which == bytecode::NOT_LISTED ? _child_name(block, bytecode::text_form(block, named.form), part) : _payload_name(named.program, named.form, named.which, part);
    }

    // Onto `parts`, for each part of `held` the one of its name in `made`, or NOT_LISTED.
    static void _match(_crossing_t *crossing, const _named_t &made, const _named_t &held)
    {
        core::hash_map_t<core::string_view_t, uint32_t> places = {.allocator = crossing->context->allocator};
        for (uint32_t part = 0; part < made.count && crossing->kept; part++)
        {
            crossing->kept = core::insert(&places, _name_at(made, part), part);
        }
        for (uint32_t part = 0; part < held.count && crossing->kept; part++)
        {
            const uint32_t *place = core::find(&places, _name_at(held, part));
            crossing->kept = core::push(&crossing->parts, place == nullptr ? bytecode::NOT_LISTED : *place);
        }
        core::destroy(&places);
    }

    static bool _rising(const _valued_t &first, const _valued_t &second, void *user_data)
    {
        PYCO_SCRIPT_UNUSED(user_data);
        return first.bits < second.bits;
    }

    static bool _keys_apart(_crossing_t *crossing, uint32_t form, uint32_t old_form);

    // Whether a type can take another's value at all, by the two types alone. A struct and an enum always can, so a
    // type that holds itself, which it does through one of those, is no question met again. What a new element would
    // begin as has to be there, so an array of what has no default, an interface's among them, can't.
    static _carried_t _how(_crossing_t *crossing, uint32_t form, uint32_t old_form)
    {
        const bytecode::text_form_t &made = _based(crossing->block, &form);
        const bytecode::text_form_t &held = _based(crossing->old_block, &old_form);
        if (_is_enumeration(made.kind) && _is_enumeration(held.kind))
        {
            return _carried_t::enumeration;
        }
        if (made.kind != held.kind)
        {
            return _carried_t::nothing;
        }
        switch (made.kind)
        {
        case bytecode::text_kind_t::scalar:
            return made.operand == held.operand ? _carried_t::bits : _carried_t::nothing;
        case bytecode::text_kind_t::vector:
        case bytecode::text_kind_t::handle:
            return core::equal(_form_name(crossing->block, made), _form_name(crossing->old_block, held)) ? _carried_t::bits : _carried_t::nothing;
        case bytecode::text_kind_t::string:
            return _carried_t::text;
        case bytecode::text_kind_t::structure:
            return _carried_t::structure;
        case bytecode::text_kind_t::result:
            return _carried_t::result;
        case bytecode::text_kind_t::optional:
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::fixed:
        {
            const bool each = _how(crossing, _child_form(crossing->block, made, 0), _child_form(crossing->old_block, held, 0)) != _carried_t::nothing && api::has_default(crossing->made_for, _child_form(crossing->block, made, 0));
            return !each ? _carried_t::nothing : made.kind == bytecode::text_kind_t::optional ? _carried_t::optional : made.kind == bytecode::text_kind_t::array ? _carried_t::array : _carried_t::fixed;
        }
        case bytecode::text_kind_t::map:
        {
            const bool values = _how(crossing, _child_form(crossing->block, made, 1), _child_form(crossing->old_block, held, 1)) != _carried_t::nothing && api::has_default(crossing->made_for, _child_form(crossing->block, made, 1));
            return values && _keys_apart(crossing, _child_form(crossing->block, made, 0), _child_form(crossing->old_block, held, 0)) ? _carried_t::map : _carried_t::nothing;
        }
        case bytecode::text_kind_t::enumeration:
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::payload:
        case bytecode::text_kind_t::distinct:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            return _carried_t::nothing;
        }
        return _carried_t::nothing;
    }

    // An enum's pair: its cases, each case's payload's fields, and its numbers in their order.
    static void _match_cases(_crossing_t *crossing, _pair_t *pair, const bytecode::text_form_t &made, const bytecode::text_form_t &held)
    {
        pair->payloads = crossing->parts.count;
        for (uint32_t which = 0; which < held.child_count && crossing->kept; which++)
        {
            crossing->kept = core::push(&crossing->parts, bytecode::NOT_LISTED);
        }
        for (uint32_t which = 0; which < held.child_count && held.kind == bytecode::text_kind_t::cases && crossing->kept; which++)
        {
            const uint32_t place = crossing->parts.data[pair->first + which];
            const uint32_t payload = place == bytecode::NOT_LISTED ? place : _payload_of(crossing->block, made, place);
            if (payload != bytecode::NOT_LISTED)
            {
                crossing->parts.data[pair->payloads + which] = crossing->parts.count;
                _match(crossing, {.program = crossing->program, .form = pair->form, .which = place, .count = bytecode::text_form(crossing->block, payload).child_count},
                       {.program = crossing->old_program, .form = pair->old_form, .which = which, .count = bytecode::text_form(crossing->old_block, _child_form(crossing->old_block, held, which)).child_count});
            }
        }
        const bool numbered = held.kind == bytecode::text_kind_t::enumeration;
        pair->values = crossing->values.count;
        for (uint32_t which = 0; which < held.child_count && numbered && crossing->kept; which++)
        {
            crossing->kept = core::push(&crossing->values, _valued_t{.bits = _number_of(crossing->old_program, pair->old_form, which), .which = which});
        }
        crossing->kept = crossing->kept && (!numbered || core::stable_sort(core::view_t<_valued_t>{.data = crossing->values.data + pair->values, .count = held.child_count}, _rising, nullptr, crossing->context->allocator));
    }

    // A pair's place, worked out the first time it is met: what it becomes, and its parts by their names.
    static uint32_t _paired(_crossing_t *crossing, uint32_t form, uint32_t old_form)
    {
        const bytecode::text_form_t &made = _based(crossing->block, &form);
        const bytecode::text_form_t &held = _based(crossing->old_block, &old_form);
        const uint64_t key = _key_of(form, old_form);
        if (const uint32_t *known = core::find(&crossing->by_forms, key))
        {
            return *known;
        }
        _pair_t pair = {.form = form, .old_form = old_form, .how = _how(crossing, form, old_form), .first = 0, .count = 0, .payloads = 0, .values = 0};
        pair.first = crossing->parts.count; // past what a map's keys were asked with
        if (pair.how == _carried_t::structure || pair.how == _carried_t::enumeration)
        {
            pair.count = held.child_count;
            _match(crossing, {.program = crossing->program, .form = form, .which = bytecode::NOT_LISTED, .count = made.child_count}, {.program = crossing->old_program, .form = old_form, .which = bytecode::NOT_LISTED, .count = held.child_count});
        }
        if (pair.how == _carried_t::enumeration)
        {
            _match_cases(crossing, &pair, made, held);
        }
        const uint32_t place = crossing->pairs.count;
        crossing->kept = crossing->kept && core::push(&crossing->pairs, pair) && core::insert(&crossing->by_forms, key, place);
        return place;
    }

    // The pair at a place; one of nothing once the allocator refused it.
    static _pair_t _pair_at(const _crossing_t &crossing, uint32_t place)
    {
        return place < crossing.pairs.count ? crossing.pairs.data[place] : _pair_t{.form = 0, .old_form = 0, .how = _carried_t::nothing, .first = 0, .count = 0, .payloads = 0, .values = 0};
    }

    // Whether every part of an old key's type has its place in the new one's, so no two keys become one. An enum's case
    // that is gone is no part lost: the entry under it is left out. A pair still being asked about says yes, since only
    // a part that is found lost says no.
    static bool _keys_apart(_crossing_t *crossing, uint32_t form, uint32_t old_form)
    {
        const bytecode::text_form_t &made = _based(crossing->block, &form);
        const bytecode::text_form_t &held = _based(crossing->old_block, &old_form);
        const uint64_t key = _key_of(form, old_form);
        if (const bool *known = core::find(&crossing->keys, key))
        {
            return *known;
        }
        const _pair_t pair = _pair_at(*crossing, _paired(crossing, form, old_form));
        const _carried_t how = pair.how;
        crossing->kept = crossing->kept && core::insert(&crossing->keys, key, true);
        const bool parts = how == _carried_t::structure || how == _carried_t::enumeration;
        bool apart = (parts || how == _carried_t::bits || how == _carried_t::text) && crossing->kept; // no key holds anything else (09)
        for (uint32_t child = 0; child < held.child_count && apart && parts; child++)
        {
            if (how == _carried_t::structure)
            {
                const uint32_t place = crossing->parts.data[pair.first + child];
                apart = place != bytecode::NOT_LISTED && _keys_apart(crossing, _child_form(crossing->block, made, place), _child_form(crossing->old_block, held, child));
            }
            else
            {
                const uint32_t place = crossing->parts.data[pair.first + child];
                const uint32_t payload = place == bytecode::NOT_LISTED ? place : _payload_of(crossing->block, made, place);
                const uint32_t old_payload = _payload_of(crossing->old_block, held, child);
                const uint32_t fields = old_payload == bytecode::NOT_LISTED || place == bytecode::NOT_LISTED ? 0 : bytecode::text_form(crossing->old_block, old_payload).child_count;
                const uint32_t first = crossing->parts.data[pair.payloads + child];
                for (uint32_t field = 0; field < fields && apart; field++)
                {
                    const uint32_t found = first == bytecode::NOT_LISTED ? first : crossing->parts.data[first + field];
                    apart = found != bytecode::NOT_LISTED && _keys_apart(crossing, _child_form(crossing->block, bytecode::text_form(crossing->block, payload), found), _child_form(crossing->old_block, bytecode::text_form(crossing->old_block, old_payload), field));
                }
            }
        }
        if (!apart)
        {
            crossing->kept = crossing->kept && core::insert(&crossing->keys, key, false);
        }
        return apart;
    }

    // ---- what is left, said -----------------------------------------------------------------------------------------

    // The case an old enum's value is of, by its place: its tag, or by halves among its numbers. The check before the
    // walk has refused a value of no case.
    static uint32_t _case_of(const _crossing_t &crossing, const _pair_t &pair, const uint8_t *at)
    {
        if (bytecode::text_form(crossing.old_block, pair.old_form).kind == bytecode::text_kind_t::cases)
        {
            return static_cast<uint32_t>(_bits(at, _TAG_SIZE));
        }
        const uint64_t bits = _bits(at, _size_of(crossing.old_program, pair.old_form));
        const _valued_t *values = crossing.values.data + pair.values;
        uint32_t low = 0;
        uint32_t high = pair.count;
        while (low < high)
        {
            const uint32_t middle = low + (high - low) / 2;
            const bool before = values[middle].bits < bits;
            low = before ? middle + 1 : low;
            high = before ? high : middle;
        }
        return low < pair.count ? values[low].which : 0;
    }

    // Whether a part of the old value holds something: a number that isn't 0, a `true`, a text, an array or a map that
    // isn't empty, an optional that is there, an enum past its first case, or anything with such a part. By its type,
    // never its bytes: what lies between fields, and what an absent optional has, may be anything.
    static bool _holds_something(const bytecode::verified_program_t *program, uint32_t form, const uint8_t *at)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const bytecode::text_form_t &shown = _based(block, &form);
        switch (shown.kind)
        {
        case bytecode::text_kind_t::scalar:
        {
            const uint32_t size = _size_of(program, form);
            const uint64_t bits = _bits(at, size);
            const bool floating = shown.operand == static_cast<uint32_t>(bytecode::type_t::float32) || shown.operand == static_cast<uint32_t>(bytecode::type_t::float64);
            return floating ? (bits << (64 - 8 * size + 1)) != 0 : bits != 0; // a zero of either sign is 0
        }
        case bytecode::text_kind_t::handle:
            return _word(at) != 0;
        case bytecode::text_kind_t::string:
            return _word(at) != 0 && reinterpret_cast<const bytecode::string_header_t *>(static_cast<uintptr_t>(_word(at)))->length > 0;
        case bytecode::text_kind_t::array:
            return _word(at) != 0 && reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(_word(at)))->length > 0;
        case bytecode::text_kind_t::map:
        {
            uint64_t position = 0;
            const uint8_t *key = nullptr;
            const uint8_t *value = nullptr;
            return _word(at) != 0 && vm::next_entry(_word(at), &position, &key, &value);
        }
        case bytecode::text_kind_t::optional:
            return at[bytecode::presence_offset(program, shown.operand)] != 0;
        case bytecode::text_kind_t::enumeration:
            return _number_of(program, form, 0) != _bits(at, _size_of(program, form));
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::result:
        {
            const uint32_t which = static_cast<uint32_t>(_bits(at, _TAG_SIZE));
            return which != 0 || _holds_something(program, _child_form(block, shown, 0), at + bytecode::field_offset(program, shown.operand, 0));
        }
        case bytecode::text_kind_t::structure:
        case bytecode::text_kind_t::payload:
        {
            bool something = false;
            for (uint32_t child = 0; child < shown.child_count && !something; child++)
            {
                something = _holds_something(program, _child_form(block, shown, child), at + bytecode::field_offset(program, shown.operand, child));
            }
            return something;
        }
        case bytecode::text_kind_t::vector:
        {
            const uint32_t size = _size_of(program, form);
            const bytecode::text_form_t *component = &bytecode::text_form(block, _child_form(block, shown, 0)); // a matrix's a column
            component = component->kind == bytecode::text_kind_t::vector ? &bytecode::text_form(block, _child_form(block, *component, 0)) : component;
            const bool floating = component->operand == static_cast<uint32_t>(bytecode::type_t::float32);
            bool something = false;
            for (uint32_t place = 0; place < size && !something; place += sizeof(uint32_t))
            {
                const uint32_t bits = static_cast<uint32_t>(_bits(at + place, sizeof(uint32_t)));
                something = floating ? bits << 1 != 0 : bits != 0;
            }
            return something;
        }
        case bytecode::text_kind_t::fixed:
        {
            const bytecode::fixed_shape_t shape = bytecode::fixed_shape(program, shown.operand);
            bool something = false;
            for (uint32_t index = 0; index < shape.length && !something; index++)
            {
                something = _holds_something(program, _child_form(block, shown, 0), at + uint64_t{index} * shape.stride);
            }
            return something;
        }
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            return _word(at) != 0;
        case bytecode::text_kind_t::distinct:
        case bytecode::text_kind_t::span:
            return false;
        }
        return false;
    }

    // The step from one place to a part of it, the same one however often it is taken.
    static uint32_t _stepped(_crossing_t *crossing, uint32_t in, uint32_t form, uint32_t part)
    {
        if (!crossing->telling)
        {
            return 0;
        }
        const _taken_t key = {.in = in, .form = form, .part = part};
        if (const uint32_t *known = core::find(&crossing->by_step, key))
        {
            return *known;
        }
        const uint32_t place = crossing->steps.count;
        crossing->kept = crossing->kept && core::push(&crossing->steps, _step_t{.in = in, .form = form, .part = part, .told = false}) && core::insert(&crossing->by_step, key, place);
        return place;
    }

    static void _left(_crossing_t *crossing, uint32_t step)
    {
        if (!crossing->telling || !crossing->kept || crossing->steps.data[step].told)
        {
            return;
        }
        crossing->steps.data[step].told = true;
        crossing->first_left = crossing->left == 0 ? step : crossing->first_left;
        crossing->left++;
    }

    // What a step's path says, `items[].owner`, from the value's own: its links turned to lead from the first to it,
    // since nothing asks for them after.
    static void _say_path(_crossing_t *crossing, uint32_t step, core::clipped_t *said)
    {
        core::array_t<_step_t> &steps = crossing->steps;
        uint32_t first = 0;
        for (uint32_t at = step; at != 0;)
        {
            const uint32_t outer = steps.data[at].in;
            steps.data[at].in = first;
            first = at;
            at = outer;
        }
        for (uint32_t at = first, outer = 0; at != 0; at = steps.data[at].in)
        {
            const _step_t &shown = steps.data[at];
            const _step_t &holder = steps.data[outer];
            outer = at;
            if (shown.part == _EACH)
            {
                core::append(said, "[]");
                continue;
            }
            core::append(said, at == first ? "" : ".");
            const bytecode::text_form_t &form = bytecode::text_form(crossing->old_block, shown.form);
            const bool payload = form.kind == bytecode::text_kind_t::payload;
            core::append(said, payload ? _payload_name(crossing->old_program, holder.form, holder.part, shown.part) : _child_name(crossing->old_block, form, shown.part));
        }
    }

    // ---- the value --------------------------------------------------------------------------------------------------

    static void _wait(_crossing_t *crossing, uint32_t form, uint32_t old_form, uint32_t step, uint8_t *to, const uint8_t *from, uint32_t count, uint32_t stride, uint32_t old_stride)
    {
        if (count == 0 || !crossing->kept)
        {
            return;
        }
        const uint32_t pair = form == bytecode::NOT_LISTED ? form : _paired(crossing, form, old_form);
        const bool lost = pair == bytecode::NOT_LISTED || (crossing->kept && crossing->pairs.data[pair].how == _carried_t::nothing);
        if (lost && !crossing->telling)
        {
            return;
        }
        crossing->kept = crossing->kept && core::push(&crossing->waiting, _waiting_t{.pair = lost ? bytecode::NOT_LISTED : pair, .old_form = old_form, .step = step, .to = to, .from = from, .count = count, .stride = stride, .old_stride = old_stride, .gone = false});
    }

    // An entry left out of its map, told of in its place among the values that wait.
    static void _wait_gone(_crossing_t *crossing, uint32_t step)
    {
        if (crossing->telling)
        {
            crossing->kept = crossing->kept && core::push(&crossing->waiting, _waiting_t{.pair = bytecode::NOT_LISTED, .old_form = bytecode::NOT_LISTED, .step = step, .to = nullptr, .from = nullptr, .count = 1, .stride = 0, .old_stride = 0, .gone = true});
        }
    }

    // A word that names a block made just now, which the list holds, stored where it is held too.
    static void _store(_crossing_t *crossing, uint32_t form, uint8_t *to, uint64_t word)
    {
        memcpy(to, &word, sizeof(word));
        if (word != 0)
        {
            vm::retain_value(crossing->program, bytecode::form_type(crossing->block, form) - bytecode::RECORD_BASE, to);
        }
    }

    // `count` defaults of a type side by side, in memory of the context's allocator; null when it refuses.
    static uint8_t *_defaults(const _crossing_t &crossing, uint32_t form, uint64_t count, uint32_t stride)
    {
        uint8_t *made = static_cast<uint8_t *>(core::allocate(crossing.context->allocator, count * stride, bytecode::PLACE_ALIGNMENT));
        if (made != nullptr)
        {
            memset(made, 0, static_cast<size_t>(count * stride));
            api::write_default(crossing.program, form, made);
            for (uint64_t done = 1; done < count; done *= 2)
            {
                const uint64_t more = done < count - done ? done : count - done;
                memcpy(made + done * stride, made, static_cast<size_t>(more * stride));
            }
        }
        return made;
    }

    // The counts of what stands in a value given back, which is made no further.
    static void _let_go(_crossing_t *crossing, uint32_t form, uint8_t *at)
    {
        const uint32_t type = bytecode::form_type(crossing->block, form);
        if (type >= bytecode::RECORD_BASE && bytecode::record_counted(crossing->program, type - bytecode::RECORD_BASE))
        {
            vm::release_value(&crossing->context->machine, crossing->program, type - bytecode::RECORD_BASE, at);
        }
    }

    static void _cross(_crossing_t *crossing, const _pair_t &pair, uint32_t step, uint8_t *to, const uint8_t *from);

    // A key made whole at `to`, which holds its type's default, before its map takes it: a key's nesting is its type's.
    // False for one whose enum's case is gone.
    static bool _cross_key(_crossing_t *crossing, uint32_t form, uint32_t old_form, uint8_t *to, const uint8_t *from)
    {
        const _pair_t pair = _pair_at(*crossing, _paired(crossing, form, old_form));
        const bytecode::text_form_t &made = bytecode::text_form(crossing->block, pair.form);
        const bytecode::text_form_t &held = bytecode::text_form(crossing->old_block, pair.old_form);
        switch (pair.how)
        {
        case _carried_t::structure:
        {
            bool whole = true;
            for (uint32_t field = 0; field < pair.count && whole && crossing->kept; field++)
            {
                const uint32_t place = crossing->parts.data[pair.first + field];
                whole = _cross_key(crossing, _child_form(crossing->block, made, place), _child_form(crossing->old_block, held, field), to + bytecode::field_offset(crossing->program, made.operand, place),
                                   from + bytecode::field_offset(crossing->old_program, held.operand, field));
            }
            return whole;
        }
        case _carried_t::enumeration:
        {
            const uint32_t which = _case_of(*crossing, pair, from);
            const uint32_t place = which < pair.count ? crossing->parts.data[pair.first + which] : bytecode::NOT_LISTED;
            if (place == bytecode::NOT_LISTED)
            {
                return false;
            }
            const uint32_t before = crossing->waiting.count;
            _cross(crossing, pair, 0, to, from);
            bool whole = true;
            while (crossing->waiting.count > before && whole && crossing->kept)
            {
                const _waiting_t part = crossing->waiting.data[--crossing->waiting.count];
                whole = part.pair == bytecode::NOT_LISTED || _cross_key(crossing, crossing->pairs.data[part.pair].form, crossing->pairs.data[part.pair].old_form, part.to, part.from);
            }
            crossing->waiting.count = before;
            return whole;
        }
        case _carried_t::bits:
        case _carried_t::text:
        case _carried_t::nothing: // once the allocator refused
            _cross(crossing, pair, 0, to, from);
            return true;
        case _carried_t::optional:
        case _carried_t::result:
        case _carried_t::array:
        case _carried_t::fixed:
        case _carried_t::map:
            PYCO_SCRIPT_ASSERT(false, "no key's type (09)");
            return false;
        }
        return true;
    }

    // The entries of a map put into a new one in their order, their keys whole and their values at their defaults, and
    // each value then waiting where it stands, the first entry whose key is gone in its place among them.
    static void _cross_map(_crossing_t *crossing, const _pair_t &pair, uint32_t step, uint8_t *to, const uint8_t *from)
    {
        const bytecode::text_form_t &made = bytecode::text_form(crossing->block, pair.form);
        const bytecode::text_form_t &held = bytecode::text_form(crossing->old_block, pair.old_form);
        const uint32_t forms[2] = {_child_form(crossing->block, made, 0), _child_form(crossing->block, made, 1)};
        const uint32_t old_forms[2] = {_child_form(crossing->old_block, held, 0), _child_form(crossing->old_block, held, 1)};
        const uint32_t sizes[2] = {_size_of(crossing->program, forms[0]), _size_of(crossing->program, forms[1])};
        const uint64_t old_word = _word(from);
        const uint32_t each = _stepped(crossing, step, pair.old_form, _EACH);
        uint8_t *defaults[3] = {_defaults(*crossing, forms[0], 1, sizes[0]), _defaults(*crossing, forms[1], 1, sizes[1]), _defaults(*crossing, forms[0], 1, sizes[0])}; // a key's, a value's, and the key being made
        crossing->kept = crossing->kept && defaults[0] != nullptr && defaults[1] != nullptr && defaults[2] != nullptr;
        uint64_t word = 0;
        uint64_t position = 0;
        const uint8_t *key = nullptr;
        const uint8_t *value = nullptr;
        core::array_t<const uint8_t *> values = {.allocator = crossing->context->allocator}; // the old ones that have an entry
        uint32_t gone = UINT32_MAX;                                                          // how many of them stand before the first that hasn't
        while (crossing->kept && old_word != 0 && vm::next_entry(old_word, &position, &key, &value))
        {
            memcpy(defaults[2], defaults[0], sizes[0]);
            if (!_cross_key(crossing, forms[0], old_forms[0], defaults[2], key))
            {
                gone = gone == UINT32_MAX ? values.count : gone;
            }
            else
            {
                crossing->kept = crossing->kept && vm::insert_entry(&crossing->context->machine, crossing->program, pair.form, defaults[2], defaults[1], &word) && core::push(&values, value);
            }
            _let_go(crossing, forms[0], defaults[2]); // its map has a count of its own
        }
        for (uint32_t index = 0; index < 3; index++)
        {
            core::free(crossing->context->allocator, defaults[index], sizes[index % 2], bytecode::PLACE_ALIGNMENT);
        }
        if (crossing->kept)
        {
            _store(crossing, pair.form, to, word);
            // From the last, so the first is made first.
            const uint32_t first = crossing->waiting.count;
            position = 0;
            for (uint32_t index = 0; index <= values.count; index++)
            {
                if (index == gone)
                {
                    _wait_gone(crossing, each);
                }
                if (index < values.count && vm::next_entry(word, &position, &key, &value))
                {
                    _wait(crossing, forms[1], old_forms[1], each, const_cast<uint8_t *>(value), values.data[index], 1, sizes[1], 0);
                }
            }
            for (uint32_t low = first, high = crossing->waiting.count; low + 1 < high; low++)
            {
                const _waiting_t swapped = crossing->waiting.data[--high];
                crossing->waiting.data[high] = crossing->waiting.data[low];
                crossing->waiting.data[low] = swapped;
            }
        }
        core::destroy(&values);
    }

    // The fields of a struct's, or of a payload's by its own names, waiting from the last to the first; those the new
    // one hasn't among them, to be told of in their order.
    static void _cross_payload(_crossing_t *crossing, const _pair_t &pair, uint32_t which, uint32_t place, uint32_t step, uint8_t *to, const uint8_t *from)
    {
        const bytecode::text_form_t &made = bytecode::text_form(crossing->block, pair.form);
        const bytecode::text_form_t &held = bytecode::text_form(crossing->old_block, pair.old_form);
        const uint32_t payload = _payload_of(crossing->block, made, place);
        const uint32_t old_payload = _payload_of(crossing->old_block, held, which);
        if (old_payload == bytecode::NOT_LISTED)
        {
            return;
        }
        const bytecode::text_form_t &old_fields = bytecode::text_form(crossing->old_block, old_payload);
        const uint8_t *from_fields = from + bytecode::field_offset(crossing->old_program, held.operand, which);
        const uint32_t first = crossing->parts.data[pair.payloads + which];
        const uint32_t in = _stepped(crossing, step, pair.old_form, which);
        for (uint32_t field = old_fields.child_count; field-- > 0 && crossing->kept;)
        {
            const uint32_t found = first == bytecode::NOT_LISTED ? first : crossing->parts.data[first + field];
            const uint8_t *old_at = from_fields + bytecode::field_offset(crossing->old_program, old_fields.operand, field);
            const uint32_t old_type = _child_form(crossing->old_block, old_fields, field);
            uint8_t *at = found == bytecode::NOT_LISTED ? nullptr : to + bytecode::field_offset(crossing->program, made.operand, place) + bytecode::field_offset(crossing->program, bytecode::text_form(crossing->block, payload).operand, found);
            _wait(crossing, found == bytecode::NOT_LISTED ? found : _child_form(crossing->block, bytecode::text_form(crossing->block, payload), found), old_type, _stepped(crossing, in, old_payload, field), at, old_at, 1, 0, 0);
        }
    }

    // One value of a pair, at `to`, which holds what it began as: what stands in it waits.
    static void _cross(_crossing_t *crossing, const _pair_t &pair, uint32_t step, uint8_t *to, const uint8_t *from)
    {
        const bytecode::text_form_t &made = bytecode::text_form(crossing->block, pair.form);
        const bytecode::text_form_t &held = bytecode::text_form(crossing->old_block, pair.old_form);
        switch (pair.how)
        {
        case _carried_t::nothing:
            return;
        case _carried_t::bits:
            memcpy(to, from, _size_of(crossing->program, pair.form));
            return;
        case _carried_t::text:
        {
            const bytecode::string_header_t *text = reinterpret_cast<const bytecode::string_header_t *>(static_cast<uintptr_t>(_word(from)));
            uint64_t word = 0;
            const bool empty = text == nullptr || text->length == 0;
            crossing->kept = empty || vm::make_string(&crossing->context->machine, reinterpret_cast<const char *>(text + 1), text->length, &word);
            if (crossing->kept)
            {
                _store(crossing, pair.form, to, word);
            }
            return;
        }
        case _carried_t::structure:
            for (uint32_t field = pair.count; field-- > 0 && crossing->kept;)
            {
                const uint32_t place = crossing->parts.data[pair.first + field];
                const bool gone = place == bytecode::NOT_LISTED;
                _wait(crossing, gone ? place : _child_form(crossing->block, made, place), _child_form(crossing->old_block, held, field), _stepped(crossing, step, pair.old_form, field), gone ? nullptr : to + bytecode::field_offset(crossing->program, made.operand, place),
                      from + bytecode::field_offset(crossing->old_program, held.operand, field), 1, 0, 0);
            }
            return;
        case _carried_t::enumeration:
        {
            const uint32_t which = _case_of(*crossing, pair, from);
            const uint32_t place = which < pair.count ? crossing->parts.data[pair.first + which] : bytecode::NOT_LISTED;
            // A case that is gone, or whose payload now has a part that no value begins as (13).
            if (place == bytecode::NOT_LISTED || (made.kind == bytecode::text_kind_t::cases && !api::has_default(crossing->made_for, _child_form(crossing->block, made, place))))
            {
                _left(crossing, step);
                return;
            }
            const uint32_t size = _size_of(crossing->program, pair.form);
            memset(to, 0, size);
            if (made.kind == bytecode::text_kind_t::enumeration)
            {
                const bytecode::text_child_t &row = bytecode::text_child(crossing->block, made.first_child + place);
                const uint64_t bits = uint64_t{row.value_high} << 32 | row.value_low;
                memcpy(to, &bits, size);
            }
            else
            {
                const uint64_t tag = place;
                memcpy(to, &tag, _TAG_SIZE);
                api::write_default(crossing->program, _child_form(crossing->block, made, place), to + bytecode::field_offset(crossing->program, made.operand, place));
            }
            _cross_payload(crossing, pair, which, place, step, to, from);
            return;
        }
        case _carried_t::result:
        {
            const uint32_t which = static_cast<uint32_t>(_bits(from, _TAG_SIZE));
            const uint32_t payload = _child_form(crossing->block, made, which);
            if (!api::has_default(crossing->made_for, payload)) // as an enum's case whose payload no value begins as
            {
                _left(crossing, step);
                return;
            }
            const uint64_t tag = which;
            memset(to, 0, _size_of(crossing->program, pair.form));
            memcpy(to, &tag, _TAG_SIZE);
            const uint32_t old_payload = _child_form(crossing->old_block, held, which);
            const bytecode::text_form_t &fields = bytecode::text_form(crossing->block, payload);
            const bytecode::text_form_t &old_fields = bytecode::text_form(crossing->old_block, old_payload);
            uint8_t *at = to + bytecode::field_offset(crossing->program, made.operand, which);
            const uint8_t *old_at = from + bytecode::field_offset(crossing->old_program, held.operand, which);
            api::write_default(crossing->program, payload, at);
            // Its values have no names: a success of several goes by their places.
            for (uint32_t field = old_fields.child_count; field-- > 0 && crossing->kept;)
            {
                const bool gone = field >= fields.child_count;
                _wait(crossing, gone ? bytecode::NOT_LISTED : _child_form(crossing->block, fields, field), _child_form(crossing->old_block, old_fields, field), step, gone ? nullptr : at + bytecode::field_offset(crossing->program, fields.operand, field),
                      old_at + bytecode::field_offset(crossing->old_program, old_fields.operand, field), 1, 0, 0);
            }
            return;
        }
        case _carried_t::optional:
        {
            const uint8_t present = from[bytecode::presence_offset(crossing->old_program, held.operand)];
            memset(to, 0, _size_of(crossing->program, pair.form));
            to[bytecode::presence_offset(crossing->program, made.operand)] = present;
            if (present != 0)
            {
                api::write_default(crossing->program, _child_form(crossing->block, made, 0), to);
                _wait(crossing, _child_form(crossing->block, made, 0), _child_form(crossing->old_block, held, 0), step, to, from, 1, 0, 0);
            }
            return;
        }
        case _carried_t::array:
        {
            const bytecode::array_header_t *old = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(_word(from)));
            const uint32_t element = _child_form(crossing->block, made, 0);
            const uint32_t old_element = _child_form(crossing->old_block, held, 0);
            const uint32_t stride = _size_of(crossing->program, element);
            const uint32_t length = old == nullptr ? 0 : old->length;
            uint64_t word = 0;
            if (length > 0)
            {
                uint8_t *defaults = _defaults(*crossing, element, length, stride);
                crossing->kept = defaults != nullptr && vm::make_array(&crossing->context->machine, crossing->program, pair.form, defaults, length, stride, &word);
                core::free(crossing->context->allocator, defaults, uint64_t{length} * stride, bytecode::PLACE_ALIGNMENT);
            }
            if (crossing->kept)
            {
                _store(crossing, pair.form, to, word);
                uint8_t *elements = word == 0 ? nullptr : reinterpret_cast<bytecode::array_header_t *>(static_cast<uintptr_t>(word))->elements;
                _wait(crossing, element, old_element, _stepped(crossing, step, pair.old_form, _EACH), elements, old == nullptr ? nullptr : old->elements, length, stride, _size_of(crossing->old_program, old_element));
            }
            return;
        }
        case _carried_t::fixed:
        {
            const bytecode::fixed_shape_t shape = bytecode::fixed_shape(crossing->program, made.operand);
            const bytecode::fixed_shape_t old_shape = bytecode::fixed_shape(crossing->old_program, held.operand);
            const uint32_t both = shape.length < old_shape.length ? shape.length : old_shape.length;
            const uint32_t old_element = _child_form(crossing->old_block, held, 0);
            const uint32_t each = _stepped(crossing, step, pair.old_form, _EACH);
            _wait(crossing, bytecode::NOT_LISTED, old_element, each, nullptr, from + uint64_t{both} * old_shape.stride, old_shape.length - both, 0, old_shape.stride);
            _wait(crossing, _child_form(crossing->block, made, 0), old_element, each, to, from, both, shape.stride, old_shape.stride);
            return;
        }
        case _carried_t::map:
            _cross_map(crossing, pair, step, to, from);
            return;
        }
    }

    // Whatever waits, the last first, one value of a run at a time.
    static void _cross_all(_crossing_t *crossing)
    {
        while (crossing->waiting.count > 0 && crossing->kept)
        {
            _waiting_t *last = &crossing->waiting.data[crossing->waiting.count - 1];
            const _waiting_t next = *last;
            last->count--;
            last->from += next.old_stride;
            last->to = next.to == nullptr ? nullptr : last->to + next.stride;
            crossing->waiting.count -= last->count == 0 ? 1 : 0;
            if (next.pair != bytecode::NOT_LISTED)
            {
                const _pair_t pair = crossing->pairs.data[next.pair];
                _cross(crossing, pair, next.step, next.to, next.from);
            }
            else if (!crossing->steps.data[next.step].told && (next.gone || _holds_something(crossing->old_program, next.old_form, next.from)))
            {
                _left(crossing, next.step);
            }
        }
    }

    // Whether a program has what it declares, which alone says a payload's fields' names. None at all is said later.
    static bool _declares(const program_t *program, const char *which, core::clipped_t *said)
    {
        const bool declares = program == nullptr || bytecode::declared_module_count(bytecode::program(&program->verified)) > 0;
        core::append(said, declares ? "" : which);
        core::append(said, declares ? "" : " was compiled without its declarations, which say what its values are");
        return declares;
    }

    bool copy_across(context_t *context, const program_t *program, host_type_t type, void *to, uint32_t size, const program_t *old_program, host_type_t old_type, const void *from, uint32_t old_size, reason_t *why)
    {
        core::clipped_t said = api::room_for(why);
        api::own_type_t own = {};
        api::own_type_t old = {};
        bool made = _declares(program, "the new program", &said) && _declares(old_program, "the old program", &said) && api::own_type(program, type, size, &own, &said) && api::own_type(old_program, old_type, old_size, &old, &said) && api::own_holds(old_program, old, from, "the old value", &said) &&
                    api::has_own_default(program, own, &said) && api::is_together(context->machine, &said);
        if (!made)
        {
            api::end_reason(why, &said);
            return false;
        }
        const allocator_t *allocator = context->allocator;
        _crossing_t crossing = {.context = context,
                                .made_for = program,
                                .program = &program->verified,
                                .old_program = &old_program->verified,
                                .block = bytecode::program(&program->verified),
                                .old_block = bytecode::program(&old_program->verified),
                                .pairs = {.allocator = allocator},
                                .by_forms = {.allocator = allocator},
                                .keys = {.allocator = allocator},
                                .parts = {.allocator = allocator},
                                .values = {.allocator = allocator},
                                .steps = {.allocator = allocator},
                                .by_step = {.allocator = allocator},
                                .waiting = {.allocator = allocator},
                                .telling = why != nullptr,
                                .left = 0,
                                .first_left = 0,
                                .kept = true};
        const uint32_t standing = context->machine.made_count;
        uint8_t *value = _defaults(crossing, own.form, 1, size);
        crossing.kept = value != nullptr && core::push(&crossing.steps, _step_t{.in = 0, .form = old.form, .part = 0, .told = false});
        _wait(&crossing, own.form, old.form, 0, value, static_cast<const uint8_t *>(from), 1, 0, 0);
        _cross_all(&crossing);
        made = crossing.kept;
        core::append(&said, made ? "" : api::NO_MEMORY);
        if (made)
        {
            memcpy(to, value, size); // with a count of its own of what the list holds, which then lets go of it
            if (crossing.left > 0)
            {
                const bool whole = crossing.first_left == 0; // the value, and no part of it
                core::append(&said, whole ? "the new program has no place for the value itself" : "the new program has no place for `");
                _say_path(&crossing, crossing.first_left, &said);
                core::append(&said, whole ? "" : "`");
                core::append(&said, crossing.left == 1 ? "" : " and ");
                if (crossing.left > 1)
                {
                    core::append_unsigned(&said, crossing.left - 1);
                    core::append(&said, crossing.left == 2 ? " other place" : " other places");
                }
            }
        }
        else if (value != nullptr)
        {
            _let_go(&crossing, own.form, value);
        }
        vm::release_made(&context->machine, standing);
        core::free(allocator, value, size, bytecode::PLACE_ALIGNMENT);
        core::destroy(&crossing.pairs);
        core::destroy(&crossing.by_forms);
        core::destroy(&crossing.keys);
        core::destroy(&crossing.parts);
        core::destroy(&crossing.values);
        core::destroy(&crossing.steps);
        core::destroy(&crossing.by_step);
        core::destroy(&crossing.waiting);
        api::end_reason(why, &said);
        return made;
    }
} // namespace pyco_script
