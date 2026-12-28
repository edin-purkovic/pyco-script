// ir/capabilities.cpp - what a program uses of a target's capabilities (ir.h, plans/003 06 R8), checked on the IR as
// built, so what it finds never depends on the optimization level.
//
// Each capability is read from what the IR already holds, so no list of its own can disagree with it:
// - 64-bit integers and float64 from the types of the signature's values and of every operand, result and argument;
// - traps and V14's counts from the operation table's trap kinds: 03's and 04's are traps, a step's budget and a call's
//   budget and depth are counts;
// - recursion from the call graph's strongly connected components, by Tarjan's algorithm with an explicit stack: a call
//   to its own function, or to one in its function's component;
// - the exits R2's merge-block model has no form for from the regions that record them, so an exit a pass removed
//   still counts, as the source wrote it;
// - structs from a struct type in the signature or an instruction's slot access (005/01 R3), at the instruction's
//   range: a slot no instruction reaches holds nothing a target must run.
//
// The first use the target lacks is the first in function order: a function's signature, then its instructions in
// order, then its regions.

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        static const char *const CAPABILITY_NAMES[] = {"int64", "float64", "traps", "counts", "recursion", "exits", "structs", "enums", "strings", "arrays", "maps", "math", "host"};
        static_assert(PYCO_SCRIPT_COUNT_OF(CAPABILITY_NAMES) == CAPABILITY_COUNT, "a name for each capability (AQ470's class)");

        core::string_view_t capability_name(uint32_t capability)
        {
            for (uint32_t index = 0; index < CAPABILITY_COUNT; index++)
            {
                if (capability == 1u << index)
                {
                    return core::text(CAPABILITY_NAMES[index]);
                }
            }
            return core::text("?");
        }

        // The traps that are 03's, 04's, 08's and 10's, an empty interface value's (006/02 R4), and those of the limits
        // a host sets on a call: V14's counts and its room, a string's `out_of_memory` among them (005/05 R1).
        constexpr uint32_t _TRAPS = TRAP_INTEGER_OVERFLOW | TRAP_DIVISION_BY_ZERO | TRAP_SHIFT_OUT_OF_RANGE | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED |
                                    TRAP_INDEX_OUT_OF_BOUNDS | TRAP_STRING_BOUNDARY | TRAP_ARRAY_EMPTY | TRAP_EMPTY_SEPARATOR | TRAP_INVALID_STEP | TRAP_NEGATIVE_COUNT | TRAP_EMPTY_INTERFACE;
        constexpr uint32_t _COUNTS = TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY;
        // And the ends of a host's function's call (plans/007-boundary 02), which a target that has no host lacks.
        constexpr uint32_t _HOSTED = TRAP_HOST_TRAP | TRAP_HOST_BREACH | TRAP_NO_HOST;

        struct _check_t
        {
            const program_t *program;
            uint32_t declared;
            capabilities_t *result;
            // The call graph: each function's callees in CSR form.
            core::array_t<uint32_t> first_callee;
            core::array_t<uint32_t> callees;
            // Tarjan's: each function's visit number from 1 (0 unvisited), its low link, whether it is on the stack,
            // and its component; the stack, and the walk's (function, next callee) pairs.
            core::array_t<uint32_t> number;
            core::array_t<uint32_t> low;
            core::array_t<uint8_t> stacked;
            core::array_t<uint32_t> component;
            core::array_t<uint32_t> stack;
            core::array_t<uint32_t> walk;
        };

        static void _destroy(_check_t *check)
        {
            core::destroy(&check->first_callee);
            core::destroy(&check->callees);
            core::destroy(&check->number);
            core::destroy(&check->low);
            core::destroy(&check->stacked);
            core::destroy(&check->component);
            core::destroy(&check->stack);
            core::destroy(&check->walk);
        }

        template <typename T>
        static bool _fill(core::array_t<T> *array, uint32_t count, const T &value)
        {
            if (!core::resize(array, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                array->data[index] = value;
            }
            return true;
        }

        static bool _calls(const instruction_t &row, uint32_t functions)
        {
            return row.opcode == opcode_t::call && row.immediate < functions;
        }

        static bool _read_calls(_check_t *check)
        {
            const program_t *program = check->program;
            uint32_t functions = program->functions.count;
            if (!_fill(&check->first_callee, functions + 1, 0u))
            {
                return false;
            }
            for (uint32_t function = 0; function < functions; function++)
            {
                const function_t &row = program->functions.data[function];
                for (uint32_t instruction = 0; row.built && instruction < row.instructions.count; instruction++)
                {
                    check->first_callee.data[function + 1] += _calls(row.instructions.data[instruction], functions) ? 1 : 0;
                }
            }
            for (uint32_t function = 0; function < functions; function++)
            {
                check->first_callee.data[function + 1] += check->first_callee.data[function];
            }
            if (!_fill(&check->callees, check->first_callee.data[functions], 0u))
            {
                return false;
            }
            for (uint32_t function = 0; function < functions; function++)
            {
                const function_t &row = program->functions.data[function];
                uint32_t placed = check->first_callee.data[function];
                for (uint32_t instruction = 0; row.built && instruction < row.instructions.count; instruction++)
                {
                    if (_calls(row.instructions.data[instruction], functions))
                    {
                        check->callees.data[placed++] = row.instructions.data[instruction].immediate;
                    }
                }
            }
            return true;
        }

        // Tarjan's strongly connected components of the call graph, walked with an explicit stack of (function, next
        // callee) pairs: a function's component is numbered when the walk leaves it with its low link its own number.
        static bool _components(_check_t *check)
        {
            uint32_t functions = check->program->functions.count;
            if (!_fill(&check->number, functions, 0u) || !_fill(&check->low, functions, 0u) || !_fill(&check->stacked, functions, uint8_t{0}) || !_fill(&check->component, functions, UINT32_MAX))
            {
                return false;
            }
            uint32_t clock = 0;
            uint32_t components = 0;
            for (uint32_t root = 0; root < functions; root++)
            {
                if (check->number.data[root] != 0)
                {
                    continue;
                }
                check->number.data[root] = check->low.data[root] = ++clock;
                check->stacked.data[root] = 1;
                if (!core::push(&check->stack, root) || !core::push(&check->walk, root) || !core::push(&check->walk, 0u))
                {
                    return false;
                }
                while (check->walk.count > 0)
                {
                    uint32_t function = check->walk.data[check->walk.count - 2];
                    uint32_t next = check->walk.data[check->walk.count - 1];
                    uint32_t first = check->first_callee.data[function];
                    if (first + next < check->first_callee.data[function + 1])
                    {
                        check->walk.data[check->walk.count - 1]++;
                        uint32_t callee = check->callees.data[first + next];
                        if (check->number.data[callee] == 0)
                        {
                            check->number.data[callee] = check->low.data[callee] = ++clock;
                            check->stacked.data[callee] = 1;
                            if (!core::push(&check->stack, callee) || !core::push(&check->walk, callee) || !core::push(&check->walk, 0u))
                            {
                                return false;
                            }
                        }
                        else if (check->stacked.data[callee] && check->number.data[callee] < check->low.data[function])
                        {
                            check->low.data[function] = check->number.data[callee];
                        }
                        continue;
                    }
                    check->walk.count -= 2;
                    if (check->walk.count > 0)
                    {
                        uint32_t caller = check->walk.data[check->walk.count - 2];
                        check->low.data[caller] = check->low.data[function] < check->low.data[caller] ? check->low.data[function] : check->low.data[caller];
                    }
                    if (check->low.data[function] != check->number.data[function])
                    {
                        continue;
                    }
                    uint32_t member = UINT32_MAX;
                    while (member != function)
                    {
                        member = check->stack.data[--check->stack.count];
                        check->stacked.data[member] = 0;
                        check->component.data[member] = components;
                    }
                    components++;
                }
            }
            return true;
        }

        static void _use(_check_t *check, uint32_t capabilities, uint32_t function, source::range_t range)
        {
            capabilities_t *result = check->result;
            result->used |= capabilities;
            uint32_t lacked = capabilities & ~check->declared;
            if (result->lacking == 0 && lacked != 0)
            {
                result->lacking = lacked & (~lacked + 1); // its lowest bit
                result->function = function;
                result->range = range;
            }
        }

        // A struct's, and an enum's with payloads or a case's payload's too (005/03 R9). An optional, and its payload,
        // is a struct's alone (005/04 R5). A string, and any struct that holds one, is a string's too (005/05), and an
        // array, or any struct that holds one, an array's and a string's, since its writes count as a string's (06); a
        // map, or any struct that holds one, a map's and a string's, as an array's (07).
        // Whether a structure of `kind` is an enum's: an enum, or a case's payload that is no optional's `some`. Every
        // kind named, no default (AQ295): this was a list of what an enum's is not, through which a vector, a `quat`, a
        // matrix and a span fell, each taken for an enum's.
        static bool _enumeration_capable(structure_kind_t kind, bool some)
        {
            switch (kind)
            {
            case structure_kind_t::enumeration:
                return true;
            case structure_kind_t::payload:
                return !some;
            case structure_kind_t::structure:
            case structure_kind_t::optional:
            case structure_kind_t::string:
            case structure_kind_t::array:
            case structure_kind_t::fixed:
            case structure_kind_t::map:
            case structure_kind_t::span:
            case structure_kind_t::vector:
            case structure_kind_t::quaternion:
            case structure_kind_t::matrix:
            case structure_kind_t::function:
            case structure_kind_t::interface:
                return false;
            }
            return false;
        }

        static uint32_t _type_capabilities(const program_t *program, type_t type)
        {
            if (is_structure(type))
            {
                const structure_t *row = type._value - TYPE_COUNT < program->structures.count ? &structure(program, type) : nullptr;
                // An optional's rows, itself and its `some` payload just before it, are no enum's; a result's are (R5).
                uint32_t index = type._value - TYPE_COUNT;
                bool some = row && row->kind == structure_kind_t::payload && index + 1 < program->structures.count && program->structures.data[index + 1].kind == structure_kind_t::optional;
                bool enumeration = row && _enumeration_capable(row->kind, some);
                return CAPABILITY_STRUCTURES | (enumeration ? CAPABILITY_ENUMERATIONS : 0) | (row && row->strings ? CAPABILITY_STRINGS : 0) | (row && row->arrays ? CAPABILITY_ARRAYS : 0) | (row && row->maps ? CAPABILITY_MAPS : 0);
            }
            if (same(type, TYPE_INT64) || same(type, TYPE_UINT64))
            {
                return CAPABILITY_INT64;
            }
            return same(type, TYPE_FLOAT64) ? CAPABILITY_FLOAT64 : 0;
        }

        static uint32_t _values_capabilities(const program_t *program, const function_t &row, const value_t *values, uint32_t count)
        {
            uint32_t capabilities = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                capabilities |= _type_capabilities(program, row.values.data[values[index]._value].type);
            }
            return capabilities;
        }

        // One function's uses: its signature's types at its name, each instruction's at its range, and its regions'
        // recorded exits at its name.
        static void _check_function(_check_t *check, uint32_t function)
        {
            const program_t *program = check->program;
            const function_t &row = program->functions.data[function];
            const signature_t &signature = row.signature;
            for (uint32_t index = 0; index < signature.parameter_count + signature.result_count; index++)
            {
                _use(check, _type_capabilities(program, program->types.data[signature.first_type + index]), function, row.name);
            }
            for (uint32_t instruction = 0; instruction < row.instructions.count; instruction++)
            {
                const instruction_t &held = row.instructions.data[instruction];
                const operation_info_t &info = operation_info(held.opcode);
                uint32_t capabilities = _values_capabilities(program, row, row.operands.data + held.first_operand, held.operand_count);
                for (uint32_t index = 0; index < held.result_count; index++)
                {
                    capabilities |= _type_capabilities(program, row.values.data[held.first_result + index].type);
                }
                for (uint32_t edge = held.first_edge; edge < held.first_edge + held.edge_count; edge++)
                {
                    const edge_t &passed = row.edges.data[edge];
                    capabilities |= _values_capabilities(program, row, row.arguments.data + passed.first_argument, passed.argument_count);
                }
                capabilities |= is_math_operation(held.opcode) ? CAPABILITY_MATH : 0;
                capabilities |= held.access_count > 0 ? CAPABILITY_STRUCTURES : 0;
                for (uint32_t access = 0; access < held.access_count; access++)
                {
                    // Each slot's type, an enum's or a payload's, whatever the path reaches into it.
                    uint32_t slot = row.accesses.data[held.first_access + access].slot;
                    capabilities |= slot < row.slots.count ? _type_capabilities(program, row.slots.data[slot].type) : 0;
                }
                capabilities |= (info.traps & _TRAPS) != 0 ? CAPABILITY_TRAPS : 0;
                capabilities |= (info.traps & _COUNTS) != 0 ? CAPABILITY_COUNTS : 0;
                capabilities |= (info.traps & _HOSTED) != 0 ? CAPABILITY_HOST : 0;
                if (_calls(held, program->functions.count))
                {
                    uint32_t callee = held.immediate;
                    capabilities |= callee == function || check->component.data[callee] == check->component.data[function] ? CAPABILITY_RECURSION : 0;
                }
                _use(check, capabilities, function, held.range.start._value != 0 ? held.range : row.name);
            }
            for (uint32_t region = 0; region < row.regions.count; region++)
            {
                _use(check, row.regions.data[region].exits != 0 ? CAPABILITY_EXITS : 0, function, row.name);
            }
        }

        bool check_capabilities(const program_t *program, uint32_t declared, capabilities_t *result)
        {
            const allocator_t *allocator = program->allocator;
            *result = {.used = 0, .lacking = 0, .function = 0, .range = {}};
            _check_t check = {
                .program = program,
                .declared = declared,
                .result = result,
                .first_callee = {.allocator = allocator},
                .callees = {.allocator = allocator},
                .number = {.allocator = allocator},
                .low = {.allocator = allocator},
                .stacked = {.allocator = allocator},
                .component = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .walk = {.allocator = allocator},
            };
            bool kept = _read_calls(&check) && _components(&check);
            for (uint32_t function = 0; function < program->functions.count && kept; function++)
            {
                if (program->functions.data[function].built)
                {
                    _check_function(&check, function);
                }
            }
            _destroy(&check);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
