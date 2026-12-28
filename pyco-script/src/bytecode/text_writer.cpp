// bytecode/text_writer.cpp - the library's writer of a value's text form (bytecode.h, plans/005-data 05 R25, R27): a
// verified program's text forms give the names and what a record can't tell, and the value is walked by its record's
// verified layout, scalars written by core's formatter. The VM's `string_call` row calls it.

#include "block.h"

namespace pyco_script
{
    namespace bytecode
    {
        // A string inside another value is written 64 KiB at a time, so the limit is checked with the text never more
        // than a piece past it (R26).
        constexpr uint32_t _QUOTED_PIECE = 1u << 16;

        // What an open value still writes: its children from `next` to `count`, separated by `, `, then its closing and
        // the `)` of each distinct type around it. A struct's children are its fields, `.name = ` before each; a
        // payload's are its fields, as a vector's are its components; an optional's `some(` holds its value alone.
        enum class _open_kind_t : uint8_t
        {
            structure,
            payload,
            some,
            elements, // an array's: `record` its element's size, `base` its first element (plans/005-data 06 R12)
            entries,  // a map's: `base` its block, `next` twice its next entry, plus 1 once that entry's key is written,
                      // `record` the entries written, `form` the map's (005/07)
        };

        struct _open_t
        {
            _open_kind_t kind;
            uint32_t form; // a struct's or a payload's form, or the optional's value's
            uint32_t record;
            const uint8_t *base; // its record's bytes, or the optional's value's
            uint32_t next;
            uint32_t count;
            uint32_t closings;
        };

        struct _writer_t
        {
            core::string_builder_t *out;
            const verified_program_t *verified;
            const program_t *program;
            uint64_t limit;
            bool too_long;
            // The open values, one a record's nesting level and one for the value written: a distinct type opens none.
            // The first RECORD_DEPTH_MAXIMUM + 1 are here; a value deeper, a type that holds an array of itself (06
            // R25), goes on in entries from the builder's allocator, a refusal ending the write `refused`.
            _open_t fixed[RECORD_DEPTH_MAXIMUM + 1];
            _open_t *open;
            uint32_t depth;
            uint32_t capacity;
        };

        static bool _fits(_writer_t *writer)
        {
            writer->too_long = writer->too_long || writer->out->bytes.count > writer->limit;
            return !writer->too_long;
        }

        static bool _write(_writer_t *writer, core::string_view_t text)
        {
            return core::append(writer->out, text) && _fits(writer);
        }

        static bool _write_closings(_writer_t *writer, uint32_t closings)
        {
            bool written = true;
            for (uint32_t closing = 0; closing < closings && written; closing++)
            {
                written = _write(writer, core::text(")"));
            }
            return written;
        }

        static bool _write_name(_writer_t *writer, uint32_t first, uint32_t length)
        {
            return _write(writer, text_name(writer->program, first, length));
        }

        // A scalar's bits as its field holds them, sign-extended for a signed type, as a register holds them.
        static uint64_t _scalar_at(type_t type, const uint8_t *at)
        {
            uint64_t bits = 0;
            switch (scalar_layout(type).size)
            {
            case 1:
            {
                uint8_t held = 0;
                memcpy(&held, at, 1);
                bits = type == type_t::int8 ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(held))) : held;
                break;
            }
            case 2:
            {
                uint16_t held = 0;
                memcpy(&held, at, 2);
                bits = type == type_t::int16 ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(held))) : held;
                break;
            }
            case 4:
            {
                uint32_t held = 0;
                memcpy(&held, at, 4);
                bits = type == type_t::int32 ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(held))) : held;
                break;
            }
            default:
                memcpy(&bits, at, 8);
                break;
            }
            return bits;
        }

        static bool _write_scalar(_writer_t *writer, type_t type, uint64_t bits, const core::format_specifier_t *specifier)
        {
            core::string_builder_t *out = writer->out;
            bool written = false;
            if (type == type_t::boolean)
            {
                written = core::append(out, bits != 0 ? core::text("true") : core::text("false"));
            }
            else if (type == type_t::float32)
            {
                written = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (type == type_t::float64)
            {
                written = core::append_float(out, core::float64_of(bits), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (is_signed(type))
            {
                written = core::append_integer(out, static_cast<int64_t>(bits), specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            else
            {
                written = core::append_unsigned(out, bits, specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            return written && _fits(writer);
        }

        // A string's word: its bytes, directly, or quoted a piece at a time inside another value.
        static bool _write_string(_writer_t *writer, uint64_t word, bool direct)
        {
            const string_header_t *header = reinterpret_cast<const string_header_t *>(static_cast<uintptr_t>(word));
            core::string_view_t text = {.data = header == nullptr ? nullptr : reinterpret_cast<const char *>(header + 1), .length = header == nullptr ? 0 : header->length};
            if (direct)
            {
                if (writer->out->bytes.count + uint64_t{text.length} > writer->limit)
                {
                    writer->too_long = true;
                    return false;
                }
                return core::append(writer->out, text);
            }
            bool written = _write(writer, core::text("\""));
            for (uint32_t at = 0; written && at < text.length; at += _QUOTED_PIECE)
            {
                uint32_t length = text.length - at < _QUOTED_PIECE ? text.length - at : _QUOTED_PIECE;
                written = core::append_escaped(writer->out, {.data = text.data + at, .length = length}) && _fits(writer);
            }
            return written && _write(writer, core::text("\""));
        }

        static bool _push(_writer_t *writer, const _open_t &open)
        {
            if (writer->depth == writer->capacity)
            {
                uint32_t capacity = writer->capacity * 2;
                auto *grown = static_cast<_open_t *>(core::allocate(writer->out->bytes.allocator, sizeof(_open_t) * capacity, alignof(_open_t)));
                if (grown == nullptr)
                {
                    return false;
                }
                memcpy(grown, writer->open, sizeof(_open_t) * writer->depth);
                if (writer->open != writer->fixed)
                {
                    core::free(writer->out->bytes.allocator, writer->open, sizeof(_open_t) * writer->capacity, alignof(_open_t));
                }
                writer->open = grown;
                writer->capacity = capacity;
            }
            writer->open[writer->depth++] = open;
            return true;
        }

        // Writes a value of `form`, or its opening, leaving it open for its children: `register_bits` for a scalar's
        // form at the top, else the bytes `at` hold. `direct` for the value written itself, which alone writes a string
        // as its bytes and takes the specifier.
        static bool _write_value(_writer_t *writer, uint32_t form_index, const uint8_t *at, uint64_t register_bits, bool top, const core::format_specifier_t *specifier)
        {
            const program_t *program = writer->program;
            bool direct = top;
            uint32_t closings = 0;
            for (;;)
            {
                const text_form_t &form = text_form(program, form_index);
                switch (form.kind)
                {
                case text_kind_t::distinct:
                    // Its conversion from its base: the base's form inside its name's parentheses (10).
                    if (!_write_name(writer, form.name_first, form.name_length) || !_write(writer, core::text("(")))
                    {
                        return false;
                    }
                    closings++;
                    direct = false;
                    specifier = nullptr;
                    form_index = form.operand;
                    continue;
                case text_kind_t::scalar:
                {
                    type_t type = static_cast<type_t>(form.operand);
                    uint64_t bits = top ? register_bits : _scalar_at(type, at);
                    return _write_scalar(writer, type, bits, direct ? specifier : nullptr) && _write_closings(writer, closings);
                }
                case text_kind_t::enumeration:
                {
                    type_t type = static_cast<type_t>(form.operand);
                    uint64_t bits = top ? register_bits : _scalar_at(type, at);
                    for (uint32_t index = 0; index < form.child_count; index++)
                    {
                        const text_child_t &child = text_child(program, form.first_child + index);
                        if ((uint64_t{child.value_high} << 32 | child.value_low) == bits)
                        {
                            return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text(".")) && _write_name(writer, child.name_first, child.name_length) &&
                                   _write_closings(writer, closings);
                        }
                    }
                    // A tag of no case (R25), which only bytecode made by hand holds: its integer.
                    return _write_scalar(writer, type, bits, nullptr) && _write_closings(writer, closings);
                }
                case text_kind_t::handle:
                {
                    // Its 64 bits, sixteen digits (20), whatever the specifier: its form takes none (`_check_format`).
                    const core::format_specifier_t digits = {.zero_pad = true, .has_width = true, .letter = core::specifier_letter_t::hexadecimal, .width = 16};
                    return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("(0x")) &&
                           _write_scalar(writer, type_t::uint64, top ? register_bits : _scalar_at(type_t::uint64, at), &digits) && _write(writer, core::text(")")) && _write_closings(writer, closings);
                }
                case text_kind_t::string:
                {
                    uint64_t word = 0;
                    memcpy(&word, top ? reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(register_bits)) : at, sizeof(word));
                    return _write_string(writer, word, direct) && _write_closings(writer, closings);
                }
                case text_kind_t::interface:
                case text_kind_t::function:
                    PYCO_SCRIPT_ASSERT(false, "no format reaches an interface's form (03-2), or a function's (04-3)");
                    return false;
                default:
                    break;
                }
                // A record's: at the reference's address at the top, else in its field.
                const uint8_t *base = top ? reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(register_bits)) : at;
                switch (form.kind)
                {
                case text_kind_t::structure:
                    if (!_write_name(writer, form.name_first, form.name_length))
                    {
                        return false;
                    }
                    if (form.child_count == 0)
                    {
                        return _write(writer, core::text(" {}")) && _write_closings(writer, closings);
                    }
                    return _write(writer, core::text(" { ")) &&
                           _push(writer, {.kind = _open_kind_t::structure, .form = form_index, .record = form.operand, .base = base, .next = 0, .count = form.child_count, .closings = closings});
                case text_kind_t::vector:
                    // `vec3(1.0, 2.0, 3.0)`: its name, then its components in order, each by its scalar's form (10,
                    // 005/08 Q11), as a payload's fields are written.
                    return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("(")) &&
                           _push(writer, {.kind = _open_kind_t::payload, .form = form_index, .record = form.operand, .base = base, .next = 0, .count = form.child_count, .closings = closings});
                case text_kind_t::cases:
                case text_kind_t::result:
                {
                    uint32_t tag = 0;
                    memcpy(&tag, base, sizeof(tag));
                    if (tag >= form.child_count)
                    {
                        // A tag of no case, which no verified write makes: its integer.
                        return _write_scalar(writer, type_t::uint32, tag, nullptr) && _write_closings(writer, closings);
                    }
                    const text_child_t &child = text_child(program, form.first_child + tag);
                    const text_form_t &payload = text_form(program, child.form);
                    bool opened = form.kind == text_kind_t::result
                                      ? _write(writer, tag == 0 ? core::text("ok(") : core::text("failed("))
                                      : _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text(".")) && _write_name(writer, child.name_first, child.name_length) &&
                                            (payload.child_count == 0 || _write(writer, core::text("(")));
                    if (!opened)
                    {
                        return false;
                    }
                    if (form.kind != text_kind_t::result && payload.child_count == 0)
                    {
                        return _write_closings(writer, closings);
                    }
                    const uint8_t *payload_base = base + field_offset(writer->verified, form.operand, tag);
                    return _push(writer, {.kind = _open_kind_t::payload, .form = child.form, .record = payload.operand, .base = payload_base, .next = 0, .count = payload.child_count, .closings = closings});
                }
                case text_kind_t::array:
                {
                    // `[a, b]`, each element by its form, a string quoted; the empty array with its type, `[]int{}`
                    // (10, plans/005-data 06 R12).
                    uint64_t word = 0;
                    memcpy(&word, base, sizeof(word));
                    const array_header_t *header = reinterpret_cast<const array_header_t *>(static_cast<uintptr_t>(word));
                    if (header == nullptr || header->length == 0)
                    {
                        return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("{}")) && _write_closings(writer, closings);
                    }
                    uint32_t element = record(program, form.operand).fields.data[0];
                    uint64_t stride = element < TYPE_COUNT ? scalar_layout(static_cast<type_t>(element)).size : record_layout(writer->verified, element - RECORD_BASE).size;
                    return _write(writer, core::text("[")) && _push(writer, {.kind = _open_kind_t::elements,
                                                                            .form = text_child(program, form.first_child).form,
                                                                            .record = static_cast<uint32_t>(stride),
                                                                            .base = header->elements,
                                                                            .next = 0,
                                                                            .count = header->length,
                                                                            .closings = closings});
                }
                case text_kind_t::map:
                {
                    // `[k: v, k2: v2]` in insertion order, each key and value by its form, a string quoted; the empty
                    // map with its type, `[string: int]{}` (10, plans/005-data 07).
                    uint64_t word = 0;
                    memcpy(&word, base, sizeof(word));
                    const map_header_t *header = reinterpret_cast<const map_header_t *>(static_cast<uintptr_t>(word));
                    if (header == nullptr || header->length == 0)
                    {
                        return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("{}")) && _write_closings(writer, closings);
                    }
                    return _write(writer, core::text("[")) &&
                           _push(writer, {.kind = _open_kind_t::entries, .form = form_index, .record = 0, .base = reinterpret_cast<const uint8_t *>(header), .next = 0, .count = header->used, .closings = closings});
                }
                case text_kind_t::fixed:
                {
                    // `[a, b]` as an array's, its elements in place; of length 0 its type, `[0]int{}` (005/06 R12).
                    record_t row = record(program, form.operand);
                    if (row.length == 0)
                    {
                        return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("{}")) && _write_closings(writer, closings);
                    }
                    uint32_t element = row.fields.data[0];
                    uint64_t stride = element < TYPE_COUNT ? scalar_layout(static_cast<type_t>(element)).size : record_layout(writer->verified, element - RECORD_BASE).size;
                    return _write(writer, core::text("[")) && _push(writer, {.kind = _open_kind_t::elements,
                                                                            .form = text_child(program, form.first_child).form,
                                                                            .record = static_cast<uint32_t>(stride),
                                                                            .base = base,
                                                                            .next = 0,
                                                                            .count = row.length,
                                                                            .closings = closings});
                }
                case text_kind_t::span:
                {
                    // As an array's, its elements where its storage holds them, each by the size its record gives;
                    // of length 0 an empty array's, `[]int{}` (005/07 R23, R26, R28).
                    span_slot_t span = {};
                    memcpy(&span, base, sizeof(span));
                    if (span.length == 0)
                    {
                        return _write_name(writer, form.name_first, form.name_length) && _write(writer, core::text("{}")) && _write_closings(writer, closings);
                    }
                    uint32_t element = record(program, form.operand).fields.data[0];
                    uint64_t stride = element < TYPE_COUNT ? scalar_layout(static_cast<type_t>(element)).size : record_layout(writer->verified, element - RECORD_BASE).size;
                    return _write(writer, core::text("[")) && _push(writer, {.kind = _open_kind_t::elements,
                                                                            .form = text_child(program, form.first_child).form,
                                                                            .record = static_cast<uint32_t>(stride),
                                                                            .base = span.address,
                                                                            .next = 0,
                                                                            .count = span.length,
                                                                            .closings = closings});
                }
                case text_kind_t::optional:
                {
                    if (base[presence_offset(writer->verified, form.operand)] == 0)
                    {
                        return _write(writer, core::text("none")) && _write_closings(writer, closings);
                    }
                    // Its value, its payload's one field, at the payload's offset 0 (plans/005-data 04 R5).
                    uint32_t payload = record(program, form.operand).fields.data[0] - RECORD_BASE;
                    uint32_t value_form = text_child(program, form.first_child).form;
                    const uint8_t *value = base + field_offset(writer->verified, payload, 0);
                    if (text_form(program, value_form).kind == text_kind_t::optional)
                    {
                        return _write(writer, core::text("some(")) && _push(writer, {.kind = _open_kind_t::some, .form = value_form, .record = 0, .base = value, .next = 0, .count = 1, .closings = closings});
                    }
                    // Its value's text form, inside the optional: a string quoted.
                    form_index = value_form;
                    at = value;
                    top = false;
                    direct = false;
                    specifier = nullptr;
                    continue;
                }
                default:
                    PYCO_SCRIPT_ASSERT(false, "a value's form, which the verifier holds to its record");
                    return false;
                }
            }
        }

        text_written_t append_text(core::string_builder_t *out, const verified_program_t *verified, uint32_t format, uint64_t value, uint64_t limit)
        {
            const program_t *program = bytecode::program(verified);
            const text_format_t &held = text_format_at(program, format);
            core::format_specifier_t specifier = text_specifier(held);
            uint32_t count_before = out->bytes.count;
            _writer_t writer = {.out = out, .verified = verified, .program = program, .limit = limit, .too_long = false, .fixed = {}, .open = nullptr, .depth = 0, .capacity = RECORD_DEPTH_MAXIMUM + 1};
            writer.open = writer.fixed;
            bool written = _write_value(&writer, held.form, nullptr, value, true, &specifier);
            while (written && writer.depth > 0)
            {
                _open_t &top = writer.open[writer.depth - 1];
                if (top.kind == _open_kind_t::entries)
                {
                    // A map's next live entry: its key, then `: ` and its value; dead entries passed (005/07). `top`
                    // may be overwritten by a push: nothing reads it past the write.
                    const map_header_t *header = reinterpret_cast<const map_header_t *>(top.base);
                    const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
                    uint32_t position = top.next / 2;
                    const text_form_t &form = text_form(program, top.form);
                    if (top.next % 2 == 1)
                    {
                        top.next = 2 * (position + 1);
                        const uint8_t *at = entries + uint64_t{position} * header->entry_bytes + header->value_offset;
                        written = _write(&writer, core::text(": ")) && _write_value(&writer, text_child(program, form.first_child + 1).form, at, 0, false, nullptr);
                        continue;
                    }
                    uint64_t stored = MAP_DEAD;
                    while (position < top.count && (memcpy(&stored, entries + uint64_t{position} * header->entry_bytes, sizeof(stored)), stored == MAP_DEAD))
                    {
                        position++;
                    }
                    if (position == top.count)
                    {
                        uint32_t closings = top.closings;
                        written = _write(&writer, core::text("]")) && _write_closings(&writer, closings);
                        writer.depth--;
                        continue;
                    }
                    written = top.record == 0 || _write(&writer, core::text(", "));
                    top.record++;
                    top.next = 2 * position + 1;
                    const uint8_t *at = entries + uint64_t{position} * header->entry_bytes + MAP_KEY_OFFSET;
                    written = written && _write_value(&writer, text_child(program, form.first_child).form, at, 0, false, nullptr);
                    continue;
                }
                if (top.next == top.count)
                {
                    uint32_t closings = top.closings;
                    written = _write(&writer, top.kind == _open_kind_t::structure ? core::text(" }") : top.kind == _open_kind_t::elements ? core::text("]") : core::text(")")) && _write_closings(&writer, closings);
                    writer.depth--;
                    continue;
                }
                uint32_t index = top.next++;
                written = index == 0 || _write(&writer, core::text(", "));
                if (top.kind == _open_kind_t::elements)
                {
                    // `top` may be overwritten by a push: nothing reads it past here.
                    uint32_t form = top.form;
                    const uint8_t *at = top.base + uint64_t{index} * top.record;
                    written = written && _write_value(&writer, form, at, 0, false, nullptr);
                    continue;
                }
                if (top.kind == _open_kind_t::some)
                {
                    // `top` may be overwritten by a push: nothing reads it past here.
                    uint32_t form = top.form;
                    const uint8_t *at = top.base;
                    written = written && _write_value(&writer, form, at, 0, false, nullptr);
                    continue;
                }
                const text_form_t &form = text_form(program, top.form);
                const text_child_t &child = text_child(program, form.first_child + index);
                if (top.kind == _open_kind_t::structure)
                {
                    written = written && _write(&writer, core::text(".")) && _write_name(&writer, child.name_first, child.name_length) && _write(&writer, core::text(" = "));
                }
                const uint8_t *at = top.base + field_offset(verified, top.record, index);
                written = written && _write_value(&writer, child.form, at, 0, false, nullptr);
            }
            if (writer.open != writer.fixed)
            {
                core::free(out->bytes.allocator, writer.open, sizeof(_open_t) * writer.capacity, alignof(_open_t));
            }
            if (written)
            {
                return text_written_t::written;
            }
            out->bytes.count = count_before; // as it was
            return writer.too_long ? text_written_t::too_long : text_written_t::refused;
        }
    } // namespace bytecode
} // namespace pyco_script
