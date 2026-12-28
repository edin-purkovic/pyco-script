// bytecode/host_values.cpp - a value a host wrote, held to its type (plans/007-boundary 02 T6, N1): the one walk the
// VM, the evaluator and the interpreter call before a script reads it. A wrong byte would otherwise be found where it
// can't be answered: a tag picks a payload, an enum's value a `match`'s arm, and every read trusts both.
//
// It goes by the value's text form, since a record says nothing of an enum: one without payloads is its integer there.
// What it tests is a `bool`, an optional's presence, a tag and an enum's value. A string, an array and a map are words
// the run made (vm.h's makers), whose elements were held to their form as they were taken, so they are passed over.

#include "bytecode.h"

#include <string.h>

namespace pyco_script
{
    namespace bytecode
    {
        // A value being walked: a struct's, a payload's, a fixed array's or a span's, whose parts are `form`'s children
        // at their fields' places, or `count` elements of its one child, `stride` apart.
        struct _walked_t
        {
            uint8_t *at;
            uint32_t form;
            uint32_t record; // the parts' record; NO_RECORD for elements
            uint32_t stride;
            uint32_t next;
            uint32_t count;
        };

        bool is_programs(const verified_program_t *verified, uint64_t word)
        {
            const uint8_t *at = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(word));
            const program_t *program = &verified->_program;
            return (at >= program->block && at < program->block + program->size) || (at >= verified->_arrays && at < verified->_arrays + verified->_array_bytes) || (at >= verified->_maps && at < verified->_maps + verified->_map_bytes);
        }

        uint32_t form_type(const program_t *program, uint32_t form)
        {
            const text_form_t *shown = &text_form(program, form);
            while (shown->kind == text_kind_t::distinct)
            {
                shown = &text_form(program, shown->operand); // an earlier form (`_check_text_operand`)
            }
            bool scalar = shown->kind == text_kind_t::scalar || shown->kind == text_kind_t::enumeration || shown->kind == text_kind_t::handle;
            return scalar ? shown->operand : RECORD_BASE + shown->operand;
        }

        // Whether an enum has a case of `bits`, canonical for its integer: at the value's own place where the cases
        // count from 0, else by halves among them, since a script may lend an array of any length (AQ706).
        static bool _has_case(const verified_program_t *verified, const text_form_t &form, uint64_t bits)
        {
            const uint64_t *values = verified->_case_values + form.first_child;
            if (bits < form.child_count && values[bits] == bits)
            {
                return true;
            }
            uint32_t low = 0;
            uint32_t high = form.child_count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                low = values[middle] < bits ? middle + 1 : low;
                high = values[middle] < bits ? high : middle;
            }
            return low < form.child_count && values[low] == bits;
        }

        bool scalar_holds(const verified_program_t *verified, uint32_t form, uint64_t bits)
        {
            const program_t *program = &verified->_program;
            const text_form_t *shown = &text_form(program, form);
            while (shown->kind == text_kind_t::distinct)
            {
                shown = &text_form(program, shown->operand);
            }
            PYCO_SCRIPT_ASSERT(shown->operand < TYPE_COUNT, "a scalar's form");
            return is_canonical(static_cast<type_t>(shown->operand), bits) && (shown->kind != text_kind_t::enumeration || _has_case(verified, *shown, bits));
        }

        // A scalar's canonical bits, read from its bytes.
        static uint64_t _bits_at(type_t type, const uint8_t *at)
        {
            uint32_t size = static_cast<uint32_t>(scalar_layout(type).size);
            uint64_t bits = 0;
            memcpy(&bits, at, size);
            uint32_t unused = 64 - 8 * size;
            return is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(bits << unused) >> unused) : bits;
        }

        // Whether an interface's slot holds nothing, or a value with one of the program's own tables for `interface`,
        // whose first entry its second word names (T4 of plans/007-boundary 03): any other would run what stands there.
        static bool _holds_table(const program_t *program, uint32_t interface, const uint8_t *at)
        {
            interface_slot_t slot = {};
            memcpy(&slot, at, sizeof(slot));
            if (slot.block == nullptr || slot.table == nullptr)
            {
                return slot.block == nullptr && slot.table == nullptr;
            }
            // The tables' entries stand one table after the other, so their places rise.
            uint32_t low = 0;
            uint32_t high = method_table_count(program);
            uintptr_t place = reinterpret_cast<uintptr_t>(slot.table);
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                bool before = reinterpret_cast<uintptr_t>(method_table(program, middle).functions.data) < place;
                low = before ? middle + 1 : low;
                high = before ? high : middle;
            }
            bool found = false;
            for (uint32_t index = low; index < method_table_count(program) && !found && method_table(program, index).functions.data == slot.table; index++)
            {
                found = method_table(program, index).interface == interface; // one of no member may stand where the next does
            }
            return found;
        }

        // Whether a count taken of the value of `type` at `at` would find nothing to count: the VM's own way through a
        // record (vm.cpp's `_walk_counts`), which goes into an optional whatever its presence is, and by the tag that
        // stands there into an enum's payload. So what a host never wrote, or let stand, under a presence of false is
        // no value where a string, an array, a map or an interface's value is in it (AQ752, AQ753); every other byte
        // there says nothing.
        static bool _counts_nothing(const verified_program_t *verified, uint32_t type, const uint8_t *at)
        {
            if (type < TYPE_COUNT || !record_counted(verified, type - RECORD_BASE))
            {
                return true;
            }
            const uint32_t index = type - RECORD_BASE;
            const record_t row = record(&verified->_program, index);
            bool nothing = true;
            switch (row.kind)
            {
            case record_kind_t::string:
            case record_kind_t::array:
            case record_kind_t::map:
            case record_kind_t::interface: // its block's word is its first
            {
                uint64_t word = 0;
                memcpy(&word, at, sizeof(word));
                return word == 0;
            }
            case record_kind_t::optional:
                return _counts_nothing(verified, row.fields.data[0], at);
            case record_kind_t::enumeration:
            {
                uint32_t tag = 0;
                memcpy(&tag, at, sizeof(tag));
                return tag < row.fields.count && _counts_nothing(verified, row.fields.data[tag], at + field_offset(verified, index, tag));
            }
            case record_kind_t::fixed:
            {
                const fixed_shape_t shape = fixed_shape(verified, index);
                for (uint32_t element = 0; element < shape.length && nothing; element++)
                {
                    nothing = _counts_nothing(verified, row.fields.data[0], at + uint64_t{element} * shape.stride);
                }
                return nothing;
            }
            case record_kind_t::structure:
            case record_kind_t::vector:
            case record_kind_t::quaternion:
            case record_kind_t::matrix:
                for (uint32_t field = 0; field < row.fields.count && nothing; field++)
                {
                    nothing = _counts_nothing(verified, row.fields.data[field], at + field_offset(verified, index, field));
                }
                return nothing;
            case record_kind_t::span:
            case record_kind_t::function:
                return true; // counted nowhere
            }
            return true;
        }

        // What a byte at `at` that no value of `form` holds is, after where it stands: `, element 7, its field `kind`
        // holds 9, which is no case of `tag``.
        static void _say_wrong(const program_t *program, const _walked_t *walk, uint32_t depth, const text_form_t &form, uint64_t held, core::clipped_t *said)
        {
            for (uint32_t level = 0; level < depth; level++)
            {
                const text_form_t &whole = text_form(program, walk[level].form);
                uint32_t part = walk[level].next - 1;
                if (whole.kind == text_kind_t::structure)
                {
                    const text_child_t &field = text_child(program, whole.first_child + part);
                    core::append(said, ", its field `");
                    core::append(said, text_name(program, field.name_first, field.name_length));
                    core::append(said, "`");
                    continue;
                }
                core::append(said, whole.kind == text_kind_t::payload ? ", its case's value " : ", element ");
                core::append_unsigned(said, part);
            }
            if (form.kind == text_kind_t::interface)
            {
                core::append(said, " holds an interface's value that this program didn't make");
                return;
            }
            bool optional = form.kind == text_kind_t::optional;
            if (optional && held == 0)
            {
                core::append(said, " is `none`, and holds something still: `destroy` what it holds, or begin it from `{}`");
                return;
            }
            bool tagged = form.kind == text_kind_t::cases || form.kind == text_kind_t::result;
            bool negative = form.kind == text_kind_t::enumeration && is_signed(static_cast<type_t>(form.operand)) && static_cast<int64_t>(held) < 0;
            core::append(said, optional ? " has a presence of " : tagged ? " has a tag of " : negative ? " holds -" : " holds ");
            core::append_unsigned(said, negative ? 0 - held : held);
            if (form.kind == text_kind_t::enumeration || form.kind == text_kind_t::cases)
            {
                core::append(said, ", which is no case of `");
                core::append(said, text_name(program, form.name_first, form.name_length));
                core::append(said, "`");
                return;
            }
            core::append(said, optional ? ", which is 0 for `none` and 1 for a value" : tagged ? ", which is 0 for its success and 1 for its failure" : ", and a `bool` is 0 or 1");
        }

        // The walk of all three entries: `settling`, it also leaves every byte that no value holds zero, which is only
        // ever done to a value that was found whole; and with `said` it writes there what the first wrong byte is.
        static bool _walk(const verified_program_t *verified, uint32_t form, uint8_t *at, bool settling, core::clipped_t *said = nullptr)
        {
            const program_t *program = &verified->_program;
            _walked_t walk[RECORD_DEPTH_MAXIMUM + 1];
            uint32_t depth = 0;
            for (;;)
            {
                // One value, at `at`, of `form`; a value of parts is pushed, and its first part comes next.
                if (verified->_checked_forms[form])
                {
                    const text_form_t &shown = text_form(program, form);
                    uint64_t wrong = 0;
                    bool right = true;
                    switch (shown.kind)
                    {
                    case text_kind_t::scalar: // a bool's alone is checked
                        wrong = *at;
                        right = *at <= 1;
                        break;
                    case text_kind_t::enumeration:
                        wrong = _bits_at(static_cast<type_t>(shown.operand), at);
                        right = _has_case(verified, shown, wrong);
                        break;
                    case text_kind_t::distinct:
                        form = shown.operand;
                        continue;
                    case text_kind_t::optional:
                    {
                        uint32_t presence = presence_offset(verified, shown.operand);
                        wrong = at[presence];
                        right = wrong <= 1;
                        if (wrong == 1)
                        {
                            // The value at the payload's one field, at its start (plans/005-data 04 R5).
                            form = text_child(program, shown.first_child).form;
                            continue;
                        }
                        // An empty one's value is no part of it, but its words are counted whatever its presence is.
                        right = right && _counts_nothing(verified, RECORD_BASE + shown.operand, at);
                        if (settling && right)
                        {
                            memset(at, 0, presence); // an empty one's value is zero, as a program leaves it (R5)
                        }
                        break;
                    }
                    case text_kind_t::cases:
                    case text_kind_t::result:
                    {
                        uint32_t tag = 0;
                        memcpy(&tag, at, sizeof(tag));
                        if (tag >= shown.child_count)
                        {
                            wrong = tag;
                            right = false;
                            break;
                        }
                        uint32_t payload = record(program, shown.operand).fields.data[tag] - RECORD_BASE;
                        uint32_t first = field_offset(verified, shown.operand, tag);
                        uint64_t end = first + record_layout(verified, payload).size;
                        if (settling)
                        {
                            memset(at + end, 0, static_cast<size_t>(record_layout(verified, shown.operand).size - end)); // likewise past a case's payload
                        }
                        at += first;
                        form = text_child(program, shown.first_child + tag).form;
                        continue;
                    }
                    case text_kind_t::structure:
                    case text_kind_t::payload:
                        PYCO_SCRIPT_ASSERT(depth < PYCO_SCRIPT_COUNT_OF(walk), "a value nests as deep as its record (RECORD_DEPTH_MAXIMUM)");
                        walk[depth++] = {.at = at, .form = form, .record = shown.operand, .stride = 0, .next = 0, .count = shown.child_count};
                        break;
                    case text_kind_t::fixed:
                    {
                        const fixed_shape_t shape = fixed_shape(verified, shown.operand);
                        PYCO_SCRIPT_ASSERT(depth < PYCO_SCRIPT_COUNT_OF(walk), "a value nests as deep as its record (RECORD_DEPTH_MAXIMUM)");
                        walk[depth++] = {.at = at, .form = form, .record = NO_RECORD, .stride = shape.stride, .next = 0, .count = shape.length};
                        break;
                    }
                    case text_kind_t::span:
                    {
                        // The elements it views; its own bytes are the run's.
                        span_slot_t span = {};
                        memcpy(&span, at, sizeof(span));
                        PYCO_SCRIPT_ASSERT(depth < PYCO_SCRIPT_COUNT_OF(walk), "a value nests as deep as its record (RECORD_DEPTH_MAXIMUM)");
                        walk[depth++] = {.at = span.address, .form = form, .record = NO_RECORD, .stride = span.size, .next = 0, .count = span.length};
                        break;
                    }
                    case text_kind_t::interface:
                        right = _holds_table(program, shown.operand, at);
                        break;
                    case text_kind_t::function: // no value a host lends or gives
                    case text_kind_t::string:
                    case text_kind_t::vector:
                    case text_kind_t::handle:
                    case text_kind_t::array:
                    case text_kind_t::map:
                        break; // never marked
                    }
                    if (!right)
                    {
                        if (said != nullptr)
                        {
                            _say_wrong(program, walk, depth, shown, wrong, said);
                        }
                        return false;
                    }
                }
                while (depth > 0 && walk[depth - 1].next == walk[depth - 1].count)
                {
                    depth--;
                }
                if (depth == 0)
                {
                    return true;
                }
                _walked_t &top = walk[depth - 1];
                const text_form_t &whole = text_form(program, top.form);
                uint32_t part = top.next++;
                at = top.at + (top.record == NO_RECORD ? uint64_t{part} * top.stride : field_offset(verified, top.record, part));
                form = text_child(program, whole.first_child + (top.record == NO_RECORD ? 0 : part)).form;
            }
        }

        bool value_holds(const verified_program_t *verified, uint32_t form, const uint8_t *at)
        {
            return _walk(verified, form, const_cast<uint8_t *>(at), false);
        }

        void say_wrong_value(const verified_program_t *verified, uint32_t form, const uint8_t *at, core::clipped_t *said)
        {
            PYCO_SCRIPT_UNUSED(_walk(verified, form, const_cast<uint8_t *>(at), false, said));
        }

        bool settle_value(const verified_program_t *verified, uint32_t form, uint8_t *at)
        {
            // Found whole before a byte is written: a tag of no case would say nothing of what is past its payload.
            return _walk(verified, form, at, false) && _walk(verified, form, at, true);
        }
    } // namespace bytecode
} // namespace pyco_script
