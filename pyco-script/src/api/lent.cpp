// api/lent.cpp - the memory that entries which still run were lent, and that a script lent to the host's function in
// progress (plans/007-boundary 03 T5, T6): what an entry started inside them may be lent, and what the host may write
// over or let go meanwhile (AQ726).

#include "api.h"

#include <string.h>

namespace pyco_script
{
    namespace api
    {
        bool is_span(const bytecode::verified_program_t *program, const bytecode::host_place_t &place)
        {
            return place.record != bytecode::NO_RECORD && bytecode::record(bytecode::program(program), place.record).kind == bytecode::record_kind_t::span;
        }

        range_t range_of(const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const void *address, uint64_t size)
        {
            if (!place.writes && place.mode == bytecode::parameter_mode_t::value)
            {
                return {};
            }
            const uint8_t *from = static_cast<const uint8_t *>(address);
            if (is_span(program, place))
            {
                bytecode::span_slot_t span = {};
                memcpy(&span, address, sizeof(span));
                from = span.address;
                size = uint64_t{span.length} * span.size;
            }
            return {.from = from, .to = from + size, .writes = place.writes, .stride = 0, .size = size};
        }

        range_t range_of_elements(const bytecode::host_place_t &place, const void *address, uint64_t size, uint32_t stride, uint32_t count)
        {
            const uint8_t *from = static_cast<const uint8_t *>(address);
            return count == 0 ? range_t{} : range_t{.from = from, .to = from + uint64_t{count - 1} * stride + size, .writes = place.writes, .stride = stride, .size = size};
        }

        bool overlaps(const range_t &one, const range_t &other)
        {
            bool meets = one.from != one.to && other.from != other.to && one.from < other.to && other.from < one.to;
            const uint64_t stride = one.stride != 0 ? one.stride : other.stride;
            if (!meets || stride == 0 || (one.stride != 0 && other.stride != 0 && one.stride != other.stride))
            {
                return meets;
            }
            // Where an element of the second begins after one of the first's, or after the one place, in every stride:
            // apart where it does so past the first's end, and ends before the next begins. Where the ranges meet, the
            // bytes that would meet are there.
            const uint64_t after = other.from >= one.from ? static_cast<uint64_t>(other.from - one.from) % stride : (stride - static_cast<uint64_t>(one.from - other.from) % stride) % stride;
            return after < one.size || after + other.size > stride;
        }

        // Whether `range` lies in a block that value `index`, an element of its span or a batch's element's, holds to
        // any depth: of one given by value too, whose blocks the entry's own copy shares.
        static bool _is_reached(const vm::context_t &machine, const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const vm::given_t &given, uint32_t index, const range_t &range)
        {
            return place.counted && vm::is_reached(&machine, program, vm::elements_given(program, place, given, index), range.from, range.to);
        }

        // What the script lent to the host's function in progress, at `place`, a record's: a scalar is never lent.
        static range_t _lent_on(const vm::context_t &machine, const bytecode::host_place_t &place, const uint8_t **address, uint64_t *size)
        {
            *address = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(vm::arguments_of(machine.host_call)[place.at]));
            *size = place.size;
            // By value too: the function has the script's own memory for it, to read.
            return is_span(machine.program, place) ? range_of(machine.program, place, *address, *size) : range_t{.from = *address, .to = *address + *size, .writes = place.writes, .stride = 0, .size = *size};
        }

        standing_t standing_of(const vm::context_t &machine, const range_t &range, bool reached)
        {
            const uint8_t *address = nullptr;
            uint64_t size = 0;
            const uint32_t parameters = machine.host_call != nullptr ? machine.host_call->callee->parameter_count : 0;
            for (uint32_t at = 0; at < parameters && range.from != range.to; at++)
            {
                const bytecode::host_place_t &place = machine.host_call->callee->places[at];
                if (place.record == bytecode::NO_RECORD)
                {
                    continue;
                }
                const range_t given = _lent_on(machine, place, &address, &size);
                if (overlaps(range, given))
                {
                    bool inside = given.from <= range.from && range.to <= given.to;
                    return {.how = !inside ? lent_t::past : range.writes && !given.writes ? lent_t::read : lent_t::on, .holder = {}, .writes = given.writes};
                }
            }
            for (uint32_t at = 0; at < parameters && reached; at++)
            {
                const bytecode::host_place_t &place = machine.host_call->callee->places[at];
                const bool written = place.writes && place.counted && _lent_on(machine, place, &address, &size).from != nullptr;
                const argument_t value = {.address = address, .size = static_cast<uint32_t>(size), .kind = argument_kind_t::value};
                if (written && _is_reached(machine, machine.program, place, {.values = &value, .spans = nullptr, .count = 1}, 0, range))
                {
                    return {.how = lent_t::on, .holder = {}, .writes = true};
                }
            }
            for (const vm::entry_t *entry = machine.entry; entry != nullptr && range.from != range.to; entry = entry->outer)
            {
                // Each entry's program stands in the record of the one it started, and the innermost's on the context.
                const bytecode::verified_program_t *program = machine.program;
                for (const vm::entry_t *inner = machine.entry; inner != entry; inner = inner->outer)
                {
                    program = inner->program;
                }
                for (uint32_t at = 0; entry->callee != nullptr && at < entry->callee->parameter_count + entry->callee->declared_count; at++)
                {
                    const bytecode::host_place_t &place = entry->callee->places[at];
                    const argument_t &value = entry->values[at];
                    const vm::given_t given = {.values = entry->values, .spans = entry->batch != nullptr ? entry->batch->spans : nullptr, .count = entry->batch != nullptr ? entry->batch->count : 1};
                    if (place.record == bytecode::NO_RECORD && !place.writes && given.spans == nullptr)
                    {
                        continue; // read as the entry began
                    }
                    const uint32_t stride = given.spans != nullptr ? given.spans[at].stride : 0;
                    const range_t held = stride != 0 ? range_of_elements(place, value.address, value.size, stride, given.count) : range_of(program, place, value.address, value.size);
                    if (((range.writes || held.writes) && overlaps(range, held)) || (reached && _is_reached(machine, program, place, given, at, range)))
                    {
                        return {.how = lent_t::held, .holder = bytecode::function(bytecode::program(program), entry->function).name, .writes = held.writes};
                    }
                }
            }
            return {.how = lent_t::none, .holder = {}, .writes = false};
        }
    } // namespace api
} // namespace pyco_script
