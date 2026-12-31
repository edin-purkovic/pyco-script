// ir/ir_verifier.cpp - the IR's consistency verifier (ir.h, plans/003 06 R6): the compiler's check on itself, after the
// builder and after every pass that changed it, in every build, and after every pass where asserts are on. It is not
// the bytecode verifier (V7), which checks what a host loads.
//
// It checks, in this order, and stops at the first violation:
// - structure: each block's instructions, the last its only terminator; every index in range; each value defined once,
//   where its row says;
// - types: each operation's operands and results by operations.inc, each edge's arguments against its target's
//   parameters, each call against its callee's signature, each `return` against the function's results, and each
//   constant's bits canonical for its type;
// - slots (005/01 R3): each a struct's, a parameter's and a result's one for each struct of the signature, each access
//   a slot and a path its type has, and a slot only where an operation takes one, of the type it takes;
// - positions: every trapping instruction and every call has a range;
// - reachability: every block is reachable from the entry;
// - SSA: each use is dominated by its definition, the dominators by Lengauer and Tarjan's algorithm with path
//   compression, O(m log n) on any graph, whatever shape the builder or a pass gave it (core/dominators.h);
// - slots' writes (005/01 R18): each read of a slot, or write of a field of one, dominated by a whole write of it, and
//   each return by one of each result's;
// - an element's pin (005/06 R4, R43): each element slot bound to one place, and from a binding to its last access no
//   write of a place it pins, nor under a writable pin a copy of one, nor under a read one a binding for writing;
// - a call's references (005/06 R43.3, AQ623): none it writes through lies in the place of another, or holds it;
// - regions (R2): their tree, each region's header dominating its blocks, and every edge either structured or an exit
//   its regions record. R2 admits only the exits a region records, and a region may record one no edge takes;
// - counts (R5): exactly one `step` at each loop body's entry, and none elsewhere.
//
// Nothing recurses: the orders and the dominator tree are walked with explicit stacks.

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        struct _verifier_t
        {
            const program_t *program;
            const function_t *function;
            uint32_t index;
            core::string_builder_t *message;
            bool refused;
            // The graph: each block's successors are its terminator's edges' targets; predecessors in CSR form.
            core::array_t<uint32_t> first_predecessor;
            core::array_t<uint32_t> predecessors;
            // A depth-first walk from the entry: each block's preorder number from 1, 0 for unreached; the block of
            // each number; and each number's parent in the walk's tree.
            core::array_t<uint32_t> preorder;
            core::array_t<uint32_t> vertex;
            core::array_t<uint32_t> parent;
            // Lengauer and Tarjan's, by preorder number: semidominators, immediate dominators, the forest's ancestors
            // and labels, and the buckets, a list through `bucket_next` from each number's `bucket`.
            core::array_t<uint32_t> semi;
            core::array_t<uint32_t> immediate;
            core::array_t<uint32_t> ancestor;
            core::array_t<uint32_t> label;
            core::array_t<uint32_t> bucket;
            core::array_t<uint32_t> bucket_next;
            core::array_t<uint32_t> dominator; // each block's immediate dominator, the entry its own
            core::array_t<uint32_t> entered;   // each block's preorder number in the dominator tree
            core::array_t<uint32_t> left;      // and its postorder number
            core::array_t<uint32_t> stack;
            core::array_t<uint32_t> first_child;
            core::array_t<uint32_t> children;
            // Each element slot's binding instruction, or UINT32_MAX (06 R25, AQ227): the chain of a place inside an
            // element's storage runs through it to the array the element was bound in.
            core::array_t<uint32_t> binding;
        };

        static void _destroy(_verifier_t *verifier)
        {
            core::destroy(&verifier->binding);
            core::destroy(&verifier->first_predecessor);
            core::destroy(&verifier->predecessors);
            core::destroy(&verifier->preorder);
            core::destroy(&verifier->vertex);
            core::destroy(&verifier->parent);
            core::destroy(&verifier->semi);
            core::destroy(&verifier->immediate);
            core::destroy(&verifier->ancestor);
            core::destroy(&verifier->label);
            core::destroy(&verifier->bucket);
            core::destroy(&verifier->bucket_next);
            core::destroy(&verifier->dominator);
            core::destroy(&verifier->entered);
            core::destroy(&verifier->left);
            core::destroy(&verifier->stack);
            core::destroy(&verifier->first_child);
            core::destroy(&verifier->children);
        }

        // ---- reporting ----------------------------------------------------------------------------------------------

        // The violation's text: the function, the block and the instruction when there is one, then the rule.
        // Whether a field of `type` starts at `leaf` of it with type `want`, by the fields' leaves (005/06 R36): each
        // level the field whose leaves hold `leaf`, found by halving the fields' first leaves, which are in order, so a
        // node of n references over a struct of n fields costs n log n, not n squared (AQ180 (d)); a field of no leaves
        // starts where the next does, so the last starting at or before `leaf` is the one that can hold it, and one of
        // no leaves holds no leaf, so it is never found (AQ190). A fixed array's one field stands for each of its
        // elements, side by side, so the one that holds `leaf` is a division away (AQ589: only element 0 was found, so
        // a constant list of large structs was refused unless every element was zero).
        static bool _field_at_leaf(const program_t *program, type_t type, uint32_t leaf, type_t want)
        {
            while (!(leaf == 0 && same(type, want)))
            {
                if (!is_structure(type) || type._value - TYPE_COUNT >= program->structures.count)
                {
                    return false;
                }
                const structure_t &row = structure(program, type);
                switch (row.kind)
                {
                case structure_kind_t::structure:
                case structure_kind_t::payload:
                case structure_kind_t::enumeration:
                case structure_kind_t::optional:
                case structure_kind_t::vector:
                case structure_kind_t::quaternion:
                case structure_kind_t::matrix:
                    break;
                case structure_kind_t::fixed:
                {
                    type = program->fields.data[row.first_field];
                    uint32_t leaves = leaf_count(program, type);
                    if (leaves == 0 || leaf >= row.leaves)
                    {
                        return false;
                    }
                    leaf %= leaves;
                    continue;
                }
                case structure_kind_t::string:
                case structure_kind_t::array:
                case structure_kind_t::map:
                case structure_kind_t::span:
                case structure_kind_t::function:
                case structure_kind_t::interface:
                    // A word or two, no field in it. Every kind named, no default (AQ295): a kind added is a compile
                    // error here.
                    return false;
                }
                uint32_t low = 0;
                uint32_t high = row.field_count;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (program->field_leaves.data[row.first_field + middle] <= leaf)
                    {
                        low = middle + 1;
                    }
                    else
                    {
                        high = middle;
                    }
                }
                uint32_t field = low - 1; // the last field starting at or before `leaf`
                if (low == 0 || leaf >= program->field_leaves.data[row.first_field + field] + leaf_count(program, program->fields.data[row.first_field + field]))
                {
                    return false;
                }
                leaf -= program->field_leaves.data[row.first_field + field];
                type = program->fields.data[row.first_field + field];
            }
            return true;
        }

        // A struct constant's node as R36 holds it: its references in leaf order and apart, each inside it, a field of
        // its type starting there, and an earlier node of that type or zeros; its own leaves the rest. A field of no
        // leaves is never one (AQ190): `_field_at_leaf` finds none, so the builder holds none apart and codegen writes
        // its zeros from its type. A repeated one's are its one element's, which is never zeros; a zeros one has none
        // and no node names it; it is filled when it is repeated or a node of its is; and one judged for a read where
        // it stands is one whose node leaves a part out (plans/006-abstraction 05 R16).
        static bool _node_holds(const program_t *program, uint32_t constant)
        {
            const structure_constant_t &node = program->constants.data[constant];
            if (uint64_t{node.first_reference} + node.reference_count > program->constant_references.count)
            {
                return false;
            }
            bool repeated = (node.marks & CONSTANT_REPEATED) != 0;
            bool zeros = (node.marks & CONSTANT_ZEROS) != 0;
            if ((node.marks & CONSTANT_PAST) != 0 && (node.marks & CONSTANT_WHOLE) != 0)
            {
                return false;
            }
            if ((node.marks & (CONSTANT_PAST | CONSTANT_WHOLE)) != 0)
            {
                bool judged = held_apart(program, node.type);
                if (judged && !zeros && structure(program, node.type).kind == structure_kind_t::enumeration)
                {
                    // Its tag names a case of its type, whose payload `node_is_whole` reads.
                    judged = node.first_leaf < program->leaves.count && program->leaves.data[node.first_leaf] + 1 < structure(program, node.type).field_count;
                }
                if (!judged || node_is_whole(program, node))
                {
                    return false;
                }
            }
            if (zeros)
            {
                return held_apart(program, node.type) && node.reference_count == 0 && !repeated && (node.marks & CONSTANT_FILLED) == 0;
            }
            if (repeated && (!is_fixed(program, node.type) || !held_apart(program, node.type) || structure(program, node.type).length < 2 || held_apart(program, fixed_element(program, node.type)) != (node.reference_count == 1)))
            {
                return false;
            }
            type_t listed = constant_listed(program, node);
            uint32_t whole = leaf_count(program, listed);
            uint64_t at = 0;
            bool filled = repeated;
            for (uint32_t index = 0; index < node.reference_count; index++)
            {
                const constant_reference_t &held = program->constant_references.data[node.first_reference + index];
                bool zero = held.constant == CONSTANT_ZERO;
                bool earlier = zero || (held.constant < constant && same(program->constants.data[held.constant].type, held.type) && (program->constants.data[held.constant].marks & CONSTANT_ZEROS) == 0);
                bool stands = repeated ? !zero && held.leaf == 0 && same(held.type, listed) : _field_at_leaf(program, listed, held.leaf, held.type);
                if (held.leaf < at || uint64_t{held.leaf} + leaf_count(program, held.type) > whole || !earlier || !stands)
                {
                    return false;
                }
                filled = filled || (!zero && (program->constants.data[held.constant].marks & CONSTANT_FILLED) != 0);
                at = uint64_t{held.leaf} + leaf_count(program, held.type);
            }
            return filled == ((node.marks & CONSTANT_FILLED) != 0);
        }

        // Whether the leaves of an array's elements, or of a map's keys or its values, that are held apart each name a
        // struct constant of their type whose own leaves were made before the table's, so no constant holds itself
        // whatever it goes through, or CONSTANT_ZERO. They stand `stride` leaves apart from `first` on.
        static bool _apart_leaves_hold(const program_t *program, type_t type, uint32_t table_first, uint64_t first, uint64_t stride, uint32_t count)
        {
            if (!held_apart(program, type))
            {
                return true;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint64_t leaf = program->leaves.data[first + index * stride];
                if (leaf == CONSTANT_ZERO)
                {
                    continue;
                }
                if (leaf >= program->constants.count)
                {
                    return false;
                }
                const structure_constant_t &node = program->constants.data[leaf];
                if (!same(node.type, type) || node.first_leaf > table_first || (node.marks & CONSTANT_ZEROS) != 0)
                {
                    return false;
                }
            }
            return true;
        }

        static bool _fail(_verifier_t *verifier, uint32_t block, uint32_t instruction, const char *rule)
        {
            core::string_builder_t *out = verifier->message;
            bool written = core::append(out, core::text("function ")) && core::append_unsigned(out, verifier->index) && core::append(out, core::text(" (symbol #")) &&
                           core::append_unsigned(out, verifier->function->symbol._value) && core::append(out, core::text(")"));
            if (written && block != NO_BLOCK)
            {
                written = core::append(out, core::text(", b")) && core::append_unsigned(out, block);
            }
            if (written && instruction != UINT32_MAX)
            {
                const instruction_t &row = verifier->function->instructions.data[instruction];
                written = core::append(out, core::text(", instruction ")) && core::append_unsigned(out, instruction);
                if (written && static_cast<uint32_t>(row.opcode) < opcode_count())
                {
                    written = core::append(out, core::text(" `")) && core::append(out, operation_info(row.opcode).name) && core::append(out, core::text("`"));
                }
            }
            PYCO_SCRIPT_UNUSED(written && core::append(out, core::text(": ")) && core::append(out, core::text(rule)));
            return false;
        }

        static bool _refused(_verifier_t *verifier)
        {
            verifier->refused = true;
            return false;
        }

        // ---- structure ----------------------------------------------------------------------------------------------

        static bool _value_in_range(const function_t *function, value_t value)
        {
            return value._value != 0 && value._value < function->values.count;
        }

        static type_t _type(const function_t *function, value_t value)
        {
            return function->values.data[value._value].type;
        }

        static bool _check_values(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            if (function->values.count == 0 || function->values.data[0].kind != value_kind_t::none)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "value 0 is not the none value");
            }
            for (uint32_t index = 1; index < function->values.count; index++)
            {
                const value_row_t &row = function->values.data[index];
                bool defined = false;
                switch (row.kind)
                {
                case value_kind_t::parameter:
                    defined = row.owner < function->blocks.count && row.index < function->blocks.data[row.owner].parameter_count && function->blocks.data[row.owner].first_parameter + row.index == index;
                    break;
                case value_kind_t::result:
                    defined = row.owner < function->instructions.count && row.index < function->instructions.data[row.owner].result_count && function->instructions.data[row.owner].first_result + row.index == index;
                    break;
                case value_kind_t::constant:
                    defined = true;
                    break;
                case value_kind_t::none:
                    break;
                }
                if (!defined || !is_scalar(row.type))
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "a value is not defined once, where its row says, with a scalar type");
                }
                if (row.kind != value_kind_t::constant)
                {
                    continue;
                }
                // A constant's bits are canonical for its type, as core's evaluator holds them.
                uint32_t width = bit_width(row.type);
                bool canonical = true;
                if (same(row.type, TYPE_BOOL))
                {
                    canonical = row.bits <= 1;
                }
                else if (is_integer(row.type) && width < 64)
                {
                    uint64_t mask = (1ull << width) - 1;
                    uint64_t low = row.bits & mask;
                    bool negative = is_signed(row.type) && (low >> (width - 1)) != 0;
                    canonical = row.bits == (negative ? (low | ~mask) : low);
                }
                else if (same(row.type, TYPE_FLOAT32))
                {
                    canonical = row.bits <= UINT32_MAX;
                }
                if (!canonical)
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "a constant's bits are not canonical for its type");
                }
            }
            return true;
        }

        // Each block's parameters and instructions, the last its only terminator.
        static bool _check_blocks(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            if (function->blocks.count == 0)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "the function has no entry block");
            }
            const type_t *types = verifier->program->types.data + function->signature.first_type;
            const block_t &entry = function->blocks.data[0];
            // The entry's parameters are the scalar parameters, in order; a struct's is a slot.
            uint32_t scalars = 0;
            for (uint32_t index = 0; index < function->signature.parameter_count; index++)
            {
                if (is_structure(types[index]))
                {
                    continue;
                }
                if (scalars >= entry.parameter_count || !same(function->values.data[entry.first_parameter + scalars].type, types[index]))
                {
                    return _fail(verifier, 0, UINT32_MAX, "an entry parameter's type is not the signature's");
                }
                scalars++;
            }
            if (entry.parameter_count != scalars)
            {
                return _fail(verifier, 0, UINT32_MAX, "the entry's parameters are not the function's");
            }
            for (uint32_t block = 0; block < function->blocks.count; block++)
            {
                const block_t &row = function->blocks.data[block];
                if (row.parameter_count > 0 && (row.first_parameter + row.parameter_count > function->values.count || row.first_parameter == 0))
                {
                    return _fail(verifier, block, UINT32_MAX, "its parameters are out of range");
                }
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    const value_row_t &value = function->values.data[row.first_parameter + index];
                    if (value.kind != value_kind_t::parameter || value.owner != block || value.index != index)
                    {
                        return _fail(verifier, block, UINT32_MAX, "a parameter's value is not its own");
                    }
                }
                if (row.instruction_count == 0 || row.first_instruction + row.instruction_count > function->instructions.count)
                {
                    return _fail(verifier, block, UINT32_MAX, "it holds no instructions, or instructions out of range");
                }
                if (row.region >= function->regions.count)
                {
                    return _fail(verifier, block, UINT32_MAX, "its region is out of range");
                }
                for (uint32_t index = 0; index < row.instruction_count; index++)
                {
                    uint32_t instruction = row.first_instruction + index;
                    const instruction_t &held = function->instructions.data[instruction];
                    if (held.block != block)
                    {
                        return _fail(verifier, block, instruction, "it is held by another block than its own");
                    }
                    if (static_cast<uint32_t>(held.opcode) >= opcode_count())
                    {
                        return _fail(verifier, block, UINT32_MAX, "an instruction has no operation");
                    }
                    if (is_terminator(held.opcode) != (index + 1 == row.instruction_count))
                    {
                        return _fail(verifier, block, instruction, "a block ends in exactly one terminator, its last instruction");
                    }
                }
            }
            return true;
        }

        // The function's slots (005/01 R3): slot 0 none and every other a struct's, local, temporary, parameter or
        // result; a parameter's for each struct parameter of the signature, numbered by its place among them and of
        // its type, and a result's likewise for each struct result.
        static bool _check_slots(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const signature_t &signature = function->signature;
            const type_t *types = program->types.data + signature.first_type;
            // A function built by hand may hold no slots at all, slot 0 included.
            if (function->slots.count > 0 && function->slots.data[0].kind != slot_kind_t::none)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "its slot 0 is not none");
            }
            uint32_t parameters = 0;
            uint32_t results = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                parameters += is_structure(types[index]) ? 1 : 0;
            }
            for (uint32_t index = 0; index < signature.result_count - signature.write_back_count; index++)
            {
                results += is_structure(types[signature.parameter_count + index]) ? 1 : 0;
            }
            uint32_t seen_parameters = 0;
            uint32_t seen_results = 0;
            uint32_t seen_captures = 0;
            for (uint32_t slot = 1; slot < function->slots.count; slot++)
            {
                const slot_t &row = function->slots.data[slot];
                if (!is_structure(row.type) || row.type._value - TYPE_COUNT >= program->structures.count)
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "a slot is no struct's");
                }
                bool parameter = row.kind == slot_kind_t::parameter;
                bool result = row.kind == slot_kind_t::result;
                if (parameter || result)
                {
                    // The struct of the signature at its place among them: its type, and only one slot for it.
                    uint32_t place = 0;
                    type_t expected = TYPE_NONE;
                    uint32_t first = parameter ? 0 : signature.parameter_count;
                    uint32_t count = parameter ? signature.parameter_count : signature.result_count - signature.write_back_count;
                    for (uint32_t index = 0; index < count && same(expected, TYPE_NONE); index++)
                    {
                        if (is_structure(types[first + index]) && place++ == row.index)
                        {
                            expected = types[first + index];
                        }
                    }
                    if (!same(expected, row.type) || (parameter ? row.index != seen_parameters++ : row.index != seen_results++))
                    {
                        return _fail(verifier, NO_BLOCK, UINT32_MAX, "a parameter's or a result's slot is not the signature's struct at its place, once, in order");
                    }
                }
                else if (row.kind == slot_kind_t::captures)
                {
                    // An inline function's captures (006/01 R6): one at most, index 0, a plain struct's, the caller's
                    // struct of the captured values; no part of the signature.
                    const structure_t &structure = program->structures.data[row.type._value - TYPE_COUNT];
                    if (row.index != 0 || seen_captures++ != 0 || structure.kind != structure_kind_t::structure)
                    {
                        return _fail(verifier, NO_BLOCK, UINT32_MAX, "a captures slot is not a plain struct's, index 0, one at most");
                    }
                }
                else if (row.kind != slot_kind_t::local && row.kind != slot_kind_t::temporary && row.kind != slot_kind_t::element)
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "a slot has no kind");
                }
            }
            if (seen_parameters != parameters || seen_results != results)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "a struct of the signature has no slot");
            }
            return true;
        }

        // An access's type, or TYPE_NONE for one out of range or whose path leaves its type. Whether an instruction's
        // access at `index` enters an enum slot (005/03 R9), and if so whether it reads exactly the tag, the path's
        // step after the enum being its last and 0: the only path into an enum a `load` may take.
        static bool _enters_enumeration(const _verifier_t *verifier, const instruction_t &row, uint32_t index, bool *tag)
        {
            const function_t *function = verifier->function;
            const access_t &access = function->accesses.data[row.first_access + index];
            *tag = false;
            if (access.slot == 0 || access.slot >= function->slots.count || access.first_index + access.index_count > function->path.count)
            {
                return false;
            }
            type_t type = function->slots.data[access.slot].type;
            for (uint32_t step = 0; step < access.index_count && is_structure(type) && type._value - TYPE_COUNT < verifier->program->structures.count; step++)
            {
                const structure_t &row_type = structure(verifier->program, type);
                uint32_t field = function->path.data[access.first_index + step];
                if (row_type.kind == structure_kind_t::enumeration)
                {
                    *tag = field == 0 && step + 1 == access.index_count;
                    return true;
                }
                if (field >= row_type.field_count)
                {
                    return false;
                }
                type = verifier->program->fields.data[row_type.first_field + field];
            }
            return false;
        }

        // Whether an instruction's access at `index` enters an optional (005/04 R5): a step of its path is one of an
        // optional's fields. Only a read may: a write into one, or a reference a call may write through, could leave an
        // empty optional's value not zero.
        static bool _enters_optional(const _verifier_t *verifier, const instruction_t &row, uint32_t index)
        {
            const function_t *function = verifier->function;
            const access_t &access = function->accesses.data[row.first_access + index];
            if (access.slot == 0 || access.slot >= function->slots.count || access.first_index + access.index_count > function->path.count)
            {
                return false;
            }
            type_t type = function->slots.data[access.slot].type;
            for (uint32_t step = 0; step < access.index_count && is_structure(type) && type._value - TYPE_COUNT < verifier->program->structures.count; step++)
            {
                const structure_t &row_type = structure(verifier->program, type);
                uint32_t field = function->path.data[access.first_index + step];
                if (row_type.kind == structure_kind_t::optional)
                {
                    return true;
                }
                if (field >= row_type.field_count)
                {
                    return false;
                }
                type = verifier->program->fields.data[row_type.first_field + field];
            }
            return false;
        }

        // Whether `type` is an enum with payloads, and `payload` its case `which`'s payload struct.
        static bool _case_of(const _verifier_t *verifier, type_t type, uint64_t which, type_t payload)
        {
            if (!is_structure(type) || type._value - TYPE_COUNT >= verifier->program->structures.count)
            {
                return false;
            }
            const structure_t &row = structure(verifier->program, type);
            return row.kind == structure_kind_t::enumeration && which + 1 < row.field_count && same(verifier->program->fields.data[row.first_field + 1 + which], payload);
        }

        static type_t _access_type(const _verifier_t *verifier, const instruction_t &row, uint32_t index)
        {
            const function_t *function = verifier->function;
            const access_t &access = function->accesses.data[row.first_access + index];
            if (access.first_index + access.index_count > function->path.count)
            {
                return TYPE_NONE;
            }
            uint32_t leaf = 0;
            return access_type(verifier->program, function, access, &leaf);
        }

        // An instruction's operands, results, accesses and edges in range, each operand and argument a value, each
        // access a slot and a path its type has.
        static bool _check_ranges(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const instruction_t &row = function->instructions.data[instruction];
            if (row.first_operand + row.operand_count > function->operands.count || (row.result_count > 0 && row.first_result + row.result_count > function->values.count) ||
                row.first_edge + row.edge_count > function->edges.count || row.first_access + row.access_count > function->accesses.count)
            {
                return _fail(verifier, row.block, instruction, "its operands, results, accesses or edges are out of range");
            }
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                if (same(_access_type(verifier, row, index), TYPE_NONE))
                {
                    return _fail(verifier, row.block, instruction, "an access is no slot, or its path leaves the slot's type");
                }
            }
            for (uint32_t index = 0; index < row.operand_count; index++)
            {
                if (!_value_in_range(function, function->operands.data[row.first_operand + index]))
                {
                    return _fail(verifier, row.block, instruction, "an operand is no value");
                }
            }
            for (uint32_t index = 0; index < row.result_count; index++)
            {
                const value_row_t &value = function->values.data[row.first_result + index];
                if (value.kind != value_kind_t::result || value.owner != instruction || value.index != index)
                {
                    return _fail(verifier, row.block, instruction, "a result's value is not its own");
                }
            }
            for (uint32_t index = 0; index < row.edge_count; index++)
            {
                const edge_t &edge = function->edges.data[row.first_edge + index];
                if (edge.target >= function->blocks.count || edge.first_argument + edge.argument_count > function->arguments.count)
                {
                    return _fail(verifier, row.block, instruction, "an edge's target or arguments are out of range");
                }
                const block_t &target = function->blocks.data[edge.target];
                if (edge.argument_count != target.parameter_count)
                {
                    return _fail(verifier, row.block, instruction, "an edge passes another number of arguments than its target has parameters");
                }
                for (uint32_t argument = 0; argument < edge.argument_count; argument++)
                {
                    value_t value = function->arguments.data[edge.first_argument + argument];
                    if (!_value_in_range(function, value) || !same(_type(function, value), function->values.data[target.first_parameter + argument].type))
                    {
                        return _fail(verifier, row.block, instruction, "an edge's argument is no value of its parameter's type");
                    }
                }
            }
            return true;
        }

        // ---- types --------------------------------------------------------------------------------------------------

        static bool _less(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first < second;
        }

        static bool _of_types(operand_types_t types, type_t type)
        {
            switch (types)
            {
            case operand_types_t::none:
                return false;
            case operand_types_t::integers:
                return is_integer(type);
            case operand_types_t::signed_integers:
                return is_signed(type);
            case operand_types_t::floats:
                return is_float(type);
            case operand_types_t::numeric:
                return is_integer(type) || is_float(type);
            case operand_types_t::scalars:
                return is_scalar(type);
            case operand_types_t::bools:
                return same(type, TYPE_BOOL);
            }
            return false;
        }

        // Whether an access is a parameter's whole slot, as each read of a span is (005/07 R27): a caller's own span is
        // made, sliced and passed, and only its callee reads its elements and its length.
        static bool _is_span_parameter(const function_t *function, const access_t &read)
        {
            return read.slot < function->slots.count && function->slots.data[read.slot].kind == slot_kind_t::parameter && read.index_count == 0;
        }

        // The same of a row's access at 1, or at 0 for a span's own row.
        static bool _reads_a_span_parameter(const function_t *function, const instruction_t &row)
        {
            bool element = operation_info(row.opcode).form == form_t::element_reference;
            return _is_span_parameter(function, function->accesses.data[row.first_access + (element ? 1 : 0)]);
        }

        // An element by reference (plans/005-data 06 R4, R43): its first access a whole element slot, its second a
        // dynamic or a fixed array whose element is a record of the slot's type, or a map whose value is (07 R7), its
        // index, or the map's position, of any integer type, and its immediate 0 or 1; or an optional whose value is,
        // with no index, its immediate 1 (006/05, AQ626). Bound for writing, its container is no place inside an
        // optional or an enum, which only their whole writes write.
        static bool _check_element_reference(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            const access_t &bound = function->accesses.data[row.first_access];
            type_t array = _access_type(verifier, row, 1);
            // A case's payload in its enum's place (plans/008-speed 02 S16), for reading, of a case and a size that the
            // row in bytecode has room for.
            if (row.opcode == opcode_t::case_reference)
            {
                bool inside = false;
                const bool whole = bound.slot < function->slots.count && function->slots.data[bound.slot].kind == slot_kind_t::element && bound.index_count == 0 && row.operand_count == 0;
                if (!whole || !_case_of(verifier, array, row.immediate, function->slots.data[bound.slot].type) || row.immediate >= CASES_IN_PLACE || structure(program, function->slots.data[bound.slot].type).bytes > PAYLOAD_IN_PLACE ||
                    _enters_enumeration(verifier, row, 1, &inside))
                {
                    return _fail(verifier, row.block, instruction, "a payload's reference binds no element slot of a case of an enum, or one that is to be unpacked");
                }
                return true;
            }
            bool dynamic = is_array(program, array);
            // An optional's value, for writing, with no index (006/05, AQ626).
            bool optional = is_optional(program, array);
            // A map's value at a live entry's position (005/07 R7), as an array's element at an index.
            // A span's element at an index (R23), as an array's.
            type_t element = dynamic                     ? array_element(program, array)
                             : is_fixed(program, array)  ? fixed_element(program, array)
                             : is_map(program, array)    ? map_value(program, array)
                             : is_span(program, array)   ? span_element(program, array)
                             : optional                  ? optional_value(program, array)
                                                         : TYPE_NONE;
            bool indexed = optional ? row.operand_count == 0 && row.immediate == 1
                                    : row.operand_count == 1 && is_integer(_type(function, function->operands.data[row.first_operand])) && row.immediate <= 1;
            bool held = bound.slot < function->slots.count && function->slots.data[bound.slot].kind == slot_kind_t::element && bound.index_count == 0 && is_structure(element) &&
                        same(function->slots.data[bound.slot].type, element) && indexed;
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "an element's reference binds no element slot of an array's record element, or its index or immediate is not of its form");
            }
            bool tag = false;
            if (row.immediate != 0 && (_enters_optional(verifier, row, 1) || _enters_enumeration(verifier, row, 1, &tag)))
            {
                return _fail(verifier, row.block, instruction, "an element's reference for writing reaches a place inside an optional or an enum, which only their whole writes write");
            }
            // A span's element through a span parameter alone: a caller's own span is read by its call (005/07 R27).
            if (is_span(program, array) && !_reads_a_span_parameter(function, row))
            {
                return _fail(verifier, row.block, instruction, "a span's element is read through a span that is no parameter's");
            }
            return true;
        }

        // A span's operation (005/07 R23): `span_make` a span's slot written whole, a temporary's, from an array's, a
        // fixed array's or a span's access of its element, its immediate 0 or 1; `span_slice` likewise from a span's
        // alone (the bytecode's row reads no source record), with two 64-bit bounds of one type; `span_length` a
        // span's, an int32; `span_load` a span's and an integer index, a scalar element; `span_store` a span's, an
        // integer index and a scalar element; those three a span parameter's alone (R27). The span written whole is
        // never inside another slot, so no span is ever stored.
        static bool _check_span_call(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            const value_t *operands = function->operands.data + row.first_operand;
            opcode_t opcode = row.opcode;
            bool made = opcode == opcode_t::span_make || opcode == opcode_t::span_slice;
            uint32_t operands_wanted = opcode == opcode_t::span_slice ? 2 : opcode == opcode_t::span_load ? 1 : opcode == opcode_t::span_store ? 2 : 0;
            uint32_t results_wanted = opcode == opcode_t::span_length || opcode == opcode_t::span_load ? 1 : 0;
            if (row.access_count != (made ? 2u : 1u) || row.operand_count != operands_wanted || row.result_count != results_wanted)
            {
                return _fail(verifier, row.block, instruction, "a span's operation has another number of operands, results or accesses than its opcode");
            }
            type_t span = _access_type(verifier, row, 0);
            if (!is_span(program, span))
            {
                return _fail(verifier, row.block, instruction, "a span's operation reaches no span");
            }
            type_t element = span_element(program, span);
            type_t result = row.result_count > 0 ? function->values.data[row.first_result].type : TYPE_NONE;
            bool held = true;
            if (made)
            {
                const access_t &written = function->accesses.data[row.first_access];
                type_t source = _access_type(verifier, row, 1);
                type_t source_element = is_array(program, source) ? array_element(program, source) : is_fixed(program, source) ? fixed_element(program, source) : is_span(program, source) ? span_element(program, source) : TYPE_NONE;
                held = written.index_count == 0 && written.slot < function->slots.count && function->slots.data[written.slot].kind == slot_kind_t::temporary && same(source_element, element) && row.immediate <= 1;
                if (opcode == opcode_t::span_slice)
                {
                    type_t bound = _type(function, operands[0]);
                    held = held && is_span(program, source) && is_integer(bound) && bit_width(bound) == 64 && same(_type(function, operands[1]), bound);
                }
            }
            else if (opcode == opcode_t::span_length)
            {
                held = same(result, TYPE_INT32) && _reads_a_span_parameter(function, row);
            }
            else if (opcode == opcode_t::span_load)
            {
                held = is_scalar(element) && is_integer(_type(function, operands[0])) && same(result, element) && _reads_a_span_parameter(function, row);
            }
            else
            {
                held = is_scalar(element) && is_integer(_type(function, operands[0])) && same(_type(function, operands[1]), element) && _reads_a_span_parameter(function, row);
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a span's operation's source, element, index, value or bounds is not of the types its opcode holds, or it reads a span that is no parameter's");
            }
            bool tag = false;
            if (made && row.immediate != 0 && (_enters_optional(verifier, row, 1) || _enters_enumeration(verifier, row, 1, &tag)))
            {
                return _fail(verifier, row.block, instruction, "a writable span makes its own an array inside an optional or an enum, which only their whole writes write");
            }
            return true;
        }

        // A product's or a resize's types (15, 08-2): `quaternion_multiply` three `quat`s; `quaternion_rotate` a
        // `vec3`, a `quat` and a `vec3`; `matrix_vector` a float vector, a matrix of its count and a vector of its
        // type; `matrix_multiply` three matrices of one type; `matrix_resize` a matrix and a matrix of the other size.
        // Each writes its destination whole, so none enters an optional.
        static bool _check_product(_verifier_t *verifier, uint32_t instruction)
        {
            const program_t *program = verifier->program;
            const instruction_t &row = verifier->function->instructions.data[instruction];
            type_t made = _access_type(verifier, row, 0);
            type_t first = _access_type(verifier, row, 1);
            type_t second = row.access_count > 2 ? _access_type(verifier, row, 2) : TYPE_NONE;
            bool vec3 = is_vector(program, made) && vector_count(program, made) == 3 && same(vector_component(program, made), TYPE_FLOAT32);
            bool held = false;
            switch (row.opcode)
            {
            case opcode_t::quaternion_multiply:
                held = is_quaternion(program, made) && same(first, made) && same(second, made);
                break;
            case opcode_t::quaternion_rotate:
                held = vec3 && is_quaternion(program, first) && same(second, made);
                break;
            case opcode_t::matrix_vector:
                held = is_matrix(program, first) && is_vector(program, made) && same(vector_component(program, made), TYPE_FLOAT32) && vector_count(program, made) == matrix_count(program, first) && same(second, made);
                break;
            case opcode_t::matrix_multiply:
                held = is_matrix(program, made) && same(first, made) && same(second, made);
                break;
            case opcode_t::matrix_resize:
                held = is_matrix(program, made) && is_matrix(program, first) && matrix_count(program, made) != matrix_count(program, first);
                break;
            default:
                break;
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a product's or a resize's places are not of the types its opcode holds");
            }
            if (_enters_optional(verifier, row, 0))
            {
                return _fail(verifier, row.block, instruction, "a vector's operation writes into an optional, which only its whole writes do");
            }
            return true;
        }

        // A vector's operation (005/08 R16): its accesses, operand and result by its shape (ir.h's
        // vector_shape_t). Each vector a vector structure's, one of `float` for a `vector_` operation and of `int` for
        // an `ivector_` one; the destination's and the sources' one type, but a conversion's, which keeps the count and
        // changes the component, and a swizzle's, whose lanes lie in its source (a read) or its target (a write, each
        // lane once) and whose other vector has their count. A scalar operand is of the component's type;
        // `vector_equal` gives a bool. A destination is written whole, or a swizzle's target in it, so neither enters
        // an optional, which only its whole writes write. A `quat` and a matrix are held to the bytecode verifier's
        // list (AQ290): the rows that take them, `+ -`, a scalar's `*` and `/`, `-` and `==`, and a `quat` as a
        // swizzle's lanes, a read's source or a write's target (AQ288), its other vector a float one.
        // 21's `math` on vectors (09 Q10, R15): `vector_math`'s function a known one, its accesses the destination and
        // the function's sources, every one of one float vector type or `quat`s (`mix`'s); `vector_normalize` a float
        // vector or a `quat`, its destination of its type; `vector_cross` three `vec3`s; `vector_dot` two float vectors
        // or two `quat`s of one type, `vector_length` one float vector and `vector_distance` two, each with one `float`
        // result.
        // A place of `count` float32 components as the matrix functions take them: 9 a `mat3`, 16 a `mat4`, 4 a `quat`
        // and 3 a `vec3`.
        static bool _matrix_place(const program_t *program, type_t type, uint32_t count)
        {
            switch (count)
            {
            case 9:
            case 16:
                return is_matrix(program, type) && matrix_count(program, type) * matrix_count(program, type) == count;
            case 4:
                return is_quaternion(program, type);
            case 3:
                return is_vector(program, type) && vector_count(program, type) == 3 && same(vector_component(program, type), TYPE_FLOAT32);
            default:
                return false;
            }
        }

        // 21's matrix and quaternion functions (09-4, R26): the function a known one, a determinant exactly in
        // `matrix_determinant`; the accesses `matrix_math`'s destination of the function's result and its sources, each
        // the type the function takes, or the determinant's matrix and its one `float` result; one `float` operand
        // exactly where the function takes one.
        static bool _check_matrix_math(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            if (row.immediate >= core::MATRIX_FUNCTION_COUNT)
            {
                return _fail(verifier, row.block, instruction, "a matrix's math function is none the routine has");
            }
            core::matrix_function_t math = static_cast<core::matrix_function_t>(row.immediate);
            bool determinant = core::matrix_result_count(math) == 1;
            if (determinant != (row.opcode == opcode_t::matrix_determinant))
            {
                return _fail(verifier, row.block, instruction, "a matrix's math function is a determinant exactly where its operation is `matrix_determinant`");
            }
            uint32_t sources = core::matrix_second_count(math) != 0 ? 2 : 1;
            uint32_t accesses = sources + (determinant ? 0 : 1);
            uint32_t operands = core::matrix_takes_scalar(math) ? 1 : 0;
            if (row.access_count != accesses || row.operand_count != operands || row.result_count != (determinant ? 1u : 0u))
            {
                return _fail(verifier, row.block, instruction, "a matrix's math operation has another number of operands, results or accesses than its function");
            }
            uint32_t at = 0;
            bool held = determinant || _matrix_place(program, _access_type(verifier, row, at++), core::matrix_result_count(math));
            held = held && _matrix_place(program, _access_type(verifier, row, at++), core::matrix_first_count(math));
            held = held && (sources == 1 || _matrix_place(program, _access_type(verifier, row, at), core::matrix_second_count(math)));
            held = held && (operands == 0 || same(function->values.data[function->operands.data[row.first_operand]._value].type, TYPE_FLOAT32));
            held = held && (!determinant || same(function->values.data[row.first_result].type, TYPE_FLOAT32));
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a matrix's math operation's places, operand or result are not of the types its function holds");
            }
            if (!determinant && _enters_optional(verifier, row, 0))
            {
                return _fail(verifier, row.block, instruction, "a vector's operation writes into an optional, which only its whole writes do");
            }
            return true;
        }

        static bool _check_vector_math(_verifier_t *verifier, uint32_t instruction)
        {
            if (vector_shape(verifier->function->instructions.data[instruction].opcode) == vector_shape_t::matrix)
            {
                return _check_matrix_math(verifier, instruction);
            }
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            opcode_t opcode = row.opcode;
            bool reduce = vector_shape(opcode) == vector_shape_t::reduce;
            uint32_t accesses = 0;
            switch (opcode)
            {
            case opcode_t::vector_math:
                if (row.immediate >= core::MATH_FUNCTION_COUNT)
                {
                    return _fail(verifier, row.block, instruction, "a vector's math function is none the routine has");
                }
                accesses = 1 + core::math_operands(static_cast<core::math_function_t>(row.immediate));
                break;
            case opcode_t::vector_cross:
                accesses = 3;
                break;
            case opcode_t::vector_normalize:
            case opcode_t::vector_dot:
            case opcode_t::vector_distance:
                accesses = 2;
                break;
            default:
                accesses = 1; // vector_length
                break;
            }
            if (row.access_count != accesses || row.operand_count != 0 || row.result_count != (reduce ? 1u : 0u) || (opcode != opcode_t::vector_math && row.immediate != 0))
            {
                return _fail(verifier, row.block, instruction, "a vector's math operation has another number of operands, results or accesses than its opcode");
            }
            type_t first = _access_type(verifier, row, 0);
            bool float_vector = is_vector(program, first) && same(vector_component(program, first), TYPE_FLOAT32);
            bool quaternion = is_quaternion(program, first);
            // A `quat` where 21 takes one (R11): `mix`'s `vector_math` alone, `vector_normalize` and `vector_dot`
            // (AQ308).
            bool quaternion_row = (opcode == opcode_t::vector_math && row.immediate == static_cast<uint32_t>(core::math_function_t::mix)) || opcode == opcode_t::vector_normalize || opcode == opcode_t::vector_dot;
            bool held = opcode == opcode_t::vector_cross ? float_vector && vector_count(program, first) == 3 : (float_vector || (quaternion && quaternion_row));
            for (uint32_t access = 1; access < row.access_count; access++)
            {
                held = held && same(_access_type(verifier, row, access), first);
            }
            held = held && (!reduce || same(function->values.data[row.first_result].type, TYPE_FLOAT32));
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a vector's math operation's places or result are not of the types its opcode holds");
            }
            if (!reduce && _enters_optional(verifier, row, 0))
            {
                return _fail(verifier, row.block, instruction, "a vector's operation writes into an optional, which only its whole writes do");
            }
            return true;
        }

        static bool _check_vector_call(_verifier_t *verifier, uint32_t instruction)
        {
            if (is_math_operation(verifier->function->instructions.data[instruction].opcode))
            {
                return _check_vector_math(verifier, instruction);
            }
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            const value_t *operands = function->operands.data + row.first_operand;
            vector_shape_t shape = vector_shape(row.opcode);
            uint32_t accesses_wanted = shape == vector_shape_t::binary || shape == vector_shape_t::product ? 3 : shape == vector_shape_t::clamp ? 4 : 2;
            uint32_t operands_wanted = shape == vector_shape_t::scalar ? 1 : 0;
            uint32_t results_wanted = shape == vector_shape_t::equal ? 1 : 0;
            if (row.access_count != accesses_wanted || row.operand_count != operands_wanted || row.result_count != results_wanted)
            {
                return _fail(verifier, row.block, instruction, "a vector's operation has another number of operands, results or accesses than its opcode");
            }
            type_t first = _access_type(verifier, row, 0);
            type_t second = _access_type(verifier, row, 1);
            // A `quat`'s and a matrix's component-wise operations are a float vector's over their components, 4, 9 or
            // 16 (08-2); a swizzle reads a `quat`'s lanes too.
            if (math_components(program, first) == 0 || math_components(program, second) == 0)
            {
                return _fail(verifier, row.block, instruction, "a vector's operation reaches a place that is no vector");
            }
            if (shape == vector_shape_t::product || shape == vector_shape_t::resize)
            {
                return _check_product(verifier, instruction);
            }
            bool composite = !is_vector(program, first) || !is_vector(program, second);
            opcode_t opcode = row.opcode;
            bool composite_row = opcode == opcode_t::vector_add || opcode == opcode_t::vector_subtract || opcode == opcode_t::vector_scale || opcode == opcode_t::vector_divide_scalar ||
                                 opcode == opcode_t::vector_negate || opcode == opcode_t::vector_equal; // the bytecode verifier's (AQ290)
            bool quaternion_lanes = (shape == vector_shape_t::swizzle_read && is_vector(program, first) && is_quaternion(program, second)) ||
                                    (shape == vector_shape_t::swizzle_write && is_quaternion(program, first) && is_vector(program, second));
            if (composite && !composite_row && !quaternion_lanes)
            {
                return _fail(verifier, row.block, instruction, "a quaternion's or a matrix's operation is a vector's of one that takes no such operand");
            }
            type_t component = shape == vector_shape_t::convert ? vector_component(program, second) : is_vector(program, first) ? vector_component(program, first) : TYPE_FLOAT32;
            // A swizzle is of either component, its two vectors alike (AQ277); every other row's is its opcode's.
            bool swizzle = shape == vector_shape_t::swizzle_read || shape == vector_shape_t::swizzle_write;
            bool held = swizzle ? same(component, TYPE_INT32) || same(component, TYPE_FLOAT32) : same(component, vector_operation_is_integer(row.opcode) ? TYPE_INT32 : TYPE_FLOAT32);
            switch (shape)
            {
            case vector_shape_t::binary:
            case vector_shape_t::clamp:
                for (uint32_t access = 1; access < row.access_count; access++)
                {
                    held = held && same(_access_type(verifier, row, access), first);
                }
                break;
            case vector_shape_t::scalar:
                held = held && same(second, first) && same(_type(function, operands[0]), component);
                break;
            case vector_shape_t::unary:
                held = held && same(second, first);
                break;
            case vector_shape_t::equal:
                held = held && same(second, first) && same(function->values.data[row.first_result].type, TYPE_BOOL);
                break;
            case vector_shape_t::convert:
                held = held && vector_count(program, first) == vector_count(program, second) && !same(vector_component(program, first), component);
                break;
            case vector_shape_t::product:
            case vector_shape_t::resize:
            case vector_shape_t::math:
            case vector_shape_t::reduce:
            case vector_shape_t::matrix:
                break; // `_check_product`'s, `_check_vector_math`'s and `_check_matrix_math`'s, above
            case vector_shape_t::swizzle_read:
            case vector_shape_t::swizzle_write:
            {
                bool read = shape == vector_shape_t::swizzle_read;
                type_t lanes_of = read ? second : first;
                type_t made = read ? first : second;
                uint32_t count = swizzle_count(row.immediate);
                uint32_t seen = 0;
                // A `quat`'s lanes are floats, so its other vector is a float one (AQ290).
                bool alike = is_quaternion(program, second) ? same(component, TYPE_FLOAT32) : same(vector_component(program, second), component);
                held = held && alike && count >= 2 && count <= 4 && vector_count(program, made) == count &&
                       (row.immediate & ~((1u << (2 * count)) - 1) & 0xFFu) == 0 && (row.immediate >> 8) == count;
                for (uint32_t index = 0; index < count && held; index++)
                {
                    uint32_t lane = swizzle_lane(row.immediate, index);
                    held = lane < math_components(program, lanes_of) && (read || (seen & (1u << lane)) == 0);
                    seen |= 1u << lane;
                }
                break;
            }
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a vector's operation's vectors, scalar, result or lanes are not of the types its opcode holds");
            }
            if (shape != vector_shape_t::equal && _enters_optional(verifier, row, 0))
            {
                return _fail(verifier, row.block, instruction, "a vector's operation writes into an optional, which only its whole writes do");
            }
            return true;
        }

        static const char _SOURCE_MEETS_ARRAY[] = "a record stored, pushed or inserted into an array or a map from a place that holds its word, or a word of a storage it lies in, so its storage would hold itself (06 R25, 07 R12)";

        // Whether a writing row's record source meets its array's chain of places (06 R25, AQ227): ir::meets_chain, the
        // test the builder copies such a source by (AQ232), each access held within the function's path first.
        static bool _source_meets_array(const _verifier_t *verifier, const instruction_t &row, uint32_t array_index, uint32_t source_index)
        {
            const function_t *function = verifier->function;
            const access_t &source = function->accesses.data[row.first_access + source_index];
            const access_t &array = function->accesses.data[row.first_access + array_index];
            if (uint64_t{source.first_index} + source.index_count > function->path.count || uint64_t{array.first_index} + array.index_count > function->path.count)
            {
                return false; // an access out of range: its own range check fails the function
            }
            return meets_chain(function, source.slot, {.data = function->path.data + source.first_index, .count = source.index_count}, array.slot, {.data = function->path.data + array.first_index, .count = array.index_count},
                               {.data = verifier->binding.data, .count = verifier->binding.count});
        }

        // A fixed array's operation (005/06 R2): its fixed access a fixed array's, its index any integer type, its
        // element a scalar for a load's result or a store's value, or for a record's the slot its other access names,
        // of the element's record. Its writes: a store's the fixed array, a record load's its element slot.
        static bool _check_fixed_types(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            form_t form = operation_info(row.opcode).form;
            const value_t *operands = function->operands.data + row.first_operand;
            type_t result = row.result_count > 0 ? function->values.data[row.first_result].type : TYPE_NONE;
            // The fixed array's access: the second of a record's load and of a slice, else the first.
            uint32_t fixed_access = form == form_t::fixed_record_load || form == form_t::fixed_slice ? 1 : 0;
            type_t fixed = _access_type(verifier, row, fixed_access);
            if (!is_fixed(program, fixed))
            {
                return _fail(verifier, row.block, instruction, "a fixed array's operation reaches no fixed array");
            }
            type_t element = fixed_element(program, fixed);
            // A fill has no index; every other form's first operand is one.
            bool filled = form == form_t::fixed_fill || form == form_t::fixed_record_fill;
            bool held = filled || is_integer(_type(function, operands[0]));
            switch (form)
            {
            case form_t::fixed_load:
                held = held && is_scalar(element) && same(result, element);
                break;
            case form_t::fixed_store:
                held = held && is_scalar(element) && same(_type(function, operands[1]), element);
                break;
            case form_t::fixed_fill:
                held = held && is_scalar(element) && same(_type(function, operands[0]), element);
                break;
            case form_t::fixed_record_fill:
                held = held && is_structure(element) && same(_access_type(verifier, row, 1), element);
                break;
            case form_t::fixed_slice:
            {
                // A `[]T` of the element made; its bounds of one 64-bit integer type, as the builder widens them.
                type_t made = _access_type(verifier, row, 0);
                type_t bound = _type(function, operands[0]);
                held = held && is_array(program, made) && same(array_element(program, made), element) && bit_width(bound) == 64 && same(_type(function, operands[1]), bound);
                break;
            }
            default: // fixed_record_load, fixed_record_store
                held = held && is_structure(element) && same(_access_type(verifier, row, 1 - fixed_access), element);
                break;
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "a fixed array's operation's element, index, value or other slot is not of the types its form holds");
            }
            // The access it writes: a store's fixed array, a record load's element slot, a slice's `[]T`, each its
            // first.
            bool tag = false;
            if (form != form_t::fixed_load && (_enters_optional(verifier, row, 0) || _enters_enumeration(verifier, row, 0, &tag)))
            {
                return _fail(verifier, row.block, instruction, "a fixed array's operation writes into an optional or an enum, which only their whole writes do");
            }
            return true;
        }

        // An array's operation (005/06): its array's access an array's, its element's slot of the element's type, an
        // index of an integer type, a scalar value or result of the element's type, a slice's bounds int32s and its
        // immediate 0 or 1, split's []string and two strings; and the access it writes, the array grown or written in
        // or a slot written whole, none inside an optional or an enum, which only their whole writes write (005/04 R5,
        // 005/03 R9).
        static bool _check_array_types(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            form_t form = operation_info(row.opcode).form;
            const value_t *operands = function->operands.data + row.first_operand;
            type_t result = row.result_count > 0 ? function->values.data[row.first_result].type : TYPE_NONE;
            // The array's access: the second of a record's load and pop and of split's none, else the first.
            uint32_t array_access = form == form_t::array_record_load || form == form_t::array_record_pop ? 1 : 0;
            type_t array = _access_type(verifier, row, array_access);
            if (!is_array(program, array))
            {
                return _fail(verifier, row.block, instruction, "an array's operation reaches no array");
            }
            // A record stored, pushed or inserted from an access that meets the array's own, or the access of a storage
            // the array lies in, one a prefix of the other (06 R25, AQ227): the row makes the array's storage its own
            // first and then copies its source in, so such a source, the storage's one holder, would put a word naming
            // the storage inside it. The builder copies such a source to a temporary (the checker's mark), so a built
            // program never has one.
            // (`array_insert`'s record is checked with its method.)
            bool records_in = form == form_t::array_record_store || form == form_t::array_record_push;
            if (records_in && _source_meets_array(verifier, row, array_access, 1 - array_access))
            {
                return _fail(verifier, row.block, instruction, _SOURCE_MEETS_ARRAY);
            }
            type_t element = array_element(program, array);
            bool held = true;
            switch (form)
            {
            case form_t::array_measure:
                held = same(result, TYPE_INT32);
                break;
            case form_t::array_load:
                held = is_scalar(element) && is_integer(_type(function, operands[0])) && same(result, element);
                break;
            case form_t::array_store:
                held = is_scalar(element) && is_integer(_type(function, operands[0])) && same(_type(function, operands[1]), element);
                break;
            case form_t::array_push:
                held = is_scalar(element) && same(_type(function, operands[0]), element);
                break;
            case form_t::array_pop:
                held = is_scalar(element) && same(result, element);
                break;
            case form_t::array_slice:
                held = same(_access_type(verifier, row, 1), array) && is_integer(_type(function, operands[0])) && same(_type(function, operands[1]), _type(function, operands[0])) && row.immediate <= 1;
                break;
            case form_t::array_record_load:
            case form_t::array_record_store:
            case form_t::array_record_push:
            case form_t::array_record_pop:
                held = is_structure(element) && same(_access_type(verifier, row, 1 - array_access), element) && (form == form_t::array_record_push || form == form_t::array_record_pop || is_integer(_type(function, operands[0])));
                break;
            default: // array_split
                held = is_string(program, element) && is_string(program, _access_type(verifier, row, 1)) && is_string(program, _access_type(verifier, row, 2));
                break;
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "an array's operation's element, index, value, bounds or other slot is not of the types its form holds");
            }
            // Every access it writes: the array it changes or the slot it writes whole.
            bool tag = false;
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                bool written = form != form_t::array_measure && form != form_t::array_load && (index == 0 || form == form_t::array_record_pop);
                written = written && !(form == form_t::array_record_load && index != 0) && !(form == form_t::array_slice && index != 0) && !(form == form_t::array_split && index != 0);
                if (written && (_enters_optional(verifier, row, index) || _enters_enumeration(verifier, row, index, &tag)))
                {
                    return _fail(verifier, row.block, instruction, "an array's operation writes into an optional or an enum, which only their whole writes do");
                }
            }
            return true;
        }

        // Whether `value` is an index or a count: of any integer type, compared in full (R31).
        static bool _is_index(const function_t *function, value_t value)
        {
            return is_integer(function->values.data[value._value].type);
        }

        // Whether an array's method writes a destination whole, its first access, before the array's.
        static bool _has_destination(const instruction_t &row)
        {
            opcode_t opcode = row.opcode;
            return opcode == opcode_t::array_last || opcode == opcode_t::array_index_of || opcode == opcode_t::array_reversed || opcode == opcode_t::array_least || opcode == opcode_t::array_greatest ||
                   ((opcode == opcode_t::array_remove || opcode == opcode_t::array_sum) && row.access_count == 2);
        }

        // Whether an array's method changes its array.
        static bool _changes_its_array(opcode_t opcode)
        {
            return opcode == opcode_t::array_insert || opcode == opcode_t::array_remove || opcode == opcode_t::array_clear || opcode == opcode_t::array_reserve || opcode == opcode_t::array_sort ||
                   opcode == opcode_t::array_sort_by || opcode == opcode_t::array_swap || opcode == opcode_t::array_fill;
        }

        // One of 09's other methods (005/06-2c, operations.inc): its array access an array's, or a fixed array's for
        // the methods a fixed array has, or a span parameter's for those a span has; its accesses, operands and result
        // by its method and its element, a scalar's value an operand and a record's a slot of the element's type; and
        // no access it writes inside an optional or an enum.
        // Whether an equality may compare a value of `type` (006/02 R20, AQ435): a scalar's, or a struct's that is no
        // interface value's or function value's and holds none, by the program's marks, made once at its declaration
        // and held by `verify_program` (AQ447).
        static bool _equatable(_verifier_t *verifier, type_t type)
        {
            if (!is_structure(type))
            {
                return true;
            }
            uint32_t index = type._value - TYPE_COUNT;
            return index < verifier->program->equatable.count && verifier->program->equatable.data[index];
        }

        static bool _check_array_call(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            opcode_t opcode = row.opcode;
            const value_t *operands = function->operands.data + row.first_operand;
            bool destination = _has_destination(row);
            uint32_t array_access = destination ? 1 : 0;
            if (row.access_count <= array_access)
            {
                return _fail(verifier, row.block, instruction, "an array's method has another number of operands, results or accesses than its method and element");
            }
            type_t array = _access_type(verifier, row, array_access);
            const bool whole = is_whole_method(opcode);
            bool fixed_method = whole || opcode == opcode_t::array_contains || opcode == opcode_t::array_index_of || opcode == opcode_t::array_sort || opcode == opcode_t::array_sort_by || opcode == opcode_t::array_reversed ||
                                opcode == opcode_t::array_swap;
            bool fixed = is_fixed(program, array);
            const bool span = is_span(program, array);
            if (!is_array(program, array) && !(fixed && fixed_method) && !(span && whole))
            {
                return _fail(verifier, row.block, instruction, "an array's method reaches no array, or a fixed array or a span a method it has not");
            }
            const access_t &read = function->accesses.data[row.first_access + array_access];
            if (span && !_is_span_parameter(function, read))
            {
                return _fail(verifier, row.block, instruction, "an array's method reads a span that is no parameter's");
            }
            type_t element = fixed ? fixed_element(program, array) : span ? span_element(program, array) : array_element(program, array);
            bool record = is_structure(element);
            uint32_t accesses = 1;
            uint32_t operand_count = 0;
            uint32_t results = 0;
            bool held = true;
            switch (opcode)
            {
            case opcode_t::array_last:
            {
                accesses = 2;
                type_t optional = _access_type(verifier, row, 0);
                held = is_optional(program, optional) && same(optional_value(program, optional), element);
                break;
            }
            case opcode_t::array_insert:
                accesses = record ? 2 : 1;
                operand_count = record ? 1 : 2;
                held = row.operand_count == operand_count && _is_index(function, operands[0]) && (record ? row.access_count != 2 || same(_access_type(verifier, row, 1), element) : same(function->values.data[operands[1]._value].type, element));
                break;
            case opcode_t::array_remove:
                accesses = record ? 2 : 1;
                operand_count = 1;
                results = record ? 0 : 1;
                held = row.operand_count == 1 && _is_index(function, operands[0]) && (record ? row.access_count != 2 || same(_access_type(verifier, row, 0), element) : row.result_count != 1 || same(function->values.data[row.first_result].type, element));
                break;
            case opcode_t::array_reserve:
                operand_count = 1;
                held = row.operand_count == 1 && _is_index(function, operands[0]);
                break;
            case opcode_t::array_contains:
                accesses = record ? 2 : 1;
                operand_count = record ? 0 : 1;
                results = 1;
                held = _equatable(verifier, element) && (record ? row.access_count != 2 || same(_access_type(verifier, row, 1), element) : row.operand_count != 1 || same(function->values.data[operands[0]._value].type, element)) &&
                       (row.result_count != 1 || same(function->values.data[row.first_result].type, TYPE_BOOL));
                break;
            case opcode_t::array_index_of:
            {
                accesses = record ? 3 : 2;
                operand_count = record ? 0 : 1;
                type_t optional = _access_type(verifier, row, 0);
                held = _equatable(verifier, element) && is_optional(program, optional) && same(optional_value(program, optional), TYPE_INT32) &&
                       (record ? row.access_count != 3 || same(_access_type(verifier, row, 2), element) : row.operand_count != 1 || same(function->values.data[operands[0]._value].type, element));
                break;
            }
            case opcode_t::array_reversed:
                accesses = 2;
                held = same(_access_type(verifier, row, 0), array);
                break;
            case opcode_t::array_swap:
                operand_count = 2;
                held = row.operand_count == 2 && _is_index(function, operands[0]) && _is_index(function, operands[1]);
                break;
            case opcode_t::array_sort_by:
            {
                // Its keys a dynamic array of a type `sort` orders: an integer, a float or a string (006/01 R13).
                accesses = 2;
                type_t keys = row.access_count == 2 ? _access_type(verifier, row, 1) : TYPE_NONE;
                type_t key = is_array(program, keys) ? array_element(program, keys) : TYPE_NONE;
                held = row.access_count != 2 || is_integer(key) || is_float(key) || is_string(program, key);
                break;
            }
            case opcode_t::array_sum:
                // What `+` adds (09): a number, its sum the result, or a vector, a `quat` or a matrix, its sum a slot.
                accesses = record ? 2 : 1;
                results = record ? 0 : 1;
                held = record ? (is_vector(program, element) || is_quaternion(program, element) || is_matrix(program, element)) && (row.access_count != 2 || same(_access_type(verifier, row, 0), element))
                              : (is_integer(element) || is_float(element)) && (row.result_count != 1 || same(function->values.data[row.first_result].type, element));
                break;
            case opcode_t::array_least:
            case opcode_t::array_greatest:
            {
                // What `min(a, b)` takes: a number or a vector.
                accesses = 2;
                const type_t optional = _access_type(verifier, row, 0);
                held = is_optional(program, optional) && same(optional_value(program, optional), element) && (record ? is_vector(program, element) : is_integer(element) || is_float(element));
                break;
            }
            case opcode_t::array_fill:
                accesses = record ? 2 : 1;
                operand_count = record ? 0 : 1;
                held = record ? row.access_count != 2 || same(_access_type(verifier, row, 1), element) : row.operand_count != 1 || same(function->values.data[operands[0]._value].type, element);
                break;
            default: // array_clear, array_sort
                break;
            }
            if (row.access_count != accesses || row.operand_count != operand_count || row.result_count != results)
            {
                return _fail(verifier, row.block, instruction, "an array's method has another number of operands, results or accesses than its method and element");
            }
            if (!held)
            {
                return _fail(verifier, row.block, instruction, "an array's method's element, index, value, result or other slot is not of the types its method holds");
            }
            // A record inserted, or filled with, from a place meeting the array's chain (06 R25, AQ227), as a push's or
            // a store's is.
            if ((opcode == opcode_t::array_insert || opcode == opcode_t::array_fill) && record && row.access_count == 2 && _source_meets_array(verifier, row, 0, 1))
            {
                return _fail(verifier, row.block, instruction, _SOURCE_MEETS_ARRAY);
            }
            // The accesses it writes: the array a writing method changes, and the destination it writes whole.
            bool writes = _changes_its_array(opcode);
            bool tag = false;
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                bool written = (destination && index == 0) || (writes && index == array_access);
                if (written && (_enters_optional(verifier, row, index) || _enters_enumeration(verifier, row, index, &tag)))
                {
                    return _fail(verifier, row.block, instruction, "an array's method writes into an optional or an enum, which only their whole writes do");
                }
            }
            return true;
        }

        // Whether a map's operation writes a destination whole, its first access, before the map's (005/07): a
        // lookup's and a removal's `?V`, `keys()`'s and `values()`'s array, and a key's or a value's slot read from an
        // entry when its type is a record.
        static bool _map_has_destination(const instruction_t &row)
        {
            opcode_t opcode = row.opcode;
            return opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove || opcode == opcode_t::map_keys || opcode == opcode_t::map_values ||
                   ((opcode == opcode_t::map_key_at || opcode == opcode_t::map_value_at) && row.access_count == 2);
        }

        // Whether a map's operation changes its map.
        static bool _changes_its_map(opcode_t opcode)
        {
            return opcode == opcode_t::map_insert || opcode == opcode_t::map_remove || opcode == opcode_t::map_clear || opcode == opcode_t::map_own || opcode == opcode_t::map_value_store;
        }

        // A key's or a value's place in a map's operation: a slot of its type, the next access, when it is a record,
        // and an operand of its type, the next operand, when it is a scalar. Advances `access` or `operand` past it.
        static bool _map_part_held(_verifier_t *verifier, const instruction_t &row, type_t type, uint32_t *access, uint32_t *operand)
        {
            const function_t *function = verifier->function;
            if (is_structure(type))
            {
                bool held = *access < row.access_count && same(_access_type(verifier, row, *access), type);
                (*access)++;
                return held;
            }
            bool held = *operand < row.operand_count && same(function->values.data[function->operands.data[row.first_operand + *operand]._value].type, type);
            (*operand)++;
            return held;
        }

        // A map's operation (005/07, operations.inc): its map access a map's; its destination, key, value, position and
        // result by its opcode, a scalar key or value an operand and a record's a slot of its type; and no access it
        // writes inside an optional or an enum.
        static bool _check_map_call(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const program_t *program = verifier->program;
            const instruction_t &row = function->instructions.data[instruction];
            opcode_t opcode = row.opcode;
            bool destination = _map_has_destination(row);
            uint32_t map_access = destination ? 1 : 0;
            if (row.access_count <= map_access || !is_map(program, _access_type(verifier, row, map_access)))
            {
                return _fail(verifier, row.block, instruction, "a map's operation reaches no map");
            }
            type_t map = _access_type(verifier, row, map_access);
            type_t key = map_key(program, map);
            type_t value = map_value(program, map);
            uint32_t access = map_access + 1;
            uint32_t operand = 0;
            uint32_t results = 0;
            type_t result = TYPE_NONE;
            bool held = true;
            switch (opcode)
            {
            case opcode_t::map_lookup:
            case opcode_t::map_remove:
            {
                type_t optional = _access_type(verifier, row, 0);
                held = is_optional(program, optional) && same(optional_value(program, optional), value) && _map_part_held(verifier, row, key, &access, &operand);
                break;
            }
            case opcode_t::map_insert:
                held = _map_part_held(verifier, row, key, &access, &operand);
                held = _map_part_held(verifier, row, value, &access, &operand) && held;
                // A record value from a place that meets the map's chain would leave the map's storage holding itself
                // (07 R12, 06 R47): the builder copies such a value first by the same test.
                if (held && is_structure(value) && _source_meets_array(verifier, row, map_access, access - 1))
                {
                    return _fail(verifier, row.block, instruction, _SOURCE_MEETS_ARRAY);
                }
                break;
            case opcode_t::map_contains:
            case opcode_t::map_find:
                held = _map_part_held(verifier, row, key, &access, &operand);
                results = 1;
                result = opcode == opcode_t::map_find ? TYPE_INT32 : TYPE_BOOL;
                break;
            case opcode_t::map_own:
                break; // the map alone (R7)
            case opcode_t::map_value_store:
                // A live position, an int32, and a scalar value of the map's value type (R7): a record value is bound
                // by `element_reference` instead.
                operand = 2;
                held = !is_structure(value) && row.operand_count == 2 && same(function->values.data[function->operands.data[row.first_operand]._value].type, TYPE_INT32) &&
                       same(function->values.data[function->operands.data[row.first_operand + 1]._value].type, value);
                break;
            case opcode_t::map_keys:
            case opcode_t::map_values:
            {
                type_t array = _access_type(verifier, row, 0);
                held = is_array(program, array) && same(array_element(program, array), opcode == opcode_t::map_keys ? key : value);
                break;
            }
            case opcode_t::map_next:
                operand = 1;
                held = row.operand_count == 1 && same(function->values.data[function->operands.data[row.first_operand]._value].type, TYPE_INT32);
                results = 1;
                result = TYPE_INT32;
                break;
            case opcode_t::map_key_at:
            case opcode_t::map_value_at:
            {
                type_t part = opcode == opcode_t::map_key_at ? key : value;
                operand = 1;
                held = row.operand_count == 1 && same(function->values.data[function->operands.data[row.first_operand]._value].type, TYPE_INT32) &&
                       (is_structure(part) ? destination && same(_access_type(verifier, row, 0), part) : !destination);
                results = is_structure(part) ? 0 : 1;
                result = part;
                break;
            }
            default: // map_clear
                break;
            }
            if (row.access_count != access || row.operand_count != operand || row.result_count != results)
            {
                return _fail(verifier, row.block, instruction, "a map's operation has another number of operands, results or accesses than its opcode, key and value");
            }
            if (!held || (results == 1 && !same(function->values.data[row.first_result].type, result)))
            {
                return _fail(verifier, row.block, instruction, "a map's operation's destination, key, value, position or result is not of the types its opcode holds");
            }
            // The accesses it writes: the map a writing operation changes, and the destination it writes whole.
            bool writes = _changes_its_map(opcode);
            bool tag = false;
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                bool written = (destination && index == 0) || (writes && index == map_access);
                if (written && (_enters_optional(verifier, row, index) || _enters_enumeration(verifier, row, index, &tag)))
                {
                    return _fail(verifier, row.block, instruction, "a map's operation writes into an optional or an enum, which only their whole writes do");
                }
            }
            return true;
        }

        // A call's operands, results and accesses against `signature` (005/01 R3): its callee's, or a call through a
        // function value's, whose value's slot is its first access, so its own start at `first` (006/01 R14).
        static bool _check_call(_verifier_t *verifier, uint32_t instruction, const signature_t &signature, uint32_t first)
        {
            const function_t *function = verifier->function;
            const instruction_t &row = function->instructions.data[instruction];
            const value_t *operands = function->operands.data + row.first_operand;
            uint32_t block = row.block;
            // Each scalar parameter an operand and each struct one an access, in order; then each scalar result and
            // write-back a result, and each struct result an access after the parameters' (005/01 R3).
            const type_t *types = verifier->program->types.data + signature.first_type;
            uint32_t structures = 0;
            for (uint32_t index = 0; index < signature.parameter_count + signature.result_count - signature.write_back_count; index++)
            {
                structures += is_structure(types[index]) ? 1 : 0;
            }
            uint32_t parameters = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                parameters += is_structure(types[index]) ? 0 : 1;
            }
            if (row.operand_count != parameters || row.access_count != first + structures || row.result_count + structures != signature.parameter_count + signature.result_count - parameters)
            {
                return _fail(verifier, block, instruction, "it passes or takes another number of values than its callee's signature");
            }
            uint32_t operand = 0;
            uint32_t value = 0;
            uint32_t access = first;
            for (uint32_t index = 0; index < signature.parameter_count + signature.result_count; index++)
            {
                bool parameter = index < signature.parameter_count;
                bool structure = is_structure(types[index]) && index < signature.result_count - signature.write_back_count + signature.parameter_count;
                if (structure)
                {
                    if (access >= row.access_count || !same(_access_type(verifier, row, access++), types[index]))
                    {
                        return _fail(verifier, block, instruction, "a struct argument or result is not its callee's struct");
                    }
                }
                else if (parameter)
                {
                    if (operand >= row.operand_count || !same(_type(function, operands[operand++]), types[index]))
                    {
                        return _fail(verifier, block, instruction, "an argument is not of its parameter's type");
                    }
                }
                else if (value >= row.result_count || !same(function->values.data[row.first_result + value++].type, types[index]))
                {
                    return _fail(verifier, block, instruction, "a result is not of the callee's result type");
                }
            }
            if (operand != row.operand_count || value != row.result_count || access != row.access_count)
            {
                return _fail(verifier, block, instruction, "it passes or takes another number of values than its callee's signature");
            }
            // A struct the callee may write, a `&mutable` argument or a result, is never a place in an optional.
            const semantic::parameter_mode_t *modes = verifier->program->modes.data + signature.first_mode;
            access = first;
            for (uint32_t index = 0; index < signature.parameter_count + signature.result_count - signature.write_back_count; index++)
            {
                if (!is_structure(types[index]))
                {
                    continue;
                }
                bool written = index >= signature.parameter_count || modes[index] == semantic::parameter_mode_t::mutable_reference;
                if (written && _enters_optional(verifier, row, access))
                {
                    return _fail(verifier, block, instruction, "it lets its callee write into an optional, which only whole writes do");
                }
                // A struct result is a whole slot, as bytecode's field_result holds it: codegen marks the slot it
                // names written whole.
                if (index >= signature.parameter_count && function->accesses.data[row.first_access + access].index_count != 0)
                {
                    return _fail(verifier, block, instruction, "a struct result is a field, not a whole slot");
                }
                access++;
            }
            return true;
        }

        static bool _check_types(_verifier_t *verifier, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const instruction_t &row = function->instructions.data[instruction];
            const operation_info_t &info = operation_info(row.opcode);
            const value_t *operands = function->operands.data + row.first_operand;
            uint32_t block = row.block;
            uint32_t operand_count = 0;
            uint32_t result_count = 0;
            uint32_t edge_count = 0;
            uint32_t access_count = 0;
            switch (info.form)
            {
            case form_t::load:
                result_count = 1;
                access_count = 1;
                break;
            case form_t::store:
                operand_count = 1;
                access_count = 1;
                break;
            case form_t::copy:
                access_count = 2;
                break;
            case form_t::copy_constant:
            case form_t::zero:
                access_count = 1;
                break;
            case form_t::compare:
                result_count = 1;
                access_count = 2;
                break;
            case form_t::make_case:
            case form_t::unpack_case:
            case form_t::append:
            case form_t::move:
                access_count = 2;
                break;
            case form_t::make_case_of:
                access_count = 1;
                operand_count = 1;
                break;
            case form_t::join:
            case form_t::find:
                access_count = 3;
                break;
            case form_t::trim:
                access_count = 2;
                break;
            case form_t::strings_call:
            {
                // By its function (R5): `join` two sources, every other one; `repeat` a count, a padding its width and
                // fill. A code past the table's keeps the row's own counts, for the form's rule to name it.
                core::strings_function_t code = static_cast<core::strings_function_t>(row.immediate);
                bool known = row.immediate < core::STRINGS_FUNCTION_COUNT;
                access_count = !known ? row.access_count : (code == core::strings_function_t::join ? 3 : 2);
                operand_count = !known ? row.operand_count : (code == core::strings_function_t::repeat ? 1 : (code == core::strings_function_t::pad_left || code == core::strings_function_t::pad_right ? 2 : 0));
                break;
            }
            case form_t::text:
            {
                // Its value a struct's slot or a scalar's operand, as its text type's value is (005/05 R27).
                bool record = row.immediate < verifier->program->text_types.count && is_structure(text_type(verifier->program, row.immediate).type);
                operand_count = record ? 0 : 1;
                access_count = record ? 2 : 1;
                break;
            }
            case form_t::measure:
                result_count = 1;
                access_count = 1;
                break;
            case form_t::byte:
            case form_t::decode:
                operand_count = 1;
                result_count = 1;
                access_count = 1;
                break;
            case form_t::slice:
                operand_count = 2;
                access_count = 2;
                break;
            // Arrays (005/06): an index, a value, a slice's two bounds; the array's access and an element's slot.
            case form_t::array_measure:
            case form_t::array_pop:
                result_count = 1;
                access_count = 1;
                break;
            case form_t::array_load:
                operand_count = 1;
                result_count = 1;
                access_count = 1;
                break;
            case form_t::array_store:
                operand_count = 2;
                access_count = 1;
                break;
            case form_t::array_push:
                operand_count = 1;
                access_count = 1;
                break;
            case form_t::array_slice:
                operand_count = 2;
                access_count = 2;
                break;
            case form_t::array_record_load:
            case form_t::array_record_store:
                operand_count = 1;
                access_count = 2;
                break;
            case form_t::array_record_push:
            case form_t::array_record_pop:
                access_count = 2;
                break;
            case form_t::array_split:
                access_count = 3;
                break;
            case form_t::fixed_load:
                operand_count = 1;
                result_count = 1;
                access_count = 1;
                break;
            case form_t::fixed_store:
                operand_count = 2;
                access_count = 1;
                break;
            case form_t::fixed_record_load:
            case form_t::fixed_record_store:
                operand_count = 1;
                access_count = 2;
                break;
            case form_t::fixed_fill:
                operand_count = 1;
                access_count = 1;
                break;
            case form_t::fixed_record_fill:
                access_count = 2;
                break;
            case form_t::fixed_slice:
                operand_count = 2;
                access_count = 2;
                break;
            case form_t::element_reference:
                operand_count = row.operand_count; // by its container, which _check_element_reference holds
                access_count = 2;
                break;
            case form_t::array_call:
            case form_t::map_call:
            case form_t::span_call:
            case form_t::vector_call: // by its shape, which _check_vector_call holds
                // By its method and element, which _check_array_call holds, or by its opcode, key and value, which
                // _check_map_call holds, or by its opcode and element, which _check_span_call holds.
                operand_count = row.operand_count;
                result_count = row.result_count;
                access_count = row.access_count;
                break;
            case form_t::map_measure:
                result_count = 1;
                access_count = 1;
                break;
            case form_t::unary:
            case form_t::conversion:
                operand_count = 1;
                result_count = 1;
                break;
            case form_t::binary:
            case form_t::shift:
            case form_t::comparison:
            case form_t::overflow:
                operand_count = 2;
                result_count = 1;
                break;
            case form_t::fits:
                operand_count = 1;
                result_count = 1;
                break;
            case form_t::ternary:
                operand_count = 3;
                result_count = 1;
                break;
            case form_t::step:
            case form_t::trap:
                break;
            case form_t::trap_message:
                access_count = 1;
                break;
            case form_t::jump:
                edge_count = 1;
                break;
            case form_t::branch:
                operand_count = 1;
                edge_count = 2;
                break;
            case form_t::call:
            case form_t::call_indirect:
            case form_t::function_make:
            case form_t::member_call:
            case form_t::host_call:
                // As their signatures and functions say, checked below (006/01 R14, 006/02 R12).
                operand_count = row.operand_count;
                result_count = row.result_count;
                edge_count = row.edge_count;
                access_count = row.access_count;
                break;
            case form_t::interface_make:
                // The value's slot, then the held struct's place, or the held scalar (006/02 R12).
                operand_count = row.opcode == opcode_t::interface_make_value ? 1 : 0;
                access_count = row.opcode == opcode_t::interface_make_value ? 1 : 2;
                break;
            case form_t::switch_branch:
            case form_t::return_values:
                operand_count = row.operand_count;
                result_count = row.result_count;
                edge_count = row.edge_count;
                break;
            }
            if (row.operand_count != operand_count || row.result_count != result_count || row.edge_count != edge_count || row.access_count != access_count)
            {
                return _fail(verifier, block, instruction, "it has another number of operands, results, accesses or edges than its form");
            }
            type_t result = row.result_count > 0 ? function->values.data[row.first_result].type : TYPE_NONE;
            switch (info.form)
            {
            case form_t::unary:
            case form_t::binary:
            case form_t::ternary:
                for (uint32_t index = 0; index < row.operand_count; index++)
                {
                    if (!same(_type(function, operands[index]), result) || !_of_types(info.operand_types, result))
                    {
                        return _fail(verifier, block, instruction, "its operands and its result are not of one type its operation takes");
                    }
                }
                return true;
            case form_t::shift:
                if (!same(_type(function, operands[0]), result) || !_of_types(info.operand_types, result) || !is_integer(_type(function, operands[1])))
                {
                    return _fail(verifier, block, instruction, "its value and result are not of one integer type, or its count of none");
                }
                return true;
            case form_t::comparison:
                if (!same(_type(function, operands[0]), _type(function, operands[1])) || !_of_types(info.operand_types, _type(function, operands[0])) || !same(result, TYPE_BOOL))
                {
                    return _fail(verifier, block, instruction, "a comparison's operands are not of one type it takes, or its result is no bool");
                }
                return true;
            case form_t::conversion:
                if (!_of_types(info.operand_types, _type(function, operands[0])) || !converts(row.opcode, _type(function, operands[0]), result))
                {
                    return _fail(verifier, block, instruction, "it is no conversion its table holds");
                }
                return true;
            case form_t::overflow:
                if (!same(_type(function, operands[0]), _type(function, operands[1])) || !_of_types(info.operand_types, _type(function, operands[0])) || !same(result, TYPE_BOOL))
                {
                    return _fail(verifier, block, instruction, "an overflow test's operands are not of one integer type, or its result is no bool");
                }
                return true;
            case form_t::fits:
                // The conversion `convert_checked` makes, so one that may not hold the value (005/04 R7).
                if (row.immediate >= TYPE_COUNT || !_of_types(info.operand_types, _type(function, operands[0])) || !converts(opcode_t::convert_checked, _type(function, operands[0]), type_t{row.immediate}) || !same(result, TYPE_BOOL))
                {
                    return _fail(verifier, block, instruction, "a fit test is of no conversion that may fail, or its result is no bool");
                }
                return true;
            case form_t::call:
                if (row.immediate >= verifier->program->functions.count)
                {
                    return _fail(verifier, block, instruction, "its callee is no function");
                }
                return _check_call(verifier, instruction, verifier->program->functions.data[row.immediate].signature, 0);
            case form_t::host_call:
                if (row.immediate >= verifier->program->host_functions.count)
                {
                    return _fail(verifier, block, instruction, "its callee is no function of the host's");
                }
                return _check_call(verifier, instruction, verifier->program->host_functions.data[row.immediate].signature, 0);
            case form_t::call_indirect:
            {
                // A function value's slot, whole, of the signature it calls by, then that signature's call (006/01
                // R14).
                if (row.immediate >= verifier->program->signatures.count || row.access_count == 0)
                {
                    return _fail(verifier, block, instruction, "a call through a function value names no signature, or no value");
                }
                const signature_t &signature = verifier->program->signatures.data[row.immediate];
                type_t value = _access_type(verifier, row, 0);
                if (!is_function_value(verifier->program, value) || !same_signature(verifier->program, verifier->program->signatures.data[function_value_signature(verifier->program, value)], signature) ||
                    function->accesses.data[row.first_access].index_count != 0)
                {
                    return _fail(verifier, block, instruction, "a call through a function value reads no whole value of its signature");
                }
                return _check_call(verifier, instruction, signature, 1);
            }
            case form_t::member_call:
            {
                // An interface value's slot, of an interface with the member, `mutable` exactly where the row makes
                // its block its own; then the member's signature's call (006/02 R6, R12). The `mutable` row writes the
                // slot's block word, so its slot is no place inside an optional: an optional's value is bound for
                // writing by `element_reference` first (006/05, AQ626).
                type_t value = _access_type(verifier, row, 0);
                if (!is_interface(verifier->program, value) || row.immediate >= structure(verifier->program, value).member_count)
                {
                    return _fail(verifier, block, instruction, "a member call reads no interface value, or names no member of its interface");
                }
                const interface_member_t &member = interface_member(verifier->program, value, row.immediate);
                bool mutable_row = row.opcode == opcode_t::member_call_mutable;
                if (member.is_mutable != mutable_row || member.signature >= verifier->program->signatures.count)
                {
                    return _fail(verifier, block, instruction, "a member call's row is not its member's, `mutable` or not");
                }
                if (mutable_row && _enters_optional(verifier, row, 0))
                {
                    return _fail(verifier, block, instruction, "a `mutable` member's call writes an interface value inside an optional, which only whole writes do");
                }
                return _check_call(verifier, instruction, verifier->program->signatures.data[member.signature], 1);
            }
            case form_t::interface_make:
            {
                // A method table of the program; the value's place of its interface, none in an optional or an enum,
                // which only their whole writes write; the held value of its held type, a struct's place or a scalar
                // (006/02 R2, R3, R12).
                if (row.immediate >= verifier->program->method_tables.count)
                {
                    return _fail(verifier, block, instruction, "an interface value's make names no method table");
                }
                const method_table_t &table = verifier->program->method_tables.data[row.immediate];
                bool scalar = row.opcode == opcode_t::interface_make_value;
                type_t held = scalar ? _type(function, operands[0]) : _access_type(verifier, row, 1);
                bool tag = false;
                if (!same(_access_type(verifier, row, 0), table.interface) || !same(held, table.held) || scalar == is_structure(held) || _enters_optional(verifier, row, 0) ||
                    _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "an interface value's make writes no value of its table's interface, holds no value of its table's held type, or writes into an optional or an enum");
                }
                return true;
            }
            case form_t::function_make:
            {
                // A value's slot written whole, a caller's own, of the function's signature; then its captures slot,
                // whole and a caller's own, of the function's captures' type, where it takes one (006/01 R1, R5, R6).
                if (row.immediate >= verifier->program->functions.count || row.access_count == 0 || row.access_count > 2 || row.operand_count != 0 || row.result_count != 0)
                {
                    return _fail(verifier, block, instruction, "a function value's make names no function, or has another number of operands, results or accesses than its form");
                }
                const function_t &made = verifier->program->functions.data[row.immediate];
                type_t value = _access_type(verifier, row, 0);
                uint32_t captures = captures_slot(&made);
                bool held = is_function_value(verifier->program, value) && same_signature(verifier->program, verifier->program->signatures.data[function_value_signature(verifier->program, value)], made.signature) &&
                            row.access_count == (captures != 0 ? 2u : 1u);
                for (uint32_t index = 0; index < row.access_count && held; index++)
                {
                    const access_t &access = function->accesses.data[row.first_access + index];
                    slot_kind_t kind = function->slots.data[access.slot].kind;
                    held = access.index_count == 0 && (kind == slot_kind_t::local || kind == slot_kind_t::temporary);
                }
                if (held && captures != 0)
                {
                    held = same(_access_type(verifier, row, 1), made.slots.data[captures].type);
                }
                if (!held)
                {
                    return _fail(verifier, block, instruction, "a function value's make writes no whole value of its function's signature, or gives its captures no whole slot of their type, or captures where its function takes none");
                }
                return true;
            }
            case form_t::branch:
                if (!same(_type(function, operands[0]), TYPE_BOOL))
                {
                    return _fail(verifier, block, instruction, "a branch's condition is no bool");
                }
                return true;
            case form_t::switch_branch:
            {
                if (row.operand_count < 1 || row.operand_count != row.edge_count || row.result_count != 0 || !is_integer(_type(function, operands[0])))
                {
                    return _fail(verifier, block, instruction, "a switch takes an integer selector and a case for each edge but its last");
                }
                // Constants are interned, so distinct cases are distinct values: sorted, no two side by side are one.
                core::clear(&verifier->stack);
                for (uint32_t index = 1; index < row.operand_count; index++)
                {
                    const value_row_t &value = function->values.data[operands[index]._value];
                    if (value.kind != value_kind_t::constant || !same(value.type, _type(function, operands[0])))
                    {
                        return _fail(verifier, block, instruction, "a switch's cases are distinct constants of its selector's type");
                    }
                    if (!core::push(&verifier->stack, operands[index]._value))
                    {
                        return _refused(verifier);
                    }
                }
                if (!core::stable_sort(core::view_t<uint32_t>{.data = verifier->stack.data, .count = verifier->stack.count}, _less, nullptr, verifier->program->allocator))
                {
                    return _refused(verifier);
                }
                for (uint32_t index = 1; index < verifier->stack.count; index++)
                {
                    if (verifier->stack.data[index] == verifier->stack.data[index - 1])
                    {
                        return _fail(verifier, block, instruction, "a switch's cases are distinct constants of its selector's type");
                    }
                }
                return true;
            }
            case form_t::return_values:
            {
                // A value for each scalar result and write-back; a struct result is its slot, written before.
                const signature_t &signature = function->signature;
                const type_t *types = verifier->program->types.data + signature.first_type + signature.parameter_count;
                uint32_t operand = 0;
                for (uint32_t index = 0; index < signature.result_count; index++)
                {
                    if (is_structure(types[index]) && index < signature.result_count - signature.write_back_count)
                    {
                        continue;
                    }
                    if (operand >= row.operand_count || !same(_type(function, operands[operand++]), types[index]))
                    {
                        return _fail(verifier, block, instruction, "a returned value is not of its result's type");
                    }
                }
                if (operand != row.operand_count || row.result_count != 0 || row.edge_count != 0)
                {
                    return _fail(verifier, block, instruction, "a return takes a value for each of the function's scalar results, its write-backs included");
                }
                return true;
            }
            case form_t::trap:
            case form_t::trap_message:
                if (row.immediate >= 32 || (info.traps & (1u << row.immediate)) == 0)
                {
                    return _fail(verifier, block, instruction, "a trap raises one its operation's row does not hold");
                }
                if (info.form == form_t::trap_message && !is_string(verifier->program, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "a trap's message is no string");
                }
                return true;
            case form_t::step:
            case form_t::jump:
                return true;
            case form_t::load:
            {
                bool tag = false;
                if (!is_scalar(_access_type(verifier, row, 0)) || !same(_access_type(verifier, row, 0), result))
                {
                    return _fail(verifier, block, instruction, "a load reads no scalar of its result's type");
                }
                if (_enters_enumeration(verifier, row, 0, &tag) && !tag)
                {
                    return _fail(verifier, block, instruction, "a load reads into an enum past its tag");
                }
                return true;
            }
            case form_t::store:
            {
                bool tag = false;
                if (!is_scalar(_access_type(verifier, row, 0)) || !same(_access_type(verifier, row, 0), _type(function, operands[0])))
                {
                    return _fail(verifier, block, instruction, "a store writes no scalar of its operand's type");
                }
                if (_enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "a store writes into an enum, which only its whole writes do");
                }
                if (_enters_optional(verifier, row, 0))
                {
                    return _fail(verifier, block, instruction, "a store writes into an optional, which only its whole writes do");
                }
                return true;
            }
            case form_t::make_case:
            {
                type_t type = _access_type(verifier, row, 0);
                bool tag = false;
                bool whole = !_enters_enumeration(verifier, row, 0, &tag) && !_enters_optional(verifier, row, 0);
                if (is_optional(verifier->program, type))
                {
                    // `some`, made from the optional's own payload, its value (005/04 R5).
                    if (!whole || row.immediate != OPTIONAL_SOME || !same(_access_type(verifier, row, 1), optional_payload(type)))
                    {
                        return _fail(verifier, block, instruction, "it makes no `some` of an optional slot from its payload");
                    }
                    return true;
                }
                const structure_t *enumeration = is_structure(type) && type._value - TYPE_COUNT < verifier->program->structures.count ? &structure(verifier->program, type) : nullptr;
                bool known = enumeration && enumeration->kind == structure_kind_t::enumeration && row.immediate + 1 < enumeration->field_count;
                type_t payload = known ? verifier->program->fields.data[enumeration->first_field + 1 + row.immediate] : TYPE_NONE;
                if (!known || !whole || !same(_access_type(verifier, row, 1), payload))
                {
                    return _fail(verifier, block, instruction, "it makes no case of an enum slot from that case's payload");
                }
                return true;
            }
            case form_t::make_case_of:
            {
                bool tag = false;
                const type_t type = _access_type(verifier, row, 0);
                const bool whole = !_enters_enumeration(verifier, row, 0, &tag) && !_enters_optional(verifier, row, 0);
                const type_t scalar = is_structure(type) && type._value - TYPE_COUNT < verifier->program->structures.count ? scalar_payload(verifier->program, type, row.immediate) : TYPE_NONE;
                if (!whole || same(scalar, TYPE_NONE) || !same(_type(function, operands[0]), scalar))
                {
                    return _fail(verifier, block, instruction, "it makes no case of an enum slot, or `some` of an optional's, from the one scalar that is its payload");
                }
                return true;
            }
            case form_t::unpack_case:
            {
                bool tag = false;
                // A case's payload is of no optional's value type, so no unpack's destination is in one.
                if (!_case_of(verifier, _access_type(verifier, row, 1), row.immediate, _access_type(verifier, row, 0)) || _enters_enumeration(verifier, row, 1, &tag) || _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "it unpacks no case of an enum slot into that case's payload");
                }
                return true;
            }
            case form_t::copy:
            case form_t::compare:
            case form_t::move:
            {
                if (!is_structure(_access_type(verifier, row, 0)) || !same(_access_type(verifier, row, 0), _access_type(verifier, row, 1)) || (info.form == form_t::compare && !same(result, TYPE_BOOL)))
                {
                    return _fail(verifier, block, instruction, "its accesses are not of one struct type, or a comparison's result is no bool");
                }
                // The orderings are of strings alone (005/05); `equal_structures` compares any record, a string too.
                bool ordering = row.opcode != opcode_t::equal_structures && row.opcode != opcode_t::not_equal_structures;
                if (info.form == form_t::compare && ordering && !is_string(verifier->program, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "a string ordering compares no strings");
                }
                if (info.form != form_t::compare && _enters_optional(verifier, row, 0))
                {
                    return _fail(verifier, block, instruction, "a copy writes into an optional, which only its whole writes do");
                }
                // A span is never copied or moved (005/07 R23, AQ263): its rows alone write its slot. A function value
                // is never copied, moved or compared (006/01 R1): its make alone writes its slot, a call alone reads
                // it.
                if (info.form != form_t::compare && is_span(verifier->program, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "a span is copied or moved, which only its make and its slice write");
                }
                if (is_function_value(verifier->program, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "a function value is copied, moved or compared, which only its make writes and a call reads");
                }
                // An interface value has no `==` (006/02 R9): it is copied and moved, its block counted, and never
                // compared, nor any struct that holds one by a path an equality walks (R20, AQ435).
                if (info.form == form_t::compare && !_equatable(verifier, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "an interface value, or a value that holds one, is compared, which has no `==`");
                }
                // A move leaves its source zero, a write of it too.
                bool tag = false;
                if (info.form == form_t::move && (_enters_optional(verifier, row, 1) || _enters_enumeration(verifier, row, 0, &tag) || _enters_enumeration(verifier, row, 1, &tag)))
                {
                    return _fail(verifier, block, instruction, "a move writes into an optional or an enum, which only their whole writes do");
                }
                return true;
            }
            case form_t::append:
            case form_t::join:
            case form_t::slice:
            {
                // Every access a string, and the destination none in an optional or an enum, which only their whole
                // writes write (005/04 R5, 005/03 R9).
                bool tag = false;
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    if (!is_string(verifier->program, _access_type(verifier, row, index)))
                    {
                        return _fail(verifier, block, instruction, "a string's operation reaches no string");
                    }
                }
                if (_enters_optional(verifier, row, 0) || _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "a string's operation writes into an optional or an enum, which only their whole writes do");
                }
                if (info.form == form_t::slice && (!is_integer(_type(function, operands[0])) || !same(_type(function, operands[1]), _type(function, operands[0])) || row.immediate > 1))
                {
                    return _fail(verifier, block, instruction, "a slice's offsets are not of one integer type, or its immediate is neither 0 nor 1");
                }
                return true;
            }
            case form_t::strings_call:
            {
                // A function of the table, its destination of its result's type and none of an optional's or an
                // enum's, which only their whole writes write, its sources of its parameters' types, and each operand
                // an `int32` (R5).
                if (row.immediate >= core::STRINGS_FUNCTION_COUNT)
                {
                    return _fail(verifier, block, instruction, "a strings function past the table's");
                }
                core::strings_function_t code = static_cast<core::strings_function_t>(row.immediate);
                const program_t *program = verifier->program;
                type_t destination = _access_type(verifier, row, 0);
                type_t source = _access_type(verifier, row, 1);
                bool held = false;
                switch (code)
                {
                case core::strings_function_t::to_upper:
                case core::strings_function_t::to_lower:
                case core::strings_function_t::repeat:
                case core::strings_function_t::pad_left:
                case core::strings_function_t::pad_right:
                    held = is_string(program, destination) && is_string(program, source);
                    break;
                case core::strings_function_t::join:
                    held = is_string(program, destination) && is_array(program, source) && is_string(program, array_element(program, source)) && is_string(program, _access_type(verifier, row, 2));
                    break;
                case core::strings_function_t::from_bytes:
                    held = is_optional(program, destination) && is_string(program, optional_value(program, destination)) && is_array(program, source) && same(array_element(program, source), TYPE_UINT8);
                    break;
                case core::strings_function_t::to_bytes:
                    held = is_array(program, destination) && same(array_element(program, destination), TYPE_UINT8) && is_string(program, source);
                    break;
                case core::strings_function_t::parse_int:
                case core::strings_function_t::parse_float:
                {
                    // A `?T` of an integer type, or of `float32` or `float64` (10-2), from a string.
                    type_t value = is_optional(program, destination) ? optional_value(program, destination) : TYPE_NONE;
                    bool fits = code == core::strings_function_t::parse_int ? is_integer(value) : same(value, TYPE_FLOAT32) || same(value, TYPE_FLOAT64);
                    held = fits && is_string(program, source);
                    break;
                }
                }
                for (uint32_t index = 0; index < row.operand_count; index++)
                {
                    held = held && same(_type(function, operands[index]), TYPE_INT32);
                }
                bool tag = false;
                if (!held || _enters_optional(verifier, row, 0) || _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "a strings function's destination, sources or operands are not of its signature's types, or it writes into an optional or an enum");
                }
                return true;
            }
            case form_t::find:
            case form_t::trim:
            {
                // The searched strings, a `?int`'s or a string's destination, and none of it in an optional's or an
                // enum's, which only their whole writes write (005/05).
                bool tag = false;
                type_t destination = _access_type(verifier, row, 0);
                bool held = info.form == form_t::find ? is_optional(verifier->program, destination) && same(optional_value(verifier->program, destination), TYPE_INT32) : is_string(verifier->program, destination);
                for (uint32_t index = 1; index < row.access_count; index++)
                {
                    held = held && is_string(verifier->program, _access_type(verifier, row, index));
                }
                if (!held || _enters_optional(verifier, row, 0) || _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "a string's search or trim reaches no string, writes no `?int` or string, or writes into an optional or an enum");
                }
                return true;
            }
            case form_t::text:
            {
                // A text type of the program's, a canonical specifier its value suits (10's table, R26's limit), the
                // destination a string none of an optional's or an enum's, and the value of the text type's type.
                if (row.immediate >= verifier->program->text_types.count)
                {
                    return _fail(verifier, block, instruction, "a text write names no text type");
                }
                const text_type_t &written = text_type(verifier->program, row.immediate);
                core::format_specifier_t specifier = unpack_specifier(row.specifier);
                bool scalar = written.kind == text_kind_t::scalar;
                bool integer = scalar && is_integer(written.type);
                bool floating = scalar && is_float(written.type);
                bool padded = specifier.zero_pad || specifier.has_width;
                bool lettered = specifier.letter != core::specifier_letter_t::none;
                bool letter_suits = specifier.letter == core::specifier_letter_t::scientific ? floating : integer;
                bool canonical = pack_specifier(specifier) == row.specifier && specifier.width <= core::FORMAT_FIELD_MAXIMUM && specifier.precision <= core::FORMAT_FIELD_MAXIMUM && (specifier.has_width || specifier.width == 0) &&
                                 (specifier.has_precision || specifier.precision == 0);
                if (!canonical || (padded && !integer && !floating) || (specifier.has_precision && !floating) || (lettered && !letter_suits))
                {
                    return _fail(verifier, block, instruction, "a text write's specifier is not canonical, or has a part its value does not suit");
                }
                bool tag = false;
                if (!is_string(verifier->program, _access_type(verifier, row, 0)) || _enters_optional(verifier, row, 0) || _enters_enumeration(verifier, row, 0, &tag))
                {
                    return _fail(verifier, block, instruction, "a text write's destination is no string, or one inside an optional or an enum");
                }
                type_t value = row.access_count == 2 ? _access_type(verifier, row, 1) : _type(function, operands[0]);
                if (!same(value, written.type))
                {
                    return _fail(verifier, block, instruction, "a text write's value is not of its text type's type");
                }
                return true;
            }
            case form_t::measure:
            case form_t::byte:
            case form_t::decode:
            {
                bool offset = info.form != form_t::measure;
                type_t expected = info.form == form_t::byte ? TYPE_UINT8 : TYPE_INT32;
                if (!is_string(verifier->program, _access_type(verifier, row, 0)) || (offset && !same(_type(function, operands[0]), TYPE_INT32)) || !same(result, expected))
                {
                    return _fail(verifier, block, instruction, "it reads no string, or its offset or results are not of the types its form holds");
                }
                return true;
            }
            case form_t::array_measure:
            case form_t::array_load:
            case form_t::array_store:
            case form_t::array_push:
            case form_t::array_pop:
            case form_t::array_slice:
            case form_t::array_record_load:
            case form_t::array_record_store:
            case form_t::array_record_push:
            case form_t::array_record_pop:
            case form_t::array_split:
                return _check_array_types(verifier, instruction);
            case form_t::fixed_load:
            case form_t::fixed_store:
            case form_t::fixed_record_load:
            case form_t::fixed_record_store:
            case form_t::fixed_fill:
            case form_t::fixed_record_fill:
            case form_t::fixed_slice:
                return _check_fixed_types(verifier, instruction);
            case form_t::element_reference:
                return _check_element_reference(verifier, instruction);
            case form_t::array_call:
                return _check_array_call(verifier, instruction);
            case form_t::map_call:
                return _check_map_call(verifier, instruction);
            case form_t::span_call:
                return _check_span_call(verifier, instruction);
            case form_t::vector_call:
                return _check_vector_call(verifier, instruction);
            case form_t::map_measure:
                if (!is_map(verifier->program, _access_type(verifier, row, 0)) || !same(result, TYPE_INT32))
                {
                    return _fail(verifier, block, instruction, "a map's length reads no map, or gives no int32");
                }
                return true;
            case form_t::copy_constant:
                if (row.immediate >= verifier->program->constants.count || !same(verifier->program->constants.data[row.immediate].type, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "it copies no constant of its access's type");
                }
                if ((verifier->program->constants.data[row.immediate].marks & (CONSTANT_FILLED | CONSTANT_ZEROS)) != 0 && (verifier->program->constants.data[row.immediate].marks & CONSTANT_WHOLE) == 0)
                {
                    return _fail(verifier, block, instruction, "it copies a filled constant or zeros that the program does not hold whole");
                }
                if (_enters_optional(verifier, row, 0))
                {
                    return _fail(verifier, block, instruction, "a constant's copy writes into an optional, which only its whole writes do");
                }
                return true;
            case form_t::zero:
                if (!is_structure(_access_type(verifier, row, 0)) || is_span(verifier->program, _access_type(verifier, row, 0)) || is_function_value(verifier->program, _access_type(verifier, row, 0)))
                {
                    return _fail(verifier, block, instruction, "it zeroes no struct, or a span or a function value, which only their makes write");
                }
                if (_enters_optional(verifier, row, 0))
                {
                    return _fail(verifier, block, instruction, "a zeroing writes into an optional, which only its whole writes do");
                }
                return true;
            }
            return true;
        }

        // ---- the graph ----------------------------------------------------------------------------------------------

        static const instruction_t &_terminator(const function_t *function, uint32_t block)
        {
            const block_t &row = function->blocks.data[block];
            return function->instructions.data[row.first_instruction + row.instruction_count - 1];
        }

        static bool _fill(_verifier_t *verifier, core::array_t<uint32_t> *array, uint32_t count, uint32_t value)
        {
            if (!core::resize(array, count))
            {
                return _refused(verifier);
            }
            for (uint32_t index = 0; index < count; index++)
            {
                array->data[index] = value;
            }
            return true;
        }

        // The predecessors, then a depth-first walk from the entry, a terminator's successors in edge order, with an
        // explicit stack of (block, next edge) pairs: each block's preorder number and its parent in the walk's tree.
        static bool _order(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            uint32_t blocks = function->blocks.count;
            if (!_fill(verifier, &verifier->first_predecessor, blocks + 1, 0) || !_fill(verifier, &verifier->preorder, blocks, 0) || !_fill(verifier, &verifier->vertex, blocks + 1, 0) ||
                !_fill(verifier, &verifier->parent, blocks + 1, 0))
            {
                return false;
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                const instruction_t &terminator = _terminator(function, block);
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    verifier->first_predecessor.data[function->edges.data[terminator.first_edge + edge].target + 1]++;
                }
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                verifier->first_predecessor.data[block + 1] += verifier->first_predecessor.data[block];
            }
            if (!_fill(verifier, &verifier->predecessors, verifier->first_predecessor.data[blocks], 0) || !_fill(verifier, &verifier->stack, blocks, 0))
            {
                return false;
            }
            core::array_t<uint32_t> *filled = &verifier->stack; // each block's predecessors placed so far
            for (uint32_t block = 0; block < blocks; block++)
            {
                const instruction_t &terminator = _terminator(function, block);
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                    verifier->predecessors.data[verifier->first_predecessor.data[target] + filled->data[target]++] = block;
                }
            }
            // The walk: the stack holds a block and its next edge, two entries each. A block is numbered when the edge
            // that first reaches it is taken, and the walk goes on from it, so the numbers are a depth-first preorder.
            core::clear(&verifier->stack);
            if (!core::push(&verifier->stack, 0u) || !core::push(&verifier->stack, 0u))
            {
                return _refused(verifier);
            }
            uint32_t number = 1;
            verifier->preorder.data[0] = number;
            verifier->vertex.data[number] = 0;
            while (verifier->stack.count > 0)
            {
                uint32_t block = verifier->stack.data[verifier->stack.count - 2];
                uint32_t next = verifier->stack.data[verifier->stack.count - 1];
                const instruction_t &terminator = _terminator(function, block);
                if (next >= terminator.edge_count)
                {
                    verifier->stack.count -= 2;
                    continue;
                }
                verifier->stack.data[verifier->stack.count - 1]++;
                uint32_t target = function->edges.data[terminator.first_edge + next].target;
                if (verifier->preorder.data[target] != 0)
                {
                    continue;
                }
                number++;
                verifier->preorder.data[target] = number;
                verifier->vertex.data[number] = target;
                verifier->parent.data[number] = verifier->preorder.data[block];
                if (!core::push(&verifier->stack, target) || !core::push(&verifier->stack, 0u))
                {
                    return _refused(verifier);
                }
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                if (verifier->preorder.data[block] == 0)
                {
                    return _fail(verifier, block, UINT32_MAX, "it is not reachable from the entry");
                }
            }
            return true;
        }

        // Each block's immediate dominator by core's Lengauer and Tarjan (core/dominators.h, the one routine both
        // verifiers call, plans/005-data 01 R18), O(m log n) for m edges and n blocks on any graph. Then the dominator
        // tree's preorder and postorder numbers, so a query is two comparisons. Cooper, Harvey and Kennedy's walks,
        // which an earlier version used, are quadratic on a block of many predecessors under a chain of dominators,
        // such as an `else if` chain's merge (003-06-1's AM1).
        static bool _dominators(_verifier_t *verifier)
        {
            uint32_t blocks = verifier->function->blocks.count;
            if (!_fill(verifier, &verifier->dominator, blocks, 0) || !_fill(verifier, &verifier->semi, blocks + 1, 0) || !_fill(verifier, &verifier->immediate, blocks + 1, 0) ||
                !_fill(verifier, &verifier->ancestor, blocks + 1, 0) || !_fill(verifier, &verifier->label, blocks + 1, 0) || !_fill(verifier, &verifier->bucket, blocks + 1, 0) ||
                !_fill(verifier, &verifier->bucket_next, blocks + 1, 0) || !_fill(verifier, &verifier->stack, blocks + 1, 0))
            {
                return false;
            }
            core::flow_graph_t graph = {.count = blocks,
                                        .first_predecessor = verifier->first_predecessor.data,
                                        .predecessors = verifier->predecessors.data,
                                        .preorder = verifier->preorder.data,
                                        .vertex = verifier->vertex.data,
                                        .parent = verifier->parent.data,
                                        .reached = blocks};
            core::dominator_work_t work = {.semi = verifier->semi.data,
                                           .immediate = verifier->immediate.data,
                                           .ancestor = verifier->ancestor.data,
                                           .label = verifier->label.data,
                                           .bucket = verifier->bucket.data,
                                           .bucket_next = verifier->bucket_next.data,
                                           .stack = verifier->stack.data};
            core::dominators(graph, work, verifier->dominator.data);
            uint32_t *dominator = verifier->dominator.data;
            // The tree's children in CSR form, then its numbers by an explicit walk.
            core::array_t<uint32_t> placed = {.allocator = verifier->program->allocator};
            if (!_fill(verifier, &verifier->first_child, blocks + 1, 0) || !_fill(verifier, &verifier->children, blocks > 0 ? blocks - 1 : 0, 0) || !_fill(verifier, &verifier->entered, blocks, 0) ||
                !_fill(verifier, &verifier->left, blocks, 0) || !_fill(verifier, &placed, blocks, 0))
            {
                core::destroy(&placed);
                return false;
            }
            core::dominator_children(blocks, dominator, verifier->first_child.data, verifier->children.data, placed.data);
            core::destroy(&placed);
            core::clear(&verifier->stack);
            if (!core::push(&verifier->stack, 0u) || !core::push(&verifier->stack, 0u))
            {
                return _refused(verifier);
            }
            uint32_t clock = 0;
            verifier->entered.data[0] = clock++;
            while (verifier->stack.count > 0)
            {
                uint32_t block = verifier->stack.data[verifier->stack.count - 2];
                uint32_t next = verifier->stack.data[verifier->stack.count - 1];
                uint32_t first = verifier->first_child.data[block];
                if (first + next < verifier->first_child.data[block + 1])
                {
                    verifier->stack.data[verifier->stack.count - 1]++;
                    uint32_t child = verifier->children.data[first + next];
                    verifier->entered.data[child] = clock++;
                    if (!core::push(&verifier->stack, child) || !core::push(&verifier->stack, 0u))
                    {
                        return _refused(verifier);
                    }
                    continue;
                }
                verifier->left.data[block] = clock++;
                verifier->stack.count -= 2;
            }
            return true;
        }

        static bool _dominates(const _verifier_t *verifier, uint32_t first, uint32_t second)
        {
            return verifier->entered.data[first] <= verifier->entered.data[second] && verifier->left.data[second] <= verifier->left.data[first];
        }

        // A value is available at instruction `at` of `block` (UINT32_MAX for the block's end, where its edges'
        // arguments are passed): a constant anywhere, a parameter in the blocks its block dominates, and a result after
        // its instruction in its block and in the blocks its block dominates.
        static bool _available(const _verifier_t *verifier, value_t value, uint32_t block, uint32_t at)
        {
            const function_t *function = verifier->function;
            const value_row_t &row = function->values.data[value._value];
            switch (row.kind)
            {
            case value_kind_t::constant:
                return true;
            case value_kind_t::parameter:
                return _dominates(verifier, row.owner, block);
            case value_kind_t::result:
            {
                uint32_t defined = function->instructions.data[row.owner].block;
                if (defined == block)
                {
                    return row.owner < at;
                }
                return _dominates(verifier, defined, block);
            }
            case value_kind_t::none:
                return false;
            }
            return false;
        }

        static bool _check_dominance(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t index = 0; index < row.operand_count; index++)
                {
                    if (!_available(verifier, function->operands.data[row.first_operand + index], row.block, instruction))
                    {
                        return _fail(verifier, row.block, instruction, "an operand's definition does not dominate it");
                    }
                }
                for (uint32_t edge = 0; edge < row.edge_count; edge++)
                {
                    const edge_t &taken = function->edges.data[row.first_edge + edge];
                    for (uint32_t index = 0; index < taken.argument_count; index++)
                    {
                        if (!_available(verifier, function->arguments.data[taken.first_argument + index], row.block, instruction))
                        {
                            return _fail(verifier, row.block, instruction, "an edge's argument's definition does not dominate the edge");
                        }
                    }
                }
            }
            return true;
        }

        // ---- regions and counts -------------------------------------------------------------------------------------

        static uint32_t _region_depth(const function_t *function, uint32_t region)
        {
            uint32_t depth = 0;
            for (; region != 0; region = function->regions.data[region].parent)
            {
                depth++;
            }
            return depth;
        }

        // The innermost loop region at or above `region`, or 0 for none.
        static uint32_t _innermost_loop(const function_t *function, uint32_t region)
        {
            for (; region != 0; region = function->regions.data[region].parent)
            {
                if (function->regions.data[region].kind == region_kind_t::loop)
                {
                    return region;
                }
            }
            return 0;
        }

        // Whether an edge from `block` to `target` is one the merge-block model has a form for (R2): within a region,
        // into a child region at its header or from it, to its region's merge, or a `break` or `continue` of its
        // innermost loop.
        static bool _structured(const function_t *function, uint32_t block, uint32_t target)
        {
            uint32_t from = function->blocks.data[block].region;
            uint32_t to = function->blocks.data[target].region;
            if (from == to)
            {
                return true;
            }
            const region_t &entered = function->regions.data[to];
            if (to != 0 && entered.parent == from && (entered.header == target || entered.header == block))
            {
                return true;
            }
            if (from != 0 && function->regions.data[from].merge == target)
            {
                return true;
            }
            uint32_t loop = _innermost_loop(function, from);
            if (loop != 0)
            {
                const region_t &row = function->regions.data[loop];
                return row.merge == target || row.continue_target == target || row.header == target;
            }
            return false;
        }

        // Every region an exit of `kind` leaves, from `from` up to where it meets `to`, records it.
        static bool _recorded(const function_t *function, uint32_t from, uint32_t to, uint32_t kind)
        {
            uint32_t from_depth = _region_depth(function, from);
            uint32_t to_depth = _region_depth(function, to);
            for (; from_depth > to_depth; from_depth--)
            {
                if ((function->regions.data[from].exits & kind) == 0)
                {
                    return false;
                }
                from = function->regions.data[from].parent;
            }
            for (; to_depth > from_depth; to_depth--)
            {
                to = function->regions.data[to].parent;
            }
            while (from != to)
            {
                if ((function->regions.data[from].exits & kind) == 0)
                {
                    return false;
                }
                from = function->regions.data[from].parent;
                to = function->regions.data[to].parent;
            }
            return true;
        }

        // The first access an instruction writes whole (R18), every one after it a call's struct result; its access
        // count when it writes none whole. A copy's source, its second access, is read.
        static uint32_t _first_whole(const program_t *program, const function_t *function, const instruction_t &held)
        {
            form_t form = operation_info(held.opcode).form;
            const type_t *types = program->types.data;
            uint32_t first_whole = held.access_count;
            if (form == form_t::copy || form == form_t::copy_constant || form == form_t::zero || form == form_t::make_case || form == form_t::make_case_of || form == form_t::unpack_case || form == form_t::join || form == form_t::slice || form == form_t::move ||
                form == form_t::find || form == form_t::trim || form == form_t::strings_call || form == form_t::array_slice || form == form_t::array_split || form == form_t::array_record_load || form == form_t::array_record_pop ||
                form == form_t::fixed_record_load || form == form_t::fixed_slice || form == form_t::element_reference ||
                (form == form_t::array_call &&
                 _has_destination(held)) ||
                (form == form_t::map_call && _map_has_destination(held)) ||
                (form == form_t::span_call && (held.opcode == opcode_t::span_make || held.opcode == opcode_t::span_slice)) || form == form_t::function_make || form == form_t::interface_make ||
                (form == form_t::vector_call && vector_has_destination(held.opcode) && vector_shape(held.opcode) != vector_shape_t::swizzle_write))
            {
                first_whole = 0; // the destination; a copy's source, its second, is read
            }
            if (is_call(form))
            {
                // Past the struct parameters, and a call through a function value's or an interface value's value,
                // which it reads (006/01 R14, 006/02 R12).
                const signature_t &signature = call_signature(program, function, held);
                uint32_t parameters = form == form_t::call || form == form_t::host_call ? 0 : 1;
                for (uint32_t index = 0; index < signature.parameter_count; index++)
                {
                    parameters += is_structure(types[signature.first_type + index]) ? 1 : 0;
                }
                first_whole = parameters;
            }
            return first_whole;
        }

        bool writes_slot_whole(const program_t *program, const function_t *function, const instruction_t &row, uint32_t index)
        {
            form_t form = operation_info(row.opcode).form;
            const access_t &access = function->accesses.data[row.first_access + index];
            return index >= _first_whole(program, function, row) && (is_call(form) || index == 0) && access.index_count == 0 &&
                   (function->slots.data[access.slot].kind != slot_kind_t::element || form == form_t::element_reference);
        }

        // The reads that no one whole write of their slot stands before on every way (plans/008-speed 03 T18): each may
        // have one on each way, which is asked once the walk has ended, of at most `_JOINED` slots.
        constexpr uint32_t _JOINED = 64;

        struct _joined_read_t
        {
            uint32_t instruction;
            uint32_t bit;   // its slot's
            bool result; // a return's, whose result slot it is
        };

        struct _joined_t
        {
            core::array_t<uint32_t> bits; // each slot's bit, from 1, or 0; none until a slot has one
            core::array_t<_joined_read_t> reads;
            uint32_t slots;
        };

        static bool _fail_unwritten(_verifier_t *verifier, uint32_t instruction, bool result)
        {
            return _fail(verifier, verifier->function->instructions.data[instruction].block, instruction, result ? "a return leaves a struct result no whole write of it dominates" : "it reads, or writes a field of, a slot no whole write of it dominates");
        }

        // A read of `slot`, unwritten as the walk has it, kept to be asked again; or refused, where one row alone may
        // make what the slot holds: an element's binding, and a span and a function value, which stand on what that row
        // read, so what they pin is told by it.
        static bool _ask_later(_verifier_t *verifier, _joined_t *joined, uint32_t instruction, uint32_t slot, bool result)
        {
            const slot_t &row = verifier->function->slots.data[slot];
            if (row.kind == slot_kind_t::element || is_span(verifier->program, row.type) || is_function_value(verifier->program, row.type) || (joined->bits.count == 0 && !_fill(verifier, &joined->bits, verifier->function->slots.count, 0)))
            {
                return verifier->refused ? false : _fail_unwritten(verifier, instruction, result);
            }
            uint32_t *bit = &joined->bits.data[slot];
            if (*bit == 0 && joined->slots == _JOINED)
            {
                return _fail_unwritten(verifier, instruction, result);
            }
            *bit = *bit == 0 ? ++joined->slots : *bit;
            return core::push(&joined->reads, _joined_read_t{.instruction = instruction, .bit = *bit, .result = result}) || _refused(verifier);
        }

        // Whether every way to each of those reads has a whole write of its slot. No row ends one: a slot moved from is
        // left zero, a value of its type, and every other row that a slot is an operand of reads it, writes a part of
        // it or writes it whole.
        static bool _check_joined(_verifier_t *verifier, const _joined_t &joined)
        {
            if (joined.reads.count == 0)
            {
                return true;
            }
            const function_t *function = verifier->function;
            const uint32_t blocks = function->blocks.count;
            const allocator_t *allocator = verifier->program->allocator;
            core::array_t<uint64_t> done = {.allocator = allocator};
            core::array_t<uint64_t> before = {.allocator = allocator};
            core::array_t<uint32_t> first = {.allocator = allocator};
            core::array_t<uint32_t> successors = {.allocator = allocator};
            core::array_t<uint32_t> queue = {.allocator = allocator};
            core::array_t<uint32_t> queued = {.allocator = allocator};
            bool kept = (core::resize(&done, blocks) && core::resize(&before, blocks) && core::resize(&first, blocks + 1) && core::resize(&queue, blocks) && core::resize(&queued, blocks)) || _refused(verifier);
            for (uint32_t block = 0; block < blocks && kept; block++)
            {
                const instruction_t &terminator = _terminator(function, block);
                first.data[block] = successors.count;
                for (uint32_t edge = 0; edge < terminator.edge_count && kept; edge++)
                {
                    kept = core::push(&successors, function->edges.data[terminator.first_edge + edge].target) || _refused(verifier);
                }
                first.data[block + 1] = successors.count;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    const uint32_t bit = joined.bits.data[function->accesses.data[row.first_access + index].slot];
                    done.data[row.block] |= bit != 0 && writes_slot_whole(verifier->program, function, row, index) ? 1ull << (bit - 1) : 0;
                }
            }
            if (kept)
            {
                core::done_before(blocks, first.data, successors.data, done.data, before.data, queue.data, queued.data);
            }
            for (uint32_t read = 0; read < joined.reads.count && kept; read++)
            {
                const _joined_read_t &row = joined.reads.data[read];
                kept = (before.data[function->instructions.data[row.instruction].block] >> (row.bit - 1) & 1) != 0 || _fail_unwritten(verifier, row.instruction, row.result);
            }
            core::destroy(&done);
            core::destroy(&before);
            core::destroy(&first);
            core::destroy(&successors);
            core::destroy(&queue);
            core::destroy(&queued);
            return kept;
        }

        // A slot's writes (005/01 R18, 008/03 T18): a slot is read only where every way to the read has a whole write
        // of it, as the bytecode verifier holds it. Most have one that dominates the read, earlier in its block or in a
        // block that dominates its block, which is asked first; the rest are asked by `_check_joined`. An element
        // slot's only whole write is its binding: any other writes the element it is bound to, so it needs the binding
        // first. A read is a load, a store of a field, a copy's source or a write of a field, a comparison's, and a
        // call's struct argument; a whole write is a copy, a copy of a constant or a zeroing of the whole slot, an
        // operation's destination (a slice's, a split's, an element copied out or popped), or a call's struct result
        // into it; a parameter's slot is written at the entry; and a return needs each result's slot written. The
        // dominator tree is walked in preorder with an explicit stack, each slot holding the depth it became written at
        // on the walk's path, and a log of those set, undone when a block's subtree is left.
        static bool _check_slot_writes(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            uint32_t slots = function->slots.count;
            uint32_t blocks = function->blocks.count;
            if (slots <= 1 || blocks == 0)
            {
                return true;
            }
            constexpr uint32_t UNWRITTEN = UINT32_MAX;
            core::array_t<uint32_t> written = {.allocator = verifier->program->allocator};
            core::array_t<uint32_t> log = {.allocator = verifier->program->allocator};
            core::array_t<uint32_t> results = {.allocator = verifier->program->allocator}; // the result slots, which a return checks
            _joined_t joined = {.bits = {.allocator = verifier->program->allocator}, .reads = {.allocator = verifier->program->allocator}, .slots = 0};
            if (!_fill(verifier, &written, slots, UNWRITTEN) || !_fill(verifier, &log, slots, 0))
            {
                core::destroy(&written);
                core::destroy(&log);
                return false;
            }
            bool kept = true;
            for (uint32_t slot = 1; slot < slots && kept; slot++)
            {
                slot_kind_t kind = function->slots.data[slot].kind;
                // A parameter's and the captures' slots are the caller's, written before the entry (006/01 R6).
                written.data[slot] = kind == slot_kind_t::parameter || kind == slot_kind_t::captures ? 0 : UNWRITTEN;
                kept = kind != slot_kind_t::result || core::push(&results, slot);
            }
            verifier->refused = verifier->refused || !kept;
            uint32_t logged = 0;
            core::clear(&verifier->stack);
            kept = kept && core::push(&verifier->stack, 0u) && core::push(&verifier->stack, 0u);
            verifier->refused = verifier->refused || !kept;
            bool entering = true;
            while (kept && verifier->stack.count > 0)
            {
                uint32_t block = verifier->stack.data[verifier->stack.count - 2];
                uint32_t level = verifier->stack.count / 2;
                if (entering)
                {
                    entering = false;
                    const block_t &row = function->blocks.data[block];
                    for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)
                    {
                        const instruction_t &held = function->instructions.data[instruction];
                        form_t form = operation_info(held.opcode).form;
                        // The accesses read, and those written whole after them (`_first_whole`).
                        uint32_t first_whole = _first_whole(verifier->program, function, held);
                        for (uint32_t index = 0; index < held.access_count && kept; index++)
                        {
                            const access_t &access = function->accesses.data[held.first_access + index];
                            bool whole = writes_slot_whole(verifier->program, function, held, index);
                            if (!whole && written.data[access.slot] == UNWRITTEN)
                            {
                                kept = _ask_later(verifier, &joined, instruction, access.slot, false);
                            }
                            // The captures are read-only (006/01 R5, R6): read through `&`, pinned by the caller's
                            // make until its call, so no row writes them, binds them for writing or passes them on to
                            // be written.
                            touch_t touch = kept ? touch_of(verifier->program, function, held, index) : touch_t::reads;
                            if (kept && function->slots.data[access.slot].kind == slot_kind_t::captures && (touch == touch_t::writes || touch == touch_t::refers_mutable || touch == touch_t::binds_mutable))
                            {
                                kept = _fail(verifier, block, instruction, "it writes an inline function's captures, which are read-only");
                            }
                        }
                        for (uint32_t index = first_whole; index < held.access_count && kept; index++)
                        {
                            // An element slot's whole write other than its binding was refused above, so it never
                            // reaches here.
                            const access_t &access = function->accesses.data[held.first_access + index];
                            if ((is_call(form) || index == 0) && access.index_count == 0 && written.data[access.slot] == UNWRITTEN)
                            {
                                written.data[access.slot] = level;
                                log.data[logged++] = access.slot;
                            }
                        }
                        if (form == form_t::return_values)
                        {
                            for (uint32_t result = 0; result < results.count && kept; result++)
                            {
                                if (written.data[results.data[result]] == UNWRITTEN)
                                {
                                    kept = _ask_later(verifier, &joined, instruction, results.data[result], true);
                                }
                            }
                        }
                    }
                    continue;
                }
                uint32_t next = verifier->stack.data[verifier->stack.count - 1];
                uint32_t first = verifier->first_child.data[block];
                if (first + next < verifier->first_child.data[block + 1])
                {
                    verifier->stack.data[verifier->stack.count - 1]++;
                    kept = core::push(&verifier->stack, verifier->children.data[first + next]) && core::push(&verifier->stack, 0u);
                    entering = true;
                    if (!kept)
                    {
                        verifier->refused = true;
                    }
                    continue;
                }
                while (logged > 0 && written.data[log.data[logged - 1]] == level)
                {
                    written.data[log.data[--logged]] = UNWRITTEN;
                }
                verifier->stack.count -= 2;
            }
            kept = kept && _check_joined(verifier, joined);
            core::destroy(&written);
            core::destroy(&log);
            core::destroy(&results);
            core::destroy(&joined.bits);
            core::destroy(&joined.reads);
            return kept;
        }

        // ---- inlined calls (plans/008-speed 03 T1, T3) --------------------------------------------------------------

        // Each inlined call names a function and stands in an earlier one, or in none; a row is of one of them, or of
        // none; and a call whose rows are left is counted by one `call_inlined`, which is of the call around it and
        // dominates every one of those rows, so none runs before it.
        static bool _check_inlined(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            const core::array_t<inlined_t> &calls = function->inlined;
            for (uint32_t call = 1; call < calls.count; call++)
            {
                if (calls.data[call].callee >= verifier->program->functions.count || calls.data[call].around >= call)
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "an inlined call names no function, or stands in no earlier one");
                }
            }
            core::array_t<uint32_t> counted = {.allocator = verifier->program->allocator};
            bool kept = _fill(verifier, &counted, calls.count, UINT32_MAX);
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (row.inlined != 0 && row.inlined >= calls.count)
                {
                    kept = _fail(verifier, row.block, instruction, "it is of an inlined call that the function has not");
                }
                else if (row.opcode == opcode_t::call_inlined)
                {
                    const bool counts = row.immediate != 0 && row.immediate < calls.count && calls.data[row.immediate].around == row.inlined && counted.data[row.immediate] == UINT32_MAX;
                    kept = counts || _fail(verifier, row.block, instruction, "it counts no inlined call of the one that it stands in, or one that is counted already");
                    counted.data[counts ? row.immediate : 0] = instruction;
                }
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept && calls.count > 0; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                const uint32_t by = row.inlined == 0 ? UINT32_MAX : counted.data[row.inlined];
                const uint32_t from = by == UINT32_MAX ? 0 : function->instructions.data[by].block;
                kept = row.inlined == 0 || (by != UINT32_MAX && (from == row.block ? by < instruction : _dominates(verifier, from, row.block))) || _fail(verifier, row.block, instruction, "it is of an inlined call that is not counted before it");
            }
            core::destroy(&counted);
            return kept;
        }

        // ---- an element's pin (plans/005-data 06 R4, R43) ---------------------------------------------------------

        touch_t touch_of(const program_t *program, const function_t *function, const instruction_t &row, uint32_t index)
        {
            switch (operation_info(row.opcode).form)
            {
            case form_t::element_reference:
                return index == 0 ? touch_t::writes : binds_writable(row) ? touch_t::binds_mutable : touch_t::binds;
            case form_t::span_call:
                // A span made for writing binds its source as an element's reference does, so its storage stays while
                // the span lives (R23). One made for reading passes it by `&` to the call it is made for, so it isn't
                // made while an element of its source is bound for writing, which the bytecode's pins hold too. A store
                // writes through the span, the rest read it.
                if (row.opcode == opcode_t::span_make || row.opcode == opcode_t::span_slice)
                {
                    return index == 0 ? touch_t::writes : row.immediate != 0 ? touch_t::binds_mutable : touch_t::refers;
                }
                return row.opcode == opcode_t::span_store ? touch_t::writes : touch_t::reads;
            case form_t::array_slice:
            case form_t::array_record_load:
            case form_t::fixed_record_load:
            case form_t::fixed_slice:
                return index == 0 ? touch_t::writes : touch_t::copies; // each retains what it reads (AQ209)
            case form_t::vector_call:
                // Its destination, or a swizzle's target, written; its sources read, a vector counting nothing (R1).
                return index == 0 && vector_has_destination(row.opcode) ? touch_t::writes : touch_t::reads;
            case form_t::function_make:
                // Its value written whole; its captures read through `&`, pinned read-only until its call (006/01 R5).
                return index == 0 ? touch_t::writes : touch_t::refers;
            case form_t::interface_make:
                // Its value written whole; the held struct copied into the block, what it holds counted (006/02 R2).
                return index == 0 ? touch_t::writes : touch_t::copies;
            case form_t::call:
            case form_t::call_indirect:
            case form_t::member_call:
            case form_t::host_call:
            {
                // A call through a function value reads its value first, then passes as a call does (006/01 R14). A
                // member call passes the held value by `&`, or by `&mutable` for a `mutable` member, whose block it
                // makes its own (006/02 R5, R6).
                form_t form = operation_info(row.opcode).form;
                if (form == form_t::call_indirect && index == 0)
                {
                    return touch_t::reads;
                }
                if (form == form_t::member_call && index == 0)
                {
                    return row.opcode == opcode_t::member_call_mutable ? touch_t::refers_mutable : touch_t::refers;
                }
                index -= form == form_t::call || form == form_t::host_call ? 0 : 1;
                const signature_t &signature = call_signature(program, function, row);
                const type_t *types = program->types.data + signature.first_type;
                const semantic::parameter_mode_t *modes = program->modes.data + signature.first_mode;
                uint32_t structures = 0;
                for (uint32_t parameter = 0; parameter < signature.parameter_count; parameter++)
                {
                    if (is_structure(types[parameter]) && structures++ == index)
                    {
                        semantic::parameter_mode_t mode = modes[parameter];
                        return mode == semantic::parameter_mode_t::mutable_reference ? touch_t::refers_mutable : mode == semantic::parameter_mode_t::reference ? touch_t::refers : touch_t::copies;
                    }
                }
                return touch_t::writes; // a struct result
            }
            case form_t::copy:
            case form_t::make_case:
            case form_t::unpack_case:
            case form_t::array_record_store:
            case form_t::array_record_push:
            case form_t::fixed_record_store:
            case form_t::fixed_record_fill:
                return index == 0 ? touch_t::writes : touch_t::copies;
            case form_t::move:
            case form_t::array_record_pop:
                return touch_t::writes;
            case form_t::array_call:
            {
                uint32_t array_access = _has_destination(row) ? 1 : 0;
                if (index < array_access)
                {
                    return touch_t::writes;
                }
                if (index == array_access)
                {
                    bool retains = row.opcode == opcode_t::array_last || row.opcode == opcode_t::array_reversed; // AQ209
                    return _changes_its_array(row.opcode) ? touch_t::writes : retains ? touch_t::copies : touch_t::reads;
                }
                return row.opcode == opcode_t::array_insert || row.opcode == opcode_t::array_fill ? touch_t::copies : touch_t::reads;
            }
            case form_t::map_call:
            {
                // The destination written; the map changed by a writing operation, its keys and values retained by a
                // copy out of it (AQ209's rule), read otherwise; a key or a value retained by an insert.
                uint32_t map_access = _map_has_destination(row) ? 1 : 0;
                if (index < map_access)
                {
                    return touch_t::writes;
                }
                if (index == map_access)
                {
                    bool retains = row.opcode == opcode_t::map_lookup || row.opcode == opcode_t::map_keys || row.opcode == opcode_t::map_values || row.opcode == opcode_t::map_key_at ||
                                   row.opcode == opcode_t::map_value_at;
                    return _changes_its_map(row.opcode) ? touch_t::writes : retains ? touch_t::copies : touch_t::reads;
                }
                return row.opcode == opcode_t::map_insert ? touch_t::copies : touch_t::reads;
            }
            case form_t::trap_message:
            case form_t::load:
            case form_t::compare:
            case form_t::measure:
            case form_t::byte:
            case form_t::decode:
            case form_t::map_measure:
            case form_t::array_measure:
            case form_t::array_load:
            case form_t::fixed_load:
                return touch_t::reads;
            case form_t::make_case_of:
            case form_t::store:
            case form_t::copy_constant:
            case form_t::zero:
            case form_t::append:
            case form_t::join:
            case form_t::slice:
            case form_t::find:
            case form_t::trim:
            case form_t::strings_call:
            case form_t::text:
            case form_t::array_store:
            case form_t::array_push:
            case form_t::array_pop:
            case form_t::array_split:
            case form_t::fixed_store:
            case form_t::fixed_fill:
                return index == 0 ? touch_t::writes : touch_t::reads;
            case form_t::unary:
            case form_t::binary:
            case form_t::ternary:
            case form_t::shift:
            case form_t::comparison:
            case form_t::overflow:
            case form_t::fits:
            case form_t::conversion:
            case form_t::step:
            case form_t::jump:
            case form_t::branch:
            case form_t::switch_branch:
            case form_t::return_values:
            case form_t::trap:
                break; // no access
            }
            return touch_t::writes;
        }

        // Whether two places overlap: one slot, and either path the other's prefix. A place is exact to its fields,
        // and an array's elements are one place, since no path steps into an element (R43).
        static bool _overlaps(const function_t *function, const access_t &first, const access_t &second)
        {
            if (first.slot != second.slot)
            {
                return false;
            }
            uint32_t count = first.index_count < second.index_count ? first.index_count : second.index_count;
            for (uint32_t step = 0; step < count; step++)
            {
                if (function->path.data[first.first_index + step] != function->path.data[second.first_index + step])
                {
                    return false;
                }
            }
            return true;
        }

        // The pin's walk: each element slot's binding's place (an access's index, or UINT32_MAX) and whether it binds
        // for writing; the instructions that access each element slot, in order, from `first_use` by slot; each
        // block's marks, stamped with the slot being walked, so none is cleared between slots; the blocks left to walk
        // back into, and those the slot is live through with no access of it.
        struct _pins_t
        {
            core::array_t<uint32_t> place;
            core::array_t<uint32_t> writable;
            core::array_t<uint32_t> first_use;
            core::array_t<uint32_t> uses;
            core::array_t<uint32_t> touched;  // an access of the slot in it
            core::array_t<uint32_t> live_in;  // the slot live at its start
            core::array_t<uint32_t> live_out; // the slot live at its end
            core::array_t<uint32_t> work;
            core::array_t<uint32_t> through;
        };

        static void _destroy(_pins_t *pins)
        {
            core::destroy(&pins->place);
            core::destroy(&pins->writable);
            core::destroy(&pins->first_use);
            core::destroy(&pins->uses);
            core::destroy(&pins->touched);
            core::destroy(&pins->live_in);
            core::destroy(&pins->live_out);
            core::destroy(&pins->work);
            core::destroy(&pins->through);
        }

        static bool _binds(const function_t *function, const instruction_t &row, uint32_t slot)
        {
            return operation_info(row.opcode).form == form_t::element_reference && function->accesses.data[row.first_access].slot == slot;
        }

        // Whether `row` accesses `slot` but as the slot its binding binds.
        static bool _uses(const function_t *function, const instruction_t &row, uint32_t slot)
        {
            uint32_t first = operation_info(row.opcode).form == form_t::element_reference ? 1 : 0;
            for (uint32_t index = first; index < row.access_count; index++)
            {
                if (function->accesses.data[row.first_access + index].slot == slot)
                {
                    return true;
                }
            }
            return false;
        }

        // The writable pin's invariant (R43, AQ209): from a writable binding to its slot's last access, the storage of
        // the array it binds into has one count, the `_unique` its binding made. So every row that would add a count,
        // a copy of the place or of anything holding it, a slice or a record element loaded out, is refused under it,
        // and a write through the reference is never seen through another value. A further binding for writing is
        // allowed (AQ623): it finds that count one and moves nothing. Under a pin bound for reading it is refused,
        // since the storage may be shared, and the binding would leave the reader in the storage it copied from. One
        // pinned instruction, while `slot`'s element is bound: no access of it touches a place the binding pins in a
        // way the pin forbids. Under either pin: a write or a move, a pass by `&mutable`; under a read pin also a
        // binding for writing; under a writable pin also a copy and a pass by `&`. A read, and a binding for reading,
        // are allowed: `f(&values[0], &values)` is valid (R43). The places pinned are the binding's place and those
        // holding it, the place's slot's binding's place on when that slot is an element slot, each read or writable as
        // the binding that goes through it is; never the element itself.
        static bool _check_pinned(_verifier_t *verifier, const _pins_t &pins, uint32_t slot, uint32_t instruction)
        {
            const function_t *function = verifier->function;
            const instruction_t &row = function->instructions.data[instruction];
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                touch_t touch = touch_of(verifier->program, function, row, index);
                if (touch == touch_t::reads || touch == touch_t::binds)
                {
                    continue;
                }
                bool always = touch == touch_t::writes || touch == touch_t::refers_mutable;
                const access_t &access = function->accesses.data[row.first_access + index];
                for (uint32_t bound = slot; bound != 0 && pins.place.data[bound] != UINT32_MAX;)
                {
                    const access_t &place = function->accesses.data[pins.place.data[bound]];
                    bool writable = pins.writable.data[bound] != 0;
                    if ((always || writable != (touch == touch_t::binds_mutable)) && _overlaps(function, access, place))
                    {
                        return _fail(verifier, row.block, instruction,
                                     always                          ? "it writes, moves or passes by `&mutable` a place an element's reference pins"
                                     : touch == touch_t::binds_mutable ? "it binds for writing a place an element's reference bound for reading pins"
                                                                     : "it copies, or passes by `&`, a place a writable element's reference pins");
                    }
                    bound = function->slots.data[place.slot].kind == slot_kind_t::element ? place.slot : 0;
                }
            }
            return true;
        }

        // An element's pin (plans/005-data 06 R4, R43), the IR's own, so the interpreter and every pass keep the rule
        // the bytecode verifier holds. Each element slot is bound to one place, for reading at every binding or for
        // writing at every one, and an element bound for reading is never written through. A place's chain of element
        // slots ends: a binding reads its place's slot, so the slot-write rule, run first, has a binding of that slot
        // dominate it, and no chain can come back to a slot whose binding would then have to dominate itself. From
        // a binding to the slot's last access before the next, its place is pinned (`_check_pinned`). The slot's live
        // instructions come from a backward walk from each access to its bindings, over its live range alone, so the
        // work is the sum of the slots' ranges: each block that accesses the slot is walked once, from its end or its
        // last access, and each block the slot is live through once whole.
        static bool _check_element_pins(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            uint32_t slots = function->slots.count;
            uint32_t blocks = function->blocks.count;
            uint32_t elements = 0;
            for (uint32_t slot = 1; slot < slots; slot++)
            {
                elements += function->slots.data[slot].kind == slot_kind_t::element ? 1 : 0;
            }
            if (elements == 0)
            {
                return true;
            }
            const allocator_t *allocator = verifier->program->allocator;
            _pins_t pins = {
                .place = {.allocator = allocator},
                .writable = {.allocator = allocator},
                .first_use = {.allocator = allocator},
                .uses = {.allocator = allocator},
                .touched = {.allocator = allocator},
                .live_in = {.allocator = allocator},
                .live_out = {.allocator = allocator},
                .work = {.allocator = allocator},
                .through = {.allocator = allocator},
            };
            bool kept = _fill(verifier, &pins.place, slots, UINT32_MAX) && _fill(verifier, &pins.writable, slots, 0) && _fill(verifier, &pins.first_use, slots + 1, 0) &&
                        _fill(verifier, &pins.touched, blocks, 0) &&
                        _fill(verifier, &pins.live_in, blocks, 0) && _fill(verifier, &pins.live_out, blocks, 0);
            // Each slot's binding, and its accesses counted, then placed.
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    uint32_t slot = function->accesses.data[row.first_access + index].slot;
                    pins.first_use.data[slot + 1] += function->slots.data[slot].kind == slot_kind_t::element ? 1 : 0;
                }
                if (operation_info(row.opcode).form != form_t::element_reference)
                {
                    continue;
                }
                uint32_t slot = function->accesses.data[row.first_access].slot;
                uint32_t place = row.first_access + 1;
                // One binding instruction for each element slot, which codegen's element load is (AQ208): the
                // builder makes a slot of its own for every binding, and a loop's binds once in its header.
                if (pins.place.data[slot] != UINT32_MAX)
                {
                    kept = _fail(verifier, row.block, instruction, "an element slot is bound by more than one instruction");
                    continue;
                }
                pins.place.data[slot] = place;
                pins.writable.data[slot] = binds_writable(row) ? 1 : 0;
            }
            for (uint32_t slot = 0; slot < slots && kept; slot++)
            {
                pins.first_use.data[slot + 1] += pins.first_use.data[slot];
            }
            kept = kept && _fill(verifier, &pins.uses, pins.first_use.data[slots], 0) && _fill(verifier, &verifier->stack, slots, 0);
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    uint32_t slot = function->accesses.data[row.first_access + index].slot;
                    if (function->slots.data[slot].kind == slot_kind_t::element)
                    {
                        pins.uses.data[pins.first_use.data[slot] + verifier->stack.data[slot]++] = instruction;
                    }
                }
            }
            // No element bound for reading written through.
            for (uint32_t slot = 1; slot < slots && kept; slot++)
            {
                for (uint32_t use = pins.first_use.data[slot]; use < pins.first_use.data[slot + 1] && kept && pins.place.data[slot] != UINT32_MAX && pins.writable.data[slot] == 0; use++)
                {
                    uint32_t instruction = pins.uses.data[use];
                    const instruction_t &row = function->instructions.data[instruction];
                    for (uint32_t index = 0; index < row.access_count && kept; index++)
                    {
                        touch_t touch = touch_of(verifier->program, function, row, index);
                        bool writes = (touch == touch_t::writes && !_binds(function, row, slot)) || touch == touch_t::refers_mutable || touch == touch_t::binds_mutable;
                        if (writes && function->accesses.data[row.first_access + index].slot == slot)
                        {
                            kept = _fail(verifier, row.block, instruction, "it writes through an element bound for reading");
                        }
                    }
                }
            }
            // Each slot's live range, and the instructions in it checked.
            for (uint32_t slot = 1; slot < slots && kept; slot++)
            {
                uint32_t first = pins.first_use.data[slot];
                uint32_t end = pins.first_use.data[slot + 1];
                if (first == end)
                {
                    continue;
                }
                // The blocks that access it, marked; one whose first access is no binding is where the walk back
                // starts.
                core::clear(&pins.work);
                core::clear(&pins.through);
                for (uint32_t use = first; use < end; use++)
                {
                    const instruction_t &row = function->instructions.data[pins.uses.data[use]];
                    uint32_t block = row.block;
                    if (pins.touched.data[block] != slot)
                    {
                        pins.touched.data[block] = slot;
                        kept = kept && (_binds(function, row, slot) || core::push(&pins.work, block));
                    }
                }
                // Live into each block it is exposed in, and back from there through any block with no binding.
                while (kept && pins.work.count > 0)
                {
                    uint32_t block = pins.work.data[--pins.work.count];
                    if (pins.live_in.data[block] == slot)
                    {
                        continue;
                    }
                    pins.live_in.data[block] = slot;
                    for (uint32_t edge = verifier->first_predecessor.data[block]; edge < verifier->first_predecessor.data[block + 1] && kept; edge++)
                    {
                        uint32_t predecessor = verifier->predecessors.data[edge];
                        if (pins.live_out.data[predecessor] == slot)
                        {
                            continue;
                        }
                        pins.live_out.data[predecessor] = slot;
                        if (pins.touched.data[predecessor] != slot)
                        {
                            kept = core::push(&pins.work, predecessor) && core::push(&pins.through, predecessor);
                        }
                    }
                }
                verifier->refused = verifier->refused || !kept;
                // A block the slot is live through: each instruction pinned.
                for (uint32_t index = 0; index < pins.through.count && kept; index++)
                {
                    const block_t &row = function->blocks.data[pins.through.data[index]];
                    for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)
                    {
                        kept = _check_pinned(verifier, pins, slot, instruction);
                    }
                }
                // A block that accesses it: back from its end, when the slot is live there, or else from its last
                // access, to its first access once no later instruction needs the slot.
                for (uint32_t use = first; use < end && kept; use++)
                {
                    uint32_t last = pins.uses.data[use];
                    uint32_t block = function->instructions.data[last].block;
                    uint32_t earliest = last;
                    while (use + 1 < end && function->instructions.data[pins.uses.data[use + 1]].block == block)
                    {
                        last = pins.uses.data[++use];
                    }
                    const block_t &row = function->blocks.data[block];
                    bool live = pins.live_out.data[block] == slot;
                    uint32_t instruction = live ? row.first_instruction + row.instruction_count : last + 1;
                    while (kept && instruction > row.first_instruction && (live || instruction > earliest))
                    {
                        instruction--;
                        const instruction_t &held = function->instructions.data[instruction];
                        bool binds = _binds(function, held, slot);
                        bool uses = _uses(function, held, slot);
                        if (!binds && (live || uses))
                        {
                            kept = _check_pinned(verifier, pins, slot, instruction);
                        }
                        live = binds ? false : uses ? true : live;
                    }
                }
            }
            _destroy(&pins);
            return kept;
        }

        // ---- a row's destination (plans/008-speed 02 M6, S9) -------------------------------------------------------

        // A row that makes a place whole, or writes a vector's lanes, writes none of the places it reads, but for the
        // very place of an operand where its operation reads them all first (operations.inc's `shared`). Two elements
        // may be one here unseen, as they may in the source; each is then the whole of the other.
        static bool _check_destinations(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            bool kept = true;
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                const operation_info_t &info = operation_info(row.opcode);
                if (row.access_count < 2 || is_call(info.form) || (_first_whole(verifier->program, function, row) != 0 && row.opcode != opcode_t::swizzle_write))
                {
                    continue;
                }
                const access_t &written = function->accesses.data[row.first_access];
                for (uint32_t access = row.first_access + 1; access < row.first_access + row.access_count && kept; access++)
                {
                    const access_t &read = function->accesses.data[access];
                    const bool shares = info.destination == destination_t::shared && read.index_count == written.index_count;
                    kept = !_overlaps(function, written, read) || shares || _fail(verifier, row.block, instruction, info.destination == destination_t::shared ? "it writes a place that lies in one it reads, or holds it" : "it writes a place it reads, which its operation doesn't read first");
                }
            }
            return kept;
        }

        // ---- a call's references apart (plans/005-data 06 R43.3, 11's E0511, AQ623) -------------------------------

        // The places a function's calls refer to, a node each, under the node of the place it lies in: a slot under the
        // root, a field under its struct, and an array's elements, one place whatever their indexes (11), under the
        // array. A node counts what the call it was last counted for, `call`, refers to at it or under it.
        struct _place_node_t
        {
            uint32_t parent;
            uint32_t call;
            uint32_t references;
            uint32_t writable;
        };

        struct _places_t
        {
            core::array_t<_place_node_t> nodes; // the root the first
            core::hash_map_t<uint64_t, uint32_t> index; // by (parent, step): a slot, a field, or _ELEMENTS
            core::array_t<uint32_t> of_slot; // each slot's node, 0 until a call asks
            core::array_t<uint32_t> made;    // each span's and each capturing function value's slot's make, or UINT32_MAX
            core::array_t<uint32_t> referred; // a call's references' nodes, each twice and one more when it is written
        };

        constexpr uint32_t _ELEMENTS = UINT32_MAX;

        static void _destroy(_places_t *places)
        {
            core::destroy(&places->nodes);
            core::destroy(&places->index);
            core::destroy(&places->of_slot);
            core::destroy(&places->made);
            core::destroy(&places->referred);
        }

        // The node of `step` under `parent`, made once. False when refused.
        static bool _place_node(_verifier_t *verifier, _places_t *places, uint32_t parent, uint32_t step, uint32_t *node)
        {
            uint64_t key = uint64_t{parent} << 32 | step;
            const uint32_t *found = core::find(&places->index, key);
            if (found != nullptr)
            {
                *node = *found;
                return true;
            }
            *node = places->nodes.count;
            return (core::push(&places->nodes, _place_node_t{.parent = parent, .call = 0, .references = 0, .writable = 0}) && core::insert(&places->index, key, *node)) || _refused(verifier);
        }

        // The node of an access whose slot has one: its path's fields under it.
        static bool _access_node(_verifier_t *verifier, _places_t *places, const access_t &access, uint32_t *node)
        {
            *node = places->of_slot.data[access.slot];
            bool kept = true;
            for (uint32_t step = 0; step < access.index_count && kept; step++)
            {
                kept = _place_node(verifier, places, *node, verifier->function->path.data[access.first_index + step], node);
            }
            return kept;
        }

        // `slot`'s node: an element slot's the elements of the place its binding bound it in; a span slot's, when the
        // function makes the span, the place it was made from, which is what a call given it refers to (07 R27), and a
        // function value's the captures it was made with (006/01 R5); any other's a place of its own. The bindings and
        // the makes are walked to their first with an explicit stack; the chain ends, since each reads a slot a whole
        // write dominates (`_check_slot_writes`).
        static bool _slot_node(_verifier_t *verifier, _places_t *places, uint32_t slot)
        {
            const function_t *function = verifier->function;
            core::clear(&verifier->stack);
            bool kept = core::push(&verifier->stack, slot) || _refused(verifier);
            while (kept && verifier->stack.count > 0)
            {
                uint32_t asked = verifier->stack.data[verifier->stack.count - 1];
                bool element = function->slots.data[asked].kind == slot_kind_t::element;
                uint32_t from = element ? verifier->binding.data[asked] : places->made.data[asked];
                if (places->of_slot.data[asked] != 0)
                {
                    verifier->stack.count--;
                    continue;
                }
                if (from == UINT32_MAX)
                {
                    kept = _place_node(verifier, places, 0, asked, &places->of_slot.data[asked]);
                    continue;
                }
                const access_t &source = function->accesses.data[function->instructions.data[from].first_access + 1];
                if (places->of_slot.data[source.slot] == 0)
                {
                    kept = core::push(&verifier->stack, source.slot) || _refused(verifier);
                    continue;
                }
                uint32_t node = 0;
                kept = _access_node(verifier, places, source, &node) && (!element || _place_node(verifier, places, node, _ELEMENTS, &node));
                places->of_slot.data[asked] = node;
            }
            return kept;
        }

        // No reference a call writes through, a `&mutable` argument, a `mutable` member's receiver or a struct result,
        // lies in the place of another of its arguments, or holds it: each is counted at its node and at every node
        // above, and a node one of them names then holds one alone, or none that is written. A record passed by value
        // and a function value count as read ones, since the callee reads them where the caller holds them. The callee
        // is built with them all apart.
        static bool _check_call_places(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            const allocator_t *allocator = verifier->program->allocator;
            _places_t places = {
                .nodes = {.allocator = allocator},
                .index = {.allocator = allocator, .seed = 0},
                .of_slot = {.allocator = allocator},
                .made = {.allocator = allocator},
                .referred = {.allocator = allocator},
            };
            bool kept = true;
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                form_t form = operation_info(row.opcode).form;
                if (!is_call(form))
                {
                    continue;
                }
                bool writes = false;
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    touch_t touch = touch_of(verifier->program, function, row, index);
                    writes = writes || touch == touch_t::refers_mutable || touch == touch_t::writes;
                }
                if (row.access_count < 2 || !writes)
                {
                    continue;
                }
                if (places.nodes.count == 0)
                {
                    // The first call that needs them: the root, and each span's slot's make, one instruction's (07
                    // R27), and each function value's that takes captures (006/01 R5).
                    kept = _fill(verifier, &places.of_slot, function->slots.count, 0) && _fill(verifier, &places.made, function->slots.count, UINT32_MAX) &&
                           (core::push(&places.nodes, _place_node_t{}) || _refused(verifier));
                    for (uint32_t make = 0; make < function->instructions.count && kept; make++)
                    {
                        const instruction_t &made = function->instructions.data[make];
                        if (made.opcode != opcode_t::span_make && made.opcode != opcode_t::span_slice && (made.opcode != opcode_t::function_make || made.access_count != 2))
                        {
                            continue;
                        }
                        uint32_t slot = function->accesses.data[made.first_access].slot;
                        kept = places.made.data[slot] == UINT32_MAX || _fail(verifier, made.block, make, "a span's or a function value's slot is made by more than one instruction");
                        places.made.data[slot] = make;
                    }
                }
                core::clear(&places.referred);
                for (uint32_t index = 0; index < row.access_count && kept; index++)
                {
                    touch_t touch = touch_of(verifier->program, function, row, index);
                    bool written = touch == touch_t::refers_mutable || touch == touch_t::writes;
                    const access_t &access = function->accesses.data[row.first_access + index];
                    uint32_t node = 0;
                    kept = _slot_node(verifier, &places, access.slot) && _access_node(verifier, &places, access, &node) && (core::push(&places.referred, 2 * node + (written ? 1 : 0)) || _refused(verifier));
                    for (uint32_t above = node; kept && above != 0; above = places.nodes.data[above].parent)
                    {
                        _place_node_t &counted = places.nodes.data[above];
                        bool fresh = counted.call != instruction + 1;
                        counted.call = instruction + 1;
                        counted.references = (fresh ? 0 : counted.references) + 1;
                        counted.writable = (fresh ? 0 : counted.writable) + (written ? 1 : 0);
                    }
                }
                for (uint32_t index = 0; index < places.referred.count && kept; index++)
                {
                    const _place_node_t &held = places.nodes.data[places.referred.data[index] / 2];
                    bool written = places.referred.data[index] % 2 != 0;
                    if (written ? held.references > 1 : held.writable > 0)
                    {
                        kept = _fail(verifier, row.block, instruction, "a call writes through a reference that overlaps another of its arguments");
                    }
                }
            }
            _destroy(&places);
            return kept;
        }

        static bool _check_regions(_verifier_t *verifier)
        {
            const function_t *function = verifier->function;
            const core::array_t<region_t> &regions = function->regions;
            if (regions.count == 0 || regions.data[0].kind != region_kind_t::function || regions.data[0].parent != 0 || regions.data[0].header != 0)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "region 0 is not the function's, headed by the entry");
            }
            uint32_t blocks = function->blocks.count;
            uint32_t loops = 0;
            for (uint32_t region = 1; region < regions.count; region++)
            {
                const region_t &row = regions.data[region];
                bool shaped = row.parent < region && row.kind != region_kind_t::function && row.header < blocks && (row.merge == NO_BLOCK || row.merge < blocks);
                if (shaped && row.kind == region_kind_t::loop)
                {
                    loops++;
                    shaped = row.body < blocks && function->blocks.data[row.header].region == region && function->blocks.data[row.body].region == region &&
                             (row.continue_target == NO_BLOCK || (row.continue_target < blocks && function->blocks.data[row.continue_target].region == region));
                }
                if (shaped && row.kind == region_kind_t::selection)
                {
                    shaped = function->blocks.data[row.header].region == row.parent;
                }
                if (shaped && row.merge != NO_BLOCK)
                {
                    shaped = function->blocks.data[row.merge].region == row.parent;
                }
                if (!shaped)
                {
                    return _fail(verifier, NO_BLOCK, UINT32_MAX, "a region is not shaped as its kind is: its parent before it, its header, body, continue target and merge where they belong");
                }
            }
            // Each region's header dominates every block in it and in the regions it holds.
            for (uint32_t block = 0; block < blocks; block++)
            {
                for (uint32_t region = function->blocks.data[block].region; region != 0; region = regions.data[region].parent)
                {
                    if (!_dominates(verifier, regions.data[region].header, block))
                    {
                        return _fail(verifier, block, UINT32_MAX, "a region it is in has a header that does not dominate it");
                    }
                }
            }
            // Every edge is structured or an exit its regions record, and a return inside a region is recorded by each.
            for (uint32_t block = 0; block < blocks; block++)
            {
                const instruction_t &terminator = _terminator(function, block);
                uint32_t instruction = function->blocks.data[block].first_instruction + function->blocks.data[block].instruction_count - 1;
                uint32_t from = function->blocks.data[block].region;
                if (terminator.opcode == opcode_t::return_values && !_recorded(function, from, 0, REGION_EXIT_RETURN))
                {
                    return _fail(verifier, block, instruction, "a return leaves a region that does not record it");
                }
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                    if (_structured(function, block, target))
                    {
                        continue;
                    }
                    bool deferred = (function->blocks.data[target].flags & BLOCK_CLEANUP) || (function->blocks.data[block].flags & BLOCK_DISPATCH);
                    if (!_recorded(function, from, function->blocks.data[target].region, deferred ? REGION_EXIT_DEFER : REGION_EXIT_JUMP))
                    {
                        return _fail(verifier, block, instruction, "an edge leaves a region that does not record it as an exit");
                    }
                }
            }
            // Counts (R5): one step at each loop body's entry, its first instruction, and none elsewhere.
            uint32_t steps = 0;
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                steps += function->instructions.data[instruction].opcode == opcode_t::step ? 1 : 0;
            }
            for (uint32_t region = 1; region < regions.count; region++)
            {
                if (regions.data[region].kind != region_kind_t::loop)
                {
                    continue;
                }
                const block_t &body = function->blocks.data[regions.data[region].body];
                if (function->instructions.data[body.first_instruction].opcode != opcode_t::step)
                {
                    return _fail(verifier, regions.data[region].body, body.first_instruction, "a loop body's entry does not start with its step");
                }
            }
            if (steps != loops)
            {
                return _fail(verifier, NO_BLOCK, UINT32_MAX, "a step stands elsewhere than at a loop body's entry");
            }
            return true;
        }

        // ---- verifying ----------------------------------------------------------------------------------------------

        // Whether `function` is a method table's entry for `member` of a value holding `held` (plans/006-abstraction
        // 02 R3, R5): the held value's place first, the held struct or a struct of the held scalar alone, by `&` or,
        // for a `mutable` member, by `&mutable`; then the member's signature's parameters, modes, results and
        // write-backs; and no captures.
        static bool _entry_fits(const program_t *program, uint32_t function, const interface_member_t &member, type_t held)
        {
            if (function >= program->functions.count)
            {
                return false;
            }
            const function_t &entry = program->functions.data[function];
            const signature_t &own = entry.signature;
            const signature_t &wanted = program->signatures.data[member.signature];
            if (own.parameter_count != wanted.parameter_count + 1 || own.result_count != wanted.result_count || own.write_back_count != wanted.write_back_count || captures_slot(&entry) != 0)
            {
                return false;
            }
            type_t receiver = program->types.data[own.first_type];
            bool wraps = !is_structure(held) && is_structure(receiver) && receiver._value - TYPE_COUNT < program->structures.count && structure(program, receiver).kind == structure_kind_t::structure &&
                         structure(program, receiver).field_count == 1 && same(program->fields.data[structure(program, receiver).first_field], held);
            semantic::parameter_mode_t mode = member.is_mutable ? semantic::parameter_mode_t::mutable_reference : semantic::parameter_mode_t::reference;
            if (!(is_structure(held) ? same(receiver, held) : wraps) || program->modes.data[own.first_mode] != mode)
            {
                return false;
            }
            for (uint32_t index = 0; index < wanted.parameter_count; index++)
            {
                if (!same(program->types.data[own.first_type + 1 + index], program->types.data[wanted.first_type + index]) ||
                    program->modes.data[own.first_mode + 1 + index] != program->modes.data[wanted.first_mode + index])
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < wanted.result_count; index++)
            {
                if (!same(program->types.data[own.first_type + own.parameter_count + index], program->types.data[wanted.first_type + wanted.parameter_count + index]))
                {
                    return false;
                }
            }
            return true;
        }

        // The interfaces' members and the method tables (02 R3, R5): each interface's members a run of the program's
        // where the previous interface's end, at least one, each a signature of the program's, the runs together every
        // member; each table of an interface, its held type a scalar or a struct that is no span, no function value
        // and no interface, its functions where the previous table's end, one a member, each the member's entry
        // (`_entry_fits`), the runs together every function.
        static bool _tables_hold(const program_t *program, const grown_t &before, core::string_builder_t *message)
        {
            uint64_t members = before.members;
            for (uint32_t index = before.structures; index < program->structures.count; index++)
            {
                const structure_t &row = program->structures.data[index];
                if (row.kind != structure_kind_t::interface)
                {
                    continue;
                }
                bool held = row.first_member == members && row.member_count != 0 && members + row.member_count <= program->members.count;
                for (uint32_t member = 0; member < row.member_count && held; member++)
                {
                    held = program->members.data[row.first_member + member].signature < program->signatures.count;
                }
                if (!held)
                {
                    bool written = core::append(message, core::text("structure ")) && core::append_unsigned(message, index) &&
                                   core::append(message, core::text(": an interface's members are no run of the program's where the previous one's end, or none, or one names no signature"));
                    PYCO_SCRIPT_UNUSED(written);
                    return false;
                }
                members += row.member_count;
            }
            if (members != program->members.count)
            {
                bool written = core::append(message, core::text("the interfaces' members are not every member of the program"));
                PYCO_SCRIPT_UNUSED(written);
                return false;
            }
            uint64_t functions = before.method_table_functions;
            for (uint32_t index = before.method_tables; index < program->method_tables.count; index++)
            {
                const method_table_t &table = program->method_tables.data[index];
                const structure_t *kind = is_structure(table.held) && table.held._value - TYPE_COUNT < program->structures.count ? &structure(program, table.held) : nullptr;
                bool scalar = !is_structure(table.held) && !same(table.held, TYPE_NONE);
                bool record = kind != nullptr && kind->kind != structure_kind_t::span && kind->kind != structure_kind_t::function && kind->kind != structure_kind_t::interface;
                bool held = is_interface(program, table.interface) && (scalar || record) && table.first_function == functions;
                uint32_t count = held ? structure(program, table.interface).member_count : 0;
                held = held && functions + count <= program->method_table_functions.count;
                for (uint32_t member = 0; member < count && held; member++)
                {
                    held = _entry_fits(program, program->method_table_functions.data[functions + member], interface_member(program, table.interface, member), table.held);
                }
                if (!held)
                {
                    bool written = core::append(message, core::text("method table ")) && core::append_unsigned(message, index) &&
                                   core::append(message, core::text(": it is no interface's, holds no scalar and no struct an interface may hold, or its functions are no run where the previous one's end, each its member's"));
                    PYCO_SCRIPT_UNUSED(written);
                    return false;
                }
                functions += count;
            }
            if (functions != program->method_table_functions.count)
            {
                bool written = core::append(message, core::text("the method tables' functions are not every function of the tables"));
                PYCO_SCRIPT_UNUSED(written);
                return false;
            }
            return true;
        }

        verified_t verify_program(const program_t *program, core::string_builder_t *message)
        {
            return verify_grown(program, {}, message);
        }

        verified_t verify_grown(const program_t *program, const grown_t &before, core::string_builder_t *message)
        {
            PYCO_SCRIPT_ASSERT(before.structures <= program->structures.count && before.constants <= program->constants.count && before.arrays <= program->arrays.count && before.maps <= program->maps.count &&
                                   before.leaves <= program->leaves.count && before.members <= program->members.count && before.method_tables <= program->method_tables.count &&
                                   before.method_table_functions <= program->method_table_functions.count && before.structures <= program->equatable.count,
                               "a growth adds to the program's tables");
            if (!_tables_hold(program, before, message))
            {
                return verified_t::violated;
            }
            // The equality marks every function's check reads, made once at the declaration (AQ447): each struct's as
            // `equality_marks` makes it now, the standing ones' as held.
            core::array_t<bool> marks = {.allocator = program->allocator};
            bool made = core::resize(&marks, before.structures);
            for (uint32_t index = 0; index < before.structures && made; index++)
            {
                marks.data[index] = program->equatable.data[index];
            }
            if (!made || !equality_marks(program, &marks, before.structures))
            {
                core::destroy(&marks);
                return verified_t::refused;
            }
            bool alike = marks.count == program->equatable.count;
            for (uint32_t index = before.structures; index < marks.count && alike; index++)
            {
                alike = marks.data[index] == program->equatable.data[index];
            }
            core::destroy(&marks);
            if (!alike)
            {
                PYCO_SCRIPT_UNUSED(core::append(message, core::text("the program's equality marks are not each struct's as its fields give it")));
                return verified_t::violated;
            }
            for (uint32_t constant = before.constants; constant < program->constants.count; constant++)
            {
                if (!_node_holds(program, constant))
                {
                    bool written = core::append(message, core::text("struct constant ")) && core::append_unsigned(message, constant) &&
                                   core::append(message, core::text(": its references are not its fields held apart, each an earlier node of its type"));
                    PYCO_SCRIPT_UNUSED(written);
                    return verified_t::violated;
                }
            }
            // The program's leaves partitioned exactly: each struct constant's own, each array's, its length times its
            // element's, and each map's, its entries' count times its key's and its value's (005/07), a run of them
            // each, each kind's runs in the order made, the runs together every leaf. So no constant reads past its own
            // into another's (a `world` of two leaves where its type has 4,097 passed before, the run reading the
            // leaves after them), and no leaf is no one's. At one first leaf a run of no leaves goes first (an array of
            // empty structs made inside the constant that names it), then constants, arrays and maps in that order.
            for (uint32_t map = before.maps; map < program->maps.count; map++)
            {
                if (!is_map(program, program->maps.data[map].map) || program->maps.data[map].length == 0)
                {
                    bool written = core::append(message, core::text("map ")) && core::append_unsigned(message, map) && core::append(message, core::text(": its type is no map's, or it has no entry (the empty map is leaf 0)"));
                    PYCO_SCRIPT_UNUSED(written);
                    return verified_t::violated;
                }
            }
            uint64_t next = before.leaves;
            uint32_t heads[3] = {before.constants, before.arrays, before.maps}; // the next constant, array and map
            uint32_t totals[3] = {program->constants.count, program->arrays.count, program->maps.count};
            static const char *const KINDS[3] = {"struct constant ", "array ", "map "};
            while (heads[0] < totals[0] || heads[1] < totals[1] || heads[2] < totals[2])
            {
                uint32_t chosen = 3;
                uint64_t chosen_first = 0;
                uint64_t chosen_count = 0;
                for (uint32_t kind = 0; kind < 3; kind++)
                {
                    if (heads[kind] == totals[kind])
                    {
                        continue;
                    }
                    uint64_t first = 0;
                    uint64_t count = 0;
                    if (kind == 0)
                    {
                        first = program->constants.data[heads[0]].first_leaf;
                        count = own_leaves(program, program->constants.data[heads[0]]);
                    }
                    else if (kind == 1)
                    {
                        const array_constant_t &row = program->arrays.data[heads[1]];
                        first = row.first_leaf;
                        count = uint64_t{row.length} * table_leaves(program, row.element);
                    }
                    else
                    {
                        const map_constant_t &row = program->maps.data[heads[2]];
                        type_t key = map_key(program, row.map);
                        type_t value = map_value(program, row.map);
                        first = row.first_leaf;
                        count = uint64_t{row.length} * (uint64_t{table_leaves(program, key)} + table_leaves(program, value));
                    }
                    bool earlier = chosen == 3 || first < chosen_first || (first == chosen_first && count == 0 && chosen_count != 0);
                    if (earlier)
                    {
                        chosen = kind;
                        chosen_first = first;
                        chosen_count = count;
                    }
                }
                heads[chosen]++;
                if (chosen_first != next)
                {
                    bool written = core::append(message, core::text(KINDS[chosen])) && core::append_unsigned(message, heads[chosen] - 1) && core::append(message, core::text("'s leaves start at ")) &&
                                   core::append_unsigned(message, chosen_first) && core::append(message, core::text(", not at ")) && core::append_unsigned(message, next) &&
                                   core::append(message, core::text(", where the run before it ends: the leaves are not each a run of their own in order"));
                    PYCO_SCRIPT_UNUSED(written);
                    return verified_t::violated;
                }
                next = chosen_first + chosen_count;
            }
            if (next != program->leaves.count)
            {
                bool written = core::append(message, core::text("the constants', arrays' and maps' leaves end at ")) && core::append_unsigned(message, next) && core::append(message, core::text(", not at the program's ")) &&
                               core::append_unsigned(message, program->leaves.count);
                PYCO_SCRIPT_UNUSED(written);
                return verified_t::violated;
            }
            // Each element, key and value held apart, named among leaves the check above found within the program's.
            for (uint32_t array = before.arrays; array < program->arrays.count; array++)
            {
                const array_constant_t &row = program->arrays.data[array];
                if (!_apart_leaves_hold(program, row.element, row.first_leaf, row.first_leaf, 1, row.length))
                {
                    PYCO_SCRIPT_UNUSED(core::append(message, core::text("array ")) && core::append_unsigned(message, array) && core::append(message, core::text(": an element held apart is no earlier node of its type, nor zeros")));
                    return verified_t::violated;
                }
            }
            for (uint32_t map = before.maps; map < program->maps.count; map++)
            {
                const map_constant_t &row = program->maps.data[map];
                type_t key = map_key(program, row.map);
                type_t value = map_value(program, row.map);
                uint64_t stride = uint64_t{table_leaves(program, key)} + table_leaves(program, value);
                if (!_apart_leaves_hold(program, key, row.first_leaf, row.first_leaf, stride, row.length) || !_apart_leaves_hold(program, value, row.first_leaf, uint64_t{row.first_leaf} + table_leaves(program, key), stride, row.length))
                {
                    PYCO_SCRIPT_UNUSED(core::append(message, core::text("map ")) && core::append_unsigned(message, map) && core::append(message, core::text(": a key or a value held apart is no earlier node of its type, nor zeros")));
                    return verified_t::violated;
                }
            }
            return verified_t::held;
        }

        verified_t verify(const program_t *program, uint32_t function, core::string_builder_t *message)
        {
            const function_t *checked = &program->functions.data[function];
            const allocator_t *allocator = program->allocator;
            _verifier_t verifier = {
                .program = program,
                .function = checked,
                .index = function,
                .message = message,
                .refused = false,
                .first_predecessor = {.allocator = allocator},
                .predecessors = {.allocator = allocator},
                .preorder = {.allocator = allocator},
                .vertex = {.allocator = allocator},
                .parent = {.allocator = allocator},
                .semi = {.allocator = allocator},
                .immediate = {.allocator = allocator},
                .ancestor = {.allocator = allocator},
                .label = {.allocator = allocator},
                .bucket = {.allocator = allocator},
                .bucket_next = {.allocator = allocator},
                .dominator = {.allocator = allocator},
                .entered = {.allocator = allocator},
                .left = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .first_child = {.allocator = allocator},
                .children = {.allocator = allocator},
                .binding = {.allocator = allocator},
            };
            if (!checked->built)
            {
                PYCO_SCRIPT_UNUSED(_fail(&verifier, NO_BLOCK, UINT32_MAX, "it was not built"));
                return verified_t::violated;
            }
            // The program's equality marks, one a struct, which `declare` makes and `verify_program` holds (AQ447).
            if (program->equatable.count != program->structures.count)
            {
                PYCO_SCRIPT_UNUSED(_fail(&verifier, NO_BLOCK, UINT32_MAX, "the program's equality marks are not one a struct"));
                return verified_t::violated;
            }
            bool kept = _check_values(&verifier) && _check_blocks(&verifier) && _check_slots(&verifier);
            // Each element slot's binding, the first `element_reference` naming it (the pins hold it to one, AQ208).
            // Its array refused is the verdict `refused`; a check above that failed is a violation, its message
            // written.
            if (kept && !core::resize(&verifier.binding, checked->slots.count))
            {
                verifier.refused = true;
                kept = false;
            }
            for (uint32_t slot = 0; slot < checked->slots.count && kept; slot++)
            {
                verifier.binding.data[slot] = UINT32_MAX;
            }
            for (uint32_t instruction = 0; instruction < checked->instructions.count && kept; instruction++)
            {
                const instruction_t &row = checked->instructions.data[instruction];
                if (operation_info(row.opcode).form == form_t::element_reference && row.access_count > 1 && row.first_access + 1 < checked->accesses.count)
                {
                    uint32_t slot = checked->accesses.data[row.first_access].slot;
                    if (slot < verifier.binding.count && verifier.binding.data[slot] == UINT32_MAX)
                    {
                        verifier.binding.data[slot] = instruction;
                    }
                }
            }
            for (uint32_t instruction = 0; instruction < checked->instructions.count && kept; instruction++)
            {
                kept = _check_ranges(&verifier, instruction) && _check_types(&verifier, instruction);
                const instruction_t &row = checked->instructions.data[instruction];
                // A function with no source has none: every range empty, and no host calls it (006/01 R24). A row of a
                // body taken from one has none either, whoever took it, and is told at the call (plans/008-speed 03).
                const bool taken = row.inlined != 0 && row.inlined < checked->inlined.count && checked->inlined.data[row.inlined].callee < program->functions.count;
                const bool no_source = taken ? program->functions.data[checked->inlined.data[row.inlined].callee].no_source : checked->no_source;
                if (kept && ((no_source && (row.range.start._value != 0 || row.range.end._value != 0)) || (checked->no_source && checked->callable)))
                {
                    kept = _fail(&verifier, row.block, instruction, "a function with no source has a range, or is callable");
                }
                if (kept && !no_source && (operation_info(row.opcode).traps != 0 || row.opcode == opcode_t::call) && (row.range.start._value == 0 || row.range.end._value < row.range.start._value))
                {
                    kept = _fail(&verifier, row.block, instruction, "an instruction that may trap has no range");
                }
            }
            kept = kept && _order(&verifier) && _dominators(&verifier) && _check_dominance(&verifier) && _check_inlined(&verifier) && _check_slot_writes(&verifier) && _check_destinations(&verifier) && _check_element_pins(&verifier) &&
                   _check_call_places(&verifier) && _check_regions(&verifier);
            _destroy(&verifier);
            return kept ? verified_t::held : verifier.refused ? verified_t::refused
                                                              : verified_t::violated;
        }
    } // namespace ir
} // namespace pyco_script
