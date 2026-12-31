// ir/forwarding.cpp - 008/02's second pass (plans/008-speed 02 F, S4): a copy goes where what it copies can be read
// where it stands, or made where it goes. It asks by each making of a slot of the function's own: from a row that
// writes the slot whole to the next that does, or the block's end where no other block has the slot.
//
// - **Read where it stands.** Every row that reads what a copy made reads the copy's source instead, where nothing
//   ends that source before the last of them (M1): no write that it may meet, and nothing that its element's reference
//   may not live over (R43), a call among them where the caller lent it and the reference writes (S13).
// - **Made where it goes.** What one row makes and a copy alone takes away is made in the copy's place from the start,
//   with every row between that reads or changes it, where nothing else touches that place. A place that the caller
//   lent isn't a call's to write, and is written in parts only where nothing between may trap, so a trap finds it as
//   the program left it (M3). A budget that ends the run between two parts leaves a value of its type there, which is
//   what 20 promises.
// - **A row that writes what it reads** may do so only where it reads all its operands first, and writes the operand's
//   very place, whole (M6, S9): `s = s + x`, and never one that lies in the other.
// - **A case's payload read where its enum stands** (plans/008-speed 02 S15, S16): an `unpack_case` whose slot has no
//   other maker and no reader past the block becomes that slot's binding in the enum, where nothing ends the enum's
//   place before the last of them, by the same question. A case or a payload that its row has no room for is unpacked.
// - **A case made of its one scalar** where nothing touches the enum between: the payload's slot goes, and the scalar's
//   store makes the case.
// - **What nothing reads isn't made,** where making it can't trap, and nothing is copied onto itself.
//
// A block is walked twice for the first and once for the rest. A walk holds at most `_HELD` copies at once, so a row
// asks no more than that many questions, and the pass costs the function's rows.

#include "rewrite.h"

namespace pyco_script
{
    namespace ir
    {
        constexpr uint32_t _HELD = 64;

        // How deep in its slot a copy's place may lie, so an access moved from slot to slot gets a path no longer than
        // this one longer.
        constexpr uint32_t _STEPS = 8;

        // What the walk back from a block's end has seen of a slot since the row, further down, that writes it whole.
        struct _version_t
        {
            uint32_t first;  // its access nearest to the walk, the others by `next`; UINT32_MAX for none
            uint32_t nearest; // the row of that one
            uint32_t last;   // the row of its last one
            uint32_t walked; // the walk this is of, two for each block
            bool changes;    // one writes a part of it, or passes it to be written
            bool lends;      // one binds in it, spans or captures it
            bool ended;      // a row further down in the block writes the slot whole
        };

        // A copy that may go: its row, and the place it reads or writes.
        struct _held_t
        {
            uint32_t copy;
            uint32_t slot; // the slot it makes, or takes away
            uint32_t last; // the last row that reads what it made
            access_t place;
        };

        struct _forwarding_t
        {
            const program_t *program;
            const function_t *function;
            _rewrite_t *rewrite;
            _bound_t bound;
            core::array_t<uint8_t> open;       // each slot: a span or a function value refers to it or is made in it
            core::array_t<uint32_t> makers;    // each slot: how many rows write it whole
            core::array_t<uint32_t> home;      // each slot: one past the one block with its accesses, or UINT32_MAX for more
            core::array_t<_version_t> versions; // each slot's
            core::array_t<uint32_t> next;      // each access: the next one down of its slot's version
            core::array_t<uint32_t> reads;     // each copy that may be read past: its version's first access
            core::array_t<uint32_t> last;      // each such copy: its version's last row, or UINT32_MAX for any other row
            uint32_t walk;
            _held_t held[_HELD];
            uint32_t held_count;
            uint32_t traps; // the walk back's last row that may trap, or UINT32_MAX for none in the block yet
            bool refused;
        };

        static void _destroy(_forwarding_t *pass)
        {
            _destroy(&pass->bound);
            core::destroy(&pass->open);
            core::destroy(&pass->makers);
            core::destroy(&pass->home);
            core::destroy(&pass->versions);
            core::destroy(&pass->next);
            core::destroy(&pass->reads);
            core::destroy(&pass->last);
        }

        static access_t _place(const _forwarding_t *pass, uint32_t access)
        {
            return _place_of(pass->function, pass->rewrite, access);
        }

        // Whether a place is in memory that only this function's own rows reach.
        static bool _is_own(const _forwarding_t *pass, uint32_t slot)
        {
            const uint32_t root = pass->bound.root.data[slot];
            const slot_kind_t kind = pass->function->slots.data[root].kind;
            return (kind == slot_kind_t::local || kind == slot_kind_t::temporary) && pass->open.data[root] == 0;
        }

        // Whether a slot is one whose makings are told apart: the function's own, and no element's.
        static bool _is_made(const _forwarding_t *pass, uint32_t slot)
        {
            return pass->bound.root.data[slot] == slot && _is_own(pass, slot);
        }

        // Whether a row may run what this function doesn't see: another function, or a store through a span.
        static bool _is_away(form_t form)
        {
            return is_call(form) || form == form_t::span_call;
        }

        // Whether a row may end the function: one whose operation may trap, but for an element of a fixed array at a
        // constant index inside it.
        static bool _may_trap(const _forwarding_t *pass, const instruction_t &row)
        {
            const operation_info_t &info = operation_info(row.opcode);
            if (info.form != form_t::fixed_load && info.form != form_t::fixed_store && info.form != form_t::fixed_record_store)
            {
                return info.traps != 0;
            }
            const value_row_t &index = pass->function->values.data[pass->function->operands.data[row.first_operand]._value];
            uint32_t leaf = 0;
            const type_t fixed = access_type(pass->program, pass->function, pass->function->accesses.data[row.first_access], &leaf);
            return index.kind != value_kind_t::constant || index.bits >= structure(pass->program, fixed).length;
        }

        static bool _is_whole(const _forwarding_t *pass, const instruction_t &row, uint32_t index)
        {
            const bool whole = writes_slot_whole(pass->program, pass->function, row, index);
            PYCO_SCRIPT_ASSERT(!whole || (touch_of(pass->program, pass->function, row, index) != touch_t::reads && touch_of(pass->program, pass->function, row, index) != touch_t::copies), "a row that only reads a place writes it whole");
            return whole;
        }

        // Whether a row may write `written` where it reads `read`: one it leaves alone, or the very place it writes, of
        // a row that reads all its operands first (M6, S9).
        static bool _may_share(const _forwarding_t *pass, const instruction_t &row, const access_t &written, const access_t &read)
        {
            return _bears(&pass->bound, written, read) == bears_t::nothing || (operation_info(row.opcode).destination == destination_t::shared && _is_place(&pass->bound, written, read));
        }

        static _version_t *_version(_forwarding_t *pass, uint32_t slot)
        {
            _version_t *version = &pass->versions.data[slot];
            if (version->walked != pass->walk)
            {
                *version = {.first = UINT32_MAX, .nearest = UINT32_MAX, .last = UINT32_MAX, .walked = pass->walk, .changes = false, .lends = false, .ended = false};
            }
            return version;
        }

        static void _next_version(_version_t *version)
        {
            *version = {.first = UINT32_MAX, .nearest = UINT32_MAX, .last = UINT32_MAX, .walked = version->walked, .changes = false, .lends = false, .ended = true};
        }

        // An access that is no whole write joins its slot's version.
        static void _join(_forwarding_t *pass, _version_t *version, uint32_t instruction, uint32_t access, touch_t touch)
        {
            pass->next.data[access] = version->first;
            version->first = access;
            version->nearest = instruction;
            version->last = version->last == UINT32_MAX ? instruction : version->last;
            version->changes = version->changes || touch == touch_t::writes || touch == touch_t::refers_mutable;
            version->lends = version->lends || touch == touch_t::binds || touch == touch_t::binds_mutable;
        }

        // Whether nothing past the block reads what the version holds.
        static bool _stays(const _forwarding_t *pass, const _version_t &version, uint32_t slot, uint32_t block)
        {
            return version.ended || pass->home.data[slot] == block + 1;
        }

        // The place that `inner` names in what stands at `place`.
        static access_t _within(_forwarding_t *pass, const access_t &place, const access_t &inner)
        {
            const uint32_t first = pass->rewrite->steps.count;
            const uint32_t count = place.index_count + inner.index_count;
            bool kept = !pass->refused && core::reserve_grown(&pass->rewrite->steps, first + count);
            for (uint32_t step = 0; step < count && kept; step++)
            {
                const uint32_t from = step < place.index_count ? place.first_index + step : inner.first_index + step - place.index_count;
                const uint32_t field = pass->rewrite->steps.data[from];
                kept = core::push(&pass->rewrite->steps, field);
            }
            pass->refused = !kept;
            // Refused, the pass ends with its block and nothing that it found is taken: until then the slot whole,
            // since a place's steps are read wherever two are compared (AQ827).
            return {.slot = place.slot, .first_index = kept ? first : 0, .index_count = kept ? count : 0};
        }

        // Every access of a version names its place in `place` from now on. The last of them.
        static uint32_t _move(_forwarding_t *pass, uint32_t first, const access_t &place)
        {
            uint32_t last = UINT32_MAX;
            for (uint32_t access = first; access != UINT32_MAX; access = pass->next.data[access])
            {
                pass->rewrite->places.data[access] = _within(pass, place, _place(pass, access));
                last = access;
            }
            return last;
        }

        static uint32_t _held_of(const _forwarding_t *pass, uint32_t slot)
        {
            uint32_t found = UINT32_MAX;
            for (uint32_t index = 0; index < pass->held_count && found == UINT32_MAX; index++)
            {
                found = pass->held[index].slot == slot ? index : UINT32_MAX;
            }
            return found;
        }

        static void _let_go(_forwarding_t *pass, uint32_t index)
        {
            pass->held_count--;
            for (uint32_t at = index; at < pass->held_count; at++)
            {
                pass->held[at] = pass->held[at + 1];
            }
        }

        // The oldest goes where no more fit.
        static void _hold(_forwarding_t *pass, const _held_t &held)
        {
            if (pass->held_count == _HELD)
            {
                _let_go(pass, 0);
            }
            pass->held[pass->held_count++] = held;
        }

        // ---- read where it stands -----------------------------------------------------------------------------------

        // Whether a payload unpacked may be read in its enum's place instead: its slot has this maker alone, and the
        // row has room for the case and the payload.
        static bool _may_stand(const _forwarding_t *pass, const instruction_t &row, uint32_t slot, uint32_t block)
        {
            return row.immediate < CASES_IN_PLACE && structure(pass->program, pass->function->slots.data[slot].type).bytes <= PAYLOAD_IN_PLACE && pass->makers.data[slot] == 1 && pass->home.data[slot] == block + 1;
        }

        // Which of a block's copies make a slot that rows of the block alone read, and which those are.
        static void _find_readers(_forwarding_t *pass, uint32_t block)
        {
            const function_t *function = pass->function;
            const block_t &row = function->blocks.data[block];
            for (uint32_t instruction = row.first_instruction + row.instruction_count; instruction > row.first_instruction; instruction--)
            {
                const instruction_t &held = function->instructions.data[instruction - 1];
                for (uint32_t index = 0; index < held.access_count; index++)
                {
                    const uint32_t slot = _place(pass, held.first_access + index).slot;
                    if (!_is_whole(pass, held, index) || !_is_made(pass, slot))
                    {
                        continue;
                    }
                    _version_t *version = _version(pass, slot);
                    if ((held.opcode == opcode_t::copy || (held.opcode == opcode_t::unpack_case && _may_stand(pass, held, slot, block))) && !version->changes && !version->lends && _stays(pass, *version, slot, block))
                    {
                        pass->reads.data[instruction - 1] = version->first;
                        pass->last.data[instruction - 1] = version->last;
                    }
                    _next_version(version);
                }
                for (uint32_t index = held.access_count; index > 0; index--)
                {
                    const uint32_t access = held.first_access + index - 1;
                    const uint32_t slot = _place(pass, access).slot;
                    if (!_is_whole(pass, held, index - 1) && _is_made(pass, slot))
                    {
                        _join(pass, _version(pass, slot), instruction - 1, access, touch_of(pass->program, function, held, index - 1));
                    }
                }
            }
        }

        // Whether `row` leaves the place a copy was read from as it is.
        static bool _leaves(const _forwarding_t *pass, const instruction_t &row, const access_t &place)
        {
            // A call writes what the caller lent by its arguments alone, and may copy it, so it is read past one, but
            // not by a reference that writes (S13).
            const form_t form = operation_info(row.opcode).form;
            bool leaves = !_is_away(form) || _is_own(pass, place.slot) || (is_call(form) && pass->open.data[pass->bound.root.data[place.slot]] == 0 && !_is_through_writing(&pass->bound, place));
            // An element that a row binds is none that the copy's source, read before, lies in.
            for (uint32_t index = form == form_t::element_reference ? 1 : 0; index < row.access_count && leaves; index++)
            {
                leaves = !_ends(&pass->bound, touch_of(pass->program, pass->function, row, index), _place(pass, row.first_access + index), place);
            }
            return leaves;
        }

        // Whether the last row that reads what a copy made may read the copy's source: it leaves that as it is, or its
        // destination is in it and is what it reads there.
        static bool _may_read(_forwarding_t *pass, const instruction_t &row, const _held_t &copy)
        {
            if (_leaves(pass, row, copy.place))
            {
                return true;
            }
            const access_t written = _place(pass, row.first_access);
            bool may = operation_info(row.opcode).destination == destination_t::shared && touch_of(pass->program, pass->function, row, 0) == touch_t::writes;
            for (uint32_t index = 1; index < row.access_count && may; index++)
            {
                const access_t read = _place(pass, row.first_access + index);
                may = !_ends(&pass->bound, touch_of(pass->program, pass->function, row, index), read, copy.place) && (read.slot != copy.slot || _may_share(pass, row, written, _within(pass, copy.place, read)));
            }
            return may;
        }

        static void _read_in_place(_forwarding_t *pass, uint32_t block)
        {
            const function_t *function = pass->function;
            const block_t &row = function->blocks.data[block];
            pass->held_count = 0;
            for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
            {
                const instruction_t &held = function->instructions.data[instruction];
                for (uint32_t index = pass->held_count; index > 0; index--)
                {
                    const _held_t copy = pass->held[index - 1];
                    // A payload's binding pins its enum until the last of its readers, that one too.
                    const bool stands = function->instructions.data[copy.copy].opcode == opcode_t::unpack_case;
                    const bool leaves = copy.last == instruction && !stands ? _may_read(pass, held, copy) : _leaves(pass, held, copy.place);
                    if (leaves && copy.last == instruction && stands)
                    {
                        const uint32_t place = function->instructions.data[copy.copy].first_access + 1;
                        pass->rewrite->turned.data[copy.copy].opcode = opcode_t::case_reference;
                        pass->rewrite->elements.data[copy.slot] = 1;
                        pass->rewrite->places.data[place] = copy.place;
                        pass->bound.binding.data[copy.slot] = copy.copy;
                        pass->bound.root.data[copy.slot] = pass->bound.root.data[copy.place.slot];
                    }
                    else if (leaves && copy.last == instruction)
                    {
                        _move(pass, pass->reads.data[copy.copy], copy.place);
                        pass->rewrite->removed.data[copy.copy] = 1;
                    }
                    if (!leaves || copy.last == instruction)
                    {
                        _let_go(pass, index - 1);
                    }
                }
                if (pass->last.data[instruction] == UINT32_MAX)
                {
                    continue;
                }
                // A source that a copy made is where that one's stands. One in a payload that may be bound stays there,
                // and the payload's readers reach as far as its copy's.
                const uint32_t slot = _place(pass, held.first_access).slot;
                access_t source = _place(pass, held.first_access + 1);
                const uint32_t made = _held_of(pass, source.slot);
                const bool bound = made != UINT32_MAX && function->instructions.data[pass->held[made].copy].opcode == opcode_t::unpack_case;
                source = made != UINT32_MAX && !bound ? _within(pass, pass->held[made].place, source) : source;
                if (source.slot != slot && source.index_count <= _STEPS)
                {
                    if (bound && pass->held[made].last < pass->last.data[instruction])
                    {
                        pass->held[made].last = pass->last.data[instruction];
                    }
                    _hold(pass, {.copy = instruction, .slot = slot, .last = pass->last.data[instruction], .place = source});
                }
            }
        }

        // ---- made where it goes -------------------------------------------------------------------------------------

        // Whether a row leaves alone the place that a copy further down writes: it neither reads nor writes it. What
        // only asks where an element stands, or how many there are, may be asked before one is written or after.
        static bool _passes(const _forwarding_t *pass, const instruction_t &row, uint32_t slot, const access_t &place)
        {
            const form_t form = operation_info(row.opcode).form;
            bool passes = !_is_away(form) || _is_own(pass, place.slot);
            for (uint32_t index = 0; index < row.access_count && passes; index++)
            {
                const access_t touched = _place(pass, row.first_access + index);
                if (form == form_t::element_reference && index == 0)
                {
                    passes = !_lies_in(&pass->bound, place, touched.slot);
                    continue;
                }
                const bears_t bears = touched.slot == slot ? bears_t::nothing : _bears(&pass->bound, touched, place);
                const bool asks = row.opcode == opcode_t::element_reference || form == form_t::array_measure || form == form_t::map_measure;
                passes = bears == bears_t::nothing || (bears == bears_t::leads && asks);
            }
            return passes;
        }

        // Whether the row that writes a slot whole at `index` may write `place` in its stead.
        static bool _may_make(const _forwarding_t *pass, const instruction_t &row, uint32_t index, const access_t &place)
        {
            const form_t form = operation_info(row.opcode).form;
            // A call gives its struct a whole slot of the function's own.
            bool may = form != form_t::function_make && form != form_t::span_call && (!is_call(form) || (_is_made(pass, place.slot) && place.index_count == 0));
            for (uint32_t other = 0; other < row.access_count && may; other++)
            {
                may = other == index || _may_share(pass, row, place, _place(pass, row.first_access + other));
            }
            return may;
        }

        // Whether a row that writes a slot whole does nothing else: it can't trap, gives no value and changes no other
        // place.
        static bool _makes_alone(const _forwarding_t *pass, const instruction_t &row)
        {
            bool alone = operation_info(row.opcode).traps == 0 && row.result_count == 0 && !_is_away(operation_info(row.opcode).form);
            for (uint32_t index = 1; index < row.access_count && alone; index++)
            {
                const touch_t touch = touch_of(pass->program, pass->function, row, index);
                alone = touch == touch_t::reads || touch == touch_t::copies;
            }
            return alone;
        }

        // A row that writes `slot` whole ends what is held to be made in a part of it, wherever that slot goes.
        static void _end_parts(_forwarding_t *pass, uint32_t slot)
        {
            for (uint32_t index = pass->held_count; index > 0; index--)
            {
                if (pass->held[index - 1].place.slot == slot)
                {
                    _let_go(pass, index - 1);
                }
            }
        }

        // Whether `make_case` makes a case of one scalar, in the enum's place `to`.
        static bool _is_of_scalar(const _forwarding_t *pass, const instruction_t &row)
        {
            uint32_t leaf = 0;
            return row.opcode == opcode_t::make_case && !same(scalar_payload(pass->program, access_type(pass->program, pass->function, pass->function->accesses.data[row.first_access], &leaf), row.immediate), TYPE_NONE);
        }

        // The payload that `row` zeroes, which one store fills and a `make_case` takes away: the store makes the case
        // in the enum's place, and the other two go. Nothing between them touches that place.
        static bool _make_of_scalar(_forwarding_t *pass, const instruction_t &row, const _version_t &version, const _held_t &made)
        {
            const uint32_t taken = pass->function->instructions.data[made.copy].first_access + 1;
            if (row.opcode != opcode_t::zero || version.first == UINT32_MAX || pass->next.data[version.first] != taken || pass->next.data[taken] != UINT32_MAX || pass->function->instructions.data[version.nearest].opcode != opcode_t::store)
            {
                return false;
            }
            pass->rewrite->turned.data[version.nearest] = {.opcode = opcode_t::make_case_of, .immediate = pass->function->instructions.data[made.copy].immediate};
            pass->rewrite->places.data[version.first] = made.place;
            pass->rewrite->removed.data[made.copy] = 1;
            if (_is_made(pass, made.place.slot))
            {
                _version_t *joined = _version(pass, made.place.slot);
                pass->next.data[version.first] = joined->first;
                joined->first = version.first;
                joined->nearest = version.nearest;
            }
            return true;
        }

        static void _make_in_place(_forwarding_t *pass, uint32_t block)
        {
            const function_t *function = pass->function;
            const block_t &row = function->blocks.data[block];
            pass->held_count = 0;
            pass->traps = UINT32_MAX;
            for (uint32_t instruction = row.first_instruction + row.instruction_count; instruction > row.first_instruction; instruction--)
            {
                const instruction_t &made = function->instructions.data[instruction - 1];
                uint8_t *removed = &pass->rewrite->removed.data[instruction - 1];
                *removed = *removed != 0 || (made.opcode == opcode_t::copy && _is_place(&pass->bound, _place(pass, made.first_access), _place(pass, made.first_access + 1))) ? 1 : 0;
                if (*removed != 0)
                {
                    continue;
                }
                for (uint32_t index = 0; index < made.access_count; index++)
                {
                    const uint32_t access = made.first_access + index;
                    const uint32_t slot = _place(pass, access).slot;
                    if (!_is_whole(pass, made, index) || !_is_made(pass, slot))
                    {
                        continue;
                    }
                    _version_t *version = _version(pass, slot);
                    const uint32_t found = _held_of(pass, slot);
                    if (found != UINT32_MAX)
                    {
                        const _held_t copy = pass->held[found];
                        if (_is_of_scalar(pass, function->instructions.data[copy.copy]))
                        {
                            pass->rewrite->removed.data[instruction - 1] = _make_of_scalar(pass, made, *version, copy) ? 1 : 0;
                            _let_go(pass, found);
                            _next_version(version);
                            continue;
                        }
                        const bool whole = !version->changes || _is_own(pass, copy.place.slot) || pass->traps > copy.copy;
                        if (whole && _may_make(pass, made, index, copy.place))
                        {
                            pass->next.data[access] = version->first;
                            const uint32_t last = _move(pass, access, copy.place);
                            pass->rewrite->removed.data[copy.copy] = 1;
                            // They are that slot's from now on, where its makings are told apart.
                            if (_is_made(pass, copy.place.slot))
                            {
                                _version_t *joined = _version(pass, copy.place.slot);
                                pass->next.data[last] = joined->first;
                                joined->first = access;
                                joined->nearest = instruction - 1;
                            }
                        }
                        _let_go(pass, found);
                        _end_parts(pass, slot);
                    }
                    else if (version->first == UINT32_MAX && _stays(pass, *version, slot, block) && _makes_alone(pass, made))
                    {
                        pass->rewrite->removed.data[instruction - 1] = 1;
                    }
                    _next_version(version);
                }
                if (pass->rewrite->removed.data[instruction - 1] != 0)
                {
                    continue;
                }
                // What makes a place traps before it writes there, so it is asked of the rows below it alone.
                pass->traps = _may_trap(pass, made) ? instruction - 1 : pass->traps;
                for (uint32_t index = pass->held_count; index > 0; index--)
                {
                    if (!_passes(pass, made, pass->held[index - 1].slot, pass->held[index - 1].place))
                    {
                        _let_go(pass, index - 1);
                    }
                }
                for (uint32_t index = made.access_count; index > 0; index--)
                {
                    const uint32_t access = made.first_access + index - 1;
                    const access_t place = _place(pass, access);
                    if (_is_whole(pass, made, index - 1) || !_is_made(pass, place.slot))
                    {
                        continue;
                    }
                    _version_t *version = _version(pass, place.slot);
                    const access_t to = _place(pass, made.first_access);
                    if ((made.opcode == opcode_t::copy || _is_of_scalar(pass, made)) && index == 2 && place.index_count == 0 && version->first == UINT32_MAX && _stays(pass, *version, place.slot, block) && to.slot != place.slot && to.index_count <= _STEPS)
                    {
                        _hold(pass, {.copy = instruction - 1, .slot = place.slot, .last = instruction - 1, .place = to});
                    }
                    const touch_t touch = touch_of(pass->program, function, made, index - 1);
                    _join(pass, version, instruction - 1, access, touch);
                    const uint32_t found = _held_of(pass, place.slot);
                    if (found != UINT32_MAX && version->lends)
                    {
                        _let_go(pass, found);
                    }
                }
            }
        }

        // ---- the pass -----------------------------------------------------------------------------------------------

        static bool _read_slots(_forwarding_t *pass)
        {
            const function_t *function = pass->function;
            bool kept = _read_bound(function, &pass->bound) && _fill(&pass->open, function->slots.count, uint8_t{0}) && _fill(&pass->home, function->slots.count, 0u) && _fill(&pass->makers, function->slots.count, 0u) &&
                        _fill(&pass->versions, function->slots.count, _version_t{.first = UINT32_MAX, .nearest = UINT32_MAX, .last = UINT32_MAX, .walked = UINT32_MAX, .changes = false, .lends = false, .ended = false}) &&
                        _fill(&pass->next, function->accesses.count, UINT32_MAX) && _fill(&pass->reads, function->instructions.count, UINT32_MAX) && _fill(&pass->last, function->instructions.count, UINT32_MAX) &&
                        core::resize(&pass->rewrite->places, function->accesses.count) && core::resize(&pass->rewrite->steps, function->path.count);
            for (uint32_t step = 0; step < function->path.count && kept; step++)
            {
                pass->rewrite->steps.data[step] = function->path.data[step];
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                const form_t form = operation_info(row.opcode).form;
                for (uint32_t access = row.first_access; access < row.first_access + row.access_count; access++)
                {
                    const uint32_t slot = function->accesses.data[access].slot;
                    pass->rewrite->places.data[access] = function->accesses.data[access];
                    pass->makers.data[slot] += _is_whole(pass, row, access - row.first_access) ? 1 : 0;
                    pass->home.data[slot] = pass->home.data[slot] == 0 || pass->home.data[slot] == row.block + 1 ? row.block + 1 : UINT32_MAX;
                    if (form == form_t::function_make || form == form_t::span_call)
                    {
                        pass->open.data[pass->bound.root.data[slot]] = 1;
                    }
                }
            }
            return kept;
        }

        bool _forwarding(const program_t *program, const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _forwarding_t pass = {
                .program = program,
                .function = function,
                .rewrite = rewrite,
                .bound = {.function = function, .rewrite = rewrite, .binding = {.allocator = allocator}, .root = {.allocator = allocator}},
                .open = {.allocator = allocator},
                .makers = {.allocator = allocator},
                .home = {.allocator = allocator},
                .versions = {.allocator = allocator},
                .next = {.allocator = allocator},
                .reads = {.allocator = allocator},
                .last = {.allocator = allocator},
                .walk = 0,
                .held = {},
                .held_count = 0,
                .traps = UINT32_MAX,
                .refused = false,
            };
            bool kept = _read_slots(&pass);
            for (uint32_t block = 0; block < function->blocks.count && kept; block++)
            {
                pass.walk = 2 * block;
                _find_readers(&pass, block);
                _read_in_place(&pass, block);
                pass.walk++;
                _make_in_place(&pass, block);
                kept = !pass.refused;
            }
            _destroy(&pass);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
