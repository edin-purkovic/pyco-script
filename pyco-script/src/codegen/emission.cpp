// codegen/emission.cpp - the code of an allocated function (plans/003 07 R4, R7): its blocks in the layout's order,
// each instruction by its selection, constants loaded where the plan put them, edges' arguments as parallel moves at
// the end of a block with one successor and in a stub of their own after the function's blocks otherwise, and each
// terminator, a branch fused with its comparison and falling through to the next block where it can. Every emitted
// instruction gets a note of the registers it reads and writes and the IR values they hold, and every control edge the
// renames of the arguments that share their parameters' registers, which check.cpp holds the code to.

#include "generator.h"

#include "../bytecode/charges.h"

namespace pyco_script
{
    namespace codegen
    {
        static const ir::instruction_t &_instruction(const _function_state_t *state, uint32_t instruction)
        {
            return state->function->instructions.data[instruction];
        }

        static uint32_t _terminator_of(const _function_state_t *state, uint32_t block)
        {
            const ir::block_t &row = state->function->blocks.data[block];
            return row.first_instruction + row.instruction_count - 1;
        }

        static uint8_t _register(const _function_state_t *state, uint32_t value)
        {
            PYCO_SCRIPT_ASSERT(state->registers.data[value] < bytecode::FRAME_REGISTERS_MAXIMUM, "a value with a register");
            return static_cast<uint8_t>(state->registers.data[value]);
        }

        // ---- putting instructions and their notes -------------------------------------------------------------------

        // Whether the IR instruction being emitted has an access its form copies (`ir::touch_of`).
        static bool _copies(const _function_state_t *state, const ir::instruction_t &row)
        {
            for (uint32_t access = 0; access < row.access_count; access++)
            {
                if (ir::touch_of(state->ir, state->function, row, access) == ir::touch_t::copies)
                {
                    return true;
                }
            }
            return false;
        }

        // AQ214: a row that retains a place's bytes (`bytecode::retained_of`) is emitted only for an IR instruction
        // one of whose accesses copies, so the verifier's pin and the IR's agree on every row codegen selects. A
        // fault, as any rule of emission's own is (AQ101), and on every preset.
        static bool _retains_as_its_form(_function_state_t *state, const bytecode::instruction_t &instruction, uint32_t offset)
        {
            // `map_insert` retains its key and its value where each is a slot (b_and_c), which its IR row's copying
            // accesses are, so it retains when it has one past its map's (005/07).
            const ir::instruction_t &held = _instruction(state, state->emitting);
            bool retains = instruction.opcode == bytecode::opcode_t::map_insert ? held.access_count > 1 : bytecode::retained_of(instruction) != bytecode::retains_t::none;
            bool moves = bytecode::opcode_info(instruction.opcode).writes == bytecode::writes_t::a_moving_b;
            state->emitting_rows++;
            state->emitting_kept += retains || moves ? 1 : 0;
            if (retains && !_copies(state, _instruction(state, state->emitting)))
            {
                PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("function ")) && core::append_unsigned(state->message, state->index) && core::append(state->message, core::text(": at offset ")) &&
                                   core::append_unsigned(state->message, offset) &&
                                   core::append(state->message, core::text(", a row that retains a place, for an IR instruction none of whose accesses copies (AQ214)")));
                state->faulted = true;
                return false;
            }
            return true;
        }

        // The other way (AQ214): an IR instruction one of whose accesses copies, but a call, direct, through a function
        // value or a member (its struct arguments by their modes, 006/01 R14, 006/02 R12), emits a row that retains or
        // moves, or no row at all (a copy codegen elides).
        static bool _emitted_as_its_form(_function_state_t *state, uint32_t instruction)
        {
            const ir::instruction_t &row = _instruction(state, instruction);
            ir::form_t form = ir::operation_info(row.opcode).form;
            if (state->emitting_rows == 0 || state->emitting_kept > 0 || ir::is_call(form) || !_copies(state, row))
            {
                return true;
            }
            core::string_view_t name = ir::operation_info(row.opcode).name;
            PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("function ")) && core::append_unsigned(state->message, state->index) && core::append(state->message, core::text(": the IR's ")) &&
                               core::append(state->message, name) && core::append(state->message, core::text(" copies, and none of its rows retains or moves (AQ214)")));
            state->faulted = true;
            return false;
        }

        // The rows from here on are of the IR instruction `instruction`: its own function's, or those that an inlined
        // call left (plans/008-speed 03 T3).
        static void _rows_of(_function_state_t *state, uint32_t instruction)
        {
            const uint32_t inlined = _instruction(state, instruction).inlined;
            if (inlined != state->inlined)
            {
                PYCO_SCRIPT_ASSERT(inlined == 0 || state->inlined_calls.data[inlined] != 0, "an inlined call counted before its rows");
                state->inlined = inlined;
                bytecode::set_inlined(state->builder, inlined == 0 ? 0 : state->inlined_calls.data[inlined], inlined != 0 && state->ir->functions.data[state->function->inlined.data[inlined].callee].no_source);
            }
        }

        static bool _put(_function_state_t *state, const bytecode::instruction_t &instruction, source::range_t range)
        {
            if (state->refused || state->limited)
            {
                return false;
            }
            uint32_t offset = bytecode::here(state->builder);
            state->joined = bytecode::opcode_info(instruction.opcode).traps != 0 || bytecode::ends_by_work(instruction.opcode) ? _NONE : state->joined;
            if (state->inlined != 0 && range.start._value == 0 && range.end._value == 0)
            {
                range = state->ir->functions.data[state->function->inlined.data[state->inlined].callee].name; // as `emit` places a row of the function's own
            }
            bytecode::built_t built = bytecode::emit(state->builder, instruction, range);
            if (built != bytecode::built_t::kept)
            {
                state->refused = built == bytecode::built_t::refused;
                state->limited = built == bytecode::built_t::limited;
                return false;
            }
            if (state->emitting != _NONE && !_retains_as_its_form(state, instruction, offset))
            {
                return false;
            }
            _note_t note = {.offset = offset, .first_read = state->note_reads.count, .read_count = 0, .first_write = state->note_writes.count, .write_count = 0, .clobber = _NONE};
            if (!core::push(&state->notes, note))
            {
                state->refused = true;
                return false;
            }
            return true;
        }

        static void _read(_function_state_t *state, uint32_t register_index, uint32_t value)
        {
            if (!core::push(&state->note_reads, _holding_t{.register_index = register_index, .value = value}))
            {
                state->refused = true;
                return;
            }
            state->notes.data[state->notes.count - 1].read_count++;
        }

        static void _write(_function_state_t *state, uint32_t register_index, uint32_t value)
        {
            if (!core::push(&state->note_writes, _holding_t{.register_index = register_index, .value = value}))
            {
                state->refused = true;
                return;
            }
            state->notes.data[state->notes.count - 1].write_count++;
        }

        // A branch's or a jump's offset, resolved once its label's offset is known.
        static void _fixup(_function_state_t *state, uint32_t label)
        {
            if (!core::push(&state->fixups, _fixup_t{.at = state->notes.data[state->notes.count - 1].offset, .label = label}))
            {
                state->refused = true;
            }
        }

        // ---- constants ----------------------------------------------------------------------------------------------

        // Loads the IR constant `constant` into `register_index`, which then holds `holds` (R2): an immediate when its
        // bits come from 32 by its type's extension, and the pool's otherwise.
        static bool _load_constant(_function_state_t *state, uint32_t constant, uint32_t register_index, uint32_t holds)
        {
            const ir::value_row_t &row = state->function->values.data[constant];
            uint32_t word = 0;
            bytecode::instruction_t instruction = {.opcode = bytecode::opcode_t::load_immediate, .a = static_cast<uint8_t>(register_index), .b = static_cast<uint8_t>(type_of(row.type)), .c = 0, .d = 0, .word = 0};
            if (_fits_word(row.type, row.bits, &word))
            {
                instruction.word = word;
            }
            else
            {
                uint32_t index = 0;
                if (!bytecode::add_constant(state->builder, row.bits, &index))
                {
                    state->refused = true;
                    return false;
                }
                instruction.opcode = bytecode::opcode_t::load_constant;
                instruction.word = index;
            }
            if (!_put(state, instruction, {}))
            {
                return false;
            }
            _write(state, register_index, holds);
            return !state->refused;
        }

        // A program constant's read-only reference into `register_index`, which then holds `holds`: its place, which
        // holds what its `copy_constant` would leave in a slot (plans/005-data 06 R41, plans/006-abstraction 05 R16).
        static bool _load_place(_function_state_t *state, uint32_t constant, uint32_t register_index, uint32_t holds)
        {
            if (!_put(state, {.opcode = bytecode::opcode_t::constant_address, .a = static_cast<uint8_t>(register_index), .b = 0, .c = 0, .d = 0, .word = constant}, {}))
            {
                return false;
            }
            _write(state, register_index, holds);
            return !state->refused;
        }

        // Whether a slot is a memory slot of the frame, and no parameter's, result's or element's.
        static bool _in_memory(const _function_state_t *state, uint32_t slot)
        {
            const ir::slot_kind_t kind = state->function->slots.data[slot].kind;
            return kind == ir::slot_kind_t::local || kind == ir::slot_kind_t::temporary;
        }

        // The address its path begins at, in `feed`'s own register where no other holds it.
        static bool _address_root(_function_state_t *state, uint32_t feed)
        {
            const _load_t &load = state->loads.data[feed - state->function->values.count];
            uint8_t target = _register(state, feed);
            if (load.base != _NONE)
            {
                const _load_t &base = state->loads.data[load.base - state->function->values.count];
                return base.loop != _NONE || _load_place(state, base.constant, _register(state, load.base), load.base);
            }
            PYCO_SCRIPT_ASSERT(state->slot_constant.data[load.slot] == _NONE, "a constant's part is made from its place");
            if (_in_memory(state, load.slot))
            {
                if (!_put(state, {.opcode = bytecode::opcode_t::address_of, .a = target, .b = 0, .c = 0, .d = 0, .word = state->slot_offset.data[load.slot]}, {}))
                {
                    return false;
                }
                _write(state, target, feed);
            }
            return !state->refused;
        }

        static bool _address_path(_function_state_t *state, uint32_t feed)
        {
            const ir::function_t *function = state->function;
            const _load_t &load = state->loads.data[feed - function->values.count];
            if (load.steps == 0)
            {
                return !state->refused; // the slot's whole, or what begins it
            }
            const ir::access_t &access = function->accesses.data[load.constant];
            uint8_t target = _register(state, feed);
            uint32_t source = load.base != _NONE ? load.base : _in_memory(state, load.slot) ? feed : state->slot_address.data[load.slot];
            // The path, a step at a time, each the shallowest record at its offset (R22a).
            ir::type_t type = function->slots.data[load.slot].type;
            uint32_t level = 0;
            while (level < load.steps)
            {
                uint64_t offset = 0;
                uint32_t reach = level;
                ir::type_t reached = type;
                PYCO_SCRIPT_UNUSED(_field_step(state, access, type, level, &offset, &reach, &reached));
                if (!_put(state, {.opcode = bytecode::opcode_t::address_field, .a = target, .b = _register(state, source), .c = 0, .d = 0, .word = static_cast<uint32_t>(offset)}, {}))
                {
                    return false;
                }
                _read(state, _register(state, source), source);
                _write(state, target, feed);
                source = feed;
                type = reached;
                level = reach + 1;
            }
            return !state->refused;
        }

        // A reference into `feed`'s register: a memory slot's by `address_of`, then, for a field path, `address_field`
        // from it, from the parameter's address (plans/005-data 01 R22), or from the reference of a constant read in
        // place, which is loaded here first when no loop holds it (006/05 R16). One `address_field` reaches the path's
        // field when it is the shallowest record beginning at the path's offset, the verifier's rule; where nested
        // records begin where it does, each deeper one takes one more at offset 0.
        static bool _address(_function_state_t *state, uint32_t feed)
        {
            return _address_root(state, feed) && _address_path(state, feed);
        }

        // The loads an instruction's operands need right before it: its constants', and its memory slots' references
        // (plans/005-data 01 R17), each `address_of` its slot's offset, or a constant's read in place, its place (R41).
        static bool _loads_for(_function_state_t *state, uint32_t instruction)
        {
            const ir::instruction_t &row = _instruction(state, instruction);
            uint32_t values = state->function->values.count;
            // A fused comparison's operands are loaded at its branch, which they are planned for.
            for (uint32_t slot = 0; slot < row.operand_count; slot++)
            {
                uint32_t feed = state->feeds.data[row.first_operand + slot];
                if (feed != _IMMEDIATE && feed != _NONE && feed >= values && state->loads.data[feed - values].kind == _load_kind_t::constant && state->loads.data[feed - values].loop == _NONE &&
                    !_load_constant(state, state->loads.data[feed - values].constant, _register(state, feed), feed))
                {
                    return false;
                }
            }
            for (uint32_t access = 0; access < row.access_count; access++)
            {
                uint32_t feed = state->access_feeds.data[row.first_access + access];
                uint32_t before = ir::is_call(ir::operation_info(row.opcode).form) ? access : 0; // one that it shares is loaded
                while (before < access && state->access_feeds.data[row.first_access + before] != feed)
                {
                    before++;
                }
                if (feed == _NONE || feed < values || before != access)
                {
                    continue;
                }
                const _load_t &load = state->loads.data[feed - values];
                if (load.kind == _load_kind_t::constant_address && load.loop == _NONE && !_load_place(state, load.constant, _register(state, feed), feed))
                {
                    return false;
                }
                if (load.kind == _load_kind_t::address && load.loop == _NONE && !_address(state, feed))
                {
                    return false;
                }
            }
            return true;
        }

        // ---- parallel moves ---------------------------------------------------------------------------------------

        struct _move_t
        {
            uint32_t to;
            uint32_t from;
            uint32_t from_value; // what `from` holds
            uint32_t to_value;   // what `to` holds after
        };

        struct _move_load_t
        {
            uint32_t to;
            uint32_t constant; // an IR constant, or a program constant's index when `place`
            uint32_t to_value;
            bool place;   // a program constant's reference, read in place (R41)
            bool address; // a slot's or a field's address (plans/008-speed 01 B): `to_value`'s load says whose
        };

        struct _moves_t
        {
            _move_t moves[bytecode::FRAME_REGISTERS_MAXIMUM];
            uint32_t move_count;
            _move_load_t loads[bytecode::FRAME_REGISTERS_MAXIMUM * 2];
            uint32_t load_count;
            uint16_t reading[bytecode::FRAME_REGISTERS_MAXIMUM];
            // What the moves of the way back `sunk` do, made once an edge (plans/008-speed 01 L17): the registers they
            // write, and the parameter that takes what stands in each register, or _NONE.
            uint32_t sunk;
            _registers_t written;
            uint32_t taken_by[bytecode::FRAME_REGISTERS_MAXIMUM];
            // Up to which position a register holds an element's address, of those bound so far, or 0.
            uint32_t element_until[bytecode::FRAME_REGISTERS_MAXIMUM];
        };

        static bool _move(_function_state_t *state, uint32_t to, uint32_t from, uint32_t from_value, uint32_t to_value)
        {
            if (!_put(state, {.opcode = bytecode::opcode_t::move, .a = static_cast<uint8_t>(to), .b = static_cast<uint8_t>(from), .c = 0, .d = 0, .word = 0}, {}))
            {
                return false;
            }
            _read(state, from, from_value);
            _write(state, to, to_value);
            return !state->refused;
        }

        // The moves as one parallel move: a move whose destination no other pending move reads goes first, and a cycle
        // is broken through the temporary (R13), then the constants are loaded, since nothing reads their registers.
        static bool _sequence(_function_state_t *state, _moves_t *moves)
        {
            for (uint32_t index = 0; index < bytecode::FRAME_REGISTERS_MAXIMUM; index++)
            {
                moves->reading[index] = 0;
            }
            for (uint32_t index = 0; index < moves->move_count; index++)
            {
                moves->reading[moves->moves[index].from]++;
            }
            uint32_t pending = moves->move_count;
            uint32_t breaks = 0;
            while (pending > 0)
            {
                bool progressed = false;
                for (uint32_t index = 0; index < pending;)
                {
                    _move_t move = moves->moves[index];
                    if (moves->reading[move.to] != 0)
                    {
                        index++;
                        continue;
                    }
                    if (!_move(state, move.to, move.from, move.from_value, move.to_value))
                    {
                        return false;
                    }
                    moves->reading[move.from]--;
                    moves->moves[index] = moves->moves[--pending];
                    progressed = true;
                }
                if (!progressed)
                {
                    // Every pending move is in a cycle: the first one's source goes to the temporary, and it reads
                    // that. Each break ends a cycle, so there are at most as many as moves; one more is a temporary
                    // a pending move holds, which would break for ever (AQ101: EM9's, 11 GB of moves).
                    if (++breaks > moves->move_count)
                    {
                        PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("function ")) && core::append_unsigned(state->message, state->index) &&
                                           core::append(state->message, core::text(": a parallel move whose cycles never end, its temporary held by a move")));
                        state->faulted = true;
                        return false;
                    }
                    _move_t *move = &moves->moves[0];
                    if (!_move(state, state->temporary, move->from, move->from_value, move->from_value))
                    {
                        return false;
                    }
                    state->temporary_used = true;
                    moves->reading[move->from]--;
                    move->from = state->temporary;
                    moves->reading[state->temporary]++;
                }
            }
            bool addresses = false;
            for (uint32_t index = 0; index < moves->load_count; index++)
            {
                const _move_load_t &load = moves->loads[index];
                addresses = addresses || load.address;
                if (!(load.address ? _address_root(state, load.to_value) : load.place ? _load_place(state, load.constant, load.to, load.to_value) : _load_constant(state, load.constant, load.to, load.to_value)))
                {
                    return false;
                }
            }
            // The fields made from an address that another load holds, and then those whose own registers held it.
            for (uint32_t pass = 0; pass < 2 && addresses; pass++)
            {
                for (uint32_t index = 0; index < moves->load_count; index++)
                {
                    const _move_load_t &load = moves->loads[index];
                    if (load.address && (state->loads.data[load.to_value - state->function->values.count].base != _NONE) == (pass == 0) && !_address_path(state, load.to_value))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        _moves_t *_make_moves(const allocator_t *allocator)
        {
            void *memory = core::allocate(allocator, sizeof(_moves_t), alignof(_moves_t));
            if (memory == nullptr)
            {
                return nullptr;
            }
            _moves_t *moves = static_cast<_moves_t *>(memory);
            *moves = {};
            moves->sunk = _NONE;
            return moves;
        }

        void _destroy_moves(const allocator_t *allocator, _moves_t *moves)
        {
            if (moves != nullptr)
            {
                core::free(allocator, moves, sizeof(_moves_t), alignof(_moves_t));
            }
        }

        // ---- edges --------------------------------------------------------------------------------------------------

        // What the moves of the way back `edge` do, in `state->moves`.
        static const _moves_t *_sunk_moves(_function_state_t *state, uint32_t edge)
        {
            _moves_t *moves = state->moves;
            if (moves->sunk == edge)
            {
                return moves;
            }
            moves->sunk = edge;
            moves->written = {};
            for (uint32_t index = 0; index < bytecode::FRAME_REGISTERS_MAXIMUM; index++)
            {
                moves->taken_by[index] = _NONE;
            }
            const ir::edge_t &row = state->function->edges.data[edge];
            const ir::block_t &target = state->function->blocks.data[row.target];
            for (uint32_t argument = 0; argument < row.argument_count; argument++)
            {
                uint32_t value = state->function->arguments.data[row.first_argument + argument]._value;
                uint32_t to = state->registers.data[target.first_parameter + argument];
                uint32_t from = _value_is_constant(state, value) ? _NONE : state->registers.data[value];
                if (from != to)
                {
                    _take(&moves->written, to);
                }
                if (from != _NONE)
                {
                    moves->taken_by[from] = target.first_parameter + argument;
                }
            }
            return moves;
        }

        // Where a value that lives past the way back's moves stands after them, `to` where it may: in its own register,
        // unless they write over that, or in a parameter's that took it, as that parameter; or nowhere, _NONE.
        static uint32_t _after_sunk(_function_state_t *state, uint32_t edge, uint32_t value, uint32_t to)
        {
            const _moves_t *moves = _sunk_moves(state, edge);
            uint32_t own = state->registers.data[value];
            uint32_t taken = moves->taken_by[own];
            const bool stands = _is_free(&moves->written, own);
            return stands && (taken == _NONE || state->registers.data[taken] != to || own == to) ? value : taken;
        }

        // An edge's parallel move: its arguments to its target's parameters, and a loop's hoisted constants on an edge
        // entering it. An argument already in its parameter's register is a rename, recorded in `renames` when given.
        // A way back whose moves stand before its branch has its renames alone, and the other way of that branch takes
        // each value from where those moves left it (`edge_sunk`).
        static void _edge_moves(_function_state_t *state, uint32_t from_block, uint32_t edge, _moves_t *moves, core::array_t<_holding_t> *renames)
        {
            const ir::function_t *function = state->function;
            const ir::edge_t &row = function->edges.data[edge];
            const ir::block_t &target = function->blocks.data[row.target];
            moves->move_count = 0;
            moves->load_count = 0;
            const uint32_t sunk = state->edge_sunk.data[edge];
            for (uint32_t argument = 0; argument < row.argument_count; argument++)
            {
                uint32_t value = function->arguments.data[row.first_argument + argument]._value;
                uint32_t parameter = target.first_parameter + argument;
                uint32_t to = state->registers.data[parameter];
                if (sunk == edge && (_value_is_constant(state, value) || state->registers.data[value] != to))
                {
                    continue;
                }
                value = sunk != _NONE && sunk != edge && !_value_is_constant(state, value) ? _after_sunk(state, sunk, value, to) : value;
                if (_value_is_constant(state, value))
                {
                    moves->loads[moves->load_count++] = {.to = to, .constant = value, .to_value = parameter, .place = false, .address = false};
                }
                else if (state->registers.data[value] == to)
                {
                    if (renames != nullptr && !core::push(renames, _holding_t{.register_index = to, .value = parameter}))
                    {
                        state->refused = true;
                    }
                }
                else
                {
                    moves->moves[moves->move_count++] = {.to = to, .from = state->registers.data[value], .from_value = value, .to_value = parameter};
                }
            }
            // The constants hoisted before a loop whose header the edge enters from outside it, a predecessor before
            // the header in the layout (R2, AQ4).
            uint32_t values = function->values.count;
            uint32_t loop = state->header_loop.data[row.target];
            if (loop != _NONE && state->rank.data[from_block] < state->rank.data[row.target])
            {
                for (uint32_t load = state->loop_loads.data[loop]; load != _NONE; load = state->next_loop_load.data[load])
                {
                    if (state->unread.data[load] != 0)
                    {
                        continue;
                    }
                    moves->loads[moves->load_count++] = {.to = state->registers.data[values + load], .constant = state->loads.data[load].constant, .to_value = values + load, .place = state->loads.data[load].kind == _load_kind_t::constant_address, .address = state->loads.data[load].kind == _load_kind_t::address};
                }
            }
        }

        static bool _edge_needs_moves(_function_state_t *state, uint32_t from_block, uint32_t edge)
        {
            _edge_moves(state, from_block, edge, state->moves, nullptr);
            return state->moves->move_count + state->moves->load_count > 0;
        }

        static bool _has_renames(const _function_state_t *state, uint32_t edge)
        {
            const ir::function_t *function = state->function;
            const ir::edge_t &row = function->edges.data[edge];
            const ir::block_t &target = function->blocks.data[row.target];
            for (uint32_t argument = 0; argument < row.argument_count; argument++)
            {
                uint32_t value = function->arguments.data[row.first_argument + argument]._value;
                if (!_value_is_constant(state, value) && state->registers.data[value] == state->registers.data[target.first_parameter + argument])
                {
                    return true;
                }
            }
            return false;
        }

        // Records the edge's renames on the transfer from the last emitted instruction to `label`, or, for _NONE, to
        // the next one emitted.
        static bool _rename(_function_state_t *state, uint32_t from_block, uint32_t edge, uint32_t label)
        {
            uint32_t first = state->rename_pairs.count;
            _edge_moves(state, from_block, edge, state->moves, &state->rename_pairs);
            uint32_t count = state->rename_pairs.count - first;
            if (count == 0 || state->refused)
            {
                state->rename_pairs.count = first;
                return !state->refused;
            }
            PYCO_SCRIPT_ASSERT(state->notes.count > 0, "a transfer has an instruction it ends at");
            if (!core::push(&state->renames, _rename_t{.at = state->notes.data[state->notes.count - 1].offset, .label = label, .offset = bytecode::here(state->builder), .first = first, .count = count}))
            {
                state->refused = true;
                return false;
            }
            return true;
        }

        // Where an edge lands: its target's block, or a stub of its own when it has moves to make, or, when
        // `stub_for_renames` says its transfer can't carry them, renames.
        static uint32_t _landing(_function_state_t *state, uint32_t from_block, uint32_t edge, bool stub_for_renames)
        {
            if (state->edge_stub.data[edge] != _NONE)
            {
                return state->edge_stub.data[edge];
            }
            if (!_edge_needs_moves(state, from_block, edge) && !(stub_for_renames && _has_renames(state, edge)))
            {
                return state->function->edges.data[edge].target;
            }
            uint32_t label = state->function->blocks.count + state->stubs.count;
            if (!core::push(&state->stubs, _stub_t{.block = from_block, .edge = edge}))
            {
                state->refused = true;
                return label;
            }
            state->edge_stub.data[edge] = label;
            return label;
        }

        static bool _jump(_function_state_t *state, uint32_t label, source::range_t range)
        {
            if (!_put(state, {.opcode = bytecode::opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, range))
            {
                return false;
            }
            _fixup(state, label);
            return !state->refused;
        }

        // ---- instructions -------------------------------------------------------------------------------------------

        static uint32_t _feed(const _function_state_t *state, const ir::instruction_t &row, uint32_t slot)
        {
            return state->feeds.data[row.first_operand + slot];
        }

        void _arguments(const _function_state_t *state, const ir::instruction_t &row, uint32_t *values)
        {
            const ir::program_t *ir = state->ir;
            // A call through a function value (006/01 R1): its value's reference last, past its arguments, in the
            // register its captures' address takes, which the call reads first; its arguments after its first access.
            const bool indirect = row.opcode == ir::opcode_t::call_indirect;
            // A member call (006/02 R6): its interface value's reference first, in the receiver's register, which the
            // call reads before it writes the receiver there; its arguments after it.
            const bool member = ir::operation_info(row.opcode).form == ir::form_t::member_call;
            uint32_t count = 0;
            if (member)
            {
                values[count++] = state->access_feeds.data[row.first_access];
            }
            const ir::signature_t &signature = ir::call_signature(ir, state->function, row);
            const ir::type_t *types = ir->types.data + signature.first_type;
            uint32_t operand = row.first_operand;
            uint32_t access = row.first_access + (indirect || member ? 1 : 0);
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                values[count++] = ir::is_structure(types[index]) ? state->access_feeds.data[access++] : state->function->operands.data[operand++]._value;
            }
            while (access < row.first_access + row.access_count)
            {
                values[count++] = state->access_feeds.data[access++];
            }
            if (indirect)
            {
                values[count++] = state->access_feeds.data[row.first_access];
            }
            PYCO_SCRIPT_ASSERT(count == row.operand_count + row.access_count, "a place for each operand and access");
        }

        static bool _call(_function_state_t *state, uint32_t instruction)
        {
            const ir::instruction_t &row = _instruction(state, instruction);
            uint32_t window = state->windows.data[instruction];
            uint32_t arguments = row.operand_count + row.access_count;
            // A window of nothing starts no higher than the frame ends, where it was placed over a constant that no row
            // loads any more.
            window = arguments + row.result_count == 0 && window > state->temporary ? state->temporary : window;
            // The arguments into the window by one parallel move: an argument dying at the call may sit in the window
            // already, or in another's slot (Q2). A struct's is its reference, loaded before the call, or its own
            // parameter's address.
            uint32_t values[_VALUE_REGISTERS];
            _arguments(state, row, values);
            _moves_t *moves = state->moves;
            moves->move_count = 0;
            moves->load_count = 0;
            for (uint32_t slot = 0; slot < arguments; slot++)
            {
                uint32_t value = values[slot];
                if (_value_is_constant(state, value))
                {
                    moves->loads[moves->load_count++] = {.to = window + slot, .constant = value, .to_value = value, .place = false, .address = false};
                }
                else if (_register(state, value) != window + slot)
                {
                    moves->moves[moves->move_count++] = {.to = window + slot, .from = _register(state, value), .from_value = value, .to_value = value};
                }
            }
            if (!_sequence(state, moves))
            {
                return false;
            }
            bytecode::instruction_t call = {.opcode = bytecode::opcode_t::call, .a = static_cast<uint8_t>(window), .b = static_cast<uint8_t>(arguments), .c = static_cast<uint8_t>(row.result_count), .d = 0, .word = row.immediate};
            if (row.opcode == ir::opcode_t::host_call)
            {
                call.opcode = bytecode::opcode_t::host_call; // its word the host's function's index, the IR's order kept
            }
            if (row.opcode == ir::opcode_t::call_indirect)
            {
                // `call_function` (006/01 R1): its value's reference at a + b, read before its captures' address is
                // written there; its signature's index above `d`.
                uint32_t signature = 0;
                if (!_bytecode_signature(state, row.immediate, &signature))
                {
                    state->refused = !state->records_past;
                    return false;
                }
                call = {.opcode = bytecode::opcode_t::call_function, .a = static_cast<uint8_t>(window), .b = static_cast<uint8_t>(arguments - 1), .c = static_cast<uint8_t>(row.result_count),
                        .d = static_cast<uint8_t>(window + arguments - 1), .word = signature << 8};
            }
            if (ir::operation_info(row.opcode).form == ir::form_t::member_call)
            {
                // `member_call` (006/02 R6): its interface value's reference in `d`, the window's first register, which
                // the receiver takes; the member and its signature above `d`, the signature interned first, so it is
                // under 2^16 (`_intern_interfaces`).
                uint32_t signature = 0;
                if (!_bytecode_signature(state, ir::interface_member(state->ir, ir::access_type(state->ir, state->function, state->function->accesses.data[row.first_access], &signature), row.immediate).signature, &signature))
                {
                    state->refused = !state->records_past;
                    return false;
                }
                PYCO_SCRIPT_ASSERT(signature < bytecode::MEMBER_SIGNATURES_MAXIMUM && row.immediate < bytecode::MEMBERS_MAXIMUM, "a member call's signature and member within its word");
                call = {.opcode = row.opcode == ir::opcode_t::member_call_mutable ? bytecode::opcode_t::member_call_mutable : bytecode::opcode_t::member_call, .a = static_cast<uint8_t>(window),
                        .b = static_cast<uint8_t>(arguments), .c = static_cast<uint8_t>(row.result_count), .d = static_cast<uint8_t>(window), .word = row.immediate << 8 | signature << 16};
            }
            if (!_put(state, call, row.range))
            {
                return false;
            }
            // A member call's interface value, at the window's first place, read after its arguments, as the table's
            // registers list it (006/02 R6).
            uint32_t first_read = ir::operation_info(row.opcode).form == ir::form_t::member_call ? 1 : 0;
            for (uint32_t slot = first_read; slot < arguments; slot++)
            {
                _read(state, window + slot, values[slot]);
            }
            if (first_read == 1)
            {
                _read(state, window, values[0]);
            }
            state->notes.data[state->notes.count - 1].clobber = window;
            for (uint32_t result = 0; result < row.result_count; result++)
            {
                _write(state, window + result, row.first_result + result);
            }
            return !state->refused;
        }

        // A slice's unsigned flag (plans/005-data 06 R24): its bounds are of one integer type, its first operand's.
        static uint32_t _slice_signedness(const ir::function_t *function, const ir::instruction_t &row)
        {
            ir::type_t bound = function->values.data[function->operands.data[row.first_operand]._value].type;
            return ir::is_signed(bound) ? 0u : bytecode::SLICE_UNSIGNED;
        }

        // An array's operation (005/06): its bytecode row, every access a reference in a register, the array's and an
        // element slot's; a scalar row's element type and a record row's element record named in it, as its index, its
        // value and a slice's bounds are fed in registers.
        static bool _array_operation(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint32_t feeds[3] = {state->access_feeds.data[row.first_access], _NONE, _NONE};
            for (uint32_t index = 1; index < row.access_count && index < 3; index++)
            {
                feeds[index] = state->access_feeds.data[row.first_access + index];
            }
            uint32_t array_access = form == ir::form_t::array_record_load || form == ir::form_t::array_record_pop ? 1 : 0;
            uint32_t leaf = 0;
            ir::type_t array = ir::access_type(state->ir, function, function->accesses.data[row.first_access + array_access], &leaf);
            ir::type_t element = ir::array_element(state->ir, array);
            uint32_t record = 0;
            if (form == ir::form_t::array_split)
            {
                element = state->ir->string_type;
            }
            if (ir::is_structure(element) && !_record_of(state, element, &record))
            {
                state->refused = true;
                return false;
            }
            uint8_t type = ir::is_structure(element) ? uint8_t{0} : static_cast<uint8_t>(type_of(element));
            uint32_t operands[2] = {row.operand_count > 0 ? _feed(state, row, 0) : _NONE, row.operand_count > 1 ? _feed(state, row, 1) : _NONE};
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::extended, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            bool writes_result = false;
            switch (form)
            {
            case ir::form_t::array_measure:
                emitted = {.opcode = bytecode::opcode_t::array_length, .a = _register(state, row.first_result), .b = _register(state, feeds[0]), .c = 0, .d = 0, .word = 0};
                writes_result = true;
                break;
            case ir::form_t::array_load:
                emitted = {.opcode = bytecode::opcode_t::array_load, .a = _register(state, row.first_result), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = type};
                writes_result = true;
                break;
            case ir::form_t::array_store:
                emitted = {.opcode = bytecode::opcode_t::array_store, .a = _register(state, operands[1]), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = type};
                break;
            case ir::form_t::array_push:
                emitted = {.opcode = bytecode::opcode_t::array_push, .a = _register(state, feeds[0]), .b = _register(state, operands[0]), .c = type, .d = 0, .word = 0};
                break;
            case ir::form_t::array_pop:
                emitted = {.opcode = bytecode::opcode_t::array_pop, .a = _register(state, row.first_result), .b = _register(state, feeds[0]), .c = type, .d = 0, .word = 0};
                writes_result = true;
                break;
            case ir::form_t::array_slice:
                emitted = {.opcode = bytecode::opcode_t::array_slice,
                           .a = _register(state, feeds[0]),
                           .b = _register(state, feeds[1]),
                           .c = 0,
                           .d = 0,
                           .word = uint32_t{_register(state, operands[0])} | uint32_t{_register(state, operands[1])} << 8 | (row.immediate == 1 ? bytecode::SLICE_INCLUSIVE : 0u) | _slice_signedness(function, row)};
                break;
            case ir::form_t::array_record_load:
                emitted = {.opcode = bytecode::opcode_t::array_load_record, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = _register(state, operands[0]), .d = 0, .word = record << 8};
                break;
            case ir::form_t::array_record_store:
                emitted = {.opcode = bytecode::opcode_t::array_store_record, .a = _register(state, feeds[1]), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = record << 8};
                break;
            case ir::form_t::array_record_push:
                emitted = {.opcode = bytecode::opcode_t::array_push_record, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = 0, .d = 0, .word = record << 8};
                break;
            case ir::form_t::array_record_pop:
                emitted = {.opcode = bytecode::opcode_t::array_pop_record, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = 0, .d = 0, .word = record << 8};
                break;
            default: // array_split
                emitted = {.opcode = bytecode::opcode_t::array_split, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = _register(state, feeds[2]), .d = 0, .word = record << 8};
                break;
            }
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            // Its reads noted in the order its format lists them (bytecode::registers_of): a store's value, or its
            // element's place, first, then the array and the index; every other row's accesses, then its operands.
            uint32_t reads[5] = {};
            uint32_t read_count = 0;
            if (form == ir::form_t::array_store || form == ir::form_t::array_record_store)
            {
                reads[read_count++] = form == ir::form_t::array_store ? operands[1] : feeds[1];
                reads[read_count++] = feeds[0];
                reads[read_count++] = operands[0];
            }
            else
            {
                for (uint32_t index = 0; index < row.access_count && index < 3; index++)
                {
                    reads[read_count++] = feeds[index];
                }
                for (uint32_t index = 0; index < row.operand_count && index < 2; index++)
                {
                    reads[read_count++] = operands[index];
                }
            }
            for (uint32_t index = 0; index < read_count; index++)
            {
                _read(state, _register(state, reads[index]), reads[index]);
            }
            if (writes_result)
            {
                _write(state, emitted.a, row.first_result);
            }
            return !state->refused;
        }

        // An element by reference (plans/005-data 06 R4, R43): its row writes the element slot's address, from the
        // array's, the fixed array's or the map's reference and the index or position; an array row names its
        // element's record, a fixed one the fixed array's, a map one the map's (07 R7), as their record rows do; bound
        // for writing, a `_mutable` row. An optional's value's, always for writing, has a row of its own.
        static bool _element_reference(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            if (row.opcode == ir::opcode_t::case_reference && state->slot_case.data[function->accesses.data[row.first_access].slot] != _NONE)
            {
                return !state->refused; // each of its loads asks the tag by itself
            }
            uint32_t place = state->access_feeds.data[row.first_access];
            uint32_t container = state->access_feeds.data[row.first_access + 1];
            uint32_t leaf = 0;
            ir::type_t type = ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &leaf);
            if (row.opcode == ir::opcode_t::case_reference)
            {
                // A case's payload where its enum stands (plans/008-speed 02 S15): named by its record and its case.
                static_assert(ir::CASES_IN_PLACE == bytecode::CASES_IN_ROW && ir::PAYLOAD_IN_PLACE == bytecode::NOTHING_BYTES, "what the row has room for is the IR's rule");
                uint32_t payload = 0;
                if (!_record_of(state, function->slots.data[function->accesses.data[row.first_access].slot].type, &payload))
                {
                    state->refused = true;
                    return false;
                }
                const bytecode::instruction_t made = {.opcode = bytecode::opcode_t::case_address, .a = _register(state, place), .b = _register(state, container), .c = static_cast<uint8_t>(_payload_offset(state, type, row.immediate)), .d = 0, .word = payload << 8 | row.immediate};
                if (!_put(state, made, row.range))
                {
                    return false;
                }
                _read(state, made.b, container);
                _write(state, made.a, place);
                return !state->refused;
            }
            bool fixed = ir::is_fixed(state->ir, type);
            // A map's record value at a live position (005/07 R7): its row names the map's record, as every map row's.
            bool map = ir::is_map(state->ir, type);
            // A span's record element (R23): its row names the span's record; for writing, through a writable span.
            bool span = ir::is_span(state->ir, type);
            // An optional's value, for writing (006/05, AQ626): its row names the optional's record and takes no index.
            bool optional = ir::is_optional(state->ir, type);
            uint32_t record = 0;
            if (!_record_of(state, fixed || map || span || optional ? type : ir::array_element(state->ir, type), &record))
            {
                state->refused = true;
                return false;
            }
            if (optional)
            {
                bytecode::instruction_t valued = {.opcode = bytecode::opcode_t::optional_value_mutable, .a = _register(state, place), .b = _register(state, container), .c = 0, .d = 0, .word = record << 8};
                if (!_put(state, valued, row.range))
                {
                    return false;
                }
                _read(state, valued.b, container);
                _write(state, valued.a, place);
                return !state->refused;
            }
            uint32_t index = _feed(state, row, 0);
            bool writable = row.immediate != 0;
            bytecode::opcode_t opcode = map     ? (writable ? bytecode::opcode_t::map_value_element_mutable : bytecode::opcode_t::map_value_element)
                                        : span  ? (writable ? bytecode::opcode_t::span_element_mutable : bytecode::opcode_t::span_element)
                                        : fixed ? (writable ? bytecode::opcode_t::fixed_element_mutable : bytecode::opcode_t::fixed_element)
                                                : (writable ? bytecode::opcode_t::array_element_mutable : bytecode::opcode_t::array_element);
            bytecode::instruction_t emitted = {.opcode = opcode, .a = _register(state, place), .b = _register(state, container), .c = _register(state, index), .d = 0, .word = record << 8};
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            _read(state, emitted.b, container);
            _read(state, emitted.c, index);
            _write(state, emitted.a, place);
            return !state->refused;
        }

        // A vector's operation (plans/005-data 08 R19, R23): its row, of the same name, each vector an address from its
        // access's feed (the destination first, but `vector_equal`'s bool, its result's register), a scalar form's
        // value in `c`, clamp's high bounds in `d`, n the destination's count in the second word; a swizzle's lanes
        // and their count in its third and fourth bytes instead.
        static bytecode::opcode_t _vector_row(ir::opcode_t opcode)
        {
            switch (opcode)
            {
            case ir::opcode_t::vector_subtract:
                return bytecode::opcode_t::vector_subtract;
            case ir::opcode_t::vector_multiply:
                return bytecode::opcode_t::vector_multiply;
            case ir::opcode_t::vector_divide:
                return bytecode::opcode_t::vector_divide;
            case ir::opcode_t::vector_scale:
                return bytecode::opcode_t::vector_scale;
            case ir::opcode_t::vector_divide_scalar:
                return bytecode::opcode_t::vector_divide_scalar;
            case ir::opcode_t::vector_scalar_divide:
                return bytecode::opcode_t::vector_scalar_divide;
            case ir::opcode_t::vector_negate:
                return bytecode::opcode_t::vector_negate;
            case ir::opcode_t::vector_absolute:
                return bytecode::opcode_t::vector_absolute;
            case ir::opcode_t::vector_minimum:
                return bytecode::opcode_t::vector_minimum;
            case ir::opcode_t::vector_maximum:
                return bytecode::opcode_t::vector_maximum;
            case ir::opcode_t::vector_clamp:
                return bytecode::opcode_t::vector_clamp;
            case ir::opcode_t::vector_equal:
                return bytecode::opcode_t::vector_equal;
            case ir::opcode_t::vector_math:
                return bytecode::opcode_t::vector_math;
            case ir::opcode_t::vector_normalize:
                return bytecode::opcode_t::vector_normalize;
            case ir::opcode_t::vector_cross:
                return bytecode::opcode_t::vector_cross;
            case ir::opcode_t::vector_dot:
                return bytecode::opcode_t::vector_dot;
            case ir::opcode_t::vector_length:
                return bytecode::opcode_t::vector_length;
            case ir::opcode_t::vector_distance:
                return bytecode::opcode_t::vector_distance;
            case ir::opcode_t::ivector_add:
                return bytecode::opcode_t::ivector_add;
            case ir::opcode_t::ivector_subtract:
                return bytecode::opcode_t::ivector_subtract;
            case ir::opcode_t::ivector_multiply:
                return bytecode::opcode_t::ivector_multiply;
            case ir::opcode_t::ivector_divide:
                return bytecode::opcode_t::ivector_divide;
            case ir::opcode_t::ivector_remainder:
                return bytecode::opcode_t::ivector_remainder;
            case ir::opcode_t::ivector_scale:
                return bytecode::opcode_t::ivector_scale;
            case ir::opcode_t::ivector_divide_scalar:
                return bytecode::opcode_t::ivector_divide_scalar;
            case ir::opcode_t::ivector_scalar_divide:
                return bytecode::opcode_t::ivector_scalar_divide;
            case ir::opcode_t::ivector_remainder_scalar:
                return bytecode::opcode_t::ivector_remainder_scalar;
            case ir::opcode_t::ivector_scalar_remainder:
                return bytecode::opcode_t::ivector_scalar_remainder;
            case ir::opcode_t::ivector_negate:
                return bytecode::opcode_t::ivector_negate;
            case ir::opcode_t::ivector_absolute:
                return bytecode::opcode_t::ivector_absolute;
            case ir::opcode_t::ivector_minimum:
                return bytecode::opcode_t::ivector_minimum;
            case ir::opcode_t::ivector_maximum:
                return bytecode::opcode_t::ivector_maximum;
            case ir::opcode_t::ivector_clamp:
                return bytecode::opcode_t::ivector_clamp;
            case ir::opcode_t::vector_to_ivector:
                return bytecode::opcode_t::vector_to_ivector;
            case ir::opcode_t::ivector_to_vector:
                return bytecode::opcode_t::ivector_to_vector;
            case ir::opcode_t::swizzle_read:
                return bytecode::opcode_t::swizzle_read;
            case ir::opcode_t::swizzle_write:
                return bytecode::opcode_t::swizzle_write;
            case ir::opcode_t::quaternion_multiply:
                return bytecode::opcode_t::quaternion_multiply;
            case ir::opcode_t::quaternion_rotate:
                return bytecode::opcode_t::quaternion_rotate;
            case ir::opcode_t::matrix_vector:
                return bytecode::opcode_t::matrix_vector;
            case ir::opcode_t::matrix_multiply:
                return bytecode::opcode_t::matrix_multiply;
            case ir::opcode_t::matrix_resize:
                return bytecode::opcode_t::matrix_resize;
            case ir::opcode_t::matrix_math:
                return bytecode::opcode_t::matrix_math;
            case ir::opcode_t::matrix_determinant:
                return bytecode::opcode_t::matrix_determinant;
            default:
                return bytecode::opcode_t::vector_add;
            }
        }

        static bool _vector_operation(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            ir::vector_shape_t shape = ir::vector_shape(row.opcode);
            uint32_t feeds[4] = {_NONE, _NONE, _NONE, _NONE};
            for (uint32_t access = 0; access < row.access_count && access < 4; access++)
            {
                feeds[access] = state->access_feeds.data[row.first_access + access];
            }
            uint32_t leaf = 0;
            ir::type_t first = ir::access_type(state->ir, function, function->accesses.data[row.first_access], &leaf);
            bytecode::instruction_t emitted = {.opcode = _vector_row(row.opcode), .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            uint32_t scalar = _NONE;
            switch (shape)
            {
            case ir::vector_shape_t::equal:
            case ir::vector_shape_t::reduce:
                // A bool's or a float's value to `a`; the sources b and, where the row takes one, c (09 R6).
                emitted.a = _register(state, row.first_result);
                emitted.b = _register(state, feeds[0]);
                emitted.c = feeds[1] == _NONE ? 0 : _register(state, feeds[1]);
                break;
            case ir::vector_shape_t::math:
                // The destination, then the function's sources b, c and the third byte's d; its code the top byte.
                emitted.a = _register(state, feeds[0]);
                emitted.b = _register(state, feeds[1]);
                emitted.c = feeds[2] == _NONE ? 0 : _register(state, feeds[2]);
                emitted.word = (feeds[3] == _NONE ? 0 : uint32_t{_register(state, feeds[3])} << 16) | row.immediate << 24;
                break;
            case ir::vector_shape_t::matrix:
                // 09-4 (R26): `matrix_determinant` its `float` to a and its matrix b; `matrix_math` the destination a,
                // its sources b and (`slerp`'s) c, and the angle's or t's register the third byte; the function's code
                // the top byte.
                if (row.opcode == ir::opcode_t::matrix_determinant)
                {
                    emitted.a = _register(state, row.first_result);
                    emitted.b = _register(state, feeds[0]);
                }
                else
                {
                    emitted.a = _register(state, feeds[0]);
                    emitted.b = _register(state, feeds[1]);
                    emitted.c = feeds[2] == _NONE ? 0 : _register(state, feeds[2]);
                    if (row.operand_count == 1)
                    {
                        scalar = _feed(state, row, 0);
                        emitted.word = uint32_t{_register(state, scalar)} << 16;
                    }
                }
                emitted.word |= row.immediate << 24;
                break;
            case ir::vector_shape_t::swizzle_read:
            case ir::vector_shape_t::swizzle_write:
                emitted.a = _register(state, feeds[0]);
                emitted.b = _register(state, feeds[1]);
                emitted.word = (row.immediate & 0xFF) << 16 | ir::swizzle_count(row.immediate) << 24;
                break;
            case ir::vector_shape_t::scalar:
                scalar = _feed(state, row, 0);
                emitted.a = _register(state, feeds[0]);
                emitted.b = _register(state, feeds[1]);
                emitted.c = _register(state, scalar);
                break;
            default:
                emitted.a = _register(state, feeds[0]);
                emitted.b = _register(state, feeds[1]);
                emitted.c = feeds[2] == _NONE ? 0 : _register(state, feeds[2]);
                emitted.word = feeds[3] == _NONE ? 0 : uint32_t{_register(state, feeds[3])} << 16;
                break;
            }
            if (shape == ir::vector_shape_t::product || shape == ir::vector_shape_t::resize)
            {
                // n: 4 for a `quat`'s product, a matrix's columns for its, the destination's for a resize (08-2).
                ir::type_t matrix = shape == ir::vector_shape_t::resize || row.opcode == ir::opcode_t::matrix_multiply ? first : ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &leaf);
                emitted.word |= (ir::is_matrix(state->ir, matrix) ? ir::matrix_count(state->ir, matrix) : 4) << 8;
            }
            else if (shape != ir::vector_shape_t::swizzle_read && shape != ir::vector_shape_t::swizzle_write)
            {
                emitted.word |= ir::math_components(state->ir, first) << 8; // a `quat`'s 4, a matrix's 9 or 16 (08-2)
            }
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            for (uint32_t access = 0; access < row.access_count && access < 4; access++)
            {
                _read(state, _register(state, feeds[access]), feeds[access]);
            }
            if (scalar != _NONE)
            {
                _read(state, shape == ir::vector_shape_t::matrix ? static_cast<uint8_t>(emitted.word >> 16) : emitted.c, scalar);
            }
            if (shape == ir::vector_shape_t::equal || shape == ir::vector_shape_t::reduce || row.opcode == ir::opcode_t::matrix_determinant)
            {
                _write(state, emitted.a, row.first_result);
            }
            return !state->refused;
        }

        // A span's operation (005/07 R23, R28): its rows, every access a reference in a register. Made: `span_make` or
        // `span_slice`, a `_mutable` one for a writable span; a make's source's record in the second word above the
        // low byte, a slice's bounds' registers in the second word as `string_slice`'s, unsigned bounds flagged; its
        // length by `span_length`; a scalar element through `span_element` or `span_element_mutable` into the access's
        // register of its own (the allocation's), then `load_through` or `store_through` at offset 0.
        // A function value's make (006/01 R1, R5): its slot's reference in `a`, its function's index in the second
        // word, and its captures slot's reference in `b` when its function takes one.
        static bool _function_make(_function_state_t *state, const ir::instruction_t &row)
        {
            uint32_t value = state->access_feeds.data[row.first_access];
            bool captures = row.access_count == 2;
            uint32_t held = captures ? state->access_feeds.data[row.first_access + 1] : _NONE;
            bytecode::instruction_t emitted = {.opcode = captures ? bytecode::opcode_t::function_make_captures : bytecode::opcode_t::function_make, .a = _register(state, value), .b = captures ? _register(state, held) : uint8_t{0},
                                               .c = 0, .d = 0, .word = row.immediate};
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            _read(state, emitted.a, value);
            if (captures)
            {
                _read(state, emitted.b, held);
            }
            return !state->refused;
        }

        // An interface value's make (006/02 R1, R2): its slot's reference in `a`; the held struct's reference in `b`
        // for `interface_make`, or the held scalar's register for `interface_make_scalar`; its method table, made at
        // its first make, in the second word.
        static bool _interface_make(_function_state_t *state, const ir::instruction_t &row)
        {
            uint32_t table = 0;
            if (!_method_table(state, row.immediate, &table))
            {
                state->refused = !state->records_past && !state->faulted;
                return false;
            }
            uint32_t value = state->access_feeds.data[row.first_access];
            bool scalar = row.opcode == ir::opcode_t::interface_make_value;
            // A held scalar by its feed, a constant's the register allocation loaded it into.
            uint32_t held = scalar ? state->feeds.data[row.first_operand] : state->access_feeds.data[row.first_access + 1];
            bytecode::instruction_t emitted = {.opcode = scalar ? bytecode::opcode_t::interface_make_scalar : bytecode::opcode_t::interface_make, .a = _register(state, value), .b = _register(state, held), .c = 0, .d = 0, .word = table};
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            _read(state, emitted.a, value);
            _read(state, emitted.b, held);
            return !state->refused;
        }

        static bool _span_operation(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            uint32_t leaf = 0;
            ir::type_t type = ir::access_type(state->ir, function, function->accesses.data[row.first_access], &leaf);
            uint32_t record = 0;
            if (!_record_of(state, type, &record))
            {
                state->refused = true;
                return false;
            }
            uint32_t span = state->access_feeds.data[row.first_access];
            bool writable = row.immediate != 0;
            if (row.opcode == ir::opcode_t::span_make || row.opcode == ir::opcode_t::span_slice)
            {
                uint32_t source = state->access_feeds.data[row.first_access + 1];
                bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::extended, .a = _register(state, span), .b = _register(state, source), .c = 0, .d = 0, .word = 0};
                uint32_t bounds[2] = {_NONE, _NONE};
                if (row.opcode == ir::opcode_t::span_make)
                {
                    ir::type_t made_from = ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &leaf);
                    uint32_t source_record = 0;
                    if (!_record_of(state, made_from, &source_record))
                    {
                        state->refused = true;
                        return false;
                    }
                    emitted.opcode = writable ? bytecode::opcode_t::span_make_mutable : bytecode::opcode_t::span_make;
                    emitted.word = source_record << 8;
                }
                else
                {
                    bounds[0] = _feed(state, row, 0);
                    bounds[1] = _feed(state, row, 1);
                    bool unsigned_bounds = !ir::is_signed(function->values.data[function->operands.data[row.first_operand]._value].type);
                    emitted.opcode = writable ? bytecode::opcode_t::span_slice_mutable : bytecode::opcode_t::span_slice;
                    emitted.word = uint32_t{_register(state, bounds[0])} | uint32_t{_register(state, bounds[1])} << 8 | (unsigned_bounds ? 1u : 0u) << 17;
                }
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, span);
                _read(state, emitted.b, source);
                for (uint32_t bound : bounds)
                {
                    if (bound != _NONE)
                    {
                        _read(state, _register(state, bound), bound);
                    }
                }
                return !state->refused;
            }
            if (row.opcode == ir::opcode_t::span_length)
            {
                bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::span_length, .a = _register(state, row.first_result), .b = _register(state, span), .c = 0, .d = 0, .word = 0};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.b, span);
                _write(state, emitted.a, row.first_result);
                return !state->refused;
            }
            // A scalar element: its reference into the access's own register, the span read from its parameter's
            // address, the only span an element is read through (the IR verifier's, R27: a caller's own span is made,
            // sliced and passed alone).
            const ir::access_t &access = function->accesses.data[row.first_access];
            PYCO_SCRIPT_ASSERT(function->slots.data[access.slot].kind == ir::slot_kind_t::parameter, "a span's element read through its parameter (R27)");
            uint32_t source = state->slot_address.data[access.slot];
            uint32_t index = _feed(state, row, 0);
            bool store = row.opcode == ir::opcode_t::span_store;
            ir::type_t element = ir::span_element(state->ir, type);
            bytecode::instruction_t reached = {.opcode = store ? bytecode::opcode_t::span_element_mutable : bytecode::opcode_t::span_element, .a = _register(state, span), .b = _register(state, source), .c = _register(state, index), .d = 0,
                                               .word = record << 8};
            if (!_put(state, reached, row.range))
            {
                return false;
            }
            _read(state, reached.b, source);
            _read(state, reached.c, index);
            _write(state, reached.a, span);
            uint8_t scalar = static_cast<uint8_t>(type_of(element));
            if (store)
            {
                uint32_t value = _feed(state, row, 1);
                bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::store_through, .a = _register(state, value), .b = _register(state, span), .c = scalar, .d = 0, .word = 0};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, value);
                _read(state, emitted.b, span);
                return !state->refused;
            }
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::load_through, .a = _register(state, row.first_result), .b = _register(state, span), .c = scalar, .d = 0, .word = 0};
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            _read(state, emitted.b, span);
            _write(state, emitted.a, row.first_result);
            return !state->refused;
        }

        // A fixed array's operation (005/06 R2): its bytecode row, every access a reference in a register, the fixed
        // array's and an element slot's; the array's record named in it, above a scalar row's element type, as its
        // index and its value are fed in registers.
        static bool _fixed_operation(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint32_t feeds[2] = {state->access_feeds.data[row.first_access], row.access_count > 1 ? state->access_feeds.data[row.first_access + 1] : _NONE};
            uint32_t fixed_access = form == ir::form_t::fixed_record_load || form == ir::form_t::fixed_slice ? 1 : 0;
            uint32_t leaf = 0;
            ir::type_t fixed = ir::access_type(state->ir, function, function->accesses.data[row.first_access + fixed_access], &leaf);
            ir::type_t element = ir::fixed_element(state->ir, fixed);
            uint32_t record = 0;
            if (!_record_of(state, fixed, &record))
            {
                state->refused = true;
                return false;
            }
            uint32_t type = ir::is_structure(element) ? 0u : static_cast<uint32_t>(type_of(element));
            uint32_t operands[2] = {row.operand_count > 0 ? _feed(state, row, 0) : _NONE, row.operand_count > 1 ? _feed(state, row, 1) : _NONE};
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::extended, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            if (_fixed_index_folds(state, row))
            {
                // A constant index inside the array, folded to its element's offset through the array's reference.
                uint64_t index = function->values.data[function->operands.data[row.first_operand]._value].bits;
                uint32_t offset = static_cast<uint32_t>(index * bytecode::scalar_layout(type_of(element)).size);
                bool load = form == ir::form_t::fixed_load;
                emitted = load ? bytecode::instruction_t{.opcode = bytecode::opcode_t::load_through, .a = _register(state, row.first_result), .b = _register(state, feeds[0]), .c = static_cast<uint8_t>(type), .d = 0, .word = offset}
                               : bytecode::instruction_t{.opcode = bytecode::opcode_t::store_through, .a = _register(state, operands[1]), .b = _register(state, feeds[0]), .c = static_cast<uint8_t>(type), .d = 0, .word = offset};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                if (!load)
                {
                    _read(state, emitted.a, operands[1]);
                }
                _read(state, emitted.b, feeds[0]);
                if (load)
                {
                    _write(state, emitted.a, row.first_result);
                }
                return !state->refused;
            }
            switch (form)
            {
            case ir::form_t::fixed_load:
                emitted = {.opcode = bytecode::opcode_t::fixed_load, .a = _register(state, row.first_result), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = type | record << 8};
                break;
            case ir::form_t::fixed_store:
                emitted = {.opcode = bytecode::opcode_t::fixed_store, .a = _register(state, operands[1]), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = type | record << 8};
                break;
            case ir::form_t::fixed_record_load:
                emitted = {.opcode = bytecode::opcode_t::fixed_load_record, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = _register(state, operands[0]), .d = 0, .word = record << 8};
                break;
            case ir::form_t::fixed_fill:
                emitted = {.opcode = bytecode::opcode_t::fixed_fill, .a = _register(state, feeds[0]), .b = _register(state, operands[0]), .c = 0, .d = 0, .word = type | record << 8};
                break;
            case ir::form_t::fixed_record_fill:
                emitted = {.opcode = bytecode::opcode_t::fixed_fill_record, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = 0, .d = 0, .word = record << 8};
                break;
            case ir::form_t::fixed_slice:
                // The `[]T` made, the fixed array, the first index, and the end in the second word (AQ184).
                emitted = {.opcode = bytecode::opcode_t::fixed_slice, .a = _register(state, feeds[0]), .b = _register(state, feeds[1]), .c = _register(state, operands[0]), .d = 0,
                           .word = uint32_t{_register(state, operands[1])} | record << 8};
                break;
            default: // fixed_record_store
                emitted = {.opcode = bytecode::opcode_t::fixed_store_record, .a = _register(state, feeds[1]), .b = _register(state, feeds[0]), .c = _register(state, operands[0]), .d = 0, .word = record << 8};
                break;
            }
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            // Its reads in the order its format lists them (bytecode::registers_of): a store's value, or its element's
            // place, first, then the array and the index; a load's accesses, then its index; a slice's, then its
            // bounds.
            uint32_t reads[4] = {};
            uint32_t read_count = 0;
            if (form == ir::form_t::fixed_store || form == ir::form_t::fixed_record_store)
            {
                reads[read_count++] = form == ir::form_t::fixed_store ? operands[1] : feeds[1];
                reads[read_count++] = feeds[0];
                reads[read_count++] = operands[0];
            }
            else
            {
                for (uint32_t index = 0; index < row.access_count && index < 2; index++)
                {
                    reads[read_count++] = feeds[index];
                }
                for (uint32_t index = 0; index < row.operand_count && index < 2; index++)
                {
                    reads[read_count++] = operands[index];
                }
            }
            for (uint32_t index = 0; index < read_count; index++)
            {
                _read(state, _register(state, reads[index]), reads[index]);
            }
            if (form == ir::form_t::fixed_load)
            {
                _write(state, emitted.a, row.first_result);
            }
            return !state->refused;
        }

        // 09's other methods (005/06-2c): a dynamic array's `array_call` row, its method the second word's low byte,
        // or `insert`'s and `reserve`'s rows of their own, each naming its element's type or record; a fixed array's
        // five rows, each naming the fixed record. Every access a reference in a register, a scalar's value, an index
        // and a count fed in registers; a record element's value a reference to its slot.
        static bool _array_method(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            ir::opcode_t opcode = row.opcode;
            uint32_t feeds[3] = {_NONE, _NONE, _NONE};
            for (uint32_t index = 0; index < row.access_count && index < 3; index++)
            {
                feeds[index] = state->access_feeds.data[row.first_access + index];
            }
            uint32_t operands[2] = {row.operand_count > 0 ? _feed(state, row, 0) : _NONE, row.operand_count > 1 ? _feed(state, row, 1) : _NONE};
            bool destination = opcode == ir::opcode_t::array_last || opcode == ir::opcode_t::array_index_of || opcode == ir::opcode_t::array_reversed || (opcode == ir::opcode_t::array_remove && row.access_count == 2);
            uint32_t array_access = destination ? 1 : 0;
            uint32_t leaf = 0;
            ir::type_t array = ir::access_type(state->ir, function, function->accesses.data[row.first_access + array_access], &leaf);
            bool fixed = ir::is_fixed(state->ir, array);
            ir::type_t element = fixed ? ir::fixed_element(state->ir, array) : ir::array_element(state->ir, array);
            bool record = ir::is_structure(element);
            uint32_t element_record = 0;
            uint32_t fixed_record = 0;
            if ((record && !_record_of(state, element, &element_record)) || (fixed && !_record_of(state, array, &fixed_record)))
            {
                state->refused = true;
                return false;
            }
            uint32_t type = record ? 0u : static_cast<uint32_t>(type_of(element));
            // The values in a, b and the third register, `_NONE` where the row reads none; `a` a result where it is
            // one.
            uint32_t values[3] = {_NONE, _NONE, _NONE};
            bool writes_a = false;
            bytecode::array_method_t method = bytecode::array_method_t::clear;
            uint32_t above = 0; // a dynamic array_call's bits above its third register: a type or `last`'s record
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::array_call, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            switch (opcode)
            {
            case ir::opcode_t::array_last:
            {
                uint32_t optional = 0;
                if (!_record_of(state, ir::access_type(state->ir, function, function->accesses.data[row.first_access], &leaf), &optional))
                {
                    state->refused = true;
                    return false;
                }
                method = bytecode::array_method_t::last;
                values[0] = feeds[0];
                values[1] = feeds[1];
                above = optional;
                break;
            }
            case ir::opcode_t::array_insert:
                emitted.opcode = record ? bytecode::opcode_t::array_insert_record : bytecode::opcode_t::array_insert;
                values[0] = feeds[0];
                values[1] = record ? feeds[1] : operands[1];
                values[2] = operands[0];
                emitted.word = (record ? element_record : type) << 8;
                break;
            case ir::opcode_t::array_remove:
                method = record ? bytecode::array_method_t::remove_record : bytecode::array_method_t::remove;
                values[0] = record ? feeds[0] : row.first_result;
                values[1] = record ? feeds[1] : feeds[0];
                values[2] = operands[0];
                writes_a = !record;
                above = record ? 0u : type << 8;
                break;
            case ir::opcode_t::array_clear:
                method = bytecode::array_method_t::clear;
                values[0] = feeds[0];
                break;
            case ir::opcode_t::array_reserve:
            {
                ir::type_t count = function->values.data[function->operands.data[row.first_operand]._value].type;
                emitted.opcode = record ? bytecode::opcode_t::array_reserve_record : bytecode::opcode_t::array_reserve;
                values[0] = feeds[0];
                values[1] = operands[0];
                emitted.word = (ir::is_signed(count) ? 0u : bytecode::RESERVE_UNSIGNED) | (record ? element_record : type) << 8;
                break;
            }
            case ir::opcode_t::array_contains:
                method = bytecode::array_method_t::contains;
                emitted.opcode = bytecode::opcode_t::fixed_contains;
                values[0] = row.first_result;
                values[1] = feeds[0];
                values[2] = record ? feeds[1] : operands[0];
                writes_a = true;
                break;
            case ir::opcode_t::array_index_of:
                method = bytecode::array_method_t::index_of;
                emitted.opcode = bytecode::opcode_t::fixed_index_of;
                values[0] = feeds[0];
                values[1] = feeds[1];
                values[2] = record ? feeds[2] : operands[0];
                break;
            case ir::opcode_t::array_sort:
                method = bytecode::array_method_t::sort;
                emitted.opcode = bytecode::opcode_t::fixed_sort;
                values[0] = feeds[0];
                break;
            case ir::opcode_t::array_sort_by:
                // The array, then a reference to its keys' array (006/01 R13).
                method = bytecode::array_method_t::sort_by;
                emitted.opcode = bytecode::opcode_t::fixed_sort_by;
                values[0] = feeds[0];
                values[1] = feeds[1];
                break;
            case ir::opcode_t::array_reversed:
                method = bytecode::array_method_t::reversed;
                emitted.opcode = bytecode::opcode_t::fixed_reversed;
                values[0] = feeds[0];
                values[1] = feeds[1];
                break;
            default: // array_swap
                method = bytecode::array_method_t::swap;
                emitted.opcode = bytecode::opcode_t::fixed_swap;
                values[0] = feeds[0];
                values[1] = operands[0];
                values[2] = operands[1];
                break;
            }
            uint8_t registers[3] = {};
            for (uint32_t index = 0; index < 3; index++)
            {
                registers[index] = values[index] == _NONE ? uint8_t{0} : _register(state, values[index]);
            }
            emitted.a = registers[0];
            emitted.b = registers[1];
            bool own_row = opcode == ir::opcode_t::array_insert || opcode == ir::opcode_t::array_reserve;
            if (fixed)
            {
                // `opcode` set above to the fixed row of the method; its third register `c`, its record above.
                emitted.c = registers[2];
                emitted.word = fixed_record << 8;
            }
            else if (own_row)
            {
                emitted.c = registers[2];
            }
            else
            {
                emitted.opcode = bytecode::opcode_t::array_call;
                emitted.word = static_cast<uint32_t>(method) | (method == bytecode::array_method_t::last ? above << 8 : uint32_t{registers[2]} << 8 | above << 8);
            }
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            // Its reads in the order its format lists them (bytecode::registers_of): a, b, then the third.
            for (uint32_t index = 0; index < 3; index++)
            {
                if (values[index] != _NONE && !(index == 0 && writes_a))
                {
                    _read(state, registers[index], values[index]);
                }
            }
            if (writes_a)
            {
                _write(state, registers[0], row.first_result);
            }
            return !state->refused;
        }

        // 09's `sum`, `min`, `max` and `fill` over a whole array, fixed array or span (plans/008-speed 06 V7): one row,
        // which names the collection's record, and a scalar element's type for a sum or a fill of scalars. Each access
        // is a reference in a register; a sum of numbers writes one, and a scalar filled with is read from one.
        static bool _whole_method(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            const bool fills = row.opcode == ir::opcode_t::array_fill;
            const bool sums = row.opcode == ir::opcode_t::array_sum;
            uint32_t leaf = 0;
            const uint32_t collection_access = fills || row.access_count == 1 ? 0 : 1;
            const ir::type_t collection = ir::access_type(state->ir, function, function->accesses.data[row.first_access + collection_access], &leaf);
            const ir::type_t element = ir::is_fixed(state->ir, collection)  ? ir::fixed_element(state->ir, collection)
                                       : ir::is_span(state->ir, collection) ? ir::span_element(state->ir, collection)
                                                                            : ir::array_element(state->ir, collection);
            const bool record = ir::is_structure(element);
            uint32_t named = 0;
            if (!_record_of(state, collection, &named))
            {
                state->refused = true;
                return false;
            }
            const bool writes_a = sums && !record;
            const uint32_t first = state->access_feeds.data[row.first_access];
            const uint32_t values[2] = {writes_a ? row.first_result : first, writes_a ? first : fills && !record ? _feed(state, row, 0) : state->access_feeds.data[row.first_access + 1]};
            const uint8_t registers[2] = {_register(state, values[0]), _register(state, values[1])};
            const uint32_t type = !record && (sums || fills) ? static_cast<uint32_t>(type_of(element)) : 0;
            const bytecode::opcode_t opcode = sums    ? (record ? bytecode::opcode_t::whole_sum_record : bytecode::opcode_t::whole_sum)
                                              : fills ? (record ? bytecode::opcode_t::whole_fill_record : bytecode::opcode_t::whole_fill)
                                              : row.opcode == ir::opcode_t::array_least ? bytecode::opcode_t::whole_least
                                                                                        : bytecode::opcode_t::whole_greatest;
            if (!_put(state, {.opcode = opcode, .a = registers[0], .b = registers[1], .c = 0, .d = 0, .word = type | named << 8}, row.range))
            {
                return false;
            }
            for (uint32_t index = writes_a ? 1 : 0; index < 2; index++)
            {
                _read(state, registers[index], values[index]);
            }
            if (writes_a)
            {
                _write(state, registers[0], row.first_result);
            }
            return !state->refused;
        }

        // A map's operation (005/07, operations.inc), as its row (opcodes.inc): the IR's accesses, a destination
        // written whole first, then the map, then a record key's and a record value's slots, and its operands, a scalar
        // key, a scalar value and a position, placed in a, b and c as the row reads them; the map's record above the
        // second word's low byte, and a scalar key's or value's type in it for `map_key_at` and `map_value_at`.
        static bool _map_operation(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::function_t *function = state->function;
            ir::opcode_t opcode = row.opcode;
            uint32_t feeds[4] = {_NONE, _NONE, _NONE, _NONE};
            for (uint32_t index = 0; index < row.access_count && index < 4; index++)
            {
                feeds[index] = state->access_feeds.data[row.first_access + index];
            }
            uint32_t operands[2] = {row.operand_count > 0 ? _feed(state, row, 0) : _NONE, row.operand_count > 1 ? _feed(state, row, 1) : _NONE};
            bool destination = opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_keys || opcode == ir::opcode_t::map_values ||
                               ((opcode == ir::opcode_t::map_key_at || opcode == ir::opcode_t::map_value_at) && row.access_count == 2);
            uint32_t map_access = destination ? 1 : 0;
            uint32_t leaf = 0;
            ir::type_t map = ir::access_type(state->ir, function, function->accesses.data[row.first_access + map_access], &leaf);
            ir::type_t key = ir::map_key(state->ir, map);
            ir::type_t value = ir::map_value(state->ir, map);
            uint32_t record = 0;
            if (!_record_of(state, map, &record))
            {
                state->refused = true;
                return false;
            }
            // The key's and the value's places: a slot's reference, the next access, or a scalar's operand, the next.
            uint32_t access = map_access + 1;
            uint32_t operand = 0;
            uint32_t key_value = _NONE;
            uint32_t value_value = _NONE;
            if (opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_contains || opcode == ir::opcode_t::map_insert || opcode == ir::opcode_t::map_find)
            {
                key_value = ir::is_structure(key) ? feeds[access++] : operands[operand++];
            }
            if (opcode == ir::opcode_t::map_insert)
            {
                value_value = ir::is_structure(value) ? feeds[access++] : operands[operand++];
            }
            uint32_t values[3] = {_NONE, _NONE, _NONE};
            bool writes_a = false;
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::map_lookup, .a = 0, .b = 0, .c = 0, .d = 0, .word = record << 8};
            switch (opcode)
            {
            case ir::opcode_t::map_length:
                emitted.opcode = bytecode::opcode_t::map_length;
                values[0] = row.first_result;
                values[1] = feeds[0];
                writes_a = true;
                break;
            case ir::opcode_t::map_lookup:
            case ir::opcode_t::map_remove:
                emitted.opcode = opcode == ir::opcode_t::map_lookup ? bytecode::opcode_t::map_lookup : bytecode::opcode_t::map_remove;
                values[0] = feeds[0];
                values[1] = feeds[1];
                values[2] = key_value;
                break;
            case ir::opcode_t::map_insert:
                emitted.opcode = bytecode::opcode_t::map_insert;
                values[0] = feeds[0];
                values[1] = key_value;
                values[2] = value_value;
                break;
            case ir::opcode_t::map_contains:
            case ir::opcode_t::map_find:
                // `map_find` the key's live position or -1 (R20), as `map_contains` its presence.
                emitted.opcode = opcode == ir::opcode_t::map_find ? bytecode::opcode_t::map_find : bytecode::opcode_t::map_contains;
                values[0] = row.first_result;
                values[1] = feeds[0];
                values[2] = key_value;
                writes_a = true;
                break;
            case ir::opcode_t::map_clear:
                emitted.opcode = bytecode::opcode_t::map_clear;
                values[0] = feeds[0];
                break;
            case ir::opcode_t::map_own:
                // A reference loop's map made its own before its first position (005/07 R7).
                emitted.opcode = bytecode::opcode_t::map_own;
                values[0] = feeds[0];
                break;
            case ir::opcode_t::map_value_store:
                // Its scalar value written back at a live position (R7): the map, the position, the value.
                emitted.opcode = bytecode::opcode_t::map_value_store;
                values[0] = feeds[0];
                values[1] = operands[0];
                values[2] = operands[1];
                break;
            case ir::opcode_t::map_keys:
            case ir::opcode_t::map_values:
                emitted.opcode = opcode == ir::opcode_t::map_keys ? bytecode::opcode_t::map_keys : bytecode::opcode_t::map_values;
                values[0] = feeds[0];
                values[1] = feeds[1];
                break;
            case ir::opcode_t::map_next:
                emitted.opcode = bytecode::opcode_t::map_next;
                values[0] = row.first_result;
                values[1] = feeds[0];
                values[2] = operands[0];
                writes_a = true;
                break;
            default: // map_key_at, map_value_at
            {
                bool is_key = opcode == ir::opcode_t::map_key_at;
                ir::type_t part = is_key ? key : value;
                values[1] = feeds[map_access];
                values[2] = operands[0];
                if (destination)
                {
                    emitted.opcode = is_key ? bytecode::opcode_t::map_key_at_record : bytecode::opcode_t::map_value_at_record;
                    values[0] = feeds[0];
                }
                else
                {
                    emitted.opcode = is_key ? bytecode::opcode_t::map_key_at : bytecode::opcode_t::map_value_at;
                    emitted.word |= static_cast<uint32_t>(type_of(part));
                    values[0] = row.first_result;
                    writes_a = true;
                }
                break;
            }
            }
            uint8_t registers[3] = {};
            for (uint32_t index = 0; index < 3; index++)
            {
                registers[index] = values[index] == _NONE ? uint8_t{0} : _register(state, values[index]);
            }
            emitted.a = registers[0];
            emitted.b = registers[1];
            emitted.c = registers[2];
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            // Its reads in the order its format lists them (bytecode::registers_of): a, b, then c.
            for (uint32_t index = 0; index < 3; index++)
            {
                if (values[index] != _NONE && !(index == 0 && writes_a))
                {
                    _read(state, registers[index], values[index]);
                }
            }
            if (writes_a)
            {
                _write(state, registers[0], row.first_result);
            }
            return !state->refused;
        }

        // A slot operation (plans/005-data 01 R4, R17): a memory slot's field by its frame offset, a parameter's or a
        // result's through its address, and the whole-slot rows through references.
        static bool _memory(_function_state_t *state, uint32_t instruction)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = _instruction(state, instruction);
            const ir::access_t &access = function->accesses.data[row.first_access];
            uint32_t feed = state->access_feeds.data[row.first_access];
            uint32_t offset = static_cast<uint32_t>(_path_offset(state, access));
            bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::extended, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            uint32_t record = 0;
            switch (ir::operation_info(row.opcode).form)
            {
            case ir::form_t::array_measure:
            case ir::form_t::array_load:
            case ir::form_t::array_store:
            case ir::form_t::array_push:
            case ir::form_t::array_pop:
            case ir::form_t::array_slice:
            case ir::form_t::array_record_load:
            case ir::form_t::array_record_store:
            case ir::form_t::array_record_push:
            case ir::form_t::array_record_pop:
            case ir::form_t::array_split:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _array_operation(state, row);
            case ir::form_t::fixed_load:
            case ir::form_t::fixed_store:
            case ir::form_t::fixed_record_load:
            case ir::form_t::fixed_record_store:
            case ir::form_t::fixed_fill:
            case ir::form_t::fixed_record_fill:
            case ir::form_t::fixed_slice:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _fixed_operation(state, row);
            case ir::form_t::array_call:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return ir::is_whole_method(row.opcode) ? _whole_method(state, row) : _array_method(state, row);
            case ir::form_t::map_call:
            case ir::form_t::map_measure:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _map_operation(state, row);
            case ir::form_t::element_reference:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _element_reference(state, row);
            case ir::form_t::span_call:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _span_operation(state, row);
            case ir::form_t::function_make:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _function_make(state, row);
            case ir::form_t::interface_make:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _interface_make(state, row);
            case ir::form_t::vector_call:
                PYCO_SCRIPT_UNUSED(offset);
                PYCO_SCRIPT_UNUSED(emitted);
                return _vector_operation(state, row);
            case ir::form_t::load:
            {
                uint8_t type = static_cast<uint8_t>(type_of(function->values.data[row.first_result].type));
                if (state->slot_case.data[access.slot] != _NONE)
                {
                    offset = bytecode::case_load_word(_case_load(state, state->slot_case.data[access.slot], access));
                    emitted = {.opcode = bytecode::opcode_t::load_case, .a = _register(state, row.first_result), .b = _register(state, feed), .c = type, .d = 0, .word = offset};
                    if (!_put(state, emitted, row.range))
                    {
                        return false;
                    }
                    _read(state, emitted.b, feed);
                    _write(state, emitted.a, row.first_result);
                    return !state->refused;
                }
                emitted = feed == _NONE ? bytecode::instruction_t{.opcode = bytecode::opcode_t::load_frame, .a = _register(state, row.first_result), .b = type, .c = 0, .d = 0, .word = state->slot_offset.data[access.slot] + offset}
                                        : bytecode::instruction_t{.opcode = bytecode::opcode_t::load_through, .a = _register(state, row.first_result), .b = _register(state, feed), .c = type, .d = 0, .word = offset};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                if (feed != _NONE)
                {
                    _read(state, emitted.b, feed);
                }
                _write(state, emitted.a, row.first_result);
                return !state->refused;
            }
            case ir::form_t::store:
            {
                uint32_t value = _feed(state, row, 0);
                uint8_t type = static_cast<uint8_t>(type_of(function->values.data[function->operands.data[row.first_operand]._value].type));
                emitted = feed == _NONE ? bytecode::instruction_t{.opcode = bytecode::opcode_t::store_frame, .a = _register(state, value), .b = type, .c = 0, .d = 0, .word = state->slot_offset.data[access.slot] + offset}
                                        : bytecode::instruction_t{.opcode = bytecode::opcode_t::store_through, .a = _register(state, value), .b = _register(state, feed), .c = type, .d = 0, .word = offset};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, value);
                if (feed != _NONE)
                {
                    _read(state, emitted.b, feed);
                }
                return !state->refused;
            }
            case ir::form_t::copy_constant:
            {
                uint32_t constant = 0;
                if (!_constant_of(state, row.immediate, &constant))
                {
                    state->refused = true;
                    return false;
                }
                if (!_put(state, {.opcode = bytecode::opcode_t::copy_constant, .a = _register(state, feed), .b = 0, .c = 0, .d = 0, .word = constant}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                return !state->refused;
            }
            default:
                break;
            }
            if (!_record_of(state, ir::access_type(state->ir, function, access, &record), &record))
            {
                state->refused = true;
                return false;
            }
            switch (ir::operation_info(row.opcode).form)
            {
            case ir::form_t::zero:
                if (!_put(state, {.opcode = bytecode::opcode_t::zero, .a = _register(state, feed), .b = 0, .c = 0, .d = 0, .word = record << 8}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                return !state->refused;
            case ir::form_t::copy:
            case ir::form_t::move:
            {
                // A copy of strings whose source slot is read by nothing after it moves them instead (005/05 R2, R19):
                // a by-value argument's last use among them, its counts unchanged.
                uint32_t source = state->access_feeds.data[row.first_access + 1];
                bool moved = row.opcode == ir::opcode_t::move || _moves_source(state, row);
                PYCO_SCRIPT_UNUSED(_record_of(state, ir::access_type(state->ir, function, access, &record), &record));
                if (!_put(state, {.opcode = moved ? bytecode::opcode_t::move_record : bytecode::opcode_t::copy, .a = _register(state, feed), .b = _register(state, source), .c = 0, .d = 0, .word = record << 8}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                _read(state, _register(state, source), source);
                return !state->refused;
            }
            case ir::form_t::append:
            case ir::form_t::join:
            case ir::form_t::slice:
            {
                // A string's writes (005/05): `a` written, the others read, a slice's offsets in its second word.
                uint32_t second = state->access_feeds.data[row.first_access + 1];
                uint32_t third = row.access_count > 2 ? state->access_feeds.data[row.first_access + 2] : _NONE;
                bytecode::instruction_t written = {.opcode = bytecode::opcode_t::string_append, .a = _register(state, feed), .b = _register(state, second), .c = 0, .d = 0, .word = 0};
                uint32_t first_offset = _NONE;
                uint32_t last_offset = _NONE;
                if (row.opcode == ir::opcode_t::string_join)
                {
                    written.opcode = bytecode::opcode_t::string_join;
                    written.c = _register(state, third);
                }
                else if (row.opcode == ir::opcode_t::string_slice)
                {
                    first_offset = _feed(state, row, 0);
                    last_offset = _feed(state, row, 1);
                    written.opcode = bytecode::opcode_t::string_slice;
                    written.word = uint32_t{_register(state, first_offset)} | uint32_t{_register(state, last_offset)} << 8 | (row.immediate == 1 ? bytecode::SLICE_INCLUSIVE : 0u) | _slice_signedness(function, row);
                }
                if (!_put(state, written, row.range))
                {
                    return false;
                }
                _read(state, written.a, feed);
                _read(state, written.b, second);
                if (third != _NONE)
                {
                    _read(state, written.c, third);
                }
                if (first_offset != _NONE)
                {
                    _read(state, _register(state, first_offset), first_offset);
                    _read(state, _register(state, last_offset), last_offset);
                }
                return !state->refused;
            }
            case ir::form_t::text:
            {
                // A value's text form appended (005/05 R25, R27): `string_call`'s `text`, by the format of its text
                // type's form and its specifier, its value a reference in a register or a scalar's register. Neither
                // the forms nor the formats pass what 24 bits name here: generate() holds the IR's counts to it first,
                // and every record a form names is a slot's, made by the allocation.
                uint32_t form = 0;
                uint32_t format = 0;
                if (!_text_form_of(state, row.immediate, &form) || bytecode::add_text_format(state->builder, form, ir::unpack_specifier(row.specifier), &format) != bytecode::built_t::kept)
                {
                    state->refused = !state->faulted;
                    return false;
                }
                uint32_t value = row.access_count == 2 ? state->access_feeds.data[row.first_access + 1] : _feed(state, row, 0);
                bytecode::instruction_t written = {.opcode = bytecode::opcode_t::string_call, .a = _register(state, feed), .b = _register(state, value), .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::text) | format << 8};
                if (!_put(state, written, row.range))
                {
                    return false;
                }
                _read(state, written.a, feed);
                _read(state, written.b, value);
                return !state->refused;
            }
            case ir::form_t::measure:
            case ir::form_t::byte:
            case ir::form_t::decode:
            {
                // A string's reads: its length, the byte at an offset, or a step's code point or next offset.
                bytecode::opcode_t opcode = row.opcode == ir::opcode_t::string_length ? bytecode::opcode_t::string_length
                                            : row.opcode == ir::opcode_t::string_byte ? bytecode::opcode_t::string_byte
                                            : row.opcode == ir::opcode_t::string_decode ? bytecode::opcode_t::string_decode
                                                                                        : bytecode::opcode_t::string_next;
                uint32_t at = row.operand_count > 0 ? _feed(state, row, 0) : _NONE;
                bytecode::instruction_t read = {.opcode = opcode, .a = _register(state, row.first_result), .b = _register(state, feed), .c = at == _NONE ? uint8_t{0} : _register(state, at), .d = 0, .word = 0};
                if (!_put(state, read, row.range))
                {
                    return false;
                }
                _read(state, read.b, feed);
                if (at != _NONE)
                {
                    _read(state, read.c, at);
                }
                _write(state, read.a, row.first_result);
                return !state->refused;
            }
            case ir::form_t::make_case_of:
            {
                // An enum's case, or an optional's `some`, of its one scalar (plans/008-speed 02 S15): the row's words
                // say what it needs of the layout, the enum's size, or its record where what stood there is let go of.
                uint32_t leaf = 0;
                const ir::type_t made = ir::access_type(state->ir, function, access, &leaf);
                const bool some = ir::is_optional(state->ir, made);
                const uint32_t value = _feed(state, row, 0);
                const bytecode::type_t type = type_of(function->values.data[function->operands.data[row.first_operand]._value].type);
                const bool counts = ir::holds_strings(state->ir, made);
                const uint32_t whole = counts ? record : static_cast<uint32_t>(_layout_of(state, made).size);
                emitted = {.opcode = bytecode::opcode_t::make_case_of, .a = _register(state, feed), .b = _register(state, value), .c = bytecode::case_make_layout(some ? 0 : _payload_offset(state, made, row.immediate), type, counts), .d = 0, .word = whole << 8 | row.immediate};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, feed);
                _read(state, emitted.b, value);
                return !state->refused;
            }
            case ir::form_t::make_case:
            case ir::form_t::unpack_case:
            {
                // The case named by its payload's record (005/03 R9, C6): a make's second access, an unpack's first.
                uint32_t source = state->access_feeds.data[row.first_access + 1];
                bool making = row.opcode == ir::opcode_t::make_case;
                uint32_t payload = record;
                if (making && !_record_of(state, ir::access_type(state->ir, function, function->accesses.data[row.first_access + 1], &payload), &payload))
                {
                    state->refused = true;
                    return false;
                }
                bytecode::opcode_t opcode = making ? bytecode::opcode_t::make_case : bytecode::opcode_t::unpack_case;
                if (!_put(state, {.opcode = opcode, .a = _register(state, feed), .b = _register(state, source), .c = 0, .d = 0, .word = payload << 8}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                _read(state, _register(state, source), source);
                return !state->refused;
            }
            case ir::form_t::find:
            case ir::form_t::trim:
            {
                // `find` and `trim` (005/05-2): `string_call`'s built-ins, writing `a`'s slot whole.
                bool trim = row.opcode == ir::opcode_t::string_trim;
                uint32_t text = state->access_feeds.data[row.first_access + 1];
                uint32_t sought = trim ? _NONE : state->access_feeds.data[row.first_access + 2];
                uint32_t word = trim ? static_cast<uint32_t>(bytecode::built_in_t::trim) : static_cast<uint32_t>(bytecode::built_in_t::find) | uint32_t{_register(state, sought)} << 8;
                if (!_put(state, {.opcode = bytecode::opcode_t::string_call, .a = _register(state, feed), .b = _register(state, text), .c = 0, .d = 0, .word = word}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                _read(state, _register(state, text), text);
                if (sought != _NONE)
                {
                    _read(state, _register(state, sought), sought);
                }
                return !state->refused;
            }
            case ir::form_t::strings_call:
            {
                // 22's functions (005-data 10 R5): `string_call`'s built-ins, writing `a`'s slot whole from `b`'s place
                // and `join`'s separator's in `c`, or `repeat`'s count in `c`, or a padding's width in `c` and fill in
                // `d`; a parser's `T`, its `?T`'s value's type, in `c`'s byte (10-2).
                core::strings_function_t code = static_cast<core::strings_function_t>(row.immediate);
                uint32_t source = state->access_feeds.data[row.first_access + 1];
                uint32_t third = code == core::strings_function_t::join ? state->access_feeds.data[row.first_access + 2] : (row.operand_count > 0 ? _feed(state, row, 0) : _NONE);
                uint32_t fourth = row.operand_count > 1 ? _feed(state, row, 1) : _NONE;
                uint32_t word = static_cast<uint32_t>(bytecode::strings_built_in(code));
                word |= third != _NONE ? uint32_t{_register(state, third)} << 8 : 0;
                word |= fourth != _NONE ? uint32_t{_register(state, fourth)} << 16 : 0;
                if (code == core::strings_function_t::parse_int || code == core::strings_function_t::parse_float)
                {
                    uint32_t leaf = 0;
                    ir::type_t optional = ir::access_type(state->ir, function, access, &leaf);
                    word |= static_cast<uint32_t>(type_of(ir::optional_value(state->ir, optional))) << 8;
                }
                if (!_put(state, {.opcode = bytecode::opcode_t::string_call, .a = _register(state, feed), .b = _register(state, source), .c = 0, .d = 0, .word = word}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                _read(state, _register(state, source), source);
                if (third != _NONE)
                {
                    _read(state, _register(state, third), third);
                }
                if (fourth != _NONE)
                {
                    _read(state, _register(state, fourth), fourth);
                }
                return !state->refused;
            }
            case ir::form_t::compare:
            {
                // `==` and `!=` by records, a string's by its bytes; a string's orderings by the condition (005/05).
                uint32_t other = state->access_feeds.data[row.first_access + 1];
                if (row.opcode == ir::opcode_t::string_contains || row.opcode == ir::opcode_t::string_starts_with || row.opcode == ir::opcode_t::string_ends_with)
                {
                    // 10's searches (005/05-2): `string_call`'s built-ins, writing their bool.
                    bytecode::built_in_t built_in = row.opcode == ir::opcode_t::string_contains      ? bytecode::built_in_t::contains
                                                    : row.opcode == ir::opcode_t::string_starts_with ? bytecode::built_in_t::starts_with
                                                                                                     : bytecode::built_in_t::ends_with;
                    uint32_t word = static_cast<uint32_t>(built_in) | uint32_t{_register(state, other)} << 8;
                    if (!_put(state, {.opcode = bytecode::opcode_t::string_call, .a = _register(state, row.first_result), .b = _register(state, feed), .c = 0, .d = 0, .word = word}, row.range))
                    {
                        return false;
                    }
                    _read(state, _register(state, feed), feed);
                    _read(state, _register(state, other), other);
                    _write(state, _register(state, row.first_result), row.first_result);
                    return !state->refused;
                }
                bytecode::opcode_t opcode = row.opcode == ir::opcode_t::equal_structures ? bytecode::opcode_t::equal_records : bytecode::opcode_t::not_equal_records;
                uint32_t word = record << 8;
                if (row.opcode != ir::opcode_t::equal_structures && row.opcode != ir::opcode_t::not_equal_structures)
                {
                    bytecode::string_condition_t condition = row.opcode == ir::opcode_t::string_less         ? bytecode::string_condition_t::less
                                                             : row.opcode == ir::opcode_t::string_less_equal ? bytecode::string_condition_t::less_equal
                                                             : row.opcode == ir::opcode_t::string_greater    ? bytecode::string_condition_t::greater
                                                                                                             : bytecode::string_condition_t::greater_equal;
                    opcode = bytecode::opcode_t::string_compare;
                    word = static_cast<uint32_t>(condition) << 8;
                }
                if (!_put(state, {.opcode = opcode, .a = _register(state, row.first_result), .b = _register(state, feed), .c = _register(state, other), .d = 0, .word = word}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, feed), feed);
                _read(state, _register(state, other), other);
                _write(state, _register(state, row.first_result), row.first_result);
                return !state->refused;
            }
            default:
                PYCO_SCRIPT_ASSERT(false, "a slot operation");
                return false;
            }
        }

        // A call whose function's rows stand here (plans/008-speed 03 T19): a row that asks its level and its step, or
        // where no row since the last one can end a run, by a trap or by its work, that one, which then asks for both
        // in their order.
        static bool _count_inlined(_function_state_t *state, const ir::instruction_t &row)
        {
            const ir::inlined_t &call = state->function->inlined.data[row.immediate];
            const uint32_t around = call.around == 0 ? 0 : state->inlined_calls.data[call.around];
            PYCO_SCRIPT_ASSERT(call.around == 0 || around != 0, "an inlined call counted before those in its rows");
            const bool joins = state->joined != _NONE && bytecode::counted_inlined(state->builder, state->joined) < UINT8_MAX;
            const uint32_t at = joins ? state->joined : bytecode::here(state->builder);
            const source::range_t range = call.around != 0 && state->ir->functions.data[state->function->inlined.data[call.around].callee].no_source ? source::range_t{} : call.range;
            const uint32_t index = bytecode::inlined_count(state->builder);
            if (bytecode::add_inlined(state->builder, call.callee, around, range, at) != bytecode::built_t::kept)
            {
                state->refused = true;
                return false;
            }
            state->inlined_calls.data[row.immediate] = index + 1;
            if (joins)
            {
                return true;
            }
            const uint32_t level = bytecode::inlined_level(state->builder, index);
            if (!_put(state, {.opcode = bytecode::opcode_t::call_inlined, .a = 1, .b = static_cast<uint8_t>(level), .c = 0, .d = 0, .word = index}, call.range))
            {
                return false;
            }
            state->joined = at;
            return true;
        }

        static bool _operation(_function_state_t *state, uint32_t instruction)
        {
            const ir::instruction_t &row = _instruction(state, instruction);
            _selection_t selection = _select(state, instruction);
            uint32_t result = row.first_result;
            switch (selection.shape)
            {
            case _shape_t::fused:
                return true; // emitted at its branch
            case _shape_t::step:
                if (row.opcode == ir::opcode_t::call_inlined)
                {
                    return _count_inlined(state, row);
                }
                return _put(state, {.opcode = bytecode::opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, row.range);
            case _shape_t::call:
                return _call(state, instruction);
            case _shape_t::memory:
                return _memory(state, instruction);
            case _shape_t::free:
            {
                uint32_t operand = _feed(state, row, 0);
                if (state->first_range.data[result] == _NONE)
                {
                    return true; // nothing reads it but by its operand's register (`_held_as`)
                }
                if (state->registers.data[operand] == state->registers.data[result])
                {
                    state->aliases.data[result] = state->aliases.data[operand]; // the same bits in the same register
                    return true;
                }
                return _move(state, _register(state, result), _register(state, operand), operand, result);
            }
            case _shape_t::immediate:
            {
                uint32_t operand = _feed(state, row, selection.immediate_slot == 0 ? 1 : 0);
                bytecode::instruction_t emitted = {.opcode = selection.opcode, .a = _register(state, result), .b = _register(state, operand), .c = 0, .d = 0, .word = selection.immediate};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.b, operand);
                _write(state, emitted.a, result);
                return !state->refused;
            }
            case _shape_t::coded:
            {
                // 21's coded rows (09 R17): `math_float32 a, b, c, d` with the function in the word's third byte,
                // each operand the function does not take register 0; `integer_division a, b, c` with the function in
                // the second byte and the kind in the third.
                uint32_t operands[3] = {_NONE, _NONE, _NONE};
                for (uint32_t slot = 0; slot < row.operand_count && slot < 3; slot++)
                {
                    operands[slot] = _feed(state, row, slot);
                }
                bool division = selection.opcode == bytecode::opcode_t::integer_division;
                bytecode::instruction_t emitted = {.opcode = selection.opcode, .a = _register(state, result), .b = _register(state, operands[0]), .c = 0, .d = 0, .word = 0};
                emitted.c = row.operand_count > 1 ? _register(state, operands[1]) : uint8_t{0};
                uint32_t d = row.operand_count > 2 ? _register(state, operands[2]) : 0;
                emitted.word = division ? selection.immediate << 8 : (d << 8 | selection.immediate << 16);
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.b, operands[0]);
                if (row.operand_count > 1)
                {
                    _read(state, emitted.c, operands[1]);
                }
                if (row.operand_count > 2)
                {
                    _read(state, static_cast<uint8_t>(d), operands[2]);
                }
                _write(state, emitted.a, result);
                return !state->refused;
            }
            case _shape_t::row:
                break;
            }
            const bytecode::opcode_info_t &info = bytecode::opcode_info(selection.opcode);
            uint32_t operands[3] = {_NONE, _NONE, _NONE};
            for (uint32_t slot = 0; slot < row.operand_count && slot < 3; slot++)
            {
                operands[slot] = _feed(state, row, slot);
            }
            if (selection.swapped)
            {
                uint32_t kept = operands[0];
                operands[0] = operands[1];
                operands[1] = kept;
            }
            uint32_t read_count = info.format == bytecode::format_t::ab || info.format == bytecode::format_t::narrow_ab ? 1 : (info.format == bytecode::format_t::abcd ? 3 : 2);
            bytecode::instruction_t emitted = {.opcode = selection.opcode, .a = _register(state, result), .b = _register(state, operands[0]), .c = 0, .d = 0, .word = 0};
            emitted.c = read_count > 1 ? _register(state, operands[1]) : uint8_t{0};
            emitted.d = read_count > 2 ? _register(state, operands[2]) : uint8_t{0};
            emitted.word = _row_word(state, selection, result);
            if (!_put(state, emitted, row.range))
            {
                return false;
            }
            _read(state, emitted.b, operands[0]);
            if (read_count > 1)
            {
                _read(state, emitted.c, operands[1]);
            }
            if (read_count > 2)
            {
                _read(state, emitted.d, operands[2]);
            }
            _write(state, emitted.a, result);
            return !state->refused;
        }

        // ---- terminators --------------------------------------------------------------------------------------------

        // What an add of 1 adds to, a value in a register, or _NONE where it adds something else.
        static uint32_t _round_from(const _function_state_t *state, uint32_t add)
        {
            const ir::instruction_t &row = _instruction(state, add);
            uint32_t values[2] = {state->function->operands.data[row.first_operand]._value, state->function->operands.data[row.first_operand + 1]._value};
            for (uint32_t slot = 0; slot < 2; slot++)
            {
                uint32_t other = values[1 - slot];
                if (_value_is_constant(state, values[slot]) && state->function->values.data[values[slot]].bits == 1 && !_value_is_constant(state, other))
                {
                    return other;
                }
            }
            return _NONE;
        }

        // The value whose register a fused comparison's operand is read from: its own, or its constant's load.
        static uint32_t _comparison_feed(const _function_state_t *state, const ir::instruction_t &comparison, uint32_t value)
        {
            for (uint32_t slot = 0; slot < 2; slot++)
            {
                uint32_t feed = state->feeds.data[comparison.first_operand + slot];
                if (state->function->operands.data[comparison.first_operand + slot]._value == value && feed != _IMMEDIATE)
                {
                    return feed;
                }
            }
            return _NONE;
        }

        // The fused comparison of a branch, or _NONE.
        static uint32_t _fused_comparison(const _function_state_t *state, uint32_t terminator)
        {
            const ir::instruction_t &branch = _instruction(state, terminator);
            uint32_t condition = state->function->operands.data[branch.first_operand]._value;
            const ir::value_row_t &row = state->function->values.data[condition];
            return row.kind == ir::value_kind_t::result && state->fused.data[row.owner] ? row.owner : _NONE;
        }

        // Notes the elements that a block binds, before its way back is asked about: one may be bound in the very block
        // whose branch it is read past.
        static void _bind_elements(_function_state_t *state, uint32_t block)
        {
            const ir::block_t &row = state->function->blocks.data[block];
            for (uint32_t index = 0; index < row.instruction_count; index++)
            {
                const ir::instruction_t &binds = _instruction(state, row.first_instruction + index);
                if (ir::operation_info(binds.opcode).form == ir::form_t::element_reference && state->slot_case.data[state->function->accesses.data[binds.first_access].slot] == _NONE)
                {
                    uint32_t place = state->access_feeds.data[binds.first_access];
                    uint32_t until = state->ranges.data[state->first_range.data[place]].to;
                    uint32_t *held = &state->moves->element_until[state->registers.data[place]];
                    *held = until > *held ? until : *held;
                }
            }
        }

        // Has the moves of a block's way back made before its branch (plans/008-speed 01 D2, L16), where it leaves by
        // one, the way back needs moves, the branch reads no register they write, and neither does the way out, but for
        // what it passes on and they put elsewhere. An element's address is no value of the IR's, so what is live in
        // the way out doesn't list it: a register that holds one past the branch is asked after by itself (AQ812).
        static void _sink(_function_state_t *state, uint32_t block)
        {
            const ir::function_t *function = state->function;
            uint32_t terminator = _terminator_of(state, block);
            const ir::instruction_t &branch = _instruction(state, terminator);
            if (!state->shapes_loops || branch.opcode != ir::opcode_t::branch || function->edges.data[branch.first_edge].target == function->edges.data[branch.first_edge + 1].target)
            {
                return;
            }
            uint32_t back = _NONE;
            for (uint32_t edge = branch.first_edge; edge < branch.first_edge + 2; edge++)
            {
                back = state->rank.data[function->edges.data[edge].target] < state->rank.data[block] && _edge_needs_moves(state, block, edge) ? edge : back;
            }
            if (back == _NONE)
            {
                return;
            }
            const _registers_t written = _sunk_moves(state, back)->written;
            uint32_t comparison = _fused_comparison(state, terminator);
            const ir::instruction_t &reading = _instruction(state, comparison != _NONE ? comparison : terminator);
            for (uint32_t slot = 0; slot < reading.operand_count; slot++)
            {
                uint32_t feed = state->feeds.data[reading.first_operand + slot];
                if (feed != _IMMEDIATE && feed != _NONE && !_is_free(&written, state->registers.data[feed]))
                {
                    return;
                }
            }
            uint32_t out = back == branch.first_edge ? branch.first_edge + 1 : branch.first_edge;
            const ir::edge_t &leaves = function->edges.data[out];
            for (uint32_t index = 0; index < state->live_in_count.data[leaves.target]; index++)
            {
                if (!_is_free(&written, state->registers.data[state->live_in.data[state->live_in_first.data[leaves.target] + index]]))
                {
                    return;
                }
            }
            for (uint32_t word = 0; word < 4; word++)
            {
                for (uint64_t bits = written.used[word]; bits != 0; bits &= bits - 1)
                {
                    if (state->moves->element_until[word * 64 + core::trailing_zeros(bits)] > state->position.data[terminator])
                    {
                        return;
                    }
                }
            }
            for (uint32_t argument = 0; argument < leaves.argument_count; argument++)
            {
                uint32_t value = function->arguments.data[leaves.first_argument + argument]._value;
                if (!_value_is_constant(state, value) && _after_sunk(state, back, value, _NONE) == _NONE)
                {
                    return;
                }
            }
            state->edge_sunk.data[back] = back;
            state->edge_sunk.data[out] = back;
        }

        // The add that a block's branch takes in, or _NONE: the branch and the `step` it goes back to are then a loop's
        // round, one row (plans/008-speed 01 C1). It goes back to its loop's header, which begins with that `step`, by
        // an edge that needs no move, when an `int` is less than its end; and the `int` is made last of the block's
        // rows, one more than what stood in its own register, wrapped.
        static uint32_t _round_of(_function_state_t *state, uint32_t block, uint32_t next)
        {
            const ir::function_t *function = state->function;
            uint32_t terminator = _terminator_of(state, block);
            const ir::instruction_t &branch = _instruction(state, terminator);
            if (!state->shapes_loops || branch.opcode != ir::opcode_t::branch || _fused_comparison(state, terminator) == _NONE)
            {
                return _NONE;
            }
            uint32_t true_target = function->edges.data[branch.first_edge].target;
            uint32_t false_target = function->edges.data[branch.first_edge + 1].target;
            bool when_holds = true_target != next; // as `_branch` writes it
            uint32_t edge = branch.first_edge + (when_holds ? 0 : 1);
            uint32_t target = when_holds ? true_target : false_target;
            if (true_target == false_target || state->header_loop.data[target] == _NONE || state->rank.data[target] >= state->rank.data[block] || _edge_needs_moves(state, block, edge) ||
                _instruction(state, function->blocks.data[target].first_instruction).opcode != ir::opcode_t::step || state->lets_go.data[target] != 0)
            {
                return _NONE;
            }
            _branch_form_t form = _branch_form(state, terminator, when_holds);
            const ir::value_row_t &counter = function->values.data[form.left];
            if ((form.opcode != bytecode::opcode_t::branch_less_signed && form.opcode != bytecode::opcode_t::branch_less_signed_short) || type_of(counter.type) != bytecode::type_t::int32 ||
                counter.kind != ir::value_kind_t::result || _instruction(state, counter.owner).opcode != ir::opcode_t::wrapping_add || _instruction(state, counter.owner).block != block)
            {
                return _NONE;
            }
            // The moves of the way back stand before the round, whose add is not made yet, so none may take the
            // counter.
            const uint32_t sunk = state->edge_sunk.data[edge];
            for (uint32_t argument = 0; argument < function->edges.data[edge].argument_count && sunk == edge; argument++)
            {
                uint32_t value = function->arguments.data[function->edges.data[edge].first_argument + argument]._value;
                if (value == form.left && state->registers.data[function->blocks.data[target].first_parameter + argument] != state->registers.data[value])
                {
                    return _NONE;
                }
            }
            uint32_t was = _round_from(state, counter.owner);
            bool last = was != _NONE && state->registers.data[was] == state->registers.data[form.left];
            for (uint32_t instruction = counter.owner + 1; instruction < terminator && last; instruction++)
            {
                last = state->fused.data[instruction] || state->dropped.data[instruction];
            }
            return last ? counter.owner : _NONE;
        }

        // Whether a row may leave the array at `place`, in no element's slot, with another length than it had: it
        // writes what holds the array, or lends it for writing. An element's store or binding leaves the length, as a
        // swap, a sort and a fill do.
        static bool _changes_length(const _function_state_t *state, const ir::instruction_t &row, const ir::access_t &place)
        {
            const ir::function_t *function = state->function;
            const ir::form_t form = ir::operation_info(row.opcode).form;
            const bool leaves = form == ir::form_t::array_store || form == ir::form_t::array_record_store || form == ir::form_t::element_reference || row.opcode == ir::opcode_t::array_swap || row.opcode == ir::opcode_t::array_sort || row.opcode == ir::opcode_t::array_fill;
            for (uint32_t index = 0; index < row.access_count && !leaves; index++)
            {
                const ir::access_t &touched = function->accesses.data[row.first_access + index];
                if (touched.slot != place.slot)
                {
                    continue;
                }
                const ir::touch_t touch = ir::touch_of(state->ir, function, row, index);
                const bool writes = touch == ir::touch_t::writes || touch == ir::touch_t::refers_mutable || touch == ir::touch_t::binds_mutable;
                if (writes && ir::paths_meet(0, {.data = function->path.data + touched.first_index, .count = touched.index_count}, 0, {.data = function->path.data + place.first_index, .count = place.index_count}))
                {
                    return true;
                }
            }
            return false;
        }

        // The most rows looked over for one that gives an array another length: past them a round takes no element.
        constexpr uint32_t _LOOKED_OVER = 1024;

        // The array that a round takes the next element of (plans/008-speed 04 E, U5), by the value that its address is
        // read as, or _NONE. Its loop's header begins with that element, after its `step`; the loop's end is the
        // array's length, taken by a row on every way here; and no row between that one and the round, in its loops'
        // blocks, changes the length. So the round may ask the array for it: it reads what stands in `end`.
        static uint32_t _walked_array(const _function_state_t *state, uint32_t block, uint32_t header, uint32_t end)
        {
            const ir::function_t *function = state->function;
            const ir::value_row_t &length = function->values.data[end];
            const ir::block_t &first = function->blocks.data[header];
            if (length.kind != ir::value_kind_t::result || _instruction(state, length.owner).opcode != ir::opcode_t::array_length || first.instruction_count < 3)
            {
                return _NONE;
            }
            const ir::instruction_t &takes = _instruction(state, first.first_instruction + 1);
            if (takes.opcode != ir::opcode_t::array_load && takes.opcode != ir::opcode_t::element_reference)
            {
                return _NONE;
            }
            const uint32_t taken = takes.first_access + (takes.opcode == ir::opcode_t::element_reference ? 1 : 0); // past the element's own slot
            const ir::access_t &walked = function->accesses.data[taken];
            const ir::access_t &measured = function->accesses.data[_instruction(state, length.owner).first_access];
            bool same = walked.slot == measured.slot && walked.index_count == measured.index_count && function->slots.data[walked.slot].kind != ir::slot_kind_t::element;
            for (uint32_t step = 0; step < walked.index_count && same; step++)
            {
                same = function->path.data[walked.first_index + step] == function->path.data[measured.first_index + step];
            }
            // The outermost loop around the round that doesn't hold the measure: its blocks stand together, after it,
            // and every way from the one to the other keeps to them.
            const uint32_t from = state->position.data[length.owner];
            uint32_t until = state->position.data[_terminator_of(state, block)];
            for (uint32_t loop = state->innermost_loop.data[block]; loop != _NONE && from < state->block_start.data[function->regions.data[loop].header]; loop = state->innermost_loop.data[function->blocks.count + loop])
            {
                until = state->region_last.data[loop];
            }
            uint32_t looked = 0;
            for (uint32_t place = state->rank.data[_instruction(state, length.owner).block]; place < state->order.count && same; place++)
            {
                const ir::block_t &row = function->blocks.data[state->order.data[place]];
                if (state->block_start.data[state->order.data[place]] > until)
                {
                    break;
                }
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && same; instruction++)
                {
                    same = ++looked <= _LOOKED_OVER && (state->position.data[instruction] <= from || !_changes_length(state, _instruction(state, instruction), walked));
                }
            }
            return same ? state->access_feeds.data[taken] : _NONE;
        }

        // Emits a branch that jumps to `label` when its condition holds, or when it fails (R4).
        static bool _conditional(_function_state_t *state, uint32_t terminator, bool when_holds, uint32_t label)
        {
            const ir::instruction_t &branch = _instruction(state, terminator);
            _branch_form_t form = _branch_form(state, terminator, when_holds);
            uint32_t comparison = _fused_comparison(state, terminator);
            uint32_t left = comparison != _NONE ? _comparison_feed(state, _instruction(state, comparison), form.left) : state->feeds.data[branch.first_operand];
            uint32_t right = comparison != _NONE && !form.immediate ? _comparison_feed(state, _instruction(state, comparison), form.right) : _NONE;
            bytecode::instruction_t emitted = {.opcode = form.opcode, .a = _register(state, left), .b = 0, .c = 0, .d = 0, .word = 0};
            if (form.immediate)
            {
                emitted.b = static_cast<uint8_t>(form.bits);
                emitted.c = static_cast<uint8_t>(form.bits >> 8);
            }
            else if (right != _NONE)
            {
                emitted.b = _register(state, right);
            }
            if (state->round != _NONE)
            {
                // The round: what stood in the counter's register read there, one more written.
                emitted.opcode = form.immediate ? bytecode::opcode_t::round_less_int32_short : bytecode::opcode_t::round_less_int32;
                // Its loop's header stands already, and is on every way here: the calls taken that it counts next are
                // spent by the round too (plans/008-speed 04 U3).
                if (!form.immediate && label < state->labels.count && bytecode::counts_after_step(state->builder, state->labels.data[label]))
                {
                    emitted.opcode = bytecode::opcode_t::round_less_int32_counted;
                }
                // Its end the length of the array that the header takes an element of next: the round asks for it, and
                // takes the element.
                const uint32_t array = !form.immediate && label < state->function->blocks.count ? _walked_array(state, branch.block, label, form.right) : _NONE;
                const bytecode::opcode_t walks = array == _NONE ? emitted.opcode : bytecode::round_after_step(state->builder, state->labels.data[label], emitted.a, _register(state, array));
                if (array != _NONE && walks != bytecode::opcode_t::round_less_int32)
                {
                    emitted.opcode = walks;
                    emitted.b = _register(state, array);
                    right = array;
                }
            }
            if (!_put(state, emitted, branch.range))
            {
                return false;
            }
            _read(state, emitted.a, state->round != _NONE ? _round_from(state, state->round) : left);
            if (state->round != _NONE)
            {
                _write(state, emitted.a, left);
            }
            if (right != _NONE)
            {
                _read(state, emitted.b, right);
            }
            _fixup(state, label);
            return !state->refused;
        }

        // An edge to the next block: its moves after the branch, then on by falling through, so it needs no stub.
        static bool _fall(_function_state_t *state, uint32_t block, uint32_t edge, uint32_t next)
        {
            _edge_moves(state, block, edge, state->moves, nullptr);
            return _sequence(state, state->moves) && _rename(state, block, edge, next);
        }

        static bool _branch(_function_state_t *state, uint32_t block, uint32_t terminator, uint32_t next)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &branch = _instruction(state, terminator);
            uint32_t true_edge = branch.first_edge;
            uint32_t false_edge = branch.first_edge + 1;
            uint32_t true_target = function->edges.data[true_edge].target;
            uint32_t false_target = function->edges.data[false_edge].target;
            // Both edges to one target: neither falls through, so each leaves from an instruction of its own, the
            // conditional or the jump, and its renames are that transfer's alone.
            bool shared = true_target == false_target;
            uint32_t comparison = _fused_comparison(state, terminator);
            if (!_loads_for(state, comparison != _NONE ? comparison : terminator))
            {
                return false;
            }
            for (uint32_t edge = true_edge; edge < true_edge + 2; edge++)
            {
                if (state->edge_sunk.data[edge] == edge)
                {
                    // The way back's moves, all of them, before the branch.
                    state->edge_sunk.data[edge] = _NONE;
                    _edge_moves(state, block, edge, state->moves, nullptr);
                    state->edge_sunk.data[edge] = edge;
                    if (!_sequence(state, state->moves))
                    {
                        return false;
                    }
                }
            }
            if (!shared && true_target == next)
            {
                // The true edge falls through: jump on the negated condition.
                uint32_t false_landing = _landing(state, block, false_edge, false);
                return _conditional(state, terminator, false, false_landing) && (false_landing != false_target || _rename(state, block, false_edge, false_landing)) && _fall(state, block, true_edge, next);
            }
            uint32_t true_landing = _landing(state, block, true_edge, false);
            if (!_conditional(state, terminator, true, true_landing) || (true_landing == true_target && !_rename(state, block, true_edge, true_landing)))
            {
                return false;
            }
            if (!shared && false_target == next)
            {
                return _fall(state, block, false_edge, next);
            }
            uint32_t false_landing = _landing(state, block, false_edge, false);
            return _jump(state, false_landing, branch.range) && (false_landing != false_target || _rename(state, block, false_edge, false_landing));
        }

        static bool _switch(_function_state_t *state, uint32_t block, uint32_t terminator, uint32_t next)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = _instruction(state, terminator);
            if (!_loads_for(state, terminator))
            {
                return false;
            }
            uint32_t selector = _feed(state, row, 0);
            uint32_t cases = row.operand_count - 1;
            uint32_t default_edge = row.first_edge + row.edge_count - 1;
            uint64_t low = 0;
            uint32_t count = 0;
            if (_switch_is_dense(state, terminator, &low, &count))
            {
                // A table entry has no transfer of its own for renames: an edge with any goes through a stub.
                uint32_t first = state->table_labels.count;
                for (uint32_t entry = 0; entry < count; entry++)
                {
                    uint32_t edge = default_edge;
                    for (uint32_t index = 0; index < cases; index++)
                    {
                        if (function->values.data[function->operands.data[row.first_operand + 1 + index]._value].bits == low + entry)
                        {
                            edge = row.first_edge + index;
                            break;
                        }
                    }
                    if (!core::push(&state->table_labels, _landing(state, block, edge, true)))
                    {
                        state->refused = true;
                        return false;
                    }
                }
                uint32_t default_label = _landing(state, block, default_edge, true);
                bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::jump_table, .a = _register(state, selector), .b = 0, .c = 0, .d = 0, .word = state->switches.count};
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, selector);
                if (!core::push(&state->switches, _switch_t{.at = state->notes.data[state->notes.count - 1].offset, .low = low, .first_entry = first, .entry_count = count, .default_label = default_label}))
                {
                    state->refused = true;
                    return false;
                }
                return true;
            }
            // A chain of equality branches, each case an immediate or its constant's load, then the default.
            ir::type_t type = function->values.data[function->operands.data[row.first_operand]._value].type;
            for (uint32_t index = 0; index < cases && !state->refused; index++)
            {
                uint32_t constant = function->operands.data[row.first_operand + 1 + index]._value;
                uint32_t feed = _feed(state, row, 1 + index);
                uint32_t label = _landing(state, block, row.first_edge + index, true);
                bytecode::instruction_t emitted = {.opcode = bytecode::opcode_t::branch_equal, .a = _register(state, selector), .b = 0, .c = 0, .d = 0, .word = 0};
                uint32_t bits = 0;
                if (feed == _IMMEDIATE)
                {
                    bool fits = _fits_short(type, function->values.data[constant].bits, &bits);
                    PYCO_SCRIPT_ASSERT(fits, "a case the plan made an immediate fits");
                    PYCO_SCRIPT_UNUSED(fits); // asserted
                    bool found = _branch_row(bytecode::format_t::branch_short, core::operation_t::equal, type, &emitted.opcode);
                    PYCO_SCRIPT_ASSERT(found, "an equality's short branch");
                    PYCO_SCRIPT_UNUSED(found); // asserted
                    emitted.b = static_cast<uint8_t>(bits);
                    emitted.c = static_cast<uint8_t>(bits >> 8);
                }
                else
                {
                    emitted.b = _register(state, feed);
                }
                if (!_put(state, emitted, row.range))
                {
                    return false;
                }
                _read(state, emitted.a, selector);
                if (feed != _IMMEDIATE)
                {
                    _read(state, emitted.b, feed);
                }
                _fixup(state, label);
            }
            uint32_t default_label = _landing(state, block, default_edge, true);
            if (default_label == function->edges.data[default_edge].target && default_label == next)
            {
                return !state->refused;
            }
            return _jump(state, default_label, row.range);
        }

        static bool _return(_function_state_t *state, uint32_t terminator)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = _instruction(state, terminator);
            uint32_t count = row.operand_count;
            // Already in consecutive registers, in order, they return from there; otherwise they go to r0 up by one
            // parallel move, since nothing else is live at a return (AQ2).
            bool consecutive = count > 0;
            uint32_t base = 0;
            for (uint32_t slot = 0; slot < count && consecutive; slot++)
            {
                uint32_t value = function->operands.data[row.first_operand + slot]._value;
                consecutive = !_value_is_constant(state, value) && (slot == 0 || state->registers.data[value] == base + slot);
                base = slot == 0 && consecutive ? state->registers.data[value] : base;
            }
            if (!consecutive)
            {
                base = 0;
                _moves_t *moves = state->moves;
                moves->move_count = 0;
                moves->load_count = 0;
                for (uint32_t slot = 0; slot < count; slot++)
                {
                    uint32_t value = function->operands.data[row.first_operand + slot]._value;
                    if (_value_is_constant(state, value))
                    {
                        moves->loads[moves->load_count++] = {.to = slot, .constant = value, .to_value = value, .place = false, .address = false};
                    }
                    else if (state->registers.data[value] != slot)
                    {
                        moves->moves[moves->move_count++] = {.to = slot, .from = state->registers.data[value], .from_value = value, .to_value = value};
                    }
                }
                if (!_sequence(state, moves))
                {
                    return false;
                }
            }
            const bytecode::opcode_t returns = count == 0 ? bytecode::opcode_t::return_none : count == 1 ? bytecode::opcode_t::return_value : bytecode::opcode_t::return_values;
            if (!_put(state, {.opcode = returns, .a = static_cast<uint8_t>(base), .b = static_cast<uint8_t>(count), .c = 0, .d = 0, .word = 0}, row.range))
            {
                return false;
            }
            for (uint32_t slot = 0; slot < count; slot++)
            {
                _read(state, base + slot, function->operands.data[row.first_operand + slot]._value);
            }
            return !state->refused;
        }

        // An instruction's rows, its loads before them.
        static bool _instruction_rows(_function_state_t *state, uint32_t instruction)
        {
            _rows_of(state, instruction);
            state->emitting = instruction;
            state->emitting_rows = 0;
            state->emitting_kept = 0;
            // A fused comparison's loads are its branch's, where their registers are reserved.
            bool emitted = (state->fused.data[instruction] || _loads_for(state, instruction)) && _operation(state, instruction) && _emitted_as_its_form(state, instruction);
            state->emitting = _NONE;
            return emitted;
        }

        // The words of a loop's header that a jump back to it may write again (plans/008-speed 01 C4), or 0: it ends
        // in a branch, holds at most _AGAIN_MOST instructions and no call, and lets go of nothing, since a release is
        // written once, at its place in the function's order.
        constexpr uint32_t _AGAIN_MOST = 8;
        static uint32_t _again(const _function_state_t *state, uint32_t block, uint32_t first_release)
        {
            const ir::block_t &row = state->function->blocks.data[block];
            bool again = state->shapes_loops && state->header_loop.data[block] != _NONE && state->release_next == first_release && row.instruction_count <= _AGAIN_MOST &&
                         _instruction(state, _terminator_of(state, block)).opcode == ir::opcode_t::branch;
            for (uint32_t index = 0; index < row.instruction_count && again; index++)
            {
                again = !ir::is_call(ir::operation_info(_instruction(state, row.first_instruction + index).opcode).form);
            }
            return again ? bytecode::here(state->builder) - state->labels.data[block] : 0;
        }

        // A jump back to such a header as the header's rows again: the loop's test then stands at its end, and once
        // before its first round, and a round takes no jump. The edge's moves are made, so what the rows find in each
        // register is what the header finds, and each traps at its own place in the source. The branch goes to the
        // body again, or out.
        static bool _turned(_function_state_t *state, uint32_t block, uint32_t edge, uint32_t header, uint32_t next)
        {
            const ir::block_t &row = state->function->blocks.data[header];
            state->words_left -= uint64_t{state->again_words.data[header]} + 4;
            if (!_rename(state, block, edge, _NONE))
            {
                return false;
            }
            state->joined = _NONE;
            for (uint32_t index = 0; index + 1 < row.instruction_count; index++)
            {
                if (!state->dropped.data[row.first_instruction + index] && !_instruction_rows(state, row.first_instruction + index))
                {
                    return false;
                }
            }
            _rows_of(state, _terminator_of(state, header));
            return _branch(state, header, _terminator_of(state, header), next);
        }

        static bool _terminate(_function_state_t *state, uint32_t block, uint32_t first_note, uint32_t next)
        {
            const ir::function_t *function = state->function;
            uint32_t terminator = _terminator_of(state, block);
            const ir::instruction_t &row = _instruction(state, terminator);
            _rows_of(state, terminator);
            switch (row.opcode)
            {
            case ir::opcode_t::jump:
            {
                uint32_t edge = row.first_edge;
                uint32_t target = function->edges.data[edge].target;
                _edge_moves(state, block, edge, state->moves, nullptr);
                if (!_sequence(state, state->moves))
                {
                    return false;
                }
                // Never where the block wrote nothing and has renames to carry, which take a transfer.
                const bool carried = state->notes.count > first_note || !_has_renames(state, edge);
                if (state->rank.data[target] <= state->rank.data[block] && state->again_words.data[target] != 0 && carried && state->words_left >= uint64_t{state->again_words.data[target]} + 4)
                {
                    return _turned(state, block, edge, target, next);
                }
                // A block that would emit nothing yet has renames to carry gets its jump, so they have a transfer.
                if (target != next || (state->notes.count == first_note && _has_renames(state, edge)))
                {
                    if (!_jump(state, target, row.range))
                    {
                        return false;
                    }
                }
                return state->notes.count == first_note || _rename(state, block, edge, target);
            }
            case ir::opcode_t::branch:
                return _branch(state, block, terminator, next);
            case ir::opcode_t::switch_branch:
                return _switch(state, block, terminator, next);
            case ir::opcode_t::return_values:
                return _return(state, terminator);
            case ir::opcode_t::trap:
                return _put(state, {.opcode = bytecode::opcode_t::trap, .a = static_cast<uint8_t>(row.immediate), .b = 0, .c = 0, .d = 0, .word = 0}, row.range);
            case ir::opcode_t::trap_message:
            {
                // Its message's reference in a register, loaded right before it, read by the trap (005/05 R28).
                uint32_t message = state->access_feeds.data[row.first_access];
                if (!_loads_for(state, terminator) || !_put(state, {.opcode = bytecode::opcode_t::trap_message, .a = static_cast<uint8_t>(row.immediate), .b = _register(state, message), .c = 0, .d = 0, .word = 0}, row.range))
                {
                    return false;
                }
                _read(state, _register(state, message), message);
                return !state->refused;
            }
            default:
                PYCO_SCRIPT_ASSERT(false, "a terminator");
                return false;
            }
        }

        // ---- the function -------------------------------------------------------------------------------------------

        static void _clear(_function_state_t *state)
        {
            core::clear(&state->fixups);
            core::clear(&state->table_labels);
            core::clear(&state->switches);
            core::clear(&state->stubs);
            core::clear(&state->notes);
            core::clear(&state->note_reads);
            core::clear(&state->note_writes);
            core::clear(&state->renames);
            core::clear(&state->rename_pairs);
        }

        // The slots let go of at `instruction` (07-8): after it, or before it where it leads its block.
        static bool _releases(_function_state_t *state, uint32_t instruction, bool leads)
        {
            for (; state->release_next < state->releases.count; state->release_next++)
            {
                const _release_t &next = state->releases.data[state->release_next];
                if (next.instruction != instruction || next.leads != leads)
                {
                    break;
                }
                _rows_of(state, instruction);
                uint32_t slot = state->counted_first + next.frame;
                uint32_t record = state->frame_slots.data[slot];
                if (!_put(state, {.opcode = bytecode::opcode_t::release, .a = static_cast<uint8_t>(record), .b = static_cast<uint8_t>(record >> 8), .c = static_cast<uint8_t>(record >> 16), .d = 0, .word = state->frame_offsets.data[slot]}, _instruction(state, instruction).range))
                {
                    return false;
                }
            }
            return true;
        }

        // Which blocks end in a round, once each way back's moves stand where they will, and which constants nothing
        // then reads.
        static bool _find_rounds(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            const uint32_t values = function->values.count;
            if (!_fill(&state->rounds, function->blocks.count, _NONE) || !_fill(&state->unread, state->loads.count, uint8_t{0}) || !_fill(&state->lets_go, function->blocks.count, uint8_t{0}))
            {
                return false;
            }
            for (uint32_t release = 0; release < state->releases.count; release++)
            {
                const _release_t &row = state->releases.data[release];
                if (row.leads)
                {
                    state->lets_go.data[_instruction(state, row.instruction).block] = 1;
                }
            }
            for (uint32_t place = 0; place < state->order.count && state->shapes_loops; place++)
            {
                const uint32_t block = state->order.data[place];
                _bind_elements(state, block);
                _sink(state, block);
                state->rounds.data[block] = _round_of(state, block, place + 1 < state->order.count ? state->order.data[place + 1] : _NONE);
            }
            for (uint32_t load = 0; load < state->loads.count; load++)
            {
                state->unread.data[load] = state->loads.data[load].kind == _load_kind_t::constant && state->loads.data[load].loop != _NONE ? 1 : 0;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const uint32_t block = state->order.data[place];
                const ir::block_t &row = function->blocks.data[block];
                // A header's rows may be written again at a jump back to it, and there its add is a row as any other.
                const uint32_t round = state->header_loop.data[block] == _NONE ? state->rounds.data[block] : _NONE;
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    const ir::instruction_t &reads = _instruction(state, instruction);
                    for (uint32_t operand = reads.first_operand; operand < reads.first_operand + reads.operand_count && instruction != round; operand++)
                    {
                        const uint32_t feed = state->feeds.data[operand];
                        if (feed != _IMMEDIATE && feed != _NONE && feed >= values)
                        {
                            state->unread.data[feed - values] = 0;
                        }
                    }
                }
            }
            return true;
        }

        // The highest register the function's rows name, or _NONE: the allocation's, but for a constant's that nothing
        // reads.
        static uint32_t _highest_named(const _function_state_t *state)
        {
            const uint32_t values = state->function->values.count;
            bool stands = true;
            for (uint32_t load = 0; load < state->loads.count && stands; load++)
            {
                stands = state->unread.data[load] == 0 || state->registers.data[values + load] != state->highest;
            }
            if (stands)
            {
                return state->highest;
            }
            uint32_t highest = _NONE;
            for (uint32_t value = 0; value < values + state->loads.count; value++)
            {
                const uint32_t held = state->registers.data[value];
                const bool named = held != _NONE && (value < values || state->unread.data[value - values] == 0);
                highest = named && (highest == _NONE || held > highest) ? held : highest;
            }
            for (uint32_t instruction = 0; instruction < state->function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                const uint32_t arguments = row.operand_count + row.access_count;
                const uint32_t width = arguments > row.result_count ? arguments : row.result_count;
                const uint32_t top = state->windows.data[instruction] == _NONE || width == 0 ? _NONE : state->windows.data[instruction] + width - 1;
                highest = top != _NONE && (highest == _NONE || top > highest) ? top : highest;
            }
            return highest;
        }

        bool _emit(_function_state_t *state)
        {
            state->release_next = 0;
            const ir::function_t *function = state->function;
            _clear(state);
            state->limited = false;
            state->temporary_used = false;
            state->inlined = 0;
            state->joined = _NONE;
            uint32_t count = _value_count(state);
            state->moves->sunk = _NONE;
            for (uint32_t index = 0; index < bytecode::FRAME_REGISTERS_MAXIMUM; index++)
            {
                state->moves->element_until[index] = 0;
            }
            if (!_fill(&state->edge_sunk, function->edges.count, _NONE) || !_fill(&state->edge_stub, function->edges.count, _NONE) || !_fill(&state->labels, function->blocks.count, uint32_t{0}) || !_fill(&state->again_words, function->blocks.count, uint32_t{0}) || !_fill(&state->inlined_calls, function->inlined.count, uint32_t{0}) || !_find_rounds(state) || !_fill(&state->aliases, count, uint32_t{0}))
            {
                return false;
            }
            for (uint32_t value = 0; value < count; value++)
            {
                state->aliases.data[value] = value;
            }
            // The temporary is one past the highest register the function uses: its values, its calls' windows and its
            // returns' r0 up (R13).
            uint32_t highest = _highest_named(state);
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                if (row.opcode == ir::opcode_t::return_values && row.operand_count > 0 && (highest == _NONE || row.operand_count - 1 > highest))
                {
                    highest = row.operand_count - 1;
                }
            }
            state->temporary = highest == _NONE ? 0 : highest + 1;
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                const ir::block_t &row = function->blocks.data[block];
                state->labels.data[block] = bytecode::here(state->builder);
                state->joined = _NONE;
                uint32_t first_note = state->notes.count;
                uint32_t first_release = state->release_next;
                uint32_t next = place + 1 < state->order.count ? state->order.data[place + 1] : _NONE;
                if (!_releases(state, row.first_instruction, true))
                {
                    return false;
                }
                state->round = state->rounds.data[block];
                for (uint32_t index = 0; index + 1 < row.instruction_count; index++)
                {
                    uint32_t instruction = row.first_instruction + index;
                    if (state->dropped.data[instruction])
                    {
                        continue; // a `zero` the frame's entry already did (plans/005-data 06 R41)
                    }
                    if (instruction == state->round)
                    {
                        if (!_releases(state, instruction, false))
                        {
                            return false;
                        }
                        continue; // the block's branch adds it (008/01 C1)
                    }
                    if (!_instruction_rows(state, instruction) || !_releases(state, instruction, false))
                    {
                        return false;
                    }
                }
                if (!_terminate(state, block, first_note, next))
                {
                    return false;
                }
                state->round = _NONE;
                state->again_words.data[block] = _again(state, block, first_release);
            }
            PYCO_SCRIPT_ASSERT(state->release_next == state->releases.count, "every slot let go of has its row");
            state->inlined = 0;
            bytecode::set_inlined(state->builder, 0, false);
            // The stubs, after the blocks, each its edge's moves and a jump on.
            for (uint32_t index = 0; index < state->stubs.count; index++)
            {
                const _stub_t stub = state->stubs.data[index];
                if (!core::push(&state->labels, bytecode::here(state->builder)))
                {
                    state->refused = true;
                    return false;
                }
                uint32_t target = function->edges.data[stub.edge].target;
                _edge_moves(state, stub.block, stub.edge, state->moves, nullptr);
                if (!_sequence(state, state->moves) || !_jump(state, target, {}) || !_rename(state, stub.block, stub.edge, target))
                {
                    return false;
                }
            }
            // Every offset counts words from its two-word instruction's end.
            for (uint32_t index = 0; index < state->fixups.count; index++)
            {
                const _fixup_t &fixup = state->fixups.data[index];
                int64_t offset = static_cast<int64_t>(state->labels.data[fixup.label]) - static_cast<int64_t>(fixup.at + 2);
                bytecode::patch(state->builder, fixup.at, static_cast<uint32_t>(static_cast<int32_t>(offset)));
            }
            for (uint32_t index = 0; index < state->switches.count; index++)
            {
                const _switch_t &table = state->switches.data[index];
                if (!_fill(&state->table_offsets, table.entry_count, int32_t{0}))
                {
                    state->refused = true;
                    return false;
                }
                for (uint32_t entry = 0; entry < table.entry_count; entry++)
                {
                    state->table_offsets.data[entry] = static_cast<int32_t>(static_cast<int64_t>(state->labels.data[state->table_labels.data[table.first_entry + entry]]) - static_cast<int64_t>(table.at + 2));
                }
                uint32_t added = 0;
                int32_t default_offset = static_cast<int32_t>(static_cast<int64_t>(state->labels.data[table.default_label]) - static_cast<int64_t>(table.at + 2));
                if (!bytecode::add_table(state->builder, table.low, {.data = state->table_offsets.data, .count = table.entry_count}, default_offset, &added))
                {
                    state->refused = true;
                    return false;
                }
                PYCO_SCRIPT_ASSERT(added == index, "tables in their switches' order");
            }
            // A frame holds its parameters and its results, though no instruction uses them, as a function that never
            // returns uses no result's register (AQ9): every frame holds its call's window, by the bytecode signature,
            // where a struct result is an address parameter and no result (01-2 design §2).
            const ir::signature_t &signature = state->function->signature;
            uint32_t structure_results = 0;
            for (uint32_t index = 0; index < signature.result_count; index++)
            {
                structure_results += ir::is_structure(state->ir->types.data[signature.first_type + signature.parameter_count + index]) ? 1 : 0;
            }
            uint32_t parameters = signature.parameter_count + structure_results;
            uint32_t results = signature.result_count - structure_results;
            uint32_t used = state->temporary_used ? state->temporary + 1 : (highest == _NONE ? 0 : highest + 1);
            uint32_t window = parameters > results ? parameters : results;
            state->frame_size = used > window ? used : window;
            return !state->refused;
        }
    } // namespace codegen
} // namespace pyco_script
