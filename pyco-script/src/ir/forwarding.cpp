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
// - **An array's element read where it stands** (plans/008-speed 06 W15): the same of a struct loaded from an array or
//   a fixed array, whose slot becomes the element's binding, where nothing ends the array's place before the last of
//   its readers. One that a copy alone takes away is loaded where that copy puts it instead.
// - **A case made of its one scalar** where nothing touches the enum between: the payload's slot goes, and the scalar's
//   store makes the case.
// - **What nothing reads isn't made,** where making it can't trap, and nothing is copied onto itself.
// - **Made on the way that needs it** (plans/008-speed 03): what a row makes from nothing, empty or a constant, and
//   only blocks under one way of a branch touch, is made as that way begins, and costs the other ways nothing. So the
//   locals that a call taken into its caller has for its rare path are none of the caller's loop's.
//
// A block is walked twice for the first and once for the rest. A walk holds at most `_HELD` copies at once, and a row
// that moves looks at no more than that many blocks, so the pass costs the function's rows. The dominators are found
// only where a row may move.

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

        // The blocks with a slot's accesses, by where the dominators' tree enters them: the first, the next one and the
        // last. UINT32_MAX for none.
        struct _spread_t
        {
            uint32_t first;
            uint32_t second;
            uint32_t last;
        };

        // A copy that may go: its row, and the place it reads or writes.
        struct _held_t
        {
            uint32_t copy;
            uint32_t slot; // the slot it makes, or takes away
            uint32_t last; // the last row that reads what it made
            access_t place;
            bool rests; // it makes a whole slot, with which its block does nothing more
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
            core::array_t<uint32_t> last;      // each such copy: its version's last row, and once it is a binding the last that reads in it; UINT32_MAX for any other row
            core::array_t<uint32_t> waits;     // rows that make a slot from nothing, which their own blocks don't read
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
            core::destroy(&pass->waits);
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

        // Whether a row may run what this function doesn't see: another function, or a store through a span, an array's
        // method over a whole one (plans/008-speed 06 V7) among them.
        static bool _is_away(const _forwarding_t *pass, const instruction_t &row)
        {
            const form_t form = operation_info(row.opcode).form;
            bool away = is_call(form) || form == form_t::span_call;
            for (uint32_t index = 0; index < row.access_count && form == form_t::array_call && !away; index++)
            {
                const access_t &access = pass->function->accesses.data[row.first_access + index];
                away = access.index_count == 0 && is_span(pass->program, pass->function->slots.data[access.slot].type);
            }
            return away;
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

        // Every access of a version of `slot` names its place in `place` from now on, but for one that a binding has
        // named by where it stands already. The last of them.
        static uint32_t _move(_forwarding_t *pass, uint32_t first, uint32_t slot, const access_t &place)
        {
            uint32_t last = UINT32_MAX;
            for (uint32_t access = first; access != UINT32_MAX; access = pass->next.data[access])
            {
                const access_t named = _place(pass, access);
                pass->rewrite->places.data[access] = named.slot == slot ? _within(pass, place, named) : named;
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

        // The slot that a place in `slot` is in at last, through each binding that isn't made yet: where one of those
        // is not made after all, its slot is a copy that nothing writes.
        static uint32_t _root_of(const _forwarding_t *pass, uint32_t slot)
        {
            uint32_t at = slot;
            for (uint32_t held = _held_of(pass, at); held != UINT32_MAX; held = _held_of(pass, at))
            {
                at = pass->held[held].place.slot;
            }
            return pass->bound.root.data[at];
        }

        // Every binding that a place in `slot` lies in is read as far down as `last`.
        static void _read_until(_forwarding_t *pass, uint32_t slot, uint32_t last)
        {
            for (uint32_t at = slot; pass->bound.binding.data[at] != UINT32_MAX; at = _container(&pass->bound, at).slot)
            {
                uint32_t *known = &pass->last.data[pass->bound.binding.data[at]];
                *known = *known < last ? last : *known;
            }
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

        // Whether what a row takes out of a place may be read there instead, by a binding: its slot has this maker
        // alone, and it is a payload whose case and bytes the row has room for, or an array's struct.
        static bool _may_stand(const _forwarding_t *pass, const instruction_t &row, uint32_t slot, uint32_t block)
        {
            const type_t type = pass->function->slots.data[slot].type;
            const bool may = row.opcode == opcode_t::unpack_case ? row.immediate < CASES_IN_PLACE && structure(pass->program, type).bytes <= PAYLOAD_IN_PLACE :
                                                                   (row.opcode == opcode_t::array_load_record || row.opcode == opcode_t::fixed_load_record) && is_structure(type);
            return may && pass->makers.data[slot] == 1 && pass->home.data[slot] == block + 1;
        }

        // Whether one copy alone reads what a version holds, and takes it whole.
        static bool _is_taken_whole(const _forwarding_t *pass, const _version_t &version)
        {
            return version.first != UINT32_MAX && version.nearest == version.last && pass->function->instructions.data[version.last].opcode == opcode_t::copy && _place(pass, version.first).index_count == 0;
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
                    const bool stands = held.opcode != opcode_t::copy && _may_stand(pass, held, slot, block) && (held.opcode == opcode_t::unpack_case || !_is_taken_whole(pass, *version));
                    if ((held.opcode == opcode_t::copy || stands) && !version->changes && !version->lends && _stays(pass, *version, slot, block))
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
            bool leaves = !_is_away(pass, row) || _is_own(pass, place.slot) || (is_call(form) && pass->open.data[pass->bound.root.data[place.slot]] == 0 && !_is_through_writing(&pass->bound, place));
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
                    // A binding pins its enum or its array until the last of its readers, that one too.
                    const opcode_t opcode = function->instructions.data[copy.copy].opcode;
                    const bool stands = opcode != opcode_t::copy;
                    const bool leaves = copy.last == instruction && !stands ? _may_read(pass, held, copy) : _leaves(pass, held, copy.place);
                    if (leaves && copy.last == instruction && stands)
                    {
                        const uint32_t place = function->instructions.data[copy.copy].first_access + 1;
                        pass->rewrite->turned.data[copy.copy].opcode = opcode == opcode_t::unpack_case ? opcode_t::case_reference : opcode_t::element_reference;
                        pass->rewrite->elements.data[copy.slot] = 1;
                        pass->rewrite->places.data[place] = copy.place;
                        pass->last.data[copy.copy] = copy.last;
                        _read_until(pass, copy.place.slot, copy.last);
                        pass->bound.binding.data[copy.slot] = copy.copy;
                        pass->bound.root.data[copy.slot] = _root_of(pass, copy.place.slot);
                    }
                    else if (leaves && copy.last == instruction)
                    {
                        _move(pass, pass->reads.data[copy.copy], copy.slot, copy.place);
                        _read_until(pass, copy.place.slot, copy.last);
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
                // A source that a copy made is where that one's stands. One in a payload or an element that may be
                // bound stays there, and that one's readers reach as far as its copy's.
                const uint32_t slot = _place(pass, held.first_access).slot;
                access_t source = _place(pass, held.first_access + 1);
                const uint32_t made = _held_of(pass, source.slot);
                const bool bound = made != UINT32_MAX && function->instructions.data[pass->held[made].copy].opcode != opcode_t::copy;
                source = made != UINT32_MAX && !bound ? _within(pass, pass->held[made].place, source) : source;
                if (source.slot != slot && source.index_count <= _STEPS)
                {
                    if (bound && pass->held[made].last < pass->last.data[instruction])
                    {
                        pass->held[made].last = pass->last.data[instruction];
                    }
                    _hold(pass, {.copy = instruction, .slot = slot, .last = pass->last.data[instruction], .place = source, .rests = false});
                }
            }
        }

        // ---- made where it goes -------------------------------------------------------------------------------------

        // Whether a row leaves alone the place that a copy further down writes: it neither reads nor writes it. What
        // only asks where an element stands, or how many there are, may be asked before one is written or after.
        static bool _passes(const _forwarding_t *pass, const instruction_t &row, uint32_t slot, const access_t &place)
        {
            const form_t form = operation_info(row.opcode).form;
            bool passes = !_is_away(pass, row) || _is_own(pass, place.slot);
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
            bool alone = operation_info(row.opcode).traps == 0 && row.result_count == 0 && !_is_away(pass, row);
            for (uint32_t index = 1; index < row.access_count && alone; index++)
            {
                const touch_t touch = touch_of(pass->program, pass->function, row, index);
                alone = touch == touch_t::reads || touch == touch_t::copies;
            }
            return alone;
        }

        // A row that makes a slot from nothing, with which its own block does nothing more, waits for the whole
        // function to be seen.
        static void _wait(_forwarding_t *pass, uint32_t instruction)
        {
            const instruction_t &row = pass->function->instructions.data[instruction];
            if (row.access_count == 1 && row.operand_count == 0 && _makes_alone(pass, row))
            {
                pass->refused = pass->refused || !core::push(&pass->waits, instruction);
            }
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
                bool rests = false;
                for (uint32_t index = 0; index < made.access_count; index++)
                {
                    const uint32_t access = made.first_access + index;
                    const uint32_t slot = _place(pass, access).slot;
                    if (!_is_whole(pass, made, index) || !_is_made(pass, slot))
                    {
                        continue;
                    }
                    _version_t *version = _version(pass, slot);
                    rests = index == 0 && version->first == UINT32_MAX && !version->ended;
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
                            const uint32_t last = _move(pass, access, slot, copy.place);
                            pass->rewrite->removed.data[copy.copy] = 1;
                            // They are that slot's from now on, where its makings are told apart.
                            if (_is_made(pass, copy.place.slot))
                            {
                                _version_t *joined = _version(pass, copy.place.slot);
                                if (copy.rests && version->nearest == copy.copy)
                                {
                                    _wait(pass, instruction - 1);
                                }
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
                    else if (version->first == UINT32_MAX && !version->ended)
                    {
                        _wait(pass, instruction - 1);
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
                        _hold(pass, {.copy = instruction - 1, .slot = place.slot, .last = instruction - 1, .place = to, .rests = rests});
                    }
                    const uint32_t found = _held_of(pass, place.slot);
                    // A row that is a binding now lends the slot past the copy that takes it away, where it lasts so
                    // far.
                    const bool lent = found != UINT32_MAX && pass->rewrite->turned.data[instruction - 1].opcode != made.opcode && operation_info(pass->rewrite->turned.data[instruction - 1].opcode).form == form_t::element_reference &&
                                      pass->last.data[instruction - 1] > pass->held[found].copy;
                    _join(pass, version, instruction - 1, access, lent ? touch_t::binds : touch_of(pass->program, function, made, index - 1));
                    if (found != UINT32_MAX && version->lends)
                    {
                        _let_go(pass, found);
                    }
                }
            }
        }

        // ---- made on the way that needs it --------------------------------------------------------------------------

        static void _spread_to(_spread_t *spread, const _dominance_t *dominance, uint32_t block)
        {
            const uint32_t entered = dominance->entered.data[block];
            if (spread->first == UINT32_MAX || entered < dominance->entered.data[spread->first])
            {
                spread->second = spread->first;
                spread->first = block;
            }
            else if (block != spread->first && (spread->second == UINT32_MAX || entered < dominance->entered.data[spread->second]))
            {
                spread->second = block;
            }
            spread->last = spread->last == UINT32_MAX || entered > dominance->entered.data[spread->last] ? block : spread->last;
        }

        // The block that a row's slot is to be made in: the nearest that dominates the slot's every access outside the
        // row's own block and is in as many loops as that one, where that one dominates it and a way of a branch
        // between them may not be taken. NO_BLOCK for none. What the row's block does to the slot stands before the
        // row, by a whole write of its own.
        static uint32_t _needed_in(const _dominance_t *dominance, const _spread_t &spread, const uint32_t *ways, const uint32_t *loops, const function_t *function, uint32_t block)
        {
            if (spread.first != block || spread.second == UINT32_MAX)
            {
                return NO_BLOCK;
            }
            const uint32_t loop = loops[function->blocks.data[block].region];
            uint32_t needed = spread.second;
            for (uint32_t steps = 0; steps < _HELD && (!_dominates(dominance, needed, spread.last) || loops[function->blocks.data[needed].region] != loop); steps++)
            {
                needed = dominance->above.data[needed];
            }
            const bool may = _dominates(dominance, needed, spread.last) && loops[function->blocks.data[needed].region] == loop && _dominates(dominance, block, needed) && ways[needed] != ways[block];
            // A loop's body begins with its step, which stays its first row.
            return may && function->regions.data[loop].body != needed ? needed : NO_BLOCK;
        }

        // Every slot's other accesses are as the pass leaves them, which this one comes last for.
        static bool _make_where_needed(_forwarding_t *pass)
        {
            if (pass->waits.count == 0)
            {
                return true;
            }
            const function_t *function = pass->function;
            _rewrite_t *rewrite = pass->rewrite;
            const allocator_t *allocator = rewrite->becomes.allocator;
            const uint32_t blocks = function->blocks.count;
            _graph_t graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}};
            _dominance_t dominance = {.order = {.allocator = allocator}, .above = {.allocator = allocator}, .entered = {.allocator = allocator}, .left = {.allocator = allocator}};
            core::array_t<_spread_t> spreads = {.allocator = allocator};
            core::array_t<uint32_t> ways = {.allocator = allocator};  // each block: how many ways of branches begin over it
            core::array_t<uint32_t> loops = {.allocator = allocator}; // each region's innermost loop, or 0
            bool kept = _read_graph(function, &graph) && _read_dominance(function, &graph, &dominance) && _fill(&ways, blocks, 0u) && _fill(&loops, function->regions.count, 0u) && _fill(&rewrite->first_moved, blocks + 2, 0u) &&
                        _fill(&spreads, function->slots.count, _spread_t{.first = UINT32_MAX, .second = UINT32_MAX, .last = UINT32_MAX});
            for (uint32_t region = 1; region < function->regions.count && kept; region++)
            {
                loops.data[region] = function->regions.data[region].kind == region_kind_t::loop ? region : loops.data[function->regions.data[region].parent];
            }
            for (uint32_t place = 1; place < blocks && kept; place++)
            {
                const uint32_t block = dominance.order.data[place];
                const uint32_t incoming = graph.first_incoming.data[block];
                const bool begins = graph.first_incoming.data[block + 1] - incoming == 1 && function->instructions.data[graph.owner.data[graph.incoming.data[incoming]]].edge_count > 1;
                ways.data[block] = ways.data[dominance.above.data[block]] + (begins ? 1 : 0);
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t access = row.first_access; access < row.first_access + row.access_count && rewrite->removed.data[instruction] == 0; access++)
                {
                    _spread_to(&spreads.data[pass->bound.root.data[_place(pass, access).slot]], &dominance, row.block);
                }
            }
            // The rows that move, by their blocks: how many each has, then each at its place, in the order they stood.
            uint32_t moved = 0;
            for (uint32_t wait = 0; wait < pass->waits.count && kept; wait++)
            {
                const instruction_t &row = function->instructions.data[pass->waits.data[wait]];
                const uint32_t needed = _needed_in(&dominance, spreads.data[_place(pass, row.first_access).slot], ways.data, loops.data, function, row.block);
                pass->last.data[pass->waits.data[wait]] = needed;
                rewrite->first_moved.data[needed == NO_BLOCK ? 0 : needed + 2] += needed == NO_BLOCK ? 0 : 1;
                moved += needed == NO_BLOCK ? 0 : 1;
            }
            kept = kept && _fill(&rewrite->moved, moved, 0u);
            for (uint32_t block = 0; block < blocks && kept; block++)
            {
                rewrite->first_moved.data[block + 2] += rewrite->first_moved.data[block + 1];
            }
            for (uint32_t wait = pass->waits.count; wait > 0 && kept; wait--)
            {
                const uint32_t instruction = pass->waits.data[wait - 1];
                const uint32_t needed = pass->last.data[instruction];
                if (needed != NO_BLOCK)
                {
                    rewrite->removed.data[instruction] = 1;
                    rewrite->moved.data[rewrite->first_moved.data[needed + 1]++] = instruction;
                }
            }
            _destroy(&graph);
            _destroy(&dominance);
            core::destroy(&spreads);
            core::destroy(&ways);
            core::destroy(&loops);
            return kept;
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
                .waits = {.allocator = allocator},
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
            kept = kept && _make_where_needed(&pass);
            _destroy(&pass);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
