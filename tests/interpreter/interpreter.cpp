// interpreter/interpreter.cpp - the IR interpreter (interpreter.h). Each frame holds a slot per value of its function,
// a constant's read from the function itself; an edge's arguments move to its target's parameters in parallel; and a
// call pushes a frame on the interpreter's own stack, so no recursion of the program's reaches C's.
//
// A struct's slot (005/01 R3) is its scalars in field order, by field index, never the runtime's bytes: a frame's own
// slots in the machine's `leaves` above its caller's, and a parameter's or a result's bound to the place in its
// caller's leaves the call names, which never moves, since leaves are indices. A frame's leaves go when it returns.
//
// A string's leaf (005/05 R1) points at a string of the run's, its count, length and capacity and then its bytes, or is
// 0 for "". A copy retains its source before it releases its destination, and a frame's own slots release theirs as
// it returns, and every frame's and the host's as the run ends, so a trap leaks nothing (R3, R11). A program's strings
// are made as the run starts, with a count no copy changes.

#include "interpreter.h"

namespace pyco_script
{
    namespace interpreter
    {
        struct _frame_t
        {
            uint32_t function;
            uint32_t base; // its values' slots in the value stack
            uint32_t block;
            uint32_t instruction; // the next one to run
            uint32_t call;        // the caller's call instruction its results go to; unused for the entry
            uint32_t bindings;    // its function's slots' first leaves, from here on in `bindings`
            uint32_t leaves;      // its own slots' leaves, from here on in `leaves`
        };

        struct _string_t
        {
            uint32_t count; // _PROGRAMS' for a program's string, which no copy changes
            uint32_t length;
            uint32_t capacity; // its bytes, after it
        };

        constexpr uint32_t _PROGRAMS = UINT32_MAX;
        constexpr uint64_t _STRING_LIMIT = uint64_t{1} << 31; // R1: a string reaching it traps with out_of_memory

        struct _machine_t
        {
            const ir::program_t *program;
            const allocator_t *allocator;
            core::array_t<uint64_t> pool;          // each program string's leaf
            core::array_t<uint32_t> string_first;  // each struct's string leaves' first, from here on in `string_leaves`
            core::array_t<uint32_t> string_count;  // and how many
            core::array_t<uint32_t> string_leaves; // the leaf of each string in a struct, from its first leaf
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> values;
            core::array_t<uint64_t> moved; // an edge's arguments, read before any parameter is written
            core::array_t<uint32_t> bindings;
            core::array_t<uint64_t> leaves;
        };

        // The leaf an instruction's access at `index` reaches.
        static uint32_t _leaf(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::access_t &access = function.accesses.data[row.first_access + index];
            uint32_t leaf = 0;
            ir::access_type(machine->program, &function, access, &leaf);
            return machine->bindings.data[frame.bindings + access.slot] + leaf;
        }

        static ir::type_t _access_type(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            uint32_t leaf = 0;
            return ir::access_type(machine->program, &function, function.accesses.data[row.first_access + index], &leaf);
        }

        // ---- strings (005/05) ---------------------------------------------------------------------------------------

        static _string_t *_string(uint64_t leaf)
        {
            return reinterpret_cast<_string_t *>(static_cast<uintptr_t>(leaf));
        }

        static uint8_t *_bytes(uint64_t leaf)
        {
            return reinterpret_cast<uint8_t *>(_string(leaf) + 1);
        }

        static uint32_t _length(uint64_t leaf)
        {
            return leaf == 0 ? 0 : _string(leaf)->length;
        }

        // A string of the run's of `length` bytes, room for `capacity`, counted once; 0 when the allocator refused.
        static uint64_t _new_string(const _machine_t *machine, uint32_t length, uint32_t capacity)
        {
            _string_t *made = static_cast<_string_t *>(core::allocate(machine->allocator, sizeof(_string_t) + capacity, alignof(_string_t)));
            if (made == nullptr)
            {
                return 0;
            }
            *made = {.count = 1, .length = length, .capacity = capacity};
            return reinterpret_cast<uintptr_t>(made);
        }

        static void _retain(uint64_t leaf)
        {
            if (leaf != 0 && _string(leaf)->count != _PROGRAMS)
            {
                _string(leaf)->count++;
            }
        }

        static void _release(const _machine_t *machine, uint64_t leaf)
        {
            if (leaf != 0 && _string(leaf)->count != _PROGRAMS && --_string(leaf)->count == 0)
            {
                core::free(machine->allocator, _string(leaf), sizeof(_string_t) + _string(leaf)->capacity, alignof(_string_t));
            }
        }

        // The leaves of a type's strings, from its first: none for a scalar or a struct that holds none.
        static core::view_t<const uint32_t> _strings_of(const _machine_t *machine, ir::type_t type)
        {
            if (!ir::holds_strings(machine->program, type))
            {
                return {.data = nullptr, .count = 0};
            }
            uint32_t index = type._value - ir::TYPE_COUNT;
            return {.data = machine->string_leaves.data + machine->string_first.data[index], .count = machine->string_count.data[index]};
        }

        static void _retain_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            core::view_t<const uint32_t> strings = _strings_of(machine, type);
            for (uint32_t index = 0; index < strings.count; index++)
            {
                _retain(leaves[strings.data[index]]);
            }
        }

        static void _release_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            core::view_t<const uint32_t> strings = _strings_of(machine, type);
            for (uint32_t index = 0; index < strings.count; index++)
            {
                _release(machine, leaves[strings.data[index]]);
            }
        }

        // Each struct's string leaves, walked on a stack of the fields open, and each program string made.
        static bool _prepare_strings(_machine_t *machine)
        {
            const ir::program_t *program = machine->program;
            struct open_t
            {
                ir::type_t type;
                uint32_t leaf;
            };
            core::array_t<open_t> open = {.allocator = machine->allocator};
            bool kept = core::resize(&machine->string_first, program->structures.count) && core::resize(&machine->string_count, program->structures.count);
            for (uint32_t index = 0; index < program->structures.count && kept; index++)
            {
                machine->string_first.data[index] = machine->string_leaves.count;
                kept = !program->structures.data[index].strings || core::push(&open, {.type = {ir::TYPE_COUNT + index}, .leaf = 0});
                while (kept && open.count > 0)
                {
                    open_t top = open.data[--open.count];
                    const ir::structure_t &row = ir::structure(program, top.type);
                    if (row.kind == ir::structure_kind_t::string)
                    {
                        kept = core::push(&machine->string_leaves, top.leaf);
                        continue;
                    }
                    // Its fields pushed last first, so they are listed in leaf order.
                    for (uint32_t field = row.field_count; field > 0 && kept; field--)
                    {
                        ir::type_t type = program->fields.data[row.first_field + field - 1];
                        kept = !ir::holds_strings(program, type) || core::push(&open, {.type = type, .leaf = top.leaf + program->field_leaves.data[row.first_field + field - 1]});
                    }
                }
                machine->string_count.data[index] = machine->string_leaves.count - machine->string_first.data[index];
            }
            core::destroy(&open);
            for (uint32_t index = 0; index < program->strings.count && kept; index++)
            {
                const ir::string_constant_t &constant = program->strings.data[index];
                uint64_t leaf = constant.length == 0 ? 0 : _new_string(machine, constant.length, constant.length);
                kept = (constant.length == 0 || leaf != 0) && core::push(&machine->pool, leaf);
                if (kept && leaf != 0)
                {
                    _string(leaf)->count = _PROGRAMS;
                    memcpy(_bytes(leaf), program->string_bytes.data + constant.first, constant.length);
                }
                else if (leaf != 0)
                {
                    _release(machine, leaf);
                }
            }
            return kept;
        }

        // The order of two strings' bytes: below 0, 0 or above 0, as memcmp's, the shorter first on a common prefix.
        static int32_t _order(uint64_t first, uint64_t second)
        {
            uint32_t first_length = _length(first);
            uint32_t second_length = _length(second);
            uint32_t common = first_length < second_length ? first_length : second_length;
            int32_t order = common == 0 ? 0 : memcmp(_bytes(first), _bytes(second), common);
            if (order != 0)
            {
                return order;
            }
            return first_length < second_length ? -1 : (first_length > second_length ? 1 : 0);
        }

        static bool _continues(uint64_t leaf, uint32_t offset)
        {
            return offset < _length(leaf) && (_bytes(leaf)[offset] & 0xC0) == 0x80;
        }

        // Whether two records of `type` at leaves `left` and `right` are equal (11 "Equality"): field by field in
        // declaration order, each scalar by core's `equal`, so a float is IEEE's, but an optional by its presence and
        // then, when both are present, its value (005/04 R6), so an empty one's value is never read, and a string by
        // its bytes (005/05). On a stack of the records open, their next field and their first leaves (K3).
        static bool _equal_records(const ir::program_t *program, ir::type_t type, const uint64_t *left, const uint64_t *right, const allocator_t *allocator, bool *equal)
        {
            struct open_t
            {
                ir::type_t type;
                uint32_t next;
                uint32_t leaf; // its first, from `left` and `right`
            };
            core::array_t<open_t> open = {.allocator = allocator};
            bool kept = core::push(&open, {.type = type, .next = 0, .leaf = 0});
            *equal = true;
            while (kept && open.count > 0 && *equal)
            {
                open_t &top = open.data[open.count - 1];
                const ir::structure_t &row = ir::structure(program, top.type);
                if (row.kind == ir::structure_kind_t::string)
                {
                    *equal = _order(left[top.leaf], right[top.leaf]) == 0;
                    open.count--;
                    continue;
                }
                if (top.next == 0 && row.kind == ir::structure_kind_t::optional)
                {
                    // Its presence, then its value only where both have one.
                    uint32_t presence = top.leaf + program->field_leaves.data[row.first_field + ir::OPTIONAL_PRESENCE];
                    *equal = left[presence] == right[presence];
                    if (left[presence] == 0 || !*equal)
                    {
                        open.count--;
                        continue;
                    }
                    top.next = row.field_count - 1; // its value alone, below
                    ir::type_t value = program->fields.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    uint32_t at = top.leaf + program->field_leaves.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    if (ir::is_structure(value))
                    {
                        kept = core::push(&open, {.type = value, .next = 0, .leaf = at});
                        continue;
                    }
                    uint64_t bits[2] = {left[at], right[at]};
                    uint64_t result = 0;
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(value), ir::scalar_kind(value), {.data = bits, .count = 2}, &result)); // equality never traps
                    *equal = result != 0;
                    continue;
                }
                if (top.next == row.field_count)
                {
                    open.count--;
                    continue;
                }
                uint32_t field = top.next++;
                ir::type_t field_type = program->fields.data[row.first_field + field];
                uint32_t at = top.leaf + program->field_leaves.data[row.first_field + field];
                if (ir::is_structure(field_type))
                {
                    kept = core::push(&open, {.type = field_type, .next = 0, .leaf = at});
                    continue;
                }
                uint64_t bits[2] = {left[at], right[at]};
                uint64_t result = 0;
                PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(field_type), ir::scalar_kind(field_type), {.data = bits, .count = 2}, &result));
                *equal = result != 0;
            }
            core::destroy(&open);
            return kept;
        }

        static uint64_t _read(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::value_row_t &row = function.values.data[value._value];
            return row.kind == ir::value_kind_t::constant ? row.bits : machine->values.data[frame.base + value._value];
        }

        static ir::type_t _type(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            return machine->program->functions.data[frame.function].values.data[value._value].type;
        }

        // A frame for `function`, its entry's parameters given `arguments`, its own slots' leaves zero, and its
        // parameters' and results' slots bound to `places`' leaves, the struct parameters' in order, then the results'.
        static bool _enter(_machine_t *machine, uint32_t function, const uint64_t *arguments, uint32_t count, uint32_t call, const uint32_t *places, uint32_t parameters)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &callee = program->functions.data[function];
            uint32_t base = machine->values.count;
            uint32_t bindings = machine->bindings.count;
            uint32_t leaves = machine->leaves.count;
            if (!core::resize(&machine->values, base + callee.values.count) || !core::resize(&machine->bindings, bindings + callee.slots.count))
            {
                return false;
            }
            for (uint32_t slot = 1; slot < callee.slots.count; slot++)
            {
                const ir::slot_t &row = callee.slots.data[slot];
                if (row.kind == ir::slot_kind_t::parameter || row.kind == ir::slot_kind_t::result)
                {
                    machine->bindings.data[bindings + slot] = places[row.kind == ir::slot_kind_t::parameter ? row.index : parameters + row.index];
                    continue;
                }
                machine->bindings.data[bindings + slot] = machine->leaves.count;
                if (!core::resize(&machine->leaves, machine->leaves.count + ir::leaf_count(program, row.type)))
                {
                    return false;
                }
            }
            const ir::block_t &entry = callee.blocks.data[0];
            for (uint32_t index = 0; index < count && index < entry.parameter_count; index++)
            {
                machine->values.data[base + entry.first_parameter + index] = arguments[index];
            }
            return core::push(&machine->frames, _frame_t{.function = function, .base = base, .block = 0, .instruction = entry.first_instruction, .call = call, .bindings = bindings, .leaves = leaves});
        }

        // Releases the strings of a frame's own slots (R3); its parameters' and results' are its caller's.
        static void _release_frame(const _machine_t *machine, const _frame_t &frame)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            for (uint32_t slot = 1; slot < function.slots.count; slot++)
            {
                const ir::slot_t &row = function.slots.data[slot];
                if (row.kind == ir::slot_kind_t::local || row.kind == ir::slot_kind_t::temporary)
                {
                    _release_all(machine, row.type, machine->leaves.data + machine->bindings.data[frame.bindings + slot]);
                }
            }
        }

        // The struct parameters and results of a function's signature.
        static void _structures(const ir::program_t *program, uint32_t function, uint32_t *parameters, uint32_t *results)
        {
            const ir::signature_t &signature = program->functions.data[function].signature;
            const ir::type_t *types = program->types.data + signature.first_type;
            *parameters = 0;
            *results = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                *parameters += ir::is_structure(types[index]) ? 1 : 0;
            }
            for (uint32_t index = 0; index < signature.result_count - signature.write_back_count; index++)
            {
                *results += ir::is_structure(types[signature.parameter_count + index]) ? 1 : 0;
            }
        }

        // Takes the edge: its arguments read first, then written to its target's parameters, so a swap moves right.
        static bool _take(_machine_t *machine, _frame_t *frame, uint32_t edge)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            const ir::edge_t &row = function.edges.data[edge];
            const ir::block_t &target = function.blocks.data[row.target];
            core::clear(&machine->moved);
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                if (!core::push(&machine->moved, _read(machine, *frame, function.arguments.data[row.first_argument + index])))
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                machine->values.data[frame->base + target.first_parameter + index] = machine->moved.data[index];
            }
            frame->block = row.target;
            frame->instruction = target.first_instruction;
            return true;
        }

        static void _trapped(outcome_t *outcome, ir::trap_t trap, source::range_t range, uint32_t function)
        {
            outcome->trap = trap;
            outcome->range = range;
            outcome->function = function;
        }

        // An operation core's evaluator computes: its operands' kinds as its form reads them.
        static core::scalar_trap_t _evaluate(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint64_t *result)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::operation_info_t &info = ir::operation_info(row.opcode);
            const ir::value_t *operands = function.operands.data + row.first_operand;
            uint64_t bits[3] = {};
            for (uint32_t index = 0; index < row.operand_count && index < 3; index++)
            {
                bits[index] = _read(machine, frame, operands[index]);
            }
            ir::type_t first = _type(machine, frame, operands[0]);
            core::scalar_kind_t kind = ir::scalar_kind(first);
            core::scalar_kind_t other = kind;
            if (info.form == ir::form_t::shift)
            {
                other = ir::scalar_kind(_type(machine, frame, operands[1]));
            }
            else if (info.form == ir::form_t::conversion)
            {
                kind = ir::scalar_kind(function.values.data[row.first_result].type);
                other = ir::scalar_kind(first);
            }
            return core::evaluate(info.evaluation, kind, other, {.data = bits, .count = row.operand_count}, result);
        }

        // `string_append`, `string_join` and `string_slice` (005/05): the bytes made below R1's bound, or its trap,
        // read before the destination's string is released, since an operand may be it. False when the allocator
        // refused.
        static bool _string_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint64_t *destination = &machine->leaves.data[_leaf(machine, *frame, row, 0)];
            uint64_t first = machine->leaves.data[_leaf(machine, *frame, row, 1)];
            uint64_t second = form == ir::form_t::join ? machine->leaves.data[_leaf(machine, *frame, row, 2)] : 0;
            if (form == ir::form_t::slice)
            {
                // In range when 0 <= start <= end <= length, the end one past `last` for `..=`, and each a boundary
                // (R20), an empty slice's too.
                int64_t start = static_cast<int32_t>(_read(machine, *frame, operands[0]));
                int64_t last = static_cast<int32_t>(_read(machine, *frame, operands[1]));
                uint32_t length = _length(first);
                bool inside = start >= 0 && (row.immediate == 1 ? last >= -1 && last < static_cast<int64_t>(length) : last >= 0 && last <= static_cast<int64_t>(length));
                int64_t end = row.immediate == 1 ? last + 1 : last;
                if (!inside || end < start)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                if (_continues(first, static_cast<uint32_t>(start)) || _continues(first, static_cast<uint32_t>(end)))
                {
                    _trapped(outcome, ir::trap_t::string_boundary, row.range, frame->function);
                    return true;
                }
                uint32_t taken = static_cast<uint32_t>(end - start);
                uint64_t made = taken == 0 ? 0 : _new_string(machine, taken, taken);
                if (taken > 0 && made == 0)
                {
                    return false;
                }
                if (taken > 0)
                {
                    memcpy(_bytes(made), _bytes(first) + start, taken);
                }
                _release(machine, *destination);
                *destination = made;
                return true;
            }
            uint64_t left = form == ir::form_t::join ? first : *destination;
            uint64_t right = form == ir::form_t::join ? second : first;
            uint64_t length = uint64_t{_length(left)} + _length(right);
            if (length >= _STRING_LIMIT)
            {
                _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                return true;
            }
            if (length == 0 || (form == ir::form_t::append && _length(right) == 0))
            {
                if (form == ir::form_t::join)
                {
                    _release(machine, *destination);
                    *destination = 0;
                }
                return true;
            }
            // An append grows the destination in place when it holds the only count, doubling (R5); anything else
            // makes a new string.
            uint32_t right_length = _length(right);
            if (form == ir::form_t::append && left != 0 && _string(left)->count == 1)
            {
                _string_t *held = _string(left);
                if (held->capacity < length)
                {
                    uint32_t capacity = core::grown_capacity(held->capacity, length);
                    void *grown = core::reallocate(machine->allocator, held, sizeof(_string_t) + held->capacity, sizeof(_string_t) + capacity, alignof(_string_t));
                    if (grown == nullptr)
                    {
                        return false;
                    }
                    held = static_cast<_string_t *>(grown);
                    held->capacity = capacity;
                    // `text += text`: the piece was the destination's own string, now moved with it.
                    right = right == left ? reinterpret_cast<uintptr_t>(held) : right;
                    *destination = reinterpret_cast<uintptr_t>(held);
                }
                memcpy(reinterpret_cast<uint8_t *>(held + 1) + held->length, _bytes(right), right_length);
                held->length = static_cast<uint32_t>(length);
                return true;
            }
            uint32_t capacity = form == ir::form_t::append ? core::grown_capacity(0, length) : static_cast<uint32_t>(length);
            uint64_t made = _new_string(machine, static_cast<uint32_t>(length), capacity);
            if (made == 0)
            {
                return false;
            }
            if (_length(left) > 0)
            {
                memcpy(_bytes(made), _bytes(left), _length(left));
            }
            if (right_length > 0)
            {
                memcpy(_bytes(made) + _length(left), _bytes(right), right_length);
            }
            _release(machine, *destination);
            *destination = made;
            return true;
        }

        // A string's leaf's bytes.
        static core::string_view_t _view(uint64_t leaf)
        {
            return {.data = leaf == 0 ? nullptr : reinterpret_cast<const char *>(_bytes(leaf)), .length = _length(leaf)};
        }

        // `trim()` (005/05-2): the source's bytes between core's trim range, a new string, the destination's released
        // after, since the source may be it. False when the allocator refused.
        static bool _trim(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            PYCO_SCRIPT_UNUSED(outcome); // a string no longer than its source is below R1's bound
            uint64_t *destination = &machine->leaves.data[_leaf(machine, *frame, row, 0)];
            uint64_t source = machine->leaves.data[_leaf(machine, *frame, row, 1)];
            uint32_t first = 0;
            uint32_t end = 0;
            core::trim_range(_view(source), &first, &end);
            uint32_t taken = end - first;
            uint64_t made = taken == 0 ? 0 : _new_string(machine, taken, taken);
            if (taken > 0 && made == 0)
            {
                return false;
            }
            if (taken > 0)
            {
                memcpy(_bytes(made), _bytes(source) + first, taken);
            }
            _release(machine, *destination);
            *destination = made;
            return true;
        }

        // ---- text forms (005/05 R25, R27) ---------------------------------------------------------------------------
        //
        // The IR interpreter's writer of a value's text form, one of the three R25 compares: its text type's names and
        // its value's leaves as this machine holds them, scalars by core's formatter by the instruction's specifier.

        struct _text_writer_t
        {
            const ir::program_t *program;
            const uint64_t *leaves;
            core::string_builder_t *out;
            uint64_t limit;
            bool too_long;
        };

        static bool _text_fits(_text_writer_t *writer)
        {
            writer->too_long = writer->too_long || writer->out->bytes.count > writer->limit;
            return !writer->too_long;
        }

        static bool _text_write(_text_writer_t *writer, core::string_view_t text)
        {
            return core::append(writer->out, text) && _text_fits(writer);
        }

        static bool _text_name(_text_writer_t *writer, uint32_t first, uint32_t length)
        {
            return _text_write(writer, ir::text_name(writer->program, first, length));
        }

        static bool _text_scalar(_text_writer_t *writer, ir::type_t type, uint64_t bits, const core::format_specifier_t *specifier)
        {
            core::string_builder_t *out = writer->out;
            bool written = false;
            if (ir::same(type, ir::TYPE_BOOL))
            {
                written = core::append(out, bits != 0 ? core::text("true") : core::text("false"));
            }
            else if (ir::same(type, ir::TYPE_FLOAT32))
            {
                written = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (ir::same(type, ir::TYPE_FLOAT64))
            {
                written = core::append_float(out, core::float64_of(bits), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (ir::is_signed(type))
            {
                written = core::append_integer(out, static_cast<int64_t>(bits), specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            else
            {
                written = core::append_unsigned(out, bits, specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            return written && _text_fits(writer);
        }

        // A string's leaf: its bytes directly, or quoted inside a value, its escapes core's (README's expectations).
        static bool _text_string(_text_writer_t *writer, uint64_t leaf, bool direct)
        {
            core::string_view_t text = {.data = reinterpret_cast<const char *>(leaf == 0 ? nullptr : _bytes(leaf)), .length = _length(leaf)};
            if (direct)
            {
                return _text_write(writer, text);
            }
            return _text_write(writer, core::text("\"")) && core::append_escaped(writer->out, text) && _text_fits(writer) && _text_write(writer, core::text("\""));
        }

        // The leaf a struct's field at `index` begins at, from the struct's first.
        static uint32_t _field_leaf(const ir::program_t *program, ir::type_t type, uint32_t index)
        {
            return program->field_leaves.data[ir::structure(program, type).first_field + index];
        }

        // A value of text type `index`, at leaf `at` of the machine's (`bits` a scalar's at the top), its distinct
        // types around it a loop's, and its fields' nesting a recursion the checker's E9918 bounds at 64 levels.
        static bool _text_value(_text_writer_t *writer, uint32_t index, uint32_t at, uint64_t bits, bool top, bool direct, const core::format_specifier_t *specifier)
        {
            const ir::program_t *program = writer->program;
            uint32_t closings = 0;
            const ir::text_type_t *type = &ir::text_type(program, index);
            while (type->kind == ir::text_kind_t::distinct)
            {
                if (!_text_name(writer, type->name_first, type->name_length) || !_text_write(writer, core::text("(")))
                {
                    return false;
                }
                closings++;
                direct = false;
                specifier = nullptr;
                type = &ir::text_type(program, type->base);
            }
            bool written = true;
            switch (type->kind)
            {
            case ir::text_kind_t::scalar:
                written = _text_scalar(writer, type->type, top ? bits : writer->leaves[at], specifier);
                break;
            case ir::text_kind_t::enumeration:
            {
                uint64_t value = top ? bits : writer->leaves[at];
                bool named = false;
                for (uint32_t which = 0; which < type->child_count && !named; which++)
                {
                    const ir::text_child_t &child = ir::text_child(program, *type, which);
                    if (child.value == value)
                    {
                        written = _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text(".")) && _text_name(writer, child.name_first, child.name_length);
                        named = true;
                    }
                }
                written = named ? written : _text_scalar(writer, type->type, value, nullptr);
                break;
            }
            case ir::text_kind_t::string:
                written = _text_string(writer, writer->leaves[at], direct);
                break;
            case ir::text_kind_t::structure:
                written = _text_name(writer, type->name_first, type->name_length) && _text_write(writer, type->child_count == 0 ? core::text(" {}") : core::text(" { "));
                for (uint32_t field = 0; field < type->child_count && written; field++)
                {
                    const ir::text_child_t &child = ir::text_child(program, *type, field);
                    written = (field == 0 || _text_write(writer, core::text(", "))) && _text_write(writer, core::text(".")) && _text_name(writer, child.name_first, child.name_length) && _text_write(writer, core::text(" = ")) &&
                              _text_value(writer, child.text_type, at + _field_leaf(program, type->type, field), 0, false, false, nullptr);
                }
                written = written && (type->child_count == 0 || _text_write(writer, core::text(" }")));
                break;
            case ir::text_kind_t::cases:
            case ir::text_kind_t::result:
            {
                // The tag at the enum's first leaf, then its case's payload's fields, positionally.
                uint64_t tag = writer->leaves[at];
                PYCO_SCRIPT_ASSERT(tag < type->child_count, "an enum's tag one of its cases");
                const ir::text_child_t &chosen = ir::text_child(program, *type, static_cast<uint32_t>(tag));
                const ir::text_type_t &payload = ir::text_type(program, chosen.text_type);
                uint32_t base = at + _field_leaf(program, type->type, 1 + static_cast<uint32_t>(tag));
                bool result = type->kind == ir::text_kind_t::result;
                written = result ? _text_write(writer, tag == 0 ? core::text("ok(") : core::text("failed("))
                                 : _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text(".")) && _text_name(writer, chosen.name_first, chosen.name_length);
                if (!result && payload.child_count == 0)
                {
                    break;
                }
                written = written && (result || _text_write(writer, core::text("(")));
                for (uint32_t field = 0; field < payload.child_count && written; field++)
                {
                    const ir::text_child_t &child = ir::text_child(program, payload, field);
                    written = (field == 0 || _text_write(writer, core::text(", "))) && _text_value(writer, child.text_type, base + _field_leaf(program, payload.type, field), 0, false, false, nullptr);
                }
                written = written && _text_write(writer, core::text(")"));
                break;
            }
            case ir::text_kind_t::optional:
            {
                if (writer->leaves[at + _field_leaf(program, type->type, ir::OPTIONAL_PRESENCE)] == 0)
                {
                    written = _text_write(writer, core::text("none"));
                    break;
                }
                uint32_t value = at + _field_leaf(program, type->type, ir::OPTIONAL_PAYLOAD);
                uint32_t child = ir::text_child(program, *type, 0).text_type;
                bool nested = ir::text_type(program, child).kind == ir::text_kind_t::optional;
                written = (!nested || _text_write(writer, core::text("some("))) && _text_value(writer, child, value, 0, false, false, nullptr) && (!nested || _text_write(writer, core::text(")")));
                break;
            }
            case ir::text_kind_t::payload:
            case ir::text_kind_t::distinct:
                PYCO_SCRIPT_ASSERT(false, "a value's text type");
                return false;
            }
            for (uint32_t closing = 0; closing < closings && written; closing++)
            {
                written = _text_write(writer, core::text(")"));
            }
            return written;
        }

        // `string_text` (R25, R27): the value's text form written below what R1's bound leaves the destination, then
        // appended as `string_append` appends; past the bound, `out_of_memory`. False when the allocator refused.
        static bool _text_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            uint64_t *destination = &machine->leaves.data[_leaf(machine, *frame, row, 0)];
            core::format_specifier_t specifier = ir::unpack_specifier(row.specifier);
            core::string_builder_t written = {.bytes = {.allocator = machine->allocator}};
            _text_writer_t writer = {.program = machine->program, .leaves = machine->leaves.data, .out = &written, .limit = _STRING_LIMIT - 1 - _length(*destination), .too_long = false};
            bool record = row.access_count == 2;
            uint32_t at = record ? _leaf(machine, *frame, row, 1) : 0;
            uint64_t bits = record ? 0 : _read(machine, *frame, function.operands.data[row.first_operand]);
            bool made = _text_value(&writer, row.immediate, at, bits, !record, true, &specifier);
            if (!made)
            {
                core::destroy(&written);
                if (writer.too_long)
                {
                    _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                    return true;
                }
                return false;
            }
            uint32_t piece = written.bytes.count;
            uint64_t held = *destination;
            uint32_t before = _length(held);
            bool kept = true;
            if (piece > 0 && held != 0 && _string(held)->count == 1)
            {
                _string_t *string = _string(held);
                if (string->capacity < uint64_t{before} + piece)
                {
                    uint32_t capacity = core::grown_capacity(string->capacity, uint64_t{before} + piece);
                    void *grown = core::reallocate(machine->allocator, string, sizeof(_string_t) + string->capacity, sizeof(_string_t) + capacity, alignof(_string_t));
                    kept = grown != nullptr;
                    string = kept ? static_cast<_string_t *>(grown) : string;
                    if (kept)
                    {
                        string->capacity = capacity;
                        *destination = reinterpret_cast<uintptr_t>(string);
                    }
                }
                if (kept)
                {
                    memcpy(reinterpret_cast<uint8_t *>(string + 1) + before, written.bytes.data, piece);
                    string->length = before + piece;
                }
            }
            else if (piece > 0)
            {
                uint64_t made_string = _new_string(machine, before + piece, core::grown_capacity(0, uint64_t{before} + piece));
                kept = made_string != 0;
                if (kept)
                {
                    if (before > 0)
                    {
                        memcpy(_bytes(made_string), _bytes(held), before);
                    }
                    memcpy(_bytes(made_string) + before, written.bytes.data, piece);
                    _release(machine, held);
                    *destination = made_string;
                }
            }
            core::destroy(&written);
            return kept;
        }

        ran_t run(const ir::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome)
        {
            const allocator_t *allocator = outcome->allocator;
            outcome->trap = ir::trap_t::none;
            outcome->range = {};
            outcome->function = function;
            outcome->results = {.allocator = allocator};
            outcome->types = {.allocator = allocator};
            outcome->text = {.allocator = allocator};
            outcome->message = {.bytes = {.allocator = allocator}};
            outcome->has_message = false;
            outcome->steps = 0;
            outcome->deepest = 0;
            _machine_t machine = {.program = program,
                                  .allocator = allocator,
                                  .pool = {.allocator = allocator},
                                  .string_first = {.allocator = allocator},
                                  .string_count = {.allocator = allocator},
                                  .string_leaves = {.allocator = allocator},
                                  .frames = {.allocator = allocator},
                                  .values = {.allocator = allocator},
                                  .moved = {.allocator = allocator},
                                  .bindings = {.allocator = allocator},
                                  .leaves = {.allocator = allocator}};
            ran_t ran = _prepare_strings(&machine) ? ran_t::ran : ran_t::refused;
            const ir::function_t &entry = program->functions.data[function];
            // The entry's struct parameters and results are the host's: leaves of their own, below every frame's, a
            // parameter's zero (its type's zero), a result's read when the entry returns.
            core::array_t<uint32_t> places = {.allocator = allocator};
            uint32_t structure_parameters = 0;
            uint32_t structure_results = 0;
            _structures(program, function, &structure_parameters, &structure_results);
            const ir::type_t *signature_types = program->types.data + entry.signature.first_type;
            for (uint32_t index = 0; index < entry.signature.parameter_count + entry.signature.result_count && ran == ran_t::ran; index++)
            {
                if (ir::is_structure(signature_types[index]) && index < entry.signature.parameter_count + entry.signature.result_count - entry.signature.write_back_count)
                {
                    bool kept = core::push(&places, machine.leaves.count) && core::resize(&machine.leaves, machine.leaves.count + ir::leaf_count(program, signature_types[index]));
                    ran = kept ? ran : ran_t::refused;
                }
            }
            // The host's call of the entry counts one level, then one step (R5).
            if (!entry.built)
            {
                ran = ran_t::unbuilt;
            }
            else if (limits.recursion_limit < 1)
            {
                _trapped(outcome, ir::trap_t::stack_overflow, entry.name, function);
            }
            else if (limits.step_budget < 1)
            {
                _trapped(outcome, ir::trap_t::budget_exhausted, entry.name, function);
            }
            else if (ran == ran_t::ran && !_enter(&machine, function, arguments.data, arguments.count, 0, places.data, structure_parameters))
            {
                ran = ran_t::refused;
            }
            outcome->steps = 1;
            outcome->deepest = 1;
            while (ran == ran_t::ran && outcome->trap == ir::trap_t::none && machine.frames.count > 0)
            {
                _frame_t *frame = &machine.frames.data[machine.frames.count - 1];
                const ir::function_t &running = program->functions.data[frame->function];
                uint32_t at = frame->instruction++;
                const ir::instruction_t &row = running.instructions.data[at];
                const ir::operation_info_t &info = ir::operation_info(row.opcode);
                const ir::value_t *operands = running.operands.data + row.first_operand;
                switch (info.form)
                {
                case ir::form_t::step:
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                    }
                    break;
                case ir::form_t::call:
                {
                    // The depth first: a call not made is no step.
                    if (machine.frames.count + 1 > limits.recursion_limit)
                    {
                        _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);
                        break;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                        break;
                    }
                    if (!program->functions.data[row.immediate].built)
                    {
                        ran = ran_t::unbuilt;
                        break;
                    }
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, *frame, operands[index])) ? ran : ran_t::refused;
                    }
                    // The arguments and the places are copied out, since entering may move the stacks.
                    core::array_t<uint64_t> passed = {.allocator = allocator};
                    core::array_t<uint32_t> named = {.allocator = allocator};
                    bool copied = ran == ran_t::ran && core::resize(&passed, machine.moved.count) && core::resize(&named, row.access_count);
                    for (uint32_t index = 0; copied && index < machine.moved.count; index++)
                    {
                        passed.data[index] = machine.moved.data[index];
                    }
                    for (uint32_t index = 0; copied && index < row.access_count; index++)
                    {
                        named.data[index] = _leaf(&machine, *frame, row, index);
                    }
                    uint32_t parameters = 0;
                    uint32_t results = 0;
                    _structures(program, row.immediate, &parameters, &results);
                    if (!copied || !_enter(&machine, row.immediate, passed.data, passed.count, at, named.data, parameters))
                    {
                        ran = ran_t::refused;
                    }
                    core::destroy(&passed);
                    core::destroy(&named);
                    outcome->deepest = machine.frames.count > outcome->deepest ? machine.frames.count : outcome->deepest;
                    break;
                }
                case ir::form_t::jump:
                    ran = _take(&machine, frame, row.first_edge) ? ran : ran_t::refused;
                    break;
                case ir::form_t::branch:
                    ran = _take(&machine, frame, row.first_edge + (_read(&machine, *frame, operands[0]) != 0 ? 0 : 1)) ? ran : ran_t::refused;
                    break;
                case ir::form_t::switch_branch:
                {
                    uint64_t selector = _read(&machine, *frame, operands[0]);
                    uint32_t taken = row.edge_count - 1;
                    for (uint32_t index = 0; index + 1 < row.edge_count && taken == row.edge_count - 1; index++)
                    {
                        taken = _read(&machine, *frame, operands[1 + index]) == selector ? index : taken;
                    }
                    ran = _take(&machine, frame, row.first_edge + taken) ? ran : ran_t::refused;
                    break;
                }
                case ir::form_t::return_values:
                {
                    const _frame_t returning = *frame;
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, returning, operands[index])) ? ran : ran_t::refused;
                    }
                    _release_frame(&machine, returning);
                    machine.frames.count--;
                    machine.values.count = returning.base;
                    machine.bindings.count = returning.bindings;
                    machine.leaves.count = returning.leaves;
                    if (machine.frames.count == 0)
                    {
                        // Each declared result in order, a struct's scalars from its place, then the write-backs.
                        uint32_t scalar = 0;
                        uint32_t structure = 0;
                        for (uint32_t index = 0; index < entry.signature.result_count && ran == ran_t::ran; index++)
                        {
                            ir::type_t type = signature_types[entry.signature.parameter_count + index];
                            bool kept = core::push(&outcome->types, type);
                            if (ir::is_structure(type) && index < entry.signature.result_count - entry.signature.write_back_count)
                            {
                                uint32_t first = places.data[structure_parameters + structure++];
                                uint32_t written = outcome->results.count;
                                for (uint32_t leaf = 0; leaf < ir::leaf_count(program, type) && kept; leaf++)
                                {
                                    kept = core::push(&outcome->results, machine.leaves.data[first + leaf]);
                                }
                                // Each string's bytes into the outcome's text, its leaf their place there.
                                core::view_t<const uint32_t> strings = _strings_of(&machine, type);
                                for (uint32_t string = 0; string < strings.count && kept; string++)
                                {
                                    uint64_t *leaf = &outcome->results.data[written + strings.data[string]];
                                    uint32_t length = _length(*leaf);
                                    uint32_t offset = outcome->text.count;
                                    kept = core::resize(&outcome->text, offset + length);
                                    if (kept && length > 0)
                                    {
                                        memcpy(outcome->text.data + offset, _bytes(*leaf), length);
                                    }
                                    *leaf = (uint64_t{offset} << 32) | length;
                                }
                            }
                            else
                            {
                                kept = kept && scalar < machine.moved.count && core::push(&outcome->results, machine.moved.data[scalar++]);
                            }
                            ran = kept ? ran : ran_t::refused;
                        }
                        break;
                    }
                    const _frame_t &caller = machine.frames.data[machine.frames.count - 1];
                    const ir::instruction_t &call = program->functions.data[caller.function].instructions.data[returning.call];
                    for (uint32_t index = 0; index < call.result_count && index < row.operand_count; index++)
                    {
                        machine.values.data[caller.base + call.first_result + index] = machine.moved.data[index];
                    }
                    break;
                }
                case ir::form_t::trap:
                    _trapped(outcome, static_cast<ir::trap_t>(row.immediate), row.range, frame->function);
                    break;
                case ir::form_t::trap_message:
                {
                    // Its message's bytes copied out before the frames release their strings (005/05 R28).
                    core::string_view_t message = _view(machine.leaves.data[_leaf(&machine, *frame, row, 0)]);
                    core::clear(&outcome->message);
                    if (!core::append(&outcome->message, message))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    outcome->has_message = true;
                    _trapped(outcome, static_cast<ir::trap_t>(row.immediate), row.range, frame->function);
                    break;
                }
                case ir::form_t::load:
                    machine.values.data[frame->base + row.first_result] = machine.leaves.data[_leaf(&machine, *frame, row, 0)];
                    break;
                case ir::form_t::store:
                    machine.leaves.data[_leaf(&machine, *frame, row, 0)] = _read(&machine, *frame, operands[0]);
                    break;
                case ir::form_t::copy:
                {
                    // The source's strings retained before the destination's are released, so `a = a` keeps them.
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t from = _leaf(&machine, *frame, row, 1);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    _retain_all(&machine, type, machine.leaves.data + from);
                    _release_all(&machine, type, machine.leaves.data + to);
                    memmove(machine.leaves.data + to, machine.leaves.data + from, sizeof(uint64_t) * ir::leaf_count(program, type));
                    break;
                }
                case ir::form_t::move:
                {
                    // The source's leaves to the destination, and the source zero, so no count changes.
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t from = _leaf(&machine, *frame, row, 1);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    if (to != from)
                    {
                        _release_all(&machine, type, machine.leaves.data + to);
                        memmove(machine.leaves.data + to, machine.leaves.data + from, sizeof(uint64_t) * ir::leaf_count(program, type));
                        memset(machine.leaves.data + from, 0, sizeof(uint64_t) * ir::leaf_count(program, type));
                    }
                    break;
                }
                case ir::form_t::copy_constant:
                {
                    // A string's leaf in a constant is its index among the program's strings.
                    const ir::structure_constant_t &constant = program->constants.data[row.immediate];
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t count = ir::leaf_count(program, constant.type);
                    _release_all(&machine, constant.type, machine.leaves.data + to);
                    memmove(machine.leaves.data + to, program->leaves.data + constant.first_leaf, sizeof(uint64_t) * count);
                    core::view_t<const uint32_t> strings = _strings_of(&machine, constant.type);
                    for (uint32_t index = 0; index < strings.count; index++)
                    {
                        uint64_t *leaf = &machine.leaves.data[to + strings.data[index]];
                        *leaf = *leaf < machine.pool.count ? machine.pool.data[*leaf] : 0;
                    }
                    break;
                }
                case ir::form_t::zero:
                {
                    // Every scalar's zero is its canonical bits 0: false, 0 and +0.0, and a string's "".
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    _release_all(&machine, type, machine.leaves.data + to);
                    memset(machine.leaves.data + to, 0, sizeof(uint64_t) * ir::leaf_count(program, type));
                    break;
                }
                case ir::form_t::make_case:
                {
                    // The tag, the case's payload into its own field, and every other case's payload zero (R9); an
                    // optional's payload, its value, from the one given, and its presence 1 (005/04 R5).
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    const ir::structure_t &enumeration = ir::structure(program, type);
                    if (row.access_count == 2)
                    {
                        _retain_all(&machine, _access_type(&machine, *frame, row, 1), machine.leaves.data + _leaf(&machine, *frame, row, 1));
                    }
                    _release_all(&machine, type, machine.leaves.data + to);
                    if (enumeration.kind == ir::structure_kind_t::optional)
                    {
                        uint32_t value = to + program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PAYLOAD];
                        memmove(machine.leaves.data + value, machine.leaves.data + _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                        machine.leaves.data[to + program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PRESENCE]] = 1;
                        break;
                    }
                    memset(machine.leaves.data + to, 0, sizeof(uint64_t) * enumeration.leaves);
                    machine.leaves.data[to] = row.immediate;
                    if (row.access_count == 2)
                    {
                        uint32_t payload = to + program->field_leaves.data[enumeration.first_field + 1 + row.immediate];
                        memmove(machine.leaves.data + payload, machine.leaves.data + _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                    }
                    break;
                }
                case ir::form_t::unpack_case:
                {
                    // The case's payload when the tag is that case, and zeros otherwise (R9's (i)).
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t from = _leaf(&machine, *frame, row, 1);
                    const ir::structure_t &enumeration = ir::structure(program, _access_type(&machine, *frame, row, 1));
                    ir::type_t payload = _access_type(&machine, *frame, row, 0);
                    uint32_t count = ir::leaf_count(program, payload);
                    if (machine.leaves.data[from] == row.immediate)
                    {
                        _retain_all(&machine, payload, machine.leaves.data + from + program->field_leaves.data[enumeration.first_field + 1 + row.immediate]);
                    }
                    _release_all(&machine, payload, machine.leaves.data + to);
                    if (machine.leaves.data[from] == row.immediate)
                    {
                        memmove(machine.leaves.data + to, machine.leaves.data + from + program->field_leaves.data[enumeration.first_field + 1 + row.immediate], sizeof(uint64_t) * count);
                    }
                    else
                    {
                        memset(machine.leaves.data + to, 0, sizeof(uint64_t) * count);
                    }
                    break;
                }
                case ir::form_t::compare:
                {
                    uint32_t left = _leaf(&machine, *frame, row, 0);
                    uint32_t right = _leaf(&machine, *frame, row, 1);
                    if (row.opcode == ir::opcode_t::string_contains || row.opcode == ir::opcode_t::string_starts_with || row.opcode == ir::opcode_t::string_ends_with)
                    {
                        // 10's methods (005/05-2), by core's routines.
                        core::string_view_t text = _view(machine.leaves.data[left]);
                        core::string_view_t sought = _view(machine.leaves.data[right]);
                        uint32_t offset = 0;
                        bool holds = row.opcode == ir::opcode_t::string_contains ? core::find_bytes(text, sought, &offset) : row.opcode == ir::opcode_t::string_starts_with ? core::starts_with(text, sought) : core::ends_with(text, sought);
                        machine.values.data[frame->base + row.first_result] = holds ? 1 : 0;
                        break;
                    }
                    if (row.opcode != ir::opcode_t::equal_structures && row.opcode != ir::opcode_t::not_equal_structures)
                    {
                        // A string ordering, by bytes.
                        int32_t order = _order(machine.leaves.data[left], machine.leaves.data[right]);
                        bool holds = row.opcode == ir::opcode_t::string_less ? order < 0 : row.opcode == ir::opcode_t::string_less_equal ? order <= 0 : row.opcode == ir::opcode_t::string_greater ? order > 0 : order >= 0;
                        machine.values.data[frame->base + row.first_result] = holds ? 1 : 0;
                        break;
                    }
                    bool equal = true;
                    if (!_equal_records(program, _access_type(&machine, *frame, row, 0), machine.leaves.data + left, machine.leaves.data + right, allocator, &equal))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = (equal == (row.opcode == ir::opcode_t::equal_structures)) ? 1 : 0;
                    break;
                }
                case ir::form_t::append:
                case ir::form_t::join:
                case ir::form_t::slice:
                    ran = _string_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::text:
                    ran = _text_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::find:
                {
                    // The first occurrence's offset, present, or an empty `?int`, its value 0 (005/04 R5).
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t offset = 0;
                    bool found = core::find_bytes(_view(machine.leaves.data[_leaf(&machine, *frame, row, 1)]), _view(machine.leaves.data[_leaf(&machine, *frame, row, 2)]), &offset);
                    ir::type_t optional = _access_type(&machine, *frame, row, 0);
                    machine.leaves.data[to + _field_leaf(program, optional, ir::OPTIONAL_PAYLOAD)] = found ? offset : 0;
                    machine.leaves.data[to + _field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = found ? 1 : 0;
                    break;
                }
                case ir::form_t::trim:
                    ran = _trim(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::measure:
                    machine.values.data[frame->base + row.first_result] = _length(machine.leaves.data[_leaf(&machine, *frame, row, 0)]);
                    break;
                case ir::form_t::byte:
                {
                    uint64_t leaf = machine.leaves.data[_leaf(&machine, *frame, row, 0)];
                    int64_t offset = static_cast<int32_t>(_read(&machine, *frame, operands[0]));
                    if (offset < 0 || offset >= _length(leaf))
                    {
                        _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = _bytes(leaf)[offset];
                    break;
                }
                case ir::form_t::decode:
                {
                    // The code point at a character's first byte, or the next one's offset.
                    uint64_t leaf = machine.leaves.data[_leaf(&machine, *frame, row, 0)];
                    int64_t offset = static_cast<int32_t>(_read(&machine, *frame, operands[0]));
                    if (offset < 0 || offset >= _length(leaf))
                    {
                        _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                        break;
                    }
                    uint32_t code_point = 0;
                    uint32_t taken = core::decode_utf8(reinterpret_cast<const char *>(_bytes(leaf)) + offset, _length(leaf) - static_cast<uint32_t>(offset), &code_point);
                    if (taken == 0)
                    {
                        _trapped(outcome, ir::trap_t::string_boundary, row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = row.opcode == ir::opcode_t::string_decode ? code_point : static_cast<uint32_t>(offset) + taken;
                    break;
                }
                case ir::form_t::overflow:
                case ir::form_t::fits:
                {
                    // Whether its operation traps, as core's evaluator says (005/04 R7): an overflow's is true, a fit's
                    // false, then.
                    uint64_t bits[2] = {_read(&machine, *frame, operands[0]), row.operand_count > 1 ? _read(&machine, *frame, operands[1]) : 0};
                    ir::type_t first = _type(&machine, *frame, operands[0]);
                    core::scalar_kind_t kind = info.form == ir::form_t::fits ? ir::scalar_kind(ir::type_t{row.immediate}) : ir::scalar_kind(first);
                    uint64_t result = 0;
                    bool trapped = core::evaluate(ir::tested_operation(row.opcode), kind, ir::scalar_kind(first), {.data = bits, .count = row.operand_count}, &result) != core::scalar_trap_t::none;
                    machine.values.data[frame->base + row.first_result] = trapped == (info.form == ir::form_t::overflow) ? 1 : 0;
                    break;
                }
                default:
                {
                    uint64_t result = 0;
                    core::scalar_trap_t trap = _evaluate(&machine, *frame, row, &result);
                    if (trap != core::scalar_trap_t::none)
                    {
                        _trapped(outcome, ir::trap_of(trap), row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = result;
                    break;
                }
                }
            }
            // What a trap or a refusal left: every frame's own strings, then the host's places', then the program's.
            while (machine.frames.count > 0)
            {
                _release_frame(&machine, machine.frames.data[--machine.frames.count]);
            }
            for (uint32_t index = 0, place = 0; index < entry.signature.parameter_count + entry.signature.result_count && place < places.count; index++)
            {
                if (ir::is_structure(signature_types[index]) && index < entry.signature.parameter_count + entry.signature.result_count - entry.signature.write_back_count)
                {
                    _release_all(&machine, signature_types[index], machine.leaves.data + places.data[place++]);
                }
            }
            for (uint32_t index = 0; index < machine.pool.count; index++)
            {
                if (machine.pool.data[index] != 0)
                {
                    core::free(allocator, _string(machine.pool.data[index]), sizeof(_string_t) + _string(machine.pool.data[index])->capacity, alignof(_string_t));
                }
            }
            core::destroy(&machine.pool);
            core::destroy(&machine.string_first);
            core::destroy(&machine.string_count);
            core::destroy(&machine.string_leaves);
            core::destroy(&machine.frames);
            core::destroy(&machine.values);
            core::destroy(&machine.moved);
            core::destroy(&machine.bindings);
            core::destroy(&machine.leaves);
            core::destroy(&places);
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
            core::destroy(&outcome->text);
            core::destroy(&outcome->message);
        }

        static bool _differs(core::string_builder_t *difference, const char *what, uint64_t first, uint64_t second)
        {
            return core::append(difference, core::text(what)) && core::append(difference, core::text(" ")) && core::append_unsigned(difference, first) && core::append(difference, core::text(" and ")) &&
                   core::append_unsigned(difference, second);
        }

        bool same(const outcome_t *first, const outcome_t *second, core::string_builder_t *difference)
        {
            if (first->trap != second->trap)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("one ")) && core::append(difference, first->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(first->trap)) &&
                                   core::append(difference, core::text(", the other ")) && core::append(difference, second->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(second->trap)));
                return false;
            }
            if (first->trap != ir::trap_t::none && (first->function != second->function || first->range.start._value != second->range.start._value || first->range.end._value != second->range.end._value))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the trap is in function ")) && core::append_unsigned(difference, first->function) && core::append(difference, core::text(" at location ")) &&
                                   core::append_unsigned(difference, first->range.start._value) && core::append(difference, core::text(", and in function ")) && core::append_unsigned(difference, second->function) &&
                                   core::append(difference, core::text(" at location ")) && core::append_unsigned(difference, second->range.start._value));
                return false;
            }
            if (first->has_message != second->has_message || !core::equal(core::view(&first->message), core::view(&second->message)))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the traps' messages differ: \"")) && core::append(difference, core::view(&first->message)) && core::append(difference, core::text("\" and \"")) &&
                                   core::append(difference, core::view(&second->message)) && core::append(difference, core::text("\"")));
                return false;
            }
            if (first->results.count != second->results.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result counts are", first->results.count, second->results.count));
                return false;
            }
            // A struct result is its leaves in `results`, so the declared results' types are compared apart, each
            // index within its own array (005/03: a struct result's leaves outnumber the types).
            if (first->types.count != second->types.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result types' counts are", first->types.count, second->types.count));
                return false;
            }
            for (uint32_t index = 0; index < first->types.count; index++)
            {
                if (!ir::same(first->types.data[index], second->types.data[index]))
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's types are", first->types.data[index]._value, second->types.data[index]._value));
                    return false;
                }
            }
            for (uint32_t index = 0; index < first->results.count; index++)
            {
                if (first->results.data[index] != second->results.data[index])
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's bits are", first->results.data[index], second->results.data[index]));
                    return false;
                }
            }
            // The strings' bytes, each at its place, which the bits above held alike.
            if (first->text.count != second->text.count || (first->text.count > 0 && memcmp(first->text.data, second->text.data, first->text.count) != 0))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("a string result's bytes differ")));
                return false;
            }
            if (first->steps != second->steps)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the steps are", first->steps, second->steps));
                return false;
            }
            if (first->deepest != second->deepest)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the deepest levels are", first->deepest, second->deepest));
                return false;
            }
            return true;
        }
    } // namespace interpreter
} // namespace pyco_script
