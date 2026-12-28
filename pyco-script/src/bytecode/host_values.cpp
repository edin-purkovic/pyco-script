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

        // The walk of both entries: `settling`, it also leaves every byte that no value holds zero, which is only ever
        // done to a value that was found whole.
        static bool _walk(const verified_program_t *verified, uint32_t form, uint8_t *at, bool settling)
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
                    switch (shown.kind)
                    {
                    case text_kind_t::scalar: // a bool's alone is checked
                        if (*at > 1)
                        {
                            return false;
                        }
                        break;
                    case text_kind_t::enumeration:
                        if (!_has_case(verified, shown, _bits_at(static_cast<type_t>(shown.operand), at)))
                        {
                            return false;
                        }
                        break;
                    case text_kind_t::distinct:
                        form = shown.operand;
                        continue;
                    case text_kind_t::optional:
                    {
                        uint32_t presence = presence_offset(verified, shown.operand);
                        if (at[presence] > 1)
                        {
                            return false;
                        }
                        if (at[presence] == 1)
                        {
                            // The value at the payload's one field, at its start (plans/005-data 04 R5).
                            form = text_child(program, shown.first_child).form;
                            continue;
                        }
                        if (settling)
                        {
                            memset(at, 0, presence); // an empty one's value is zero, which its equality reads (R5)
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
                            return false;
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
                    case text_kind_t::string:
                    case text_kind_t::vector:
                    case text_kind_t::handle:
                    case text_kind_t::array:
                    case text_kind_t::map:
                        break; // never marked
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

        bool settle_value(const verified_program_t *verified, uint32_t form, uint8_t *at)
        {
            // Found whole before a byte is written: a tag of no case would say nothing of what is past its payload.
            return _walk(verified, form, at, false) && _walk(verified, form, at, true);
        }
    } // namespace bytecode
} // namespace pyco_script
