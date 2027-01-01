// vm/vm.cpp - the VM (vm.h). Every handler is generated from its row of the opcode table (bytecode/opcodes.inc, V6):
// the row's format picks one of the templates below, and its columns, the page, the types and core's evaluation, are
// the template's arguments, so no handler is listed by hand beside the table (plans/003 09 R1). One function, _execute,
// holds them all, dispatched by computed goto with the table's labels, or, built with PYCO_SCRIPT_VM_SWITCH_DISPATCH,
// by a switch on the row's code (D8's fallback for a compiler without labels as values).
//
// Each template cites the items of 08's R1 list it relies on where a check would have been (R4): the VM checks only the
// depth, the budget and the room at a call, the budget at a step, each operation's own traps and an interrupt. Debug
// builds assert what a handler can see locally (_check), and fill each new frame past its arguments with poison (R3).
//
// Computed goto is a GNU extension, which -Wpedantic reports. Each use is marked where it is written with
// `__extension__`, the language's own marker for a deliberate extension (R1 as amended): a label's address, and each
// `goto *` inside an `__extension__ ({ ... })` statement expression. So clang and gcc build this file under the same
// -Wpedantic as every other, with no flag, pragma or cast, and MSVC, which has no labels as values, builds the switch.

#include "vm.h"

#include <pyco-script/src/core/atomic.h>
#include <pyco-script/src/core/float_environment.h>

#include <string.h>

#if !defined(PYCO_SCRIPT_VM_SWITCH_DISPATCH)
#error "PYCO_SCRIPT_VM_SWITCH_DISPATCH must be defined to 0 or 1 by the build (CMakeLists.txt)"
#endif

// The file is built twice (plans/006-abstraction 04 R25): as the run's VM, with PYCO_SCRIPT_VM_CHARGING 0, and as
// the charging VM, by vm_charging.cpp, with it 1. Every line that differs between the two is one of the
// second list's forms (below, "the second list"), and none has an `#else`, so the run's object is this file with every
// form empty. tools/verification/charging_lines.py prints the list and refuses any other use of the macro.
#if !defined(PYCO_SCRIPT_VM_CHARGING)
#define PYCO_SCRIPT_VM_CHARGING 0
#endif

// The second list's forms (R24, R25), each charge made before its work, its units evaluated once. What they charge is
// work, counted in the context's counter (`counter_t`), apart from the steps, which this VM counts and holds to their
// budget exactly as the run's does (plans/007-boundary 06 B1, B2). A charge that passes the work budget is counted all
// the same, so the count stands past it from there on and every later charge is refused too (`_worked`):
// - PYCO_SCRIPT_VM_CHARGE(units) in a handler: `units` of work more, or `_budget_trapped` past the budget;
//   PYCO_SCRIPT_VM_ROUTINE_CHARGE(units, trap) in a routine, returning `trap`, what it returns past a budget.
// - PYCO_SCRIPT_VM_OPERATION_UNITS(name): an operation's running count of one unit, from none, where its units are
//   known only as it goes (a walk, a lookup's probes, a map row's keys hashed and compared), with the part of it
//   already charged beside it. PYCO_SCRIPT_VM_ROUTINE_SETTLE(name, per_1024, trap) charges the work its sum has made
//   whole since the last, so the operation pays floor(units x rate / 1024) on its whole units however often it settles
//   (R26 (b)); PYCO_SCRIPT_VM_ROUTINE_COUNT(name, units, per_1024, trap) adds and settles.
// - PYCO_SCRIPT_VM_UNITS_PARAMETER(name), PYCO_SCRIPT_VM_UNITS_ARGUMENT(pointer) and PYCO_SCRIPT_VM_UNITS_ADD(name,
//   units): a count lent to a routine whose result cannot carry a trap (`_map_find`'s index, `_map_place`'s nothing,
//   `_own_map`'s block), which adds its units to it; the operation settles it after the call (R25's charge after, kind
//   C, R28). A probe sequence ends at an empty slot of an index at least half empty, and a key's bytes are memory, so
//   each such call's work is bounded by 18's memory, and the verdict is the operation's, exact.
// - PYCO_SCRIPT_VM_ORDER_MEMBERS, PYCO_SCRIPT_VM_ORDER_FIELDS(context) and PYCO_SCRIPT_VM_ORDER_COUNT(order, units,
//   per_1024): a sort's running count of the bytes its comparisons read, in its order (`_sort_order_t`), each
//   comparison adding its pair's bytes and the work they make whole to the count, with no test, since core's sort
//   cannot stop (R28's charge after: a sort reads at most 2 x ceil(log2 n) x its strings' bytes, 18's memory times
//   31). PYCO_SCRIPT_VM_ENTRY_HOLD(trap) in the row's out-of-line entry ends it: past the budget, the row's trap is
//   `budget_exhausted`.
// - PYCO_SCRIPT_VM_STRETCHES in `_execute`, which takes the sums' place and the count's, one register each, since the
//   context keeps its counter as long as the run goes; and PYCO_SCRIPT_VM_ARRIVED wherever a run comes to a row but by
//   going past the one before it: at the entry's first and at each of a batch's elements' first, a branch's either way,
//   a jump's and a switch's target, a callee's first and the row after a call. A unit of work is an instruction
//   executed (R30), and what a straight stretch of them costs, each one's unit and its row's fixed charge, is summed
//   ahead of the run (`stretch_steps`, plans/007-boundary 06 G5) and counted whole as it is entered. So the count may
//   stand past the budget between two places that hold it to one: a CHARGE, a HELD, a `step` row, a call, and the end.
// - PYCO_SCRIPT_VM_HELD at a `step` row and a call, PYCO_SCRIPT_VM_ROUTINE_HELD(trap) in a call's entry, and
//   PYCO_SCRIPT_VM_END_HELD at a return, of the entry's frame alone, so a run returns exactly where its whole count is
//   within its budget: what data owes is taken up (`_charge_owed`) and the count is held to the budget.
// - PYCO_SCRIPT_VM_ENTERED(stopped, function) where an entry, or a batch's next element, has counted its own step:
//   what the call and what its host gives it cost (`_charge_entered`), held before it runs, `stopped` past the budget.
// - PYCO_SCRIPT_VM_TURN(plain): a batch's next element here is always `_next_element`, which counts.
// - PYCO_SCRIPT_VM_HOST_CALLED and PYCO_SCRIPT_VM_HOST_RETURNED around a function of the host's: what it makes for the
//   script owes its bytes beside its blocks; then what crossed is charged. Its own time is not (G9).
// - PYCO_SCRIPT_VM_FAR(from, size, at) where an element is read or written at `at`, in a block, or a part of one, that
//   begins at `from` and has `size` bytes: past FAR_BLOCK its page is looked for among the last ones read, and owed
//   where it isn't one of them (`_far_read`, G7). PYCO_SCRIPT_VM_FAR_ELEMENT(header, stride, at) is the same of an
//   array's element, by its storage's room, so a slice's is its array's and one that grows in place stays the block it
//   was. PYCO_SCRIPT_VM_FREED(pointer, bytes) where a block goes that the counting allocators don't see.
// - PYCO_SCRIPT_VM_OWED_UNITS(name) and PYCO_SCRIPT_VM_OWE(name, per_1024) in a routine that has no trap to give and
//   that any row may reach (`_walk_counts`, a record's counts retained or released): its units, added by UNITS_ADD, are
//   owed once at its end, into the count the next HELD charges with the blocks made (AQ517). Its work is bounded
//   by 18's memory, whose words it walks, as kind C's is. A record that is itself one counted value is counted where it
//   stands, with no walk, and owes one unit there (`_count_record`, AQ660).
// - PYCO_SCRIPT_VM_OWED_BEFORE(name) and PYCO_SCRIPT_VM_OWED_CHARGED(name, element) around the counts a routine makes
//   of elements charged by their number already: what each count made where it stands owes is taken back, so none is
//   paid twice.
// - PYCO_SCRIPT_VM_RUN_ALLOCATOR: what gave a block of the run's, whatever counts in front of it, for what stands past
//   the entry; and PYCO_SCRIPT_VM_BLOCKS_OF(allocator) and PYCO_SCRIPT_VM_BLOCKS_AGAIN around the release of one that
//   `allocator` gave.
// - PYCO_SCRIPT_VM_UNPLACED(found, pc) before a trap's range is held to have been found: the row at `pc` may have none,
//   since a program that wasn't compiled for work budgets has no place for one that only they end a run at (06 B6).
// - PYCO_SCRIPT_VM_AT_ONCE(holds) where a round may do the rows after its step too (plans/008-speed 04 U3, U4): never
//   in the charging VM, whose work may end at each.
// In the run's VM each is empty, or the run's own word, and its arguments are never evaluated.
// PYCO_SCRIPT_VM_ARRIVAL_COUNT(steps) is a test's own (tests/differential/each_row.cpp), beside its own
// PYCO_SCRIPT_VM_COUNT, and empty in the library. So is PYCO_SCRIPT_VM_PASSED(name): the row at `pc`, which the one
// that ran did the work of, a loop's round its header's `step` (plans/008-speed 01 C1).
#if !defined(PYCO_SCRIPT_VM_ARRIVAL_COUNT)
#define PYCO_SCRIPT_VM_ARRIVAL_COUNT(steps)
#endif
#if !defined(PYCO_SCRIPT_VM_PASSED)
#define PYCO_SCRIPT_VM_PASSED(name)
#endif
#if PYCO_SCRIPT_VM_CHARGING
#define PYCO_SCRIPT_VM_CHARGE(units)              \
    if (!_worked(context, (units))) [[unlikely]] \
    {                                             \
        goto _budget_trapped;                     \
    }
#define PYCO_SCRIPT_VM_ROUTINE_CHARGE(units, trap) \
    if (!_worked(context, (units))) [[unlikely]]  \
    {                                              \
        return trap;                               \
    }
#define PYCO_SCRIPT_VM_OPERATION_UNITS(name) \
    uint64_t name = 0;                       \
    uint64_t pyco_script_settled_##name = 0;
#define PYCO_SCRIPT_VM_UNITS_PARAMETER(name) , uint64_t *name
#define PYCO_SCRIPT_VM_UNITS_ARGUMENT(pointer) , pointer
#define PYCO_SCRIPT_VM_UNITS_ADD(name, units) name = saturated_sum(name, (units));
#define PYCO_SCRIPT_VM_ROUTINE_SETTLE(name, per_1024, trap)                                                              \
    PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(name, (per_1024)) - steps_of(pyco_script_settled_##name, (per_1024)), trap) \
    pyco_script_settled_##name = name;
#define PYCO_SCRIPT_VM_ROUTINE_COUNT(name, units, per_1024, trap) \
    PYCO_SCRIPT_VM_UNITS_ADD(name, units)                         \
    PYCO_SCRIPT_VM_ROUTINE_SETTLE(name, per_1024, trap)
#define PYCO_SCRIPT_VM_ORDER_MEMBERS \
    uint64_t bytes;                  \
    vm::counter_t *counter;
#define PYCO_SCRIPT_VM_ORDER_FIELDS(context) , .bytes = 0, .counter = (context)->counter
#define PYCO_SCRIPT_VM_ORDER_COUNT(order, units, per_1024) \
    (order)->counter->work = saturated_sum((order)->counter->work, steps_added(&(order)->bytes, (units), (per_1024)));
#define PYCO_SCRIPT_VM_ENTRY_HOLD(trap)                                          \
    if (context->counter->work > context->counter->work_budget) [[unlikely]] \
    {                                                                            \
        trap = bytecode::trap_t::budget_exhausted;                               \
    }
#define PYCO_SCRIPT_VM_STRETCHES                                              \
    const uintptr_t stretches = bytecode::stretch_bias(context->program); \
    vm::counter_t *const counter = context->counter;
#define PYCO_SCRIPT_VM_ARRIVED                               \
    counter->work += bytecode::stretch_steps(stretches, pc); \
    PYCO_SCRIPT_VM_ARRIVAL_COUNT(bytecode::stretch_steps(stretches, pc))
#define PYCO_SCRIPT_VM_HELD                                                         \
    if (counter->owed != 0 || counter->work > counter->work_budget) [[unlikely]] \
    {                                                                               \
        PYCO_SCRIPT_VM_CHARGE(_charge_owed(context))                                \
    }
#define PYCO_SCRIPT_VM_ROUTINE_HELD(trap) PYCO_SCRIPT_VM_ROUTINE_CHARGE(_charge_owed(context), trap)
#define PYCO_SCRIPT_VM_END_HELD    \
    if (frame->call == nullptr)    \
    {                              \
        PYCO_SCRIPT_VM_HELD        \
    }
#define PYCO_SCRIPT_VM_ENTERED(stopped, function) stopped = stopped || !_worked(context, _charge_entered(context, (function)));
#define PYCO_SCRIPT_VM_TURN(plain) (PYCO_SCRIPT_UNUSED(plain), _next_element)
#define PYCO_SCRIPT_VM_HOST_CALLED context->counter->hosted = true;
#define PYCO_SCRIPT_VM_HOST_RETURNED  \
    context->counter->hosted = false; \
    _far_forgotten(context->counter); \
    PYCO_SCRIPT_VM_OWE(1, CHARGES.host_called) \
    PYCO_SCRIPT_VM_OWE(_charge_crossed(context, callee), CHARGES.byte)
#define PYCO_SCRIPT_VM_FAR(from, size, at)                                                                                                         \
    if ((size) > FAR_BLOCK && reinterpret_cast<uintptr_t>(at) - context->counter->near >= context->counter->near_bytes) [[unlikely]]                                   \
    {                                                                                                                                              \
        _far_read(context, reinterpret_cast<uintptr_t>(from), (size), reinterpret_cast<uintptr_t>(at));                                            \
    }
#define PYCO_SCRIPT_VM_FAR_ELEMENT(header, stride, at)                                                                              \
    {                                                                                                                              \
        const bytecode::array_header_t *pyco_script_storage = (header)->owner != nullptr ? (header)->owner : (header);             \
        PYCO_SCRIPT_VM_FAR(pyco_script_storage->elements, uint64_t{pyco_script_storage->capacity} * (stride), (at))                \
    }
#define PYCO_SCRIPT_VM_FREED(pointer, bytes) _far_freed(context->counter, (pointer), (bytes));
#define PYCO_SCRIPT_VM_OWED_UNITS(name) uint64_t name = 0;
#define PYCO_SCRIPT_VM_OWE(name, per_1024) _owe(context->counter, name, (per_1024));
#define PYCO_SCRIPT_VM_OWED_BEFORE(name) uint64_t name = context->counter->owed;
#define PYCO_SCRIPT_VM_OWED_CHARGED(name, element) _owed_charged(context, (element), name);
// What a block of the run's counts toward 18's memory limit (AQ664), here by its element's size and a fixed number for
// the block; in the run's VM, whose contexts hold no count, its room alone, a register the site has already.
#define PYCO_SCRIPT_VM_STRING_COUNT(room) string_counted(room)
#define PYCO_SCRIPT_VM_ARRAY_COUNT(room, stride) array_counted((room), (stride))
#define PYCO_SCRIPT_VM_MAP_COUNT(room, key, value) map_counted((room), _stride(context->program, (key)), _stride(context->program, (value)))
// The allocator a counted block comes from, the context's own when `kept`: here one that counts nothing more.
#define PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept) ((kept) ? context->allocator : &context->counter->storing)
#define PYCO_SCRIPT_VM_RUN_ALLOCATOR context->counter->inner
#define PYCO_SCRIPT_VM_UNPLACED(found, pc) found = found || bytecode::ends_by_work_at(pc);
#define PYCO_SCRIPT_VM_BLOCKS_OF(allocator) const allocator_t *pyco_script_inner = _blocks_of(context->counter, (allocator));
#define PYCO_SCRIPT_VM_BLOCKS_AGAIN PYCO_SCRIPT_UNUSED(_blocks_of(context->counter, pyco_script_inner));
#define PYCO_SCRIPT_VM_AT_ONCE(holds) (false && (holds))
#endif
#if !PYCO_SCRIPT_VM_CHARGING
#define PYCO_SCRIPT_VM_CHARGE(units)
#define PYCO_SCRIPT_VM_ROUTINE_CHARGE(units, trap)
#define PYCO_SCRIPT_VM_OPERATION_UNITS(name)
#define PYCO_SCRIPT_VM_UNITS_PARAMETER(name)
#define PYCO_SCRIPT_VM_UNITS_ARGUMENT(pointer)
#define PYCO_SCRIPT_VM_UNITS_ADD(name, units)
#define PYCO_SCRIPT_VM_ROUTINE_SETTLE(name, per_1024, trap)
#define PYCO_SCRIPT_VM_ROUTINE_COUNT(name, units, per_1024, trap)
#define PYCO_SCRIPT_VM_ORDER_MEMBERS
#define PYCO_SCRIPT_VM_ORDER_FIELDS(context)
#define PYCO_SCRIPT_VM_ORDER_COUNT(order, units, per_1024)
#define PYCO_SCRIPT_VM_ENTRY_HOLD(trap)
#define PYCO_SCRIPT_VM_STRETCHES
#define PYCO_SCRIPT_VM_ARRIVED
#define PYCO_SCRIPT_VM_HELD
#define PYCO_SCRIPT_VM_ROUTINE_HELD(trap)
#define PYCO_SCRIPT_VM_END_HELD
#define PYCO_SCRIPT_VM_ENTERED(stopped, function)
#define PYCO_SCRIPT_VM_TURN(plain) plain ? _next_plainly : _next_element
#define PYCO_SCRIPT_VM_HOST_CALLED
#define PYCO_SCRIPT_VM_HOST_RETURNED
#define PYCO_SCRIPT_VM_FAR(from, size, at)
#define PYCO_SCRIPT_VM_FAR_ELEMENT(header, stride, at)
#define PYCO_SCRIPT_VM_FREED(pointer, bytes)
#define PYCO_SCRIPT_VM_OWED_UNITS(name)
#define PYCO_SCRIPT_VM_OWE(name, per_1024)
#define PYCO_SCRIPT_VM_OWED_BEFORE(name)
#define PYCO_SCRIPT_VM_OWED_CHARGED(name, element)
#define PYCO_SCRIPT_VM_STRING_COUNT(room) room
#define PYCO_SCRIPT_VM_ARRAY_COUNT(room, stride) room
#define PYCO_SCRIPT_VM_MAP_COUNT(room, key, value) room
#define PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept) ((kept) ? context->allocator : context->run_allocator)
#define PYCO_SCRIPT_VM_RUN_ALLOCATOR context->run_allocator
#define PYCO_SCRIPT_VM_UNPLACED(found, pc)
#define PYCO_SCRIPT_VM_BLOCKS_OF(allocator)
#define PYCO_SCRIPT_VM_BLOCKS_AGAIN
#define PYCO_SCRIPT_VM_AT_ONCE(holds) (holds)
#endif

// _execute starts on a 64-byte boundary, a cache line, so every handler's offset in it is fixed by its own code alone:
// where the link places it then moves no branch target inside it. (AQ340: 005/10-2's parsers moved it by 56 bytes, its
// handlers' instructions unchanged.) In the computed goto's build -falign-functions=64 aligns every function of this
// file (006/01-2c, CMakeLists.txt), so this attribute changes nothing there, and dispatch_check.py holds the start by
// the option. The switch's build has the attribute alone; MSVC has no alignment for one function, so there it is none.
#if defined(_MSC_VER)
#define PYCO_SCRIPT_VM_EXECUTE_ALIGNED
#else
#define PYCO_SCRIPT_VM_EXECUTE_ALIGNED __attribute__((aligned(64)))
#endif

// Keeps the parameters of a function of this file as they are written, whatever its body reads of them.
#if defined(_MSC_VER)
#define PYCO_SCRIPT_VM_AS_WRITTEN
#else
#define PYCO_SCRIPT_VM_AS_WRITTEN __attribute__((used))
#endif

namespace pyco_script
{
    namespace vm
    {
        using bytecode::format_t;
        using bytecode::opcode_t;
        using bytecode::page_t;
        using bytecode::type_class_t;
        namespace _evaluations = bytecode::_evaluations;
        namespace _kinds = bytecode::_kinds;
#if PYCO_SCRIPT_VM_CHARGING
        // The charging VM's every definition (vm_charging.h), vm.h's types taken from the namespace around it.
        namespace charging
        {
#endif

        // ---- the operations, by the row's columns -------------------------------------------------------------------
        // Each mirrors core's evaluator (core/evaluate.cpp) case for case, at compile time: the row's kind is the C
        // type its operands are read as, through core::from_bits, and its result is written back through core::to_bits.

        template <core::scalar_kind_t K>
        struct _type_of_t;

        template <>
        struct _type_of_t<core::scalar_kind_t::boolean>
        {
            using type = bool;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::int8>
        {
            using type = int8_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::int16>
        {
            using type = int16_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::int32>
        {
            using type = int32_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::int64>
        {
            using type = int64_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::uint8>
        {
            using type = uint8_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::uint16>
        {
            using type = uint16_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::uint32>
        {
            using type = uint32_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::uint64>
        {
            using type = uint64_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::float32>
        {
            using type = float32_t;
        };

        template <>
        struct _type_of_t<core::scalar_kind_t::float64>
        {
            using type = float64_t;
        };

        template <core::scalar_kind_t K>
        using _type_of = typename _type_of_t<K>::type;

        constexpr bool _is_comparison(core::operation_t operation)
        {
            using enum core::operation_t;
            return operation == equal || operation == not_equal || operation == less || operation == less_equal || operation == greater || operation == greater_equal;
        }

        constexpr bool _is_conversion(core::operation_t operation)
        {
            using enum core::operation_t;
            return operation == convert || operation == saturating_convert || operation == wrapping_convert || operation == bit_cast;
        }

        template <core::operation_t E, typename T>
        static inline bool _holds(T first, T second)
        {
            using enum core::operation_t;
            if constexpr (E == equal)
            {
                return first == second;
            }
            else if constexpr (E == not_equal)
            {
                return first != second;
            }
            else if constexpr (E == less)
            {
                return first < second;
            }
            else if constexpr (E == less_equal)
            {
                return first <= second;
            }
            else if constexpr (E == greater)
            {
                return first > second;
            }
            else
            {
                static_assert(E == greater_equal, "a comparison");
                return first >= second;
            }
        }

        // An operator or function of two values of one type that never traps; `&`, `|` and `^` through the unsigned
        // type, as the evaluator computes them.
        template <core::operation_t E, typename T>
        static inline T _total(T first, T second)
        {
            using enum core::operation_t;
            if constexpr (E == bit_and || E == bit_or || E == bit_xor)
            {
                using unsigned_t = typename core::scalar_traits_t<T>::unsigned_t;
                unsigned_t left = static_cast<unsigned_t>(first);
                unsigned_t right = static_cast<unsigned_t>(second);
                if constexpr (E == bit_and)
                {
                    return static_cast<T>(static_cast<unsigned_t>(left & right));
                }
                else if constexpr (E == bit_or)
                {
                    return static_cast<T>(static_cast<unsigned_t>(left | right));
                }
                else
                {
                    return static_cast<T>(static_cast<unsigned_t>(left ^ right));
                }
            }
            else if constexpr (E == minimum)
            {
                return core::minimum(first, second);
            }
            else if constexpr (E == maximum)
            {
                return core::maximum(first, second);
            }
            else if constexpr (E == wrapping_add)
            {
                return core::wrapping_add(first, second);
            }
            else if constexpr (E == wrapping_subtract)
            {
                return core::wrapping_subtract(first, second);
            }
            else if constexpr (E == wrapping_multiply)
            {
                return core::wrapping_multiply(first, second);
            }
            else if constexpr (E == saturating_add)
            {
                return core::saturating_add(first, second);
            }
            else if constexpr (E == saturating_subtract)
            {
                return core::saturating_subtract(first, second);
            }
            else
            {
                static_assert(E == saturating_multiply, "an operation of two values that never traps");
                return core::saturating_multiply(first, second);
            }
        }

        // A `float32`'s register is worked on whole, as two float lanes, where the compiler has them (core/lanes.h,
        // plans/008-speed 06 W14). The build that dispatches by a switch, the one for a compiler without GNU's
        // extensions, takes the scalar form, so both are built and run by the same cases. Only the rows that gained by
        // it, beside another as much as by itself (W22), take it: a load, a store, a comparison and a conversion are as
        // they were.
#if PYCO_SCRIPT_FLOAT_LANES && !PYCO_SCRIPT_VM_SWITCH_DISPATCH
        using _floats_t = core::float32_lanes_t;
#else
        using _floats_t = core::float32_scalars_t;
#endif

        // A `float32` read from its register by its own 4 bytes, the lower ones, so a float's load takes it.
        static inline float32_t _float32_in(const uint64_t *held)
        {
            float32_t value = 0.0f;
            memcpy(&value, held, sizeof(value));
            return value;
        }

        constexpr bool _is_float_operator(core::operation_t evaluation)
        {
            return evaluation == core::operation_t::add || evaluation == core::operation_t::subtract || evaluation == core::operation_t::multiply || evaluation == core::operation_t::divide;
        }

        // `a = b op c` of two `float32`s.
        template <core::operation_t E>
        static inline uint64_t _float32_binary(uint64_t first, uint64_t second)
        {
            using enum core::operation_t;
            static_assert(_is_float_operator(E), "an operator of two floats");
            if constexpr (E == add)
            {
                return _floats_t::add(first, second);
            }
            else if constexpr (E == subtract)
            {
                return _floats_t::subtract(first, second);
            }
            else if constexpr (E == multiply)
            {
                return _floats_t::multiply(first, second);
            }
            else
            {
                return _floats_t::divide(first, second);
            }
        }

        // `a = op b` of a `float32` that gives one.
        template <core::operation_t E>
        static inline uint64_t _float32_unary(uint64_t only)
        {
            using enum core::operation_t;
            if constexpr (E == negate)
            {
                return _floats_t::negate(only);
            }
            else if constexpr (E == absolute)
            {
                return _floats_t::absolute(only);
            }
            else if constexpr (E == math_floor)
            {
                return _floats_t::floor(only);
            }
            else if constexpr (E == math_ceil)
            {
                return _floats_t::ceil(only);
            }
            else if constexpr (E == math_trunc)
            {
                return _floats_t::trunc(only);
            }
            else if constexpr (E == math_round)
            {
                return _floats_t::round(only);
            }
            else
            {
                static_assert(E == math_sqrt, "an operation of one float");
                return _floats_t::square_root(only);
            }
        }

        // `a = b op c` of the row's kind: a comparison's bool, a checked operator's result or trap, or a total one's.
        template <core::operation_t E, core::scalar_kind_t K>
        static inline core::scalar_trap_t _binary(uint64_t first_bits, uint64_t second_bits, uint64_t *result)
        {
            using enum core::operation_t;
            using T = _type_of<K>;
            if constexpr (K == core::scalar_kind_t::int32 && (E == add || E == subtract || E == multiply))
            {
                // A register holds an int32 as its 64 bits (R1's 9), in which the exact result fits.
                const int64_t one = static_cast<int64_t>(first_bits);
                const int64_t other = static_cast<int64_t>(second_bits);
                const int64_t exact = E == add ? one + other : E == subtract ? one - other : one * other;
                if (exact != static_cast<int32_t>(exact))
                {
                    return core::scalar_trap_t::integer_overflow;
                }
                *result = static_cast<uint64_t>(exact);
                return core::scalar_trap_t::none;
            }
            if constexpr (K == core::scalar_kind_t::float32 && _is_float_operator(E))
            {
                *result = _float32_binary<E>(first_bits, second_bits);
                return core::scalar_trap_t::none;
            }
            if constexpr (K == core::scalar_kind_t::float32 && (E == minimum || E == maximum))
            {
                *result = E == minimum ? _floats_t::minimum(first_bits, second_bits) : _floats_t::maximum(first_bits, second_bits);
                return core::scalar_trap_t::none;
            }
            T first = core::from_bits<T>(first_bits);
            T second = core::from_bits<T>(second_bits);
            if constexpr (_is_comparison(E))
            {
                *result = _holds<E>(first, second) ? 1 : 0;
                return core::scalar_trap_t::none;
            }
            else if constexpr (E == add || E == subtract || E == multiply || E == divide || E == remainder)
            {
                T value = 0;
                core::scalar_trap_t trap = core::scalar_trap_t::none;
                if constexpr (E == add)
                {
                    trap = core::add(first, second, &value);
                }
                else if constexpr (E == subtract)
                {
                    trap = core::subtract(first, second, &value);
                }
                else if constexpr (E == multiply)
                {
                    trap = core::multiply(first, second, &value);
                }
                else if constexpr (E == divide)
                {
                    trap = core::divide(first, second, &value);
                }
                else
                {
                    trap = core::remainder(first, second, &value);
                }
                if (trap == core::scalar_trap_t::none)
                {
                    *result = core::to_bits(value);
                }
                return trap;
            }
            else
            {
                *result = core::to_bits(_total<E>(first, second));
                return core::scalar_trap_t::none;
            }
        }

        // A shift or a rotation of the row's kind by a count of `other`'s, as the evaluator reads it: a shift's count
        // as that C type, and a rotation's signed count by its sign-extended bits, so -1 rotates the other way by one.
        template <core::operation_t E, core::scalar_kind_t K, core::scalar_kind_t O>
        static inline core::scalar_trap_t _count(uint64_t value_bits, uint64_t count_bits, uint64_t *result)
        {
            using enum core::operation_t;
            using T = _type_of<K>;
            using C = _type_of<O>;
            T value = core::from_bits<T>(value_bits);
            if constexpr (E == shift_left || E == shift_right)
            {
                T shifted = 0;
                core::scalar_trap_t trap = E == shift_left ? core::shift_left(value, core::from_bits<C>(count_bits), &shifted) : core::shift_right(value, core::from_bits<C>(count_bits), &shifted);
                if (trap == core::scalar_trap_t::none)
                {
                    *result = core::to_bits(shifted);
                }
                return trap;
            }
            else
            {
                static_assert(E == rotate_left || E == rotate_right, "a shift or a rotation");
                if constexpr (core::scalar_traits_t<C>::is_signed)
                {
                    int64_t count = static_cast<int64_t>(count_bits);
                    *result = core::to_bits(E == rotate_left ? core::rotate_left(value, count) : core::rotate_right(value, count));
                }
                else
                {
                    *result = core::to_bits(E == rotate_left ? core::rotate_left(value, count_bits) : core::rotate_right(value, count_bits));
                }
                return core::scalar_trap_t::none;
            }
        }

        // `a = op(b)`: a unary operator or function of the row's kind, or a conversion to it from `other`'s.
        template <core::operation_t E, core::scalar_kind_t K, core::scalar_kind_t O>
        static inline core::scalar_trap_t _unary(uint64_t bits, uint64_t *result)
        {
            using enum core::operation_t;
            if constexpr (E == logic_not)
            {
                *result = bits != 0 ? 0 : 1;
                return core::scalar_trap_t::none;
            }
            else if constexpr (_is_conversion(E))
            {
                using To = _type_of<K>;
                using From = _type_of<O>;
                From value = core::from_bits<From>(bits);
                if constexpr (E == convert)
                {
                    if constexpr (__is_same(To, bool))
                    {
                        static_assert(__is_same(From, bool), "only a bool converts to bool");
                        *result = bits;
                        return core::scalar_trap_t::none;
                    }
                    else
                    {
                        To converted = 0;
                        core::scalar_trap_t trap = core::convert(value, &converted);
                        if (trap == core::scalar_trap_t::none)
                        {
                            *result = core::to_bits(converted);
                        }
                        return trap;
                    }
                }
                else if constexpr (E == saturating_convert)
                {
                    *result = core::to_bits(core::saturating_convert<To>(value));
                    return core::scalar_trap_t::none;
                }
                else if constexpr (E == wrapping_convert)
                {
                    *result = core::to_bits(core::wrapping_convert<To>(value));
                    return core::scalar_trap_t::none;
                }
                else
                {
                    *result = core::to_bits(core::bit_cast<To>(value));
                    return core::scalar_trap_t::none;
                }
            }
            else
            {
                using T = _type_of<K>;
                if constexpr (K == core::scalar_kind_t::float32)
                {
                    *result = _float32_unary<E>(bits);
                    return core::scalar_trap_t::none;
                }
                T value = core::from_bits<T>(bits);
                if constexpr (E == bit_not)
                {
                    using unsigned_t = typename core::scalar_traits_t<T>::unsigned_t;
                    *result = core::to_bits(static_cast<T>(static_cast<unsigned_t>(~static_cast<unsigned_t>(value))));
                    return core::scalar_trap_t::none;
                }
                else if constexpr (E == negate || E == absolute)
                {
                    T computed = 0;
                    core::scalar_trap_t trap = E == negate ? core::negate(value, &computed) : core::absolute(value, &computed);
                    if (trap == core::scalar_trap_t::none)
                    {
                        *result = core::to_bits(computed);
                    }
                    return trap;
                }
                else if constexpr (E == wrapping_negate)
                {
                    *result = core::to_bits(core::wrapping_negate(value));
                    return core::scalar_trap_t::none;
                }
                else if constexpr (E == math_floor || E == math_ceil || E == math_trunc || E == math_round || E == math_sqrt)
                {
                    // 21's one-instruction functions (09 R6), core/math.h's: the target's instruction where it has one.
                    if constexpr (E == math_floor)
                    {
                        *result = core::to_bits(core::math_floor(value));
                    }
                    else if constexpr (E == math_ceil)
                    {
                        *result = core::to_bits(core::math_ceil(value));
                    }
                    else if constexpr (E == math_trunc)
                    {
                        *result = core::to_bits(core::math_trunc(value));
                    }
                    else if constexpr (E == math_round)
                    {
                        *result = core::to_bits(core::math_round(value));
                    }
                    else
                    {
                        *result = core::to_bits(core::math_sqrt(value));
                    }
                    return core::scalar_trap_t::none;
                }
                else
                {
                    static_assert(E == saturating_negate, "a unary operator or function");
                    *result = core::to_bits(core::saturating_negate(value));
                    return core::scalar_trap_t::none;
                }
            }
        }

        // ---- the handlers' templates, by format ---------------------------------------------------------------------

        // A class of one type, as the type: the class's concrete types are type_t's, one place on.
        constexpr bytecode::type_t _type_of_class(type_class_t type_class)
        {
            return static_cast<bytecode::type_t>(static_cast<uint32_t>(type_class) - 1);
        }

        constexpr bool _is_concrete(type_class_t type_class)
        {
            return type_class != type_class_t::none && static_cast<uint32_t>(type_class) <= static_cast<uint32_t>(type_class_t::float64);
        }

        template <format_t F, page_t P>
        constexpr uint32_t _WORDS = bytecode::_fields(F, P).words;

        // A register field of the first word, `a` or `b`, and `c`: the first word's top byte, or an extended row's
        // second word's low byte, whose other bits are zero (08 R1's 2).
        static inline uint8_t _a(uint32_t word)
        {
            return static_cast<uint8_t>(word >> 8);
        }

        static inline uint8_t _b(uint32_t word)
        {
            return static_cast<uint8_t>(word >> 16);
        }

        template <format_t F, page_t P>
        static inline uint8_t _c(uint32_t word, const uint32_t *pc)
        {
            return bytecode::_fields(F, P).second_is_c ? static_cast<uint8_t>(pc[1]) : static_cast<uint8_t>(word >> 24);
        }

        // ---- vectors (plans/005-data 08 R19, R23) -------------------------------------------------------------------

        // The routine's operation (core/vectors.h) a vector row computes.
        static constexpr core::vector_operation_t _vector_operation(opcode_t row)
        {
            switch (row)
            {
            case opcode_t::vector_subtract:
            case opcode_t::ivector_subtract:
                return core::vector_operation_t::subtract;
            case opcode_t::vector_multiply:
            case opcode_t::ivector_multiply:
                return core::vector_operation_t::multiply;
            case opcode_t::vector_divide:
            case opcode_t::ivector_divide:
                return core::vector_operation_t::divide;
            case opcode_t::ivector_remainder:
                return core::vector_operation_t::remainder;
            case opcode_t::vector_scale:
            case opcode_t::ivector_scale:
                return core::vector_operation_t::scale;
            case opcode_t::vector_divide_scalar:
            case opcode_t::ivector_divide_scalar:
                return core::vector_operation_t::divide_scalar;
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_scalar_divide:
                return core::vector_operation_t::scalar_divide;
            case opcode_t::ivector_remainder_scalar:
                return core::vector_operation_t::remainder_scalar;
            case opcode_t::ivector_scalar_remainder:
                return core::vector_operation_t::scalar_remainder;
            case opcode_t::vector_negate:
            case opcode_t::ivector_negate:
                return core::vector_operation_t::negate;
            case opcode_t::vector_absolute:
            case opcode_t::ivector_absolute:
                return core::vector_operation_t::absolute;
            case opcode_t::vector_minimum:
            case opcode_t::ivector_minimum:
                return core::vector_operation_t::minimum;
            case opcode_t::vector_maximum:
            case opcode_t::ivector_maximum:
                return core::vector_operation_t::maximum;
            default:
                return core::vector_operation_t::add;
            }
        }

        // A vector row of `N` components, by the routine's fixed form: each operand a register's address, a scalar
        // form's `c` a value; an int vector's first trap in component order, nothing written then (R11, Q4).
        template <opcode_t R, uint32_t N>
        static PYCO_SCRIPT_INLINE core::scalar_trap_t _vector_fixed(uint64_t *registers, uint32_t word, uint32_t second)
        {
            constexpr core::vector_operation_t OPERATION = _vector_operation(R);
            void *to = reinterpret_cast<void *>(registers[_a(word)]);
            const void *left = reinterpret_cast<const void *>(registers[_b(word)]);
            uint64_t c = registers[static_cast<uint8_t>(second)];
            const void *right = reinterpret_cast<const void *>(c);
            if constexpr (R == opcode_t::vector_add || R == opcode_t::vector_subtract || R == opcode_t::vector_multiply || R == opcode_t::vector_divide || R == opcode_t::vector_minimum || R == opcode_t::vector_maximum)
            {
                return core::vector_binary<float32_t, N, OPERATION>(left, right, to);
            }
            else if constexpr (R == opcode_t::ivector_add || R == opcode_t::ivector_subtract || R == opcode_t::ivector_multiply || R == opcode_t::ivector_divide || R == opcode_t::ivector_remainder ||
                               R == opcode_t::ivector_minimum || R == opcode_t::ivector_maximum)
            {
                return core::vector_binary<int32_t, N, OPERATION>(left, right, to);
            }
            else if constexpr (R == opcode_t::vector_scale || R == opcode_t::vector_divide_scalar || R == opcode_t::vector_scalar_divide)
            {
                return core::vector_scalar<float32_t, N, OPERATION>(left, _float32_in(&registers[static_cast<uint8_t>(second)]), to);
            }
            else if constexpr (R == opcode_t::ivector_scale || R == opcode_t::ivector_divide_scalar || R == opcode_t::ivector_scalar_divide || R == opcode_t::ivector_remainder_scalar ||
                               R == opcode_t::ivector_scalar_remainder)
            {
                return core::vector_scalar<int32_t, N, OPERATION>(left, core::from_bits<int32_t>(c), to);
            }
            else if constexpr (R == opcode_t::vector_negate || R == opcode_t::vector_absolute)
            {
                return core::vector_unary<float32_t, N, OPERATION>(left, to);
            }
            else if constexpr (R == opcode_t::ivector_negate || R == opcode_t::ivector_absolute)
            {
                return core::vector_unary<int32_t, N, OPERATION>(left, to);
            }
            else if constexpr (R == opcode_t::vector_clamp)
            {
                core::vector_clamp<float32_t, N>(left, right, reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second >> 16)]), to);
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::ivector_clamp)
            {
                core::vector_clamp<int32_t, N>(left, right, reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second >> 16)]), to);
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::vector_equal)
            {
                registers[_a(word)] = core::vector_equal<float32_t, N>(left, right) ? 1 : 0;
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::vector_dot || R == opcode_t::vector_length || R == opcode_t::vector_distance)
            {
                if constexpr (R == opcode_t::vector_dot)
                {
                    registers[_a(word)] = _floats_t::template dot<N>(left, right);
                }
                else if constexpr (R == opcode_t::vector_length)
                {
                    registers[_a(word)] = _floats_t::template length<N>(left);
                }
                else
                {
                    registers[_a(word)] = _floats_t::template distance<N>(left, right);
                }
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::vector_normalize)
            {
                core::vector_normalize<N>(left, to);
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::vector_cross)
            {
                core::vector_cross(left, right, to);
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::vector_to_ivector)
            {
                return core::vector_convert<int32_t, float32_t, N>(left, to);
            }
            else
            {
                static_assert(R == opcode_t::ivector_to_vector, "a vector row");
                return core::vector_convert<float32_t, int32_t, N>(left, to);
            }
        }

        // A matrix's component-wise row of 9 or 16 components (08-2), out of line: the fixed forms of a matrix are long
        // straight-line code, which inlined into a vector row's handler moved the release build's register allocation
        // and sent 280 of 574 dispatches through a copy of pc (R20's bound 24, AQ272's lesson).
        template <opcode_t R>
        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _vector_wide(uint64_t *registers, uint32_t word, uint32_t second)
        {
            return ((second >> 8) & 0xFF) == 9 ? _vector_fixed<R, 9>(registers, word, second) : _vector_fixed<R, 16>(registers, word, second);
        }

        // 15's products and the resize (08-2, R23), out of line likewise, each by the routine's one formula: `a` the
        // destination, `b` the first source, `c` the second; n the matrix's columns, a resize's its destination's.
        template <opcode_t R>
        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _vector_product(uint64_t *registers, uint32_t word, uint32_t second)
        {
            void *to = reinterpret_cast<void *>(registers[_a(word)]);
            const void *first = reinterpret_cast<const void *>(registers[_b(word)]);
            const void *other = reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second)]);
            bool three = ((second >> 8) & 0xFF) == 3;
            if constexpr (R == opcode_t::quaternion_multiply)
            {
                core::quaternion_multiply(first, other, to);
            }
            else if constexpr (R == opcode_t::quaternion_rotate)
            {
                core::quaternion_rotate(first, other, to);
            }
            else if constexpr (R == opcode_t::matrix_vector)
            {
                three ? core::matrix_vector<3>(first, other, to) : core::matrix_vector<4>(first, other, to);
            }
            else if constexpr (R == opcode_t::matrix_multiply)
            {
                three ? core::matrix_multiply<3>(first, other, to) : core::matrix_multiply<4>(first, other, to);
            }
            else
            {
                static_assert(R == opcode_t::matrix_resize, "a product or the resize");
                three ? core::matrix_resize<3, 4>(first, to) : core::matrix_resize<4, 3>(first, to);
            }
            return core::scalar_trap_t::none;
        }

        // A vector row: its count, the second word's second byte, switched on to the fixed form for it, so each
        // length is straight-line code (R23); a swizzle moves its lanes, the third byte, their count the fourth.
        // 21's `math` on a vector or a `quat` (09 R6, R15): core/math.h's routines on the rows' addresses, n the
        // components; `vector_dot`, `vector_length` and `vector_distance` a float32 written to `a`; `vector_math` the
        // function in the second word's top byte, its sources b, c and d as the function takes them (the verifier holds
        // the others zero, and they are never read). Out of `_execute` with every vector row (R8), and out of
        // `_vector_rows` too, a call from its case as 08's products are (AQ309): inlined there, core's routines grew
        // its frame from 0x70 to 0x180 bytes and its stack accesses from 14 to 46, which every vector row's entry paid
        // (`transforms` 1.066 of 47967a8's). tools/verification/handler_check.py holds `_vector_rows`' figures (R18).
        template <opcode_t R>
        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _vector_math(uint64_t *registers, uint32_t word, uint32_t second)
        {
            uint32_t count = (second >> 8) & 0xFF;
            const void *b = reinterpret_cast<const void *>(registers[_b(word)]);
            const void *c = reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second)]);
            if constexpr (R == opcode_t::vector_dot || R == opcode_t::vector_length || R == opcode_t::vector_distance)
            {
                float32_t made = R == opcode_t::vector_dot ? core::vector_dot(count, b, c) : R == opcode_t::vector_length ? core::vector_length(count, b) : core::vector_distance(count, b, c);
                registers[_a(word)] = core::to_bits(made);
            }
            else
            {
                void *to = reinterpret_cast<void *>(registers[_a(word)]);
                if constexpr (R == opcode_t::vector_normalize)
                {
                    core::vector_normalize(count, b, to);
                }
                else if constexpr (R == opcode_t::vector_cross)
                {
                    core::vector_cross(b, c, to);
                }
                else
                {
                    const void *d = reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second >> 16)]);
                    core::math_vector(static_cast<core::math_function_t>(second >> 24), count, b, c, d, to);
                }
            }
            return core::scalar_trap_t::none;
        }

        // 21's matrices' and quaternions' functions (09-4, R26): core/math.h's matrix_math on the row's places, the
        // function in the second word's top byte, `slerp`'s second place c and the angle's or t's float32 in the third
        // byte's register d (the verifier holds them zero where the function takes none, and they are read harmlessly
        // then); `matrix_determinant` a float32 written to `a`. Called from `_vector_rows`' case, never inlined into it
        // (R18, AQ309), so the handler's frame and stack accesses stay its own.
        template <opcode_t R>
        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _matrix_math(uint64_t *registers, uint32_t word, uint32_t second)
        {
            core::matrix_function_t function = static_cast<core::matrix_function_t>(second >> 24);
            const void *b = reinterpret_cast<const void *>(registers[_b(word)]);
            if constexpr (R == opcode_t::matrix_determinant)
            {
                float32_t made = 0.0f;
                core::matrix_math(function, b, nullptr, 0.0f, &made);
                registers[_a(word)] = core::to_bits(made);
            }
            else
            {
                const void *c = reinterpret_cast<const void *>(registers[static_cast<uint8_t>(second)]);
                float32_t scalar = core::from_bits<float32_t>(registers[static_cast<uint8_t>(second >> 16)]);
                core::matrix_math(function, b, c, scalar, reinterpret_cast<void *>(registers[_a(word)]));
            }
            return core::scalar_trap_t::none;
        }

        template <opcode_t R>
        static inline core::scalar_trap_t _vector_row(uint64_t *registers, uint32_t word, uint32_t second)
        {
            if constexpr (R == opcode_t::matrix_math || R == opcode_t::matrix_determinant)
            {
                return _matrix_math<R>(registers, word, second);
            }
            else if constexpr (R == opcode_t::swizzle_read)
            {
                core::vector_swizzle_read(reinterpret_cast<const void *>(registers[_b(word)]), (second >> 16) & 0xFF, second >> 24, reinterpret_cast<void *>(registers[_a(word)]));
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::swizzle_write)
            {
                core::vector_swizzle_write(reinterpret_cast<void *>(registers[_a(word)]), (second >> 16) & 0xFF, second >> 24, reinterpret_cast<const void *>(registers[_b(word)]));
                return core::scalar_trap_t::none;
            }
            else if constexpr (R == opcode_t::quaternion_multiply || R == opcode_t::quaternion_rotate || R == opcode_t::matrix_vector || R == opcode_t::matrix_multiply || R == opcode_t::matrix_resize)
            {
                return _vector_product<R>(registers, word, second);
            }
            else if constexpr (R == opcode_t::vector_math || R == opcode_t::vector_normalize || R == opcode_t::vector_cross || R == opcode_t::vector_dot || R == opcode_t::vector_length ||
                               R == opcode_t::vector_distance)
            {
                return _vector_math<R>(registers, word, second);
            }
            else
            {
                // A `quat`'s and a matrix's component-wise rows over 4, 9 or 16 components (08-2): 9 and 16 out of
                // line, made only for the rows they take, so no handler's own code grows.
                constexpr bool COMPOSITE = R == opcode_t::vector_add || R == opcode_t::vector_subtract || R == opcode_t::vector_scale || R == opcode_t::vector_divide_scalar ||
                                           R == opcode_t::vector_negate || R == opcode_t::vector_equal;
                uint32_t count = (second >> 8) & 0xFF;
                if constexpr (COMPOSITE)
                {
                    if (count > 4) [[unlikely]]
                    {
                        return _vector_wide<R>(registers, word, second);
                    }
                }
                switch (count)
                {
                case 2:
                    return _vector_fixed<R, 2>(registers, word, second);
                case 3:
                    return _vector_fixed<R, 3>(registers, word, second);
                default:
                    return _vector_fixed<R, 4>(registers, word, second); // the verifier holds n to 2, 3 or 4, or 9 and 16 above
                }
            }
        }

        // A jump's target: its offset counts words from the instruction's end (bytecode::target_of), and lands on an
        // instruction's first word of the same function (08 R1's 4).
        static inline const uint32_t *_target(const uint32_t *pc, uint32_t words, uint32_t offset)
        {
            return pc + words + static_cast<int32_t>(offset);
        }

        // A value-writing instruction: abc, abc_count, abcd, ab, ab_immediate and the two loads, `move` among the ab
        // rows. It writes `a` and gives none, or gives the operation's trap. It relies on:
        // - R1's 2: the instruction decodes, so its code is the row's and every bit no field holds is zero;
        // - R1's 5: every register it names is inside its frame, which holds 256 at most;
        // - R1's 6: a load's type is a type, and a constant's index is inside the function's pool;
        // - R1's 7: an immediate, and a pool's constant, are canonical for the type they load as;
        // - R1's 9: every register it reads was written on every path to it, its bits canonical for the row's type,
        //   so `from_bits` reads the value the register holds and no read sees another frame's bits.
        template <format_t F, page_t P, type_class_t R, core::operation_t E, core::scalar_kind_t K, core::scalar_kind_t O>
        static inline core::scalar_trap_t _value(uint32_t word, const uint32_t *pc, uint64_t *registers, const uint64_t *constants)
        {
            uint64_t *written = &registers[_a(word)];
            if constexpr (F == format_t::a_type_immediate)
            {
                // What stands above it is the word's highest byte, over and over (plans/008-speed 04 U12).
                *written = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(_c<F, P>(word, pc)))) << 32 | pc[1];
                return core::scalar_trap_t::none;
            }
            else if constexpr (F == format_t::a_type_constant)
            {
                *written = constants[pc[1]];
                return core::scalar_trap_t::none;
            }
            else if constexpr (E == _evaluations::none)
            {
                static_assert(F == format_t::ab, "`move`: the one value row no evaluation computes");
                *written = registers[_b(word)];
                return core::scalar_trap_t::none;
            }
            else if constexpr (F == format_t::abcd)
            {
                static_assert(E == core::operation_t::clamp, "abcd's one operation");
                const uint64_t value = registers[_b(word)];
                const uint64_t low = registers[_c<F, P>(word, pc)];
                const uint64_t high = registers[static_cast<uint8_t>(pc[1])];
                if constexpr (K == core::scalar_kind_t::float32)
                {
                    *written = _floats_t::minimum(_floats_t::maximum(value, low), high);
                }
                else
                {
                    using T = _type_of<K>;
                    *written = core::to_bits(core::clamp(core::from_bits<T>(value), core::from_bits<T>(low), core::from_bits<T>(high)));
                }
                return core::scalar_trap_t::none;
            }
            else if constexpr (F == format_t::abc_count)
            {
                return _count<E, K, O>(registers[_b(word)], registers[_c<F, P>(word, pc)], written);
            }
            else if constexpr (F == format_t::abc)
            {
                return _binary<E, K>(registers[_b(word)], registers[_c<F, P>(word, pc)], written);
            }
            else if constexpr (F == format_t::ab_immediate)
            {
                if constexpr (E == core::operation_t::remainder)
                {
                    // Neither 0 nor -1 by the verifier (plans/008-speed 04 U12), so nothing is asked of it.
                    using T = _type_of<K>;
                    *written = core::to_bits(static_cast<T>(core::from_bits<T>(registers[_b(word)]) % core::from_bits<T>(pc[1])));
                    return core::scalar_trap_t::none;
                }
                if constexpr (E == core::operation_t::shift_right)
                {
                    // Under 32 by the verifier (plans/008-speed 04 U13).
                    *written = core::from_bits<_type_of<K>>(registers[_b(word)]) >> pc[1];
                    return core::scalar_trap_t::none;
                }
                else if constexpr (E == core::operation_t::bit_and)
                {
                    *written = registers[_b(word)] & pc[1]; // not below 0 by the verifier, so every type's own bits
                    return core::scalar_trap_t::none;
                }
                else
                {
                    // The row's one concrete type extends its immediate, as the evaluator does.
                    return _binary<E, K>(registers[_b(word)], bytecode::extend(_type_of_class(R), pc[1]), written);
                }
            }
            else
            {
                static_assert(F == format_t::ab, "a value-writing format");
                return _unary<E, K, O>(registers[_b(word)], written);
            }
        }

        // A row of 8 and 16 bits (plans/008-speed 01 L1), of the type its second word names, one of the row's by the
        // verifier (narrow_type); its immediate is canonical for it.
        template <format_t F, core::operation_t E, core::scalar_kind_t K>
        static inline core::scalar_trap_t _narrow_of(uint64_t *registers, uint32_t word, uint32_t second)
        {
            uint64_t *written = &registers[_a(word)];
            uint64_t first = registers[_b(word)];
            if constexpr (F == format_t::narrow_abc)
            {
                return _binary<E, K>(first, registers[static_cast<uint8_t>(second)], written);
            }
            else if constexpr (F == format_t::narrow_abc_count)
            {
                return _count<E, K, core::scalar_kind_t::int64>(first, registers[static_cast<uint8_t>(second)], written);
            }
            else if constexpr (F == format_t::narrow_ab_immediate)
            {
                return _binary<E, K>(first, bytecode::narrow_immediate(static_cast<bytecode::type_t>(K), second), written);
            }
            else
            {
                static_assert(F == format_t::narrow_ab, "a narrow format");
                return _unary<E, K, K>(first, written);
            }
        }

        template <format_t F, type_class_t S, core::operation_t E>
        static inline core::scalar_trap_t _narrow_row(uint64_t *registers, uint32_t word, uint32_t second)
        {
            bytecode::type_t type = static_cast<bytecode::type_t>((second >> 16) & 0xFF);
            if constexpr (S != type_class_t::narrow_unsigned)
            {
                if (type == bytecode::type_t::int8)
                {
                    return _narrow_of<F, E, core::scalar_kind_t::int8>(registers, word, second);
                }
                if (S == type_class_t::narrow_signed || type == bytecode::type_t::int16)
                {
                    return _narrow_of<F, E, core::scalar_kind_t::int16>(registers, word, second);
                }
            }
            if constexpr (S != type_class_t::narrow_signed)
            {
                return type == bytecode::type_t::uint8 ? _narrow_of<F, E, core::scalar_kind_t::uint8>(registers, word, second) : _narrow_of<F, E, core::scalar_kind_t::uint16>(registers, word, second);
            }
        }

        // A narrow row's work, all of them in one routine: no kernel runs one, so `_execute` holds a call of it and
        // none of its 58 forms.
        template <opcode_t R, format_t F, type_class_t S, core::operation_t E>
        static inline core::scalar_trap_t _narrow_case(uint64_t *registers, uint32_t word, uint32_t second)
        {
            if constexpr (bytecode::is_narrow(F))
            {
                return _narrow_row<F, S, E>(registers, word, second);
            }
            else
            {
                PYCO_SCRIPT_UNUSED(registers);
                PYCO_SCRIPT_UNUSED(word);
                PYCO_SCRIPT_UNUSED(second);
                PYCO_SCRIPT_UNREACHABLE();
            }
        }

        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _narrow(opcode_t row, uint64_t *registers, uint32_t word, uint32_t second)
        {
            switch (row)
            {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, ...) \
    case opcode_t::name:                                                                \
        return _narrow_case<opcode_t::name, format_t::format, type_class_t::operands, _evaluations::evaluation>(registers, word, second);
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
            }
            PYCO_SCRIPT_UNREACHABLE();
        }

        // A branch: the comparison of `a` with `b` or with the short immediate, or `a`'s bool, and the next instruction
        // or the target. It relies on R1's 2, 5 and 9 as _value does, and on R1's 4: its target is an instruction's
        // first word in its function. The short immediate is the 16 bits of `b` and `c`, sign-extended for a row of
        // signed operands and zero-extended for the rest, as bytecode::short_immediate extends it.
        template <format_t F, type_class_t S, core::operation_t E, core::scalar_kind_t K>
        static inline const uint32_t *_branch(uint32_t word, const uint32_t *pc, const uint64_t *registers)
        {
            bool holds = false;
            if constexpr (F == format_t::branch_bool || F == format_t::branch_bool_unless)
            {
                holds = registers[_a(word)] != 0;
            }
            else if constexpr (F == format_t::branch_short)
            {
                using T = _type_of<K>;
                uint16_t bits = static_cast<uint16_t>(word >> 16);
                uint64_t immediate = S == type_class_t::signed_integer ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits))) : bits;
                holds = _holds<E>(core::from_bits<T>(registers[_a(word)]), core::from_bits<T>(immediate));
            }
            else
            {
                static_assert(F == format_t::branch_registers || F == format_t::branch_registers_unless, "a branch format");
                using T = _type_of<K>;
                holds = _holds<E>(core::from_bits<T>(registers[_a(word)]), core::from_bits<T>(registers[_b(word)]));
            }
            constexpr bool UNLESS = F == format_t::branch_registers_unless || F == format_t::branch_bool_unless;
            constexpr uint32_t WORDS = _WORDS<F, page_t::primary>;
            return holds != UNLESS ? _target(pc, WORDS, pc[1]) : pc + WORDS;
        }

        // A round's end (plans/008-speed 01 C1): `b`, an int32 as its register holds it, or the 16 bits of `b` and `c`,
        // sign-extended.
        template <format_t F>
        static inline int64_t _round_end(uint32_t word, const uint64_t *registers)
        {
            if constexpr (F == format_t::round_short)
            {
                PYCO_SCRIPT_UNUSED(registers);
                return static_cast<int16_t>(static_cast<uint16_t>(word >> 16));
            }
            else
            {
                static_assert(F == format_t::round_registers, "a round's format");
                return static_cast<int64_t>(registers[_b(word)]);
            }
        }

        // ---- memory (plans/005-data 01 R4, R8, R17) -----------------------------------------------------------------

        // An `int`, a `float` or a uint32, what most fields and elements are: a row that reads or writes one asks for
        // the three, in this order, before any other type (plans/008-speed 04 U11).
        static inline bool _is_int(uint8_t type)
        {
            return type == static_cast<uint8_t>(bytecode::type_t::int32);
        }

        static inline bool _is_float(uint8_t type)
        {
            return type == static_cast<uint8_t>(bytecode::type_t::float32);
        }

        static inline bool _is_uint32(uint8_t type)
        {
            return type == static_cast<uint8_t>(bytecode::type_t::uint32);
        }

        static inline uint64_t _load_int(const uint8_t *at)
        {
            int32_t value = 0;
            memcpy(&value, at, sizeof(value));
            return static_cast<uint64_t>(static_cast<int64_t>(value));
        }

        static inline uint64_t _load_unsigned(const uint8_t *at)
        {
            uint32_t value = 0;
            memcpy(&value, at, sizeof(value));
            return value;
        }

        // A field's bits, read at `at` as its type, which the verifier holds to the field's (R17), into the canonical
        // bits a register of the type holds: a signed type's sign-extended, the rest zero-extended.
        static PYCO_SCRIPT_INLINE uint64_t _load_field(const uint8_t *at, uint8_t type)
        {
            if (_is_int(type)) [[likely]]
            {
                return _load_int(at);
            }
            if (_is_float(type) || _is_uint32(type)) [[likely]]
            {
                return _load_unsigned(at);
            }
            switch (static_cast<bytecode::type_t>(type))
            {
            case bytecode::type_t::boolean:
            case bytecode::type_t::uint8:
                return *at;
            case bytecode::type_t::int8:
                return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(*at)));
            case bytecode::type_t::int16:
            {
                int16_t value = 0;
                memcpy(&value, at, sizeof(value));
                return static_cast<uint64_t>(static_cast<int64_t>(value));
            }
            case bytecode::type_t::uint16:
            {
                uint16_t value = 0;
                memcpy(&value, at, sizeof(value));
                return value;
            }
            case bytecode::type_t::int32:
            {
                int32_t value = 0;
                memcpy(&value, at, sizeof(value));
                return static_cast<uint64_t>(static_cast<int64_t>(value));
            }
            case bytecode::type_t::uint32:
            case bytecode::type_t::float32:
            {
                uint32_t value = 0;
                memcpy(&value, at, sizeof(value));
                return value;
            }
            case bytecode::type_t::int64:
            case bytecode::type_t::uint64:
            case bytecode::type_t::float64:
            case bytecode::type_t::address:
                break;
            }
            uint64_t value = 0;
            memcpy(&value, at, sizeof(value));
            return value;
        }

        // A register's canonical bits written to a field of its type: the type's width of them, the low bytes first on
        // every target M3 builds (D18). By its width and not by a copy of so many bytes, which is a call: a handler
        // that stores one calls nothing for it.
        static PYCO_SCRIPT_INLINE void _store_field(uint8_t *at, uint8_t type, uint64_t bits)
        {
            if (_is_int(type) || _is_float(type) || _is_uint32(type)) [[likely]]
            {
                memcpy(at, &bits, 4);
                return;
            }
            switch (bytecode::scalar_shift(static_cast<bytecode::type_t>(type)))
            {
            case 0:
                memcpy(at, &bits, 1);
                break;
            case 1:
                memcpy(at, &bits, 2);
                break;
            case 2:
                memcpy(at, &bits, 4);
                break;
            default:
                memcpy(at, &bits, 8);
                break;
            }
        }

        // Where the element `index` of scalars of `type` stands.
        template <typename byte_t>
        static inline byte_t *_element_at(byte_t *elements, uint64_t index, uint8_t type)
        {
            return elements + (index << bytecode::scalar_shift(static_cast<bytecode::type_t>(type)));
        }

        // An element of scalars of `type`, read and written as a field is.
        static inline uint64_t _load_element_of(const uint8_t *elements, uint64_t index, uint8_t type)
        {
            if (_is_int(type)) [[likely]]
            {
                return _load_int(elements + index * sizeof(int32_t));
            }
            if (_is_float(type) || _is_uint32(type)) [[likely]]
            {
                return _load_unsigned(elements + index * sizeof(uint32_t));
            }
            return _load_field(_element_at(elements, index, type), type);
        }

        static inline void _store_element_of(uint8_t *elements, uint64_t index, uint8_t type, uint64_t bits)
        {
            if (_is_int(type) || _is_float(type) || _is_uint32(type)) [[likely]]
            {
                memcpy(elements + index * sizeof(int32_t), &bits, 4);
                return;
            }
            // A byte's here as well, not by _store_field: behind the question of the array's holders, an acquire, the
            // way there and back is what a loop that fills an array of `bool` waits for (008/06 W19, `sieve`).
            if (bytecode::scalar_size(static_cast<bytecode::type_t>(type)) == 1) [[likely]]
            {
                elements[index] = static_cast<uint8_t>(bits);
                return;
            }
            _store_field(_element_at(elements, index, type), type, bits);
        }

        // Whether two scalar fields of `type` are equal: a float's by IEEE, -0.0 equal to 0.0 and a NaN to nothing
        // (11 "Equality"); any other's by its bits.
        static inline bool _fields_equal(const uint8_t *left, const uint8_t *right, uint32_t type)
        {
            uint64_t first = _load_field(left, static_cast<uint8_t>(type));
            uint64_t second = _load_field(right, static_cast<uint8_t>(type));
            if (type == static_cast<uint32_t>(bytecode::type_t::float32))
            {
                return core::from_bits<float32_t>(first) == core::from_bits<float32_t>(second);
            }
            if (type == static_cast<uint32_t>(bytecode::type_t::float64))
            {
                return core::from_bits<float64_t>(first) == core::from_bits<float64_t>(second);
            }
            return first == second;
        }

        // ---- strings (plans/005-data 05) ----------------------------------------------------------------------------
        //
        // A string's word points at its header, the program's in its block or the run's from the context's allocator
        // (R13), or is 0 for "". A copy retains what it writes before it releases what it overwrites (R3), so `a = a`
        // keeps its string; a frame's counted slots are zeroed as it enters and released as it returns, and at a trap
        // every frame's are (R11).

        static bytecode::string_header_t *_text(uint64_t word)
        {
            return reinterpret_cast<bytecode::string_header_t *>(static_cast<uintptr_t>(word));
        }

        static uint32_t _text_length(uint64_t word)
        {
            return word == 0 ? 0 : _text(word)->length;
        }

        static uint8_t *_text_bytes(uint64_t word)
        {
            return reinterpret_cast<uint8_t *>(_text(word) + 1);
        }

        static uint64_t _word_at(const uint8_t *at)
        {
            uint64_t word = 0;
            memcpy(&word, at, sizeof(word));
            return word;
        }

        static void _set_word(uint8_t *at, uint64_t word)
        {
            memcpy(at, &word, sizeof(word));
        }

        // ---- the compile-time count (plans/006-abstraction 04 R6) ---------------------------------------------------
        //
        // A constant's run counts what it makes (counter_t). Each allocation of storage the count covers goes through
        // one of these, out of line, where the site called its allocator before: a handler calls one function in
        // place of another, and the counter is read inside it alone, never in a primary handler's straight line (R6;
        // handler_check.py holds each handler's calls, spills and adrps). With no counter, each is its allocator's
        // call.

        // Charges `units` to the count, the context's own storage when `kept`: false, `past` set, past its limit.
        static bool _charge(counter_t *counter, uint64_t units, bool kept)
        {
            uint64_t held = counter->base + counter->used + counter->kept;
            if (held > counter->limit || units > counter->limit - held)
            {
                counter->past = true;
                return false;
            }
            (kept ? counter->kept : counter->used) += units;
            return true;
        }

        static void _give_back(counter_t *counter, uint64_t units, bool kept)
        {
            uint64_t &charged = kept ? counter->kept : counter->used;
            PYCO_SCRIPT_ASSERT(units <= charged, "a count given back as it was charged (R6)");
            charged -= units;
        }

#if PYCO_SCRIPT_VM_CHARGING
        // What the run owes since it was last settled (AQ517), in 1024ths of a step: `units` at `per_1024` more. Its
        // one writer but `run`, which sets it to none, `_charge_owed`, which settles it, and `_owed_charged`.
        static void _owe(vm::counter_t *counter, uint64_t units, uint64_t per_1024)
        {
            counter->owed = saturated_sum(counter->owed, saturated_product(units, per_1024));
        }

        // `units` of work more, and whether the count is within its budget. One that passes it is counted too, so the
        // count then says so to every charge after it, as a step past its budget does (06 B2).
        static PYCO_SCRIPT_INLINE bool _worked(const context_t *context, uint64_t units)
        {
            vm::counter_t *counter = context->counter;
            counter->work = saturated_sum(counter->work, units);
            return counter->work <= counter->work_budget;
        }

        static uint64_t _work_left(const context_t *context)
        {
            return context->counter->work_budget > context->counter->work ? context->counter->work_budget - context->counter->work : 0;
        }

        // Whether a record is itself one counted value, a string, an array, a map or an interface, which
        // `_count_record` counts where it stands, with no walk (AQ660).
        static bool _counts_standing(const context_t *context, uint32_t record)
        {
            switch (bytecode::record_counting(context->program, record))
            {
            case bytecode::counting_t::string:
            case bytecode::counting_t::array:
            case bytecode::counting_t::map:
            case bytecode::counting_t::interface:
                return true;
            case bytecode::counting_t::none:
            case bytecode::counting_t::walked:
                return false;
            }
            return false;
        }

        // The counts of elements of `element` retained since `before` was owed, already charged by their number:
        // nothing owed for them again, where each is one counted value; a walked element's visits stay owed.
        static void _owed_charged(const context_t *context, uint32_t element, uint64_t before)
        {
            if (element >= bytecode::RECORD_BASE && _counts_standing(context, element - bytecode::RECORD_BASE))
            {
                context->counter->owed = before;
            }
        }

        // R30's block made: a constant's run allocates through its counter's `counting`, which forwards each call to
        // the run's allocator (`inner`) through core and owes each block it gives, new or grown; a refused one is not
        // counted. `run` puts it in front of the run's allocator. What reaches it is an operation's own scratch, a
        // sort's, an equality walk's or a text's while it is written, so it counts the block's bytes while the
        // operation holds it (AQ664); a value's block is counted by its site in the language's terms and comes here
        // through `storing`, whose functions count nothing more. A slice's header, 32 bytes, counts here by its own.
        // While a function of the host's runs (`hosted`), what comes here is what it makes for the script, whose bytes
        // no row has charged: they are owed with the block (plans/007-boundary 06 B8).
        static void _block_made(vm::counter_t *counter)
        {
            _owe(counter, 1, CHARGES.block_made);
        }

        // No block known by where it stands any longer: a host's function may have freed one and made another there.
        static void _far_forgotten(vm::counter_t *counter)
        {
            counter->near_bytes = 0;
            if (counter->far != nullptr && *counter->far != nullptr)
            {
                (*counter->far)->count = 0;
            }
        }

        // The large blocks that stood in what is freed, or moved, `bytes` from `pointer`, known no longer.
        static void _far_freed(vm::counter_t *counter, const void *pointer, uint64_t bytes)
        {
            if (bytes <= FAR_BLOCK || counter->far == nullptr || *counter->far == nullptr) [[likely]]
            {
                return;
            }
            vm::far_pages_t *far = *counter->far;
            for (uint32_t index = far->count; index > 0; index--)
            {
                if (far->blocks[index - 1].from - reinterpret_cast<uintptr_t>(pointer) < bytes)
                {
                    far->blocks[index - 1] = far->blocks[--far->count];
                }
            }
            counter->near_bytes = 0;
        }

        // The table of the pages that a run reads of large blocks, made of the context's allocator as the first run to
        // count begins; false where that refused it, which ends the run as any refused allocation does. A read has no
        // way to end one, and a large block may come from the program or the host, with none made in the run (AQ792).
        static bool _hold_pages(const context_t *context)
        {
            vm::far_pages_t **far = context->counter->far;
            if (far != nullptr && *far == nullptr)
            {
                *far = static_cast<vm::far_pages_t *>(core::allocate(context->allocator, sizeof(vm::far_pages_t), alignof(vm::far_pages_t)));
                if (*far != nullptr)
                {
                    memset(*far, 0, sizeof(**far));
                }
            }
            return far == nullptr || *far != nullptr;
        }

        // A read, or a write, at `at` of a large block, past the page of the last one: its page looked for in the
        // table, and owed as one far away where it isn't there, which holds it then. Called as it is written: given the
        // counter in the context's place, as a compiler may do, its callers' rows are laid out otherwise than the
        // charges were recorded on.
        static PYCO_SCRIPT_NOINLINE PYCO_SCRIPT_VM_AS_WRITTEN void _far_read(const context_t *context, uintptr_t from, uint64_t bytes, uintptr_t at)
        {
            vm::counter_t *counter = context->counter;
            if (counter->far == nullptr)
            {
                return;
            }
            vm::far_pages_t *far = *counter->far;
            PYCO_SCRIPT_ASSERT(far != nullptr, "a run that counts holds its table of pages from its start (AQ792)");
            if (far->fresh)
            {
                memset(far, 0, sizeof(*far));
            }
            uint32_t block = 0;
            while (block < far->count && at - far->blocks[block].from >= far->blocks[block].bytes)
            {
                block++;
            }
            if (block == far->count)
            {
                // None that holds it. One it lies over is the same block, of which the run now sees more.
                block = 0;
                while (block < far->count && (far->blocks[block].from >= from + bytes || from >= far->blocks[block].from + far->blocks[block].bytes))
                {
                    block++;
                }
                if (block < far->count)
                {
                    const uintptr_t end = far->blocks[block].from + far->blocks[block].bytes;
                    far->blocks[block].from = far->blocks[block].from < from ? far->blocks[block].from : from;
                    far->blocks[block].bytes = (end > from + bytes ? end : from + bytes) - far->blocks[block].from;
                }
                else
                {
                    const uint32_t most = PYCO_SCRIPT_COUNT_OF(far->blocks);
                    block = far->count < most ? far->count++ : far->next++ % most;
                    far->blocks[block] = {.from = from, .bytes = bytes, .first = from, .number = ++far->numbers};
                }
            }
            from = far->blocks[block].from;
            bytes = far->blocks[block].bytes;
            const uintptr_t first = far->blocks[block].first;
            const uint64_t key = uint64_t{far->blocks[block].number} << 32 | static_cast<uint32_t>((at - first) / FAR_PAGE);
            uint64_t *held = &far->pages[key * 0x9E3779B97F4A7C15ull >> 54];
            // The page as far as its block goes: past that another block may stand, which the count can't know.
            const uintptr_t page = first + (at - first) / FAR_PAGE * FAR_PAGE;
            const uintptr_t end = page + FAR_PAGE < from + bytes ? page + FAR_PAGE : from + bytes;
            counter->near = page > from ? page : from;
            counter->near_bytes = end - counter->near;
            if (*held != key)
            {
                *held = key;
                counter->far_reads++;
                _owe(counter, 1, CHARGES.far_page);
            }
        }

        static void *_storing_allocate(void *user_data, size_t size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            void *block = core::allocate(counter->inner, size, alignment);
            if (block != nullptr)
            {
                _block_made(counter);
            }
            return block;
        }

        static void *_storing_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            _far_freed(counter, pointer, old_size);
            void *block = core::reallocate(counter->inner, pointer, old_size, new_size, alignment);
            bool made = block != nullptr;
#if PYCO_SCRIPT_MOVED_BELOW
            made = made && new_size != old_size; // else a move of the setting's (core/containers.h), which no run asks for
#endif
            if (made)
            {
                _block_made(counter);
            }
            return block;
        }

        static void _storing_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            _far_freed(counter, pointer, size);
            core::free(counter->inner, pointer, size, alignment);
        }

        static void *_counting_allocate(void *user_data, size_t size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            if (!_charge(counter, size, false))
            {
                return nullptr;
            }
            void *block = _storing_allocate(user_data, size, alignment);
            if (block == nullptr)
            {
                _give_back(counter, size, false);
            }
            _owe(counter, counter->hosted ? size : 0, CHARGES.byte);
            return block;
        }

        static void *_counting_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            uint64_t grown = new_size > old_size ? new_size - old_size : 0;
            uint64_t shrunk = new_size > old_size ? 0 : old_size - new_size;
            if (!_charge(counter, grown, false))
            {
                return nullptr;
            }
            void *block = _storing_reallocate(user_data, pointer, old_size, new_size, alignment);
            _give_back(counter, block == nullptr ? grown : shrunk, false); // refused, the block as it was
            _owe(counter, counter->hosted ? grown : 0, CHARGES.byte);
            return block;
        }

        static void _counting_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            auto *counter = static_cast<vm::counter_t *>(user_data);
            _storing_free(user_data, pointer, size, alignment);
            _give_back(counter, size, false);
        }

        // The blocks that the two give and give back from here on are `allocator`'s; which allocator's they were. What
        // the host made in the call in progress names `counting` as its own, and those are `inner`'s already.
        static const allocator_t *_blocks_of(vm::counter_t *counter, const allocator_t *allocator)
        {
            const allocator_t *inner = counter->inner;
            counter->inner = allocator == &counter->counting ? inner : allocator;
            return inner;
        }
#endif

        // `bytes` of the run's allocator (the context's own when `kept`) for storage of `units`, charged; null when
        // the count or the allocator refused. Every block of a run stands at PLACE_ALIGNMENT, a string's too, whatever
        // it holds: one rule, and no alignment to pass from the handlers to here.
        PYCO_SCRIPT_NOINLINE static void *_counted_allocate(const context_t *context, uint64_t units, size_t bytes, bool kept = false)
        {
            if (context->counter != nullptr && !_charge(context->counter, units, kept))
            {
                return nullptr;
            }
            void *block = core::allocate(PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), bytes, bytecode::PLACE_ALIGNMENT);
            if (block == nullptr && context->counter != nullptr)
            {
                _give_back(context->counter, units, kept);
            }
            return block;
        }

        // A block grown by `units`, charged; null when the count or the allocator refused, the block as it was.
        PYCO_SCRIPT_NOINLINE static void *_counted_reallocate(const context_t *context, uint64_t units, void *pointer, size_t old_bytes, size_t new_bytes, bool kept = false)
        {
            if (context->counter != nullptr && !_charge(context->counter, units, kept))
            {
                return nullptr;
            }
            void *block = core::reallocate(PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), pointer, old_bytes, new_bytes, bytecode::PLACE_ALIGNMENT);
            if (block == nullptr && context->counter != nullptr)
            {
                _give_back(context->counter, units, kept);
            }
            return block;
        }

        // A block of storage of `units` freed, given back.
        PYCO_SCRIPT_NOINLINE static void _counted_free(const context_t *context, uint64_t units, void *pointer, size_t bytes, bool kept = false)
        {
            if (context->counter != nullptr)
            {
                _give_back(context->counter, units, kept);
            }
            PYCO_SCRIPT_VM_FREED(pointer, bytes)
            core::free(PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), pointer, bytes, bytecode::PLACE_ALIGNMENT);
        }

        // What `case_address` refers to where the tag is another case's: a payload's zeros, at any payload's alignment.
        alignas(bytecode::PLACE_ALIGNMENT) constexpr uint8_t _NOTHING[bytecode::NOTHING_BYTES] = {};

        // ---- a block's count (plans/007-boundary 01, U8) ------------------------------------------------------------
        //
        // How many values hold a string's, an array's, a map's or an interface value's block. Values of two contexts
        // may hold one block with nothing to show it, and each context may run on a thread of its own, so a count is
        // atomic, always. Nothing else of a block is: a block of more than one holder is only read, and one holder
        // alone writes it, moves it or frees it. A count of _PROGRAMS_COUNT is the program's block, which no thread
        // ever writes.
        constexpr uint32_t _PROGRAMS_COUNT = bytecode::STRING_PROGRAMS;
        static_assert(bytecode::ARRAY_PROGRAMS == _PROGRAMS_COUNT && bytecode::MAP_PROGRAMS == _PROGRAMS_COUNT, "one count says a program's block, whatever its kind");

        // A block that a reference for writing was made into, an array's, a map's or an interface value's, has this bit
        // beside its count (AQ816, plans/008-speed 02 S14). The script makes no copy of it while that reference lives
        // (05-data R43), but a host's function that it calls may, and what is written next through the reference would
        // show there: so what the host takes of a marked block while an entry runs is made anew (`_renewed`). Nothing
        // clears the bit, since only making a reference tells that one may live; a block without it has none.
        constexpr uint32_t _REFERRED = 1u << 31;

        static PYCO_SCRIPT_INLINE uint32_t _holders(uint32_t count)
        {
            return count & ~_REFERRED;
        }

        // So a count has 31 bits, and stops far under them. From _KEPT_HOLDERS on none is lowered: such a block stays
        // for good. From _MOST_HOLDERS on none is raised either. The room between the two is for threads that count at
        // once: a holder left uncounted has seen the second, and one that lets go and hadn't seen the first yet can't
        // take the count under it. A program's block is past both.
        constexpr uint32_t _KEPT_HOLDERS = 1u << 29;
        constexpr uint32_t _MOST_HOLDERS = 1u << 30;
        static_assert((_PROGRAMS_COUNT & _MOST_HOLDERS) != 0, "a program's block is never counted");

        // Whether a block's count says one holder: each counted block has one, so none of the bits that say more is
        // set. Such a question of bits alone, as each here is, leaves the mark out at no cost.
        static PYCO_SCRIPT_INLINE bool _is_one(uint32_t count)
        {
            return (count & (_REFERRED - 2)) == 0;
        }

        // One holder more. It needs no order: who raises a count copies a value that holds the block already.
        static PYCO_SCRIPT_INLINE void _raise_count(uint32_t *count)
        {
            if ((core::load_relaxed(count) & _MOST_HOLDERS) == 0)
            {
                PYCO_SCRIPT_UNUSED(core::add_relaxed(count, 1));
            }
        }

        // One holder less: whether it was the last, so that the block is its to free, never so for a program's. The
        // last holder writes no count, since no other thread has a value to raise or lower it by.
        static PYCO_SCRIPT_INLINE bool _drop_count(uint32_t *count)
        {
            const uint32_t held = core::load_acquire(count);
            if (_is_one(held))
            {
                return true;
            }
            return (held & (_KEPT_HOLDERS | _MOST_HOLDERS)) == 0 && _is_one(core::subtract_ordered(count, 1));
        }

        // Whether one value alone holds the block, which may then be written in place: what every other holder read of
        // it before it let go comes before that write.
        static PYCO_SCRIPT_INLINE bool _held_alone(const uint32_t *count)
        {
            return _is_one(core::load_acquire(count));
        }

        // A reference for writing is made into the block, which one value alone holds.
        static PYCO_SCRIPT_INLINE void _refer(uint32_t *count)
        {
            if (core::load_relaxed(count) != (_REFERRED | 1))
            {
                core::store_relaxed(count, _REFERRED | 1);
            }
        }

        static void _retain_text(uint64_t word)
        {
            if (word != 0)
            {
                _raise_count(&_text(word)->count);
            }
        }

        static void _release_text(const context_t *context, uint64_t word)
        {
            if (word != 0 && _drop_count(&_text(word)->count))
            {
                _counted_free(context, PYCO_SCRIPT_VM_STRING_COUNT(_text(word)->capacity), _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity);
            }
        }

        // A string of the run's, `length` bytes and room for `capacity`, counted once, of the run's allocator (W6); 0
        // when it refused.
        static uint64_t _new_text(const context_t *context, uint32_t length, uint32_t capacity)
        {
            auto *made = static_cast<bytecode::string_header_t *>(_counted_allocate(context, PYCO_SCRIPT_VM_STRING_COUNT(capacity), sizeof(bytecode::string_header_t) + capacity));
            if (made == nullptr)
            {
                return 0;
            }
            *made = {.count = 1, .length = length, .capacity = capacity};
            return reinterpret_cast<uintptr_t>(made);
        }

        enum class _counting_t : uint8_t
        {
            retain,
            release,
            translate, // a struct constant's string and array indexes to the program's headers
            renew,     // a value counted already: each marked block that another holds too made anew, with all in it
        };

        // ---- arrays (plans/005-data 06 R1, R3, R5) ------------------------------------------------------------------
        //
        // An array's word points at its header, or is 0 for the empty array. The header names its element's type, so
        // any word is released by its header alone: the count down, and by its last holder a slice's header freed and
        // its owner released, or an array's own storage's counted elements released, then freed. The program's count
        // ARRAY_PROGRAMS and are never counted. A write goes to an array only once it is its own (`_unique`).

        static bytecode::array_header_t *_array(uint64_t word)
        {
            return reinterpret_cast<bytecode::array_header_t *>(static_cast<uintptr_t>(word));
        }

        static uint32_t _array_length(uint64_t word)
        {
            return word == 0 ? 0 : _array(word)->length;
        }

        // An element's size: its scalar's, or its record's layout's.
        static uint64_t _stride(const bytecode::verified_program_t *verified, uint32_t element)
        {
            return element < bytecode::TYPE_COUNT ? bytecode::scalar_size(static_cast<bytecode::type_t>(element)) : bytecode::record_layout(verified, element - bytecode::RECORD_BASE).size;
        }

        static bool _element_counted(const bytecode::verified_program_t *verified, uint32_t element)
        {
            return element >= bytecode::RECORD_BASE && bytecode::record_counted(verified, element - bytecode::RECORD_BASE);
        }

        static void _free_storage(const context_t *context, bytecode::array_header_t *header)
        {
            bool own = header->owner == nullptr && header->elements == reinterpret_cast<uint8_t *>(header + 1);
            uint64_t bytes = own ? sizeof(bytecode::array_header_t) + uint64_t{header->capacity} * _stride(context->program, header->element) : sizeof(bytecode::array_header_t);
            _counted_free(context, own ? PYCO_SCRIPT_VM_ARRAY_COUNT(header->capacity, _stride(context->program, header->element)) : PYCO_SCRIPT_VM_ARRAY_COUNT(0, 0), header, static_cast<size_t>(bytes));
        }

        // A string's word at `at`, counted as `counting` says (05 R4).
        static void _count_text(const context_t *context, uint8_t *at, _counting_t counting)
        {
            uint64_t word = _word_at(at);
            switch (counting)
            {
            case _counting_t::retain:
                _retain_text(word);
                break;
            case _counting_t::release:
                _release_text(context, word);
                break;
            case _counting_t::renew:
                break; // no reference is made into a string
            case _counting_t::translate:
                // A constant's word: 0 the empty string, as a run's is, else its index plus 1 (rule 1, 06-2b).
                _set_word(at, word == 0 ? 0 : reinterpret_cast<uintptr_t>(bytecode::string(context->program, static_cast<uint32_t>(word - 1))));
                break;
            }
        }

        // Whether a block is made anew for the value that holds it: marked, and another's too.
        static bool _is_renewed(const uint32_t *count)
        {
            const uint32_t held = core::load_acquire(count);
            return (held & _REFERRED) != 0 && !_is_one(held) && held != _PROGRAMS_COUNT;
        }

        static bytecode::array_header_t *_renewed_array(const context_t *context, uint8_t *at);

        // An array's word at `at`, counted as `counting` says (06 R3): a program's array, or the empty one, never; a
        // slice released to 0 frees its header and releases its owner (owners never chain). A storage released to 0
        // whose elements are counted is returned, its elements still to release, then it to free; any other is freed
        // here. Null otherwise.
        static bytecode::array_header_t *_count_array(const context_t *context, uint8_t *at, _counting_t counting)
        {
            const bytecode::verified_program_t *verified = context->program;
            uint64_t word = _word_at(at);
            if (counting == _counting_t::translate)
            {
                // 0 the empty array, as a run's word is, else its index plus 1 (rule 1, 06-2b).
                _set_word(at, word == 0 ? 0 : bytecode::array_word(verified, static_cast<uint32_t>(word - 1)));
                return nullptr;
            }
            if (word == 0)
            {
                return nullptr;
            }
            bytecode::array_header_t *header = _array(word);
            if (counting == _counting_t::retain)
            {
                _raise_count(&header->count);
                return nullptr;
            }
            if (counting == _counting_t::renew)
            {
                return _is_renewed(&header->count) ? _renewed_array(context, at) : nullptr;
            }
            if (!_drop_count(&header->count))
            {
                return nullptr;
            }
            if (header->owner != nullptr)
            {
                bytecode::array_header_t *owner = header->owner;
                _free_storage(context, header);
                if (!_drop_count(&owner->count))
                {
                    return nullptr;
                }
                header = owner;
            }
            if (_element_counted(verified, header->element) && header->length > 0)
            {
                return header;
            }
            _free_storage(context, header);
            return nullptr;
        }

        static void _count_record(const context_t *context, uint32_t record, uint8_t *base, _counting_t counting);
        static void _release_map(const context_t *context, uint8_t *slot);

        // ---- maps (plans/005-data 07 R1, R2, R8, R14) -------------------------------------------------------------
        //
        // A map's word points at its block's header (bytecode::map_header_t), or is 0 for the empty map. The header
        // names its key's and value's types, so any word is released by its header alone: the count down, and at 0
        // its live entries' counted keys and values released, then the block freed. The program's maps count
        // MAP_PROGRAMS and are never counted. A write goes to a map only once it is its own, count 1 (`_own_map`).

        static bytecode::map_header_t *_map(uint64_t word)
        {
            return reinterpret_cast<bytecode::map_header_t *>(static_cast<uintptr_t>(word));
        }

        static uint32_t _map_length(uint64_t word)
        {
            return word == 0 ? 0 : _map(word)->length;
        }

        static uint8_t *_map_entry(bytecode::map_header_t *header, uint32_t at)
        {
            return reinterpret_cast<uint8_t *>(header + 1) + uint64_t{at} * header->entry_bytes;
        }

        static uint64_t *_map_index(bytecode::map_header_t *header)
        {
            return reinterpret_cast<uint64_t *>(_map_entry(header, header->capacity));
        }

        static uint64_t _map_block_bytes(uint64_t capacity, uint32_t entry_bytes, uint32_t index_bits)
        {
            return bytecode::map_block_bytes(capacity, entry_bytes, index_bits);
        }

        static void _free_map(const context_t *context, bytecode::map_header_t *header)
        {
            _counted_free(context, PYCO_SCRIPT_VM_MAP_COUNT(header->capacity, header->key, header->value), header, static_cast<size_t>(_map_block_bytes(header->capacity, header->entry_bytes, header->index_bits)));
        }

        // An interface value's block (plans/006-abstraction 02 R1, R2): its header, then the value it holds.
        static uint64_t _interface_block_bytes(const bytecode::verified_program_t *verified, uint32_t held)
        {
            return bytecode::INTERFACE_VALUE_OFFSET + _stride(verified, held);
        }

        static void _free_interface(const context_t *context, bytecode::interface_block_t *block)
        {
            uint64_t bytes = _interface_block_bytes(context->program, block->held);
            _counted_free(context, bytes, block, static_cast<size_t>(bytes));
        }

        static bytecode::interface_block_t *_renewed_interface(const context_t *context, uint8_t *at);

        // An interface slot's block word at `at`, the slot's first, counted as `counting` says (R2, R7): a zero slot's
        // never; a block released to 0 whose held value is counted is returned, its value still to release, then it to
        // free; any other is freed here. Null otherwise. A constant's interface slot is zero, as an absent optional's
        // payload of one is (AQ429), which verify holds, so translation passes over it.
        static bytecode::interface_block_t *_count_interface(const context_t *context, uint8_t *at, _counting_t counting)
        {
            uint64_t word = _word_at(at);
            PYCO_SCRIPT_ASSERT(counting != _counting_t::translate || word == 0, "a constant's interface slot is zero (verify's rule)");
            if (word == 0 || counting == _counting_t::translate)
            {
                return nullptr;
            }
            bytecode::interface_block_t *block = reinterpret_cast<bytecode::interface_block_t *>(static_cast<uintptr_t>(word));
            if (counting == _counting_t::retain)
            {
                _raise_count(&block->count);
                return nullptr;
            }
            if (counting == _counting_t::renew)
            {
                return _is_renewed(&block->count) ? _renewed_interface(context, at) : nullptr;
            }
            if (!_drop_count(&block->count))
            {
                return nullptr;
            }
            if (_element_counted(context->program, block->held))
            {
                block->next = nullptr;
                return block;
            }
            _free_interface(context, block);
            return nullptr;
        }

        // An entry's stored hash: 0 for a dead one (MAP_DEAD), a live one's with its low bit set.
        static uint64_t _stored_hash(const uint8_t *entry)
        {
            uint64_t hash = 0;
            memcpy(&hash, entry, sizeof(hash));
            return hash;
        }

        static bool _map_parts_counted(const bytecode::verified_program_t *verified, const bytecode::map_header_t *header)
        {
            return _element_counted(verified, header->key) || _element_counted(verified, header->value);
        }

        static bytecode::map_header_t *_renewed_map(const context_t *context, uint8_t *at);

        // A map's word at `at`, counted as `counting` says: a program's map, or the empty one, never; a block released
        // to 0 whose keys or values are counted and that has live entries is returned, its entries still to release,
        // then it to free; any other is freed here. Null otherwise.
        static bytecode::map_header_t *_count_map(const context_t *context, uint8_t *at, _counting_t counting)
        {
            uint64_t word = _word_at(at);
            if (counting == _counting_t::translate)
            {
                // 0 the empty map, as a run's word is, else its index plus 1 (rule 1, 06-2b).
                _set_word(at, word == 0 ? 0 : bytecode::map_word(context->program, static_cast<uint32_t>(word - 1)));
                return nullptr;
            }
            if (word == 0)
            {
                return nullptr;
            }
            bytecode::map_header_t *header = _map(word);
            if (counting == _counting_t::retain)
            {
                _raise_count(&header->count);
                return nullptr;
            }
            if (counting == _counting_t::renew)
            {
                return _is_renewed(&header->count) ? _renewed_map(context, at) : nullptr;
            }
            if (!_drop_count(&header->count))
            {
                return nullptr;
            }
            if (_map_parts_counted(context->program, header) && header->length > 0)
            {
                return header;
            }
            _free_map(context, header);
            return nullptr;
        }

        // An entry's place of its key and of its value: the key at MAP_KEY_OFFSET, the value at the header's offset.
        static uint8_t *_entry_key(uint8_t *entry)
        {
            return entry + bytecode::MAP_KEY_OFFSET;
        }

        static uint8_t *_entry_value(const bytecode::map_header_t *header, uint8_t *entry)
        {
            return entry + header->value_offset;
        }

        // The entry holding `key`, or UINT32_MAX: probed from its hash's home slot, a slot whose 32 bits differ passed
        // without reading its entry, one that agrees read for its stored hash, which a dead entry's 0 never equals,
        // then its key. An empty slot ends the probe, and the index is at least half empty.
        //
        // The charging VM counts its work into the operation's counts as it goes (kind C, R28): each slot passed
        // past the home a probe, and each key compared twice the sought key's bytes, the most an order reads of the
        // two (`map_keys_order`: a string's length first, then its bytes).
        static uint32_t _map_find(const context_t *context, bytecode::map_header_t *header, const uint8_t *key, uint64_t hash PYCO_SCRIPT_VM_UNITS_PARAMETER(probes) PYCO_SCRIPT_VM_UNITS_PARAMETER(bytes) PYCO_SCRIPT_VM_UNITS_PARAMETER(visits))
        {
            uint64_t stored = hash | 1;
            uint64_t mask = (uint64_t{1} << header->index_bits) - 1;
            uint64_t slot = stored >> (64 - header->index_bits);
            uint64_t *index = _map_index(header);
            for (;;)
            {
                PYCO_SCRIPT_VM_FAR(header, _map_block_bytes(header->capacity, header->entry_bytes, header->index_bits), &index[slot])
                uint64_t named = index[slot];
                if (named == 0)
                {
                    return UINT32_MAX;
                }
                if ((named >> 32) == (stored >> 32))
                {
                    uint32_t at = static_cast<uint32_t>(named) - 1;
                    uint8_t *entry = _map_entry(header, at);
                    PYCO_SCRIPT_VM_FAR(header, _map_block_bytes(header->capacity, header->entry_bytes, header->index_bits), entry)
                    PYCO_SCRIPT_VM_UNITS_ADD(*bytes, _stored_hash(entry) == stored ? 2 * bytecode::map_key_size(context->program, header->key, key).bytes : 0)
                    PYCO_SCRIPT_VM_UNITS_ADD(*visits, _stored_hash(entry) == stored ? 2 * bytecode::map_key_size(context->program, header->key, key).visits : 0)
                    if (_stored_hash(entry) == stored && bytecode::map_keys_equal(context->program, header->key, _entry_key(entry), key))
                    {
                        return at;
                    }
                }
                PYCO_SCRIPT_VM_UNITS_ADD(*probes, 1)
                slot = (slot + 1) & mask;
            }
        }

        // An entry of `stored` hash named in the first empty slot from its home, each slot passed a probe of the
        // operation's (R28).
        static void _map_place(bytecode::map_header_t *header, uint32_t at, uint64_t stored PYCO_SCRIPT_VM_UNITS_PARAMETER(probes))
        {
            uint64_t mask = (uint64_t{1} << header->index_bits) - 1;
            uint64_t slot = stored >> (64 - header->index_bits);
            uint64_t *index = _map_index(header);
            while (index[slot] != 0)
            {
                PYCO_SCRIPT_VM_UNITS_ADD(*probes, 1)
                slot = (slot + 1) & mask;
            }
            index[slot] = (stored & 0xFFFFFFFF00000000ull) | (uint64_t{at} + 1);
        }

        // A block of `key` to `value` with room for `capacity` entries, none yet, its index twice that, counted once
        // and seeded with the run's seed; null past R1's limits, computed in 64 bits, or when the allocator refused.
        static bytecode::map_header_t *_new_map(const context_t *context, uint32_t key, uint32_t value, uint64_t capacity)
        {
            uint32_t entry_bytes = 0;
            uint32_t value_offset = 0;
            bytecode::map_entry_layout(context->program, key, value, &entry_bytes, &value_offset);
            uint32_t bits = bytecode::map_index_bits(capacity);
            uint64_t bytes = _map_block_bytes(capacity, entry_bytes, bits);
            if (capacity > bytecode::MAP_LENGTH_MAXIMUM || bytes > bytecode::MAP_BYTES_MAXIMUM)
            {
                return nullptr;
            }
            auto *made = static_cast<bytecode::map_header_t *>(_counted_allocate(context, PYCO_SCRIPT_VM_MAP_COUNT(capacity, key, value), static_cast<size_t>(bytes)));
            if (made == nullptr)
            {
                return nullptr;
            }
            *made = {.count = 1, .length = 0, .used = 0, .capacity = static_cast<uint32_t>(capacity), .index_bits = bits, .key = key, .value = value, .entry_bytes = entry_bytes, .value_offset = value_offset, .made_at = 0, .reserved = {}, .seed = context->map_seed};
            memset(made + 1, 0, static_cast<size_t>(bytes - sizeof(bytecode::map_header_t)));
            return made;
        }

        // Its live entries moved down in order and its index rebuilt in place from their stored hashes (R2, R14):
        // nothing allocated, so a removal on a map of its own never ends `out_of_memory`.
        static void _compact_map(bytecode::map_header_t *header PYCO_SCRIPT_VM_UNITS_PARAMETER(probes))
        {
            uint32_t kept = 0;
            for (uint32_t at = 0; at < header->used; at++)
            {
                uint8_t *entry = _map_entry(header, at);
                if (_stored_hash(entry) == bytecode::MAP_DEAD)
                {
                    continue;
                }
                if (kept != at)
                {
                    memmove(_map_entry(header, kept), entry, header->entry_bytes);
                }
                kept++;
            }
            memset(_map_entry(header, kept), 0, uint64_t{header->used - kept} * header->entry_bytes);
            header->used = kept;
            memset(_map_index(header), 0, sizeof(uint64_t) << header->index_bits);
            for (uint32_t at = 0; at < kept; at++)
            {
                _map_place(header, at, _stored_hash(_map_entry(header, at)) PYCO_SCRIPT_VM_UNITS_ARGUMENT(probes));
            }
        }

        // Whether a map of `used` entries, `length` of them live, is past R2's compaction bound, on counts alone.
        static bool _map_compacts(uint32_t used, uint32_t length)
        {
            return used - length > length && used >= 8;
        }

#if PYCO_SCRIPT_VM_CHARGING
        // A compaction's bytes (_compact_map): its used entries moved down and its index cleared. Its placements are
        // counted as it makes them.
        static uint64_t _charge_compaction(const bytecode::map_header_t *header)
        {
            return uint64_t{header->used} * header->entry_bytes + (sizeof(uint64_t) << header->index_bits);
        }

        // Whether `_own_map` copies the map at `slot` (a shared one, or the program's), a growth's or a first block's
        // case apart: a copy's live entries are retained, and hashed again under another seed.
        static uint64_t _charge_own_map_copied(const uint8_t *slot, bool growing)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            if (header == nullptr || _held_alone(&header->count) || (growing && uint64_t{header->length} + 1 > bytecode::MAP_LENGTH_MAXIMUM))
            {
                return 0;
            }
            return header->length;
        }

        // `_own_map`'s bytes, decided as it decides (R24, R27's byte): a compaction's; a growth's block made, its used
        // entries copied and the old index read; a copy's or a first block's block made, a copy's live entries copied
        // and, under another seed than the run's, their keys hashed again. None for a map of its own with room, or
        // past R1's limits, whose trap is `out_of_memory`.
        static uint64_t _charge_own_map_bytes(const context_t *context, const uint8_t *slot, uint32_t key, uint32_t value, bool growing)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            uint64_t length = header == nullptr ? 0 : header->length;
            if (growing && length + 1 > bytecode::MAP_LENGTH_MAXIMUM)
            {
                return 0;
            }
            if (header != nullptr && _held_alone(&header->count))
            {
                if (growing && header->used == header->capacity && _map_compacts(header->used, header->length))
                {
                    return _charge_compaction(header);
                }
                if (!growing || header->used < header->capacity)
                {
                    return 0;
                }
                uint64_t grown = uint64_t{header->capacity} * 2;
                uint64_t made = _map_block_bytes(grown, header->entry_bytes, bytecode::map_index_bits(grown));
                if (grown > bytecode::MAP_LENGTH_MAXIMUM || made > bytecode::MAP_BYTES_MAXIMUM)
                {
                    return 0;
                }
                return made + uint64_t{header->used} * header->entry_bytes + (sizeof(uint64_t) << header->index_bits);
            }
            uint64_t capacity = 4;
            while (capacity < length + (growing ? 1 : 0))
            {
                capacity *= 2;
            }
            uint32_t entry_bytes = 0;
            uint32_t value_offset = 0;
            bytecode::map_entry_layout(context->program, key, value, &entry_bytes, &value_offset);
            uint64_t bytes = _map_block_bytes(capacity, entry_bytes, bytecode::map_index_bits(capacity));
            if (capacity > bytecode::MAP_LENGTH_MAXIMUM || bytes > bytecode::MAP_BYTES_MAXIMUM)
            {
                return 0;
            }
            if (header == nullptr)
            {
                return bytes;
            }
            bytes += length * header->entry_bytes;
            if (header->seed != context->map_seed)
            {
                const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
                for (uint32_t at = 0; at < header->used; at++)
                {
                    const uint8_t *entry = entries + uint64_t{at} * header->entry_bytes;
                    bytes += _stored_hash(entry) == bytecode::MAP_DEAD ? 0 : bytecode::map_key_size(context->program, key, entry + bytecode::MAP_KEY_OFFSET).bytes;
                }
            }
            return bytes;
        }

        // The entries `_own_map` copies or places again (R27's entry): a copy's live ones, and each used one of a map
        // of its own that grows or compacts, which is when its bytes are any (`_charge_own_map_bytes`).
        static uint64_t _charge_own_map_entries(const context_t *context, const uint8_t *slot, uint32_t key, uint32_t value, bool growing)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            if (header != nullptr && _held_alone(&header->count))
            {
                return _charge_own_map_bytes(context, slot, key, value, growing) == 0 ? 0 : header->used;
            }
            return _charge_own_map_copied(slot, growing);
        }

        // The turns a copy's keys take hashed again, under another seed than the run's (AQ517).
        static uint64_t _charge_own_map_visits(const context_t *context, const uint8_t *slot, uint32_t key, bool growing)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            uint64_t visits = 0;
            if (_charge_own_map_copied(slot, growing) == 0 || header->seed == context->map_seed)
            {
                return visits;
            }
            const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
            for (uint32_t at = 0; at < header->used; at++)
            {
                const uint8_t *entry = entries + uint64_t{at} * header->entry_bytes;
                visits += _stored_hash(entry) == bytecode::MAP_DEAD ? 0 : bytecode::map_key_size(context->program, key, entry + bytecode::MAP_KEY_OFFSET).visits;
            }
            return visits;
        }

        // A copy's counted parts retained, a key's and a value's each (R27's element).
        static uint64_t _charge_own_map_counted(const context_t *context, const uint8_t *slot, uint32_t key, uint32_t value, bool growing)
        {
            uint64_t parts = (_element_counted(context->program, key) ? 1 : 0) + (_element_counted(context->program, value) ? 1 : 0);
            return _charge_own_map_copied(slot, growing) * parts;
        }
#endif

        // The map at `slot` made its own with room for one more entry when `growing` (R8): itself when its count is 1
        // and its room holds, compacted in place first when past R2's bound; grown by doubling when it is its own, its
        // entries moved and its index rebuilt from its own slots, whose 32 bits place each in any index up to 2^32
        // slots (R14), reading no entry and hashing no key; else a copy of its live entries in order, compacted as it
        // copies under the run's seed, its keys hashed again when the old block's seed differs (AQ248), its counted
        // keys and values retained, the old released. Null past R1's limits or when the allocator refused, each
        // `out_of_memory`, the map then as it was. The charging VM's caller charges its bytes, entries and counts
        // before it (`_charge_own_map_*`), and settles the probes its placements count (R28).
        static bytecode::map_header_t *_own_map(const context_t *context, uint8_t *slot, uint32_t key, uint32_t value, bool growing PYCO_SCRIPT_VM_UNITS_PARAMETER(probes))
        {
            uint64_t word = _word_at(slot);
            bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            uint64_t length = header == nullptr ? 0 : header->length;
            if (growing && length + 1 > bytecode::MAP_LENGTH_MAXIMUM)
            {
                return nullptr;
            }
            if (header != nullptr && _held_alone(&header->count)) [[likely]]
            {
                if (growing && header->used == header->capacity && _map_compacts(header->used, header->length))
                {
                    _compact_map(header PYCO_SCRIPT_VM_UNITS_ARGUMENT(probes));
                }
                if (!growing || header->used < header->capacity)
                {
                    return header;
                }
                // Grown: the entries as they are, dead ones and their numbers kept, the index from the old slots.
                uint64_t capacity = uint64_t{header->capacity} * 2;
                bytecode::map_header_t *grown = _new_map(context, key, value, capacity);
                if (grown == nullptr)
                {
                    return nullptr;
                }
                memcpy(grown + 1, header + 1, uint64_t{header->used} * header->entry_bytes);
                grown->length = header->length;
                grown->used = header->used;
                grown->seed = header->seed;
                uint64_t *old = _map_index(header);
                uint64_t *made = _map_index(grown);
                uint64_t mask = (uint64_t{1} << grown->index_bits) - 1;
                for (uint64_t at = 0; at < (uint64_t{1} << header->index_bits); at++)
                {
                    if (old[at] == 0)
                    {
                        continue;
                    }
                    uint64_t place = (old[at] >> 32) >> (32 - grown->index_bits);
                    while (made[place] != 0)
                    {
                        PYCO_SCRIPT_VM_UNITS_ADD(*probes, 1)
                        place = (place + 1) & mask;
                    }
                    made[place] = old[at];
                }
                _free_map(context, header);
                _set_word(slot, reinterpret_cast<uintptr_t>(grown));
                return grown;
            }
            // A copy of the live entries, or a first block: room for them and one more, at least 4.
            uint64_t capacity = 4;
            while (capacity < length + (growing ? 1 : 0))
            {
                capacity *= 2;
            }
            bytecode::map_header_t *made = _new_map(context, key, value, capacity);
            if (made == nullptr)
            {
                return nullptr;
            }
            if (header != nullptr)
            {
                // Seeded with the run's seed (R21, AQ248), so a copy of a program's map, made under seed 0, spreads its
                // keys as a map the run built does: each key hashed again when the seeds differ, its stored hash kept
                // when they are equal; then placed from it.
                bool rehashed = header->seed != made->seed;
                for (uint32_t at = 0; at < header->used; at++)
                {
                    uint8_t *entry = _map_entry(header, at);
                    if (_stored_hash(entry) == bytecode::MAP_DEAD)
                    {
                        continue;
                    }
                    uint8_t *into = _map_entry(made, made->used);
                    memcpy(into, entry, header->entry_bytes);
                    if (rehashed)
                    {
                        uint64_t stored = bytecode::map_hash(context->program, key, _entry_key(into), made->seed) | 1;
                        memcpy(into, &stored, sizeof(stored));
                    }
                    if (_element_counted(context->program, key))
                    {
                        PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                        _count_record(context, key - bytecode::RECORD_BASE, _entry_key(into), _counting_t::retain);
                        PYCO_SCRIPT_VM_OWED_CHARGED(owed, key)
                    }
                    if (_element_counted(context->program, value))
                    {
                        PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                        _count_record(context, value - bytecode::RECORD_BASE, _entry_value(made, into), _counting_t::retain);
                        PYCO_SCRIPT_VM_OWED_CHARGED(owed, value)
                    }
                    _map_place(made, made->used, _stored_hash(into) PYCO_SCRIPT_VM_UNITS_ARGUMENT(probes));
                    made->used++;
                    made->length++;
                }
            }
            _release_map(context, slot);
            _set_word(slot, reinterpret_cast<uintptr_t>(made));
            return made;
        }

        // An entry of the counting walk, 16 bytes: a record at `at`, its next field `next`; or, as a walk's first entry
        // alone, a storage being released, `at` its header, `type` its element's type with _WALK_STORAGE set. A level
        // of a record's nesting takes one entry, a dynamic array a leaf (06 R25), so the walk is RECORD_DEPTH_MAXIMUM
        // + 1 entries, about 1 KiB, never allocated (R3) and under a stack probe's page (R26: 06-1's 32-byte entries
        // made every count probe 4 KiB of stack).
        struct _count_entry_t
        {
            uint8_t *at;
            uint32_t type;
            uint32_t next;
        };

        constexpr uint32_t _WALK_STORAGE = 1u << 31;
        constexpr uint32_t _WALK_MAP = 1u << 30; // a map's block released, its entries to walk (005/07)
        constexpr uint32_t _WALK_INTERFACE = 1u << 29; // an interface value's block released, its value to walk (006/02 R7)
        constexpr uint32_t _RECORD_WALK = bytecode::RECORD_DEPTH_MAXIMUM + 1;
        constexpr uint32_t _COUNT_WALK = 2 * bytecode::RECORD_DEPTH_MAXIMUM + 1; // the equality walk's fixed entries
        static_assert(sizeof(_count_entry_t) == 16, "a walk entry of 16 bytes");

        // The map queued after this one, by its header's spare words, 0 but in the walk's queue, and what stands there
        // now.
        static bytecode::map_header_t *_next_queued(bytecode::map_header_t *map, const bytecode::map_header_t *next)
        {
            static_assert(sizeof(map->reserved) == sizeof(uint64_t), "a block's address");
            uint64_t queued = 0;
            const uint64_t put = reinterpret_cast<uintptr_t>(next);
            memcpy(&queued, map->reserved, sizeof(queued));
            memcpy(map->reserved, &put, sizeof(put));
            return reinterpret_cast<bytecode::map_header_t *>(static_cast<uintptr_t>(queued));
        }

        // The counts a record holds, walked from `first`: its counted fields as `==` walks a record, an optional's
        // value whatever its presence, an empty one's holding none, an enum's case's payload by its tag, and a
        // storage's elements when its last count is released. A storage whose last count a walk releases is not walked
        // in place but queued through its header's `owner` word, free once none holds it, and taken up after the
        // record's walk, its elements each walked as a record and the storage then freed (06 R25): so the stack holds
        // one record's nesting, a dynamic array a leaf word, and a tree of any depth is released flat, in time its
        // storages bound.
        //
        // A value renewed is walked the same way: each block made anew is queued as one released is, by the same words,
        // which are its own until it is walked, and stays once it is.
        //
        // The charging VM owes each turn at a record that is not one counted word itself (AQ517): an optional's, an
        // enum's, and each field's of a struct or a fixed array, the uncounted ones passed too, and the turn that ends
        // them. A counted word's own turn is its element's or its field's, charged there.
        static void _walk_counts(const context_t *context, _count_entry_t first, _counting_t counting)
        {
            const bytecode::verified_program_t *verified = context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            _count_entry_t walk[_RECORD_WALK];
            uint32_t depth = 0;
            PYCO_SCRIPT_VM_OWED_UNITS(turns)
            bytecode::array_header_t *queue = nullptr;   // the storages released, each to walk and free
            bytecode::array_header_t *storage = nullptr; // the one whose elements are being walked
            uint32_t next = 0;                           // its next element
            // The maps released likewise (005/07), queued through their spare words (`_next_queued`); the one whose
            // entries are being walked, and its next part, twice an entry plus 1 for its value.
            bytecode::map_header_t *map_queue = nullptr;
            bytecode::map_header_t *map = nullptr;
            uint64_t part = 0;
            // The interface values' blocks released likewise (006/02 R7), queued through their `next` word, the one
            // whose held value is being walked, and whether that walk has begun.
            bytecode::interface_block_t *block_queue = nullptr;
            bytecode::interface_block_t *block = nullptr;
            bool block_walked = false;
            if (first.type & _WALK_INTERFACE)
            {
                block = reinterpret_cast<bytecode::interface_block_t *>(first.at);
            }
            else if (first.type & _WALK_MAP)
            {
                map = reinterpret_cast<bytecode::map_header_t *>(first.at);
            }
            else if (first.type & _WALK_STORAGE)
            {
                storage = reinterpret_cast<bytecode::array_header_t *>(first.at);
                storage->owner = nullptr;
            }
            else
            {
                walk[depth++] = first;
            }
            for (;;)
            {
                if (depth == 0)
                {
                    if (storage != nullptr && next < storage->length)
                    {
                        uint32_t which = next++;
                        walk[depth++] = {.at = storage->elements + which * _stride(verified, storage->element), .type = storage->element - bytecode::RECORD_BASE, .next = 0};
                        continue;
                    }
                    if (storage != nullptr && counting == _counting_t::release)
                    {
                        _free_storage(context, storage); // its `owner` null again, as a storage's is
                    }
                    storage = nullptr;
                    if (queue != nullptr)
                    {
                        storage = queue;
                        queue = storage->owner;
                        storage->owner = nullptr;
                        next = 0;
                        continue;
                    }
                    // A map's live entries, each its key then its value walked as a record where counted.
                    while (map != nullptr && part < 2 * uint64_t{map->used} && depth == 0)
                    {
                        uint64_t which = part++;
                        uint8_t *entry = _map_entry(map, static_cast<uint32_t>(which / 2));
                        uint32_t type = which % 2 == 0 ? map->key : map->value;
                        if (_stored_hash(entry) == bytecode::MAP_DEAD || !_element_counted(verified, type))
                        {
                            continue;
                        }
                        walk[depth++] = {.at = which % 2 == 0 ? _entry_key(entry) : _entry_value(map, entry), .type = type - bytecode::RECORD_BASE, .next = 0};
                    }
                    if (depth > 0)
                    {
                        continue;
                    }
                    if (map != nullptr && counting == _counting_t::release)
                    {
                        _free_map(context, map);
                    }
                    map = nullptr;
                    // A block's held value, walked once as a record, then the block freed; then the next queued.
                    if (block != nullptr && !block_walked)
                    {
                        block_walked = true;
                        walk[depth++] = {.at = reinterpret_cast<uint8_t *>(block) + bytecode::INTERFACE_VALUE_OFFSET, .type = block->held - bytecode::RECORD_BASE, .next = 0};
                        continue;
                    }
                    if (block != nullptr && counting == _counting_t::release)
                    {
                        _free_interface(context, block);
                    }
                    block = nullptr;
                    if (block_queue != nullptr)
                    {
                        block = block_queue;
                        block_queue = block->next;
                        block->next = nullptr;
                        block_walked = false;
                        continue;
                    }
                    if (map_queue == nullptr)
                    {
                        PYCO_SCRIPT_VM_OWE(turns, CHARGES.counted_visit)
                        return;
                    }
                    map = map_queue;
                    map_queue = _next_queued(map, nullptr);
                    part = 0;
                    continue;
                }
                _count_entry_t &top = walk[depth - 1];
                bytecode::record_t row = bytecode::record(program, top.type);
                // Every kind named, no default (AQ295): a kind added is a compile error here.
                switch (row.kind)
                {
                case bytecode::record_kind_t::string:
                    _count_text(context, top.at, counting);
                    depth--;
                    continue;
                case bytecode::record_kind_t::span:
                case bytecode::record_kind_t::function:
                    // Counted nowhere (07 R23, 006/01 R1), so never walked.
                    PYCO_SCRIPT_ASSERT(false, "no span or function value counted (verify's rule)");
                    depth--;
                    continue;
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                case bytecode::record_kind_t::fixed:
                    break; // its fields, below
                case bytecode::record_kind_t::array:
                {
                    // A storage released to 0 with counted elements, queued; `_count_array` has freed any other.
                    bytecode::array_header_t *released = _count_array(context, top.at, counting);
                    if (released != nullptr)
                    {
                        released->owner = queue;
                        queue = released;
                    }
                    depth--;
                    continue;
                }
                case bytecode::record_kind_t::map:
                {
                    // A block released to 0 with counted entries, queued through its spare words; `_count_map` has
                    // freed any other.
                    bytecode::map_header_t *released = _count_map(context, top.at, counting);
                    if (released != nullptr)
                    {
                        PYCO_SCRIPT_UNUSED(_next_queued(released, map_queue));
                        map_queue = released;
                    }
                    depth--;
                    continue;
                }
                case bytecode::record_kind_t::interface:
                {
                    // A block released to 0 whose held value is counted, queued through its `next` word;
                    // `_count_interface` has freed any other, and passed over a zero slot.
                    bytecode::interface_block_t *released = _count_interface(context, top.at, counting);
                    if (released != nullptr)
                    {
                        released->next = block_queue;
                        block_queue = released;
                    }
                    depth--;
                    continue;
                }
                case bytecode::record_kind_t::optional:
                    // An empty optional's value is zero (04 R5), its words the empty ones, which every counting leaves
                    // alone (rule 1, 06-2b: AQ152's skip no longer needed), so it is walked as a full one.
                    PYCO_SCRIPT_VM_UNITS_ADD(turns, 1)
                    top = {.at = top.at, .type = row.fields.data[0] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                case bytecode::record_kind_t::enumeration:
                {
                    uint32_t tag = 0;
                    memcpy(&tag, top.at, sizeof(tag));
                    PYCO_SCRIPT_ASSERT(tag < row.fields.count, "an enum's tag one of its cases");
                    PYCO_SCRIPT_VM_UNITS_ADD(turns, 1)
                    top = {.at = top.at + bytecode::field_offset(verified, top.type, tag), .type = row.fields.data[tag] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                }
                }
                // A fixed array's elements are its fields, each at its multiple of the element's size (005/06 R2); it
                // is counted only when its element is.
                PYCO_SCRIPT_VM_UNITS_ADD(turns, 1)
                bool fixed = row.kind == bytecode::record_kind_t::fixed;
                if (top.next == (fixed ? row.length : row.fields.count))
                {
                    depth--;
                    continue;
                }
                uint32_t field = top.next++;
                uint32_t type = row.fields.data[fixed ? 0 : field];
                if (type < bytecode::TYPE_COUNT || !bytecode::record_counted(verified, type - bytecode::RECORD_BASE))
                {
                    continue;
                }
                uint64_t at = fixed ? uint64_t{field} * _stride(verified, type) : bytecode::field_offset(verified, top.type, field);
                PYCO_SCRIPT_ASSERT(depth < _RECORD_WALK, "a walk within its nesting (record_depth)");
                walk[depth++] = {.at = top.at + at, .type = type - bytecode::RECORD_BASE, .next = 0};
            }
        }

        // A storage held across a slot's release and let go after it (06 R25, R29's order): the slot a record is copied
        // into may be the last holder of the storage the record is copied out of, as `tree = tree.children[0]` is, so
        // the storage's count is raised before the slot is released and lowered after the copy, which frees it, its
        // other elements with it, when the slot held it last. A program's array has no count to raise.
        static void _hold_storage(bytecode::array_header_t *header)
        {
            _raise_count(&header->count);
        }

        static void _drop_storage(const context_t *context, bytecode::array_header_t *header)
        {
            uint64_t word = reinterpret_cast<uintptr_t>(header);
            bytecode::array_header_t *released = _count_array(context, reinterpret_cast<uint8_t *>(&word), _counting_t::release);
            if (released != nullptr)
            {
                _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = released->element | _WALK_STORAGE, .next = 0}, _counting_t::release);
            }
        }

#if PYCO_SCRIPT_VM_CHARGING
        // The one count `_count_record` makes of a record where it stands, an empty value's too, since the call is its
        // cost and not the increment (AQ660); none of a walked record, whose walk owes its own.
        static uint64_t _charge_standing(const context_t *context, uint32_t record)
        {
            return _counts_standing(context, record) ? 1 : 0;
        }
#endif

        // Each string and array a record at `base` holds, counted as `counting` says (05 R4, 06 R3): a string or an
        // array where it stands, with no walk, a storage whose last count is released walked for its elements; a
        // record holding them walked (R26).
        static void _count_record(const context_t *context, uint32_t record, uint8_t *base, _counting_t counting)
        {
            PYCO_SCRIPT_VM_OWE(_charge_standing(context, record), CHARGES.counted_visit)
            switch (bytecode::record_counting(context->program, record))
            {
            case bytecode::counting_t::none:
                return;
            case bytecode::counting_t::string:
                _count_text(context, base, counting);
                return;
            case bytecode::counting_t::array:
            {
                bytecode::array_header_t *released = _count_array(context, base, counting);
                if (released != nullptr)
                {
                    _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = released->element | _WALK_STORAGE, .next = 0}, counting);
                }
                return;
            }
            case bytecode::counting_t::map:
            {
                bytecode::map_header_t *released = _count_map(context, base, counting);
                if (released != nullptr)
                {
                    _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = _WALK_MAP, .next = 0}, counting);
                }
                return;
            }
            case bytecode::counting_t::interface:
            {
                bytecode::interface_block_t *released = _count_interface(context, base, counting);
                if (released != nullptr)
                {
                    _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = _WALK_INTERFACE, .next = 0}, counting);
                }
                return;
            }
            case bytecode::counting_t::walked:
                _walk_counts(context, {.at = base, .type = record, .next = 0}, counting);
                return;
            }
        }

        // The map word at `slot` released (R8's old map).
        static void _release_map(const context_t *context, uint8_t *slot)
        {
            bytecode::map_header_t *released = _count_map(context, slot, _counting_t::release);
            if (released != nullptr)
            {
                _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = _WALK_MAP, .next = 0}, _counting_t::release);
            }
        }

        // An element's counts, `count` elements of `element` from `at`: retained into a copy, or released.
        static void _count_elements(const context_t *context, uint32_t element, uint8_t *at, uint32_t count, _counting_t counting)
        {
            if (!_element_counted(context->program, element))
            {
                return;
            }
            uint64_t stride = _stride(context->program, element);
            for (uint32_t which = 0; which < count; which++)
            {
                _count_record(context, element - bytecode::RECORD_BASE, at + which * stride, counting);
            }
        }

        // The interface slot at `slot`'s block word released, as a whole write of the slot releases what it held.
        static void _release_interface(const context_t *context, uint8_t *slot)
        {
            bytecode::interface_block_t *released = _count_interface(context, slot, _counting_t::release);
            if (released != nullptr)
            {
                _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = _WALK_INTERFACE, .next = 0}, _counting_t::release);
            }
        }

        // An interface value made into the slot at `slot` (plans/006-abstraction 02 R1, R2): a block from the run
        // allocator of the method table `table`'s held type, its count 1, the held value copied in, a record's from
        // `value` with each count it holds retained, a scalar's `bits`; then both words written together, and what the
        // slot held released after, so a value copied out of the block it overwrites is held first. False when the
        // allocator refuses the block, the slot left as it was.
        static bool _make_interface(const context_t *context, uint8_t *slot, const uint8_t *value, uint64_t bits, uint32_t table)
        {
            const bytecode::verified_program_t *verified = context->program;
            bytecode::method_table_t made = bytecode::method_table(bytecode::program(verified), table);
            uint64_t bytes = _interface_block_bytes(verified, made.held);
            auto *block = static_cast<bytecode::interface_block_t *>(_counted_allocate(context, bytes, static_cast<size_t>(bytes)));
            if (block == nullptr)
            {
                return false;
            }
            *block = {.count = 1, .held = made.held, .next = nullptr};
            uint8_t *into = reinterpret_cast<uint8_t *>(block) + bytecode::INTERFACE_VALUE_OFFSET;
            if (made.held >= bytecode::RECORD_BASE)
            {
                memcpy(into, value, static_cast<size_t>(_stride(verified, made.held)));
                if (_element_counted(verified, made.held))
                {
                    _count_record(context, made.held - bytecode::RECORD_BASE, into, _counting_t::retain);
                }
            }
            else
            {
                _store_field(into, static_cast<uint8_t>(made.held), bits);
            }
            uint8_t old[sizeof(bytecode::interface_slot_t)];
            memcpy(old, slot, sizeof(old));
            const bytecode::interface_slot_t written = {.block = block, .table = made.functions.data};
            memcpy(slot, &written, sizeof(written));
            _release_interface(context, old);
            return true;
        }

        // The block of the interface slot at `slot` made its own before a `mutable` member changes it (02 R6): a block
        // another slot holds too is copied, its held value with each count retained, the copy's count 1, the slot's
        // block word the copy's, and the old one released, which frees it where another thread let go of it meanwhile.
        // False when the allocator refuses the copy, the slot as it was.
        static bool _unique_interface(const context_t *context, uint8_t *slot)
        {
            bytecode::interface_slot_t held = {};
            memcpy(&held, slot, sizeof(held));
            if (_held_alone(&held.block->count)) [[likely]]
            {
                return true;
            }
            const bytecode::verified_program_t *verified = context->program;
            uint64_t bytes = _interface_block_bytes(verified, held.block->held);
            auto *copy = static_cast<bytecode::interface_block_t *>(_counted_allocate(context, bytes, static_cast<size_t>(bytes)));
            if (copy == nullptr)
            {
                return false;
            }
            // The value alone: the old block's count is another thread's to change meanwhile.
            memcpy(reinterpret_cast<uint8_t *>(copy) + bytecode::INTERFACE_VALUE_OFFSET, reinterpret_cast<const uint8_t *>(held.block) + bytecode::INTERFACE_VALUE_OFFSET, static_cast<size_t>(bytes - bytecode::INTERFACE_VALUE_OFFSET));
            *copy = {.count = 1, .held = held.block->held, .next = nullptr};
            if (_element_counted(verified, copy->held))
            {
                _count_record(context, copy->held - bytecode::RECORD_BASE, reinterpret_cast<uint8_t *>(copy) + bytecode::INTERFACE_VALUE_OFFSET, _counting_t::retain);
            }
            uint8_t old[sizeof(held)];
            memcpy(old, &held, sizeof(old));
            held.block = copy;
            memcpy(slot, &held, sizeof(held));
            _release_interface(context, old);
            return true;
        }

        // The array word at `slot` released (R5's old array, a slice's target).
        static void _release_array(const context_t *context, uint8_t *slot)
        {
            bytecode::array_header_t *released = _count_array(context, slot, _counting_t::release);
            if (released != nullptr)
            {
                _walk_counts(context, {.at = reinterpret_cast<uint8_t *>(released), .type = released->element | _WALK_STORAGE, .next = 0}, _counting_t::release);
            }
        }

        // A storage of `element`s, `length` of them and room for `capacity`, counted once, its elements after its
        // header; null when the length or the bytes pass R1's limits or the allocator refused.
        static bytecode::array_header_t *_new_storage(const context_t *context, uint32_t element, uint64_t length, uint64_t capacity)
        {
            uint64_t bytes = sizeof(bytecode::array_header_t) + capacity * _stride(context->program, element);
            if (length > bytecode::ARRAY_LENGTH_MAXIMUM || capacity > bytecode::ARRAY_LENGTH_MAXIMUM || bytes > bytecode::ARRAY_BYTES_MAXIMUM)
            {
                return nullptr;
            }
            auto *made = static_cast<bytecode::array_header_t *>(_counted_allocate(context, PYCO_SCRIPT_VM_ARRAY_COUNT(capacity, _stride(context->program, element)), static_cast<size_t>(bytes)));
            if (made == nullptr)
            {
                return nullptr;
            }
            *made = {.count = 1, .length = static_cast<uint32_t>(length), .capacity = static_cast<uint32_t>(capacity), .element = element, .elements = reinterpret_cast<uint8_t *>(made + 1), .owner = nullptr};
            return made;
        }

        static bytecode::array_header_t *_unique(const context_t *context, uint8_t *slot, uint32_t element, uint64_t room, bool exact = false);

        // Whether the array is the slot's own, which one value alone holds and no other's block is around.
        static PYCO_SCRIPT_INLINE bool _is_own(const bytecode::array_header_t *header)
        {
            return _held_alone(&header->count) && header->owner == nullptr;
        }

        // `_unique` for a row of one element, which asks in its own line whether the array is its own already, and has
        // the room where it `grows`: it mostly is, and nothing is called then. `room` is its length, or one more where
        // it grows, so one that doesn't has it.
        template <bool grows>
        static PYCO_SCRIPT_INLINE bytecode::array_header_t *_own_array(const context_t *context, uint8_t *slot, uint32_t element, uint64_t room)
        {
            const uint64_t word = _word_at(slot);
            bytecode::array_header_t *header = word == 0 ? nullptr : _array(word);
            if (header != nullptr && _is_own(header) && (!grows || header->capacity >= room)) [[likely]]
            {
                return header;
            }
            return _unique(context, slot, element, room);
        }

        // The most elements of `stride` bytes an array holds, by R1's bounds on its length and its bytes.
        static uint64_t _most_elements(uint64_t stride)
        {
            uint64_t most = stride == 0 ? bytecode::ARRAY_LENGTH_MAXIMUM : (bytecode::ARRAY_BYTES_MAXIMUM - sizeof(bytecode::array_header_t)) / stride;
            return most > bytecode::ARRAY_LENGTH_MAXIMUM ? bytecode::ARRAY_LENGTH_MAXIMUM : most;
        }

        // The array at `slot`, of `element`s, made its own with room for `room` elements (R1, R5), `reserve`'s room
        // when `exact`, else grown by doubling (core::array_room, AQ483): itself when its count is 1, it has no owner
        // and its room is enough; grown in place when it is its own; else its elements copied into a storage of its
        // own, a counted element retained, the old released. Null past R1's limits or at the allocator's refusal, the
        // slot then as it was. The caller has decided its own traps first (R16). A room past R1's bound is refused
        // before any growth is reckoned, so `reserve`'s count of up to 2^64 - 1 never overflows the doubling
        // (005/06-2c).
        static bytecode::array_header_t *_unique(const context_t *context, uint8_t *slot, uint32_t element, uint64_t room, bool exact)
        {
            if (room > bytecode::ARRAY_LENGTH_MAXIMUM)
            {
                return nullptr;
            }
            uint64_t word = _word_at(slot);
            bytecode::array_header_t *header = word == 0 ? nullptr : _array(word);
            uint64_t stride = _stride(context->program, element);
            if (header != nullptr && _held_alone(&header->count) && header->owner == nullptr) [[likely]]
            {
                if (header->capacity >= room)
                {
                    return header;
                }
                uint64_t capacity = core::array_room(header->capacity, room, _most_elements(stride), exact);
                uint64_t bytes = sizeof(bytecode::array_header_t) + capacity * stride;
                if (room > bytecode::ARRAY_LENGTH_MAXIMUM || capacity > bytecode::ARRAY_LENGTH_MAXIMUM || bytes > bytecode::ARRAY_BYTES_MAXIMUM)
                {
                    return nullptr;
                }
                void *grown = _counted_reallocate(context, PYCO_SCRIPT_VM_ARRAY_COUNT(capacity, stride) - PYCO_SCRIPT_VM_ARRAY_COUNT(header->capacity, stride), header, sizeof(bytecode::array_header_t) + header->capacity * stride, static_cast<size_t>(bytes));
                if (grown == nullptr)
                {
                    return nullptr;
                }
                header = static_cast<bytecode::array_header_t *>(grown);
                header->capacity = static_cast<uint32_t>(capacity);
                header->elements = reinterpret_cast<uint8_t *>(header + 1);
                _set_word(slot, reinterpret_cast<uintptr_t>(header));
                return header;
            }
            uint32_t length = header == nullptr ? 0 : header->length;
            uint64_t needed = room > length ? room : length;
            bytecode::array_header_t *made = _new_storage(context, element, length, core::array_room(exact && header != nullptr ? header->capacity : 0, needed, _most_elements(stride), exact));
            if (made == nullptr)
            {
                return nullptr;
            }
            if (length > 0)
            {
                memcpy(made->elements, header->elements, length * stride);
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, element, made->elements, length, _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, element)
            }
            _release_array(context, slot);
            _set_word(slot, reinterpret_cast<uintptr_t>(made));
            return made;
        }

        // ---- what a host's function takes of a marked block (AQ816) -------------------------------------------------
        //
        // Each makes the block that the slot at `at` holds anew, whole, with a count of its own for all in it, and lets
        // go of the old one: the walk goes on in what it returns, null where nothing in it is counted. An allocator
        // that refuses leaves the slot as it was, counted, and says so in the context's `refused`.

        static bool _is_refused(const context_t *context, const void *made)
        {
            *context->refused = *context->refused || made == nullptr;
            return made == nullptr;
        }

        static bytecode::array_header_t *_renewed_array(const context_t *context, uint8_t *at)
        {
            const bytecode::array_header_t *header = _array(_word_at(at)); // a storage of its own, as every marked one is
            const uint32_t element = header->element;
            const uint32_t length = header->length;
            bytecode::array_header_t *made = _new_storage(context, element, length, length);
            if (_is_refused(context, made))
            {
                return nullptr;
            }
            memcpy(made->elements, header->elements, static_cast<size_t>(length * _stride(context->program, element)));
            _count_elements(context, element, made->elements, length, _counting_t::retain);
            _release_array(context, at);
            _set_word(at, reinterpret_cast<uintptr_t>(made));
            return _element_counted(context->program, element) && length > 0 ? made : nullptr;
        }

        static bytecode::map_header_t *_renewed_map(const context_t *context, uint8_t *at)
        {
            const bytecode::map_header_t *header = _map(_word_at(at));
            const uint64_t bytes = _map_block_bytes(header->capacity, header->entry_bytes, header->index_bits);
            auto *made = static_cast<bytecode::map_header_t *>(_counted_allocate(context, PYCO_SCRIPT_VM_MAP_COUNT(header->capacity, header->key, header->value), static_cast<size_t>(bytes)));
            if (_is_refused(context, made))
            {
                return nullptr;
            }
            // Its entries and its index as they stand; its count alone may be another thread's to change meanwhile.
            memcpy(reinterpret_cast<uint8_t *>(made) + sizeof(made->count), reinterpret_cast<const uint8_t *>(header) + sizeof(header->count), static_cast<size_t>(bytes - sizeof(made->count)));
            made->count = 1;
            made->made_at = 0;
            const bool counted = _map_parts_counted(context->program, made) && made->length > 0;
            for (uint32_t which = 0; which < made->used && counted; which++)
            {
                uint8_t *entry = _map_entry(made, which);
                if (_stored_hash(entry) != bytecode::MAP_DEAD)
                {
                    _count_elements(context, made->key, _entry_key(entry), 1, _counting_t::retain);
                    _count_elements(context, made->value, _entry_value(made, entry), 1, _counting_t::retain);
                }
            }
            _release_map(context, at);
            _set_word(at, reinterpret_cast<uintptr_t>(made));
            return counted ? made : nullptr;
        }

        static bytecode::interface_block_t *_renewed_interface(const context_t *context, uint8_t *at)
        {
            if (_is_refused(context, _unique_interface(context, at) ? at : nullptr))
            {
                return nullptr;
            }
            auto *made = reinterpret_cast<bytecode::interface_block_t *>(static_cast<uintptr_t>(_word_at(at)));
            return _element_counted(context->program, made->held) ? made : nullptr;
        }

        // The `count` values of `type` at `at`, each counted already, held apart from what the script may write through
        // a reference that it has (AQ816). False when the context's allocator refuses, each then still a whole value
        // that is counted once. Outside every entry no reference lives, and nothing is asked. What is made anew is
        // `allocator`'s, the one that the value will go back to.
        static bool _renew(context_t *context, uint32_t type, uint8_t *at, uint32_t count, const allocator_t *allocator)
        {
            bool refused = false;
            if (context->entry != nullptr && _element_counted(context->program, type))
            {
                const allocator_t *standing = context->run_allocator;
                context->run_allocator = allocator;
                context->refused = &refused;
                _count_elements(context, type, at, count, _counting_t::renew);
                context->refused = nullptr;
                context->run_allocator = standing;
            }
            return !refused;
        }

#if PYCO_SCRIPT_VM_CHARGING
        // The second list's helpers for `_unique` (R24, R26), each deciding as it does, a read alone: the bytes it
        // moves, its storage's elements when it grows its own array or copies a shared one, none when the array is its
        // own with room enough or the room is refused; and the elements holding a count it retains, a copy's alone.
        static uint64_t _charge_unique(const context_t *context, const uint8_t *slot, uint32_t element, uint64_t room)
        {
            uint64_t word = _word_at(slot);
            const bytecode::array_header_t *header = word == 0 ? nullptr : _array(word);
            if (room > _most_elements(_stride(context->program, element)) || header == nullptr)
            {
                return 0;
            }
            bool own = _held_alone(&header->count) && header->owner == nullptr;
            return own && header->capacity >= room ? 0 : uint64_t{header->length} * _stride(context->program, element);
        }

        // An `array_call` writing method's bytes moved past `_unique`'s (_array_call): `remove`'s elements after the
        // index closed up, a record's moved out too; none for the others, whose own charges are their sort's, swap's
        // below, or none. The index is in range, the method's own trap decided first.
        static uint64_t _charge_array_moved(uint32_t second, uint64_t index, uint64_t length, uint64_t stride)
        {
            auto method = static_cast<bytecode::array_method_t>(second & 0xFF);
            if (method == bytecode::array_method_t::remove || method == bytecode::array_method_t::remove_record)
            {
                return (length - index - 1) * stride + (method == bytecode::array_method_t::remove_record ? stride : 0);
            }
            return 0;
        }

        // `swap`'s bytes, exchanged one at a time (_swap_elements): an element's.
        static uint64_t _charge_array_swapped(uint32_t second, uint64_t stride)
        {
            return static_cast<bytecode::array_method_t>(second & 0xFF) == bytecode::array_method_t::swap ? stride : 0;
        }

        static uint64_t _charge_unique_counted(const context_t *context, const uint8_t *slot, uint32_t element, uint64_t room)
        {
            uint64_t word = _word_at(slot);
            const bytecode::array_header_t *header = word == 0 ? nullptr : _array(word);
            if (room > _most_elements(_stride(context->program, element)) || header == nullptr || (_held_alone(&header->count) && header->owner == nullptr) || !_element_counted(context->program, element))
            {
                return 0;
            }
            return header->length;
        }

        // `reserve`'s room (_reserve): its bytes, whether or not the array has them already, none past R1's bounds,
        // where `_unique` refuses it and the reserve's own `out_of_memory` stands.
        static uint64_t _charge_reserve_room(const context_t *context, uint32_t element, uint64_t room)
        {
            uint64_t stride = _stride(context->program, element);
            return room > _most_elements(stride) ? 0 : room * stride;
        }
        // What the rows owe since the count was last held to its budget: the blocks they made (R30's block made, by the
        // run's counting allocator) and the turns their counting walks took (AQ517), charged as one operation's units,
        // floor(their sum / 1024) (R26), the rest dropped, and set back to none: the count's one settle. The entry's
        // return settles before its own frame's walk, which nothing follows, once a run. A run that traps leaves it
        // unsettled, so a row's own trap stands.
        static uint64_t _charge_owed(const context_t *context)
        {
            uint64_t owed = context->counter->owed;
            context->counter->owed = 0;
            return owed / 1024;
        }

        // A float's text form with a precision, fixed or scientific (10): core writes its exact decimal expansion in
        // big integers (numbers.cpp's `_exact`), whose work grows with the float's binary exponent, so it is charged
        // before the work by the places it works within, the exponent's size and the mantissa's 64 (AQ510). A precision
        // reaches only a float written directly (text_writer.cpp), and a zero, an infinity or a NaN takes no expansion.
        static uint64_t _charge_exact_places(const bytecode::program_t *program, uint32_t format, uint64_t value)
        {
            const bytecode::text_format_t &held = bytecode::text_format_at(program, format);
            const bytecode::text_form_t &form = bytecode::text_form(program, held.form);
            if ((held.flags & bytecode::TEXT_PRECISION) == 0 || form.kind != bytecode::text_kind_t::scalar)
            {
                return 0;
            }
            bytecode::type_t type = static_cast<bytecode::type_t>(form.operand);
            bool wide = type == bytecode::type_t::float64;
            if (!wide && type != bytecode::type_t::float32)
            {
                return 0;
            }
            uint32_t mantissa_bits = wide ? 52 : 23;
            uint64_t biased = (value >> mantissa_bits) & (wide ? 0x7FF : 0xFF);
            uint64_t mantissa = value & ((uint64_t{1} << mantissa_bits) - 1);
            if (biased == (wide ? 0x7FFu : 0xFFu) || (biased == 0 && mantissa == 0))
            {
                return 0;
            }
            int64_t bias = wide ? 1075 : 150;
            int64_t exponent = biased == 0 ? 1 - bias : static_cast<int64_t>(biased) - bias;
            return static_cast<uint64_t>(exponent < 0 ? -exponent : exponent) + 64;
        }

        // An order of two strings (_text_order): the bytes it reads, the shorter's of each.
        static uint64_t _charge_order(uint64_t first, uint64_t second)
        {
            uint32_t first_length = _text_length(first);
            uint32_t second_length = _text_length(second);
            return 2 * uint64_t{first_length < second_length ? first_length : second_length};
        }
#endif

        // A struct constant written whole at `to` (plans/005-data 06 R36): a node of no reference one copy; else its
        // own bytes in offset order around its references, each reference's node copied in turn and each zero run
        // filled (a whole write: the destination is not always fresh). The verifier holds a node reference at a record
        // field of its node's record, so each is shallower and RECORD_DEPTH_MAXIMUM bounds the stack. No step is
        // charged: the bytes are the destination's, as a copy's are (R28).
        static void _copy_constant(const bytecode::verified_program_t *program, uint32_t index, uint8_t *to)
        {
            bytecode::memory_constant_t root = bytecode::memory_constant(program, index);
            if (root.references.count == 0)
            {
                memcpy(to, root.bytes.data, root.bytes.count);
                return;
            }
            // Each open node with what its walk reads, fetched once when it is opened: its own bytes, its references
            // and its record's size.
            struct open_t
            {
                const uint8_t *bytes;
                const uint32_t *references;
                const uint32_t *end;
                uint8_t *to;
                uint64_t size;
                uint64_t at; // where it stands in its record, and so, less what its references hold, in its bytes
            };
            open_t open[bytecode::RECORD_DEPTH_MAXIMUM + 1];
            uint32_t depth = 0;
            open[depth++] = {.bytes = root.bytes.data, .references = root.references.data, .end = root.references.data + root.references.count, .to = to, .size = bytecode::record_layout(program, root.record).size, .at = 0};
            // The verifier holds each node's own bytes and references to cover its record exactly, so the bytes
            // written, summed over the walk, are the destination's record's size, however many places name a node.
            uint64_t written = 0;
            while (depth > 0)
            {
                open_t &top = open[depth - 1];
                if (top.references == top.end)
                {
                    uint64_t rest = top.size - top.at;
                    memcpy(top.to + top.at, top.bytes, rest);
                    written += rest;
                    depth--;
                    continue;
                }
                const uint32_t *reference = top.references;
                top.references += 3;
                uint64_t gap = reference[0] - top.at;
                memcpy(top.to + top.at, top.bytes, gap);
                written += gap;
                top.bytes += gap;
                bool zero = reference[1] == bytecode::MEMORY_CONSTANT_ZERO;
                uint64_t size = zero ? reference[2] : bytecode::record_layout(program, reference[2]).size;
                top.at = reference[0] + size;
                if (zero)
                {
                    memset(top.to + reference[0], 0, size);
                    written += size;
                    continue;
                }
                PYCO_SCRIPT_ASSERT(depth <= bytecode::RECORD_DEPTH_MAXIMUM, "a node's nesting within RECORD_DEPTH_MAXIMUM (the verifier's)");
                bytecode::memory_constant_t node = bytecode::memory_constant(program, reference[1]);
                uint8_t *into = top.to + reference[0];
                open[depth++] = {.bytes = node.bytes.data, .references = node.references.data, .end = node.references.data + node.references.count, .to = into, .size = size, .at = 0};
            }
            PYCO_SCRIPT_ASSERT(written == bytecode::record_layout(program, root.record).size, "a constant's copy writes its record's bytes exactly (the verifier's cover)");
            PYCO_SCRIPT_UNUSED(written);
        }

        // N words, as one value.
        template <uint32_t N>
        struct _words_t
        {
            uint64_t words[N];
        };

        // `size` bytes that end where the first of them does, or later: two T from either end, both read before either
        // is written, as `memmove` reads what it writes over.
        template <typename T>
        static PYCO_SCRIPT_INLINE void _copy_ends(uint8_t *to, const uint8_t *from, uint64_t size)
        {
            T first;
            T last;
            memcpy(&first, from, sizeof(T));
            memcpy(&last, from + size - sizeof(T), sizeof(T));
            memcpy(to, &first, sizeof(T));
            memcpy(to + size - sizeof(T), &last, sizeof(T));
        }

        // A record's bytes copied, the two places one, apart, or over one another: of 8 bytes to 64, from a vector's to
        // a matrix's, in its handler's line (plans/008-speed 06 V2).
        static PYCO_SCRIPT_INLINE void _copy_bytes(uint8_t *to, const uint8_t *from, uint64_t size)
        {
            if (size - 8 > 56) [[unlikely]]
            {
                memmove(to, from, size);
            }
            else if (size <= 16)
            {
                _copy_ends<uint64_t>(to, from, size);
            }
            else if (size <= 32)
            {
                _copy_ends<_words_t<2>>(to, from, size);
            }
            else
            {
                _copy_ends<_words_t<4>>(to, from, size);
            }
        }

        // And made zero.
        static PYCO_SCRIPT_INLINE void _zero_bytes(uint8_t *to, uint64_t size)
        {
            static constexpr uint8_t ZEROS[64] = {};
            if (size - 8 <= 56) [[likely]]
            {
                _copy_bytes(to, ZEROS, size);
            }
            else
            {
                memset(to, 0, size);
            }
        }

        static bool _counted(const context_t *context, uint32_t record)
        {
            return bytecode::record_counted(context->program, record);
        }

        // A case's counts (R4), before its bytes move: `make_case` retains its payload's and releases the enum's
        // whole, an optional's `some` too; `unpack_case` retains the enum's payload when its tag is the case, then
        // releases the payload slot's. The source is retained first, since an optional's payload may be read from its
        // own value.
        static void _case_counts(const context_t *context, bool making, uint32_t payload, uint32_t enumeration, uint32_t which, uint32_t offset, uint8_t *to, uint8_t *from)
        {
            if (!_counted(context, enumeration))
            {
                return;
            }
            if (making)
            {
                _count_record(context, payload, from, _counting_t::retain);
                _count_record(context, enumeration, to, _counting_t::release);
                return;
            }
            uint32_t tag = 0;
            memcpy(&tag, from, sizeof(tag));
            if (tag == which)
            {
                _count_record(context, payload, from + offset, _counting_t::retain);
            }
            _count_record(context, payload, to, _counting_t::release);
        }

        // A function's counted slots, side by side (R19): their run zeroed as its frame is made, and each released,
        // then the run zeroed again, at its return and at a trap. From the callee record, with no function_t built: the
        // run is a multiple of 8 bytes, zeroed a word at a time (06 R27).
        static PYCO_SCRIPT_INLINE void _zero_counted(const bytecode::callee_t &callee, uint8_t *memory)
        {
            uint8_t *run = memory + callee.counted_place;
            for (uint32_t at = 0; at < callee.counted_bytes; at += 8)
            {
                _set_word(run + at, 0);
            }
        }

        // Whether a frame's counted run is all zero, as its entry made it: then no slot of it holds anything to let go
        // of, whatever its type.
        static PYCO_SCRIPT_INLINE bool _holds_nothing(const bytecode::callee_t &callee, const uint8_t *memory)
        {
            const uint8_t *run = memory + callee.counted_place;
            uint64_t held = 0;
            for (uint32_t at = 0; at < callee.counted_bytes; at += 8)
            {
                held |= _word_at(run + at);
            }
            return held == 0;
        }

        // Each counted slot released, then the run zeroed. A string's or an array's slot is one counted word, whose 0
        // holds nothing to release, so that word is tested before the walk (plans/005-data 06 R42): a slot the frame
        // never wrote costs a load and a compare, not a call through the record's counting.
        static void _release_counted(const context_t *context, const bytecode::callee_t &callee, uint8_t *memory)
        {
            // Several are asked together first (plans/008-speed 06 W14), since a function that returns early has
            // written few of them: 16 that hold nothing cost 26 instructions each when they were asked one by one.
            if (callee.counted_count > 2 && _holds_nothing(callee, memory))
            {
                return;
            }
            for (uint32_t slot = 0; slot < callee.counted_count; slot++)
            {
                const bytecode::slot_t &held = callee.counted_slots[slot];
                uint8_t *at = memory + held.place;
                bytecode::counting_t counting = bytecode::record_counting(context->program, held.record);
                if ((counting == bytecode::counting_t::string || counting == bytecode::counting_t::array) && _word_at(at) == 0)
                {
                    continue;
                }
                _count_record(context, held.record, at, _counting_t::release);
            }
            _zero_counted(callee, memory);
        }

        // A counted slot let go of where its value ends (07-8), and zero.
        static void _release_slot(const context_t *context, uint32_t record, uint8_t *at)
        {
            _count_record(context, record, at, _counting_t::release);
            memset(at, 0, bytecode::record_layout(context->program, record).size);
        }

        // ---- a trap's message (R28) ---------------------------------------------------------------------------------

        static void _free_message(context_t *context)
        {
            if (context->message != nullptr)
            {
                core::free(context->allocator, context->message, context->message_length, 1);
            }
            context->message = nullptr;
            context->message_length = 0;
            context->has_message = false;
            context->message_lost = false;
        }

        void forget_report(context_t *context)
        {
            _free_message(context);
            context->trap = bytecode::trap_t::none;
            context->trap_at_entry = false;
            context->trap_frames = 0;
            context->trap_told = 0;
            context->breach = breach_t::none;
            const bytecode::verified_program_t *reported = context->reported;
            context->reported = nullptr;
            if (reported != nullptr)
            {
                bytecode::let_go(reported);
            }
        }

        // The retained message's bytes into the context's allocator, then the string released: after the frames' own
        // strings are, before the run returns to its host.
        static void _take_message(context_t *context)
        {
            uint64_t word = context->message_word;
            if (word == 0 && !context->has_message)
            {
                return;
            }
            uint32_t length = _text_length(word);
            char *copied = length == 0 ? nullptr : static_cast<char *>(core::allocate(context->allocator, length, 1));
            if (length > 0 && copied == nullptr)
            {
                context->has_message = false;
                context->message_lost = true;
            }
            else
            {
                if (length > 0)
                {
                    memcpy(copied, _text_bytes(word), length);
                }
                context->message = copied;
                context->message_length = length;
            }
            _release_text(context, word);
            context->message_word = 0;
        }

        // `a += bytes` as an append of a string does it: `piece` the string the bytes are, or 0 for bytes of no string,
        // so the bytes move with `a`'s string when they are its own. False as an append is.
        static bool _append_bytes(const context_t *context, uint8_t *to, const uint8_t *bytes, uint32_t piece_length, uint64_t piece)
        {
            uint64_t held = _word_at(to);
            uint64_t length = uint64_t{_text_length(held)} + piece_length;
            if (length > bytecode::STRING_BYTES_MAXIMUM)
            {
                return false;
            }
            if (piece_length == 0)
            {
                return true;
            }
            if (held != 0 && _held_alone(&_text(held)->count)) [[likely]] // AQ825: the way of a new string laid first, each append in place took a branch
            {
                bytecode::string_header_t *header = _text(held);
                if (header->capacity < length)
                {
                    uint32_t capacity = core::grown_capacity(header->capacity, length);
                    void *grown = _counted_reallocate(context, PYCO_SCRIPT_VM_STRING_COUNT(capacity) - PYCO_SCRIPT_VM_STRING_COUNT(header->capacity), header, sizeof(bytecode::string_header_t) + header->capacity, sizeof(bytecode::string_header_t) + capacity);
                    if (grown == nullptr)
                    {
                        return false;
                    }
                    header = static_cast<bytecode::string_header_t *>(grown);
                    header->capacity = capacity;
                    // `text += text`: the piece was the string itself, moved with it.
                    bytes = piece != 0 && piece == held ? reinterpret_cast<uint8_t *>(header + 1) : bytes;
                    _set_word(to, reinterpret_cast<uintptr_t>(header));
                }
                memcpy(reinterpret_cast<uint8_t *>(header + 1) + header->length, bytes, piece_length);
                header->length = static_cast<uint32_t>(length);
                return true;
            }
            uint64_t made = _new_text(context, static_cast<uint32_t>(length), core::grown_capacity(0, length));
            if (made == 0)
            {
                return false;
            }
            if (_text_length(held) > 0)
            {
                memcpy(_text_bytes(made), _text_bytes(held), _text_length(held));
            }
            memcpy(_text_bytes(made) + _text_length(held), bytes, piece_length);
            _release_text(context, held);
            _set_word(to, made);
            return true;
        }

        // `a += b` (R5): grown in place, doubling, when `a` holds its string's only count; else a new string. False
        // past R1's bound or when the allocator refused, `a` then as it was.
        // Out of line, as each helper marked so whose row the first page has: inlined, its values take the registers
        // that the run holds over a call, and a kernel's `step` counts in memory (plans/008-speed 01).
        PYCO_SCRIPT_NOINLINE static bool _append_text(const context_t *context, uint8_t *to, uint64_t piece)
        {
            uint32_t piece_length = _text_length(piece);
            return _append_bytes(context, to, piece_length == 0 ? nullptr : _text_bytes(piece), piece_length, piece);
        }

        static bytecode::trap_t _slice_text(const context_t *context, uint8_t *to, uint64_t from, uint64_t first, uint64_t end);

        // A string's bytes, as core's routines take them.
        static core::string_view_t _text_view(uint64_t word)
        {
            return {.data = word == 0 ? nullptr : reinterpret_cast<const char *>(_text_bytes(word)), .length = _text_length(word)};
        }

        // ---- 22's `strings` functions (plans/005-data 10 R4, R5) ----------------------------------------------------

        // A []string's part, by its index, as core's `join` reads it.
        static core::string_view_t _array_part(const void *holder, uint32_t index)
        {
            const auto *parts = static_cast<const bytecode::array_header_t *>(holder);
            uint64_t word = 0;
            memcpy(&word, parts->elements + uint64_t{index} * sizeof(word), sizeof(word));
            return _text_view(word);
        }

        static bytecode::trap_t _text_trap(core::text_trap_t trap)
        {
            switch (trap)
            {
            case core::text_trap_t::negative_count:
                return bytecode::trap_t::negative_count;
            case core::text_trap_t::conversion_out_of_range:
                return bytecode::trap_t::conversion_out_of_range;
            case core::text_trap_t::out_of_memory:
                return bytecode::trap_t::out_of_memory;
            case core::text_trap_t::none:
                break;
            }
            return bytecode::trap_t::none;
        }

        // An int32 operand's value from its register's canonical bits.
        static int64_t _int32_of(uint64_t bits)
        {
            return static_cast<int32_t>(static_cast<uint32_t>(bits));
        }

        // `from_bytes` and `to_bytes`: a copy each, a `?string` none for bytes that are not UTF-8 (05's one check).
        static bytecode::trap_t _strings_bytes(const context_t *context, core::strings_function_t function, uint8_t *to, uint64_t from)
        {
            if (function == core::strings_function_t::from_bytes)
            {
                const bytecode::array_header_t *bytes = from == 0 ? nullptr : _array(from);
                uint32_t length = bytes == nullptr ? 0 : bytes->length;
                const char *data = bytes == nullptr ? nullptr : reinterpret_cast<const char *>(bytes->elements);
                bool valid = length == 0 || core::valid_utf8_length(data, length) == length;
                uint64_t made = valid && length > 0 ? _new_text(context, length, length) : 0;
                if (valid && length > 0 && made == 0)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                if (made != 0)
                {
                    memcpy(_text_bytes(made), data, length);
                }
                // The `?string`'s value, its one string's word, at 0 and its presence after it; none's value is zero.
                uint64_t presence = 0;
                bytecode::layout_t optional = bytecode::lay_out_optional({.size = sizeof(uint64_t), .alignment = alignof(uint64_t), .depth = 1}, &presence);
                _release_text(context, _word_at(to));
                memset(to, 0, static_cast<size_t>(optional.size));
                _set_word(to, made);
                to[presence] = valid ? 1 : 0;
                return bytecode::trap_t::none;
            }
            core::string_view_t text = _text_view(from);
            bytecode::array_header_t *made = text.length == 0 ? nullptr : _new_storage(context, static_cast<uint32_t>(bytecode::type_t::uint8), text.length, text.length);
            if (text.length > 0 && made == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            if (made != nullptr)
            {
                memcpy(made->elements, text.data, text.length);
            }
            _release_array(context, to);
            _set_word(to, reinterpret_cast<uintptr_t>(made));
            return bytecode::trap_t::none;
        }

        // `parse_int[T]` and `parse_float[T]` (10-2): `a`'s `?T` written whole by core's parser of 22's grammars, its
        // value at 0 and its presence after it, none's value zero; `T` is the second word's second byte.
        static bytecode::trap_t _strings_parse([[maybe_unused]] const context_t *context, uint32_t second, uint8_t *to, uint64_t source)
        {
            bytecode::type_t type = static_cast<bytecode::type_t>((second >> 8) & 0xFF);
            core::string_view_t text = _text_view(source);
            bytecode::layout_t scalar = bytecode::scalar_layout(type);
            uint64_t bits = 0;
            bool parsed = false;
            if (type == bytecode::type_t::float32)
            {
                float32_t value = 0;
                PYCO_SCRIPT_VM_OPERATION_UNITS(places)
                parsed = core::parse_float32(text, &value PYCO_SCRIPT_VM_UNITS_ARGUMENT(&places));
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(places, CHARGES.exact_place, bytecode::trap_t::budget_exhausted)
                uint32_t narrow = 0;
                memcpy(&narrow, &value, sizeof(narrow));
                bits = narrow;
            }
            else if (type == bytecode::type_t::float64)
            {
                float64_t value = 0;
                PYCO_SCRIPT_VM_OPERATION_UNITS(places)
                parsed = core::parse_float64(text, &value PYCO_SCRIPT_VM_UNITS_ARGUMENT(&places));
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(places, CHARGES.exact_place, bytecode::trap_t::budget_exhausted)
                memcpy(&bits, &value, sizeof(bits));
            }
            else
            {
                parsed = core::parse_integer(text, bytecode::is_signed(type), static_cast<uint32_t>(8 * scalar.size), &bits);
            }
            uint64_t presence = 0;
            bytecode::layout_t optional = bytecode::lay_out_optional(scalar, &presence);
            memset(to, 0, static_cast<size_t>(optional.size));
            if (parsed)
            {
                memcpy(to, &bits, static_cast<size_t>(scalar.size)); // its low bytes: the value in its type's width
            }
            to[presence] = parsed ? 1 : 0;
            return bytecode::trap_t::none;
        }

        // A `string_call` of one of 22's functions, out of `_execute` (R18, R5): its result planned by core's routine,
        // its trap decided before a byte is written, then made in the run's memory and written by core, and a's slot
        // written whole, what it held released after the sources were read, since a may be b's. A result equal to its
        // text (no letter to change, a count of 1, no padding, one part) is that string itself, retained (R4).
        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _strings_call(const context_t *context, uint32_t second, const uint64_t *registers, uint8_t a, uint8_t b)
        {
            core::strings_function_t function = bytecode::strings_function_of(static_cast<bytecode::built_in_t>(second & 0xFF));
            uint8_t c = static_cast<uint8_t>(second >> 8);
            uint8_t d = static_cast<uint8_t>(second >> 16);
            uint8_t *to = reinterpret_cast<uint8_t *>(registers[a]);
            uint64_t source = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
            if (function == core::strings_function_t::from_bytes || function == core::strings_function_t::to_bytes)
            {
                return _strings_bytes(context, function, to, source);
            }
            if (function == core::strings_function_t::parse_int || function == core::strings_function_t::parse_float)
            {
                return _strings_parse(context, second, to, source);
            }
            core::string_view_t text = _text_view(source);
            core::text_trap_t trap = core::text_trap_t::none;
            uint64_t size = text.length;
            uint64_t kept = source; // the string a result equal to its text is
            bool same = false;
            int64_t count = 0;
            core::text_pad_t pad = {};
            core::text_parts_t parts = {};
            core::string_view_t separator = {};
            bool upper = function == core::strings_function_t::to_upper;
            switch (function)
            {
            case core::strings_function_t::to_upper:
            case core::strings_function_t::to_lower:
                same = !core::changes_case(text, upper);
                break;
            case core::strings_function_t::repeat:
                count = _int32_of(registers[c]);
                trap = core::plan_repeat(text.length, count, bytecode::STRING_BYTES_MAXIMUM, &size);
                same = count == 1;
                break;
            case core::strings_function_t::join:
            {
                const bytecode::array_header_t *held = source == 0 ? nullptr : _array(source);
                parts = {.holder = held, .part = _array_part, .count = held == nullptr ? 0 : held->length};
                separator = _text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[c])));
                trap = core::plan_join(parts, separator, bytecode::STRING_BYTES_MAXIMUM, &size);
                same = parts.count == 1;
                if (same)
                {
                    memcpy(&kept, held->elements, sizeof(kept));
                }
                break;
            }
            case core::strings_function_t::pad_left:
            case core::strings_function_t::pad_right:
                trap = core::plan_pad(text, _int32_of(registers[c]), _int32_of(registers[d]), bytecode::STRING_BYTES_MAXIMUM, &pad, &size);
                same = pad.copies == 0;
                break;
            case core::strings_function_t::from_bytes:
            case core::strings_function_t::to_bytes:
            case core::strings_function_t::parse_int:
            case core::strings_function_t::parse_float:
                break; // above
            }
            if (trap != core::text_trap_t::none)
            {
                return _text_trap(trap);
            }
            uint64_t made = 0;
            if (same)
            {
                made = kept;
                _retain_text(made);
            }
            else if (size > 0)
            {
                made = _new_text(context, static_cast<uint32_t>(size), static_cast<uint32_t>(size));
                if (made == 0)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                char *out = reinterpret_cast<char *>(_text_bytes(made));
                switch (function)
                {
                case core::strings_function_t::to_upper:
                case core::strings_function_t::to_lower:
                    core::change_case(text, upper, out);
                    break;
                case core::strings_function_t::repeat:
                    core::write_repeat(text, static_cast<uint64_t>(count), out);
                    break;
                case core::strings_function_t::join:
                    core::write_join(parts, separator, out);
                    break;
                case core::strings_function_t::pad_left:
                case core::strings_function_t::pad_right:
                    core::write_pad(text, pad, function == core::strings_function_t::pad_left, out);
                    break;
                case core::strings_function_t::from_bytes:
                case core::strings_function_t::to_bytes:
                case core::strings_function_t::parse_int:
                case core::strings_function_t::parse_float:
                    break;
                }
            }
            _release_text(context, _word_at(to));
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        // A `string_call` (R6, R27): its built-in. `text` writes b's text form by its format on the context's
        // allocator, held to what a's string has room for below R1's bound, then appends it; past the bound, or
        // refused, it traps with `out_of_memory`, a's string as it was. A search writes a's bool; `find` writes a's
        // `?int32` whole, its value at 0 and its presence after it, its padding zero, as the verifier holds a's record;
        // `trim` writes a's string whole, as a slice does.
#if PYCO_SCRIPT_COVERAGE
        // Each `string_call` built-in's runs, in the coverage preset alone (005-data 10 R5), as the rows' are below.
        static uint64_t _built_in_counts[bytecode::BUILT_IN_COUNT];
        // Each parser's runs by its `T` (10-2, R10).
        static uint64_t _parse_counts[2 * bytecode::TYPE_COUNT];

        core::view_t<const uint64_t> built_in_counts()
        {
            return {.data = _built_in_counts, .count = PYCO_SCRIPT_COUNT_OF(_built_in_counts)};
        }

        core::view_t<const uint64_t> parse_counts()
        {
            return {.data = _parse_counts, .count = PYCO_SCRIPT_COUNT_OF(_parse_counts)};
        }
#endif

        static bytecode::trap_t _call_built_in(const context_t *context, uint32_t second, uint64_t *registers, uint8_t a, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
#if PYCO_SCRIPT_COVERAGE
            PYCO_SCRIPT_UNUSED(core::add_relaxed(&_built_in_counts[static_cast<uint32_t>(built_in)], uint64_t{1}));
            if ((built_in == bytecode::built_in_t::parse_int || built_in == bytecode::built_in_t::parse_float) && ((second >> 8) & 0xFF) < bytecode::TYPE_COUNT)
            {
                uint32_t parsed = (built_in == bytecode::built_in_t::parse_float ? bytecode::TYPE_COUNT : 0) + ((second >> 8) & 0xFF);
                PYCO_SCRIPT_UNUSED(core::add_relaxed(&_parse_counts[parsed], uint64_t{1}));
            }
#endif
            uint8_t c = static_cast<uint8_t>(second >> 8);
            switch (built_in)
            {
            case bytecode::built_in_t::text:
            {
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_exact_places(bytecode::program(context->program), second >> 8, registers[b]), CHARGES.exact_place), bytecode::trap_t::budget_exhausted)
                uint8_t *to = reinterpret_cast<uint8_t *>(registers[a]);
                core::string_builder_t written = {.bytes = {.allocator = context->run_allocator}};
                uint64_t room = bytecode::STRING_BYTES_MAXIMUM - _text_length(_word_at(to));
#if PYCO_SCRIPT_VM_CHARGING
                // The text form's room (R24, kind A): the least of the string's and the bytes the work left buys, the
                // most whose charge, floor(bytes x rate / 1024), is within them. The writer holds its text to it after
                // each piece, so it passes it by one piece at most (text_writer.cpp), and a form past the work's room
                // traps by the budget, past the string's by its memory.
                uint64_t left = _work_left(context);
                uint64_t bought = left >= UINT64_MAX / 1024 - 1 ? UINT64_MAX : ((left + 1) * 1024 - 1) / CHARGES.written_byte;
                bool bounded = bought < room;
                room = bounded ? bought : room;
#endif
                bytecode::text_written_t made = bytecode::append_text(&written, context->program, second >> 8, registers[b], room);
#if PYCO_SCRIPT_VM_CHARGING
                if (made == bytecode::text_written_t::too_long && bounded)
                {
                    PYCO_SCRIPT_UNUSED(_worked(context, left + 1)); // the whole form costs more than is left, and past it the count says so
                    core::destroy(&written);
                    return bytecode::trap_t::budget_exhausted;
                }
                PYCO_SCRIPT_UNUSED(_worked(context, made == bytecode::text_written_t::written ? steps_of(written.bytes.count, CHARGES.written_byte) : 0)); // within the room
#endif
                bool appended = made == bytecode::text_written_t::written && _append_bytes(context, to, reinterpret_cast<const uint8_t *>(written.bytes.data), written.bytes.count, 0);
                core::destroy(&written);
                return appended ? bytecode::trap_t::none : bytecode::trap_t::out_of_memory;
            }
            case bytecode::built_in_t::contains:
            case bytecode::built_in_t::starts_with:
            case bytecode::built_in_t::ends_with:
            {
                core::string_view_t text = _text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                core::string_view_t sought = _text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[c])));
                uint32_t offset = 0;
                bool holds = built_in == bytecode::built_in_t::contains ? core::find_bytes(text, sought, &offset) : built_in == bytecode::built_in_t::starts_with ? core::starts_with(text, sought) : core::ends_with(text, sought);
                registers[a] = holds ? 1 : 0;
                return bytecode::trap_t::none;
            }
            case bytecode::built_in_t::find:
            {
                uint32_t offset = 0;
                bool found = core::find_bytes(_text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[b]))), _text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[c]))), &offset);
                uint64_t presence = 0;
                bytecode::layout_t optional = bytecode::lay_out_optional(bytecode::scalar_layout(bytecode::type_t::int32), &presence);
                uint8_t *to = reinterpret_cast<uint8_t *>(registers[a]);
                memset(to, 0, optional.size);
                uint32_t value = found ? offset : 0;
                memcpy(to, &value, sizeof(value));
                to[presence] = found ? 1 : 0;
                return bytecode::trap_t::none;
            }
            case bytecode::built_in_t::trim:
            {
                uint64_t from = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
                uint32_t first = 0;
                uint32_t end = 0;
                core::trim_range(_text_view(from), &first, &end);
                return _slice_text(context, reinterpret_cast<uint8_t *>(registers[a]), from, first, end);
            }
            case bytecode::built_in_t::to_upper:
            case bytecode::built_in_t::to_lower:
            case bytecode::built_in_t::repeat:
            case bytecode::built_in_t::join:
            case bytecode::built_in_t::pad_left:
            case bytecode::built_in_t::pad_right:
            case bytecode::built_in_t::from_bytes:
            case bytecode::built_in_t::to_bytes:
            case bytecode::built_in_t::parse_int:
            case bytecode::built_in_t::parse_float:
                return _strings_call(context, second, registers, a, b); // 22's (005-data 10 R5), never inlined here
            }
            PYCO_SCRIPT_ASSERT(false, "a built-in of the table (005/05 R27)");
            return bytecode::trap_t::none;
        }

        // `a = b + c`, read before `a` is released, since either may be it. False as an append is.
        PYCO_SCRIPT_NOINLINE static bool _join_text(const context_t *context, uint8_t *to, uint64_t left, uint64_t right)
        {
            uint64_t length = uint64_t{_text_length(left)} + _text_length(right);
            if (length > bytecode::STRING_BYTES_MAXIMUM)
            {
                return false;
            }
            uint64_t made = length == 0 ? 0 : _new_text(context, static_cast<uint32_t>(length), static_cast<uint32_t>(length));
            if (length > 0 && made == 0)
            {
                return false;
            }
            if (_text_length(left) > 0)
            {
                memcpy(_text_bytes(made), _text_bytes(left), _text_length(left));
            }
            if (_text_length(right) > 0)
            {
                memcpy(_text_bytes(made) + _text_length(left), _text_bytes(right), _text_length(right));
            }
            _release_text(context, _word_at(to));
            _set_word(to, made);
            return true;
        }

        // The order of two strings' bytes, as memcmp's, the shorter first on a common prefix (10 "Comparison").
        static int32_t _text_order(uint64_t first, uint64_t second)
        {
            uint32_t first_length = _text_length(first);
            uint32_t second_length = _text_length(second);
            uint32_t common = first_length < second_length ? first_length : second_length;
            int32_t order = common == 0 ? 0 : memcmp(_text_bytes(first), _text_bytes(second), common);
            if (order != 0)
            {
                return order;
            }
            return first_length < second_length ? -1 : (first_length > second_length ? 1 : 0);
        }

        static bool _inside_character(uint64_t word, uint64_t offset)
        {
            return offset < _text_length(word) && (_text_bytes(word)[offset] & 0xC0) == 0x80;
        }

        // A slice's bounds in full (plans/005-data 06 R24): each register's 64 bits, an integer of the bounds' one
        // type, a signed one sign-extended; in range when 0 <= first <= end <= length, the end one past `last` for
        // `..=`. Only an all-ones `last` with `..=` tells the types apart: -1, whose end is 0, or an unsigned type's
        // largest, whose end is past any length.
        static inline bool _slice_range(uint64_t first, uint64_t last, bool inclusive, bool is_unsigned, uint64_t length, uint64_t *end)
        {
            if (inclusive && last == UINT64_MAX)
            {
                *end = 0;
                return !is_unsigned && first == 0;
            }
            *end = last + (inclusive ? 1 : 0);
            return first <= *end && *end <= length;
        }

        // What a string's slice or `trim` gives (R20): the bytes between `first` and `end`, in range, each a
        // character's boundary, or its trap.
        static bytecode::trap_t _slice_text(const context_t *context, uint8_t *to, uint64_t from, uint64_t first, uint64_t end)
        {
            if (_inside_character(from, static_cast<uint64_t>(first)) || _inside_character(from, static_cast<uint64_t>(end)))
            {
                return bytecode::trap_t::string_boundary;
            }
            uint32_t taken = static_cast<uint32_t>(end - first);
            uint64_t made = taken == 0 ? 0 : _new_text(context, taken, taken);
            if (taken > 0 && made == 0)
            {
                return bytecode::trap_t::out_of_memory;
            }
            if (taken > 0)
            {
                memcpy(_text_bytes(made), _text_bytes(from) + first, taken);
            }
            _release_text(context, _word_at(to));
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        // `a = b[first ..< end]` of an array (plans/005-data 06 R1, R8, 05 R20), its bounds in range (`_slice_range`):
        // a header of its own over b's elements, its owner the block that holds them, retained first, since `a` may be
        // b's own slot; empty, the zero word.
        static bytecode::trap_t _slice_array(const context_t *context, uint8_t *to, uint64_t from, uint64_t first, uint64_t end)
        {
            uint64_t made = 0;
            if (end > first)
            {
                bytecode::array_header_t *source = _array(from);
                bytecode::array_header_t *owner = source->owner != nullptr ? source->owner : source;
                auto *slice = static_cast<bytecode::array_header_t *>(_counted_allocate(context, PYCO_SCRIPT_VM_ARRAY_COUNT(0, 0), sizeof(bytecode::array_header_t)));
                if (slice == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                uint32_t taken = static_cast<uint32_t>(end - first);
                *slice = {.count = 1, .length = taken, .capacity = taken, .element = source->element, .elements = source->elements + static_cast<uint64_t>(first) * _stride(context->program, source->element), .owner = owner};
                _raise_count(&owner->count);
                made = reinterpret_cast<uintptr_t>(slice);
            }
            _release_array(context, to);
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        // A record element's rows (R4: copied out to a slot and in from one, never addressed): each decides its trap
        // first, then makes its array its own; a copy retains what it writes before it releases what it overwrites.
        // A fixed array's element (005/06 R2), `fixed` the array's place and `record` its record, whose length bounds
        // the index and whose field is the element's record: copied out to `to`, in from `from`, or `from` copied to
        // every element (R35's repeated value), each a whole write, retaining what it writes before it releases what
        // it overwrites, so a place that is also the source keeps its counts. At compile time a copy is charged the
        // element's bytes, past its index's trap (R28); the fill's are charged by its handler.
        static bytecode::trap_t _load_fixed(const context_t *context, uint8_t *to, const uint8_t *fixed, uint64_t index, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            if (index >= shape.length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(shape.stride, CHARGES.byte), bytecode::trap_t::budget_exhausted)
            uint32_t element = shape.element - bytecode::RECORD_BASE;
            uint64_t size = shape.stride;
            uint8_t *from = const_cast<uint8_t *>(fixed) + index * size;
            PYCO_SCRIPT_VM_FAR(fixed, uint64_t{shape.length} * size, from)
            if (_counted(context, element))
            {
                _count_record(context, element, from, _counting_t::retain);
                _count_record(context, element, to, _counting_t::release);
            }
            _copy_bytes(to, from, size);
            return bytecode::trap_t::none;
        }

        // An element by reference (plans/005-data 06 R4, R43): its address, where it stands, into `*place`. The bounds
        // first, then a `_mutable` row's dynamic array made its own (R5), so a trap is decided before anything moves.
        // An array row names its element's record, a fixed one its fixed array's, whose length bounds the index.
        static uint8_t *_live_entry(uint64_t word, uint64_t position);

        static bytecode::trap_t _element_place(const context_t *context, opcode_t row, uint8_t *container, uint64_t index, uint32_t record, uint64_t *place)
        {
            if (row == opcode_t::map_value_element || row == opcode_t::map_value_element_mutable)
            {
                // A map's record value (005/07 R7), the row naming the map's record: a `_mutable` row's map made its
                // own first, then the live entry at the position found in the block it owns, none
                // `index_out_of_bounds`.
                if (row == opcode_t::map_value_element_mutable && _word_at(container) != 0)
                {
                    bytecode::record_t map = bytecode::record(bytecode::program(context->program), record);
                    PYCO_SCRIPT_VM_OPERATION_UNITS(probes)
                    PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_own_map_bytes(context, container, map.fields.data[0], map.fields.data[1], false), CHARGES.byte) + steps_of(_charge_own_map_entries(context, container, map.fields.data[0], map.fields.data[1], false), CHARGES.entry) + steps_of(_charge_own_map_visits(context, container, map.fields.data[0], false), CHARGES.key_visit) +
                                                      steps_of(_charge_own_map_counted(context, container, map.fields.data[0], map.fields.data[1], false), CHARGES.element),
                                                  bytecode::trap_t::budget_exhausted)
                    if (_own_map(context, container, map.fields.data[0], map.fields.data[1], false PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes)) == nullptr)
                    {
                        PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                        return bytecode::trap_t::out_of_memory;
                    }
                    PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                }
                uint64_t word = _word_at(container);
                uint8_t *entry = _live_entry(word, index);
                if (entry == nullptr)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                if (row == opcode_t::map_value_element_mutable)
                {
                    _refer(&_map(word)->count);
                }
                *place = reinterpret_cast<uint64_t>(_entry_value(_map(word), entry));
                return bytecode::trap_t::none;
            }
            bool fixed = row == opcode_t::fixed_element || row == opcode_t::fixed_element_mutable;
            if (fixed)
            {
                bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
                if (index >= shape.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                PYCO_SCRIPT_VM_FAR(container, uint64_t{shape.length} * shape.stride, container + index * shape.stride)
                *place = reinterpret_cast<uint64_t>(container + index * shape.stride);
                return bytecode::trap_t::none;
            }
            uint32_t length = _array_length(_word_at(container));
            if (index >= length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            uint64_t size = bytecode::record_layout(context->program, record).size;
            if (row == opcode_t::array_element_mutable)
            {
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, container, bytecode::RECORD_BASE + record, length), CHARGES.byte) +
                                                  steps_of(_charge_unique_counted(context, container, bytecode::RECORD_BASE + record, length), CHARGES.element),
                                              bytecode::trap_t::budget_exhausted)
                bytecode::array_header_t *header = _unique(context, container, bytecode::RECORD_BASE + record, length);
                if (header == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                _refer(&header->count);
                PYCO_SCRIPT_VM_FAR_ELEMENT(header, size, header->elements + index * size)
                *place = reinterpret_cast<uint64_t>(header->elements + index * size);
                return bytecode::trap_t::none;
            }
            PYCO_SCRIPT_VM_FAR_ELEMENT(_array(_word_at(container)), size, _array(_word_at(container))->elements + index * size)
            *place = reinterpret_cast<uint64_t>(_array(_word_at(container))->elements + index * size);
            return bytecode::trap_t::none;
        }

        // ---- spans (plans/005-data 07 R23, R27, R28) ---------------------------------------------------------------

        // A span made into `to` from the source the row names: a dynamic array's elements where its storage holds
        // them, made its own first for a writable span (R5), which may run out of memory; a fixed array's in place; or
        // a span's own. Its length and its element's size beside its address, the VM's own (R28): a length is at most
        // R1's bound, and an empty one has no address. False only when a writable span's array could not be made its
        // own, the row's one trap (out_of_memory), which the handler raises out of line (AQ272).
        static bool _make_span(const context_t *context, uint8_t *to, uint8_t *from, uint32_t record, bool writable)
        {
            bytecode::record_t source = bytecode::record(bytecode::program(context->program), record);
            bytecode::span_slot_t made = {};
            if (source.kind == bytecode::record_kind_t::span)
            {
                memcpy(&made, from, sizeof(made));
            }
            else if (source.kind == bytecode::record_kind_t::fixed)
            {
                bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
                made = {.address = from, .length = shape.length, .size = shape.stride};
            }
            else
            {
                PYCO_SCRIPT_ASSERT(source.kind == bytecode::record_kind_t::array, "a span's source an array, a fixed array or a span (verify's rule, AQ295)");
                uint32_t element = source.fields.data[0];
                uint32_t length = _array_length(_word_at(from));
                made = {.address = nullptr, .length = length, .size = static_cast<uint32_t>(_stride(context->program, element))};
                if (length > 0)
                {
                    bytecode::array_header_t *header = writable ? _unique(context, from, element, length) : _array(_word_at(from));
                    if (header == nullptr)
                    {
                        return false;
                    }
                    if (writable)
                    {
                        _refer(&header->count);
                    }
                    made.address = header->elements;
                }
            }
            memcpy(to, &made, sizeof(made));
            return true;
        }

        // A part of the span at `from` made into `to` (R28), its bounds as a string's slice reads them
        // (`_slice_range`), outside the span `index_out_of_bounds`.
        static bytecode::trap_t _slice_span(uint8_t *to, const uint8_t *from, uint64_t first, uint64_t last, bool inclusive, bool is_unsigned)
        {
            bytecode::span_slot_t source = {};
            memcpy(&source, from, sizeof(source));
            uint64_t end = 0;
            if (!_slice_range(first, last, inclusive, is_unsigned, source.length, &end))
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            bytecode::span_slot_t made = {.address = first == 0 ? source.address : source.address + first * source.size, .length = static_cast<uint32_t>(end - first), .size = source.size};
            memcpy(to, &made, sizeof(made));
            return bytecode::trap_t::none;
        }

        // An element of the span at `span` by reference (R23, R28): its index compared in full against the length, its
        // address by the span's own size, which the verifier holds to the record's element and a debug build asserts.
        static bytecode::trap_t _span_place(const context_t *context, const uint8_t *span, uint64_t index, uint32_t record, uint64_t *place)
        {
            bytecode::span_slot_t view = {};
            memcpy(&view, span, sizeof(view));
            if (index >= view.length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_ASSERT(view.size == _stride(context->program, bytecode::record(bytecode::program(context->program), record).fields.data[0]), "a span's size is its record's element's (R28)");
            PYCO_SCRIPT_UNUSED(context);
            PYCO_SCRIPT_UNUSED(record);
            PYCO_SCRIPT_VM_FAR(view.address, uint64_t{view.length} * view.size, view.address + index * view.size)
            *place = reinterpret_cast<uint64_t>(view.address + index * view.size);
            return bytecode::trap_t::none;
        }

        static bytecode::trap_t _store_fixed(const context_t *context, uint8_t *fixed, const uint8_t *from, uint64_t index, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            if (index >= shape.length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(shape.stride, CHARGES.byte), bytecode::trap_t::budget_exhausted)
            uint32_t element = shape.element - bytecode::RECORD_BASE;
            uint64_t size = shape.stride;
            uint8_t *to = fixed + index * size;
            PYCO_SCRIPT_VM_FAR(fixed, uint64_t{shape.length} * size, to)
            if (_counted(context, element))
            {
                _count_record(context, element, const_cast<uint8_t *>(from), _counting_t::retain);
                _count_record(context, element, to, _counting_t::release);
            }
            memmove(to, from, size);
            return bytecode::trap_t::none;
        }

        // Every one of `length` elements at `at` a copy of the record at `from`, which its own counts outlast: retained
        // for an element before what that one held is let go.
        static void _fill_records(const context_t *context, uint8_t *at, const uint8_t *from, uint32_t element, uint32_t length, uint64_t size)
        {
            bool counted = bytecode::record_counted(context->program, element);
            for (uint64_t index = 0; index < length; index++)
            {
                uint8_t *to = at + index * size;
                if (counted)
                {
                    _count_record(context, element, const_cast<uint8_t *>(from), _counting_t::retain);
                    _count_record(context, element, to, _counting_t::release);
                }
                memmove(to, from, size);
            }
        }

        static void _fill_fixed(const context_t *context, uint8_t *fixed, const uint8_t *from, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            _fill_records(context, fixed, from, shape.element - bytecode::RECORD_BASE, shape.length, shape.stride);
        }

        // `a = b[first ..< end]` of a fixed array (09, AQ184): a storage of its own holding a copy of the elements
        // kept, each retained, since a slice can't share a frame's memory; empty, the zero word. Its bounds' bits are
        // uint64s, `..=`'s end and a negative index made so by codegen, so `first <= end <= length` is the whole test.
        // At compile time the copy is charged its bytes, and its elements when they hold counts (R28).
        static bytecode::trap_t _slice_fixed(const context_t *context, uint8_t *to, const uint8_t *fixed, uint64_t first, uint64_t end, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            if (first > end || end > shape.length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of((end - first) * shape.stride, CHARGES.byte) +
                                              steps_of(_element_counted(context->program, shape.element) ? end - first : 0, CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            uint64_t made = 0;
            if (end > first)
            {
                uint32_t element = shape.element;
                uint64_t length = end - first;
                bytecode::array_header_t *storage = _new_storage(context, element, length, length);
                if (storage == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                uint64_t stride = shape.stride;
                memcpy(storage->elements, fixed + first * stride, static_cast<size_t>(length * stride));
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, element, storage->elements, static_cast<uint32_t>(length), _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, element)
                made = reinterpret_cast<uintptr_t>(storage);
            }
            _release_array(context, to);
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _load_element(const context_t *context, uint8_t *to, uint64_t from, uint64_t index, uint32_t record)
        {
            if (index >= _array_length(from))
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(bytecode::record_layout(context->program, record).size, CHARGES.byte), bytecode::trap_t::budget_exhausted)
            uint64_t size = bytecode::record_layout(context->program, record).size;
            bytecode::array_header_t *header = _array(from);
            uint8_t *element = header->elements + index * size;
            PYCO_SCRIPT_VM_FAR_ELEMENT(header, size, element)
            // R29's order (06 R25): the element retained, the storage held, the slot released, the copy, the storage
            // let go, since the slot may have held the storage last (`tree = tree.children[0]`). A record with no count
            // releases nothing, so its element is copied alone (AQ644).
            bool counted = _counted(context, record);
            if (counted)
            {
                _count_record(context, record, element, _counting_t::retain);
                _hold_storage(header);
                _count_record(context, record, to, _counting_t::release);
            }
            _copy_bytes(to, element, size);
            if (counted)
            {
                _drop_storage(context, header);
            }
            return bytecode::trap_t::none;
        }

        static bytecode::trap_t _store_element(const context_t *context, uint8_t *slot, const uint8_t *from, uint64_t index, uint32_t record)
        {
            uint32_t length = _array_length(_word_at(slot));
            if (index >= length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, bytecode::RECORD_BASE + record, length) + bytecode::record_layout(context->program, record).size, CHARGES.byte) +
                                              steps_of(_charge_unique_counted(context, slot, bytecode::RECORD_BASE + record, length), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _own_array<false>(context, slot, bytecode::RECORD_BASE + record, length);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            uint64_t size = bytecode::record_layout(context->program, record).size;
            uint8_t *element = header->elements + index * size;
            PYCO_SCRIPT_VM_FAR_ELEMENT(header, size, element)
            if (_counted(context, record))
            {
                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);
                _count_record(context, record, element, _counting_t::release);
            }
            _copy_bytes(element, from, size);
            return bytecode::trap_t::none;
        }

        // A scalar stored at an index under its length, and one pushed, where the array isn't the slot's own yet or has
        // no room: made so first.
        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _store_shared(const context_t *context, uint8_t *slot, uint64_t index, uint8_t type, uint64_t bits)
        {
            const uint32_t length = _array_length(_word_at(slot));
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, type, length), CHARGES.byte) + steps_of(_charge_unique_counted(context, slot, type, length), CHARGES.element), bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _unique(context, slot, type, length);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            PYCO_SCRIPT_VM_FAR_ELEMENT(header, bytecode::scalar_size(static_cast<bytecode::type_t>(type)), _element_at(header->elements, index, type))
            _store_element_of(header->elements, index, type, bits);
            return bytecode::trap_t::none;
        }

        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _push_shared(const context_t *context, uint8_t *slot, uint8_t type, uint64_t bits)
        {
            const uint64_t room = uint64_t{_array_length(_word_at(slot))} + 1;
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, type, room), CHARGES.byte) + steps_of(_charge_unique_counted(context, slot, type, room), CHARGES.element), bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _unique(context, slot, type, room);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            PYCO_SCRIPT_ASSERT(header->length < header->capacity, "an element pushed into the array's own room (08/04 U11)");
            _store_element_of(header->elements, uint64_t{header->length}, type, bits);
            header->length++;
            return bytecode::trap_t::none;
        }

        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _push_element(const context_t *context, uint8_t *slot, const uint8_t *from, uint32_t record)
        {
            uint32_t length = _array_length(_word_at(slot));
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, bytecode::RECORD_BASE + record, uint64_t{length} + 1) + bytecode::record_layout(context->program, record).size, CHARGES.byte) +
                                              steps_of(_charge_unique_counted(context, slot, bytecode::RECORD_BASE + record, uint64_t{length} + 1), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _own_array<true>(context, slot, bytecode::RECORD_BASE + record, uint64_t{length} + 1);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            uint64_t size = bytecode::record_layout(context->program, record).size;
            if (_counted(context, record))
            {
                _count_record(context, record, const_cast<uint8_t *>(from), _counting_t::retain);
            }
            _copy_bytes(header->elements + uint64_t{length} * size, from, size);
            header->length = length + 1;
            return bytecode::trap_t::none;
        }

        // The last element moved out, its counts with it; the storage held across the slot's release (R29's order, 06
        // R25: `tree = tree.children.pop()`), let go after the copy.
        static bytecode::trap_t _pop_element(const context_t *context, uint8_t *to, uint8_t *slot, uint32_t record)
        {
            uint32_t length = _array_length(_word_at(slot));
            if (length == 0)
            {
                return bytecode::trap_t::array_empty;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, bytecode::RECORD_BASE + record, length) + bytecode::record_layout(context->program, record).size, CHARGES.byte) +
                                              steps_of(_charge_unique_counted(context, slot, bytecode::RECORD_BASE + record, length), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _own_array<false>(context, slot, bytecode::RECORD_BASE + record, length);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            uint64_t size = bytecode::record_layout(context->program, record).size;
            header->length = length - 1;
            const uint8_t *last = header->elements + uint64_t{header->length} * size;
            // The counted copy is a path of its own: with one copy for both, asked twice, `_execute`, where this stands
            // inline, spills in nine other rows' handlers (handler_table.txt).
            if (_counted(context, record))
            {
                _hold_storage(header);
                _count_record(context, record, to, _counting_t::release);
                memcpy(to, last, size);
                _drop_storage(context, header);
                return bytecode::trap_t::none;
            }
            memcpy(to, last, size);
            return bytecode::trap_t::none;
        }

        // `split` (10, plans/005-data 06 R16): the pieces of `text` between each occurrence of `separator`, each a
        // string of the run's (an empty one the zero word), so n occurrences give n + 1 pieces and "" gives [""]; an
        // empty separator traps first. Written whole into `to`, of `string`'s record's elements; refused, nothing kept.
        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _split_text(const context_t *context, uint8_t *to, uint64_t text, uint64_t separator, uint32_t string)
        {
            core::string_view_t whole = _text_view(text);
            core::string_view_t needle = _text_view(separator);
            if (needle.length == 0)
            {
                return bytecode::trap_t::empty_separator;
            }
            uint64_t pieces = 1;
            // A piece's own work is about the same whether it is empty or not (AQ787), and it is known only as it is
            // found, so what they cost is held as the search goes, a text of separators alone being all pieces.
            PYCO_SCRIPT_VM_OPERATION_UNITS(charged)
            PYCO_SCRIPT_VM_ROUTINE_COUNT(charged, 1, CHARGES.piece, bytecode::trap_t::budget_exhausted)
            for (uint32_t at = 0, found = 0; core::find_bytes({.data = whole.data + at, .length = whole.length - at}, needle, &found); at += found + needle.length)
            {
                pieces++;
                PYCO_SCRIPT_VM_ROUTINE_COUNT(charged, 1, CHARGES.piece, bytecode::trap_t::budget_exhausted)
            }
            // Its pieces' blocks are counted as the allocator makes them (R30's block made), the bytes read here.
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(whole.length, CHARGES.byte), bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *made = _new_storage(context, bytecode::RECORD_BASE + string, 0, pieces);
            if (made == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            uint64_t held = reinterpret_cast<uintptr_t>(made);
            uint32_t at = 0;
            for (uint64_t piece = 0; piece < pieces; piece++)
            {
                uint32_t found = whole.length - at;
                if (piece + 1 < pieces)
                {
                    core::find_bytes({.data = whole.data + at, .length = whole.length - at}, needle, &found);
                }
                uint64_t word = found == 0 ? 0 : _new_text(context, found, found);
                if (found > 0 && word == 0)
                {
                    _release_array(context, reinterpret_cast<uint8_t *>(&held));
                    return bytecode::trap_t::out_of_memory;
                }
                if (found > 0)
                {
                    memcpy(_text_bytes(word), whole.data + at, found);
                }
                _set_word(made->elements + piece * 8, word);
                made->length = static_cast<uint32_t>(piece + 1);
                at += found + needle.length;
            }
            _release_array(context, to);
            _set_word(to, held);
            return bytecode::trap_t::none;
        }

        // The byte at an offset, the code point there, or the next one's offset, by the row.
        static bytecode::trap_t _text_at(uint64_t word, int32_t offset, opcode_t row, uint64_t *result)
        {
            if (offset < 0 || static_cast<uint64_t>(offset) >= _text_length(word))
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            const uint8_t *bytes = _text_bytes(word);
            if (row == opcode_t::string_byte)
            {
                *result = bytes[offset];
                return bytecode::trap_t::none;
            }
            uint32_t code_point = 0;
            uint32_t taken = core::decode_utf8(reinterpret_cast<const char *>(bytes) + offset, _text_length(word) - static_cast<uint32_t>(offset), &code_point);
            if (taken == 0)
            {
                return bytecode::trap_t::string_boundary;
            }
            *result = row == opcode_t::string_decode ? code_point : static_cast<uint64_t>(offset) + taken;
            return bytecode::trap_t::none;
        }

        // Two structs of `record` compared field by field in declaration order (R8), on a walk stack of its own, one
        // entry a nesting level (K3): a plain record, with no float and no padding, by its bytes; an enum by its tag,
        // then its case's payload alone, in its entry's place (plans/005-data 03 R9). A record nests at most
        // RECORD_DEPTH_MAXIMUM deep (R21, record_depth), so the stack is that many entries, never allocated.
        // Whether a record is an optional's (005/04 R5), which the case rows' bodies ask, a macro's parameter named
        // `kind` among theirs.
        static bool _is_optional_record(const bytecode::verified_program_t *verified, uint32_t record)
        {
            return bytecode::record(bytecode::program(verified), record).kind == bytecode::record_kind_t::optional;
        }

        // An entry of the equality walk, 24 bytes: two records, `next` the next field; or two arrays' elements, `type`
        // their type with _WALK_ELEMENTS set, `next` how many are left, `left` and `right` the next pair, each side its
        // own bytes, since an array's elements are in storage of their own. The walk's first _COUNT_WALK entries are
        // on the stack, about 3 KiB, under a stack probe's page (R26); a walk that outgrows them, a type that holds an
        // array of itself (06 R25), goes on in entries from the run's allocator, the same entries in the same order, so
        // 06's order and step counts stand, and a refusal ends the compare `out_of_memory`.
        struct _equal_entry_t
        {
            const uint8_t *left;
            const uint8_t *right;
            uint32_t type;
            uint32_t next;
        };

        struct _equal_walk_t
        {
            _equal_entry_t fixed[_COUNT_WALK];
            _equal_entry_t *entries; // `fixed`, or the allocator's
            uint32_t count;
            uint32_t capacity;
        };

        // The walk one entry taller; false when the allocator refused.
        static bool _equal_push(const context_t *context, _equal_walk_t *walk, const _equal_entry_t &entry)
        {
            if (walk->count == walk->capacity)
            {
                uint32_t capacity = walk->capacity * 2;
                auto *grown = static_cast<_equal_entry_t *>(core::allocate(context->run_allocator, sizeof(_equal_entry_t) * capacity, alignof(_equal_entry_t)));
                if (grown == nullptr)
                {
                    return false;
                }
                memcpy(grown, walk->entries, sizeof(_equal_entry_t) * walk->count);
                if (walk->entries != walk->fixed)
                {
                    core::free(context->run_allocator, walk->entries, sizeof(_equal_entry_t) * walk->capacity, alignof(_equal_entry_t));
                }
                walk->entries = grown;
                walk->capacity = capacity;
            }
            walk->entries[walk->count++] = entry;
            return true;
        }

        static void _equal_done(const context_t *context, _equal_walk_t *walk)
        {
            if (walk->entries != walk->fixed)
            {
                core::free(context->run_allocator, walk->entries, sizeof(_equal_entry_t) * walk->capacity, alignof(_equal_entry_t));
            }
        }


        constexpr uint32_t _WALK_ELEMENTS = 1u << 31;
        // A dynamic array's elements, each pair one step (R33); a fixed array's own count nothing (R35), its frame
        // bounding them, as a struct's fields count nothing.
        constexpr uint32_t _WALK_COUNTED = 1u << 30;
        // Two maps of one length (005/07 R9): `left` and `right` their blocks, `next` the left's next entry.
        constexpr uint32_t _WALK_MAP_PAIRS = 1u << 29;
        static_assert(sizeof(_equal_entry_t) == 24, "an equality walk entry of 24 bytes");

        static inline uint64_t _step_limit(const context_t *context);

        // What `==` found (R33): equal, unequal, the budget spent or an interrupt met at an element pair, or the walk's
        // entries refused by the allocator (06 R25: `out_of_memory`).
        enum class _equality_t : uint8_t
        {
            equal,
            unequal,
            exhausted,
            refused,
        };

        // Two records' equality, walked depth first in field and element order, stopping at the first difference: each
        // pair of a dynamic array's elements it reaches spends one of the run's steps, the differing pair included,
        // the budget and the interrupt read there as the `step` row reads them (R33), so a walk ends within one pair of
        // an interrupt however long its arrays. Arrays of two lengths count nothing, and two arrays sharing one storage
        // are walked as any two are (11: each pair a step, whatever the storage, so no count depends on what shares).
        //
        // The charging VM charges besides (R24, AQ499 to AQ501, AQ517), each a running count of the walk's whole:
        // each turn of the walk a visit, whatever it stands at, a field, an element or a key's pair, so a record's
        // shape and a fixed array's length, which the run counts nothing, are paid; the bytes two strings' order and
        // two plain records' `memcmp` read, both operands' together; and the removed entries a map pair's walk passes.
        // Its keys' lookups are charged as `map_find`'s row is: its fixed charge, its probes, and the key's hash.
        static _equality_t _equal_walk(const context_t *context, _equal_walk_t *walk, uint64_t *steps)
        {
            const bytecode::verified_program_t *verified = context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            PYCO_SCRIPT_VM_OPERATION_UNITS(compared_bytes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(visits)
            PYCO_SCRIPT_VM_OPERATION_UNITS(dead_entries)
            PYCO_SCRIPT_VM_OPERATION_UNITS(probes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(key_visits)
            while (walk->count > 0)
            {
                PYCO_SCRIPT_VM_ROUTINE_COUNT(visits, 1, CHARGES.visit, _equality_t::exhausted)
                _equal_entry_t &top = walk->entries[walk->count - 1];
                if (top.type & _WALK_MAP_PAIRS)
                {
                    // Each live key of the left looked up in the right, a step a key (R9, R33), in any order and with
                    // no shortcut by a shared block: a value may be a NaN. A key the right lacks ends it unequal; its
                    // value compared with the right's, a record's pushed.
                    auto *left = reinterpret_cast<bytecode::map_header_t *>(const_cast<uint8_t *>(top.left));
                    auto *right = reinterpret_cast<bytecode::map_header_t *>(const_cast<uint8_t *>(top.right));
                    while (top.next < left->used && _stored_hash(_map_entry(left, top.next)) == bytecode::MAP_DEAD)
                    {
                        PYCO_SCRIPT_VM_ROUTINE_COUNT(dead_entries, 1, CHARGES.dead_entry, _equality_t::exhausted)
                        top.next++;
                    }
                    if (top.next == left->used)
                    {
                        walk->count--;
                        continue;
                    }
                    if (++*steps > _step_limit(context)) [[unlikely]]
                    {
                        return _equality_t::exhausted;
                    }
                    PYCO_SCRIPT_VM_ROUTINE_CHARGE(1, _equality_t::exhausted)
                    uint8_t *entry = _map_entry(left, top.next++);
                    const uint8_t *key = _entry_key(entry);
                    PYCO_SCRIPT_VM_ROUTINE_CHARGE(CHARGES.rows[static_cast<uint32_t>(opcode_t::map_find)], _equality_t::exhausted)
                    PYCO_SCRIPT_VM_ROUTINE_COUNT(compared_bytes, bytecode::map_key_size(verified, right->key, key).bytes, CHARGES.byte, _equality_t::exhausted)
                    PYCO_SCRIPT_VM_ROUTINE_COUNT(key_visits, bytecode::map_key_size(verified, right->key, key).visits, CHARGES.key_visit, _equality_t::exhausted)
                    uint32_t found = _map_find(context, right, key, bytecode::map_hash(verified, right->key, key, right->seed) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&compared_bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&key_visits));
                    PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, _equality_t::exhausted)
                    PYCO_SCRIPT_VM_ROUTINE_SETTLE(compared_bytes, CHARGES.byte, _equality_t::exhausted)
                    PYCO_SCRIPT_VM_ROUTINE_SETTLE(key_visits, CHARGES.key_visit, _equality_t::exhausted)
                    if (found == UINT32_MAX)
                    {
                        return _equality_t::unequal;
                    }
                    const uint8_t *mine = _entry_value(left, entry);
                    const uint8_t *theirs = _entry_value(right, _map_entry(right, found));
                    if (left->value < bytecode::TYPE_COUNT)
                    {
                        if (!_fields_equal(mine, theirs, left->value))
                        {
                            return _equality_t::unequal;
                        }
                        continue;
                    }
                    if (!_equal_push(context, walk, {.left = mine, .right = theirs, .type = left->value - bytecode::RECORD_BASE, .next = 0}))
                    {
                        return _equality_t::refused;
                    }
                    continue;
                }
                if (top.type & _WALK_ELEMENTS)
                {
                    // Two arrays of one length, element by element (plans/005-data 06 R10): no shortcut by their words
                    // or their storage, since an element may be a NaN, which equals nothing (the auditor's addition).
                    if (top.next == 0)
                    {
                        walk->count--;
                        continue;
                    }
                    if ((top.type & _WALK_COUNTED) != 0 && (++*steps > _step_limit(context))) [[unlikely]]
                    {
                        return _equality_t::exhausted;
                    }
                    PYCO_SCRIPT_VM_ROUTINE_CHARGE((top.type & _WALK_COUNTED) != 0 ? 1 : 0, _equality_t::exhausted)
                    uint32_t element = top.type & ~(_WALK_ELEMENTS | _WALK_COUNTED);
                    const uint8_t *first = top.left;
                    const uint8_t *second = top.right;
                    uint64_t stride = _stride(verified, element);
                    top.next--;
                    top.left += stride;
                    top.right += stride;
                    if (element < bytecode::TYPE_COUNT)
                    {
                        if (!_fields_equal(first, second, element))
                        {
                            return _equality_t::unequal;
                        }
                        continue;
                    }
                    if (!_equal_push(context, walk, {.left = first, .right = second, .type = element - bytecode::RECORD_BASE, .next = 0}))
                    {
                        return _equality_t::refused;
                    }
                    continue;
                }
                if (bytecode::record_plain(verified, top.type))
                {
                    PYCO_SCRIPT_VM_ROUTINE_COUNT(compared_bytes, 2 * bytecode::record_layout(verified, top.type).size, CHARGES.byte, _equality_t::exhausted)
                    if (memcmp(top.left, top.right, bytecode::record_layout(verified, top.type).size) != 0)
                    {
                        return _equality_t::unequal;
                    }
                    walk->count--;
                    continue;
                }
                bytecode::record_t row = bytecode::record(program, top.type);
                if (row.kind == bytecode::record_kind_t::string)
                {
                    // By its bytes (plans/005-data 05 R4).
                    PYCO_SCRIPT_VM_ROUTINE_COUNT(compared_bytes, _charge_order(_word_at(top.left), _word_at(top.right)), CHARGES.byte, _equality_t::exhausted)
                    if (_text_order(_word_at(top.left), _word_at(top.right)) != 0)
                    {
                        return _equality_t::unequal;
                    }
                    walk->count--;
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::array)
                {
                    uint64_t first = _word_at(top.left);
                    uint64_t second = _word_at(top.right);
                    if (_array_length(first) != _array_length(second))
                    {
                        return _equality_t::unequal;
                    }
                    if (_array_length(first) == 0)
                    {
                        walk->count--;
                        continue;
                    }
                    top = {.left = _array(first)->elements, .right = _array(second)->elements, .type = row.fields.data[0] | _WALK_ELEMENTS | _WALK_COUNTED, .next = _array_length(first)};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::map)
                {
                    uint64_t first = _word_at(top.left);
                    uint64_t second = _word_at(top.right);
                    if (_map_length(first) != _map_length(second))
                    {
                        return _equality_t::unequal;
                    }
                    if (_map_length(first) == 0)
                    {
                        walk->count--;
                        continue;
                    }
                    top = {.left = reinterpret_cast<const uint8_t *>(_map(first)), .right = reinterpret_cast<const uint8_t *>(_map(second)), .type = _WALK_MAP_PAIRS, .next = 0};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::span)
                {
                    // Two spans as two arrays (005/07 R23): their lengths, then element by element where their
                    // storage holds them, counted as an array's are, since a span may be as long.
                    bytecode::span_slot_t first = {};
                    bytecode::span_slot_t second = {};
                    memcpy(&first, top.left, sizeof(first));
                    memcpy(&second, top.right, sizeof(second));
                    if (first.length != second.length)
                    {
                        return _equality_t::unequal;
                    }
                    if (first.length == 0)
                    {
                        walk->count--;
                        continue;
                    }
                    top = {.left = first.address, .right = second.address, .type = row.fields.data[0] | _WALK_ELEMENTS | _WALK_COUNTED, .next = first.length};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::fixed)
                {
                    // Element by element in place, as two arrays of its length (005/06 R2, R10), none counted (R33).
                    top = {.left = top.left, .right = top.right, .type = row.fields.data[0] | _WALK_ELEMENTS, .next = row.length};
                    continue;
                }
                core::view_t<const uint32_t> fields = row.fields;
                if (top.next == fields.count)
                {
                    walk->count--;
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::optional)
                {
                    // By presence, then the value where both have one (plans/005-data 04 R6).
                    uint64_t presence = bytecode::presence_offset(verified, top.type);
                    if (top.left[presence] != top.right[presence])
                    {
                        return _equality_t::unequal;
                    }
                    if (top.left[presence] == 0)
                    {
                        walk->count--;
                        continue;
                    }
                    top = {.left = top.left, .right = top.right, .type = fields.data[0] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::enumeration)
                {
                    uint32_t tags[2] = {};
                    memcpy(&tags[0], top.left, sizeof(uint32_t));
                    memcpy(&tags[1], top.right, sizeof(uint32_t));
                    if (tags[0] != tags[1])
                    {
                        return _equality_t::unequal;
                    }
                    uint64_t offset = bytecode::field_offset(verified, top.type, tags[0]);
                    top = {.left = top.left + offset, .right = top.right + offset, .type = fields.data[tags[0]] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                }
                // The rest are the fields shape's, named by record_shape (AQ295), never a kind fallen through: the
                // verifier's `equatable` keeps an interface's pair and a function value's out of every equality
                // (AQ435).
                PYCO_SCRIPT_ASSERT(bytecode::record_shape(row.kind) == bytecode::record_shape_t::fields, "a struct's, a vector's, a quat's or a matrix's fields");
                uint32_t field = top.next++;
                uint32_t type = fields.data[field];
                uint64_t at = bytecode::field_offset(verified, top.type, field);
                if (type < bytecode::TYPE_COUNT)
                {
                    if (!_fields_equal(top.left + at, top.right + at, type))
                    {
                        return _equality_t::unequal;
                    }
                    continue;
                }
                if (!_equal_push(context, walk, {.left = top.left + at, .right = top.right + at, .type = type - bytecode::RECORD_BASE, .next = 0}))
                {
                    return _equality_t::refused;
                }
            }
            return _equality_t::equal;
        }

        static _equality_t _records_equal(const context_t *context, uint32_t record, const uint8_t *left, const uint8_t *right, uint64_t *steps)
        {
            // Its fixed entries, 3 KiB, are left as they are, each written before it is read (AQ517): a search's every
            // record pair begins a walk.
            _equal_walk_t walk;
            walk.entries = walk.fixed;
            walk.count = 0;
            walk.capacity = _COUNT_WALK;
            walk.entries[walk.count++] = {.left = left, .right = right, .type = record, .next = 0};
            _equality_t equality = _equal_walk(context, &walk, steps);
            _equal_done(context, &walk);
            return equality;
        }

        // ---- 09's other methods (005/06-2c) -------------------------------------------------------------------------
        //
        // Each decides its trap first (R16): an index's bounds, a negative count, the budget, before anything is made
        // or moved; then a writing one makes its dynamic array its own (`_unique`), a fixed array's place being its
        // frame's. A record's counts move with it, a copy retaining what it writes before it releases what it
        // overwrites. A dynamic array's element is its header's, asked only of a non-empty one; the rows that make an
        // empty array's storage (`insert`, `reserve`) or write its `none` (`last`) carry their element's type or
        // record.

        // The elements a method works on: a dynamic array's storage, each pair it compares one step (R33), or a fixed
        // array's place in its frame, whose own pairs count nothing.
        struct _elements_t
        {
            uint8_t *at;
            uint32_t element;
            uint32_t length;
            uint64_t stride;
            bool counted;
        };

        static _elements_t _dynamic_elements(const context_t *context, uint64_t word)
        {
            if (word == 0)
            {
                return {.at = nullptr, .element = 0, .length = 0, .stride = 0, .counted = true};
            }
            bytecode::array_header_t *header = _array(word);
            return {.at = header->elements, .element = header->element, .length = header->length, .stride = _stride(context->program, header->element), .counted = true};
        }

#if PYCO_SCRIPT_VM_CHARGING
        // The second list's helpers for a whole array's elements (R24, R26): their bytes, and those holding a count.
        static uint64_t _charge_elements_bytes(const context_t *context, uint64_t word)
        {
            _elements_t elements = _dynamic_elements(context, word);
            return uint64_t{elements.length} * elements.stride;
        }

        // An array's elements moved by a copy each (`reversed`).
        static uint64_t _charge_elements_moved(const context_t *context, uint64_t word)
        {
            return _dynamic_elements(context, word).length;
        }

        // A fixed array's `reversed` (_reverse_fixed): into another place, its bytes copied an element at a time and
        // its counted elements retained; in place, half its elements exchanged with the other half byte by byte.
        static uint64_t _charge_fixed_reversed_bytes(const context_t *context, const uint8_t *to, const uint8_t *from, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return to == from ? 0 : uint64_t{shape.length} * shape.stride;
        }

        static uint64_t _charge_fixed_reversed_moved(const context_t *context, const uint8_t *to, const uint8_t *from, uint32_t record)
        {
            return to == from ? 0 : bytecode::fixed_shape(context->program, record).length;
        }

        static uint64_t _charge_fixed_reversed_counted(const context_t *context, const uint8_t *to, const uint8_t *from, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return to != from && _element_counted(context->program, shape.element) ? shape.length : 0;
        }

        static uint64_t _charge_fixed_reversed_swapped(const context_t *context, const uint8_t *to, const uint8_t *from, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return to == from ? uint64_t{shape.length / 2} * shape.stride : 0;
        }

        // A fixed array's `swap`: an element's bytes exchanged one at a time.
        static uint64_t _charge_fixed_swapped(const context_t *context, uint32_t record)
        {
            return bytecode::fixed_shape(context->program, record).stride;
        }

        static uint64_t _charge_elements_counted(const context_t *context, uint64_t word)
        {
            _elements_t elements = _dynamic_elements(context, word);
            return elements.length > 0 && _element_counted(context->program, elements.element) ? elements.length : 0;
        }

        // A pair a sort compares (AQ500, R28): the bytes two strings' order reads, as `_charge_order` gives; none for
        // two scalars, whose pairs `sort`'s own charge pays (R33).
        static uint64_t _charge_sorted_pair(const uint8_t *first, const uint8_t *second, uint32_t element)
        {
            return element >= bytecode::RECORD_BASE ? _charge_order(_word_at(first), _word_at(second)) : 0;
        }

        // `sort_by`'s moves: its elements copied out in their keys' order, one at a time, and back whole
        // (_sort_elements_by), in bytes and in elements moved one at a time.
        static uint64_t _charge_sort_moved(const _elements_t &elements)
        {
            return elements.length < 2 ? 0 : 2 * uint64_t{elements.length} * elements.stride;
        }

        static uint64_t _charge_sort_moved_elements(const _elements_t &elements)
        {
            return elements.length < 2 ? 0 : elements.length;
        }
#endif

        static _elements_t _fixed_elements(const context_t *context, uint8_t *fixed, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return {.at = fixed, .element = shape.element, .length = shape.length, .stride = shape.stride, .counted = false};
        }

        // The first element equal to the value, `*found` its index or the length: a record's value the slot at `slot`,
        // a scalar's the register bits `bits`. Each pair of a dynamic array's own spends one step, and a record's walk
        // what it counts (R33), the budget and the interrupt read at each, as the `step` row reads them. The
        // charging VM charges besides (R24, AQ501, AQ517): a fixed array's pairs, which the run counts nothing, an
        // element each; a dynamic one's scalar pairs the pair's rate, past the step each spends; and each record pair
        // what `equal_records` pays before its walk, whose visits and bytes the walk charges.
        static _equality_t _search(const context_t *context, const _elements_t &elements, const uint8_t *slot, uint64_t bits, uint64_t *steps, uint32_t *found)
        {
            *found = elements.length;
            PYCO_SCRIPT_VM_OPERATION_UNITS(compared_elements)
            PYCO_SCRIPT_VM_OPERATION_UNITS(pairs)
            uint64_t field = 0;
            if (elements.length > 0 && elements.element < bytecode::TYPE_COUNT)
            {
                _store_field(reinterpret_cast<uint8_t *>(&field), static_cast<uint8_t>(elements.element), bits);
                slot = reinterpret_cast<const uint8_t *>(&field);
            }
            for (uint32_t index = 0; index < elements.length; index++)
            {
                if (elements.counted && (++*steps > _step_limit(context))) [[unlikely]]
                {
                    return _equality_t::exhausted;
                }
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(elements.counted ? 1 : 0, _equality_t::exhausted)
                PYCO_SCRIPT_VM_ROUTINE_COUNT(compared_elements, elements.counted ? 0 : 1, CHARGES.element, _equality_t::exhausted)
                PYCO_SCRIPT_VM_ROUTINE_COUNT(pairs, elements.counted && elements.element < bytecode::TYPE_COUNT ? 1 : 0, CHARGES.pair, _equality_t::exhausted)
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(elements.element < bytecode::TYPE_COUNT ? 0 : CHARGES.rows[static_cast<uint32_t>(opcode_t::equal_records)], _equality_t::exhausted)
                const uint8_t *at = elements.at + index * elements.stride;
                _equality_t equality = _equality_t::unequal;
                if (elements.element < bytecode::TYPE_COUNT)
                {
                    equality = _fields_equal(at, slot, elements.element) ? _equality_t::equal : _equality_t::unequal;
                }
                else
                {
                    equality = _records_equal(context, elements.element - bytecode::RECORD_BASE, at, slot, steps);
                }
                if (equality != _equality_t::unequal)
                {
                    *found = equality == _equality_t::equal ? index : elements.length;
                    return equality;
                }
            }
            return _equality_t::unequal;
        }

        // `index_of`'s `?int32` written whole at `to`: the index and its presence, or `none` (005/04 R5). It holds
        // nothing counted.
        static void _write_index(uint8_t *to, uint32_t found, uint32_t length)
        {
            uint64_t presence = 0;
            bytecode::layout_t layout = bytecode::lay_out_optional(bytecode::scalar_layout(bytecode::type_t::int32), &presence);
            memset(to, 0, static_cast<size_t>(layout.size));
            if (found < length)
            {
                int32_t index = static_cast<int32_t>(found);
                memcpy(to, &index, sizeof(index));
                to[presence] = 1;
            }
        }

        // `last`'s `?T`, of `record`, written whole at `to`: the last element and its presence, or `none`, the element
        // retained and the array's storage (`word`'s) held before what `to` held is released, and let go after the copy
        // (R29's order, 06 R25).
        static void _write_last(const context_t *context, uint8_t *to, uint32_t record, uint64_t word)
        {
            _elements_t elements = _dynamic_elements(context, word);
            uint8_t *last = elements.length > 0 ? elements.at + uint64_t{elements.length - 1} * elements.stride : nullptr;
            bool counted = _counted(context, record);
            bool held = counted && last != nullptr;
            if (held)
            {
                _count_elements(context, elements.element, last, 1, _counting_t::retain);
                _hold_storage(_array(word));
            }
            if (counted)
            {
                _count_record(context, record, to, _counting_t::release);
            }
            memset(to, 0, static_cast<size_t>(bytecode::record_layout(context->program, record).size));
            if (last != nullptr)
            {
                memcpy(to, last, static_cast<size_t>(elements.stride));
                to[bytecode::presence_offset(context->program, record)] = 1;
            }
            if (held)
            {
                _drop_storage(context, _array(word));
            }
        }

        // `sort`'s order (09, 11): an integer's by its type; a float's by `<`, every NaN after every number and equal
        // to every other NaN, -0.0 equal to 0.0; a string's by its bytes.
        static bool _ordered_before(const uint8_t *first, const uint8_t *second, uint32_t element)
        {
            if (element >= bytecode::RECORD_BASE)
            {
                return _text_order(_word_at(first), _word_at(second)) < 0;
            }
            uint64_t one = _load_field(first, static_cast<uint8_t>(element));
            uint64_t other = _load_field(second, static_cast<uint8_t>(element));
            switch (static_cast<bytecode::type_t>(element))
            {
            case bytecode::type_t::float32:
            {
                float32_t a = core::from_bits<float32_t>(one);
                float32_t b = core::from_bits<float32_t>(other);
                return a == a && (b != b || a < b);
            }
            case bytecode::type_t::float64:
            {
                float64_t a = core::from_bits<float64_t>(one);
                float64_t b = core::from_bits<float64_t>(other);
                return a == a && (b != b || a < b);
            }
            case bytecode::type_t::int8:
            case bytecode::type_t::int16:
            case bytecode::type_t::int32:
            case bytecode::type_t::int64:
                return static_cast<int64_t>(one) < static_cast<int64_t>(other);
            default:
                return one < other;
            }
        }

        // `sort`'s and `sort_by`'s order (09, 11; 006/01 R13): the keys' place, stride and element for `sort_by`, the
        // element alone for `sort`. The charging VM's sort counts the bytes each comparison reads as it goes, in
        // `bytes`, and adds the steps they make whole to its count, `steps` (R28): stable_sort is core's and cannot
        // stop, so the charge follows the comparisons, and the row's out-of-line entry holds the budget after it.
        struct _sort_order_t
        {
            const uint8_t *at;
            uint64_t stride;
            uint32_t element;
            PYCO_SCRIPT_VM_ORDER_MEMBERS
        };

        template <typename T>
        static bool _sorts_before(const T &first, const T &second, void *user_data)
        {
            _sort_order_t *order = static_cast<_sort_order_t *>(user_data);
            PYCO_SCRIPT_VM_ORDER_COUNT(order, _charge_sorted_pair(reinterpret_cast<const uint8_t *>(&first), reinterpret_cast<const uint8_t *>(&second), order->element), CHARGES.byte)
            return _ordered_before(reinterpret_cast<const uint8_t *>(&first), reinterpret_cast<const uint8_t *>(&second), order->element);
        }

        // `sort`'s charge (R33): length x ceil(log2(length)) steps, none under two elements, a fixed array's as a
        // dynamic one's, since a sort's work passes its data's size; added, then held to the budget, the interrupt
        // read with it. False when it passes them, before anything is made or moved. The charging VM charges each
        // of those pairs the pair's rate past its step (AQ517).
        static bool _sort_charged(const context_t *context, const _elements_t &elements, uint64_t *steps)
        {
            if (elements.length < 2)
            {
                return true;
            }
            uint64_t levels = 0;
            while ((uint64_t{1} << levels) < elements.length)
            {
                levels++;
            }
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(uint64_t{elements.length} * levels + steps_of(uint64_t{elements.length} * levels, CHARGES.pair), false)
            *steps += uint64_t{elements.length} * levels;
            return *steps <= _step_limit(context);
        }

        // The elements sorted stably, by their size's word, with a scratch of their size from the run's allocator:
        // false when it refused, the elements as they were.
        static bool _sort_elements(const context_t *context, const _elements_t &elements)
        {
            _sort_order_t order = {.at = nullptr, .stride = 0, .element = elements.element PYCO_SCRIPT_VM_ORDER_FIELDS(context)};
            switch (elements.stride)
            {
            case 1:
                return core::stable_sort<uint8_t>({.data = elements.at, .count = elements.length}, _sorts_before<uint8_t>, &order, context->run_allocator);
            case 2:
                return core::stable_sort<uint16_t>({.data = reinterpret_cast<uint16_t *>(elements.at), .count = elements.length}, _sorts_before<uint16_t>, &order, context->run_allocator);
            case 4:
                return core::stable_sort<uint32_t>({.data = reinterpret_cast<uint32_t *>(elements.at), .count = elements.length}, _sorts_before<uint32_t>, &order, context->run_allocator);
            default:
                PYCO_SCRIPT_ASSERT(elements.stride == 8, "a sorted element of 1, 2, 4 or 8 bytes");
                return core::stable_sort<uint64_t>({.data = reinterpret_cast<uint64_t *>(elements.at), .count = elements.length}, _sorts_before<uint64_t>, &order, context->run_allocator);
            }
        }

        // `sort_by`'s keys' order (006/01 R13): two indexes compared by their keys as `sort` compares them.
        static bool _key_before(uint32_t first, uint32_t second, void *user_data)
        {
            _sort_order_t *keys = static_cast<_sort_order_t *>(user_data);
            PYCO_SCRIPT_VM_ORDER_COUNT(keys, _charge_sorted_pair(keys->at + first * keys->stride, keys->at + second * keys->stride, keys->element), CHARGES.byte)
            return _ordered_before(keys->at + first * keys->stride, keys->at + second * keys->stride, keys->element);
        }

        // The elements moved stably into the order of their keys, which are as many, by core's one routine: the order
        // found from the keys alone before any element moves, then the elements copied out in it and back, byte for
        // byte, so their counts stay with them. False when the run's allocator refused, the elements as they were.
        static bool _sort_elements_by(const context_t *context, const _elements_t &elements, const _elements_t &keys)
        {
            if (elements.length < 2)
            {
                return true;
            }
            size_t order_bytes = 0;
            size_t moved_bytes = 0;
            if (!core::byte_size(elements.length, sizeof(uint32_t), &order_bytes) || !core::byte_size(elements.length, elements.stride, &moved_bytes))
            {
                return false;
            }
            uint32_t *order = static_cast<uint32_t *>(core::allocate(context->run_allocator, order_bytes, alignof(uint32_t)));
            uint8_t *moved = order != nullptr ? static_cast<uint8_t *>(core::allocate(context->run_allocator, moved_bytes, bytecode::PLACE_ALIGNMENT)) : nullptr;
            _sort_order_t by = {.at = keys.at, .stride = keys.stride, .element = keys.element PYCO_SCRIPT_VM_ORDER_FIELDS(context)};
            bool ordered = moved != nullptr && core::stable_order(order, elements.length, _key_before, &by, context->run_allocator);
            if (ordered)
            {
                for (uint32_t index = 0; index < elements.length; index++)
                {
                    memcpy(moved + uint64_t{index} * elements.stride, elements.at + uint64_t{order[index]} * elements.stride, static_cast<size_t>(elements.stride));
                }
                memcpy(elements.at, moved, moved_bytes);
            }
            if (moved != nullptr)
            {
                core::free(context->run_allocator, moved, moved_bytes, bytecode::PLACE_ALIGNMENT);
            }
            if (order != nullptr)
            {
                core::free(context->run_allocator, order, order_bytes, alignof(uint32_t));
            }
            return ordered;
        }

        // The elements at `first` and `second` exchanged, byte for byte: their counts stay with them.
        static void _swap_elements(const _elements_t &elements, uint64_t first, uint64_t second)
        {
            uint8_t *one = elements.at + first * elements.stride;
            uint8_t *other = elements.at + second * elements.stride;
            for (uint64_t at = 0; at < elements.stride; at++)
            {
                uint8_t kept = one[at];
                one[at] = other[at];
                other[at] = kept;
            }
        }

        // A dynamic array's `reversed` into the array word at `to`: a storage of its own, each element retained, then
        // what `to` held released, so `to` may be the source's slot. Empty, the zero word.
        static bytecode::trap_t _reverse_array(const context_t *context, uint8_t *to, const _elements_t &elements)
        {
            uint64_t made = 0;
            if (elements.length > 0)
            {
                bytecode::array_header_t *storage = _new_storage(context, elements.element, elements.length, elements.length);
                if (storage == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                for (uint32_t index = 0; index < elements.length; index++)
                {
                    memcpy(storage->elements + uint64_t{index} * elements.stride, elements.at + uint64_t{elements.length - 1 - index} * elements.stride, static_cast<size_t>(elements.stride));
                }
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, elements.element, storage->elements, elements.length, _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, elements.element)
                made = reinterpret_cast<uintptr_t>(storage);
            }
            _release_array(context, to);
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        // A fixed array's `reversed` into the place at `to`, of the source's record: in place when it is the source,
        // its counts unchanged; else each element retained, what `to` held released, then the elements copied. Two
        // places of one fixed record are the same or apart, since none holds itself.
        static void _reverse_fixed(const context_t *context, uint8_t *to, const _elements_t &elements, uint32_t record)
        {
            if (to == elements.at)
            {
                for (uint32_t index = 0; index < elements.length / 2; index++)
                {
                    _swap_elements(elements, index, elements.length - 1 - index);
                }
                return;
            }
            if (_counted(context, record))
            {
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, elements.element, elements.at, elements.length, _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, elements.element)
                _count_record(context, record, to, _counting_t::release);
            }
            for (uint32_t index = 0; index < elements.length; index++)
            {
                memcpy(to + uint64_t{index} * elements.stride, elements.at + uint64_t{elements.length - 1 - index} * elements.stride, static_cast<size_t>(elements.stride));
            }
        }

        // An `array_call` row (005/06-2c), its method the second word's low byte, `c` above it: each method's trap
        // decided first, then its array made its own where it writes it. `budget_exhausted` when the budget or an
        // interrupt stopped it, which the row's body takes as the `step` row does, consuming the interrupt.
        static bytecode::trap_t _array_call(const context_t *context, uint64_t *registers, uint32_t word, uint32_t second, uint64_t *steps)
        {
            auto method = static_cast<bytecode::array_method_t>(second & 0xFF);
            uint8_t a = _a(word);
            uint8_t b = _b(word);
            uint8_t c = static_cast<uint8_t>(second >> 8);
            switch (method)
            {
            case bytecode::array_method_t::last:
                // The optional's record written whole, the element copied into it (AQ502).
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(bytecode::record_layout(context->program, second >> 8).size, CHARGES.byte), bytecode::trap_t::budget_exhausted)
                _write_last(context, reinterpret_cast<uint8_t *>(registers[a]), second >> 8, _word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                return bytecode::trap_t::none;
            case bytecode::array_method_t::contains:
            case bytecode::array_method_t::index_of:
            {
                _elements_t elements = _dynamic_elements(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                uint32_t found = 0;
                bool slot = elements.length > 0 && elements.element >= bytecode::RECORD_BASE;
                _equality_t equality = _search(context, elements, slot ? reinterpret_cast<const uint8_t *>(registers[c]) : nullptr, registers[c], steps, &found);
                if (equality == _equality_t::exhausted)
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                if (equality == _equality_t::refused)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                if (method == bytecode::array_method_t::contains)
                {
                    registers[a] = found < elements.length ? 1 : 0;
                }
                else
                {
                    _write_index(reinterpret_cast<uint8_t *>(registers[a]), found, elements.length);
                }
                return bytecode::trap_t::none;
            }
            case bytecode::array_method_t::reversed:
                // Every element copied, each holding a count retained.
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_elements_bytes(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b]))), CHARGES.byte) +
                                                  steps_of(_charge_elements_moved(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b]))), CHARGES.moved_element) +
                                                  steps_of(_charge_elements_counted(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b]))), CHARGES.element),
                                              bytecode::trap_t::budget_exhausted)
                return _reverse_array(context, reinterpret_cast<uint8_t *>(registers[a]), _dynamic_elements(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b]))));
            default:
                break;
            }
            // The writing ones: the array is `a`'s, but `remove`'s, which is `b`'s.
            bool removes = method == bytecode::array_method_t::remove || method == bytecode::array_method_t::remove_record;
            uint8_t *slot = reinterpret_cast<uint8_t *>(registers[removes ? b : a]);
            _elements_t elements = _dynamic_elements(context, _word_at(slot));
            switch (method)
            {
            case bytecode::array_method_t::remove:
            case bytecode::array_method_t::remove_record:
                // An index's canonical bits as a uint64, so a negative one of a signed type is past every length.
                if (registers[c] >= elements.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                break;
            case bytecode::array_method_t::swap:
                if (registers[b] >= elements.length || registers[c] >= elements.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                break;
            case bytecode::array_method_t::sort:
                if (!_sort_charged(context, elements, steps))
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                break;
            case bytecode::array_method_t::sort_by:
                // Its keys as many as its elements, which no compiled program misses (006/01 R13); then `sort`'s
                // charge.
                if (_dynamic_elements(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b]))).length != elements.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                if (!_sort_charged(context, elements, steps))
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_sort_moved(elements), CHARGES.byte) + steps_of(_charge_sort_moved_elements(elements), CHARGES.moved_element),
                                              bytecode::trap_t::budget_exhausted)
                break;
            case bytecode::array_method_t::clear:
            {
                if (_word_at(slot) == 0)
                {
                    return bytecode::trap_t::none;
                }
                bytecode::array_header_t *header = _array(_word_at(slot));
                if (!_held_alone(&header->count) || header->owner != nullptr)
                {
                    // Shared storage let go of; its own kept, with its capacity (09).
                    _release_array(context, slot);
                    _set_word(slot, 0);
                    return bytecode::trap_t::none;
                }
                _count_elements(context, elements.element, elements.at, elements.length, _counting_t::release);
                header->length = 0;
                return bytecode::trap_t::none;
            }
            default:
                break;
            }
            if (elements.length < 2 && (method == bytecode::array_method_t::sort || method == bytecode::array_method_t::sort_by))
            {
                return bytecode::trap_t::none;
            }
            // The array made its own, and what a method moves: `remove`'s elements after the index, closed up, with a
            // record's moved out; `swap`'s two.
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, elements.element, elements.length) + _charge_array_moved(second, registers[c], elements.length, elements.stride), CHARGES.byte) +
                                              steps_of(_charge_array_swapped(second, elements.stride), CHARGES.swapped_byte) +
                                              steps_of(_charge_unique_counted(context, slot, elements.element, elements.length), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _unique(context, slot, elements.element, elements.length);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            elements.at = header->elements;
            switch (method)
            {
            case bytecode::array_method_t::remove:
            case bytecode::array_method_t::remove_record:
            {
                uint64_t index = registers[c];
                uint8_t *at = elements.at + index * elements.stride;
                if (method == bytecode::array_method_t::remove)
                {
                    registers[a] = _load_field(at, static_cast<uint8_t>(second >> 16));
                }
                else
                {
                    // Moved out, its counts with it; the storage held across the slot's release and let go once the
                    // rest is closed up (R29's order, 06 R25: `tree = tree.children.remove(0)`).
                    uint8_t *to = reinterpret_cast<uint8_t *>(registers[a]);
                    bool counted = _counted(context, elements.element - bytecode::RECORD_BASE);
                    if (counted)
                    {
                        _hold_storage(header);
                        _count_record(context, elements.element - bytecode::RECORD_BASE, to, _counting_t::release);
                    }
                    memcpy(to, at, static_cast<size_t>(elements.stride));
                    memmove(at, at + elements.stride, static_cast<size_t>((elements.length - index - 1) * elements.stride));
                    header->length = elements.length - 1;
                    if (counted)
                    {
                        _drop_storage(context, header);
                    }
                    return bytecode::trap_t::none;
                }
                memmove(at, at + elements.stride, static_cast<size_t>((elements.length - index - 1) * elements.stride));
                header->length = elements.length - 1;
                return bytecode::trap_t::none;
            }
            case bytecode::array_method_t::swap:
                _swap_elements(elements, registers[b], registers[c]);
                return bytecode::trap_t::none;
            case bytecode::array_method_t::sort_by:
            {
                // The keys read after the array is made its own: a key array that was the array, shared, keeps its
                // storage, and one that is it, unshared, is read whole before anything moves.
                _elements_t keys = _dynamic_elements(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                return _sort_elements_by(context, elements, keys) ? bytecode::trap_t::none : bytecode::trap_t::out_of_memory;
            }
            default: // sort
                return _sort_elements(context, elements) ? bytecode::trap_t::none : bytecode::trap_t::out_of_memory;
            }
        }

        // `insert` (005/06-2c): the index up to the length (R16), then the array made its own with room for one more,
        // the elements from the index moved up and the value written there: a scalar's register bits, or a record's
        // slot at `from`, retained.
        static bytecode::trap_t _insert(const context_t *context, uint8_t *slot, uint64_t index, uint32_t element, uint64_t bits, const uint8_t *from)
        {
            uint32_t length = _array_length(_word_at(slot));
            if (index > length)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            // The array made its own, the elements from the index moved up one and the value written.
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, slot, element, uint64_t{length} + 1) + (length - index + 1) * _stride(context->program, element), CHARGES.byte) +
                                              steps_of(_charge_unique_counted(context, slot, element, uint64_t{length} + 1), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            bytecode::array_header_t *header = _unique(context, slot, element, uint64_t{length} + 1);
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            uint64_t stride = _stride(context->program, element);
            uint8_t *at = header->elements + index * stride;
            memmove(at + stride, at, static_cast<size_t>((length - index) * stride));
            if (element < bytecode::TYPE_COUNT)
            {
                _store_field(at, static_cast<uint8_t>(element), bits);
            }
            else
            {
                _count_elements(context, element, const_cast<uint8_t *>(from), 1, _counting_t::retain);
                memcpy(at, from, static_cast<size_t>(stride));
            }
            header->length = length + 1;
            return bytecode::trap_t::none;
        }

        // `reserve` (005/06-2c): a count of any integer type read in full, an unsigned one's bits a uint64's, a signed
        // one's an int64's; below 0 `negative_count`, past R1's bound `out_of_memory`, as a growth past it is; then
        // the array made its own with room for that many elements in all.
        static bytecode::trap_t _reserve(const context_t *context, uint8_t *slot, uint64_t count, bool is_unsigned, uint32_t element)
        {
            if (!is_unsigned && static_cast<int64_t>(count) < 0)
            {
                return bytecode::trap_t::negative_count;
            }
            uint32_t length = _array_length(_word_at(slot));
            uint64_t room = count > length ? count : length;
            if (room == 0)
            {
                return bytecode::trap_t::none;
            }
            // Exactly that room (09; plans/006-abstraction 04 R6, AQ476's edge): a push's growth doubles, `reserve`
            // takes what it is asked, so a constant's count of it is the count written. The elements it moves are
            // charged, and its room's bytes at their own rate, since the measure shows its cost grows with them
            // (R27), whether or not the array has the room already.
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_reserve_room(context, element, room), CHARGES.room_byte) +
                                              steps_of(_charge_unique(context, slot, element, room), CHARGES.byte) +
                                              steps_of(_charge_unique_counted(context, slot, element, room), CHARGES.element),
                                          bytecode::trap_t::budget_exhausted)
            return _unique(context, slot, element, room, true) == nullptr ? bytecode::trap_t::out_of_memory : bytecode::trap_t::none;
        }

        // ---- the map rows (plans/005-data 07 R1, R2, R4, R8; opcodes.inc) -------------------------------------------
        //
        // Each row names the map's record above the second word's low byte, its fields the key's and the value's type
        // words; a key or a value is a register of its scalar type or a reference to a slot of its record. A writing
        // row decides its trap before it changes anything, then makes the map its own (`_own_map`).

        struct _map_types_t
        {
            uint32_t key;
            uint32_t value;
        };

        static _map_types_t _map_types(const context_t *context, uint32_t record)
        {
            bytecode::record_t row = bytecode::record(bytecode::program(context->program), record);
            PYCO_SCRIPT_ASSERT(row.kind == bytecode::record_kind_t::map && row.fields.count == 2, "a map's record (verify's rule)");
            return {.key = row.fields.data[0], .value = row.fields.data[1]};
        }

        // A key's or a value's bytes as an entry holds them: a scalar register's stored into `buffer` at its width, a
        // record's its slot.
        static const uint8_t *_part_bytes(uint32_t type, uint64_t operand, uint8_t *buffer)
        {
            if (type < bytecode::TYPE_COUNT)
            {
                _store_field(buffer, static_cast<uint8_t>(type), operand);
                return buffer;
            }
            return reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(operand));
        }

        // A key's or a value's bytes written into an entry's place `into`, a record's retained first, what `into`
        // held released when `replacing`.
        static void _put_part(const context_t *context, uint32_t type, uint8_t *into, const uint8_t *from, bool replacing)
        {
            uint64_t size = _stride(context->program, type);
            if (_element_counted(context->program, type))
            {
                _count_record(context, type - bytecode::RECORD_BASE, const_cast<uint8_t *>(from), _counting_t::retain);
                if (replacing)
                {
                    _count_record(context, type - bytecode::RECORD_BASE, into, _counting_t::release);
                }
            }
            memmove(into, from, static_cast<size_t>(size));
        }

        // A block held across a release that may have held it last, as `_hold_storage` holds an array's.
        static void _hold_map(bytecode::map_header_t *header)
        {
            _raise_count(&header->count);
        }

        static void _drop_map(const context_t *context, bytecode::map_header_t *header)
        {
            uint64_t word = reinterpret_cast<uintptr_t>(header);
            _release_map(context, reinterpret_cast<uint8_t *>(&word));
        }

        // The entry of `key` in the map of `word`, or UINT32_MAX: none in the empty map. The charging VM counts
        // the key's bytes hashed and the lookup's work into the operation's counts (R28).
        static uint32_t _map_entry_of(const context_t *context, uint64_t word, uint32_t key_type, const uint8_t *key PYCO_SCRIPT_VM_UNITS_PARAMETER(probes) PYCO_SCRIPT_VM_UNITS_PARAMETER(bytes) PYCO_SCRIPT_VM_UNITS_PARAMETER(visits))
        {
            if (word == 0)
            {
                return UINT32_MAX;
            }
            bytecode::map_header_t *header = _map(word);
            PYCO_SCRIPT_VM_UNITS_ADD(*bytes, bytecode::map_key_size(context->program, key_type, key).bytes)
            PYCO_SCRIPT_VM_UNITS_ADD(*visits, bytecode::map_key_size(context->program, key_type, key).visits)
            return _map_find(context, header, key, bytecode::map_hash(context->program, key_type, key, header->seed) PYCO_SCRIPT_VM_UNITS_ARGUMENT(probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(visits));
        }

        // A `?V` at `to` written whole: the entry's value copied, retained, when `entry` is one, else none; what `to`
        // held released between (R29's order, the block held across it). The `?V`'s value lies at 0, its presence byte
        // after it (`lay_out_optional`), so its release is its value's.
        static void _write_found(const context_t *context, uint8_t *to, bytecode::map_header_t *header, uint32_t entry, uint32_t value)
        {
            bytecode::layout_t value_layout = value < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(value)) : bytecode::record_layout(context->program, value - bytecode::RECORD_BASE);
            uint64_t presence = 0;
            bytecode::layout_t optional = bytecode::lay_out_optional(value_layout, &presence);
            uint8_t *from = entry == UINT32_MAX ? nullptr : _entry_value(header, _map_entry(header, entry));
            bool counted = _element_counted(context->program, value);
            bool held = counted && from != nullptr;
            if (held)
            {
                _count_record(context, value - bytecode::RECORD_BASE, from, _counting_t::retain);
                _hold_map(header);
            }
            if (counted)
            {
                _count_record(context, value - bytecode::RECORD_BASE, to, _counting_t::release);
            }
            memset(to, 0, static_cast<size_t>(optional.size));
            if (from != nullptr)
            {
                memcpy(to, from, static_cast<size_t>(value_layout.size));
                to[presence] = 1;
            }
            if (held)
            {
                _drop_map(context, header);
            }
        }

        // `map_lookup`: a's `?V` = the value at key c in b's map, or none.
        static void _map_lookup(const context_t *context, uint8_t *to, uint64_t word, uint64_t key, uint32_t record PYCO_SCRIPT_VM_UNITS_PARAMETER(probes) PYCO_SCRIPT_VM_UNITS_PARAMETER(bytes) PYCO_SCRIPT_VM_UNITS_PARAMETER(visits))
        {
            _map_types_t types = _map_types(context, record);
            uint8_t buffer[8] = {};
            uint32_t entry = _map_entry_of(context, word, types.key, _part_bytes(types.key, key, buffer) PYCO_SCRIPT_VM_UNITS_ARGUMENT(probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(visits));
            _write_found(context, to, word == 0 ? nullptr : _map(word), entry, types.value);
        }

        // `map_insert` (R4, R8): the value at key b of a's map = c, a present key's value replaced in its place, a new
        // key appended; the map made its own first, grown for a new key, `out_of_memory` past R1's limits or when the
        // allocator refused, the map as it was. The charging VM charges the lookups' work after each, and the map
        // made its own, the key hashed and the parts written before them (R24, R28).
        static bytecode::trap_t _map_insert(const context_t *context, uint8_t *slot, uint64_t key_operand, uint64_t value_operand, uint32_t record)
        {
            _map_types_t types = _map_types(context, record);
            uint8_t key_buffer[8] = {};
            uint8_t value_buffer[8] = {};
            const uint8_t *key = _part_bytes(types.key, key_operand, key_buffer);
            const uint8_t *value = _part_bytes(types.value, value_operand, value_buffer);
            PYCO_SCRIPT_VM_OPERATION_UNITS(probes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(bytes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(visits)
            bool present = _map_entry_of(context, _word_at(slot), types.key, key PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits)) != UINT32_MAX;
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_own_map_bytes(context, slot, types.key, types.value, !present), CHARGES.byte) + steps_of(_charge_own_map_entries(context, slot, types.key, types.value, !present), CHARGES.entry) + steps_of(_charge_own_map_visits(context, slot, types.key, !present), CHARGES.key_visit) +
                                                  steps_of(_charge_own_map_counted(context, slot, types.key, types.value, !present), CHARGES.element),
                                              bytecode::trap_t::budget_exhausted)
            bytecode::map_header_t *header = _own_map(context, slot, types.key, types.value, !present PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, bytecode::map_key_size(context->program, types.key, key).bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_COUNT(visits, bytecode::map_key_size(context->program, types.key, key).visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
            uint64_t hash = bytecode::map_hash(context->program, types.key, key, header->seed);
            if (present)
            {
                // Found again, since a copy moves its entries.
                uint32_t at = _map_find(context, header, key, hash PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits));
                PYCO_SCRIPT_ASSERT(at != UINT32_MAX, "a present key found in the map made its own");
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, _stride(context->program, types.value), CHARGES.byte, bytecode::trap_t::budget_exhausted)
                _put_part(context, types.value, _entry_value(header, _map_entry(header, at)), value, true);
                return bytecode::trap_t::none;
            }
            PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, _stride(context->program, types.key) + _stride(context->program, types.value), CHARGES.byte, bytecode::trap_t::budget_exhausted)
            uint32_t at = header->used;
            uint8_t *entry = _map_entry(header, at);
            uint64_t stored = hash | 1;
            memcpy(entry, &stored, sizeof(stored));
            _put_part(context, types.key, _entry_key(entry), key, false);
            _put_part(context, types.value, _entry_value(header, entry), value, false);
            _map_place(header, at, stored PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));
            header->used++;
            header->length++;
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            return bytecode::trap_t::none;
        }

        // `map_remove` (R2, R8): a's `?V` = the value at key c of b's map, moved out and the entry marked dead, or none
        // with the map unchanged; a map not its own copied first, `out_of_memory` when that is refused, nothing then
        // written. A map of its own past R2's bound compacts in place, allocating nothing. The charging VM charges
        // as `_map_insert` does, the value moved out and a compaction before them (R24, R28).
        static bytecode::trap_t _map_remove(const context_t *context, uint8_t *to, uint8_t *slot, uint64_t key_operand, uint32_t record)
        {
            _map_types_t types = _map_types(context, record);
            uint8_t buffer[8] = {};
            const uint8_t *key = _part_bytes(types.key, key_operand, buffer);
            PYCO_SCRIPT_VM_OPERATION_UNITS(probes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(bytes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(visits)
            if (_map_entry_of(context, _word_at(slot), types.key, key PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits)) == UINT32_MAX)
            {
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
                _write_found(context, to, nullptr, UINT32_MAX, types.value);
                return bytecode::trap_t::none;
            }
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_own_map_bytes(context, slot, types.key, types.value, false), CHARGES.byte) + steps_of(_charge_own_map_entries(context, slot, types.key, types.value, false), CHARGES.entry) + steps_of(_charge_own_map_visits(context, slot, types.key, false), CHARGES.key_visit) +
                                                  steps_of(_charge_own_map_counted(context, slot, types.key, types.value, false), CHARGES.element),
                                              bytecode::trap_t::budget_exhausted)
            bytecode::map_header_t *header = _own_map(context, slot, types.key, types.value, false PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            if (header == nullptr)
            {
                return bytecode::trap_t::out_of_memory;
            }
            PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, bytecode::map_key_size(context->program, types.key, key).bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_COUNT(visits, bytecode::map_key_size(context->program, types.key, key).visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
            uint32_t at = _map_find(context, header, key, bytecode::map_hash(context->program, types.key, key, header->seed) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits));
            PYCO_SCRIPT_ASSERT(at != UINT32_MAX, "a present key found in the map made its own");
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, _stride(context->program, types.value) + header->entry_bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            uint8_t *entry = _map_entry(header, at);
            // The value moved out, its counts with it; the key released; the entry dead, its bytes zero.
            bytecode::layout_t value_layout = types.value < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(types.value)) : bytecode::record_layout(context->program, types.value - bytecode::RECORD_BASE);
            uint64_t presence = 0;
            bytecode::layout_t optional = bytecode::lay_out_optional(value_layout, &presence);
            if (_element_counted(context->program, types.value))
            {
                _count_record(context, types.value - bytecode::RECORD_BASE, to, _counting_t::release);
            }
            memset(to, 0, static_cast<size_t>(optional.size));
            memcpy(to, _entry_value(header, entry), static_cast<size_t>(value_layout.size));
            to[presence] = 1;
            if (_element_counted(context->program, types.key))
            {
                _count_record(context, types.key - bytecode::RECORD_BASE, _entry_key(entry), _counting_t::release);
            }
            memset(entry, 0, header->entry_bytes);
            header->length--;
            PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, _map_compacts(header->used, header->length) ? _charge_compaction(header) : 0, CHARGES.byte, bytecode::trap_t::budget_exhausted)
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_map_compacts(header->used, header->length) ? header->used : 0, CHARGES.entry), bytecode::trap_t::budget_exhausted)
            if (_map_compacts(header->used, header->length))
            {
                _compact_map(header PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes));
            }
            PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
            return bytecode::trap_t::none;
        }

        // `map_clear`: a's map emptied: a shared map's or the program's word let go, a map of its own's live entries
        // released in place, its room kept.
        static void _map_clear(const context_t *context, uint8_t *slot)
        {
            uint64_t word = _word_at(slot);
            if (word == 0)
            {
                return;
            }
            bytecode::map_header_t *header = _map(word);
            if (!_held_alone(&header->count))
            {
                _release_map(context, slot);
                _set_word(slot, 0);
                return;
            }
            for (uint32_t at = 0; at < header->used; at++)
            {
                uint8_t *entry = _map_entry(header, at);
                if (_stored_hash(entry) == bytecode::MAP_DEAD)
                {
                    continue;
                }
                if (_element_counted(context->program, header->key))
                {
                    _count_record(context, header->key - bytecode::RECORD_BASE, _entry_key(entry), _counting_t::release);
                }
                if (_element_counted(context->program, header->value))
                {
                    _count_record(context, header->value - bytecode::RECORD_BASE, _entry_value(header, entry), _counting_t::release);
                }
            }
            memset(_map_entry(header, 0), 0, uint64_t{header->used} * header->entry_bytes);
            memset(_map_index(header), 0, sizeof(uint64_t) << header->index_bits);
            header->used = 0;
            header->length = 0;
        }

        // `map_keys` and `map_values`: a's array = b's map's keys or values in insertion order, each retained, then
        // what a held released; `out_of_memory` when the storage is refused, nothing then written.
        static bytecode::trap_t _map_parts(const context_t *context, uint8_t *to, uint64_t word, bool keys, uint32_t record)
        {
            _map_types_t types = _map_types(context, record);
            uint32_t type = keys ? types.key : types.value;
            uint64_t made = 0;
            if (_map_length(word) > 0)
            {
                bytecode::map_header_t *header = _map(word);
                bytecode::array_header_t *storage = _new_storage(context, type, header->length, header->length);
                if (storage == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                uint64_t stride = _stride(context->program, type);
                uint32_t kept = 0;
                for (uint32_t at = 0; at < header->used; at++)
                {
                    uint8_t *entry = _map_entry(header, at);
                    if (_stored_hash(entry) == bytecode::MAP_DEAD)
                    {
                        continue;
                    }
                    memcpy(storage->elements + uint64_t{kept} * stride, keys ? _entry_key(entry) : _entry_value(header, entry), static_cast<size_t>(stride));
                    kept++;
                }
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, type, storage->elements, kept, _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, type)
                made = reinterpret_cast<uintptr_t>(storage);
            }
            _release_array(context, to);
            _set_word(to, made);
            return bytecode::trap_t::none;
        }

        // `map_next`: the position of b's map's first live entry at or after `from`, an int32's bits, or -1; a
        // negative `from` is past every entry. Each removed entry passed is counted into the row's count (AQ499).
        static uint64_t _map_next(uint64_t word, uint64_t from PYCO_SCRIPT_VM_UNITS_PARAMETER(dead))
        {
            uint32_t used = word == 0 ? 0 : _map(word)->used;
            for (uint64_t at = static_cast<uint32_t>(from); at < used; at++)
            {
                PYCO_SCRIPT_VM_UNITS_ADD(*dead, _stored_hash(_map_entry(_map(word), static_cast<uint32_t>(at))) == bytecode::MAP_DEAD ? 1 : 0)
                if (_stored_hash(_map_entry(_map(word), static_cast<uint32_t>(at))) != bytecode::MAP_DEAD)
                {
                    return at;
                }
            }
            return UINT64_MAX; // -1, an int32's canonical bits
        }

        // The live entry at `position`, an int32's bits, of b's map, or null when it names none: `map_next` gives only
        // live ones, but the verifier can't hold a position, so a row's position is checked.
        static uint8_t *_live_entry(uint64_t word, uint64_t position)
        {
            if (word == 0 || position >= _map(word)->used)
            {
                return nullptr;
            }
            uint8_t *entry = _map_entry(_map(word), static_cast<uint32_t>(position));
            return _stored_hash(entry) == bytecode::MAP_DEAD ? nullptr : entry;
        }

        // `map_key_at_record` and `map_value_at_record`: a's slot = a copy of the key or the value of b's map's live
        // entry at c, retained before what a held is released, the block held across it.
        static bytecode::trap_t _map_part_at(const context_t *context, uint8_t *to, uint64_t word, uint64_t position, bool key, uint32_t record)
        {
            uint8_t *entry = _live_entry(word, position);
            if (entry == nullptr)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            _map_types_t types = _map_types(context, record);
            uint32_t type = key ? types.key : types.value;
            bytecode::map_header_t *header = _map(word);
            uint8_t *from = key ? _entry_key(entry) : _entry_value(header, entry);
            bool counted = _counted(context, type - bytecode::RECORD_BASE);
            if (counted)
            {
                _count_record(context, type - bytecode::RECORD_BASE, from, _counting_t::retain);
                _hold_map(header);
                _count_record(context, type - bytecode::RECORD_BASE, to, _counting_t::release);
            }
            memcpy(to, from, static_cast<size_t>(_stride(context->program, type)));
            if (counted)
            {
                _drop_map(context, header);
            }
            return bytecode::trap_t::none;
        }

#if PYCO_SCRIPT_VM_CHARGING
        // A clear's bytes (_map_clear): a map of its own's used entries and its index zeroed; none for a shared map or
        // the program's, let go. Its live entries released were charged when made or copied (the reading's rule).
        static uint64_t _charge_map_clear_bytes(const uint8_t *slot)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            return header == nullptr || !_held_alone(&header->count) ? 0 : uint64_t{header->used} * header->entry_bytes + (sizeof(uint64_t) << header->index_bits);
        }

        // The removed entries a walk of a map of its own passes (`_map_clear`; AQ499).
        static uint64_t _charge_map_clear_dead(const uint8_t *slot)
        {
            uint64_t word = _word_at(slot);
            const bytecode::map_header_t *header = word == 0 ? nullptr : _map(word);
            return header == nullptr || !_held_alone(&header->count) ? 0 : uint64_t{header->used} - header->length;
        }

        // `keys()` and `values()` (_map_parts): the parts' bytes copied into the array made, each part an element
        // made, retained where it holds a count (2.1 ns an element, the auditor's premises), and the removed entries
        // the walk passes.
        static uint64_t _charge_map_parts_bytes(const context_t *context, uint64_t word, bool keys, uint32_t record)
        {
            _map_types_t types = _map_types(context, record);
            return uint64_t{_map_length(word)} * _stride(context->program, keys ? types.key : types.value);
        }

        static uint64_t _charge_map_parts_made(uint64_t word)
        {
            return _map_length(word);
        }

        static uint64_t _charge_map_parts_dead(uint64_t word)
        {
            return word == 0 ? 0 : uint64_t{_map(word)->used} - _map(word)->length;
        }

        // A key's or a value's copy as a record (_map_part_at, `_write_found`): its bytes.
        static uint64_t _charge_map_part(const context_t *context, bool key, uint32_t record)
        {
            _map_types_t types = _map_types(context, record);
            return _stride(context->program, key ? types.key : types.value);
        }
#endif

        // A map row (opcodes.inc): its registers by the row, the map's record above the second word's low byte; called
        // by its out-of-line entry alone (`_map_row_counted`). The charging VM charges each row's work (R24): what
        // its operands decide before it, and its lookups' and its walk's counts after them (R28).
        static bytecode::trap_t _map_row(const context_t *context, uint64_t *registers, opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t record)
        {
            PYCO_SCRIPT_VM_OPERATION_UNITS(probes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(bytes)
            PYCO_SCRIPT_VM_OPERATION_UNITS(visits)
            PYCO_SCRIPT_VM_OPERATION_UNITS(dead)
            switch (opcode)
            {
            case opcode_t::map_lookup:
                PYCO_SCRIPT_VM_ROUTINE_COUNT(bytes, _charge_map_part(context, false, record), CHARGES.byte, bytecode::trap_t::budget_exhausted)
                _map_lookup(context, reinterpret_cast<uint8_t *>(registers[a]), _word_at(reinterpret_cast<const uint8_t *>(registers[b])), registers[c], record PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits));
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
                return bytecode::trap_t::none;
            case opcode_t::map_insert:
                return _map_insert(context, reinterpret_cast<uint8_t *>(registers[a]), registers[b], registers[c], record);
            case opcode_t::map_next:
                registers[a] = _map_next(_word_at(reinterpret_cast<const uint8_t *>(registers[b])), registers[c] PYCO_SCRIPT_VM_UNITS_ARGUMENT(&dead));
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(dead, CHARGES.dead_entry, bytecode::trap_t::budget_exhausted)
                return bytecode::trap_t::none;
            case opcode_t::map_length:
                registers[a] = _map_length(_word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                return bytecode::trap_t::none;
            case opcode_t::map_contains:
            {
                _map_types_t types = _map_types(context, record);
                uint8_t buffer[8] = {};
                registers[a] = _map_entry_of(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])), types.key, _part_bytes(types.key, registers[c], buffer) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits)) != UINT32_MAX ? 1 : 0;
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
                return bytecode::trap_t::none;
            }
            case opcode_t::map_find:
            {
                // The key's entry's number in its block, a live position, or -1 (R20).
                _map_types_t types = _map_types(context, record);
                uint8_t buffer[8] = {};
                uint32_t entry = _map_entry_of(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])), types.key, _part_bytes(types.key, registers[c], buffer) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&bytes) PYCO_SCRIPT_VM_UNITS_ARGUMENT(&visits));
                registers[a] = entry != UINT32_MAX ? entry : UINT64_MAX; // -1, an int32's canonical bits
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(bytes, CHARGES.byte, bytecode::trap_t::budget_exhausted)
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(visits, CHARGES.key_visit, bytecode::trap_t::budget_exhausted)
                return bytecode::trap_t::none;
            }
            case opcode_t::map_remove:
                return _map_remove(context, reinterpret_cast<uint8_t *>(registers[a]), reinterpret_cast<uint8_t *>(registers[b]), registers[c], record);
            case opcode_t::map_clear:
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_map_clear_bytes(reinterpret_cast<const uint8_t *>(registers[a])), CHARGES.byte) +
                                                  steps_of(_charge_map_clear_dead(reinterpret_cast<const uint8_t *>(registers[a])), CHARGES.dead_entry),
                                              bytecode::trap_t::budget_exhausted)
                _map_clear(context, reinterpret_cast<uint8_t *>(registers[a]));
                return bytecode::trap_t::none;
            case opcode_t::map_keys:
            case opcode_t::map_values:
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_map_parts_bytes(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])), opcode == opcode_t::map_keys, record), CHARGES.byte) +
                                                  steps_of(_charge_map_parts_made(_word_at(reinterpret_cast<const uint8_t *>(registers[b]))), CHARGES.element) +
                                                  steps_of(_charge_map_parts_dead(_word_at(reinterpret_cast<const uint8_t *>(registers[b]))), CHARGES.dead_entry),
                                              bytecode::trap_t::budget_exhausted)
                return _map_parts(context, reinterpret_cast<uint8_t *>(registers[a]), _word_at(reinterpret_cast<const uint8_t *>(registers[b])), opcode == opcode_t::map_keys, record);
            case opcode_t::map_key_at:
            case opcode_t::map_value_at:
            {
                uint64_t word = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
                uint8_t *entry = _live_entry(word, registers[c]);
                if (entry == nullptr)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                _map_types_t types = _map_types(context, record);
                bool key = opcode == opcode_t::map_key_at;
                registers[a] = _load_field(key ? _entry_key(entry) : _entry_value(_map(word), entry), static_cast<uint8_t>(key ? types.key : types.value));
                return bytecode::trap_t::none;
            }
            case opcode_t::map_key_at_record:
            case opcode_t::map_value_at_record:
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_map_part(context, opcode == opcode_t::map_key_at_record, record), CHARGES.byte), bytecode::trap_t::budget_exhausted)
                return _map_part_at(context, reinterpret_cast<uint8_t *>(registers[a]), _word_at(reinterpret_cast<const uint8_t *>(registers[b])), registers[c], opcode == opcode_t::map_key_at_record, record);
            case opcode_t::map_own:
            case opcode_t::map_value_store:
            {
                // A reference loop's (R7): a's map made its own, an empty one left so; then a store's live entry at
                // position b found in the block it owns, none `index_out_of_bounds`, its scalar value c written.
                uint8_t *slot = reinterpret_cast<uint8_t *>(registers[a]);
                _map_types_t types = _map_types(context, record);
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_word_at(slot) == 0 ? 0 : _charge_own_map_bytes(context, slot, types.key, types.value, false), CHARGES.byte) + steps_of(_charge_own_map_entries(context, slot, types.key, types.value, false), CHARGES.entry) + steps_of(_charge_own_map_visits(context, slot, types.key, false), CHARGES.key_visit) +
                                  steps_of(_charge_own_map_counted(context, slot, types.key, types.value, false), CHARGES.element),
                              bytecode::trap_t::budget_exhausted)
                if (_word_at(slot) != 0 && _own_map(context, slot, types.key, types.value, false PYCO_SCRIPT_VM_UNITS_ARGUMENT(&probes)) == nullptr)
                {
                    PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                    return bytecode::trap_t::out_of_memory;
                }
                PYCO_SCRIPT_VM_ROUTINE_SETTLE(probes, CHARGES.probe, bytecode::trap_t::budget_exhausted)
                if (opcode == opcode_t::map_own)
                {
                    return bytecode::trap_t::none;
                }
                uint64_t word = _word_at(slot);
                uint8_t *entry = _live_entry(word, registers[b]);
                if (entry == nullptr)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                _store_field(_entry_value(_map(word), entry), static_cast<uint8_t>(types.value), registers[c]);
                return bytecode::trap_t::none;
            }
            default:
                PYCO_SCRIPT_UNREACHABLE();
            }
        }

        // The elements a row over a whole collection works on, by its collection's record at `place` (09,
        // plans/008-speed 06 V7): a dynamic array's in its storage, a fixed array's in its place, or a span's where
        // they stand.
        static _elements_t _whole_elements(const context_t *context, uint8_t *place, uint32_t record)
        {
            const bytecode::record_t collection = bytecode::record(bytecode::program(context->program), record);
            const uint32_t element = collection.fields.data[0];
            if (collection.kind == bytecode::record_kind_t::fixed)
            {
                const bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
                return {.at = place, .element = element, .length = shape.length, .stride = shape.stride, .counted = false};
            }
            if (collection.kind == bytecode::record_kind_t::span)
            {
                bytecode::span_slot_t view = {};
                memcpy(&view, place, sizeof(view));
                return {.at = view.address, .element = element, .length = view.length, .stride = view.size, .counted = false};
            }
            PYCO_SCRIPT_ASSERT(collection.kind == bytecode::record_kind_t::array, "a whole row's collection an array, a fixed array or a span (verify's rule)");
            const uint64_t word = _word_at(place);
            return {.at = word == 0 ? nullptr : _array(word)->elements, .element = element, .length = _array_length(word), .stride = _stride(context->program, element), .counted = false};
        }

        // How an element that is added or compared is made: a number of one kind, or a vector's, a quaternion's or a
        // matrix's components of one, each of 4 bytes (15); their count.
        static uint32_t _whole_components(const context_t *context, uint32_t element, uint64_t stride, core::scalar_kind_t *kind)
        {
            if (element < bytecode::TYPE_COUNT)
            {
                *kind = bytecode::scalar_kind(static_cast<bytecode::type_t>(element));
                return 1;
            }
            const bytecode::record_t held = bytecode::record(bytecode::program(context->program), element - bytecode::RECORD_BASE);
            const bool integers = held.kind == bytecode::record_kind_t::vector && held.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::int32);
            *kind = integers ? core::scalar_kind_t::int32 : core::scalar_kind_t::float32;
            return static_cast<uint32_t>(stride / 4);
        }

        // `whole_fill` and `whole_fill_record`: b's value written into each of a's elements, a dynamic array's own
        // first.
        static bytecode::trap_t _whole_fill(const context_t *context, const uint64_t *registers, opcode_t opcode, uint32_t word, uint32_t second, uint8_t *place, _elements_t elements)
        {
            if (elements.length == 0)
            {
                return bytecode::trap_t::none;
            }
            if (bytecode::record(bytecode::program(context->program), second >> 8).kind == bytecode::record_kind_t::array)
            {
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_unique(context, place, elements.element, elements.length), CHARGES.byte) +
                                                  steps_of(_charge_unique_counted(context, place, elements.element, elements.length), CHARGES.element),
                                              bytecode::trap_t::budget_exhausted)
                bytecode::array_header_t *header = _unique(context, place, elements.element, elements.length);
                if (header == nullptr)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                elements.at = header->elements;
            }
            if (opcode == opcode_t::whole_fill)
            {
                uint8_t value[8] = {};
                _store_field(value, static_cast<uint8_t>(second), registers[_b(word)]);
                core::fill_elements(elements.at, elements.length, value, elements.stride);
                return bytecode::trap_t::none;
            }
            const uint8_t *from = reinterpret_cast<const uint8_t *>(registers[_b(word)]);
            if (!_element_counted(context->program, elements.element))
            {
                core::fill_elements(elements.at, elements.length, from, elements.stride);
                return bytecode::trap_t::none;
            }
            _fill_records(context, elements.at, from, elements.element - bytecode::RECORD_BASE, elements.length, elements.stride);
            return bytecode::trap_t::none;
        }

        // `whole_least` and `whole_greatest`: a's optional written whole, the bytes it has beside its value among them.
        static void _whole_bound(uint8_t *to, bool greatest, core::scalar_kind_t kind, uint32_t components, const _elements_t &elements)
        {
            uint64_t presence = 0;
            const bytecode::layout_t value = {.size = elements.stride, .alignment = components == 1 ? static_cast<uint32_t>(elements.stride) : 4, .depth = 0};
            const bytecode::layout_t optional = bytecode::lay_out_optional(value, &presence);
            memset(to, 0, static_cast<size_t>(optional.size));
            if (elements.length > 0)
            {
                core::bound_of_elements(kind, components, greatest, elements.at, elements.length, to);
                to[presence] = 1;
            }
        }

        // A row over a whole array, fixed array or span (09, plans/008-speed 06 V7), its collection's record above the
        // second word's low byte: `whole_sum` b's numbers added into a, `whole_sum_record` b's vectors into a's slot;
        // `whole_least` and `whole_greatest` a's optional from b's elements; `whole_fill` and `whole_fill_record` b's
        // value into a's elements. Its elements read or written one after another, each charged as one moved by itself.
        PYCO_SCRIPT_NOINLINE static bytecode::trap_t _whole_row(const context_t *context, uint64_t *registers, opcode_t opcode, uint32_t word, uint32_t second)
        {
            const bool fills = opcode == opcode_t::whole_fill || opcode == opcode_t::whole_fill_record;
            uint8_t *place = reinterpret_cast<uint8_t *>(registers[fills ? _a(word) : _b(word)]);
            const _elements_t elements = _whole_elements(context, place, second >> 8);
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(uint64_t{elements.length} * elements.stride, CHARGES.byte) + steps_of(elements.length, CHARGES.moved_element), bytecode::trap_t::budget_exhausted)
            if (fills)
            {
                return _whole_fill(context, registers, opcode, word, second, place, elements);
            }
            core::scalar_kind_t kind = core::scalar_kind_t::boolean;
            const uint32_t components = _whole_components(context, elements.element, elements.stride, &kind);
            if (opcode == opcode_t::whole_least || opcode == opcode_t::whole_greatest)
            {
                _whole_bound(reinterpret_cast<uint8_t *>(registers[_a(word)]), opcode == opcode_t::whole_greatest, kind, components, elements);
                return bytecode::trap_t::none;
            }
            uint8_t made[4 * core::VECTOR_COMPONENTS_MAXIMUM] = {};
            if (core::sum_of_elements(kind, components, elements.at, elements.length, made) != core::scalar_trap_t::none)
            {
                return bytecode::trap_t::integer_overflow;
            }
            if (opcode == opcode_t::whole_sum)
            {
                registers[_a(word)] = _load_field(made, static_cast<uint8_t>(second));
                return bytecode::trap_t::none;
            }
            memcpy(reinterpret_cast<uint8_t *>(registers[_a(word)]), made, static_cast<size_t>(elements.stride));
            return bytecode::trap_t::none;
        }

        // A fixed array's row (005/06-2c, R7): `fixed_contains` and `fixed_index_of` a the result, b the fixed array, c
        // the value; `fixed_sort` a the fixed array; `fixed_reversed` a the destination, b the fixed array;
        // `fixed_swap` a the fixed array, b and c the indexes. The fixed record above the second word's low byte.
        static bytecode::trap_t _fixed_method(const context_t *context, uint64_t *registers, opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t record, uint64_t *steps)
        {
            switch (opcode)
            {
            case opcode_t::fixed_contains:
            case opcode_t::fixed_index_of:
            {
                _elements_t elements = _fixed_elements(context, reinterpret_cast<uint8_t *>(registers[b]), record);
                uint32_t found = 0;
                bool slot = elements.element >= bytecode::RECORD_BASE;
                _equality_t equality = _search(context, elements, slot ? reinterpret_cast<const uint8_t *>(registers[c]) : nullptr, registers[c], steps, &found);
                if (equality == _equality_t::exhausted)
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                if (equality == _equality_t::refused)
                {
                    return bytecode::trap_t::out_of_memory;
                }
                if (opcode == opcode_t::fixed_contains)
                {
                    registers[a] = found < elements.length ? 1 : 0;
                }
                else
                {
                    _write_index(reinterpret_cast<uint8_t *>(registers[a]), found, elements.length);
                }
                return bytecode::trap_t::none;
            }
            case opcode_t::fixed_sort:
            {
                _elements_t elements = _fixed_elements(context, reinterpret_cast<uint8_t *>(registers[a]), record);
                if (!_sort_charged(context, elements, steps))
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                return elements.length < 2 || _sort_elements(context, elements) ? bytecode::trap_t::none : bytecode::trap_t::out_of_memory;
            }
            case opcode_t::fixed_reversed:
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_fixed_reversed_bytes(context, reinterpret_cast<const uint8_t *>(registers[a]), reinterpret_cast<const uint8_t *>(registers[b]), record), CHARGES.byte) +
                                                  steps_of(_charge_fixed_reversed_moved(context, reinterpret_cast<const uint8_t *>(registers[a]), reinterpret_cast<const uint8_t *>(registers[b]), record), CHARGES.moved_element) +
                                                  steps_of(_charge_fixed_reversed_counted(context, reinterpret_cast<const uint8_t *>(registers[a]), reinterpret_cast<const uint8_t *>(registers[b]), record), CHARGES.element) +
                                                  steps_of(_charge_fixed_reversed_swapped(context, reinterpret_cast<const uint8_t *>(registers[a]), reinterpret_cast<const uint8_t *>(registers[b]), record), CHARGES.swapped_byte),
                                              bytecode::trap_t::budget_exhausted)
                _reverse_fixed(context, reinterpret_cast<uint8_t *>(registers[a]), _fixed_elements(context, reinterpret_cast<uint8_t *>(registers[b]), record), record);
                return bytecode::trap_t::none;
            case opcode_t::fixed_sort_by:
            {
                // As the dynamic array's (006/01 R13), in place: a fixed array is never shared.
                _elements_t elements = _fixed_elements(context, reinterpret_cast<uint8_t *>(registers[a]), record);
                _elements_t keys = _dynamic_elements(context, _word_at(reinterpret_cast<const uint8_t *>(registers[b])));
                if (keys.length != elements.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                if (!_sort_charged(context, elements, steps))
                {
                    return bytecode::trap_t::budget_exhausted;
                }
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_sort_moved(elements), CHARGES.byte) + steps_of(_charge_sort_moved_elements(elements), CHARGES.moved_element),
                                              bytecode::trap_t::budget_exhausted)
                return _sort_elements_by(context, elements, keys) ? bytecode::trap_t::none : bytecode::trap_t::out_of_memory;
            }
            default: // fixed_swap
            {
                _elements_t elements = _fixed_elements(context, reinterpret_cast<uint8_t *>(registers[a]), record);
                if (registers[b] >= elements.length || registers[c] >= elements.length)
                {
                    return bytecode::trap_t::index_out_of_bounds;
                }
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_charge_fixed_swapped(context, record), CHARGES.swapped_byte), bytecode::trap_t::budget_exhausted)
                _swap_elements(elements, registers[b], registers[c]);
                return bytecode::trap_t::none;
            }
            }
        }

        // In a build with the address sanitizer a chunk's bytes are poisoned but those a frame in use holds: its
        // memory, to its last byte, from its call to its return (AQ586). A frame's room is rounded up to 16 and the
        // frames stand side by side, so an access past a frame's last slot, or after its return, would not leave the
        // chunk. A trap leaves its frames open until the next run. Each place is its own `if constexpr`, so no other
        // build's object has a trace of it.
        constexpr bool _POISONS_CHUNKS = PYCO_SCRIPT_ADDRESS_SANITIZED != 0;

        // Room for a frame's memory of `size` bytes: in the chunk in use, else the next, made when there is none or it
        // is too small, kept once made; in `relocate_at_every_call` a chunk of its own, for a frame with any memory.
        // The frame record keeps where the stack stood, which its return gives back. False when the allocator
        // refused.
        static bool _next_chunk(context_t *context, frame_t *frame, uint64_t needed);

        // A frame's memory of `size` bytes, in the chunk in use, inline (06 R27): false when it does not fit there.
        static PYCO_SCRIPT_INLINE bool _take_memory(context_t *context, frame_t *frame, uint32_t size)
        {
            frame->chunk = context->chunk;
            frame->used = context->used;
            frame->memory = nullptr;
            if (size == 0)
            {
                return true; // no slot, so nothing a reference could outlive, in either mode
            }
            uint64_t needed = bytecode::place_aligned(size);
            bool fits = context->chunk < context->chunk_count && context->used + needed <= context->chunks[context->chunk].size;
            if (fits && !context->relocate_at_every_call) [[likely]]
            {
                frame->memory = context->chunks[context->chunk].bytes + context->used;
                context->used += needed;
                if constexpr (_POISONS_CHUNKS)
                {
                    core::unpoison(frame->memory, size);
                }
                return true;
            }
            return false;
        }

        // The same in the next chunk, made out of line, for a frame that `_take_memory` found no room for.
        static PYCO_SCRIPT_INLINE bool _new_memory(context_t *context, frame_t *frame, uint32_t size)
        {
            uint64_t needed = bytecode::place_aligned(size);
            if constexpr (_POISONS_CHUNKS)
            {
                bool held = _next_chunk(context, frame, needed);
                core::unpoison(frame->memory, held ? size : 0);
                return held;
            }
            return _next_chunk(context, frame, needed);
        }

        static PYCO_SCRIPT_INLINE bool _hold_memory(context_t *context, frame_t *frame, uint32_t size)
        {
            return _take_memory(context, frame, size) || _new_memory(context, frame, size);
        }

        PYCO_SCRIPT_NOINLINE static bool _next_chunk(context_t *context, frame_t *frame, uint64_t needed)
        {
            // The next chunk: past the one in use, or the first.
            uint32_t next = context->chunk_count == 0 ? 0 : context->chunk + 1;
            if (next < context->chunk_count && (context->chunks[next].size < needed || context->relocate_at_every_call))
            {
                if constexpr (_POISONS_CHUNKS)
                {
                    core::unpoison(context->chunks[next].bytes, context->chunks[next].size);
                }
                _counted_free(context, context->chunks[next].size, context->chunks[next].bytes, context->chunks[next].size, true);
                context->chunks[next] = {};
            }
            if (next >= context->chunk_capacity)
            {
                uint32_t capacity = context->chunk_capacity == 0 ? 4 : context->chunk_capacity * 2;
                void *grown = core::reallocate(context->allocator, context->chunks, sizeof(memory_chunk_t) * context->chunk_capacity, sizeof(memory_chunk_t) * capacity, alignof(memory_chunk_t));
                if (!grown)
                {
                    return false;
                }
                context->chunks = static_cast<memory_chunk_t *>(grown);
                for (uint32_t index = context->chunk_capacity; index < capacity; index++)
                {
                    context->chunks[index] = {};
                }
                context->chunk_capacity = capacity;
            }
            if (context->chunks[next].bytes == nullptr)
            {
                uint64_t chunk = context->relocate_at_every_call || needed > context->memory_chunk_size ? needed : context->memory_chunk_size;
                uint8_t *bytes = static_cast<uint8_t *>(_counted_allocate(context, chunk, chunk, true));
                if (!bytes)
                {
                    return false;
                }
                context->chunks[next] = {.bytes = bytes, .size = chunk};
                if constexpr (_POISONS_CHUNKS)
                {
                    core::poison(bytes, chunk);
                }
            }
            context->chunk_count = next + 1 > context->chunk_count ? next + 1 : context->chunk_count;
            context->chunk = next;
            context->used = needed;
            frame->memory = context->chunks[next].bytes;
            return true;
        }

        // A frame's memory given back at its return: the stack as it stood before it; in `relocate_at_every_call` its
        // chunk freed, so a reference kept past it reads freed memory.
        PYCO_SCRIPT_NOINLINE static void _free_relocated(context_t *context, const frame_t *frame)
        {
            if (frame->memory != nullptr && context->chunk < context->chunk_count && context->chunks[context->chunk].bytes == frame->memory)
            {
                if constexpr (_POISONS_CHUNKS)
                {
                    core::unpoison(frame->memory, context->chunks[context->chunk].size);
                }
                _counted_free(context, context->chunks[context->chunk].size, context->chunks[context->chunk].bytes, context->chunks[context->chunk].size, true);
                context->chunks[context->chunk] = {};
                context->chunk_count = context->chunk;
            }
        }

        static PYCO_SCRIPT_INLINE void _release_memory(context_t *context, const frame_t *frame)
        {
            if constexpr (_POISONS_CHUNKS)
            {
                core::poison(frame->memory, static_cast<size_t>(context->chunks[context->chunk].bytes + context->used - frame->memory));
            }
            if (context->relocate_at_every_call) [[unlikely]]
            {
                _free_relocated(context, frame);
            }
            context->chunk = frame->chunk;
            context->used = frame->used;
        }

        // ---- debug builds' net --------------------------------------------------------------------------------------

        // What a handler can see of its function, kept only when asserts are on: its code, frame, pool, tables and
        // results, which the asserts below hold an instruction to.
        struct _net_t
        {
            const bytecode::program_t *program;
            const uint32_t *code;
            uint32_t code_count;
            uint32_t frame_size;
            const uint64_t *constants;
            uint32_t constant_count;
            uint32_t table_count;
            const bytecode::type_t *results;
            uint32_t result_count;
            uint32_t memory_size;
        };

        static void _watch(_net_t *net, const bytecode::program_t *program, uint32_t index)
        {
            if constexpr (PYCO_SCRIPT_ASSERTS != 0)
            {
                bytecode::function_t function = bytecode::function(program, index);
                *net = {.program = program,
                        .code = function.code.data,
                        .code_count = function.code.count,
                        .frame_size = function.frame_size,
                        .constants = function.constants.data,
                        .constant_count = function.constants.count,
                        .table_count = function.table_count,
                        .results = function.results.data,
                        .result_count = function.results.count,
                        .memory_size = function.memory_size};
            }
        }

        // A canonical read of a row of one concrete type (R1's 9); a class's reads are any of its types', which bits
        // alone do not tell.
        template <type_class_t S>
        static void _check_read(uint64_t bits)
        {
            if constexpr (_is_concrete(S))
            {
                PYCO_SCRIPT_ASSERT(bytecode::is_canonical(_type_of_class(S), bits), "a register read canonical for its row's type (08 R1's 9)");
            }
            else
            {
                PYCO_SCRIPT_UNUSED(bits);
            }
        }

        // The records a row copies, moves, zeroes or fills, each at its alignment, up to 16 where a host declares it
        // (plans/007-boundary 01 H6). Called by builds with asserts alone, and out of line with its asserts, so that
        // `_execute` keeps its registers.
        template <format_t F>
        PYCO_SCRIPT_NOINLINE static void _check_places(const context_t *context, opcode_t row, const uint32_t *pc, const uint64_t *registers)
        {
            const bytecode::verified_program_t *verified = context->program;
            PYCO_SCRIPT_UNUSED(row);
            uint32_t written = pc[1] >> 8;
            uint32_t read = written;
            if constexpr (F == format_t::memory_constant)
            {
                written = bytecode::memory_constant(verified, pc[1]).record;
            }
            else if constexpr (F == format_t::memory_case)
            {
                uint32_t enumeration = bytecode::payload_enumeration(verified, read);
                bool making = _is_optional_record(verified, enumeration) || row == opcode_t::make_case;
                (making ? written : read) = enumeration;
            }
            PYCO_SCRIPT_ASSERT(registers[_a(pc[0])] % bytecode::record_layout(verified, written).alignment == 0, "a record written at its alignment (007/01 H6)");
            if constexpr (F == format_t::memory_copy || F == format_t::memory_case)
            {
                PYCO_SCRIPT_ASSERT(registers[_b(pc[0])] % bytecode::record_layout(verified, read).alignment == 0, "a record read at its alignment (007/01 H6)");
            }
        }

        // R1's items an instruction's own words and its function show, asserted in debug builds; nothing in release.
        template <format_t F, page_t P, type_class_t S>
        static void _check(const _net_t &net, const uint32_t *pc, const uint64_t *registers)
        {
            if constexpr (PYCO_SCRIPT_ASSERTS != 0)
            {
                constexpr bytecode::_fields_t FIELDS = bytecode::_fields(F, P);
                PYCO_SCRIPT_ASSERT(pc >= net.code && static_cast<uint64_t>(pc - net.code) + FIELDS.words <= net.code_count, "an instruction inside its function's code (08 R1's 3)");
                uint32_t word = pc[0];
                uint32_t frame = net.frame_size;
                uint32_t a = _a(word);
                uint32_t b = _b(word);
                uint32_t c = _c<F, P>(word, pc);
                if constexpr (F == format_t::abc || F == format_t::abc_count)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && c < frame, "registers inside the frame (08 R1's 5)");
                    _check_read<S>(registers[b]);
                    if constexpr (F == format_t::abc)
                    {
                        _check_read<S>(registers[c]);
                    }
                }
                else if constexpr (F == format_t::abcd)
                {
                    uint32_t d = static_cast<uint8_t>(pc[1]);
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && c < frame && d < frame, "registers inside the frame (08 R1's 5)");
                    _check_read<S>(registers[b]);
                    _check_read<S>(registers[c]);
                    _check_read<S>(registers[d]);
                }
                else if constexpr (F == format_t::ab || F == format_t::ab_immediate)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame, "registers inside the frame (08 R1's 5)");
                    _check_read<S>(registers[b]);
                    if constexpr (F == format_t::ab_immediate && _is_concrete(S))
                    {
                        PYCO_SCRIPT_ASSERT(bytecode::is_canonical(_type_of_class(S), bytecode::extend(_type_of_class(S), pc[1])), "an immediate canonical for its row's type (08 R1's 7)");
                    }
                }
                else if constexpr (bytecode::is_narrow(F))
                {
                    // Of a type of its own, which its operands are of but a shift's count (008/01 L1).
                    uint8_t named = static_cast<uint8_t>(pc[1] >> 16);
                    bool reads = F == format_t::narrow_abc || F == format_t::narrow_abc_count;
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && (!reads || c < frame), "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(named < bytecode::TYPE_COUNT && bytecode::in_class(S, static_cast<bytecode::type_t>(named)) && (pc[1] & ~bytecode::narrow_bits(F)) == 0, "a narrow row's type, and no other bit (008/01 L1)");
                    bytecode::type_t type = static_cast<bytecode::type_t>(named);
                    PYCO_SCRIPT_ASSERT(bytecode::is_canonical(type, registers[b]) && (F != format_t::narrow_abc || bytecode::is_canonical(type, registers[c])), "a register read canonical for its row's type (08 R1's 9)");
                    PYCO_SCRIPT_ASSERT(F != format_t::narrow_ab_immediate || bytecode::is_canonical(type, bytecode::narrow_immediate(type, pc[1])), "an immediate canonical for its row's type (08 R1's 7)");
                }
                else if constexpr (F == format_t::a_type_immediate || F == format_t::a_type_constant)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < bytecode::TYPE_COUNT, "a register inside the frame and a type (08 R1's 5, 6)");
                    bool known = F == format_t::a_type_immediate || pc[1] < net.constant_count;
                    PYCO_SCRIPT_ASSERT(known, "a constant of the function's pool (08 R1's 6)");
                    if (known)
                    {
                        bytecode::type_t type = static_cast<bytecode::type_t>(b);
                        uint64_t bits = F == format_t::a_type_immediate ? bytecode::extend(type, pc[1]) : net.constants[pc[1]];
                        PYCO_SCRIPT_ASSERT(bytecode::is_canonical(type, bits), "a load canonical for its type (08 R1's 7)");
                        PYCO_SCRIPT_ASSERT(F != format_t::a_type_immediate || (_c<F, P>(word, pc)) == bytecode::widening(type, pc[1]), "an immediate's widening, its type's (08/04 U12)");
                    }
                }
                else if constexpr (F == format_t::branch_registers || F == format_t::branch_registers_unless || F == format_t::round_registers)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame, "registers inside the frame (08 R1's 5)");
                    _check_read<S>(registers[a]);
                    _check_read<S>(registers[b]);
                }
                else if constexpr (F == format_t::round_array)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && registers[b] != 0, "registers inside the frame, and a reference an array's address (008/04 E)");
                    PYCO_SCRIPT_ASSERT(bytecode::is_canonical(bytecode::type_t::int32, registers[a]), "a round's counter an int32 (008/04 E)");
                }
                else if constexpr (F == format_t::branch_short || F == format_t::round_short || F == format_t::branch_bool || F == format_t::branch_bool_unless || F == format_t::switch_table)
                {
                    PYCO_SCRIPT_ASSERT(a < frame, "a register inside the frame (08 R1's 5)");
                    _check_read<S>(registers[a]);
                    PYCO_SCRIPT_ASSERT(F != format_t::switch_table || pc[1] < net.table_count, "a table of the function's (08 R1's 6)");
                    // A short branch's immediate is canonical for its register's type (R1's 7), which the row does not
                    // name: every short branch row is a class's, and the instruction holds no type. Extended as the
                    // row extends it, 16 bits are canonical for each of the class's types of 16 bits and more, so only
                    // the verifier, which knows the register's type, can hold it.
                }
                else if constexpr (F == format_t::call_function)
                {
                    // A call through a function value (006/01 R1): its window one past its arguments, `d` inside the
                    // frame, its signature's counts and its arguments canonical for its signature's parameters.
                    uint32_t d = static_cast<uint8_t>(pc[1]);
                    PYCO_SCRIPT_ASSERT(a + (b + 1 > c ? b + 1 : c) <= frame && d < frame, "a call's window and its value's register inside the frame (006/01 R1)");
                    bool known = (pc[1] >> 8) < bytecode::signature_count(net.program);
                    PYCO_SCRIPT_ASSERT(known, "a call's signature (006/01 R3)");
                    if (known)
                    {
                        bytecode::signature_t taken = bytecode::signature(net.program, pc[1] >> 8);
                        PYCO_SCRIPT_ASSERT(taken.parameters.count == b && taken.results.count == c, "a call's counts its signature's (006/01 R3)");
                        for (uint32_t slot = 0; slot < b && slot < taken.parameters.count; slot++)
                        {
                            PYCO_SCRIPT_ASSERT(bytecode::is_canonical(taken.parameters.data[slot], registers[a + slot]), "an argument canonical for its parameter (08 R1's 9)");
                        }
                    }
                }
                else if constexpr (F == format_t::host_call)
                {
                    // A call of the host's (007-boundary 02 B2): its window inside the frame, its function one of the
                    // program's host's, its signature's counts and its arguments canonical for its parameters.
                    PYCO_SCRIPT_ASSERT(a + (b > c ? b : c) <= frame, "a call's window inside the frame (08 R1's 5)");
                    bool known = pc[1] < bytecode::host_function_count(net.program);
                    PYCO_SCRIPT_ASSERT(known, "a function of the program's host (host_callee)");
                    if (known)
                    {
                        bytecode::signature_t taken = bytecode::signature(net.program, bytecode::host_function(net.program, pc[1]).signature);
                        PYCO_SCRIPT_ASSERT(taken.parameters.count == b && taken.results.count == c, "a call's counts its signature's (host_callee)");
                        for (uint32_t slot = 0; slot < b && slot < taken.parameters.count; slot++)
                        {
                            PYCO_SCRIPT_ASSERT(bytecode::is_canonical(taken.parameters.data[slot], registers[a + slot]), "an argument canonical for its parameter (08 R1's 9)");
                        }
                    }
                }
                else if constexpr (F == format_t::member_call)
                {
                    // A member call (006/02 R6): its window, the receiver's register and the arguments, `d` inside the
                    // frame, its signature's counts, the receiver counted, and its arguments canonical for them.
                    uint32_t d = static_cast<uint8_t>(pc[1]);
                    PYCO_SCRIPT_ASSERT(a + (b > c ? b : c) <= frame && d < frame && b >= 1, "a member call's window and its slot's register inside the frame (006/02 R6)");
                    bool known = (pc[1] >> 16) < bytecode::signature_count(net.program);
                    PYCO_SCRIPT_ASSERT(known, "a member call's signature (006/02 R6)");
                    if (known)
                    {
                        bytecode::signature_t taken = bytecode::signature(net.program, pc[1] >> 16);
                        PYCO_SCRIPT_ASSERT(taken.parameters.count + 1 == b && taken.results.count == c, "a member call's counts its signature's (006/02 R6)");
                        for (uint32_t slot = 1; slot < b && slot - 1 < taken.parameters.count; slot++)
                        {
                            PYCO_SCRIPT_ASSERT(bytecode::is_canonical(taken.parameters.data[slot - 1], registers[a + slot]), "an argument canonical for its parameter (08 R1's 9)");
                        }
                    }
                }
                else if constexpr (F == format_t::interface_make || F == format_t::interface_make_scalar)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && pc[1] < bytecode::method_table_count(net.program), "an interface value's make inside the frame, of a method table (006/02 R2)");
                }
                else if constexpr (F == format_t::function_make || F == format_t::function_make_captures)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && (F == format_t::function_make || b < frame) && pc[1] < bytecode::function_count(net.program), "a function value's make inside the frame, of a function (006/01 R1)");
                }
                else if constexpr (F == format_t::call)
                {
                    PYCO_SCRIPT_ASSERT(a + (b > c ? b : c) <= frame, "a call's window inside the frame (08 R1's 5)");
                    bool known = pc[1] < bytecode::function_count(net.program);
                    PYCO_SCRIPT_ASSERT(known, "a call's callee (08 R1's 8)");
                    if (known)
                    {
                        bytecode::function_t callee = bytecode::function(net.program, pc[1]);
                        PYCO_SCRIPT_ASSERT(callee.parameters.count == b && callee.results.count == c, "a call's counts its callee's (08 R1's 8)");
                        for (uint32_t slot = 0; slot < b && slot < callee.parameters.count; slot++)
                        {
                            PYCO_SCRIPT_ASSERT(bytecode::is_canonical(callee.parameters.data[slot], registers[a + slot]), "an argument canonical for its parameter (08 R1's 9)");
                        }
                    }
                }
                else if constexpr (F == format_t::inlined)
                {
                    PYCO_SCRIPT_ASSERT(a > 0 && b > 0 && b <= a + pc[1], "calls counted, at levels that they can stand at (008/03 T19)");
                }
                else if constexpr (F == format_t::return_values)
                {
                    PYCO_SCRIPT_ASSERT(a + b <= frame && b == net.result_count, "a return's values inside the frame, as many as its results (08 R1's 5, 8)");
                    for (uint32_t slot = 0; slot < b && slot < net.result_count; slot++)
                    {
                        PYCO_SCRIPT_ASSERT(bytecode::is_canonical(net.results[slot], registers[a + slot]), "a returned value canonical for its result (08 R1's 9)");
                    }
                }
                else if constexpr (F == format_t::frame_load || F == format_t::frame_store)
                {
                    bool typed = b < bytecode::TYPE_COUNT;
                    PYCO_SCRIPT_ASSERT(a < frame && typed, "a register inside the frame and a type (08 R1's 5, 6)");
                    PYCO_SCRIPT_ASSERT(!typed || uint64_t(pc[1]) + bytecode::scalar_size(static_cast<bytecode::type_t>(b)) <= net.memory_size, "a frame's access inside its memory (005/01 R17)");
                    if constexpr (F == format_t::frame_store)
                    {
                        PYCO_SCRIPT_ASSERT(!typed || bytecode::is_canonical(static_cast<bytecode::type_t>(b), registers[a]), "a stored register canonical for its type (08 R1's 9)");
                    }
                }
                else if constexpr (F == format_t::through_load || F == format_t::through_store)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && c < bytecode::TYPE_COUNT, "registers inside the frame and a type (08 R1's 5, 6)");
                    PYCO_SCRIPT_ASSERT(registers[b] != 0, "a reference a slot's address (005/01 R17)");
                }
                else if constexpr (F == format_t::case_load || F == format_t::case_at || F == format_t::case_make)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && (F != format_t::case_load || c < bytecode::TYPE_COUNT), "registers inside the frame and a type (008/02 S15)");
                    PYCO_SCRIPT_ASSERT(registers[F == format_t::case_make ? a : b] != 0, "a reference an enum's address (008/02 S15)");
                    PYCO_SCRIPT_ASSERT(F != format_t::case_at || (pc[1] >> 8) < bytecode::record_count(net.program), "a payload's record of the program's (008/02 S15)");
                    PYCO_SCRIPT_ASSERT(F != format_t::case_make || bytecode::is_canonical(static_cast<bytecode::type_t>(c & 0xF), registers[b]), "a stored register canonical for its type (08 R1's 9)");
                }
                else if constexpr (F == format_t::frame_release)
                {
                    PYCO_SCRIPT_ASSERT(pc[1] < net.memory_size && (pc[0] >> 8) < bytecode::record_count(net.program), "a slot inside its memory and a record (07-8)");
                }
                else if constexpr (F == format_t::address_of)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && pc[1] < net.memory_size, "a register inside the frame and a slot inside its memory (005/01 R17)");
                }
                else if constexpr (F == format_t::memory_field)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && registers[b] != 0, "registers inside the frame, and a reference a slot's address (005/01 R22)");
                }
                else if constexpr (F == format_t::memory_copy || F == format_t::memory_zero || F == format_t::memory_constant || F == format_t::memory_compare || F == format_t::memory_case)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && ((F != format_t::memory_copy && F != format_t::memory_case) || b < frame) && (F != format_t::memory_compare || (b < frame && c < frame)), "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(F == format_t::memory_constant ? pc[1] < bytecode::memory_constant_count(net.program) : (pc[1] >> 8) < bytecode::record_count(net.program), "a record, or a struct constant, of the program's (005/01 R17)");
                }
                else if constexpr (F == format_t::string_pair || F == format_t::string_measure || F == format_t::string_join || F == format_t::string_compare)
                {
                    // a written or a reference, b a reference, and a join's or a comparison's c a reference too.
                    bool third = F == format_t::string_join || F == format_t::string_compare;
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && (!third || c < frame), "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(registers[b] != 0 && (!third || registers[c] != 0) && ((F != format_t::string_pair && F != format_t::string_join) || registers[a] != 0), "a reference a string's address (005/05 R6)");
                }
                else if constexpr (F == format_t::string_at)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && c < frame, "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(registers[b] != 0, "a reference a string's address (005/05 R6)");
                    PYCO_SCRIPT_ASSERT(bytecode::is_canonical(bytecode::type_t::int32, registers[c]), "an offset an int32 (005/05 R6)");
                }
                else if constexpr (F == format_t::trap_message)
                {
                    PYCO_SCRIPT_ASSERT(b < frame && registers[b] != 0, "a message's reference inside the frame (005/05 R28)");
                    PYCO_SCRIPT_ASSERT(a < bytecode::TRAP_COUNT && (bytecode::opcode_info(opcode_t::trap_message).traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(a))) != 0, "a trap of the row's (08 R1's 10)");
                }
                else if constexpr (F == format_t::string_call)
                {
                    // The built-in's: `text` a format of the program's above its byte, the others the registers they
                    // read past `b` (built_in_registers: a parser's `T` is none, 10-2).
                    bool text = (pc[1] & 0xFFu) == static_cast<uint32_t>(bytecode::built_in_t::text);
                    uint32_t read = (pc[1] & 0xFFu) < bytecode::BUILT_IN_COUNT ? bytecode::built_in_registers(static_cast<bytecode::built_in_t>(pc[1] & 0xFFu)) : 0;
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && (read < 1 || (pc[1] >> 8 & 0xFFu) < frame) && (read < 2 || (pc[1] >> 16 & 0xFFu) < frame), "registers inside the frame (005/05 R6)");
                    PYCO_SCRIPT_ASSERT((pc[1] & 0xFFu) < bytecode::BUILT_IN_COUNT && (!text || (pc[1] >> 8) < bytecode::text_format_count(net.program)), "a built-in and a format of the program's (005/05 R27)");
                }
                else if constexpr (F == format_t::string_slice)
                {
                    // The second word: the first offset's register, the last's above it, then 1 for `..=` and 1 for
                    // offsets of an unsigned type, each offset an integer of any type (plans/005-data 06 R24).
                    uint32_t first = pc[1] & 0xFFu;
                    uint32_t last = (pc[1] >> 8) & 0xFFu;
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && first < frame && last < frame, "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(registers[a] != 0 && registers[b] != 0, "a reference a string's address (005/05 R6)");
                    PYCO_SCRIPT_ASSERT((pc[1] >> 18) == 0, "no bit above a slice's flags (R24)");
                }
                else
                {
                    PYCO_SCRIPT_UNUSED(frame);
                    PYCO_SCRIPT_UNUSED(a);
                    PYCO_SCRIPT_UNUSED(b);
                    PYCO_SCRIPT_UNUSED(c);
                    PYCO_SCRIPT_UNUSED(registers);
                }
            }
            else
            {
                PYCO_SCRIPT_UNUSED(net);
                PYCO_SCRIPT_UNUSED(pc);
                PYCO_SCRIPT_UNUSED(registers);
            }
        }

        static void _poison(uint64_t *registers, uint32_t from, uint32_t to)
        {
            if constexpr (PYCO_SCRIPT_ASSERTS != 0)
            {
                for (uint32_t index = from; index < to; index++)
                {
                    registers[index] = POISON;
                }
            }
            else
            {
                PYCO_SCRIPT_UNUSED(registers);
                PYCO_SCRIPT_UNUSED(from);
                PYCO_SCRIPT_UNUSED(to);
            }
        }

        // ---- the stacks ---------------------------------------------------------------------------------------------

        // The registers a run under `limit` can use: its deepest frame's base is at most 255 a level above the entry's,
        // and a frame is 256 at most, so (limit + 1) * 256 holds them (R2).
        static uint32_t _register_bound(uint32_t limit)
        {
            return (limit + 1) * bytecode::FRAME_REGISTERS_MAXIMUM;
        }

        // The registers from the stack's start to `needed`, the first `used` of them kept: a call's, its window and
        // arguments included. Doubling, bounded by the limit's registers, which the depth, checked first, keeps
        // `needed` within; in the test mode a new block at every call, so a pointer kept across it is freed memory.
        // False when the allocator refused, the stack unchanged.
        static bool _grow_registers(context_t *context, uint64_t needed, uint32_t used);

        // Room in the registers for `needed`, its check inline and the growth out of line (06 R27).
        static PYCO_SCRIPT_INLINE bool _hold_registers(context_t *context, uint64_t needed, uint32_t used)
        {
            if (needed <= context->register_capacity && !context->relocate_at_every_call) [[likely]]
            {
                return true;
            }
            return _grow_registers(context, needed, used);
        }

        PYCO_SCRIPT_NOINLINE static bool _grow_registers(context_t *context, uint64_t needed, uint32_t used)
        {
            uint32_t capacity = context->register_capacity;
            uint64_t bound = _register_bound(context->recursion_limit);
            uint64_t grown = capacity;
            while (grown < needed)
            {
                grown *= 2;
            }
            grown = grown > bound ? bound : grown;
            PYCO_SCRIPT_ASSERT(needed <= grown, "the depth, checked first, bounds the registers (09 R2)");
            if (grown > SIZE_MAX / sizeof(uint64_t))
            {
                return false;
            }
            size_t old_bytes = size_t(capacity) * sizeof(uint64_t);
            size_t new_bytes = size_t(grown) * sizeof(uint64_t);
            if (context->counter != nullptr && !_charge(context->counter, grown - capacity, true))
            {
                return false;
            }
            uint64_t *moved = nullptr;
            if (context->relocate_at_every_call)
            {
                moved = static_cast<uint64_t *>(core::allocate(context->allocator, new_bytes, alignof(uint64_t)));
                if (moved != nullptr)
                {
                    memcpy(moved, context->registers, size_t(used) * sizeof(uint64_t));
                    core::free(context->allocator, context->registers, old_bytes, alignof(uint64_t));
                }
            }
            else
            {
                moved = static_cast<uint64_t *>(core::reallocate(context->allocator, context->registers, old_bytes, new_bytes, alignof(uint64_t)));
            }
            if (moved == nullptr)
            {
                if (context->counter != nullptr)
                {
                    _give_back(context->counter, grown - capacity, true);
                }
                return false;
            }
            context->registers = moved;
            context->register_capacity = static_cast<uint32_t>(grown);
            return true;
        }

        // The deepest that the entry has nested, and the mark that a call asks by it (plans/008-speed 03 T13): the one
        // place that either is written.
        static PYCO_SCRIPT_INLINE void _set_deepest(context_t *context, uint32_t deepest)
        {
            context->deepest = deepest;
            // A frame needs a record, and a level that is counted alone has none, so it may be the deepest past their
            // room.
            context->frame_mark = context->relocate_at_every_call ? 0 : deepest < context->frame_capacity ? deepest : context->frame_capacity;
        }

        // The same where a level is nested that may be the deepest.
        static PYCO_SCRIPT_INLINE void _set_deep(context_t *context, uint32_t level)
        {
            _set_deepest(context, context->deepest > level ? context->deepest : level);
        }

        // A frame pushed, whose record stands past the last one's, and the deepest told where none stood so deep.
        static PYCO_SCRIPT_INLINE void _count_frame(context_t *context)
        {
            context->frame_count++;
            if (context->frame_count > context->deepest) [[unlikely]]
            {
                _set_deepest(context, context->frame_count);
            }
        }

        // The frame records grown by one, doubling up to the limit, which the depth, checked first, keeps the count
        // within; in the test mode a new block at every call. Out of line, as `_next_chunk` is, so a call's handler
        // holds only `_hold_frames`'s test (handler_check.py), and a constant's run counts the growth here (04 R6).
        // False when the allocator or the count refused, the records unchanged.
        PYCO_SCRIPT_NOINLINE static bool _grow_frames(context_t *context)
        {
            uint32_t capacity = context->frame_capacity;
            uint64_t grown = context->frame_count < capacity ? capacity : uint64_t(capacity) * 2;
            grown = grown > context->recursion_limit ? context->recursion_limit : grown;
            PYCO_SCRIPT_ASSERT(context->frame_count < grown, "the depth, checked first, bounds the frames (09 R2)");
            if (grown > SIZE_MAX / sizeof(frame_t))
            {
                return false;
            }
            size_t old_bytes = size_t(capacity) * sizeof(frame_t);
            size_t new_bytes = size_t(grown) * sizeof(frame_t);
            if (context->counter != nullptr && !_charge(context->counter, grown - capacity, true))
            {
                return false;
            }
            frame_t *moved = nullptr;
            if (context->relocate_at_every_call)
            {
                moved = static_cast<frame_t *>(core::allocate(context->allocator, new_bytes, alignof(frame_t)));
                if (moved != nullptr)
                {
                    // Those that stand, and a nested entry's that trapped, which its host function may still read.
                    uint32_t reported = context->trap_first + context->trap_frames;
                    memcpy(moved, context->frames, size_t(reported > context->frame_count ? reported : context->frame_count) * sizeof(frame_t));
                    core::free(context->allocator, context->frames, old_bytes, alignof(frame_t));
                }
            }
            else
            {
                moved = static_cast<frame_t *>(core::reallocate(context->allocator, context->frames, old_bytes, new_bytes, alignof(frame_t)));
            }
            if (moved == nullptr)
            {
                if (context->counter != nullptr)
                {
                    _give_back(context->counter, grown - capacity, true);
                }
                return false;
            }
            context->frames = moved;
            context->frame_capacity = static_cast<uint32_t>(grown);
            return true;
        }

        // Room for one more frame record (09 R2): the records' room, inline; else their growth, out of line. Forced
        // inline, as `_hold_registers` is: with a second caller (006/01's `_enter_value`) the inliner left it out of
        // line, and `call`'s handler gained the call and lost the frame record's register in five hot handlers
        // (handler_check.py).
        static PYCO_SCRIPT_INLINE bool _hold_frames(context_t *context)
        {
            if (context->frame_count < context->frame_capacity && !context->relocate_at_every_call) [[likely]]
            {
                return true;
            }
            return _grow_frames(context);
        }

        // ---- the interrupt (R9) -------------------------------------------------------------------------------------

        // One word says both what the steps are held to and that another thread interrupted them (plans/008-speed 03
        // T14): the budget, or 0, which no entry's is, since its own call is a step. So a step, a round and a call ask
        // both by one comparison. It is read relaxed (core/atomic.h): it needs no order with anything else that the
        // run does, only to be seen.
        static inline uint64_t _step_limit(const context_t *context)
        {
            PYCO_SCRIPT_ASSERT(context->entry != nullptr, "a limit read by an entry, which holds its own (plans/008-speed 03 T17)");
            return core::load_relaxed(&context->_step_limit);
        }

        static inline bool _interrupted(const context_t *context)
        {
            return _step_limit(context) == 0;
        }

        // The limit written from the budget, as an entry begins and as one inside another ends: between entries nothing
        // reads it. An interrupt that stood there is put back, and one sent between the two writes is that same 0, so
        // none is lost, and one ends no more than it stands for.
        static void _hold_steps(context_t *context)
        {
            const uint64_t limit = context->step_budget == 0 ? UINT64_MAX : context->step_budget;
            PYCO_SCRIPT_ASSERT(limit != 0, "a run's limit is no interrupt");
            if (core::exchange_relaxed(&context->_step_limit, limit) == 0)
            {
                core::store_relaxed(&context->_step_limit, uint64_t{0});
            }
        }

        // The interrupt an entry traps by, met: it stays for the entries that one stands in, so it ends them all, and
        // is taken back where the outermost ends (`run`, 03 T7).
        static void _meet_interrupt(context_t *context)
        {
            context->interrupt_met = context->interrupt_met || _interrupted(context);
        }

#if !PYCO_SCRIPT_VM_CHARGING
        // The run's VM's alone: no host reaches a constant's run.
        void interrupt(context_t *context)
        {
            core::store_relaxed(&context->_step_limit, uint64_t{0});
        }
#endif

#if PYCO_SCRIPT_VM_CHARGING
        // ---- the second list's helpers (R24, R26) -------------------------------------------------------------------
        // Each gives an operation's units from its operands, before its work, as the language sees them: a read alone,
        // named only inside a charge or another helper (tools/verification/charging_lines.py holds it). An
        // operation that traps by its own rule before its work (a range, a bound) is given no units, so its own trap
        // stands.

        // `+=` (_append_bytes): the piece's bytes, and the string's own when it is shared, so copied; none past R1's
        // bound, where the append's own `out_of_memory` stands.
        static uint64_t _charge_append(const uint8_t *to, uint64_t piece)
        {
            uint64_t held = _word_at(to);
            if (uint64_t{_text_length(held)} + _text_length(piece) > bytecode::STRING_BYTES_MAXIMUM)
            {
                return 0;
            }
            return uint64_t{_text_length(piece)} + (held != 0 && !_held_alone(&_text(held)->count) ? _text_length(held) : 0);
        }

        // `a = b + c` (_join_text): both operands' bytes, none past R1's bound, where the join's own `out_of_memory`
        // stands.
        static uint64_t _charge_text_join(uint64_t left, uint64_t right)
        {
            uint64_t length = uint64_t{_text_length(left)} + _text_length(right);
            return length > bytecode::STRING_BYTES_MAXIMUM ? 0 : length;
        }

        // A string read at `offset`: the bytes it stands among, none where it is past them.
        static uint64_t _charge_text_read(uint64_t word, int32_t offset)
        {
            return offset >= 0 && static_cast<uint32_t>(offset) < _text_length(word) ? _text_length(word) : 0;
        }

        // A string's slice: the bytes it takes, none when its range is out.
        static uint64_t _charge_text_slice(uint64_t source, uint64_t first, uint64_t last, uint32_t second)
        {
            uint64_t end = 0;
            bool inside = _slice_range(first, last, (second & bytecode::SLICE_INCLUSIVE) != 0, (second & bytecode::SLICE_UNSIGNED) != 0, _text_length(source), &end);
            return inside ? end - first : 0;
        }

        // A search of a string by find_bytes (`contains`, `find`, and `split`'s): its text's bytes and its pattern's,
        // read in the language's terms whatever the search's own count.
        static uint64_t _charge_search(uint64_t text, uint64_t pattern)
        {
            return uint64_t{_text_length(text)} + _text_length(pattern);
        }

        // `split`'s search (_split_text): its text's and its separator's bytes, none for an empty separator, which
        // traps first. Its pieces are charged as the split finds them, and the bytes they copy once it has them all.
        static uint64_t _charge_split(uint64_t text, uint64_t separator)
        {
            return _text_length(separator) == 0 ? 0 : _charge_search(text, separator);
        }

        // A `string_call`'s searched bytes (`contains`, `find`), a search's by find_bytes; none for any other built-in.
        static uint64_t _charge_built_in_searched(uint32_t second, const uint64_t *registers, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
            if (built_in != bytecode::built_in_t::contains && built_in != bytecode::built_in_t::find)
            {
                return 0;
            }
            return _charge_search(_word_at(reinterpret_cast<const uint8_t *>(registers[b])), _word_at(reinterpret_cast<const uint8_t *>(registers[static_cast<uint8_t>(second >> 8)])));
        }

        // A `string_call`'s compared bytes (`starts_with`, `ends_with`): the pattern's against as many of the text's,
        // none past the shorter, the two operands' together as `_charge_order` gives; none for any other built-in.
        static uint64_t _charge_built_in_compared(uint32_t second, const uint64_t *registers, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
            if (built_in != bytecode::built_in_t::starts_with && built_in != bytecode::built_in_t::ends_with)
            {
                return 0;
            }
            return _charge_order(_word_at(reinterpret_cast<const uint8_t *>(registers[b])), _word_at(reinterpret_cast<const uint8_t *>(registers[static_cast<uint8_t>(second >> 8)])));
        }

        // A `string_call`'s bytes read and made, by its built-in, its planners' own sizes, none past R1's bound, whose
        // trap is the call's own: a case change reads and writes its text; repeat, join and pad make their size, join
        // reading each part; `trim` reads its text; the bytes conversions and the parsers read theirs. The text form
        // is charged by its writer (_call_built_in), the searches and the prefix tests by their own helpers.
        static uint64_t _charge_built_in_made(uint32_t second, const uint64_t *registers, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
            if (built_in == bytecode::built_in_t::text || built_in == bytecode::built_in_t::contains || built_in == bytecode::built_in_t::starts_with || built_in == bytecode::built_in_t::ends_with || built_in == bytecode::built_in_t::find)
            {
                return 0; // b is `text`'s value, of any type, or a search's, charged by its own helper
            }
            uint64_t source = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
            uint8_t c = static_cast<uint8_t>(second >> 8);
            uint8_t d = static_cast<uint8_t>(second >> 16);
            uint64_t size = 0;
            switch (built_in)
            {
            case bytecode::built_in_t::to_upper:
            case bytecode::built_in_t::to_lower:
            case bytecode::built_in_t::trim:
            case bytecode::built_in_t::parse_int:
            case bytecode::built_in_t::parse_float:
            case bytecode::built_in_t::from_bytes:
                return 0; // read a byte at a time with work of its own: _charge_built_in_scanned's (AQ510)
            case bytecode::built_in_t::to_bytes:
                return _text_length(source);
            case bytecode::built_in_t::repeat:
                return core::plan_repeat(_text_length(source), _int32_of(registers[c]), bytecode::STRING_BYTES_MAXIMUM, &size) == core::text_trap_t::none ? size : 0;
            case bytecode::built_in_t::join:
            {
                const bytecode::array_header_t *held = source == 0 ? nullptr : _array(source);
                core::text_parts_t parts = {.holder = held, .part = _array_part, .count = held == nullptr ? 0 : held->length};
                core::string_view_t separator = _text_view(_word_at(reinterpret_cast<const uint8_t *>(registers[c])));
                return core::plan_join(parts, separator, bytecode::STRING_BYTES_MAXIMUM, &size) == core::text_trap_t::none ? size : 0;
            }
            case bytecode::built_in_t::pad_left:
            case bytecode::built_in_t::pad_right:
            {
                core::text_pad_t pad = {};
                return core::plan_pad(_text_view(source), _int32_of(registers[c]), _int32_of(registers[d]), bytecode::STRING_BYTES_MAXIMUM, &pad, &size) == core::text_trap_t::none ? size : 0;
            }
            case bytecode::built_in_t::text:
            case bytecode::built_in_t::contains:
            case bytecode::built_in_t::starts_with:
            case bytecode::built_in_t::ends_with:
            case bytecode::built_in_t::find:
                return 0;
            }
            return 0;
        }
        // The bytes a built-in reads one at a time with work of its own on each (AQ510): a parse's digits, `trim`'s
        // ends, `from_bytes`' validation and a case's change each read their text once and write at most as much, so
        // the scanned byte's rate, measured on each, holds their whole work.
        static uint64_t _charge_built_in_scanned(uint32_t second, const uint64_t *registers, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
            uint64_t source = 0;
            switch (built_in)
            {
            case bytecode::built_in_t::to_upper:
            case bytecode::built_in_t::to_lower:
            case bytecode::built_in_t::trim:
            case bytecode::built_in_t::parse_int:
            case bytecode::built_in_t::parse_float:
                return _text_length(_word_at(reinterpret_cast<const uint8_t *>(registers[b])));
            case bytecode::built_in_t::from_bytes:
                source = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
                return source == 0 ? 0 : _array(source)->length;
            default:
                return 0;
            }
        }

        // A fixed array's fill (_fill_fixed, `fixed_fill`): every element's bytes, each element written by itself, and
        // each when it holds a count.
        static uint64_t _charge_fill_elements(const context_t *context, uint32_t record)
        {
            return bytecode::fixed_shape(context->program, record).length;
        }

        static uint64_t _charge_fill_bytes(const context_t *context, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return uint64_t{shape.length} * shape.stride;
        }

        static uint64_t _charge_fill_counted(const context_t *context, uint32_t record)
        {
            bytecode::fixed_shape_t shape = bytecode::fixed_shape(context->program, record);
            return bytecode::record_counted(context->program, shape.element - bytecode::RECORD_BASE) ? shape.length : 0;
        }

        // A writable span over a dynamic array (_make_span): the array made its own, as `_unique` charges it.
        static uint64_t _charge_span_bytes(const context_t *context, const uint8_t *from, uint32_t record, bool writable)
        {
            bytecode::record_t source = bytecode::record(bytecode::program(context->program), record);
            if (!writable || source.kind != bytecode::record_kind_t::array || _array_length(_word_at(from)) == 0)
            {
                return 0;
            }
            return _charge_unique(context, from, source.fields.data[0], _array_length(_word_at(from)));
        }

        static uint64_t _charge_span_counted(const context_t *context, const uint8_t *from, uint32_t record, bool writable)
        {
            bytecode::record_t source = bytecode::record(bytecode::program(context->program), record);
            if (!writable || source.kind != bytecode::record_kind_t::array || _array_length(_word_at(from)) == 0)
            {
                return 0;
            }
            return _charge_unique_counted(context, from, source.fields.data[0], _array_length(_word_at(from)));
        }

        // `join`'s parts, each read for its length and its bytes; none for any other built-in.
        static uint64_t _charge_built_in_parts(uint32_t second, const uint64_t *registers, uint8_t b)
        {
            if (static_cast<bytecode::built_in_t>(second & 0xFF) != bytecode::built_in_t::join)
            {
                return 0;
            }
            uint64_t source = _word_at(reinterpret_cast<const uint8_t *>(registers[b]));
            return source != 0 ? _array(source)->length : 0;
        }

        // A record's copy or move by the memory rows (AQ502): `copy`'s bytes, `move`'s and the source's zeroed.
        static uint64_t _charge_record_copied(const context_t *context, opcode_t row, uint32_t record)
        {
            uint64_t size = bytecode::record_layout(context->program, record).size;
            return row == opcode_t::move_record ? 2 * size : size;
        }

        // A record zeroed (`memory_zero`), a struct constant written whole (_copy_constant): its bytes.
        static uint64_t _charge_record_bytes(const context_t *context, uint32_t record)
        {
            return bytecode::record_layout(context->program, record).size;
        }

        static uint64_t _charge_constant_bytes(const context_t *context, uint32_t index)
        {
            return bytecode::record_layout(context->program, bytecode::memory_constant(context->program, index).record).size;
        }

        // An enum's case made or read (`memory_case`): its payload's bytes and its enum's, written or zeroed.
        static uint64_t _charge_case_bytes(const context_t *context, uint32_t payload)
        {
            uint32_t enumeration = bytecode::payload_enumeration(context->program, payload);
            return bytecode::record_layout(context->program, payload).size + bytecode::record_layout(context->program, enumeration).size;
        }

        // What an entry, or a batch's next element, costs before its first instruction (plans/007-boundary 06 B5): a
        // unit, as a script's own call is an instruction; and for one of a host's what that call's row is charged, its
        // frame's counted words and the bytes of what it is given by value, none of which a constant's run has. What
        // the library does around an entry is charged to its start, and to no element after a batch's first.
        static uint64_t _charge_entered(const context_t *context, uint32_t function)
        {
            const bytecode::entry_callee_t *callee = context->entry->callee;
            if (callee == nullptr)
            {
                return 1;
            }
            const bool next = context->entry->batch != nullptr && context->entry->batch->element > 0;
            return 1 + CHARGES.rows[static_cast<uint32_t>(opcode_t::call)] + steps_of(next ? 0 : 1, CHARGES.host_entered) + steps_of(bytecode::callee(context->program, function).counted_bytes / 8, CHARGES.frame_word) + steps_of(callee->own_size, CHARGES.byte);
        }

        // The bytes that cross a call of a host's function, whose call itself is owed at a rate of its own: its
        // arguments', its results' and what it was lent for writing, a scalar a register's.
        static uint64_t _charge_crossed(const context_t *context, const bytecode::host_callee_t &callee)
        {
            uint64_t bytes = 0;
            for (uint32_t index = 0; index < callee.parameter_count + callee.declared_count; index++)
            {
                const bytecode::host_place_t &place = callee.places[index];
                bytes += place.record == bytecode::NO_RECORD ? sizeof(uint64_t) : bytecode::record_layout(context->program, place.record).size;
            }
            return bytes;
        }

        // The elements that hold a count among `count` lent for writing, copied for the context to keep (_kept_copy).
        static uint64_t _charge_lent_counted(const context_t *context, uint32_t element, uint32_t count)
        {
            return _element_counted(context->program, element) ? count : 0;
        }

        // An interface's block made (_make_interface): its bytes, the held value copied in.
        static uint64_t _charge_interface_bytes(const context_t *context, uint32_t table)
        {
            return _interface_block_bytes(context->program, bytecode::method_table(bytecode::program(context->program), table).held);
        }
#endif

        // ---- dispatch -----------------------------------------------------------------------------------------------

        // Each row's place in the switch: its code, past the primary page's 256 for an extended row.
        constexpr uint32_t _case(opcode_t opcode)
        {
            return (bytecode::_PAGES[static_cast<uint32_t>(opcode)] == page_t::extended ? 256u : 0u) + bytecode::code_of(opcode);
        }

        // An instruction's place there, by its first word.
        static inline uint32_t _case_of(uint32_t word)
        {
            uint32_t code = word & 0xFF;
            return code == bytecode::CODE<opcode_t::extended> ? 256u + (word >> 24) : code;
        }

        constexpr uint32_t _rows(page_t page)
        {
            uint32_t count = 0;
            for (page_t row : bytecode::_PAGES)
            {
                count += row == page ? 1 : 0;
            }
            return count;
        }

#if PYCO_SCRIPT_VM_SWITCH_DISPATCH
#define PYCO_SCRIPT_VM_HANDLER(name) case _case(opcode_t::name):
#define PYCO_SCRIPT_VM_NEXT() goto _dispatch
#define PYCO_SCRIPT_VM_EXTENDED() \
    code = 256 + (word >> 24);    \
    goto _redispatch
#else
// Each label's address and each `goto *` marked as the extension it is (D8: no flag or pragma), the goto inside a
// statement expression, which `__extension__` marks too: jumping out of one is the extension's own use.
// A code indexes its page's table unchecked, by R1's 2 (R12), which debug builds assert before the jump.
#define PYCO_SCRIPT_VM_HANDLER(name) _handler_##name:
#define PYCO_SCRIPT_VM_NEXT()                                                                                      \
    word = *pc;                                                                                                    \
    PYCO_SCRIPT_ASSERT((word & 0xFF) < PYCO_SCRIPT_COUNT_OF(_PRIMARY), "a code of a row of its page (08 R1's 2)"); \
    __extension__({ goto *_PRIMARY[word & 0xFF]; })
#define PYCO_SCRIPT_VM_EXTENDED()                                                                                  \
    PYCO_SCRIPT_ASSERT((word >> 24) < PYCO_SCRIPT_COUNT_OF(_EXTENDED), "a code of a row of its page (08 R1's 2)"); \
    __extension__({ goto *_EXTENDED[word >> 24]; })
#define PYCO_SCRIPT_VM_ENTRY_primary(name) __extension__ &&_handler_##name,
#define PYCO_SCRIPT_VM_ENTRY_extended(name)
#define PYCO_SCRIPT_VM_EXTENDED_ENTRY_primary(name)
#define PYCO_SCRIPT_VM_EXTENDED_ENTRY_extended(name) __extension__ &&_handler_##name,
#endif

        // Each row's dispatches counted, in the coverage preset alone (plans/003 10 R5): every context's, bumped
        // relaxed (core/atomic.h), since contexts may run on several threads; built otherwise, the count is no code.
#if defined(PYCO_SCRIPT_VM_COUNT)
        // Another count of its own (tests/differential/each_row.cpp), which holds the stretches' sums to the rows a run
        // executes.
#elif PYCO_SCRIPT_COVERAGE
        static uint64_t _code_counts[PYCO_SCRIPT_COUNT_OF(bytecode::_PAGES)];

        core::view_t<const uint64_t> code_counts()
        {
            return {.data = _code_counts, .count = PYCO_SCRIPT_COUNT_OF(_code_counts)};
        }
#define PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_UNUSED(core::add_relaxed(&_code_counts[static_cast<uint32_t>(opcode_t::name)], uint64_t{1}));
#else
#define PYCO_SCRIPT_VM_COUNT(name)
#endif

        // A row's body, its format's, in a scope of its own that names its row as a constant, so a body a row of
        // another family shares (07 R23's span rows) tells them apart by `if constexpr`, at no cost to the rows it
        // serves.
#define PYCO_SCRIPT_VM_ROW(name, format, page, result, operands, evaluation, kind, other) \
    {                                                                                     \
        [[maybe_unused]] constexpr opcode_t row_opcode = opcode_t::name;                  \
        PYCO_SCRIPT_VM_BODY_##format(format, page, result, operands, evaluation, kind, other) \
    }

        // A row's handler, by its format: a value-writing row's _value, a branch's _branch, and the control rows' own
        // code in _execute, `step` and `jump` here, being short.
#define PYCO_SCRIPT_VM_VALUE(format, page, result, operands, evaluation, kind, other)                                                                                 \
    {                                                                                                                                                                 \
        _check<format_t::format, page_t::page, type_class_t::operands>(net, pc, registers);                                                                           \
        scalar = _value<format_t::format, page_t::page, type_class_t::result, _evaluations::evaluation, _kinds::kind, _kinds::other>(word, pc, registers, constants); \
        if (scalar != core::scalar_trap_t::none) [[unlikely]]                                                                                                         \
        {                                                                                                                                                             \
            goto _operation_trapped;                                                                                                                                  \
        }                                                                                                                                                             \
        pc += _WORDS<format_t::format, page_t::page>;                                                                                                                 \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BRANCH(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                        \
        _check<format_t::format, page_t::page, type_class_t::operands>(net, pc, registers);                                  \
        pc = _branch<format_t::format, type_class_t::operands, _evaluations::evaluation, _kinds::kind>(word, pc, registers); \
        PYCO_SCRIPT_VM_ARRIVED                                                                                               \
        PYCO_SCRIPT_VM_NEXT();                                                                                               \
    }
#define PYCO_SCRIPT_VM_BODY_abc PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_abc_count PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_abcd PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_ab PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_ab_immediate PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_a_type_immediate PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_a_type_constant PYCO_SCRIPT_VM_VALUE
#define PYCO_SCRIPT_VM_BODY_branch_registers PYCO_SCRIPT_VM_BRANCH
#define PYCO_SCRIPT_VM_BODY_branch_registers_unless PYCO_SCRIPT_VM_BRANCH
#define PYCO_SCRIPT_VM_BODY_branch_short PYCO_SCRIPT_VM_BRANCH
#define PYCO_SCRIPT_VM_BODY_branch_bool PYCO_SCRIPT_VM_BRANCH
#define PYCO_SCRIPT_VM_BODY_branch_bool_unless PYCO_SCRIPT_VM_BRANCH
// A row of 8 and 16 bits: its work out of line (`_narrow`).
#define PYCO_SCRIPT_VM_NARROW(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                 \
        _check<format_t::format, page_t::page, type_class_t::operands>(net, pc, registers);           \
        scalar = _narrow(row_opcode, registers, word, pc[1]);                                         \
        if (scalar != core::scalar_trap_t::none) [[unlikely]]                                         \
        {                                                                                             \
            goto _operation_trapped;                                                                  \
        }                                                                                             \
        pc += _WORDS<format_t::format, page_t::page>;                                                 \
        PYCO_SCRIPT_VM_NEXT();                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_narrow_abc PYCO_SCRIPT_VM_NARROW
#define PYCO_SCRIPT_VM_BODY_narrow_abc_count PYCO_SCRIPT_VM_NARROW
#define PYCO_SCRIPT_VM_BODY_narrow_ab PYCO_SCRIPT_VM_NARROW
#define PYCO_SCRIPT_VM_BODY_narrow_ab_immediate PYCO_SCRIPT_VM_NARROW
// A jump relies on R1's 4: its target is an instruction's first word in its function.
#define PYCO_SCRIPT_VM_BODY_jump(format, page, result, operands, evaluation, kind, other) \
    {                                                                                     \
        _check<format_t::jump, page_t::page, type_class_t::none>(net, pc, registers);     \
        pc = _target(pc, _WORDS<format_t::jump, page_t::page>, pc[1]);                    \
        PYCO_SCRIPT_VM_ARRIVED                                                            \
        PYCO_SCRIPT_VM_NEXT();                                                            \
    }
// A step spends one of the budget, or traps with budget_exhausted, as does an interrupt. R1's 11 puts a step or a call
// on every cycle, so the budget bounds every run.
#define PYCO_SCRIPT_VM_BODY_step(format, page, result, operands, evaluation, kind, other) \
    {                                                                                     \
        _check<format_t::step, page_t::page, type_class_t::none>(net, pc, registers);     \
        PYCO_SCRIPT_VM_HELD                                                               \
        if (++steps > _step_limit(context)) [[unlikely]]                                  \
        {                                                                                 \
            goto _budget_trapped;                                                         \
        }                                                                                 \
        pc += _WORDS<format_t::step, page_t::page>;                                       \
        PYCO_SCRIPT_VM_NEXT();                                                            \
    }
// A loop's round (plans/008-speed 01 C1): its counter one more, which is past any end where it would wrap, so it is
// narrowed only there, and the compare with its end; where another
// begins, the `step` at the header is spent as its own row spends it, and the run goes on past it. A step that may not
// be spent is left to that row, dispatched, so its trap, its place and its count are its own. The charging VM arrives
// at that `step`, whose stretch counts it.
// One that is `counted` goes past the `call_inlined` after that step too (plans/008-speed 04 U3), spending the steps of
// both at once: its level was asked as the loop was entered, and is this frame's still. Where the budget doesn't hold
// them all, and in the charging VM, whose work may end at each, the two rows are run as they stand.
// The way back of a round: to the `step` before which `before` stands, spent here where the budget holds one more.
#define PYCO_SCRIPT_VM_BODY_round_back(format, page)                                                 \
        pc = before + _WORDS<format_t::format, page_t::page>;                                        \
        PYCO_SCRIPT_VM_ARRIVED                                                                       \
        if (steps < _step_limit(context)) [[likely]]                                                 \
        {                                                                                            \
            PYCO_SCRIPT_VM_PASSED(step)                                                              \
            PYCO_SCRIPT_VM_HELD                                                                      \
            steps++;                                                                                 \
            pc = before + _WORDS<format_t::format, page_t::page> + _WORDS<format_t::step, page_t::primary>;\
            PYCO_SCRIPT_VM_NEXT();                                                                   \
        }                                                                                            \
        PYCO_SCRIPT_VM_NEXT();
#define PYCO_SCRIPT_VM_BODY_round_registers(format, page, result, operands, evaluation, kind, other) \
    {                                                                                                \
        _check<format_t::format, page_t::page, type_class_t::operands>(net, pc, registers);          \
        const int64_t round = static_cast<int64_t>(registers[_a(word)]) + 1;                         \
        if (round >= _round_end<format_t::format>(word, registers)) [[unlikely]]                     \
        {                                                                                            \
            registers[_a(word)] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(round)));\
            pc += _WORDS<format_t::format, page_t::page>;                                            \
            PYCO_SCRIPT_VM_ARRIVED                                                                   \
            PYCO_SCRIPT_VM_NEXT();                                                                   \
        }                                                                                            \
        registers[_a(word)] = static_cast<uint64_t>(round);                                          \
        const uint32_t *before = pc + static_cast<int32_t>(pc[1]); /* the target, less this row */   \
        if constexpr (row_opcode == opcode_t::round_less_int32_counted)                              \
        {                                                                                            \
            const uint32_t *counts = before + _WORDS<format_t::format, page_t::page> + _WORDS<format_t::step, page_t::primary>;\
            const uint64_t asked = steps + 1 + _a(*counts);                                          \
            if (PYCO_SCRIPT_VM_AT_ONCE(asked <= _step_limit(context))) [[likely]]                    \
            {                                                                                        \
                PYCO_SCRIPT_VM_PASSED(step)                                                          \
                PYCO_SCRIPT_VM_PASSED(call_inlined)                                                  \
                steps = asked;                                                                       \
                pc = counts + _WORDS<format_t::inlined, page_t::primary>;                            \
                PYCO_SCRIPT_VM_NEXT();                                                               \
            }                                                                                        \
        }                                                                                            \
        PYCO_SCRIPT_VM_BODY_round_back(format, page)                                                 \
    }
// A round over an array (plans/008-speed 04 E): its end is the array's length, asked here, and the row after the step
// that takes the next element is done here too, by its own words, where the next index is an element's: not where it is
// below 0, which is under any length and no element's. That one, a step that may not be spent, an array lent for
// writing that isn't its own yet and the charging VM's go back as any round does, so each trap, its place and each
// charge are the rows' own.
#define PYCO_SCRIPT_VM_BODY_round_array(format, page, result, operands, evaluation, kind, other)     \
    {                                                                                                \
        _check<format_t::format, page_t::page, type_class_t::operands>(net, pc, registers);          \
        const uint64_t held = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));      \
        const uint64_t index = registers[_a(word)] + 1;                                              \
        const uint32_t *before = pc + static_cast<int32_t>(pc[1]); /* the target, less this row */   \
        if (index < _array_length(held)) [[likely]]                                                  \
        {                                                                                            \
            registers[_a(word)] = index;                                                             \
            constexpr bool WRITES = row_opcode == opcode_t::round_array_element_mutable;             \
            if (PYCO_SCRIPT_VM_AT_ONCE(steps < _step_limit(context) && (!WRITES || _is_own(_array(held))))) [[likely]]\
            {                                                                                        \
                const uint32_t *takes = before + _WORDS<format_t::format, page_t::page> + _WORDS<format_t::step, page_t::primary>;\
                PYCO_SCRIPT_VM_PASSED(step)                                                          \
                steps++;                                                                             \
                if constexpr (row_opcode == opcode_t::round_array_load)                              \
                {                                                                                    \
                    PYCO_SCRIPT_VM_PASSED(array_load)                                                \
                    registers[_a(*takes)] = _load_element_of(_array(held)->elements, index, static_cast<uint8_t>(takes[1]));\
                }                                                                                    \
                else                                                                                 \
                {                                                                                    \
                    if constexpr (WRITES)                                                            \
                    {                                                                                \
                        PYCO_SCRIPT_VM_PASSED(array_element_mutable)                                 \
                        _refer(&_array(held)->count);                                                \
                    }                                                                                \
                    else                                                                             \
                    {                                                                                \
                        PYCO_SCRIPT_VM_PASSED(array_element)                                         \
                    }                                                                                \
                    registers[_a(*takes)] = reinterpret_cast<uint64_t>(_array(held)->elements + index * bytecode::record_layout(context->program, takes[1] >> 8).size);\
                }                                                                                    \
                pc = takes + _WORDS<format_t::array_at, page_t::primary>;                            \
                PYCO_SCRIPT_VM_NEXT();                                                               \
            }                                                                                        \
        }                                                                                            \
        else if (static_cast<int64_t>(index) >= 0)                                                   \
        {                                                                                            \
            registers[_a(word)] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(index)));\
            pc += _WORDS<format_t::format, page_t::page>;                                            \
            PYCO_SCRIPT_VM_ARRIVED                                                                   \
            PYCO_SCRIPT_VM_NEXT();                                                                   \
        }                                                                                            \
        registers[_a(word)] = index;                                                                 \
        PYCO_SCRIPT_VM_BODY_round_back(format, page)                                                 \
    }
#define PYCO_SCRIPT_VM_BODY_round_short PYCO_SCRIPT_VM_BODY_round_registers
#define PYCO_SCRIPT_VM_BODY_switch_table(format, page, result, operands, evaluation, kind, other) goto _jump_table;
#define PYCO_SCRIPT_VM_BODY_inlined(format, page, result, operands, evaluation, kind, other) goto _call_inlined;
#define PYCO_SCRIPT_VM_BODY_call(format, page, result, operands, evaluation, kind, other) goto _call;
#define PYCO_SCRIPT_VM_BODY_call_function(format, page, result, operands, evaluation, kind, other) goto _call_function;
#define PYCO_SCRIPT_VM_BODY_host_call(format, page, result, operands, evaluation, kind, other) goto _host_call;
// A function value's make (006/01 R1, R5): its slot, a frame's memory slot the verifier holds whole, given the
// function's index and its captures' address, or none.
#define PYCO_SCRIPT_VM_BODY_function_make(format, page, result, operands, evaluation, kind, other)                       \
    {                                                                                                                  \
        _check<format_t::function_make, page_t::page, type_class_t::none>(net, pc, registers);                         \
        *reinterpret_cast<bytecode::function_slot_t *>(registers[_a(word)]) = {.function = pc[1], .zero = 0, .captures = nullptr}; \
        pc += _WORDS<format_t::function_make, page_t::page>;                                                           \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }
#define PYCO_SCRIPT_VM_BODY_function_make_captures(format, page, result, operands, evaluation, kind, other)                                                                     \
    {                                                                                                                                                                         \
        _check<format_t::function_make_captures, page_t::page, type_class_t::none>(net, pc, registers);                                                                        \
        *reinterpret_cast<bytecode::function_slot_t *>(registers[_a(word)]) = {.function = pc[1], .zero = 0, .captures = reinterpret_cast<uint8_t *>(registers[_b(word)])}; \
        pc += _WORDS<format_t::function_make_captures, page_t::page>;                                                                                                         \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                                                \
    }
// An interface value's make (006/02 R1, R2): its slot a frame's place the verifier holds whole, given a block of the
// held value, a record's at b's slot or a scalar's in b, and the method table the second word names.
#define PYCO_SCRIPT_VM_BODY_interface_make(format, page, result, operands, evaluation, kind, other)                                                     \
    {                                                                                                                                                  \
        _check<format_t::interface_make, page_t::page, type_class_t::none>(net, pc, registers);                                                        \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_interface_bytes(context, pc[1]), CHARGES.byte))                                                                   \
        if (!_make_interface(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), 0, pc[1])) [[unlikely]] \
        {                                                                                                                                              \
            trap = bytecode::trap_t::out_of_memory;                                                                                                    \
            goto _trapped;                                                                                                                             \
        }                                                                                                                                              \
        pc += _WORDS<format_t::interface_make, page_t::page>;                                                                                          \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                         \
    }
#define PYCO_SCRIPT_VM_BODY_interface_make_scalar(format, page, result, operands, evaluation, kind, other)                                      \
    {                                                                                                                                         \
        _check<format_t::interface_make_scalar, page_t::page, type_class_t::none>(net, pc, registers);                                         \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_interface_bytes(context, pc[1]), CHARGES.byte))                                         \
        if (!_make_interface(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), nullptr, registers[_b(word)], pc[1])) [[unlikely]]    \
        {                                                                                                                                     \
            trap = bytecode::trap_t::out_of_memory;                                                                                           \
            goto _trapped;                                                                                                                    \
        }                                                                                                                                     \
        pc += _WORDS<format_t::interface_make_scalar, page_t::page>;                                                                          \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                \
    }
// A member call's two rows share their format (006/02 R6): the `mutable` one goes to its own label, so each handler
// is one straight line.
#define PYCO_SCRIPT_VM_BODY_member_call(format, page, result, operands, evaluation, kind, other) \
    if constexpr (row_opcode == opcode_t::member_call_mutable)                                  \
    {                                                                                            \
        goto _member_call_mutable;                                                               \
    }                                                                                            \
    else                                                                                         \
    {                                                                                            \
        goto _member_call;                                                                       \
    }
#define PYCO_SCRIPT_VM_BODY_return_values(format, page, result, operands, evaluation, kind, other) \
    if constexpr (row_opcode == opcode_t::return_value)                                            \
    {                                                                                              \
        goto _return_value;                                                                        \
    }                                                                                              \
    else if constexpr (row_opcode == opcode_t::return_none)                                        \
    {                                                                                              \
        goto _return_none;                                                                         \
    }                                                                                              \
    else                                                                                           \
    {                                                                                              \
        goto _return;                                                                              \
    }
#define PYCO_SCRIPT_VM_BODY_trap(format, page, result, operands, evaluation, kind, other) goto _trap_instruction;
#define PYCO_SCRIPT_VM_BODY_extended(format, page, result, operands, evaluation, kind, other) \
    {                                                                                         \
        PYCO_SCRIPT_VM_EXTENDED();                                                            \
    }
// The memory rows (plans/005-data 01 R17) rely on the verifier's memory rules where a check would be: a frame's access
// lies inside a memory slot of the frame's memory, at a field of the access's type; a reference is a slot's address
// that `address_of` or an address parameter made, its slot live for the access (R4's chunks never move); a load's slot
// is written; and a copy's, a zeroing's and a comparison's record is their slots'.
#define PYCO_SCRIPT_VM_BODY_frame_load(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                         \
        _check<format_t::frame_load, page_t::page, type_class_t::none>(net, pc, registers);                   \
        registers[_a(word)] = _load_field(frame->memory + pc[1], _b(word));                                   \
        pc += _WORDS<format_t::frame_load, page_t::page>;                                                     \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_frame_store(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                         \
        _check<format_t::frame_store, page_t::page, type_class_t::none>(net, pc, registers);                  \
        _store_field(frame->memory + pc[1], _b(word), registers[_a(word)]);                                   \
        pc += _WORDS<format_t::frame_store, page_t::page>;                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_through_load(format, page, result, operands, evaluation, kind, other)                                                         \
    {                                                                                                                                                    \
        _check<format_t::through_load, page_t::page, type_class_t::none>(net, pc, registers);                                                            \
        registers[_a(word)] = _load_field(reinterpret_cast<const uint8_t *>(registers[_b(word)]) + pc[1], _c<format_t::through_load, page_t::page>(word, pc));    \
        pc += _WORDS<format_t::through_load, page_t::page>;                                                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                           \
    }
#define PYCO_SCRIPT_VM_BODY_through_store(format, page, result, operands, evaluation, kind, other)                                                       \
    {                                                                                                                                                   \
        _check<format_t::through_store, page_t::page, type_class_t::none>(net, pc, registers);                                                          \
        _store_field(reinterpret_cast<uint8_t *>(registers[_b(word)]) + pc[1], _c<format_t::through_store, page_t::page>(word, pc), registers[_a(word)]);    \
        pc += _WORDS<format_t::through_store, page_t::page>;                                                                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                          \
    }
// A counted slot let go of where its value ends (07-8): a word that is 0 holds nothing, in a record of one.
#define PYCO_SCRIPT_VM_BODY_frame_release(format, page, result, operands, evaluation, kind, other)            \
    {                                                                                                         \
        _check<format_t::frame_release, page_t::page, type_class_t::none>(net, pc, registers);                \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_record_bytes(context, word >> 8), CHARGES.byte))               \
        _release_slot(context, word >> 8, frame->memory + pc[1]);                                             \
        pc += _WORDS<format_t::frame_release, page_t::page>;                                                  \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_address_of(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                         \
        _check<format_t::address_of, page_t::page, type_class_t::none>(net, pc, registers);                   \
        registers[_a(word)] = reinterpret_cast<uint64_t>(frame->memory + pc[1]);                               \
        pc += _WORDS<format_t::address_of, page_t::page>;                                                     \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// A copy of a counted record retains its source's strings before it releases its destination's (005/05 R3); `move`,
// the row's own code telling it from `copy`, moves them, its source left zero.
#define PYCO_SCRIPT_VM_BODY_memory_copy(format, page, result, operands, evaluation, kind, other)                     \
    {                                                                                                              \
        _check<format_t::memory_copy, page_t::page, type_class_t::none>(net, pc, registers);                       \
        if constexpr (PYCO_SCRIPT_ASSERTS != 0)                                                                    \
        {                                                                                                          \
            _check_places<format_t::memory_copy>(context, row_opcode, pc, registers);                              \
        }                                                                                                          \
        if constexpr (row_opcode == opcode_t::span_make || row_opcode == opcode_t::span_make_mutable)              \
        {                                                                                                          \
            PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_span_bytes(context, reinterpret_cast<const uint8_t *>(registers[_b(word)]), pc[1] >> 8, row_opcode == opcode_t::span_make_mutable), CHARGES.byte) + \
                                  steps_of(_charge_span_counted(context, reinterpret_cast<const uint8_t *>(registers[_b(word)]), pc[1] >> 8, row_opcode == opcode_t::span_make_mutable), CHARGES.element)) \
            if (!_make_span(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<uint8_t *>(registers[_b(word)]), pc[1] >> 8, \
                           row_opcode == opcode_t::span_make_mutable)) [[unlikely]]                                  \
            {                                                                                                      \
                goto _out_of_memory_trapped;                                                                       \
            }                                                                                                      \
            pc += _WORDS<format_t::memory_copy, page_t::page>;                                                     \
            PYCO_SCRIPT_VM_NEXT();                                                                                 \
        }                                                                                                          \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_record_copied(context, row_opcode, pc[1] >> 8), CHARGES.byte)) \
        uint32_t record = pc[1] >> 8;                                                                              \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                            \
        uint8_t *from = reinterpret_cast<uint8_t *>(registers[_b(word)]);                                          \
        uint64_t size = bytecode::record_layout(context->program, record).size;                                    \
        if constexpr (row_opcode == opcode_t::move_record)                                                      \
        {                                                                                                          \
            if (to != from)                                                                                        \
            {                                                                                                      \
                if (_counted(context, record))                                                                     \
                {                                                                                                  \
                    _count_record(context, record, to, _counting_t::release);                                      \
                }                                                                                                  \
                memmove(to, from, size);                                                                           \
                memset(from, 0, size);                                                                             \
            }                                                                                                      \
        }                                                                                                          \
        else                                                                                                       \
        {                                                                                                          \
            if (_counted(context, record))                                                                         \
            {                                                                                                      \
                _count_record(context, record, from, _counting_t::retain);                                         \
                _count_record(context, record, to, _counting_t::release);                                          \
            }                                                                                                      \
            _copy_bytes(to, from, size);                                                                           \
        }                                                                                                          \
        pc += _WORDS<format_t::memory_copy, page_t::page>;                                                         \
        PYCO_SCRIPT_VM_NEXT();                                                                                     \
    }
// A constant's string words are its strings' indices, made the block's headers' addresses once copied (005/05 W5).
#define PYCO_SCRIPT_VM_BODY_memory_constant(format, page, result, operands, evaluation, kind, other)           \
    {                                                                                                         \
        _check<format_t::memory_constant, page_t::page, type_class_t::none>(net, pc, registers);              \
        if constexpr (PYCO_SCRIPT_ASSERTS != 0)                                                               \
        {                                                                                                     \
            _check_places<format_t::memory_constant>(context, row_opcode, pc, registers);                     \
        }                                                                                                     \
        bytecode::memory_constant_t constant = bytecode::memory_constant(context->program, pc[1]);            \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                       \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_constant_bytes(context, pc[1]), CHARGES.byte))          \
        bool counted = _counted(context, constant.record);                                                    \
        if (counted)                                                                                          \
        {                                                                                                     \
            _count_record(context, constant.record, to, _counting_t::release);                                \
        }                                                                                                     \
        _copy_constant(context->program, pc[1], to);                                                          \
        if (counted)                                                                                          \
        {                                                                                                     \
            _count_record(context, constant.record, to, _counting_t::translate);                              \
        }                                                                                                     \
        pc += _WORDS<format_t::memory_constant, page_t::page>;                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// A program constant read where the program holds it (005/06 R41, 006/05 R16): a's register its place's address, which
// every row reads as a slot's and the verifier lets none write or move from.
#define PYCO_SCRIPT_VM_BODY_constant_address(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                                \
        _check<format_t::constant_address, page_t::page, type_class_t::none>(net, pc, registers);                    \
        registers[_a(word)] = reinterpret_cast<uint64_t>(bytecode::constant_place(context->program, pc[1]));         \
        pc += _WORDS<format_t::constant_address, page_t::page>;                                                      \
        PYCO_SCRIPT_VM_NEXT();                                                                                       \
    }
#define PYCO_SCRIPT_VM_BODY_memory_zero(format, page, result, operands, evaluation, kind, other)              \
    {                                                                                                         \
        _check<format_t::memory_zero, page_t::page, type_class_t::none>(net, pc, registers);                  \
        if constexpr (PYCO_SCRIPT_ASSERTS != 0)                                                               \
        {                                                                                                     \
            _check_places<format_t::memory_zero>(context, row_opcode, pc, registers);                         \
        }                                                                                                     \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_record_bytes(context, pc[1] >> 8), CHARGES.byte))       \
        uint32_t record = pc[1] >> 8;                                                                         \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                       \
        if (_counted(context, record))                                                                        \
        {                                                                                                     \
            _count_record(context, record, to, _counting_t::release);                                         \
        }                                                                                                     \
        _zero_bytes(to, bytecode::record_layout(context->program, record).size);                              \
        pc += _WORDS<format_t::memory_zero, page_t::page>;                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// An enum's case (005/03 R9, C6), named by its payload's record: `make_case` writes the enum whole, its tag the case,
// the payload into its union and every other byte zero; `unpack_case` writes the payload whole, the enum's when its tag
// is the case and zeros when it is not. The verifier holds the two slots apart: nothing is addressed within an enum.
// An optional's `some` (005/04 R5) is `make_case` of its payload: its value at 0, its presence byte 1, the rest zero;
// the payload is moved first, since it may be read through a reference into that optional's own value (AQ122). Each
// row's handler takes its own path by its row, known where it is expanded, never by the word's code: with the code a
// constant (AQ413) the compiler kept both rows' paths in each handler, make_case's stack 12 against the table's 7
// (006-02-1-reading's figures).
#define PYCO_SCRIPT_VM_BODY_memory_case(format, page, result, operands, evaluation, kind, other)                                                       \
    {                                                                                                                                                \
        _check<format_t::memory_case, page_t::page, type_class_t::none>(net, pc, registers);                                                         \
        if constexpr (PYCO_SCRIPT_ASSERTS != 0)                                                                                                      \
        {                                                                                                                                            \
            _check_places<format_t::memory_case>(context, row_opcode, pc, registers);                                                                \
        }                                                                                                                                            \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_case_bytes(context, pc[1] >> 8), CHARGES.byte))                                                \
        uint32_t payload = pc[1] >> 8;                                                                                                               \
        uint32_t enumeration = bytecode::payload_enumeration(context->program, payload);                                                             \
        uint32_t which = bytecode::payload_case(context->program, payload);                                                                          \
        uint64_t size = bytecode::record_layout(context->program, payload).size;                                                                     \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                                                              \
        uint8_t *from = reinterpret_cast<uint8_t *>(registers[_b(word)]);                                                                            \
        bool optional = _is_optional_record(context->program, enumeration);                                                                          \
        uint32_t offset = optional ? 0 : bytecode::field_offset(context->program, enumeration, which);                                               \
        bool making = optional || row_opcode == opcode_t::make_case;                                                                       \
        _case_counts(context, making, payload, enumeration, which, offset, to, from);                                                                \
        if (optional)                                                                                                                                \
        {                                                                                                                                            \
            memmove(to, from, size);                                                                                                                 \
            memset(to + size, 0, bytecode::record_layout(context->program, enumeration).size - size);                                                \
            to[bytecode::presence_offset(context->program, enumeration)] = 1;                                                                        \
        }                                                                                                                                            \
        else if (row_opcode == opcode_t::make_case)                                                                                       \
        {                                                                                                                                            \
            memset(to, 0, bytecode::record_layout(context->program, enumeration).size);                                                              \
            memcpy(to + offset, from, size);                                                                                                         \
            memcpy(to, &which, sizeof(which));                                                                                                       \
        }                                                                                                                                            \
        else                                                                                                                                         \
        {                                                                                                                                            \
            uint32_t tag = 0;                                                                                                                        \
            memcpy(&tag, from, sizeof(tag));                                                                                                         \
            if (tag == which)                                                                                                                        \
            {                                                                                                                                        \
                memcpy(to, from + offset, size);                                                                                                     \
            }                                                                                                                                        \
            else                                                                                                                                     \
            {                                                                                                                                        \
                memset(to, 0, size);                                                                                                                 \
            }                                                                                                                                        \
        }                                                                                                                                            \
        pc += _WORDS<format_t::memory_case, page_t::page>;                                                                                           \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                       \
    }
// A case whose payload has no slot (plans/008-speed 02 S15). What a row needs of the enum's layout stands in its words,
// so no table of the program's is read on the way: the case, where the enum lies in its record, and where the payload
// or its field does in the enum. A tag that is another case's gives what `unpack_case` leaves, zeros, for a reference
// the library's own, which nothing writes, since the verifier holds such a reference to reading.
#define PYCO_SCRIPT_VM_BODY_case_load(format, page, result, operands, evaluation, kind, other)                                          \
    {                                                                                                                                   \
        _check<format_t::case_load, page_t::page, type_class_t::none>(net, pc, registers);                                              \
        const bytecode::case_load_t loads = bytecode::case_load_of(pc[1]);                                                              \
        const uint8_t *place = reinterpret_cast<const uint8_t *>(registers[_b(word)]) + loads.place;                                    \
        uint32_t tag = 0;                                                                                                               \
        memcpy(&tag, place, sizeof(tag));                                                                                               \
        registers[_a(word)] = tag == loads.which ? _load_field(place + loads.field, _c<format_t::case_load, page_t::page>(word, pc)) : 0; \
        pc += _WORDS<format_t::case_load, page_t::page>;                                                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                                          \
    }
#define PYCO_SCRIPT_VM_BODY_case_at(format, page, result, operands, evaluation, kind, other)                       \
    {                                                                                                              \
        _check<format_t::case_at, page_t::page, type_class_t::none>(net, pc, registers);                           \
        const uint8_t *place = reinterpret_cast<const uint8_t *>(registers[_b(word)]);                             \
        uint32_t tag = 0;                                                                                          \
        memcpy(&tag, place, sizeof(tag));                                                                          \
        const uint8_t *payload = tag == (pc[1] & 0xFF) ? place + _c<format_t::case_at, page_t::page>(word, pc) : _NOTHING; \
        registers[_a(word)] = reinterpret_cast<uintptr_t>(payload);                                                \
        pc += _WORDS<format_t::case_at, page_t::page>;                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                     \
    }
#define PYCO_SCRIPT_VM_BODY_case_make(format, page, result, operands, evaluation, kind, other)                              \
    {                                                                                                                       \
        _check<format_t::case_make, page_t::page, type_class_t::none>(net, pc, registers);                                  \
        const uint32_t layout = _c<format_t::case_make, page_t::page>(word, pc);                                            \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                                     \
        uint32_t size = pc[1] >> 8;                                                                                         \
        if ((layout & bytecode::CASE_MAKE_COUNTS) != 0)                                                                     \
        {                                                                                                                   \
            const uint32_t enumeration = size;                                                                              \
            size = static_cast<uint32_t>(bytecode::record_layout(context->program, enumeration).size);                      \
            PYCO_SCRIPT_VM_CHARGE(steps_of(size, CHARGES.byte))                                                             \
            _count_record(context, enumeration, to, _counting_t::release);                                                  \
        }                                                                                                                   \
        else                                                                                                                \
        {                                                                                                                   \
            PYCO_SCRIPT_VM_CHARGE(steps_of(size, CHARGES.byte))                                                             \
        }                                                                                                                   \
        memset(to, 0, size);                                                                                                \
        const uint32_t payload = (layout >> 4 & 7) * 4;                                                                     \
        const uint8_t type = static_cast<uint8_t>(layout & 0xF);                                                            \
        if (payload == 0)                                                                                                   \
        {                                                                                                                   \
            to[bytecode::scalar_size(static_cast<bytecode::type_t>(type))] = 1; /* an optional's presence, after its value */ \
        }                                                                                                                   \
        else                                                                                                                \
        {                                                                                                                   \
            const uint32_t which = pc[1] & 0xFF;                                                                            \
            memcpy(to, &which, sizeof(which));                                                                              \
        }                                                                                                                   \
        _store_field(to + payload, type, registers[_b(word)]);                                                              \
        pc += _WORDS<format_t::case_make, page_t::page>;                                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                              \
    }
// The vector rows (AQ285): run out of line from the first, `pc` past the last, or on the one that trapped, its trap in
// the context (AQ301). The trap they leave is read as this run's: none may stand before it (AQ302), as `run` clears it
// and only a trap's end writes it otherwise. A row of the first page runs them from its own handler, its dispatch its
// own (AQ194), and one of the second from `_vector_entry`, one for all.
#define PYCO_SCRIPT_VM_VECTOR_ROWS()                                                                                  \
    PYCO_SCRIPT_ASSERT(context->trap == bytecode::trap_t::none, "no trap standing when the vector rows run (AQ302)"); \
    pc = _vector_rows(context, net, registers, pc);                                                                   \
    if (context->trap != bytecode::trap_t::none) [[unlikely]]                                                         \
    {                                                                                                                 \
        goto _vector_trapped;                                                                                         \
    }                                                                                                                 \
    PYCO_SCRIPT_VM_NEXT();
// A vector's row (plans/005-data 08 R19, R23): the float arithmetic rows run in place, the routine on the operands'
// memory, by the form that knows n, which is asked once, a `vec3`'s 3 first (plans/008-speed 06 V3; any one group of
// the rows alone in `_execute` keeps the dispatch's pc in its register); every other runs out of `_execute`, with every
// vector row after it, by `_vector_rows` (AQ285, the auditor's hybrid: 11 of 488 release dispatches through a copy of
// pc, against 275 of 557 with every row inline).
#define PYCO_SCRIPT_VM_BODY_vector(format, page, result, operands, evaluation, kind, other)                    \
    {                                                                                                          \
        if constexpr (_vector_in_place(row_opcode))                                                            \
        {                                                                                                      \
            _check<format_t::vector, page_t::page, type_class_t::none>(net, pc, registers);                    \
            const uint32_t components = (pc[1] >> 8) & 0xFF; /* asked once, a `vec3`'s first */                \
            if (components == 3) [[likely]]                                                                    \
            {                                                                                                  \
                scalar = _vector_fixed<row_opcode, 3>(registers, word, pc[1]);                                 \
            }                                                                                                  \
            else if (components == 4)                                                                          \
            {                                                                                                  \
                scalar = _vector_fixed<row_opcode, 4>(registers, word, pc[1]);                                 \
            }                                                                                                  \
            else if (components == 2)                                                                          \
            {                                                                                                  \
                scalar = _vector_fixed<row_opcode, 2>(registers, word, pc[1]);                                 \
            }                                                                                                  \
            else                                                                                               \
            {                                                                                                  \
                goto _vector_entry; /* a matrix's 9 or 16, out of line, so the handler stays a leaf (AQ301) */ \
            }                                                                                                  \
            if (scalar != core::scalar_trap_t::none) [[unlikely]]                                              \
            {                                                                                                  \
                goto _operation_trapped;                                                                       \
            }                                                                                                  \
            pc += _WORDS<format_t::vector, page_t::page>;                                                      \
            PYCO_SCRIPT_VM_NEXT();                                                                             \
        }                                                                                                      \
        else if constexpr (page_t::page == page_t::primary)                                                    \
        {                                                                                                      \
            PYCO_SCRIPT_VM_VECTOR_ROWS()                                                                       \
        }                                                                                                      \
        else                                                                                                   \
        {                                                                                                      \
            goto _vector_entry;                                                                                \
        }                                                                                                      \
    }
// 21's coded rows (plans/005-data 09 R17, R8): a function of a float, which traps never, called from its own handler by
// its code (plans/008-speed 06 V9), and an integer division out of `_execute`, run by `_vector_rows` as the vector rows
// are, its trap left in `context->trap` as theirs.
#define PYCO_SCRIPT_VM_BODY_math_call(format, page, result, operands, evaluation, kind, other) \
    {                                                                                            \
        _check<format_t::format, page_t::page, type_class_t::none>(net, pc, registers);          \
        if constexpr (row_opcode == opcode_t::math_float32)                                      \
        {                                                                                        \
            registers[_a(word)] = _called_by_code(_FLOAT32_FUNCTIONS, registers, word, pc[1]);   \
        }                                                                                        \
        else                                                                                     \
        {                                                                                        \
            registers[_a(word)] = _called_by_code(_FLOAT64_FUNCTIONS, registers, word, pc[1]);   \
        }                                                                                        \
        pc += _WORDS<format_t::format, page_t::page>;                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                   \
    }
#define PYCO_SCRIPT_VM_BODY_integer_division(format, page, result, operands, evaluation, kind, other) \
    {                                                                                                   \
        goto _vector_entry;                                                                             \
    }
// A field's reference: its reference plus the offset, which the verifier holds to begin a record field (005/01 R22a).
#define PYCO_SCRIPT_VM_BODY_memory_field(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                         \
        _check<format_t::memory_field, page_t::page, type_class_t::none>(net, pc, registers);                  \
        registers[_a(word)] = registers[_b(word)] + pc[1];                                                     \
        pc += _WORDS<format_t::memory_field, page_t::page>;                                                   \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// `==` and `!=` are one format, told apart by the row.
#define PYCO_SCRIPT_VM_BODY_memory_compare(format, page, result, operands, evaluation, kind, other)                                                                                 \
    {                                                                                                                                                                             \
        _check<format_t::memory_compare, page_t::page, type_class_t::none>(net, pc, registers);                                                                                   \
        _counted_equality_t compared = _records_equal_counted(context, pc[1] >> 8, reinterpret_cast<const uint8_t *>(registers[_b(word)]),                                       \
                                                              reinterpret_cast<const uint8_t *>(registers[_c<format_t::memory_compare, page_t::page>(word, pc)]), steps);    \
        steps = compared.steps;                                                                                                                                                  \
        _equality_t found = compared.equality;                                                                                                                                   \
        if (found == _equality_t::exhausted) [[unlikely]]                                                                                                                         \
        {                                                                                                                                                                         \
            goto _budget_trapped;                                                                                                                                                 \
        }                                                                                                                                                                         \
        if (found == _equality_t::refused) [[unlikely]]                                                                                                                           \
        {                                                                                                                                                                         \
            trap = bytecode::trap_t::out_of_memory;                                                                                                                               \
            goto _trapped;                                                                                                                                                        \
        }                                                                                                                                                                         \
        registers[_a(word)] = (found == _equality_t::equal) == (row_opcode == opcode_t::equal_records) ? 1 : 0;                                                              \
        pc += _WORDS<format_t::memory_compare, page_t::page>;                                                                                                                     \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                                                    \
    }
// Strings (005/05): each reference a string's word, which the verifier holds; an operation past R1's bound, or one the
// allocator refuses, traps with `out_of_memory`, its destination as it was.
#define PYCO_SCRIPT_VM_BODY_string_pair(format, page, result, operands, evaluation, kind, other)                               \
    {                                                                                                                         \
        _check<format_t::string_pair, page_t::page, type_class_t::none>(net, pc, registers);                                  \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_append(reinterpret_cast<const uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]))), CHARGES.byte)) \
        if (!_append_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])))) [[unlikely]] \
        {                                                                                                                     \
            trap = bytecode::trap_t::out_of_memory;                                                                           \
            goto _trapped;                                                                                                    \
        }                                                                                                                     \
        pc += _WORDS<format_t::string_pair, page_t::page>;                                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_string_join(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                            \
        _check<format_t::string_join, page_t::page, type_class_t::none>(net, pc, registers);                                                     \
        uint64_t left = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                                        \
        uint64_t right = _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::string_join, page_t::page>(word, pc)]));              \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_text_join(left, right), CHARGES.byte))                                                          \
        if (!_join_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), left, right)) [[unlikely]]                                    \
        {                                                                                                                                        \
            trap = bytecode::trap_t::out_of_memory;                                                                                              \
            goto _trapped;                                                                                                                       \
        }                                                                                                                                        \
        pc += _WORDS<format_t::string_join, page_t::page>;                                                                                       \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                   \
    }
#define PYCO_SCRIPT_VM_BODY_string_compare(format, page, result, operands, evaluation, kind, other)                                               \
    {                                                                                                                                            \
        _check<format_t::string_compare, page_t::page, type_class_t::none>(net, pc, registers);                                                  \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_order(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])),                           \
                                                     _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::string_compare, page_t::page>(word, pc)]))),     \
                                       CHARGES.byte))                                                                                    \
        int32_t order = _text_order(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])),                                            \
                                    _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::string_compare, page_t::page>(word, pc)])));     \
        bytecode::string_condition_t condition = static_cast<bytecode::string_condition_t>(pc[1] >> 8);                                          \
        bool holds = condition == bytecode::string_condition_t::less ? order < 0 : condition == bytecode::string_condition_t::less_equal ? order <= 0 \
                   : condition == bytecode::string_condition_t::greater ? order > 0 : order >= 0;                                                \
        registers[_a(word)] = holds ? 1 : 0;                                                                                                     \
        pc += _WORDS<format_t::string_compare, page_t::page>;                                                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                   \
    }
#define PYCO_SCRIPT_VM_BODY_string_measure(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                             \
        _check<format_t::string_measure, page_t::page, type_class_t::none>(net, pc, registers);                   \
        if constexpr (row_opcode == opcode_t::span_length)                                                        \
        {                                                                                                         \
            registers[_a(word)] = reinterpret_cast<const bytecode::span_slot_t *>(registers[_b(word)])->length;   \
            pc += _WORDS<format_t::string_measure, page_t::page>;                                                 \
            PYCO_SCRIPT_VM_NEXT();                                                                                \
        }                                                                                                         \
        registers[_a(word)] = _text_length(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])));     \
        pc += _WORDS<format_t::string_measure, page_t::page>;                                                     \
        PYCO_SCRIPT_VM_NEXT();                                                                                    \
    }
// `byte(i)`, and a `for`'s step's code point and next offset, by the row's code (R21).
#define PYCO_SCRIPT_VM_BODY_string_at(format, page, result, operands, evaluation, kind, other)                                                     \
    {                                                                                                                                             \
        _check<format_t::string_at, page_t::page, type_class_t::none>(net, pc, registers);                                                        \
        uint64_t found = 0;                                                                                                                       \
        int32_t offset = static_cast<int32_t>(registers[_c<format_t::string_at, page_t::page>(word, pc)]);                                         \
        PYCO_SCRIPT_VM_FAR(_text_bytes(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]))), _charge_text_read(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), offset), _text_bytes(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]))) + offset) \
        trap = _text_at(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), offset, row_opcode, &found);                           \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        registers[_a(word)] = found;                                                                                                              \
        pc += _WORDS<format_t::string_at, page_t::page>;                                                                                          \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }
#define PYCO_SCRIPT_VM_BODY_string_slice(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                             \
        _check<format_t::string_slice, page_t::page, type_class_t::none>(net, pc, registers);                                                     \
        if constexpr (row_opcode == opcode_t::span_slice || row_opcode == opcode_t::span_slice_mutable)                                           \
        {                                                                                                                                         \
            trap = _slice_span(reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), registers[pc[1] & 0xFF], \
                               registers[(pc[1] >> 8) & 0xFF], (pc[1] & bytecode::SLICE_INCLUSIVE) != 0, (pc[1] & bytecode::SLICE_UNSIGNED) != 0); \
            if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                      \
            {                                                                                                                                     \
                goto _trapped;                                                                                                                    \
            }                                                                                                                                     \
            pc += _WORDS<format_t::string_slice, page_t::page>;                                                                                   \
            PYCO_SCRIPT_VM_NEXT();                                                                                                                \
        }                                                                                                                                         \
        uint32_t second = pc[1];                                                                                                                  \
        uint64_t slice_source = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                                         \
        uint64_t slice_end = 0;                                                                                                                            \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_text_slice(slice_source, registers[second & 0xFF], registers[(second >> 8) & 0xFF], second), CHARGES.byte)) \
        trap = _slice_range(registers[second & 0xFF], registers[(second >> 8) & 0xFF], (second & bytecode::SLICE_INCLUSIVE) != 0,                 \
                            (second & bytecode::SLICE_UNSIGNED) != 0, _text_length(slice_source), &slice_end)                                                 \
                   ? _slice_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), slice_source, registers[second & 0xFF], slice_end)                \
                   : bytecode::trap_t::index_out_of_bounds;                                                                                       \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        pc += _WORDS<format_t::string_slice, page_t::page>;                                                                                       \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }

// Arrays (plans/005-data 06): a scalar row names its element's type; an index's canonical bits read as a uint64 against
// the length, so a negative one is outside; each row decides its trap before it makes its array its own (R16).
#define PYCO_SCRIPT_VM_BODY_array_measure(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                            \
        _check<format_t::array_measure, page_t::page, type_class_t::none>(net, pc, registers);                  \
        registers[_a(word)] = _array_length(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])));   \
        pc += _WORDS<format_t::array_measure, page_t::page>;                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                  \
    }
#define PYCO_SCRIPT_VM_BODY_array_at(format, page, result, operands, evaluation, kind, other)                                          \
    {                                                                                                                                 \
        _check<format_t::array_at, page_t::page, type_class_t::none>(net, pc, registers);                                             \
        uint64_t held = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                              \
        uint64_t index = registers[_c<format_t::array_at, page_t::page>(word, pc)];                                                    \
        uint8_t type = static_cast<uint8_t>(pc[1]);                                                                                    \
        if (index >= _array_length(held)) [[unlikely]]                                                                                 \
        {                                                                                                                             \
            trap = bytecode::trap_t::index_out_of_bounds;                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        PYCO_SCRIPT_VM_FAR_ELEMENT(_array(held), bytecode::scalar_size(static_cast<bytecode::type_t>(type)), _element_at(_array(held)->elements, index, type)) \
        registers[_a(word)] = _load_element_of(_array(held)->elements, index, type); \
        pc += _WORDS<format_t::array_at, page_t::page>;                                                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_put(format, page, result, operands, evaluation, kind, other)                                        \
    {                                                                                                                                 \
        _check<format_t::array_put, page_t::page, type_class_t::none>(net, pc, registers);                                            \
        const uint64_t held = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                       \
        const uint64_t index = registers[_c<format_t::array_put, page_t::page>(word, pc)];                                            \
        const uint8_t type = static_cast<uint8_t>(pc[1]);                                                                             \
        if (index >= _array_length(held)) [[unlikely]]                                                                                \
        {                                                                                                                             \
            trap = bytecode::trap_t::index_out_of_bounds;                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        if (_is_own(_array(held))) [[likely]]                                                                                         \
        {                                                                                                                             \
            PYCO_SCRIPT_VM_FAR_ELEMENT(_array(held), bytecode::scalar_size(static_cast<bytecode::type_t>(type)), _element_at(_array(held)->elements, index, type))\
            _store_element_of(_array(held)->elements, index, type, registers[_a(word)]);                                              \
            pc += _WORDS<format_t::array_put, page_t::page>;                                                                          \
            PYCO_SCRIPT_VM_NEXT();                                                                                                    \
        }                                                                                                                             \
        trap = _store_shared(context, reinterpret_cast<uint8_t *>(registers[_b(word)]), index, type, registers[_a(word)]);            \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_put, page_t::page>;                                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_push(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                                 \
        _check<format_t::array_push, page_t::page, type_class_t::none>(net, pc, registers);                                           \
        const uint64_t held = _word_at(reinterpret_cast<const uint8_t *>(registers[_a(word)]));                                       \
        const uint8_t type = _c<format_t::array_push, page_t::page>(word, pc);                                                        \
        if (held != 0 && _is_own(_array(held)) && _array(held)->length < _array(held)->capacity) [[likely]]                           \
        {                                                                                                                             \
            const uint32_t length = _array(held)->length;                                                                             \
            _store_element_of(_array(held)->elements, uint64_t{length}, type, registers[_b(word)]);                                   \
            _array(held)->length = length + 1;                                                                                        \
            pc += _WORDS<format_t::array_push, page_t::page>;                                                                         \
            PYCO_SCRIPT_VM_NEXT();                                                                                                    \
        }                                                                                                                             \
        trap = _push_shared(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), type, registers[_b(word)]);                    \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_push, page_t::page>;                                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_pop(format, page, result, operands, evaluation, kind, other)                                         \
    {                                                                                                                                 \
        _check<format_t::array_pop, page_t::page, type_class_t::none>(net, pc, registers);                                            \
        uint8_t *slot = reinterpret_cast<uint8_t *>(registers[_b(word)]);                                                              \
        uint8_t type = _c<format_t::array_pop, page_t::page>(word, pc);                                                                \
        uint32_t length = _array_length(_word_at(slot));                                                                               \
        if (length == 0) [[unlikely]]                                                                                                 \
        {                                                                                                                             \
            trap = bytecode::trap_t::array_empty;                                                                                     \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_unique(context, slot, type, length), CHARGES.byte) + steps_of(_charge_unique_counted(context, slot, type, length), CHARGES.element)) \
        bytecode::array_header_t *header = _own_array<false>(context, slot, type, length);                                                       \
        if (header == nullptr) [[unlikely]]                                                                                           \
        {                                                                                                                             \
            trap = bytecode::trap_t::out_of_memory;                                                                                   \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        header->length = length - 1;                                                                                                  \
        registers[_a(word)] = _load_element_of(header->elements, uint64_t{header->length}, type); \
        pc += _WORDS<format_t::array_pop, page_t::page>;                                                                               \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_slice(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                                 \
        _check<format_t::array_slice, page_t::page, type_class_t::none>(net, pc, registers);                                          \
        uint32_t second = pc[1];                                                                                                      \
        uint64_t slice_source = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                             \
        uint64_t slice_end = 0;                                                                                                                \
        trap = _slice_range(registers[second & 0xFF], registers[(second >> 8) & 0xFF], (second & bytecode::SLICE_INCLUSIVE) != 0,     \
                            (second & bytecode::SLICE_UNSIGNED) != 0, _array_length(slice_source), &slice_end)                                    \
                   ? _slice_array(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), slice_source, registers[second & 0xFF], slice_end)  \
                   : bytecode::trap_t::index_out_of_bounds;                                                                           \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_slice, page_t::page>;                                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_record_at(format, page, result, operands, evaluation, kind, other)                                   \
    {                                                                                                                                 \
        _check<format_t::array_record_at, page_t::page, type_class_t::none>(net, pc, registers);                                      \
        trap = _load_element(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), \
                             registers[_c<format_t::array_record_at, page_t::page>(word, pc)], pc[1] >> 8);                            \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_record_at, page_t::page>;                                                                         \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_record_put(format, page, result, operands, evaluation, kind, other)                                  \
    {                                                                                                                                 \
        _check<format_t::array_record_put, page_t::page, type_class_t::none>(net, pc, registers);                                     \
        trap = _store_element(context, reinterpret_cast<uint8_t *>(registers[_b(word)]), reinterpret_cast<const uint8_t *>(registers[_a(word)]), \
                              registers[_c<format_t::array_record_put, page_t::page>(word, pc)], pc[1] >> 8);                         \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_record_put, page_t::page>;                                                                        \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
// Fixed arrays (005/06 R2, R35): the second word names the fixed array's record, whose length bounds the index, a
// scalar row's element type in its low byte; nothing is made, so no row but an index's traps.
#define PYCO_SCRIPT_VM_BODY_fixed_at(format, page, result, operands, evaluation, kind, other)                                          \
    {                                                                                                                                 \
        _check<format_t::fixed_at, page_t::page, type_class_t::none>(net, pc, registers);                                             \
        uint64_t index = registers[_c<format_t::fixed_at, page_t::page>(word, pc)];                                                    \
        uint8_t type = static_cast<uint8_t>(pc[1]);                                                                                    \
        if (index >= bytecode::fixed_shape(context->program, pc[1] >> 8).length) [[unlikely]]                                            \
        {                                                                                                                             \
            trap = bytecode::trap_t::index_out_of_bounds;                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        PYCO_SCRIPT_VM_FAR(reinterpret_cast<const uint8_t *>(registers[_b(word)]), uint64_t{bytecode::fixed_shape(context->program, pc[1] >> 8).length} * bytecode::scalar_size(static_cast<bytecode::type_t>(type)), _element_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]), index, type)) \
        registers[_a(word)] = _load_element_of(reinterpret_cast<const uint8_t *>(registers[_b(word)]), index, type); \
        pc += _WORDS<format_t::fixed_at, page_t::page>;                                                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_put(format, page, result, operands, evaluation, kind, other)                                         \
    {                                                                                                                                 \
        _check<format_t::fixed_put, page_t::page, type_class_t::none>(net, pc, registers);                                            \
        uint64_t index = registers[_c<format_t::fixed_put, page_t::page>(word, pc)];                                                   \
        uint8_t type = static_cast<uint8_t>(pc[1]);                                                                                    \
        if (index >= bytecode::fixed_shape(context->program, pc[1] >> 8).length) [[unlikely]]                                            \
        {                                                                                                                             \
            trap = bytecode::trap_t::index_out_of_bounds;                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        PYCO_SCRIPT_VM_FAR(reinterpret_cast<const uint8_t *>(registers[_b(word)]), uint64_t{bytecode::fixed_shape(context->program, pc[1] >> 8).length} * bytecode::scalar_size(static_cast<bytecode::type_t>(type)), _element_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]), index, type)) \
        _store_element_of(reinterpret_cast<uint8_t *>(registers[_b(word)]), index, type, registers[_a(word)]); \
        pc += _WORDS<format_t::fixed_put, page_t::page>;                                                                               \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_record_at(format, page, result, operands, evaluation, kind, other)                                   \
    {                                                                                                                                 \
        _check<format_t::fixed_record_at, page_t::page, type_class_t::none>(net, pc, registers);                                      \
        trap = _load_fixed(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), \
                           registers[_c<format_t::fixed_record_at, page_t::page>(word, pc)], pc[1] >> 8);                              \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::fixed_record_at, page_t::page>;                                                                         \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_element_at(format, page, result, operands, evaluation, kind, other)                                        \
    {                                                                                                                                 \
        _check<format_t::element_at, page_t::page, type_class_t::none>(net, pc, registers);                                           \
        if constexpr (row_opcode == opcode_t::span_element || row_opcode == opcode_t::span_element_mutable)                           \
        {                                                                                                                             \
            trap = _span_place(context, reinterpret_cast<const uint8_t *>(registers[_b(word)]), registers[_c<format_t::element_at, page_t::page>(word, pc)], pc[1] >> 8,     \
                               &registers[_a(word)]);                                                                                 \
            if (trap != bytecode::trap_t::none) [[unlikely]]                                                                          \
            {                                                                                                                         \
                goto _trapped;                                                                                                        \
            }                                                                                                                         \
            pc += _WORDS<format_t::element_at, page_t::page>;                                                                         \
            PYCO_SCRIPT_VM_NEXT();                                                                                                    \
        }                                                                                                                             \
        if constexpr (row_opcode == opcode_t::array_element_mutable)                                                                  \
        {                                                                                                                             \
            /* Of an array that is its own already, as it mostly is, found so here, where nothing is called. */                       \
            const uint64_t held = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                   \
            const uint64_t index = registers[_c<format_t::element_at, page_t::page>(word, pc)];                                       \
            if (index < _array_length(held) && _is_own(_array(held))) [[likely]]        \
            {                                                                                                                         \
                const uint64_t size = bytecode::record_layout(context->program, pc[1] >> 8).size;                                     \
                _refer(&_array(held)->count);                                                                                         \
                PYCO_SCRIPT_VM_FAR_ELEMENT(_array(held), size, _array(held)->elements + index * size)                                 \
                registers[_a(word)] = reinterpret_cast<uint64_t>(_array(held)->elements + index * size);                              \
                pc += _WORDS<format_t::element_at, page_t::page>;                                                                     \
                PYCO_SCRIPT_VM_NEXT();                                                                                                \
            }                                                                                                                         \
        }                                                                                                                             \
        trap = _element_place(context, row_opcode, reinterpret_cast<uint8_t *>(registers[_b(word)]), registers[_c<format_t::element_at, page_t::page>(word, pc)],     \
                              pc[1] >> 8, &registers[_a(word)]);                                                                      \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::element_at, page_t::page>;                                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
// An optional's value by reference (006/05, AQ626): its presence byte tested, then b's own address, where it stands.
#define PYCO_SCRIPT_VM_BODY_optional_at(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                                 \
        _check<format_t::optional_at, page_t::page, type_class_t::none>(net, pc, registers);                                          \
        if (reinterpret_cast<const uint8_t *>(registers[_b(word)])[bytecode::presence_offset(context->program, pc[1] >> 8)] == 0) [[unlikely]] \
        {                                                                                                                             \
            trap = bytecode::trap_t::none_unwrapped;                                                                                  \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        registers[_a(word)] = registers[_b(word)];                                                                                    \
        pc += _WORDS<format_t::optional_at, page_t::page>;                                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_record_put(format, page, result, operands, evaluation, kind, other)                                  \
    {                                                                                                                                 \
        _check<format_t::fixed_record_put, page_t::page, type_class_t::none>(net, pc, registers);                                     \
        trap = _store_fixed(context, reinterpret_cast<uint8_t *>(registers[_b(word)]), reinterpret_cast<const uint8_t *>(registers[_a(word)]), \
                            registers[_c<format_t::fixed_record_put, page_t::page>(word, pc)], pc[1] >> 8);                           \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::fixed_record_put, page_t::page>;                                                                        \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_fill(format, page, result, operands, evaluation, kind, other)                                        \
    {                                                                                                                                 \
        _check<format_t::fixed_fill, page_t::page, type_class_t::none>(net, pc, registers);                                           \
        uint8_t *filled = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                                            \
        uint8_t type = static_cast<uint8_t>(pc[1]);                                                                                    \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_fill_bytes(context, pc[1] >> 8), CHARGES.byte) + steps_of(_charge_fill_elements(context, pc[1] >> 8), CHARGES.moved_element)) \
        uint64_t size = bytecode::scalar_size(static_cast<bytecode::type_t>(type));                                             \
        uint32_t length = bytecode::fixed_shape(context->program, pc[1] >> 8).length;                                                    \
        for (uint64_t element = 0; element < length; element++)                                                                       \
        {                                                                                                                             \
            _store_field(filled + element * size, type, registers[_b(word)]);                                                          \
        }                                                                                                                             \
        pc += _WORDS<format_t::fixed_fill, page_t::page>;                                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_record_fill(format, page, result, operands, evaluation, kind, other)                                        \
    {                                                                                                                                 \
        _check<format_t::fixed_record_fill, page_t::page, type_class_t::none>(net, pc, registers);                                           \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_fill_bytes(context, pc[1] >> 8), CHARGES.byte) + steps_of(_charge_fill_elements(context, pc[1] >> 8), CHARGES.moved_element) + \
                              steps_of(_charge_fill_counted(context, pc[1] >> 8), CHARGES.element))                                     \
        _fill_fixed(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), pc[1] >> 8); \
        pc += _WORDS<format_t::fixed_record_fill, page_t::page>;                                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_whole_method(format, page, result, operands, evaluation, kind, other)                                      \
    {                                                                                                                                 \
        _check<format_t::whole_method, page_t::page, type_class_t::none>(net, pc, registers);                                         \
        trap = _whole_row(context, registers, row_opcode, word, pc[1]);                                                               \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::whole_method, page_t::page>;                                                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_fixed_slice(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                                 \
        _check<format_t::fixed_slice, page_t::page, type_class_t::none>(net, pc, registers);                                          \
        trap = _slice_fixed(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), \
                            registers[_c<format_t::fixed_slice, page_t::page>(word, pc)], registers[static_cast<uint8_t>(pc[1])], pc[1] >> 8);    \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::fixed_slice, page_t::page>;                                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_record_push(format, page, result, operands, evaluation, kind, other)                                 \
    {                                                                                                                                 \
        _check<format_t::array_record_push, page_t::page, type_class_t::none>(net, pc, registers);                                    \
        trap = _push_element(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<const uint8_t *>(registers[_b(word)]), pc[1] >> 8); \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_record_push, page_t::page>;                                                                       \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_record_pop(format, page, result, operands, evaluation, kind, other)                                  \
    {                                                                                                                                 \
        _check<format_t::array_record_pop, page_t::page, type_class_t::none>(net, pc, registers);                                     \
        trap = _pop_element(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), reinterpret_cast<uint8_t *>(registers[_b(word)]), pc[1] >> 8); \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_record_pop, page_t::page>;                                                                        \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }
#define PYCO_SCRIPT_VM_BODY_array_split(format, page, result, operands, evaluation, kind, other)                                       \
    {                                                                                                                                 \
        _check<format_t::array_split, page_t::page, type_class_t::none>(net, pc, registers);                                          \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_split(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])),                \
                                                     _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::array_split, page_t::page>(word, pc)]))),     \
                                       CHARGES.searched_byte))                                                                    \
        trap = _split_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), \
                           _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::array_split, page_t::page>(word, pc)])), pc[1] >> 8);     \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                              \
        {                                                                                                                             \
            goto _trapped;                                                                                                            \
        }                                                                                                                             \
        pc += _WORDS<format_t::array_split, page_t::page>;                                                                             \
        PYCO_SCRIPT_VM_NEXT();                                                                                                        \
    }

// 09's other methods (005/06-2c): out of line, each deciding its trap before it makes or moves anything; a budget
// spent or an interrupt met at a compared pair, or at `sort`'s charge, is the `step` row's trap.
#define PYCO_SCRIPT_VM_BODY_array_call(format, page, result, operands, evaluation, kind, other)                         \
    {                                                                                                                  \
        _check<format_t::array_call, page_t::page, type_class_t::none>(net, pc, registers);                           \
        _counted_trap_t called = _array_call_counted(context, registers, word, pc[1], steps);                  \
        trap = called.trap;                                                                                            \
        steps = called.steps;                                                                                          \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            if (trap == bytecode::trap_t::budget_exhausted)                                                            \
            {                                                                                                          \
                goto _budget_trapped;                                                                                  \
            }                                                                                                          \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::array_call, page_t::page>;                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }
// `insert`'s scalar and record rows, told apart by their operands' class, the element above `c`.
#define PYCO_SCRIPT_VM_BODY_array_insert(format, page, result, operands, evaluation, kind, other)                       \
    {                                                                                                                  \
        _check<format_t::array_insert, page_t::page, type_class_t::none>(net, pc, registers);                         \
        constexpr bool RECORD = type_class_t::operands == type_class_t::address;                                       \
        trap = _insert(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), registers[static_cast<uint8_t>(pc[1])], \
                       RECORD ? bytecode::RECORD_BASE + (pc[1] >> 8) : pc[1] >> 8, registers[_b(word)],                \
                       RECORD ? reinterpret_cast<const uint8_t *>(registers[_b(word)]) : nullptr);                    \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::array_insert, page_t::page>;                                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }
#define PYCO_SCRIPT_VM_BODY_array_reserve(format, page, result, operands, evaluation, kind, other)                      \
    {                                                                                                                  \
        _check<format_t::array_reserve, page_t::page, type_class_t::none>(net, pc, registers);                        \
        constexpr bool RECORD = type_class_t::operands == type_class_t::address;                                       \
        trap = _reserve(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), registers[_b(word)],                \
                        (pc[1] & bytecode::RESERVE_UNSIGNED) != 0, RECORD ? bytecode::RECORD_BASE + (pc[1] >> 8) : pc[1] >> 8); \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::array_reserve, page_t::page>;                                                           \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }
// A fixed array's five, one format, told apart by the row.
#define PYCO_SCRIPT_VM_BODY_fixed_method(format, page, result, operands, evaluation, kind, other)                       \
    {                                                                                                                  \
        _check<format_t::fixed_method, page_t::page, type_class_t::none>(net, pc, registers);                         \
        _counted_trap_t called = _fixed_method_counted(context, registers, row_opcode, _a(word), _b(word), static_cast<uint8_t>(pc[1]), pc[1] >> 8, steps);               \
        trap = called.trap;                                                                                            \
        steps = called.steps;                                                                                          \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            if (trap == bytecode::trap_t::budget_exhausted)                                                            \
            {                                                                                                          \
                goto _budget_trapped;                                                                                  \
            }                                                                                                          \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::fixed_method, page_t::page>;                                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }

// A map's rows (005/07): out of line, the row's code telling them apart, the map's record above the second word's low
// byte; a primary row's `c` the first word's top byte, an extended row's the second word's low byte.
#define PYCO_SCRIPT_VM_BODY_map_at(format, page, result, operands, evaluation, kind, other)                              \
    {                                                                                                                  \
        _check<format_t::map_at, page_t::page, type_class_t::none>(net, pc, registers);                               \
        _counted_trap_t called = _map_row_counted(context, registers, row_opcode, word, _c<format_t::map_at, page_t::page>(word, pc), pc[1] >> 8, steps);\
        trap = called.trap;                                                                                            \
        steps = called.steps;                                                                                          \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::map_at, page_t::page>;                                                                  \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }
#define PYCO_SCRIPT_VM_BODY_map_method(format, page, result, operands, evaluation, kind, other)                          \
    {                                                                                                                  \
        _check<format_t::map_method, page_t::page, type_class_t::none>(net, pc, registers);                           \
        _counted_trap_t called = _map_row_counted(context, registers, row_opcode, word, _c<format_t::map_method, page_t::page>(word, pc), pc[1] >> 8, steps);\
        trap = called.trap;                                                                                            \
        steps = called.steps;                                                                                          \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                               \
        {                                                                                                              \
            goto _trapped;                                                                                             \
        }                                                                                                              \
        pc += _WORDS<format_t::map_method, page_t::page>;                                                              \
        PYCO_SCRIPT_VM_NEXT();                                                                                         \
    }

#define PYCO_SCRIPT_VM_BODY_trap_message(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                             \
        _check<format_t::trap_message, page_t::page, type_class_t::none>(net, pc, registers);                                                     \
        context->message_word = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                                \
        _retain_text(context->message_word);                                                                                                      \
        context->has_message = true;                                                                                                              \
        trap = static_cast<bytecode::trap_t>(_a(word));                                                                                           \
        goto _trapped;                                                                                                                            \
    }

#define PYCO_SCRIPT_VM_BODY_string_call(format, page, result, operands, evaluation, kind, other)                                                   \
    {                                                                                                                                             \
        _check<format_t::string_call, page_t::page, type_class_t::none>(net, pc, registers);                                                      \
        PYCO_SCRIPT_VM_CHARGE(steps_of(_charge_built_in_searched(pc[1], registers, _b(word)), CHARGES.searched_byte) +                     \
                              steps_of(_charge_built_in_compared(pc[1], registers, _b(word)) + _charge_built_in_made(pc[1], registers, _b(word)),  \
                                       CHARGES.byte) +                                                                                     \
                              steps_of(_charge_built_in_scanned(pc[1], registers, _b(word)), CHARGES.scanned_byte) +                       \
                              steps_of(_charge_built_in_parts(pc[1], registers, _b(word)), CHARGES.element))                                \
        trap = _call_built_in(context, pc[1], registers, _a(word), _b(word));                                      \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        pc += _WORDS<format_t::string_call, page_t::page>;                                                                                        \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }

        // The rows that count out of line (R40, AQ237): the record compare, `array_call` and a fixed array's method
        // each call an entry declared out of line, passing the count and the budget by value and taking back its trap
        // or equality and the count reached, two words in registers; the entry counts in a local of its own through
        // the helper. So no address of anything the dispatch loop holds is taken, and the compiler has no choice to
        // make about the entry: the `step` row's count keeps its register and every row its own dispatch on every
        // preset, whatever it does with the helper (the dispatch check, tools/verification/dispatch_check.py). An
        // attribute on a helper the loop passed `counted` to by address held one preset and lost the other (AQ234).
        struct _counted_trap_t
        {
            bytecode::trap_t trap;
            uint64_t steps;
        };

        struct _counted_equality_t
        {
            _equality_t equality;
            uint64_t steps;
        };

        // A map row's entry (005/07): out of line as the others are, the step count threaded through and given back,
        // which no map row spends, so the loop's values stay where the other entries keep them (the dispatch check,
        // AQ237).
        PYCO_SCRIPT_NOINLINE static _counted_trap_t _map_row_counted(const context_t *context, uint64_t *registers, opcode_t row, uint32_t word, uint8_t c, uint32_t record, uint64_t steps)
        {
            bytecode::trap_t trap = _map_row(context, registers, row, _a(word), _b(word), c, record);
            return {.trap = trap, .steps = steps};
        }

        PYCO_SCRIPT_NOINLINE static _counted_equality_t _records_equal_counted(const context_t *context, uint32_t record, const uint8_t *left, const uint8_t *right, uint64_t steps)
        {
            uint64_t counted = steps;
            _equality_t equality = _records_equal(context, record, left, right, &counted);
            return {equality, counted};
        }

        PYCO_SCRIPT_NOINLINE static _counted_trap_t _array_call_counted(const context_t *context, uint64_t *registers, uint32_t word, uint32_t second, uint64_t steps)
        {
            uint64_t counted = steps;
            bytecode::trap_t trap = _array_call(context, registers, word, second, &counted);
            PYCO_SCRIPT_VM_ENTRY_HOLD(trap)
            return {trap, counted};
        }

        PYCO_SCRIPT_NOINLINE static _counted_trap_t _fixed_method_counted(const context_t *context, uint64_t *registers, opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t record, uint64_t steps)
        {
            uint64_t counted = steps;
            bytecode::trap_t trap = _fixed_method(context, registers, opcode, a, b, c, record, &counted);
            PYCO_SCRIPT_VM_ENTRY_HOLD(trap)
            return {trap, counted};
        }

        // The float vector rows run in `_execute` (AQ285's hybrid): their arithmetic, which never traps (R11), and what
        // a game asks of a vector beside it (plans/008-speed 06 V1).
        static constexpr bool _vector_in_place(opcode_t row)
        {
            return row == opcode_t::vector_add || row == opcode_t::vector_subtract || row == opcode_t::vector_multiply || row == opcode_t::vector_divide || row == opcode_t::vector_scale ||
                   row == opcode_t::vector_divide_scalar || row == opcode_t::vector_scalar_divide || row == opcode_t::vector_negate || row == opcode_t::vector_absolute ||
                   row == opcode_t::vector_minimum || row == opcode_t::vector_maximum || row == opcode_t::vector_dot || row == opcode_t::vector_length || row == opcode_t::vector_distance ||
                   row == opcode_t::vector_normalize || row == opcode_t::vector_cross;
        }

        // The vector rows out of `_execute` (AQ285, the user's decision of 2026-11-19): the handler of each row that
        // `_vector_in_place` does not keep enters here, which runs that row and each vector row after it, the float
        // arithmetic rows included, by the routine on the operands' memory (R19, R23), and returns at the first row
        // that is no vector's, or at a row's trap with `pc` on that row, the trap left in `context->trap` (none
        // through a run until it traps). A vector row counts no step and an int vector's trap is raised as a scalar
        // operation's, so nothing a program sees moves. With every row's routine inline, `_execute`'s allocator kept a
        // copy of pc in 275 of 557 release dispatches; any one group of them alone kept it in 9. It returns pc alone
        // (AQ301): returning the trap beside it, two values in registers, cost `_execute` a callee-saved register, and
        // the call and return handlers kept the frame record on the stack (release [sp] 6 and 4, dd85112's 4 and 1),
        // the calls kernels 20 to 40% slower. tools/verification/handler_check.py holds the handlers' figures.

        // 21's coded rows (09 R17): a scalar's formula function by its code, core::math_scalar, in the row's float
        // type; an integer division by its code and kind, core's evaluator of core::integer_division, its trap the
        // division's. The operands a code does not take are register 0, read and never used. A function of its own,
        // called from `_vector_rows`' case, as `_vector_math` is (AQ309).
        template <opcode_t R>
        PYCO_SCRIPT_NOINLINE static core::scalar_trap_t _coded_row(uint64_t *registers, uint32_t word, uint32_t second)
        {
            uint64_t b = registers[_b(word)];
            uint64_t c = registers[static_cast<uint8_t>(second)];
            if constexpr (R == opcode_t::integer_division)
            {
                core::operation_t operation = static_cast<core::operation_t>(static_cast<uint32_t>(core::operation_t::div_floor) + ((second >> 8) & 0xFF));
                core::scalar_kind_t kind = static_cast<core::scalar_kind_t>((second >> 16) & 0xFF);
                const uint64_t operands[2] = {b, c};
                uint64_t made = 0;
                core::scalar_trap_t trap = core::evaluate(operation, kind, kind, {.data = operands, .count = 2}, &made);
                if (trap == core::scalar_trap_t::none)
                {
                    registers[_a(word)] = made;
                }
                return trap;
            }
            else
            {
                core::math_function_t function = static_cast<core::math_function_t>((second >> 16) & 0xFF);
                uint64_t d = registers[static_cast<uint8_t>(second >> 8)];
                if constexpr (R == opcode_t::math_float32)
                {
                    registers[_a(word)] = core::to_bits(core::math_scalar(function, core::from_bits<float32_t>(b), core::from_bits<float32_t>(c), core::from_bits<float32_t>(d)));
                }
                else
                {
                    static_assert(R == opcode_t::math_float64, "a coded row");
                    registers[_a(word)] = core::to_bits(core::math_scalar(function, core::from_bits<float64_t>(b), core::from_bits<float64_t>(c), core::from_bits<float64_t>(d)));
                }
                return core::scalar_trap_t::none;
            }
        }

        // 21's functions of one float by their codes (plans/008-speed 06 V9), each core's `math_scalar` with the
        // function known, so a row asks nothing on its way to one: of three operands, of which a function reads its
        // own.
        template <typename T, core::math_function_t F>
        static T _function_of(T first, T second, T third)
        {
            return core::math_scalar(F, first, second, third);
        }

        template <typename T>
        struct _functions_t
        {
            using function_t = T (*)(T, T, T);
            function_t by_code[core::MATH_FUNCTION_COUNT];
        };

        template <typename T, uint32_t CODE = 0>
        static constexpr void _fill_functions(_functions_t<T> *functions)
        {
            if constexpr (CODE < core::MATH_FUNCTION_COUNT)
            {
                functions->by_code[CODE] = _function_of<T, static_cast<core::math_function_t>(CODE)>;
                _fill_functions<T, CODE + 1>(functions);
            }
        }

        template <typename T>
        static constexpr _functions_t<T> _made_functions()
        {
            _functions_t<T> made = {};
            _fill_functions<T>(&made);
            return made;
        }

        static constexpr _functions_t<float32_t> _FLOAT32_FUNCTIONS = _made_functions<float32_t>();
        static constexpr _functions_t<float64_t> _FLOAT64_FUNCTIONS = _made_functions<float64_t>();

        // The function that a row's second word names, of its operands: the verifier holds the code to the table.
        template <typename T>
        static PYCO_SCRIPT_INLINE uint64_t _called_by_code(const _functions_t<T> &functions, const uint64_t *registers, uint32_t word, uint32_t second)
        {
            PYCO_SCRIPT_ASSERT(((second >> 16) & 0xFF) < core::MATH_FUNCTION_COUNT, "a function's code");
            return core::to_bits(functions.by_code[(second >> 16) & 0xFF](core::from_bits<T>(registers[_b(word)]), core::from_bits<T>(registers[static_cast<uint8_t>(second)]), core::from_bits<T>(registers[static_cast<uint8_t>(second >> 8)])));
        }

        // One row of `_vector_rows`: false for a row that is no vector's, which ends the run; the format a template
        // argument, so another row's discarded branch names no vector routine.
        template <opcode_t R, format_t F>
        static inline bool _vector_case(const _net_t &net, uint64_t *registers, const uint32_t *pc, uint32_t word, core::scalar_trap_t *trap)
        {
            if constexpr (F == format_t::vector)
            {
                _check<format_t::vector, bytecode::_PAGES[static_cast<uint32_t>(R)], type_class_t::none>(net, pc, registers);
                *trap = _vector_row<R>(registers, word, pc[1]);
                return true;
            }
            else if constexpr (F == format_t::math_call || F == format_t::integer_division)
            {
                _check<F, bytecode::_PAGES[static_cast<uint32_t>(R)], type_class_t::none>(net, pc, registers);
                *trap = _coded_row<R>(registers, word, pc[1]);
                return true;
            }
            else
            {
                PYCO_SCRIPT_UNUSED(net);
                PYCO_SCRIPT_UNUSED(registers);
                PYCO_SCRIPT_UNUSED(pc);
                PYCO_SCRIPT_UNUSED(word);
                PYCO_SCRIPT_UNUSED(trap);
                return false;
            }
        }

#define PYCO_SCRIPT_VM_VECTOR_CASE(name, format)                                                         \
    case _case(opcode_t::name):                                                                          \
        if (!_vector_case<opcode_t::name, format_t::format>(net, registers, pc, word, &trap))            \
        {                                                                                                \
            return pc;                                                                                   \
        }                                                                                                \
        if (!first)                                                                                      \
        {                                                                                                \
            PYCO_SCRIPT_VM_COUNT(name)                                                                   \
        }                                                                                                \
        break;
        PYCO_SCRIPT_NOINLINE static const uint32_t *_vector_rows(context_t *context, const _net_t &net, uint64_t *registers, const uint32_t *pc)
        {
            // Each of their formats is two words on either page.
            static_assert(_WORDS<format_t::vector, page_t::primary> == 2 && _WORDS<format_t::vector, page_t::extended> == 2 && _WORDS<format_t::math_call, page_t::extended> == 2 && _WORDS<format_t::integer_division, page_t::extended> == 2);
            // The row its handler counted (coverage alone) is the first; each after it is counted here. At compile time
            // their steps are in the sum of the stretch they stand in.
            [[maybe_unused]] bool first = true;
            for (;; first = false)
            {
                uint32_t word = *pc;
                core::scalar_trap_t trap = core::scalar_trap_t::none;
                switch (_case_of(word))
                {
#define PYCO_SCRIPT_OPCODE(name, format, ...) PYCO_SCRIPT_VM_VECTOR_CASE(name, format)
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
                default:
                    return pc;
                }
                if (trap != core::scalar_trap_t::none) [[unlikely]]
                {
                    context->trap = bytecode::trap_of(trap);
                    return pc;
                }
                pc += _WORDS<format_t::vector, page_t::extended>;
            }
        }
#undef PYCO_SCRIPT_VM_VECTOR_CASE

        // A call through a function value's entry (006/01 R1), forced inline into `call_function`'s handler, the form
        // 01's Q1 measured and R2's bound was set on (006-01-2c: out of line it cost about 1 ns a call, calls_through
        // 1.21 of calls_1). `call`'s own handler keeps its straight line, which handler_check.py holds. Its callee is
        // the value's function: the slot `d` refers to gives it, with its captures' address. The stacks are held for
        // the callee's frame and the captures' register past the arguments; what a relocation copies covers the
        // arguments and `d`. The captures' address is written into the caller's register a + b past every hold (AQ379:
        // written before a relocating hold, which copies the arguments alone, it was lost), from the slot read before
        // it, which lives in frame memory, never moved; an inline function's last parameter reads it there, and a
        // module function never reads that register. Then its frame is entered as `call` enters one. A null `code` is a
        // refused hold, `frame` the caller's.
        struct _entered_t
        {
            frame_t *frame;
            uint64_t *registers;
            const uint32_t *code;
            uint64_t steps;
            bytecode::trap_t trap; // a refused call's, `code` then null and `frame` the caller's
            bool interrupted;      // a refused step's, an interrupt's or the budget's, which `_budget_trapped` raises
        };

        static _entered_t _enter_value(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps)
        {
            frame_t *frame = &context->frames[context->frame_count - 1];
            // The depth first, since a call not made is no step; then its step, or an interrupt, as `call` counts them.
            if (context->frame_count >= context->recursion_limit) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::stack_overflow, .interrupted = false};
            }
            PYCO_SCRIPT_VM_ROUTINE_HELD((_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            if (++steps > _step_limit(context)) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};
            }
            const bytecode::function_slot_t *slot = reinterpret_cast<const bytecode::function_slot_t *>(context->registers[frame->base + static_cast<uint8_t>(pc[1])]);
            uint32_t entered = slot->function;
            const bytecode::callee_t &callee = bytecode::callee(context->program, entered);
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(callee.counted_bytes / 8, CHARGES.frame_word), (_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            uint32_t base = frame->base + _a(word);
            uint32_t needed = callee.frame_size > _b(word) ? callee.frame_size : _b(word) + 1u;
            uint32_t value_end = frame->base + static_cast<uint8_t>(pc[1]) + 1u;
            bool held = _hold_registers(context, uint64_t(base) + needed, base + _b(word) > value_end ? base + _b(word) : value_end) && _hold_frames(context);
            frame = &context->frames[context->frame_count - 1];
            if (!held) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
            }
            context->registers[frame->base + _a(word) + _b(word)] = reinterpret_cast<uint64_t>(slot->captures);
            PYCO_SCRIPT_ASSERT(uint64_t(base) + callee.frame_size <= context->register_capacity && context->frame_count < context->frame_capacity, "the callee's frame inside the stacks held (09 R2)");
            frame_t made = {.function = entered, .base = base, .call = pc, .constants = callee.constants, .memory = nullptr, .chunk = 0, .used = 0, .counted = callee.counted_count, .told = 0};
            if (callee.memory_size != 0)
            {
                if (!_hold_memory(context, &made, callee.memory_size)) [[unlikely]]
                {
                    return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
                }
                _zero_counted(callee, made.memory);
            }
            frame = &context->frames[context->frame_count];
            *frame = made;
            _count_frame(context);
            uint64_t *registers = context->registers + base;
            _poison(registers, callee.parameter_count, callee.frame_size);
            return {.frame = frame, .registers = registers, .code = callee.code, .steps = steps, .trap = bytecode::trap_t::none, .interrupted = false};
        }

        // The calls that a `call_inlined` counts, one by one as a call each (plans/008-speed 03 T19): its level, then
        // its step, and the first without room is told, `trap_call`, which the report reads. A level so counted has no
        // record, so it asks for no memory (AQ831): the deepest is told alone, by which the row counts the next ones
        // itself.
        struct _taken_t
        {
            uint64_t steps;
            bytecode::trap_t trap; // `none` when each had room
            bool interrupted;      // a refused step's, as `_entered_t`'s
        };

        PYCO_SCRIPT_NOINLINE static _taken_t _take_inlined(context_t *context, const uint32_t *pc, uint64_t steps)
        {
            const bytecode::function_t running = bytecode::function(bytecode::program(context->program), context->frames[context->frame_count - 1].function);
            for (uint32_t call = pc[1]; call < pc[1] + _a(pc[0]); call++)
            {
                const uint32_t depth = context->frame_count + running.inlined.data[call].level;
                context->trap_call = call + 1;
                if (depth > context->recursion_limit)
                {
                    return {.steps = steps, .trap = bytecode::trap_t::stack_overflow, .interrupted = false};
                }
                PYCO_SCRIPT_VM_ROUTINE_HELD((_taken_t{.steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
                if (++steps > _step_limit(context))
                {
                    return {.steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};
                }
                _set_deep(context, depth);
            }
            return {.steps = steps, .trap = bytecode::trap_t::none, .interrupted = false};
        }

        // `call` with more to do than push a frame (plans/008-speed 03 T13): one that traps, by the depth, by its step
        // or by the room, one whose frame or registers have none yet, or the first so deep. Each is asked in the order
        // that 20 has them: the depth first, since a call not made is no step.
        static _entered_t _enter_call(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps)
        {
            frame_t *frame = &context->frames[context->frame_count - 1];
            if (context->frame_count >= context->recursion_limit)
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::stack_overflow, .interrupted = false};
            }
            PYCO_SCRIPT_VM_ROUTINE_HELD((_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            if (++steps > _step_limit(context))
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};
            }
            const bytecode::callee_t &callee = context->callees[pc[1]];
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(callee.counted_bytes / 8, CHARGES.frame_word), (_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            const uint32_t base = frame->base + _a(word);
            const bool held = _hold_registers(context, uint64_t(base) + callee.frame_size, base + _b(word)) && _hold_frames(context);
            frame = &context->frames[context->frame_count - 1];
            frame_t made = {.function = pc[1], .base = base, .call = pc, .constants = callee.constants, .memory = nullptr, .chunk = 0, .used = 0, .counted = callee.counted_count, .told = 0};
            if (!held || (callee.memory_size != 0 && !_hold_memory(context, &made, callee.memory_size)))
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
            }
            if (callee.memory_size != 0)
            {
                _zero_counted(callee, made.memory);
            }
            frame = &context->frames[context->frame_count];
            *frame = made;
            _count_frame(context);
            uint64_t *registers = context->registers + base;
            _poison(registers, callee.parameter_count, callee.frame_size);
            return {.frame = frame, .registers = registers, .code = callee.code, .steps = steps, .trap = bytecode::trap_t::none, .interrupted = false};
        }

        // A member call's entry (plans/006-abstraction 02 R1, R4, R6), out of line, Q1's q3 form: inlined into its two
        // rows' handlers (q5), it raised `_execute`'s register pressure past the dispatch check, the step row's count
        // spilled on both builds and 11 handlers past the table on release (006-02-1-reading's figures). The interface
        // slot `d` refers to gives the table, whose word is tested first, a zero slot
        // trapping `empty_interface` with no step counted, since no call is made; then the depth and the step, as
        // `call` counts them; then, for a `mutable` member, the block made its own (`_unique_interface`,
        // `out_of_memory` when refused); then the table's function for the member, the stacks held as `_enter_value`
        // holds them, and the held value's address, in the block, never moved, written into the window's first
        // register, the receiver's, past every hold.
        static _entered_t _enter_member(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps, bool writes)
        {
            frame_t *frame = &context->frames[context->frame_count - 1];
            uint8_t *slot = reinterpret_cast<uint8_t *>(context->registers[frame->base + static_cast<uint8_t>(pc[1])]);
            bytecode::interface_slot_t held = {};
            memcpy(&held, slot, sizeof(held));
            if (held.table == nullptr) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::empty_interface, .interrupted = false};
            }
            if (context->frame_count >= context->recursion_limit) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::stack_overflow, .interrupted = false};
            }
            PYCO_SCRIPT_VM_ROUTINE_HELD((_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            if (++steps > _step_limit(context)) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};
            }
            if (writes && !_held_alone(&held.block->count))
            {
                PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(_interface_block_bytes(context->program, held.block->held), CHARGES.byte), (_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
                if (!_unique_interface(context, slot)) [[unlikely]]
                {
                    return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
                }
                memcpy(&held, slot, sizeof(held));
            }
            if (writes)
            {
                _refer(&held.block->count); // `this` is a reference into it until the member returns
            }
            uint32_t entered = held.table[(pc[1] >> 8) & 0xFF];
            const bytecode::callee_t &callee = bytecode::callee(context->program, entered);
            PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(callee.counted_bytes / 8, CHARGES.frame_word), (_entered_t{.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true}))
            uint32_t base = frame->base + _a(word);
            uint32_t needed = callee.frame_size > _b(word) ? callee.frame_size : _b(word);
            uint32_t value_end = frame->base + static_cast<uint8_t>(pc[1]) + 1u;
            bool kept = _hold_registers(context, uint64_t(base) + needed, base + _b(word) > value_end ? base + _b(word) : value_end) && _hold_frames(context);
            frame = &context->frames[context->frame_count - 1];
            if (!kept) [[unlikely]]
            {
                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
            }
            context->registers[base] = reinterpret_cast<uint64_t>(reinterpret_cast<uint8_t *>(held.block) + bytecode::INTERFACE_VALUE_OFFSET);
            PYCO_SCRIPT_ASSERT(uint64_t(base) + callee.frame_size <= context->register_capacity && context->frame_count < context->frame_capacity, "the callee's frame inside the stacks held (09 R2)");
            frame_t made = {.function = entered, .base = base, .call = pc, .constants = callee.constants, .memory = nullptr, .chunk = 0, .used = 0, .counted = callee.counted_count, .told = 0};
            if (callee.memory_size != 0)
            {
                if (!_hold_memory(context, &made, callee.memory_size)) [[unlikely]]
                {
                    return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::out_of_memory, .interrupted = false};
                }
                _zero_counted(callee, made.memory);
            }
            frame = &context->frames[context->frame_count];
            *frame = made;
            _count_frame(context);
            uint64_t *registers = context->registers + base;
            _poison(registers, callee.parameter_count, callee.frame_size);
            return {.frame = frame, .registers = registers, .code = callee.code, .steps = steps, .trap = bytecode::trap_t::none, .interrupted = false};
        }

        // A call that has more to do than push a frame, whole, by its row.
        static PYCO_SCRIPT_NOINLINE _entered_t _enter_whole(context_t *context, const uint32_t *pc, uint32_t word, uint64_t steps)
        {
            const uint32_t code = word & 0xFF;
            return code == bytecode::code_of(opcode_t::call)            ? _enter_call(context, pc, word, steps)
                   : code == bytecode::code_of(opcode_t::call_function) ? _enter_value(context, pc, word, steps)
                                                                         : _enter_member(context, pc, word, steps, code == bytecode::code_of(opcode_t::member_call_mutable));
        }

        // The record of a frame, past the caller's, and the frame counted: a call that asked the mark, so there is room
        // and none stands deeper than the deepest told. Its memory, where it has any, is taken after.
        static PYCO_SCRIPT_INLINE frame_t *_push_frame(context_t *context, frame_t *frame, const uint32_t *pc, uint32_t index, const bytecode::callee_t *callee, uint32_t base)
        {
            PYCO_SCRIPT_ASSERT(uint64_t{base} + callee->frame_size <= context->register_capacity && context->frame_count < context->frame_mark && context->frame_count < context->frame_capacity && context->frame_count < context->recursion_limit, "a call that asked the mark");
            frame_t *made = frame + 1;
            made->function = index;
            made->base = base;
            made->call = pc;
            made->constants = callee->constants;
            made->memory = nullptr;
            context->frame_count++;
            return made;
        }

        // ---- the host's functions (plans/007-boundary 02) -----------------------------------------------------------
        //
        // A script's memory is safe whatever the host's function does inside its call. Its arguments are read and its
        // results given through the header's functions, which hold each to its type; what it returned is tested before
        // a script reads it, in every build; and nothing it made outlives the call but by a count a value of the
        // program's took.

        // One count of a value the call made, given back.
        static void _release_made(context_t *context, const made_t &made)
        {
            // By its own program's types and to its own allocator, whichever run stands on the context.
            const bytecode::verified_program_t *program = context->program;
            const allocator_t *run_allocator = context->run_allocator;
            context->program = made.program;
            context->run_allocator = made.allocator;
            PYCO_SCRIPT_VM_BLOCKS_OF(made.allocator)
            uint64_t word = made.word;
            switch (made.kind)
            {
            case made_kind_t::string:
                _release_text(context, word);
                break;
            case made_kind_t::array:
            case made_kind_t::elements:
                _release_array(context, reinterpret_cast<uint8_t *>(&word));
                break;
            case made_kind_t::map:
                _release_map(context, reinterpret_cast<uint8_t *>(&word));
                break;
            case made_kind_t::record:
            {
                uint8_t *bytes = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(word));
                _count_record(context, made.size, bytes, _counting_t::release);
                core::free(context->allocator, bytes, static_cast<size_t>(bytecode::record_layout(made.program, made.size).size), bytecode::PLACE_ALIGNMENT);
                break;
            }
            case made_kind_t::copy: // the host's own bytes, whose counts are the script's
                break;
            case made_kind_t::value: // its bytes are the frames'
                _count_record(context, made.size, reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(word)), _counting_t::release);
                break;
            }
            context->program = program;
            context->run_allocator = run_allocator;
            PYCO_SCRIPT_VM_BLOCKS_AGAIN
            if (made.holds)
            {
                bytecode::let_go(made.program);
            }
        }

        void release_made(context_t *context, uint32_t count)
        {
            while (context->made_count > count)
            {
                _release_made(context, context->made[--context->made_count]);
            }
        }

        // The first `count` that stand on the context given back, the rest kept in their order.
        static void _release_first(context_t *context, uint32_t count)
        {
            for (uint32_t index = 0; index < count; index++)
            {
                _release_made(context, context->made[index]);
            }
            for (uint32_t index = count; index < context->made_count && count > 0; index++)
            {
                context->made[index - count] = context->made[index];
            }
            context->made_count -= count;
        }

        // What a maker has in place of the run's while it makes (03 Q2): the program whose types the value is of, and
        // between entries the context's allocator, since the last entry's own may be gone.
        struct _making_t
        {
            const bytecode::verified_program_t *program;
            const allocator_t *run_allocator;
        };

        // Room on the context's list for one more; false when its allocator refuses.
        static bool _room_for_made(context_t *context)
        {
            if (context->made_count < context->made_capacity)
            {
                return true;
            }
            uint32_t capacity = context->made_capacity == 0 ? 16 : 2 * context->made_capacity;
            void *grown = core::reallocate(context->allocator, context->made, sizeof(made_t) * context->made_capacity, sizeof(made_t) * size_t{capacity}, alignof(made_t));
            context->made = grown != nullptr ? static_cast<made_t *>(grown) : context->made;
            context->made_capacity = grown != nullptr ? capacity : context->made_capacity;
            return grown != nullptr;
        }

        // Whether no call of the host's is in progress, nor an entry: a host at work of its own accord.
        static bool _is_between(const context_t *context)
        {
            return context->entry == nullptr && context->host_call == nullptr;
        }

        static _making_t _begin_making(context_t *context, const bytecode::verified_program_t *program)
        {
            const _making_t standing = {.program = context->program, .run_allocator = context->run_allocator};
            context->program = program;
            context->run_allocator = _is_between(context) ? context->allocator : context->run_allocator;
            return standing;
        }

        static void _end_making(context_t *context, const _making_t &standing)
        {
            context->program = standing.program;
            context->run_allocator = standing.run_allocator;
        }

        // A value made, held until the call in progress ends, or between entries the next one's; given back at once
        // when the list can't grow. One of a program that no entry here keeps alive holds it.
        static bool _hold_made(context_t *context, const _making_t &standing, uint64_t word, made_kind_t kind)
        {
            const bytecode::verified_program_t *program = kind == made_kind_t::string ? nullptr : context->program;
            const made_t made = {.word = word, .kind = kind, .holds = program != nullptr && (_is_between(context) || program != standing.program), .size = 0, .program = program, .allocator = PYCO_SCRIPT_VM_RUN_ALLOCATOR};
            if (made.holds)
            {
                bytecode::hold(made.program);
            }
            bool held = _room_for_made(context);
            if (held)
            {
                context->made[context->made_count++] = made;
            }
            else
            {
                _release_made(context, made);
            }
            return held;
        }

        // Both stacks moved, in the test mode alone, so a pointer into them kept from before is freed memory. An
        // allocator that refuses leaves them where they are.
        static void _move_stacks(context_t *context)
        {
            const frame_t &top = context->frames[context->frame_count - 1];
            uint32_t used = top.base + bytecode::callee(context->program, top.function).frame_size;
            PYCO_SCRIPT_UNUSED(_grow_registers(context, used, used));
            // At the depth's limit the frames have no more to grow by, and stay.
            PYCO_SCRIPT_UNUSED(context->frame_count >= context->recursion_limit || _grow_frames(context));
        }

        const uint64_t *arguments_of(const host_call_t *call)
        {
            return call->context->registers + call->window;
        }

        void breach(context_t *context, breach_t kind, uint32_t value)
        {
            if (context->host_call != nullptr && context->host_call->breach == breach_t::none)
            {
                context->host_call->breach = kind;
                context->host_call->breach_value = value;
            }
        }

        // Whether what a call gave back is what its signature and its forms say: each declared result given; each
        // register's bits a value of its type, which only a `bool`'s and an enum's may not be, since `give` widened
        // every other by its type (N4, plans/008-speed 04 U8); each value lent for writing one its type holds, an empty
        // optional's value zeroed as a program's is (T6, N1).
        static bool _results_hold(host_call_t *call)
        {
            const bytecode::verified_program_t *verified = call->context->program;
            const bytecode::host_callee_t &callee = *call->callee;
            const uint64_t *arguments = arguments_of(call);
            for (uint32_t index = 0; index < callee.declared_count; index++)
            {
                const bytecode::host_place_t &place = callee.places[callee.parameter_count + index];
                bool given = (call->given[index / 64] >> (index % 64) & 1) != 0;
                if (!given || (place.record == bytecode::NO_RECORD && place.checked && !bytecode::scalar_holds(verified, place.form, call->results[place.at])))
                {
                    breach(call->context, given ? breach_t::wrong_result : breach_t::missing_result, index);
                    return false;
                }
            }
            for (uint32_t parameter = 0; parameter < callee.parameter_count && (callee.walked || callee.result_count > callee.scalar_count); parameter++)
            {
                const bytecode::host_place_t &place = callee.places[parameter];
                bool held = !place.writes || !place.checked ||
                            (place.record == bytecode::NO_RECORD ? bytecode::scalar_holds(verified, place.form, call->results[place.back]) : bytecode::settle_value(verified, place.form, reinterpret_cast<uint8_t *>(arguments[place.at])));
                if (!held)
                {
                    breach(call->context, breach_t::wrong_value, parameter);
                    return false;
                }
            }
            return true;
        }

        // The call of a host's function that the row at `pc` of the innermost frame makes, out of line (B3): `none`,
        // its results in the window, or the end it gives the entry. A constant's run has no host, and none of its
        // program's functions is given (B8): there a call ends the run.
        PYCO_SCRIPT_NOINLINE bytecode::trap_t call_host(context_t *context, const uint32_t *pc)
        {
            const bytecode::host_callee_t &callee = bytecode::host_callee(context->program, pc[1]);
            if (callee.called == nullptr) [[unlikely]]
            {
                return bytecode::trap_t::no_host;
            }
            uint32_t base = context->frames[context->frame_count - 1].base + _a(pc[0]);
            if (context->relocate_at_every_call) [[unlikely]]
            {
                _move_stacks(context);
            }
            host_call_t call; // its results are left as they lie, each written before it is read
            call.context = context;
            call.callee = &callee;
            call.program = context->program;
            call.outer = context->host_call;
            call.number = 0;
            if (callee.takes_function) [[unlikely]]
            {
                // Never one whose low half is 0, which a handle has for a function that was found.
                context->given_calls += static_cast<uint32_t>(context->given_calls + 1) == 0 ? 2u : 1u;
                call.number = context->given_calls;
            }
            call.window = base;
            call.function = pc[1];
            call.made = context->made_count;
            call.raised = 0;
            call.breach = breach_t::none;
            call.breach_value = 0;
            call.given[0] = 0;
            for (uint32_t word = 1; word < (callee.declared_count + 63) / 64; word++)
            {
                call.given[word] = 0;
            }
            for (uint32_t parameter = 0; parameter < callee.parameter_count && callee.result_count > callee.scalar_count; parameter++)
            {
                const bytecode::host_place_t &place = callee.places[parameter];
                if (place.writes && place.record == bytecode::NO_RECORD)
                {
                    call.results[place.back] = context->registers[base + place.at];
                }
            }
            host_call_t *outer = context->host_call;
            const uint32_t *outer_at = context->host_call_at;
            context->host_call = &call;
            context->host_call_at = pc;
            PYCO_SCRIPT_VM_HOST_CALLED
            callee.called(&call, callee.function_data);
            PYCO_SCRIPT_VM_HOST_RETURNED
            if (callee.nests) [[unlikely]]
            {
                // What an entry it started left to be read is this function's alone: the outer's report is empty again
                // (03 B4, B5).
                forget_report(context);
            }
            if (core::enter_float_environment()._changed) [[unlikely]] // which gives Pyco Script's back
            {
                breach(context, breach_t::float_environment, 0);
            }
            bytecode::trap_t ended = bytecode::trap_t::none;
            if (call.breach == breach_t::none && call.raised == RAISED_OUT_OF_MEMORY)
            {
                ended = bytecode::trap_t::out_of_memory;
            }
            else if (call.breach == breach_t::none && call.raised != 0)
            {
                bool named = false;
                for (uint32_t trap = 0; trap < callee.traps.count; trap++)
                {
                    named = named || callee.traps.data[trap] == call.raised - 1;
                }
                if (named)
                {
                    context->host_trap = call.raised - 1;
                    ended = bytecode::trap_t::host_trap;
                }
                else
                {
                    breach(context, breach_t::unnamed_trap, 0);
                }
            }
            const bool settled = callee.settled && call.given[0] == callee.all;
            if (call.breach != breach_t::none || (ended == bytecode::trap_t::none && !settled && !_results_hold(&call))) [[unlikely]]
            {
                context->breach = call.breach;
                context->breach_function = call.function;
                context->breach_value = call.breach_value;
                ended = bytecode::trap_t::host_breach;
            }
            for (uint32_t slot = 0; slot < callee.result_count && ended == bytecode::trap_t::none; slot++)
            {
                context->registers[base + slot] = call.results[slot];
            }
            release_made(context, call.made);
            context->host_call = outer;
            context->host_call_at = outer_at;
            return ended;
        }

        // The run of the entry frame the context's first record holds, its registers set, to its return or a trap.
        PYCO_SCRIPT_VM_EXECUTE_ALIGNED static ran_t _execute(context_t *context, const bytecode::program_t *program, uint64_t *results)
        {
#if !PYCO_SCRIPT_VM_SWITCH_DISPATCH
            // Each page's handlers by code: its rows in the table's order (R3's codes, bytecode::code_of).
            static const void *const _PRIMARY[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, ...) PYCO_SCRIPT_VM_ENTRY_##page(name)
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
            };
            static const void *const _EXTENDED[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, ...) PYCO_SCRIPT_VM_EXTENDED_ENTRY_##page(name)
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
            };
            static_assert(PYCO_SCRIPT_COUNT_OF(_PRIMARY) == _rows(page_t::primary) && PYCO_SCRIPT_COUNT_OF(_EXTENDED) == _rows(page_t::extended), "a handler for each row of each page");
#endif
            frame_t *frame = &context->frames[context->frame_count - 1];
            const uint32_t *pc = context->callees[frame->function].code;
            uint64_t *registers = context->registers + frame->base;
            const uint64_t *constants = frame->constants;
            // The run's step count, which every `step` row bumps, held in a register across the dispatch: no body takes
            // its address. One that charges steps out of line passes a copy and takes the count back, so the count
            // never lives in the frame (AQ194: three bodies given `&steps` at 06-2c made every step a load and a store,
            // and the loop kernels 21 to 49% slower).
            uint64_t steps = context->steps;
            PYCO_SCRIPT_VM_STRETCHES
            PYCO_SCRIPT_VM_ARRIVED
            uint32_t word = 0;
            core::scalar_trap_t scalar = core::scalar_trap_t::none;
            bytecode::trap_t trap = bytecode::trap_t::none;
            _net_t net = {};
            _watch(&net, program, frame->function);
#if PYCO_SCRIPT_VM_SWITCH_DISPATCH
            uint32_t code = 0;
        _dispatch:
            word = *pc;
            code = word & 0xFF;
        _redispatch:
            switch (code)
            {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) \
    PYCO_SCRIPT_VM_HANDLER(name) PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_VM_ROW(name, format, page, result, operands, evaluation, kind, other)
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
            default:
                // A code no row of its page has, which R1's 2 rules out for both dispatches (R12): asserted, as
                // computed goto asserts it before its jump, and in release unreachable, which drops the switch's range
                // check as computed goto reads its table by the code unchecked.
                PYCO_SCRIPT_ASSERT(false, "a code of a row of its page (08 R1's 2)");
                PYCO_SCRIPT_UNREACHABLE();
            }
#else
            PYCO_SCRIPT_VM_NEXT();
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) \
    PYCO_SCRIPT_VM_HANDLER(name) PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_VM_ROW(name, format, page, result, operands, evaluation, kind, other)
#include "../bytecode/opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
#endif

        // A jump table's entry for `a`, or its default (bytecode::table_t). It relies on R1's 6, the table is the
        // function's, and 4, each entry and the default an instruction's first word in it.
        _jump_table:
        {
            _check<format_t::switch_table, page_t::primary, type_class_t::integer>(net, pc, registers);
            bytecode::table_t table = bytecode::table(program, frame->function, pc[1]);
            uint64_t index = registers[_a(word)] - table.low;
            int32_t offset = index < table.count ? table.offsets[index] : table.default_offset;
            pc = _target(pc, _WORDS<format_t::switch_table, page_t::primary>, static_cast<uint32_t>(offset));
            PYCO_SCRIPT_VM_ARRIVED
            PYCO_SCRIPT_VM_NEXT();
        }

        // A call (plans/008-speed 03 T13): its step, the room for the callee's registers from its window, and the mark
        // that stands for the depth, the records' room and the deepest. Where one of them says no, or the frame is the
        // first so deep and takes memory, `_enter_call` does it whole, in 20's order. Its arguments are already the
        // callee's first registers (07 R2), and the rest of its frame is not zeroed (R3). It relies on R1's 5, the
        // window and counts inside the frame, and 8, the callee and its counts its signature's.
        _call:
        {
            _check<format_t::call, page_t::primary, type_class_t::none>(net, pc, registers);
            const uint32_t count = context->frame_count;
#if PYCO_SCRIPT_VM_CHARGING
            if (count >= context->recursion_limit) [[unlikely]] // before the work: a call not made is none
            {
                goto _call_whole;
            }
            PYCO_SCRIPT_VM_HELD
#endif
            const bytecode::callee_t *callee = &context->callees[pc[1]];
            PYCO_SCRIPT_ASSERT(callee == &bytecode::callee(context->program, pc[1]), "the running program's callees");
            uint32_t base = frame->base + _a(word);
            if (steps >= _step_limit(context) || base + callee->frame_size > context->register_capacity) [[unlikely]]
            {
                goto _call_whole;
            }
            if (count >= context->frame_mark) [[unlikely]]
            {
                if (count >= context->recursion_limit || count >= context->frame_capacity || context->relocate_at_every_call || callee->memory_size != 0)
                {
                    goto _call_whole;
                }
                _set_deep(context, count + 1);
            }
            steps++;
            PYCO_SCRIPT_VM_CHARGE(steps_of(callee->counted_bytes / 8, CHARGES.frame_word))
            PYCO_SCRIPT_ASSERT(uint64_t(base) + callee->frame_size <= context->register_capacity && count < context->frame_capacity, "the callee's frame inside the stacks held (09 R2)");
            PYCO_SCRIPT_ASSERT(count < context->recursion_limit, "a frame no deeper than the depth allowed");
            // A function of no frame memory, so of no counted slot, takes none and its return gives none back: its
            // record's `chunk`, `used` and `counted` are never read, so a call pays what M3's did (AQ137).
            // The record is written where it will stand, and counted last, so a refusal leaves the caller's the last.
            frame_t *made = frame + 1;
            PYCO_SCRIPT_ASSERT(made == &context->frames[count], "the running frame the last");
            made->function = pc[1];
            made->base = base;
            made->call = pc;
            made->constants = callee->constants;
            made->memory = nullptr;
            PYCO_SCRIPT_ASSERT(callee->memory_size != 0 || callee->counted_count == 0, "a counted slot is frame memory's (R19)");
            if (callee->memory_size != 0) [[unlikely]]
            {
                made->counted = callee->counted_count;
                if (!_take_memory(context, made, callee->memory_size)) [[unlikely]]
                {
                    if (!_new_memory(context, made, callee->memory_size)) [[unlikely]]
                    {
                        trap = bytecode::trap_t::out_of_memory;
                        goto _trapped;
                    }
                    made = &context->frames[context->frame_count]; // read again: no value of the handler's lives over a call
                    callee = &context->callees[pc[1]];
                    base = made->base;
                }
                _zero_counted(*callee, made->memory);
            }
            frame = made;
            context->frame_count++;
            registers += _a(word); // the stack hasn't moved
            _poison(registers, callee->parameter_count, callee->frame_size);
            _watch(&net, program, pc[1]);
            constants = callee->constants;
            pc = callee->code;
            PYCO_SCRIPT_VM_ARRIVED
            PYCO_SCRIPT_VM_NEXT();
        }

        // Any of the four calls whole, by its row (`_enter_whole`): the callee's frame, registers and first
        // instruction, or the caller's frame and a trap, and the step count either way.
        _call_whole:
        {
            _entered_t made = _enter_whole(context, pc, word, steps);
            steps = made.steps;
            frame = made.frame;
            if (made.code == nullptr) [[unlikely]]
            {
                if (made.interrupted)
                {
                    goto _budget_trapped;
                }
                trap = made.trap;
                goto _trapped;
            }
            registers = made.registers;
            _watch(&net, program, frame->function);
            pc = made.code;
            PYCO_SCRIPT_VM_ARRIVED
            constants = frame->constants;
            PYCO_SCRIPT_VM_NEXT();
        }

        // Calls whose functions' rows stand in their place (plans/008-speed 03 T19), each a level and a step as
        // `call`'s is: all at once where the last of the steps has room and a level so deep has stood in this entry
        // already, else one by one, out of line. The charging VM asks them one by one, since each is where its work may
        // end.
        _call_inlined:
        {
            _check<format_t::inlined, page_t::primary, type_class_t::none>(net, pc, registers);
#if PYCO_SCRIPT_VM_CHARGING
            goto _inlined_whole;
#endif
            const uint64_t asked = steps + _a(word);
            if (asked > _step_limit(context) || context->frame_count + _b(word) > context->deepest) [[unlikely]]
            {
                goto _inlined_whole;
            }
            steps = asked;
            pc += _WORDS<format_t::inlined, page_t::primary>;
            PYCO_SCRIPT_VM_NEXT();
        }

        // `call_inlined` where a call that it counts may trap, or be the deepest so far.
        _inlined_whole:
        {
            const _taken_t taken = _take_inlined(context, pc, steps);
            steps = taken.steps;
            frame = &context->frames[context->frame_count - 1];
            if (taken.trap != bytecode::trap_t::none) [[unlikely]]
            {
                if (taken.interrupted)
                {
                    goto _budget_trapped;
                }
                trap = taken.trap;
                goto _trapped;
            }
            pc += _WORDS<format_t::inlined, page_t::primary>;
            PYCO_SCRIPT_VM_NEXT();
        }

        static_assert(_WORDS<format_t::call_function, page_t::primary> == _WORDS<format_t::call, page_t::primary> && _WORDS<format_t::member_call, page_t::primary> == _WORDS<format_t::call, page_t::primary>,
                      "a return resumes two words past any call (006/01 R1, 006/02 R6)");

        // A call through a function value (006/01 R1), and a member call that writes nothing (006/02 R6), by the same
        // three questions as `call`: the callee is the slot's or the table's, and the captures' address or the held
        // value's goes into the window. The first so deep is made whole, as is a member that writes, whose block is
        // made its own first, and an empty interface's, which traps before any of the three.
        _call_function:
        {
            _check<format_t::call_function, page_t::primary, type_class_t::none>(net, pc, registers);
            const uint32_t count = context->frame_count;
#if PYCO_SCRIPT_VM_CHARGING
            if (count >= context->recursion_limit) [[unlikely]]
            {
                goto _call_whole;
            }
            PYCO_SCRIPT_VM_HELD
#endif
            const bytecode::function_slot_t *slot = reinterpret_cast<const bytecode::function_slot_t *>(registers[pc[1] & 0xFF]);
            const uint32_t index = slot->function;
            const bytecode::callee_t *callee = &context->callees[index];
            const uint32_t base = frame->base + _a(word);
            const uint32_t past = _b(word) + 1u; // the arguments and the captures' address
            if (steps >= _step_limit(context) || count >= context->frame_mark || base + (callee->frame_size > past ? callee->frame_size : past) > context->register_capacity) [[unlikely]]
            {
                goto _call_whole;
            }
            steps++;
            PYCO_SCRIPT_VM_CHARGE(steps_of(callee->counted_bytes / 8, CHARGES.frame_word))
            registers += _a(word);
            registers[_b(word)] = reinterpret_cast<uint64_t>(slot->captures);
            frame = _push_frame(context, frame, pc, index, callee, base);
            _poison(registers, callee->parameter_count, callee->frame_size);
            _watch(&net, program, index);
            constants = callee->constants;
            if (callee->memory_size != 0) [[unlikely]]
            {
                goto _frame_memory;
            }
            pc = callee->code;
            PYCO_SCRIPT_VM_ARRIVED
            PYCO_SCRIPT_VM_NEXT();
        }

        _member_call:
        {
            _check<format_t::member_call, page_t::primary, type_class_t::none>(net, pc, registers);
            const bytecode::interface_slot_t *slot = reinterpret_cast<const bytecode::interface_slot_t *>(registers[pc[1] & 0xFF]);
            const uint32_t count = context->frame_count;
            if (slot->table == nullptr) [[unlikely]]
            {
                goto _call_whole;
            }
#if PYCO_SCRIPT_VM_CHARGING
            if (count >= context->recursion_limit) [[unlikely]]
            {
                goto _call_whole;
            }
            PYCO_SCRIPT_VM_HELD
#endif
            const uint32_t index = slot->table[(pc[1] >> 8) & 0xFF];
            const bytecode::callee_t *callee = &context->callees[index];
            const uint32_t base = frame->base + _a(word);
            if (steps >= _step_limit(context) || count >= context->frame_mark || base + (callee->frame_size > _b(word) ? callee->frame_size : _b(word)) > context->register_capacity) [[unlikely]]
            {
                goto _call_whole;
            }
            steps++;
            PYCO_SCRIPT_VM_CHARGE(steps_of(callee->counted_bytes / 8, CHARGES.frame_word))
            registers += _a(word);
            registers[0] = reinterpret_cast<uint64_t>(reinterpret_cast<uint8_t *>(slot->block) + bytecode::INTERFACE_VALUE_OFFSET);
            frame = _push_frame(context, frame, pc, index, callee, base);
            _poison(registers, callee->parameter_count, callee->frame_size);
            _watch(&net, program, index);
            constants = callee->constants;
            if (callee->memory_size != 0) [[unlikely]]
            {
                goto _frame_memory;
            }
            pc = callee->code;
            PYCO_SCRIPT_VM_ARRIVED
            PYCO_SCRIPT_VM_NEXT();
        }

        // The memory of a frame that a call through a value or a member pushed, its counted slots zero, as `call` takes
        // its own. Refused, the call isn't made, and the trap stands in its caller.
        _frame_memory:
        {
            const bytecode::callee_t *callee = &context->callees[frame->function];
            frame->counted = callee->counted_count;
            if (!_take_memory(context, frame, callee->memory_size)) [[unlikely]]
            {
                if (!_new_memory(context, frame, callee->memory_size)) [[unlikely]]
                {
                    context->frame_count--;
                    frame--;
                    trap = bytecode::trap_t::out_of_memory;
                    goto _trapped;
                }
                callee = &context->callees[frame->function]; // read again: no value of the handler's lives over a call
            }
            _zero_counted(*callee, frame->memory);
            pc = callee->code;
            PYCO_SCRIPT_VM_ARRIVED
            PYCO_SCRIPT_VM_NEXT();
        }

        _member_call_mutable:
        {
            _check<format_t::member_call, page_t::primary, type_class_t::none>(net, pc, registers);
            goto _call_whole;
        }

        // A call of a host's function (plans/007-boundary 02 B2): out of line, no step and no level its own (T4). The
        // registers are found again after it, since what the host does may move the stack; and the count is handed
        // over and taken back, a copy each way (AQ194), since an entry it starts may count in it (03 T8).
        _host_call:
        {
            _check<format_t::host_call, page_t::primary, type_class_t::none>(net, pc, registers);
            context->steps = steps;
            bytecode::trap_t ended = call_host(context, pc);
            steps = context->steps;
            frame = &context->frames[context->frame_count - 1];
            registers = context->registers + frame->base;
            if (ended != bytecode::trap_t::none) [[unlikely]]
            {
                trap = ended;
                goto _trapped;
            }
            pc += _WORDS<format_t::host_call, page_t::primary>;
            PYCO_SCRIPT_VM_NEXT();
        }

        // A return: its values go to its window's start, in order, which is at or before them, so the caller finds its
        // call's results there; the entry's go to the host's `results`. It relies on R1's 5 and 8: its values inside
        // the frame, as many as its function's results.
        _return:
        {
            _check<format_t::return_values, page_t::primary, type_class_t::none>(net, pc, registers);
        _return_whole:
            PYCO_SCRIPT_VM_END_HELD
            uint32_t first = _a(word);
            uint32_t count = _b(word);
            // A frame of no memory took none, and every call it made gave back what that call took, so the memory
            // stack stands as it did at its call (AQ137).
            if (frame->memory != nullptr) [[unlikely]]
            {
                if (frame->counted != 0)
                {
                    _release_counted(context, bytecode::callee(context->program, frame->function), frame->memory);
                }
                _release_memory(context, frame);
            }
            if (frame->call == nullptr) // the entry's, whichever stands below it (03 B2)
            {
                uint64_t *given = results != nullptr ? results : registers; // where they stand, for `enter` to read
                for (uint32_t slot = 0; slot < count; slot++)
                {
                    given[slot] = registers[first + slot];
                }
                context->steps = steps;
                if (context->entry->batch != nullptr) [[unlikely]]
                {
                    const uint32_t *next = context->entry->batch->next(context); // the frame stays, for as long as there is one
                    if (next != nullptr)
                    {
                        steps = context->steps;
                        pc = next;
                        PYCO_SCRIPT_VM_ARRIVED
                        _watch(&net, program, frame->function);
                        PYCO_SCRIPT_VM_NEXT();
                    }
                    context->frame_count--;
                    return context->batch_ended;
                }
                context->frame_count--;
                return ran_t::returned;
            }
            for (uint32_t slot = 0; slot < count; slot++)
            {
                registers[slot] = registers[first + slot];
            }
            // The call is two words (bytecode::_fields), and its caller goes on after it.
            pc = frame->call + _WORDS<format_t::call, page_t::primary>;
            PYCO_SCRIPT_VM_ARRIVED
            context->frame_count--;
            frame--; // its caller's record stands before its own
            PYCO_SCRIPT_ASSERT(frame == &context->frames[context->frame_count - 1], "the running frame the last");
            registers = context->registers + frame->base;
            constants = frame->constants;
            _watch(&net, program, frame->function);
            PYCO_SCRIPT_VM_NEXT();
        }

        // A return of one scalar, and of none, as most functions return (plans/008-speed 03 T13): to a caller of the
        // script's, from a frame that took no memory. Any other goes the whole way, its b read as `return_values`' is.
        _return_value:
        {
            _check<format_t::return_values, page_t::primary, type_class_t::none>(net, pc, registers);
            if (frame->memory != nullptr || frame->call == nullptr) [[unlikely]]
            {
                goto _return_whole;
            }
            registers[0] = registers[_a(word)];
            pc = frame->call + _WORDS<format_t::call, page_t::primary>;
            PYCO_SCRIPT_VM_ARRIVED
            context->frame_count--;
            frame--;
            registers = context->registers + frame->base;
            constants = frame->constants;
            _watch(&net, program, frame->function);
            PYCO_SCRIPT_VM_NEXT();
        }

        _return_none:
        {
            _check<format_t::return_values, page_t::primary, type_class_t::none>(net, pc, registers);
            if (frame->memory != nullptr || frame->call == nullptr) [[unlikely]]
            {
                goto _return_whole;
            }
            pc = frame->call + _WORDS<format_t::call, page_t::primary>;
            PYCO_SCRIPT_VM_ARRIVED
            context->frame_count--;
            frame--;
            registers = context->registers + frame->base;
            constants = frame->constants;
            _watch(&net, program, frame->function);
            PYCO_SCRIPT_VM_NEXT();
        }

        // A trap instruction raises its trap, which is its row's (R1's 10).
        _trap_instruction:
        {
            _check<format_t::trap, page_t::primary, type_class_t::none>(net, pc, registers);
            trap = static_cast<bytecode::trap_t>(_a(word));
            PYCO_SCRIPT_ASSERT((bytecode::opcode_info(opcode_t::trap).traps & bytecode::trap_bit(trap)) != 0, "a trap of the trap row's (08 R1's 10)");
            goto _trapped;
        }

        // The second page's vector rows, and a matrix's 9 or 16 numbers.
        _vector_entry:
        {
            PYCO_SCRIPT_VM_VECTOR_ROWS()
        }

        _vector_trapped:
            trap = context->trap;
            goto _trapped;

        _operation_trapped:
            trap = bytecode::trap_of(scalar);
            goto _trapped;

        // A writable span's make that could not make its array its own (R5). A label of its own, so the handler writes
        // no `trap`: the shared edge kept a copy of pc in 245 of 465 release dispatches (AQ272, plans/005-data 08 R20),
        // which the dispatch check now bounds.
        _out_of_memory_trapped:
            trap = bytecode::trap_t::out_of_memory;
            goto _trapped;

        // A step or a call past the budget, or interrupted, which the entry's end takes back (R9).
        _budget_trapped:
            _meet_interrupt(context);
            trap = bytecode::trap_t::budget_exhausted;
            goto _trapped;

        // The trapping instruction at `pc` of the frame at `frame`, which the records keep standing (R5). With debug
        // info its range is found (R1's 12).
        _trapped:
        {
            bytecode::function_t trapping = bytecode::function(program, frame->function);
            uint32_t offset = static_cast<uint32_t>(pc - trapping.code.data);
            context->trap = trap;
            context->trap_function = frame->function;
            context->trap_offset = offset;
            context->trap_call = (pc[0] & 0xFF) == bytecode::code_of(opcode_t::call_inlined) ? context->trap_call : 0;
            context->trap_range = {};
            bool found = bytecode::debug_range(program, frame->function, offset, &context->trap_range);
            PYCO_SCRIPT_VM_UNPLACED(found, pc)
            PYCO_SCRIPT_ASSERT(found || !bytecode::has_debug(program), "a trapping instruction's range (08 R1's 12)");
            context->steps = steps;
            // Every frame's strings released, the entry's own alone (03 B3), the records kept for the host to read
            // (005/05 R11), then the message copied out (R28).
            for (uint32_t standing = context->entry->first_frame; standing < context->frame_count; standing++)
            {
                const frame_t &held = context->frames[standing];
                if (held.memory != nullptr && held.counted != 0) // which a frame of no memory never writes
                {
                    _release_counted(context, bytecode::callee(context->program, held.function), held.memory);
                }
            }
            _take_message(context);
            return ran_t::trapped;
        }
        }

#undef PYCO_SCRIPT_VM_HANDLER
#undef PYCO_SCRIPT_VM_COUNT
#undef PYCO_SCRIPT_VM_NEXT
#undef PYCO_SCRIPT_VM_EXTENDED
#undef PYCO_SCRIPT_VM_VALUE
#undef PYCO_SCRIPT_VM_BRANCH
#if !PYCO_SCRIPT_VM_SWITCH_DISPATCH
#undef PYCO_SCRIPT_VM_ENTRY_primary
#undef PYCO_SCRIPT_VM_ENTRY_extended
#undef PYCO_SCRIPT_VM_EXTENDED_ENTRY_primary
#undef PYCO_SCRIPT_VM_EXTENDED_ENTRY_extended
#endif

        // ---- the context --------------------------------------------------------------------------------------------

        // A recursion limit as a context holds it: 0 its default, and none past the most its registers are counted for.
        static uint32_t _limit(uint32_t recursion_limit)
        {
            uint32_t limit = recursion_limit == 0 ? VM_RECURSION_LIMIT : recursion_limit;
            return limit > RECURSION_LIMIT_MAXIMUM ? RECURSION_LIMIT_MAXIMUM : limit;
        }

        bool create(const options_t &options, context_t *context)
        {
            uint32_t limit = _limit(options.recursion_limit);
            uint32_t bound = _register_bound(limit);
            uint32_t capacity = options.register_capacity == 0 ? VM_REGISTER_CAPACITY : options.register_capacity;
            capacity = capacity > bound ? bound : capacity;
            uint32_t frames = (capacity + bytecode::FRAME_REGISTERS_MAXIMUM - 1) / bytecode::FRAME_REGISTERS_MAXIMUM;
            frames = frames > limit ? limit : frames;
            *context = {.allocator = options.allocator,
                        .run_allocator = options.allocator,
                        .recursion_limit = limit,
                        .step_budget = options.step_budget,
                        .relocate_at_every_call = options.relocate_at_every_call,
                        .map_seed = options.map_seed,
                        .registers = nullptr,
                        .register_capacity = capacity,
                        .frames = nullptr,
                        .frame_capacity = frames,
                        .frame_count = 0,
                        .chunks = nullptr,
                        .chunk_capacity = 0,
                        .chunk_count = 0,
                        .chunk = 0,
                        .used = 0,
                        ._step_limit = options.step_budget == 0 ? UINT64_MAX : options.step_budget,
                        .program = nullptr,
                        .trap = bytecode::trap_t::none,
                        .trap_function = 0,
                        .trap_offset = 0,
                        .trap_range = {},
                        .trap_at_entry = false,
                        .trap_call = 0,
                        .steps = 0,
                        .deepest = 0}; // and `frame_mark` so 0, until an entry stands
            context->memory_chunk_size = options.memory_chunk_size == 0 ? VM_MEMORY_CHUNK_SIZE : options.memory_chunk_size;
            context->first_register_capacity = capacity;
            context->first_frame_capacity = frames;
            context->registers = static_cast<uint64_t *>(core::allocate(options.allocator, size_t(capacity) * sizeof(uint64_t), alignof(uint64_t)));
            context->frames = context->registers == nullptr ? nullptr : static_cast<frame_t *>(core::allocate(options.allocator, size_t(frames) * sizeof(frame_t), alignof(frame_t)));
            if (context->frames == nullptr)
            {
                destroy(context);
                return false;
            }
            if (options.first_chunk)
            {
                // The frames' memory's first chunk, part of the first state (AQ476).
                context->chunks = static_cast<memory_chunk_t *>(core::allocate(options.allocator, sizeof(memory_chunk_t) * 4, alignof(memory_chunk_t)));
                if (context->chunks == nullptr)
                {
                    destroy(context);
                    return false;
                }
                context->chunk_capacity = 4;
                for (uint32_t index = 0; index < 4; index++)
                {
                    context->chunks[index] = {};
                }
                uint8_t *bytes = static_cast<uint8_t *>(core::allocate(options.allocator, context->memory_chunk_size, bytecode::PLACE_ALIGNMENT));
                if (bytes == nullptr)
                {
                    destroy(context);
                    return false;
                }
                context->chunks[0] = {.bytes = bytes, .size = context->memory_chunk_size}; // open until `run` closes it
                context->chunk_count = 1;
                context->first_chunks = 1;
            }
            return true;
        }

        void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget)
        {
            if (context->entry != nullptr)
            {
                // Asked for by a function of the host's while an entry runs: the next entry's, never this one's (B5).
                context->limits_waiting = true;
                context->waiting_recursion_limit = recursion_limit;
                context->waiting_step_budget = step_budget;
                return;
            }
            context->recursion_limit = _limit(recursion_limit);
            context->step_budget = step_budget;
        }

        bool shrink(context_t *context)
        {
            // The last entry's frames, which its report read, gone with the room that held them.
            context->frame_count = 0;
            context->trap_frames = 0;
            // Every chunk of the frames' memory past the first state's freed, the array kept.
            for (uint32_t index = context->first_chunks; index < context->chunk_count; index++)
            {
                if (context->chunks[index].bytes != nullptr)
                {
                    if constexpr (_POISONS_CHUNKS)
                    {
                        core::unpoison(context->chunks[index].bytes, context->chunks[index].size);
                    }
                    _counted_free(context, context->chunks[index].size, context->chunks[index].bytes, context->chunks[index].size, true);
                    context->chunks[index] = {};
                }
            }
            context->chunk_count = context->first_chunks;
            context->chunk = 0;
            context->used = 0;
            // The stacks back to their first room, each a smaller block the allocator may refuse.
            if (context->register_capacity > context->first_register_capacity)
            {
                void *smaller = core::reallocate(context->allocator, context->registers, size_t(context->register_capacity) * sizeof(uint64_t), size_t(context->first_register_capacity) * sizeof(uint64_t), alignof(uint64_t));
                if (smaller == nullptr)
                {
                    return false;
                }
                if (context->counter != nullptr)
                {
                    _give_back(context->counter, context->register_capacity - context->first_register_capacity, true);
                }
                context->registers = static_cast<uint64_t *>(smaller);
                context->register_capacity = context->first_register_capacity;
            }
            if (context->frame_capacity > context->first_frame_capacity)
            {
                void *smaller = core::reallocate(context->allocator, context->frames, size_t(context->frame_capacity) * sizeof(frame_t), size_t(context->first_frame_capacity) * sizeof(frame_t), alignof(frame_t));
                if (smaller == nullptr)
                {
                    return false;
                }
                if (context->counter != nullptr)
                {
                    _give_back(context->counter, context->frame_capacity - context->first_frame_capacity, true);
                }
                context->frames = static_cast<frame_t *>(smaller);
                context->frame_capacity = context->first_frame_capacity;
            }
            return true;
        }

        // Every chunk of the frames' memory freed, the array kept.
        static void _free_chunks(context_t *context)
        {
            for (uint32_t index = 0; index < context->chunk_count; index++)
            {
                if constexpr (_POISONS_CHUNKS)
                {
                    core::unpoison(context->chunks[index].bytes, context->chunks[index].size);
                }
                core::free(context->allocator, context->chunks[index].bytes, context->chunks[index].size, bytecode::PLACE_ALIGNMENT);
                context->chunks[index] = {};
            }
            context->chunk_count = 0;
            context->chunk = 0;
            context->used = 0;
        }

        void destroy(context_t *context)
        {
            forget_report(context);
            _free_chunks(context);
            core::free(context->allocator, context->chunks, sizeof(memory_chunk_t) * context->chunk_capacity, alignof(memory_chunk_t));
            core::free(context->allocator, context->registers, size_t(context->register_capacity) * sizeof(uint64_t), alignof(uint64_t));
            core::free(context->allocator, context->frames, size_t(context->frame_capacity) * sizeof(frame_t), alignof(frame_t));
            release_made(context, 0);
            core::free(context->allocator, context->made, sizeof(made_t) * context->made_capacity, alignof(made_t));
            *context = {};
        }

        // The frames' memory as it stood at `chunk` and `used`, whatever a trap left open past it: closed again in a
        // build that poisons, and in `relocate_at_every_call` its chunks freed.
        static void _close_memory(context_t *context, uint32_t chunk, uint64_t used)
        {
            uint32_t first = used == 0 ? chunk : chunk + 1; // the first chunk that holds nothing below the mark
            context->chunk = chunk;
            context->used = used;
            if (!_POISONS_CHUNKS && !context->relocate_at_every_call)
            {
                return; // the chunks stay as they are
            }
            if constexpr (_POISONS_CHUNKS)
            {
                if (used > 0 && !context->relocate_at_every_call)
                {
                    core::poison(context->chunks[chunk].bytes + used, static_cast<size_t>(context->chunks[chunk].size - used));
                }
            }
            for (uint32_t index = first; index < context->chunk_count; index++)
            {
                if (context->relocate_at_every_call && context->chunks[index].bytes != nullptr)
                {
                    if constexpr (_POISONS_CHUNKS)
                    {
                        core::unpoison(context->chunks[index].bytes, context->chunks[index].size);
                    }
                    core::free(context->allocator, context->chunks[index].bytes, context->chunks[index].size, bytecode::PLACE_ALIGNMENT);
                    context->chunks[index] = {};
                }
                else if constexpr (_POISONS_CHUNKS)
                {
                    core::poison(context->chunks[index].bytes, context->chunks[index].size);
                }
            }
            context->chunk_count = context->relocate_at_every_call && context->chunk_count > first ? first : context->chunk_count;
        }

        // ---- the entry ----------------------------------------------------------------------------------------------

        // A trap at the entry, before its first instruction: at the function's name, offset 0 (R5).
        PYCO_SCRIPT_NOINLINE static ran_t _entry_trapped(context_t *context, const bytecode::verified_program_t *verified, uint32_t function, bytecode::trap_t trap)
        {
            context->trap = trap;
            context->trap_range = bytecode::function(bytecode::program(verified), function).name_range;
            context->trap_at_entry = true;
            return ran_t::trapped;
        }

        // Whether parameter `index`'s argument is one its function can take: a scalar's canonical bits, or the address
        // of a struct at its record's alignment. The slots of the address parameters follow the memory slots in order.
        [[maybe_unused]] static bool _argument_fits(const bytecode::verified_program_t *verified, const bytecode::function_t &entry, uint32_t index, uint64_t argument)
        {
            if (entry.parameters.data[index] != bytecode::type_t::address)
            {
                return bytecode::is_canonical(entry.parameters.data[index], argument);
            }
            uint32_t slot = 0;
            while (slot < entry.slots.count && entry.slots.data[slot].kind == bytecode::slot_kind_t::memory)
            {
                slot++;
            }
            for (uint32_t before = 0; before < index; before++)
            {
                slot += entry.parameters.data[before] == bytecode::type_t::address ? 1 : 0;
            }
            return argument != 0 && argument % bytecode::record_layout(verified, entry.slots.data[slot].record).alignment == 0;
        }

        // The words of the strings, arrays, maps and interface values that stand in the bytes of a record, one after
        // the other: what those hold themselves is theirs.
        struct _standing_t
        {
            const bytecode::verified_program_t *program;
            _count_entry_t walk[_RECORD_WALK];
            uint32_t depth;
            uint32_t record; // of the word last given
        };

        // The words the context's list holds itself, one after the other: what is made, what stands in a result, and
        // what an entry left in the elements of a span, which are results like any other.
        struct _listed_t
        {
            uint32_t index;   // of what is made
            uint32_t element; // of a span's
            bool within;      // `standing` has more
            _standing_t standing;
        };

        // The words that stand in what an entry is lent for writing, one after the other, but in what the script lent
        // on, whose counts are its own; and inside another entry in no `value` either, which may be the script's.
        struct _lent_t
        {
            uint32_t index; // of the argument
            uint32_t element;
            bool owned;
            bool within;
            uint64_t lone; // a string of the host's own, asked of alone, or 0
            _standing_t standing;
        };

        // The list's own counts of what stands in it. A few words are looked for one by one, and past `_LOOKED_MOST` of
        // them in a table, so what is lent costs its own words and the list's, never their product (AQ721).
        constexpr uint64_t _LOOKED_MOST = 4096;
        struct _counts_t
        {
            core::hash_map_t<uint64_t, uint32_t> words;
            uint64_t looked;
            bool whole; // `words` holds the list's
        };

        // A block that what the list holds reaches, its own words still to be read.
        struct _reached_t
        {
            const bytecode::verified_program_t *program; // whose types they are of
            uint64_t word;
            bytecode::record_kind_t kind;
        };

        struct _reach_t
        {
            core::hash_map_t<uint64_t, uint32_t> *wanted; // how often each word looked for was met
            core::hash_map_t<uint64_t, uint32_t> entered;
            core::array_t<_reached_t> waiting;
            const uint8_t *from; // memory asked for, `found` when a block that is reached holds a byte of it
            const uint8_t *to;
            bool found;
        };

        // Bytes of the context's for a value of `record`, zero, on its list and with their program held, since they
        // stand past the entry; null when its allocator refuses.
        static uint8_t *_kept_bytes(context_t *context, uint32_t record)
        {
            const size_t bytes = static_cast<size_t>(bytecode::record_layout(context->program, record).size);
            uint8_t *made = _room_for_made(context) ? static_cast<uint8_t *>(core::allocate(context->allocator, bytes, bytecode::PLACE_ALIGNMENT)) : nullptr;
            if (made != nullptr)
            {
                memset(made, 0, bytes);
                context->made[context->made_count++] = {.word = reinterpret_cast<uintptr_t>(made), .kind = made_kind_t::record, .holds = true, .size = record, .program = context->program, .allocator = PYCO_SCRIPT_VM_RUN_ALLOCATOR};
                bytecode::hold(context->program);
            }
            return made;
        }

        static bool _is_span(const bytecode::verified_program_t *verified, const bytecode::host_place_t &place)
        {
            return bytecode::record(bytecode::program(verified), place.record).kind == bytecode::record_kind_t::span;
        }

        static bytecode::span_slot_t _span_at(const void *at)
        {
            bytecode::span_slot_t span = {};
            memcpy(&span, at, sizeof(span));
            return span;
        }

        // Whether a build asks a value of `record` whose program it is of: one that is a string, an array or a map
        // itself in every build, and what holds one with asserts alone (03 T3).
        static bool _asks_program(const bytecode::verified_program_t *program, uint32_t record)
        {
            const bytecode::record_kind_t kind = bytecode::record(bytecode::program(program), record).kind;
            return PYCO_SCRIPT_ASSERTS != 0 || kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array || kind == bytecode::record_kind_t::map;
        }

#if !PYCO_SCRIPT_VM_CHARGING
        elements_t elements_given(const bytecode::verified_program_t *program, const bytecode::host_place_t &place, const given_t &given, uint32_t index)
        {
            const argument_t &value = given.values[index];
            if (value.kind == argument_kind_t::text)
            {
                return {};
            }
            if (place.record != bytecode::NO_RECORD && _is_span(program, place)) // the same for every element of a batch
            {
                const bytecode::span_slot_t span = _span_at(value.address);
                return {.first = span.address, .count = span.length, .stride = span.size, .type = bytecode::record(bytecode::program(program), place.record).fields.data[0], .form = bytecode::NO_TYPE_FORM};
            }
            const uint32_t stride = given.spans != nullptr ? given.spans[index].stride : 0;
            const uint32_t type = place.record == bytecode::NO_RECORD ? static_cast<uint32_t>(place.type) : bytecode::RECORD_BASE + place.record;
            return {.first = static_cast<const uint8_t *>(value.address), .count = stride != 0 ? given.count : 1u, .stride = stride, .type = type, .form = stride != 0 && place.checked ? place.form : bytecode::NO_TYPE_FORM};
        }

        // Whether element `index` may be read. A batch looks at each in its turn, so of those after the first nothing
        // is known yet when it starts, nor while it runs: at one that is no value of its type the batch will end, and
        // what stands in it and after it is read by nobody (AQ754).
        static bool _may_be_read(const bytecode::verified_program_t *program, const elements_t &elements, uint64_t index)
        {
            return index == 0 || elements.form == bytecode::NO_TYPE_FORM || bytecode::value_holds(program, elements.form, elements.first + index * elements.stride);
        }

        bool is_lent_on(const context_t *context, const bytecode::verified_program_t *program, const void *at, uint64_t size)
        {
            const host_call_t *call = context->host_call;
            const uint8_t *from = static_cast<const uint8_t *>(at);
            bool lent = false;
            for (uint32_t index = 0; call != nullptr && index < call->callee->parameter_count && !lent; index++)
            {
                const bytecode::host_place_t &place = call->callee->places[index];
                if (!place.writes || place.record == bytecode::NO_RECORD)
                {
                    continue;
                }
                const uint8_t *given = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(arguments_of(call)[place.at]));
                const bytecode::span_slot_t span = _is_span(program, place) ? _span_at(given) : bytecode::span_slot_t{};
                uint64_t bytes = _is_span(program, place) ? uint64_t{span.length} * span.size : place.size;
                given = _is_span(program, place) ? span.address : given;
                lent = from >= given && from + size <= given + bytes;
            }
            return lent;
        }

        bool note_copy(context_t *context, const void *at, uint32_t size)
        {
            bool room = _room_for_made(context);
            if (room)
            {
                context->made[context->made_count++] = {.word = reinterpret_cast<uintptr_t>(at), .kind = made_kind_t::copy, .holds = false, .size = size, .program = nullptr, .allocator = context->allocator};
            }
            return room;
        }

        bool hold_counted(context_t *context, const bytecode::verified_program_t *program, uint32_t record, const uint8_t *at, uint8_t *to)
        {
            const _making_t standing = _begin_making(context, program);
            uint8_t *held = _kept_bytes(context, record);
            if (held != nullptr)
            {
                const size_t size = static_cast<size_t>(bytecode::record_layout(program, record).size);
                memcpy(held, at, size);
                _count_record(context, record, held, _counting_t::retain);
                context->made[context->made_count - 1].allocator = context->allocator; // the host's own values', which may go before it
                held = _renew(context, bytecode::RECORD_BASE + record, held, 1, context->allocator) ? held : nullptr;
                memmove(to, held == nullptr ? to : held, size);
            }
            _end_making(context, standing);
            return held != nullptr;
        }
#endif

        // Whether what an entry is lent for writing is written where it stands: what holds no count, what its host
        // owns, and a variable of the script's that the host's function hands on. Any other is written in a copy the
        // context keeps, as a result is (03 T11).
        static bool _is_in_place(const context_t *context, const bytecode::verified_program_t *verified, const bytecode::host_place_t &place, const argument_t &value)
        {
            if (!place.counted || value.kind == argument_kind_t::owned)
            {
                return true;
            }
            const bytecode::span_slot_t span = _is_span(verified, place) ? _span_at(value.address) : bytecode::span_slot_t{};
            return _is_span(verified, place) ? span.length == 0 || is_lent_on(context, context->entry->program, span.address, uint64_t{span.length} * span.size) : is_lent_on(context, context->entry->program, value.address, value.size);
        }

        // An array of `count` elements of `type` that the context keeps for its host, on its list with their program
        // held, and nothing in them yet: its caller writes them all at once. Null when an allocator refuses.
        static uint8_t *_kept_elements(context_t *context, uint32_t type, uint32_t count)
        {
            bytecode::array_header_t *made = _room_for_made(context) ? _new_storage(context, type, count, count) : nullptr;
            if (made == nullptr)
            {
                return nullptr;
            }
            context->made[context->made_count++] = {.word = reinterpret_cast<uintptr_t>(made), .kind = made_kind_t::elements, .holds = true, .size = 0, .program = context->program, .allocator = PYCO_SCRIPT_VM_RUN_ALLOCATOR};
            bytecode::hold(context->program);
            return made->elements;
        }

        // A copy of what an entry writes for its host, on the context's list, with a count of its own for all it
        // holds; for a span an array of its elements. Null when an allocator refuses.
        static uint8_t *_kept_copy(context_t *context, const bytecode::host_place_t &place, const argument_t &value)
        {
            const bytecode::verified_program_t *verified = context->program;
            if (!_is_span(verified, place))
            {
                uint8_t *made = _kept_bytes(context, place.record);
                if (made != nullptr)
                {
                    memcpy(made, value.address, value.size);
                    _count_record(context, place.record, made, _counting_t::retain);
                    made = _renew(context, bytecode::RECORD_BASE + place.record, made, 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? made : nullptr;
                }
                return made;
            }
            const bytecode::span_slot_t span = _span_at(value.address);
            uint32_t element = bytecode::record(bytecode::program(verified), place.record).fields.data[0];
            uint8_t *made = _kept_elements(context, element, span.length);
            if (made != nullptr)
            {
                PYCO_SCRIPT_VM_OWE(uint64_t{span.length} * span.size, CHARGES.byte)
                PYCO_SCRIPT_VM_OWE(_charge_lent_counted(context, element, span.length), CHARGES.element)
                memcpy(made, span.address, static_cast<size_t>(uint64_t{span.length} * span.size));
                PYCO_SCRIPT_VM_OWED_BEFORE(owed)
                _count_elements(context, element, made, span.length, _counting_t::retain);
                PYCO_SCRIPT_VM_OWED_CHARGED(owed, element)
                made = _renew(context, element, made, span.length, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? made : nullptr;
            }
            return made;
        }

        static uint64_t _made_string(context_t *context, const char *bytes, uint32_t length)
        {
            const _making_t standing = _begin_making(context, context->program);
            uint64_t made = _new_text(context, length, length);
            if (made != 0)
            {
                PYCO_SCRIPT_VM_OWE(length, CHARGES.byte)
                memcpy(_text(made) + 1, bytes, length);
                made = _hold_made(context, standing, made, made_kind_t::string) ? made : 0;
            }
            _end_making(context, standing);
            return made;
        }

        // A string of the host's bytes, the context's and on its list, 0 for none; false for bytes that are no text and
        // when an allocator refuses.
        static bool _make_text(context_t *context, const char *bytes, uint64_t length, uint64_t *word)
        {
            if ((bytes == nullptr && length > 0) || length > bytecode::STRING_BYTES_MAXIMUM || core::valid_utf8_length(bytes, static_cast<uint32_t>(length)) != length)
            {
                return false;
            }
            if (length == 0)
            {
                *word = 0;
                return true;
            }
            uint64_t made = _made_string(context, bytes, static_cast<uint32_t>(length));
            *word = made != 0 ? made : *word;
            return made != 0;
        }

        // A string of the text at `at`, its one count that of the place `own`, which is on the list. False, the place
        // empty, when an allocator refuses.
        static bool _own_text(context_t *context, const uint8_t *at, uint8_t *own)
        {
            text_t text = {};
            memcpy(&text, at, sizeof(text));
            uint64_t word = 0;
            const uint32_t stood = context->made_count;
            bool made = _make_text(context, text.data, text.length, &word);
            context->made_count = stood;
            memcpy(own, &word, sizeof(word));
            return made;
        }

        // What a batch's element has of its own at a place that holds a count, taken where the element before it had
        // its own, whose counts are given back. False, the place empty, when an allocator refuses.
        static bool _take_element(context_t *context, const batch_row_t &row, const uint8_t *at)
        {
            uint8_t *own = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(row.bits));
            _release_made(context, context->made[row.line]);
            if (row.kind == batch_kind_t::text)
            {
                return _own_text(context, at, own);
            }
            memcpy(own, at, row.size);
            _count_record(context, row.record, own, _counting_t::retain);
            return _renew(context, bytecode::RECORD_BASE + row.record, own, 1, context->allocator);
        }

        // The entry's own copies, at `own`, below its frame's memory until it ends: each struct, string, array and map
        // it is given by value, with a count more for all that stands in it, so the host may write its own over or
        // let it go meanwhile (AQ727); a text's string; and a span's slot. False when an allocator refuses.
        static bool _take_own(context_t *context, const bytecode::entry_callee_t &callee, const argument_t *values, uint32_t base, uint8_t *own)
        {
            const bytecode::verified_program_t *verified = context->program;
            for (uint32_t at = 0; at < callee.parameter_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (!place.own)
                {
                    continue;
                }
                uint64_t *from = &context->registers[base + place.at];
                uint64_t size = values[at].size; // its type's, which `call` held it to
                if (values[at].kind == argument_kind_t::text && context->entry->batch != nullptr)
                {
                    // One line of the list for the place, whatever text each element has, an empty one among them.
                    size = sizeof(uint64_t);
                    memset(own, 0, static_cast<size_t>(size));
                    if (!_room_for_made(context))
                    {
                        return false;
                    }
                    context->made[context->made_count++] = {.word = reinterpret_cast<uintptr_t>(own), .kind = made_kind_t::value, .holds = false, .size = place.record, .program = verified, .allocator = PYCO_SCRIPT_VM_RUN_ALLOCATOR};
                    if (!_own_text(context, static_cast<const uint8_t *>(values[at].address), own))
                    {
                        return false;
                    }
                    *from = reinterpret_cast<uintptr_t>(own);
                }
                else if (values[at].kind == argument_kind_t::text)
                {
                    text_t text = {};
                    memcpy(&text, values[at].address, sizeof(text));
                    uint64_t word = 0;
                    if (!_make_text(context, text.data, text.length, &word))
                    {
                        return false;
                    }
                    size = sizeof(word);
                    memcpy(own, &word, sizeof(word));
                    *from = reinterpret_cast<uintptr_t>(own);
                }
                else if (place.mode == bytecode::parameter_mode_t::value)
                {
                    if (place.counted && !_room_for_made(context))
                    {
                        return false;
                    }
                    memcpy(own, values[at].address, static_cast<size_t>(size));
                    if (place.counted)
                    {
                        // Its last count may be this one, of a block the context's allocator gave the host (T1).
                        _count_record(context, place.record, own, _counting_t::retain);
                        context->made[context->made_count++] = {.word = reinterpret_cast<uintptr_t>(own), .kind = made_kind_t::value, .holds = false, .size = place.record, .program = verified, .allocator = context->allocator};
                        if (!_renew(context, bytecode::RECORD_BASE + place.record, own, 1, context->allocator))
                        {
                            return false;
                        }
                    }
                    *from = reinterpret_cast<uintptr_t>(own);
                }
                else if (_is_span(verified, place))
                {
                    bytecode::span_slot_t span = _span_at(values[at].address);
                    bool kept = place.writes && !_is_in_place(context, verified, place, values[at]);
                    span.address = kept ? reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(*from)) : span.address;
                    memcpy(own, &span, sizeof(span));
                    *from = reinterpret_cast<uintptr_t>(own);
                }
                own += bytecode::place_aligned(size);
            }
            return true;
        }

        // The entry's registers set from its host's addresses (03-2), at `base`: a scalar's bits, a record's address. A
        // struct result that holds a count, and what the entry writes and its host doesn't own, stand in memory the
        // context keeps, on its list first, so what the entry alone needs, taken last, is given back before them.
        // False when an allocator refuses.
        static bool _take_values(context_t *context, const entered_t &entered, const argument_t *values, uint32_t base, uint8_t *own)
        {
            const bytecode::entry_callee_t &callee = *entered.callee;
            if (entered.captures != nullptr) // its last parameter, past its values (04-3)
            {
                context->registers[base + callee.captures] = reinterpret_cast<uintptr_t>(entered.captures);
            }
            const bytecode::verified_program_t *verified = context->program;
            for (uint32_t at = callee.parameter_count; at < callee.parameter_count + callee.declared_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (place.record == bytecode::NO_RECORD)
                {
                    continue;
                }
                const void *to = values[at].address;
                if (place.counted)
                {
                    const batch_t *batch = context->entry->batch;
                    uint8_t *kept = batch == nullptr ? _kept_bytes(context, place.record) : _kept_elements(context, bytecode::RECORD_BASE + place.record, batch->count);
                    if (kept == nullptr)
                    {
                        return false;
                    }
                    if (batch != nullptr)
                    {
                        memset(kept, 0, static_cast<size_t>(uint64_t{batch->count} * values[at].size)); // empty until each is given
                    }
                    context->entry->kept++;
                    to = kept;
                }
                context->registers[base + place.at] = reinterpret_cast<uintptr_t>(to);
            }
            for (uint32_t at = 0; at < callee.parameter_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (place.record == bytecode::NO_RECORD)
                {
                    context->registers[base + place.at] = _load_field(static_cast<const uint8_t *>(values[at].address), static_cast<uint8_t>(place.type));
                    continue;
                }
                const void *from = values[at].address;
                if (place.writes && !_is_in_place(context, verified, place, values[at]))
                {
                    from = _kept_copy(context, place, values[at]);
                    if (from == nullptr)
                    {
                        return false;
                    }
                    context->entry->kept++;
                }
                context->registers[base + place.at] = reinterpret_cast<uintptr_t>(from);
            }
            return callee.own_size == 0 || _take_own(context, callee, values, base, own);
        }

        // What an entry that returned gives its host, at the host's addresses: its scalars, from its registers, where
        // the return left them.
        static void _give_scalars(const bytecode::entry_callee_t &callee, const argument_t *values, const uint64_t *registers)
        {
            for (uint32_t at = 0; at < callee.parameter_count + callee.declared_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (place.writes && place.record == bytecode::NO_RECORD)
                {
                    // The host's own memory, which it gave for writing; little-endian.
                    _store_field(static_cast<uint8_t *>(const_cast<void *>(values[at].address)), static_cast<uint8_t>(place.type), registers[place.result ? place.at : place.back]);
                }
            }
        }

        // And what the context keeps, from its list's `kept` on, in the order `_take_values` put it there, the results'
        // first.
        static void _give_kept(context_t *context, const bytecode::entry_callee_t &callee, const argument_t *values, uint32_t kept)
        {
            const bytecode::verified_program_t *verified = context->program;
            uint32_t count = callee.parameter_count + callee.declared_count;
            for (uint32_t turn = 0; turn < count && callee.counted; turn++)
            {
                uint32_t at = turn < callee.declared_count ? callee.parameter_count + turn : turn - callee.declared_count;
                const bytecode::host_place_t &place = callee.places[at];
                if (!place.writes || place.record == bytecode::NO_RECORD || (place.result ? !place.counted : _is_in_place(context, verified, place, values[at])))
                {
                    continue;
                }
                void *to = const_cast<void *>(values[at].address);
                const made_t &made = context->made[kept++];
                const uint8_t *from = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(made.word));
                if (made.kind == made_kind_t::elements)
                {
                    const bytecode::span_slot_t span = _span_at(to);
                    memcpy(span.address, reinterpret_cast<const bytecode::array_header_t *>(from)->elements, static_cast<size_t>(uint64_t{span.length} * span.size));
                    continue;
                }
                memcpy(to, from, static_cast<size_t>(place.size));
            }
        }

        // An entry of `function` opened, its frame standing and its registers from `*registers` on, where the entry's
        // values go, and `own_size` bytes of its own at `*own`, below its frame's memory: `returned` then, though
        // nothing has run yet, or the trap it ends by.
        static ran_t _open_entry(context_t *context, const bytecode::verified_program_t *verified, uint32_t function, const allocator_t *run_allocator, uint64_t own_size, uint8_t **own_bytes, uint32_t *registers)
        {
            // By its call record alone (plans/008-speed 03 T15): its views are made where it traps, and nowhere else.
            const bytecode::callee_t &callee = bytecode::callee(verified, function);
            entry_t *own = context->entry;
            const frame_t *below = own->first_frame == 0 ? nullptr : &context->frames[own->first_frame - 1];
            uint32_t base = below == nullptr ? 0 : below->base + bytecode::callee(own->program, below->function).frame_size;
            context->program = verified;
            context->callees = bytecode::callees(verified);
            // An entry inside another given none has the other's, so what the two hand each other is one allocator's.
            context->run_allocator = run_allocator != nullptr ? run_allocator : own->outer != nullptr ? own->run_allocator : context->allocator;
#if PYCO_SCRIPT_VM_CHARGING
            // R30's block made: the run allocates through the counter's counting allocator, and owes nothing yet. What
            // a host lends it now may stand where another block did.
            PYCO_SCRIPT_ASSERT(context->counter != nullptr, "a run that charges has its count (R6, R30)");
            context->counter->owed = 0;
            _far_forgotten(context->counter);
            context->counter->inner = context->run_allocator;
            context->counter->counting = {.allocate = _counting_allocate, .reallocate = _counting_reallocate, .free = _counting_free, .user_data = context->counter};
            context->counter->storing = {.allocate = _storing_allocate, .reallocate = _storing_reallocate, .free = _storing_free, .user_data = context->counter};
            context->run_allocator = &context->counter->counting;
#endif
            forget_report(context);
            context->message_word = 0;
            context->trap_function = function;
            context->trap_offset = 0;
            context->trap_call = 0;
            context->trap_range = {};
            // The host's call is a call: one level, then one step (06 R5), its frame the first record, which create
            // always gives room for; one inside another entry's takes the next. The limit and a budget are at least 1,
            // so only an interrupt stops the outermost here. An entry that doesn't begin is reported at its function,
            // which no frame holds.
            if (below != nullptr && (own->depth > VM_NESTED_ENTRIES || context->frame_count >= context->recursion_limit))
            {
                return _entry_trapped(context, verified, function, bytecode::trap_t::stack_overflow); // a call not made is no step
            }
            bool stopped = ++context->steps > _step_limit(context);
            PYCO_SCRIPT_VM_ENTERED(stopped, function)
            if (below != nullptr && !stopped && !_hold_frames(context))
            {
                return _entry_trapped(context, verified, function, bytecode::trap_t::out_of_memory);
            }
            if (below == nullptr || !stopped)
            {
                context->frames[own->first_frame] = {.function = function, .base = base, .call = nullptr, .constants = callee.constants, .memory = nullptr, .chunk = 0, .used = 0, .counted = 0, .told = 0};
                context->frame_count = own->first_frame;
                _count_frame(context);
            }
            if (stopped)
            {
                _meet_interrupt(context);
                return _entry_trapped(context, verified, function, bytecode::trap_t::budget_exhausted);
            }
            // The frames' memory from its first chunk again, the chunks kept, or in `relocate_at_every_call` all freed;
            // an entry inside another's goes on where that one stands.
            if (below == nullptr)
            {
                _close_memory(context, 0, 0); // a trap left its frames open
            }
#if PYCO_SCRIPT_VM_CHARGING
            if (!_hold_pages(context))
            {
                return _entry_trapped(context, verified, function, bytecode::trap_t::out_of_memory);
            }
#endif
            frame_t below_frame = {}; // what the entry's own bytes are held as, closed with the entry
            if (own_size > UINT32_MAX || !_hold_registers(context, base + callee.frame_size, base) || !_hold_memory(context, &below_frame, static_cast<uint32_t>(own_size)) ||
                !_hold_memory(context, &context->frames[own->first_frame], callee.memory_size))
            {
                return _entry_trapped(context, verified, function, bytecode::trap_t::out_of_memory);
            }
            *own_bytes = below_frame.memory;
            frame_t &made = context->frames[own->first_frame];
            _zero_counted(callee, made.memory);
            made.counted = callee.counted_count;
            PYCO_SCRIPT_ASSERT(uint64_t{base} + callee.frame_size <= context->register_capacity, "the entry's frame inside the registers held (09 R2)");
            *registers = base;
            return ran_t::returned;
        }

        // The entry that stands open, its values in its registers from `base` on, run to its end.
        static ran_t _run_open(context_t *context, uint32_t base, uint64_t *results)
        {
            const bytecode::program_t *program = bytecode::program(context->program);
            [[maybe_unused]] const bytecode::callee_t &callee = bytecode::callee(context->program, context->frames[context->entry->first_frame].function);
            _poison(context->registers + base, callee.parameter_count, callee.frame_size);
            // The run computes in Pyco Script's float environment, whatever the host set, and the host's is back when
            // it returns or traps (R7): _execute has no other way out.
            core::float_environment_t entered = core::enter_float_environment();
            ran_t ran = _execute(context, program, results);
            core::leave_float_environment(entered);
            return ran;
        }

        bool may_enter(const context_t *context)
        {
            return context->entry == nullptr || (context->host_call != nullptr && context->host_call->callee->nests);
        }

#if !PYCO_SCRIPT_VM_CHARGING
        bool find_given(const context_t *context, uint64_t number, uint32_t index, entered_t *entered, const bytecode::verified_program_t **program)
        {
            const host_call_t *call = context->host_call;
            while (call != nullptr && call->number != number)
            {
                call = call->outer;
            }
            if (call == nullptr)
            {
                return false;
            }
            const bytecode::host_place_t &place = call->callee->places[index];
            const bytecode::function_slot_t *slot = reinterpret_cast<const bytecode::function_slot_t *>(static_cast<uintptr_t>(arguments_of(call)[place.at]));
            *entered = {.callee = &bytecode::given_callee(call->program, place.form), .function = slot->function, .captures = slot->captures};
            *program = call->program;
            return true;
        }
#endif

        // Whether an entry may start, and then its record set and standing, the context's innermost; else the breach.
        static bool _begin_entry(context_t *context, entry_t *entry, const bytecode::entry_callee_t *callee, const argument_t *values, uint64_t step_budget)
        {
            // First of all, before a word of the running entry's is written over (plans/007-boundary 02 B5).
            entry_t *outer = context->entry;
            if (!may_enter(context))
            {
                breach(context, breach_t::entry, 0);
                return false;
            }
            // The outermost's steps are its own, and so are those of one that is given a budget; one inside another
            // that is given none counts on in the other's and is held to what that one has left (03 T8).
            *entry = {.outer = outer,
                      .callee = callee,
                      .function = callee != nullptr ? callee->function : UINT32_MAX,
                      .values = values,
                      .made = context->made_count,
                      .kept = 0,
                      .depth = outer == nullptr ? 1 : outer->depth + 1,
                      .first_frame = outer == nullptr ? 0 : context->frame_count,
                      .program = context->program,
                      .run_allocator = context->run_allocator,
                      .step_budget = context->step_budget,
                      .steps = context->steps,
                      .own_steps = outer == nullptr || step_budget != 0,
                      .batch = nullptr,
                      .chunk = context->chunk,
                      .used = context->used};
            context->entry = entry;
            context->step_budget = step_budget != 0 ? step_budget : context->step_budget;
            _hold_steps(context);
            context->steps = entry->own_steps ? 0 : context->steps;
            _set_deepest(context, outer == nullptr ? 1 : context->deepest); // the outermost's own frame, which always stands
            return true;
        }

        // How many frames the report has up to each that stands, from the innermost: its own, and one for each inlined
        // call that its row stands in (plans/008-speed 03 T3). A trap at the entry has its own alone.
        static void _tell_frames(context_t *context)
        {
            const bytecode::program_t *program = bytecode::program(context->trap_program);
            context->trap_told = 1;
            uint32_t told = 0;
            const uint32_t end = context->trap_first + context->trap_frames;
            for (uint32_t frame = end; frame-- > context->trap_first && !context->trap_at_entry;)
            {
                const bytecode::function_t running = bytecode::function(program, context->frames[frame].function);
                uint32_t call = 0;
                if (running.inlined.count > 0)
                {
                    const uint32_t own = frame + 1 == end ? context->trap_call : 0;
                    const uint32_t offset = frame + 1 == end ? context->trap_offset : call_offset(context, context->trap_program, frame + 1);
                    call = own != 0 ? running.inlined.data[own - 1].around : bytecode::inlined_at(running, offset);
                }
                told += 1 + (call == 0 ? 0 : running.inlined.data[call - 1].level);
                context->frames[frame].told = told;
                context->trap_told = told;
            }
        }

        // The innermost entry, of `verified`, ended as `ran`: its report made, and the context as it stood before it.
        static void _end_entry(context_t *context, const bytecode::verified_program_t *verified, ran_t ran)
        {
            const entry_t &entry = *context->entry;
            entry_t *outer = entry.outer;
            // What the entry alone needed, and after a trap what it would have given; then, where no entry stands
            // outside it, what stood on the context before it began (03 T11).
            // What the elements of a batch gave that are done stays, however it ended (04).
            release_made(context, entry.made + (ran == ran_t::returned || (entry.batch != nullptr && entry.batch->element > 0) ? entry.kept : 0));
            _release_first(context, outer == nullptr ? entry.made : 0);
            context->trap_program = verified;
            context->trap_first = entry.first_frame;
            context->trap_frames = ran != ran_t::trapped ? 0 : context->trap_at_entry ? 1 : context->frame_count - entry.first_frame;
            if (ran == ran_t::trapped)
            {
                bytecode::hold(verified); // whose names and places the report is read by
                context->reported = verified;
                _tell_frames(context);
            }
            context->entry = outer;
            context->step_budget = entry.step_budget;
            context->elements_done = entry.batch != nullptr ? entry.batch->element : 0;
            context->trap_has_element = entry.batch != nullptr && ran == ran_t::trapped;
            if (outer != nullptr || ran != ran_t::trapped)
            {
                _close_memory(context, entry.chunk, entry.used); // the outermost's after a trap by the next that opens
            }
            if (outer != nullptr)
            {
                context->frame_count = entry.first_frame;
                context->program = entry.program;
                context->callees = bytecode::callees(entry.program);
                context->run_allocator = entry.run_allocator;
                context->steps = entry.own_steps ? entry.steps : context->steps;
                _hold_steps(context); // the outer's again
                return;
            }
            if (context->interrupt_met) [[unlikely]]
            {
                context->interrupt_met = false;
                core::store_relaxed(&context->_step_limit, UINT64_MAX); // the next entry holds its own
            }
            if (context->limits_waiting)
            {
                context->limits_waiting = false;
                set_limits(context, context->waiting_recursion_limit, context->waiting_step_budget);
            }
        }

        ran_t run(context_t *context, const bytecode::verified_program_t *verified, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator, uint64_t step_budget)
        {
            entry_t entry;
            if (!_begin_entry(context, &entry, nullptr, nullptr, step_budget))
            {
                return ran_t::busy;
            }
            [[maybe_unused]] const bytecode::function_t called = bytecode::function(bytecode::program(verified), function);
            PYCO_SCRIPT_ASSERT(arguments.count == called.parameters.count, "an argument for each parameter (V8: the API checks it)");
            for (uint32_t index = 0; index < arguments.count; index++)
            {
                PYCO_SCRIPT_ASSERT(_argument_fits(verified, called, index, arguments.data[index]), "an argument canonical for its parameter, or a struct's address at its record's alignment (V8: the API checks it)");
            }
            uint32_t base = 0;
            uint8_t *own = nullptr;
            ran_t ran = _open_entry(context, verified, function, run_allocator, 0, &own, &base);
            if (ran == ran_t::returned)
            {
                for (uint32_t index = 0; index < arguments.count; index++)
                {
                    context->registers[base + index] = arguments.data[index];
                }
                ran = _run_open(context, base, results);
            }
            _end_entry(context, verified, ran);
            return ran;
        }

        ran_t enter(context_t *context, const bytecode::verified_program_t *verified, const entered_t &entered, const argument_t *values, const allocator_t *run_allocator, uint64_t step_budget)
        {
            const bytecode::entry_callee_t &callee = *entered.callee;
            entry_t entry;
            if (!_begin_entry(context, &entry, &callee, values, step_budget))
            {
                return ran_t::busy;
            }
            entry.function = entered.function;
            uint32_t base = 0;
            uint8_t *own = nullptr;
            ran_t ran = _open_entry(context, verified, entered.function, run_allocator, callee.own_size, &own, &base);
            if (ran == ran_t::returned && !_take_values(context, entered, values, base, own))
            {
                ran = _entry_trapped(context, verified, entered.function, bytecode::trap_t::out_of_memory);
            }
            ran = ran == ran_t::returned ? _run_open(context, base, nullptr) : ran;
            if (ran == ran_t::returned)
            {
                _give_scalars(callee, values, context->registers + base);
                _give_kept(context, callee, values, entry.made);
            }
            _end_entry(context, verified, ran);
            return ran;
        }

        // The register of 8 to 16 bytes that each element has a copy of, or of what is the same for all: the first
        // eight bytes and the last, which meet or overlap, with no call.
        static PYCO_SCRIPT_INLINE uint64_t _bound_short(const batch_row_t &row, const uint8_t *at)
        {
            if (row.kind == batch_kind_t::copied_short)
            {
                uint8_t *own = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(row.bits));
                uint64_t first = 0;
                uint64_t last = 0;
                memcpy(&first, at, sizeof(first));
                memcpy(&last, at + row.size - sizeof(last), sizeof(last));
                memcpy(own, &first, sizeof(first));
                memcpy(own + row.size - sizeof(last), &last, sizeof(last));
            }
            return row.bits;
        }

        // One register bound for the element `ahead` bytes past the first.
        static PYCO_SCRIPT_INLINE uint64_t _bound(const batch_row_t &row, uint64_t ahead)
        {
            const uint8_t *at = row.from + ahead;
            switch (row.kind)
            {
            case batch_kind_t::same:
            case batch_kind_t::counted: // taken already, where the element before it had its own
            case batch_kind_t::text:
                return row.bits;
            case batch_kind_t::address:
                return reinterpret_cast<uintptr_t>(at);
            case batch_kind_t::loaded:
                return _load_field(at, static_cast<uint8_t>(row.type));
            case batch_kind_t::copied:
                memcpy(reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(row.bits)), at, row.size);
                return row.bits;
            case batch_kind_t::copied_short:
                return _bound_short(row, at);
            }
            return 0;
        }

        // Whether what stands at `at` is a value of the row's type and of the program that runs, or a text.
        static bool _is_elements(const context_t *context, const batch_row_t &row, const uint8_t *at)
        {
            if (row.kind == batch_kind_t::text)
            {
                text_t text = {};
                memcpy(&text, at, sizeof(text));
                return (text.data != nullptr || text.length == 0) && core::valid_utf8_length(text.data, text.length) == text.length;
            }
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            return (row.form == bytecode::NO_TYPE_FORM || bytecode::value_holds(context->program, row.form, at)) && (row.record == bytecode::NO_RECORD || !is_anothers(context->program, bytecode::RECORD_BASE + row.record, at, &kind));
        }

        // A batch's next element (plans/007-boundary 04 B2), from the return of the one before, whose frame's memory is
        // given back and whose results stand in its first registers: what an entry's end does, then what the next
        // entry's start does, in that order. Its function's first instruction, or null where the batch has ended, as
        // `batch_ended` says.
        static const uint32_t *_next_element(context_t *context)
        {
            batch_t *batch = context->entry->batch;
            frame_t *frame = &context->frames[context->entry->first_frame];
            uint64_t *registers = context->registers + frame->base;
            for (uint32_t index = 0; index < batch->given_count; index++)
            {
                const batch_row_t &row = batch->given[index];
                uint8_t *to = row.from + uint64_t{batch->element} * row.stride;
                if (row.kept != nullptr)
                {
                    memcpy(to, row.kept + uint64_t{batch->element} * row.size, row.size);
                    continue;
                }
                _store_field(to, static_cast<uint8_t>(row.type), registers[row.at]);
            }
            batch->element++;
            context->batch_ended = ran_t::returned;
            if (batch->element == batch->count)
            {
                return nullptr;
            }
            for (uint32_t index = 0; index < batch->bound_count && batch->looks; index++)
            {
                const batch_row_t &row = batch->bound[index];
                if ((row.form != bytecode::NO_TYPE_FORM || row.record != bytecode::NO_RECORD || row.kind == batch_kind_t::text) && !_is_elements(context, row, row.from + uint64_t{batch->element} * row.stride)) [[unlikely]]
                {
                    batch->wrong = row.value;
                    context->batch_ended = ran_t::refused;
                    return nullptr;
                }
            }
            const bytecode::callee_t &callee = bytecode::callee(context->program, frame->function);
            bool stopped = ++context->steps > _step_limit(context);
            PYCO_SCRIPT_VM_ENTERED(stopped, frame->function)
            bool held = !stopped && _hold_memory(context, frame, callee.memory_size);
            for (uint32_t index = 0; index < batch->bound_count && batch->takes && held; index++)
            {
                const batch_row_t &row = batch->bound[index];
                bool taken = row.kind == batch_kind_t::counted || row.kind == batch_kind_t::text;
                held = !taken || _take_element(context, row, row.from + uint64_t{batch->element} * row.stride);
            }
            if (!held) [[unlikely]]
            {
                if (stopped)
                {
                    _meet_interrupt(context);
                }
                context->trap_function = frame->function;
                context->trap_offset = 0;
                context->trap_call = 0;
                context->batch_ended = _entry_trapped(context, context->program, frame->function, stopped ? bytecode::trap_t::budget_exhausted : bytecode::trap_t::out_of_memory);
                return nullptr;
            }
            _zero_counted(callee, frame->memory);
            for (uint32_t index = 0; index < batch->bound_count; index++)
            {
                const batch_row_t &row = batch->bound[index];
                registers[row.at] = _bound(row, uint64_t{batch->element} * row.stride);
            }
            _poison(registers, callee.parameter_count, callee.frame_size);
            return callee.code;
        }

#if !PYCO_SCRIPT_VM_CHARGING
        // A register's bits written over a scalar of `size` bytes, and one read as its row says.
        static PYCO_SCRIPT_INLINE void _give_plainly(uint8_t *to, uint32_t size, uint64_t bits)
        {
            switch (size)
            {
            case 1:
                memcpy(to, &bits, 1);
                return;
            case 2:
                memcpy(to, &bits, 2);
                return;
            case 4:
                memcpy(to, &bits, 4);
                return;
            default:
                memcpy(to, &bits, 8);
                return;
            }
        }

        static PYCO_SCRIPT_INLINE uint64_t _bound_plainly(const batch_row_t &row, const uint8_t *at)
        {
            if (row.kind == batch_kind_t::address)
            {
                return reinterpret_cast<uintptr_t>(at);
            }
            if (row.kind != batch_kind_t::loaded)
            {
                return _bound_short(row, at);
            }
            uint64_t bits = 0;
            switch (row.size)
            {
            case 1:
                bits = *at;
                break;
            case 2:
            {
                uint16_t value = 0;
                memcpy(&value, at, sizeof(value));
                bits = value;
                break;
            }
            case 4:
            {
                uint32_t value = 0;
                memcpy(&value, at, sizeof(value));
                bits = value;
                break;
            }
            default:
                memcpy(&bits, at, sizeof(bits));
                break;
            }
            return static_cast<uint64_t>(static_cast<int64_t>(bits << row.sign) >> row.sign); // as `_load_field` has them
        }

        // The turn of a batch that is `plain` (`_make_rows`), as `_next_element` does it: a leaf, with no call and no
        // register saved. Whatever is more than the next element's own rows is that routine's, reached with nothing
        // changed yet: the last element's end, the budget, an interrupt, and memory that no longer stands where the
        // element before had its own.
        static const uint32_t *_next_plainly(context_t *context)
        {
            batch_t *batch = context->entry->batch;
            frame_t *frame = &context->frames[context->entry->first_frame];
            const uint32_t element = batch->element + 1;
            const bool stands = batch->memory == 0 || (context->used + batch->memory <= context->chunks[context->chunk].size && frame->memory == context->chunks[context->chunk].bytes + context->used);
            if (element == batch->count || context->steps >= _step_limit(context) || !stands) [[unlikely]]
            {
                return _next_element(context);
            }
            uint64_t *registers = context->registers + frame->base;
            for (const batch_row_t *row = batch->given, *end = row + batch->given_count; row != end; row++)
            {
                _give_plainly(row->from + uint64_t{element - 1} * row->stride, row->size, registers[row->at]);
            }
            batch->element = element;
            context->steps++;
            context->used += batch->memory;
            if constexpr (_POISONS_CHUNKS)
            {
                core::unpoison(frame->memory, static_cast<size_t>(batch->memory));
            }
            _zero_counted(*batch->callee, frame->memory);
            for (const batch_row_t *row = batch->bound, *end = row + batch->bound_count; row != end; row++)
            {
                registers[row->at] = _bound_plainly(*row, row->from + uint64_t{element} * row->stride);
            }
            _poison(registers, batch->callee->parameter_count, batch->callee->frame_size);
            return batch->callee->code;
        }
#endif

        // What each turn of a batch does, from its first element's registers as `_take_values` left them: `rows` has
        // room for a row a value and one more for each that is written.
        static void _make_rows(const context_t *context, const entered_t &entered, const argument_t *values, uint32_t base, batch_row_t *rows, batch_t *batch)
        {
            const bytecode::entry_callee_t &callee = *entered.callee;
            batch_row_t *given = rows;
            batch->given = given;
            batch_row_t *bound = rows + callee.written_count;
            batch->bound = bound;
            uint32_t line = context->entry->made + context->entry->kept; // of what is the element's own, as `_take_own` put it there
            bool plain = !context->relocate_at_every_call;
            for (uint32_t at = 0; at < callee.parameter_count + callee.declared_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                const uint32_t stride = batch->spans[at].stride;
                bool scalar = place.record == bytecode::NO_RECORD;
                bool looked_at = place.checked && !place.result && stride != 0;
                batch_row_t row = {.from = static_cast<uint8_t *>(const_cast<void *>(values[at].address)), .bits = context->registers[base + place.at], .stride = stride, .size = values[at].size, .value = at, .form = looked_at ? place.form : bytecode::NO_TYPE_FORM, .record = bytecode::NO_RECORD, .line = 0, .kept = nullptr, .type = place.type, .kind = batch_kind_t::same, .at = place.at, .sign = 0};
                row.sign = scalar && bytecode::is_signed(place.type) ? static_cast<uint8_t>(64 - 8 * row.size) : uint8_t{0};
                bool text = values[at].kind == argument_kind_t::text;
                bool owns = !place.result && place.counted && (text || place.mode == bytecode::parameter_mode_t::value);
                row.line = owns ? line++ : 0;
                if (place.result && place.counted)
                {
                    batch_row_t gives = row;
                    gives.kept = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(row.bits));
                    plain = false;
                    given[batch->given_count++] = gives;
                    row.from = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(row.bits)); // the context's, one after the other
                    row.stride = row.size;
                }
                if (scalar && place.writes)
                {
                    batch_row_t gives = row;
                    gives.at = place.result ? place.at : place.back;
                    given[batch->given_count++] = gives;
                }
                if (scalar && place.result)
                {
                    continue; // no register of the function's before it returns
                }
                bool asks = false; // each element whose it is
                if (stride != 0 || (scalar && place.writes))
                {
                    bool copied = !scalar && !place.result && place.mode == bytecode::parameter_mode_t::value;
                    row.kind = scalar ? batch_kind_t::loaded : text ? batch_kind_t::text : !copied ? batch_kind_t::address : place.counted ? batch_kind_t::counted : row.size - 8 <= 8 ? batch_kind_t::copied_short : batch_kind_t::copied;
                    row.record = place.counted && !place.result && !text ? place.record : bytecode::NO_RECORD;
                    asks = row.record != bytecode::NO_RECORD && _asks_program(context->program, row.record);
                }
                batch->looks = batch->looks || row.form != bytecode::NO_TYPE_FORM || asks || row.kind == batch_kind_t::text;
                batch->takes = batch->takes || row.kind == batch_kind_t::counted || row.kind == batch_kind_t::text;
                plain = plain && row.kind != batch_kind_t::copied; // by a call, for as many bytes as it has
                bound[batch->bound_count++] = row;
            }
            if (entered.captures != nullptr) // the same for each, in a register the function may have used for more
            {
                bound[batch->bound_count++] = {.from = nullptr, .bits = reinterpret_cast<uintptr_t>(entered.captures), .stride = 0, .size = 0, .value = UINT32_MAX, .form = bytecode::NO_TYPE_FORM, .record = bytecode::NO_RECORD, .line = 0, .kept = nullptr, .type = bytecode::type_t::address, .kind = batch_kind_t::same, .at = static_cast<uint8_t>(callee.captures), .sign = 0};
            }
            batch->callee = &bytecode::callee(context->program, entered.function);
            batch->memory = bytecode::place_aligned(batch->callee->memory_size);
            batch->next = PYCO_SCRIPT_VM_TURN(plain && !batch->looks && !batch->takes);
        }

        ran_t enter_batch(context_t *context, const bytecode::verified_program_t *verified, const entered_t &entered, const argument_t *values, const batch_value_t *spans, uint32_t count, const allocator_t *run_allocator, uint64_t step_budget, const refusing_t &refusing)
        {
            const bytecode::entry_callee_t &callee = *entered.callee;
            PYCO_SCRIPT_ASSERT(count > 0, "a batch of none runs nothing (the API answers it)");
            entry_t entry;
            if (!_begin_entry(context, &entry, &callee, values, step_budget))
            {
                return ran_t::busy;
            }
            entry.function = entered.function;
            batch_t batch = {.next = _next_element, .spans = spans, .count = count, .element = 0, .given = nullptr, .given_count = 0, .bound = nullptr, .bound_count = 0, .looks = false, .takes = false, .callee = nullptr, .memory = 0, .wrong = 0};
            entry.batch = &batch;
            uint32_t base = 0;
            uint8_t *own = nullptr;
            const uint64_t rows = bytecode::place_aligned(sizeof(batch_row_t) * (uint64_t{callee.parameter_count} + callee.declared_count + callee.written_count + 1));
            ran_t ran = _open_entry(context, verified, entered.function, run_allocator, callee.own_size + rows, &own, &base);
            if (ran == ran_t::returned && !_take_values(context, entered, values, base, own))
            {
                ran = _entry_trapped(context, verified, entered.function, bytecode::trap_t::out_of_memory);
            }
            if (ran == ran_t::returned)
            {
                _make_rows(context, entered, values, base, reinterpret_cast<batch_row_t *>(own + callee.own_size), &batch);
                ran = _run_open(context, base, nullptr);
            }
            if (ran == ran_t::refused)
            {
                refusing.say(refusing.asked, batch.wrong, batch.element);
            }
            _end_entry(context, verified, ran); // what holds a count its host has already, each element's as it ended
            return ran;
        }

#if !PYCO_SCRIPT_VM_CHARGING
        static void _begin_standing(_standing_t *standing, const bytecode::verified_program_t *program, uint32_t record, const uint8_t *at)
        {
            standing->program = program;
            standing->walk[0] = {.at = const_cast<uint8_t *>(at), .type = record, .next = 0};
            standing->depth = 1;
        }

        static bool _next_standing(_standing_t *standing, uint64_t *word, bytecode::record_kind_t *kind)
        {
            while (standing->depth > 0)
            {
                _count_entry_t &top = standing->walk[standing->depth - 1];
                if (!bytecode::record_counted(standing->program, top.type))
                {
                    standing->depth--;
                    continue;
                }
                const bytecode::record_t row = bytecode::record(bytecode::program(standing->program), top.type);
                switch (row.kind)
                {
                case bytecode::record_kind_t::string:
                case bytecode::record_kind_t::array:
                case bytecode::record_kind_t::map:
                case bytecode::record_kind_t::interface: // its block's word is its first
                    memcpy(word, top.at, sizeof(*word));
                    *kind = row.kind;
                    standing->record = top.type;
                    standing->depth--;
                    if (*word != 0)
                    {
                        return true;
                    }
                    continue;
                case bytecode::record_kind_t::span:
                case bytecode::record_kind_t::function:
                    standing->depth--; // counted nowhere
                    continue;
                case bytecode::record_kind_t::optional: // an empty one's value is zero
                    top = {.at = top.at, .type = row.fields.data[0] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                case bytecode::record_kind_t::enumeration:
                {
                    uint32_t tag = 0;
                    memcpy(&tag, top.at, sizeof(tag));
                    top = {.at = top.at + bytecode::field_offset(standing->program, top.type, tag), .type = row.fields.data[tag] - bytecode::RECORD_BASE, .next = 0};
                    continue;
                }
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                case bytecode::record_kind_t::fixed:
                    break; // its fields, below
                }
                bool fixed = row.kind == bytecode::record_kind_t::fixed;
                if (top.next == (fixed ? row.length : row.fields.count))
                {
                    standing->depth--;
                    continue;
                }
                uint32_t field = top.next++;
                uint32_t type = row.fields.data[fixed ? 0 : field];
                if (type >= bytecode::TYPE_COUNT)
                {
                    uint64_t at = fixed ? uint64_t{field} * _stride(standing->program, type) : bytecode::field_offset(standing->program, top.type, field);
                    standing->walk[standing->depth++] = {.at = top.at + at, .type = type - bytecode::RECORD_BASE, .next = 0};
                }
            }
            return false;
        }

        static bool _next_listed(const context_t *context, _listed_t *listed, uint64_t *word, bytecode::record_kind_t *kind)
        {
            while (listed->within || listed->index < context->made_count)
            {
                if (listed->within)
                {
                    if (_next_standing(&listed->standing, word, kind))
                    {
                        return true;
                    }
                    listed->within = false;
                    continue;
                }
                const made_t &made = context->made[listed->index];
                switch (made.kind)
                {
                case made_kind_t::string:
                case made_kind_t::array:
                case made_kind_t::map:
                    listed->index++;
                    *word = made.word;
                    *kind = made.kind == made_kind_t::string ? bytecode::record_kind_t::string : made.kind == made_kind_t::array ? bytecode::record_kind_t::array : bytecode::record_kind_t::map;
                    return true;
                case made_kind_t::copy:
                    listed->index++;
                    break;
                case made_kind_t::record:
                case made_kind_t::value:
                    listed->index++;
                    listed->within = true;
                    _begin_standing(&listed->standing, made.program, made.size, reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(made.word)));
                    break;
                case made_kind_t::elements:
                {
                    const bytecode::array_header_t *held = _array(made.word);
                    listed->within = listed->element < held->length;
                    if (listed->within)
                    {
                        _begin_standing(&listed->standing, made.program, held->element - bytecode::RECORD_BASE, held->elements + uint64_t{listed->element} * _stride(made.program, held->element));
                        listed->element++;
                        break;
                    }
                    listed->index++;
                    listed->element = 0;
                    break;
                }
                }
            }
            return false;
        }

        static bool _next_lent(const context_t *context, const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, _lent_t *lent, uint64_t *word, bytecode::record_kind_t *kind)
        {
            if (lent->lone != 0)
            {
                *word = lent->lone;
                *kind = bytecode::record_kind_t::string;
                lent->owned = true;
                return lent->index++ == 0;
            }
            while (lent->within || lent->index < callee.parameter_count)
            {
                if (lent->within)
                {
                    if (_next_standing(&lent->standing, word, kind))
                    {
                        return true;
                    }
                    lent->within = false;
                    continue;
                }
                const bytecode::host_place_t &place = callee.places[lent->index];
                lent->owned = given.values[lent->index].kind == argument_kind_t::owned;
                const elements_t elements = place.writes && place.counted ? elements_given(program, place, given, lent->index) : elements_t{};
                bool asked = lent->element < elements.count && _may_be_read(program, elements, lent->element);
                const uint64_t size = asked ? (elements.count - 1) * elements.stride + _stride(program, elements.type) : 0;
                asked = asked && (context->entry == nullptr || (lent->owned && (lent->element > 0 || !is_lent_on(context, context->program, elements.first, size))));
                if (!asked)
                {
                    lent->index++;
                    lent->element = 0;
                    continue;
                }
                _begin_standing(&lent->standing, program, elements.type - bytecode::RECORD_BASE, elements.first + uint64_t{lent->element} * elements.stride);
                lent->element++;
                lent->within = true;
            }
            return false;
        }

        // A word as it is looked for, what it names with it in the bits every block's alignment leaves, so a word kept
        // past its time is not taken for a block of another kind that stands there now.
        static uint64_t _keyed(uint64_t word, bytecode::record_kind_t kind)
        {
            return word | (kind == bytecode::record_kind_t::string ? 0u : kind == bytecode::record_kind_t::array ? 1u : kind == bytecode::record_kind_t::map ? 2u : 3u);
        }

        // How many counts the list has itself of the block that `key` names.
        static uint32_t _listed_count(const context_t *context, _counts_t *counts, uint64_t key)
        {
            uint64_t held = 0;
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            if (!counts->whole && counts->looked > _LOOKED_MOST)
            {
                counts->whole = true;
                _listed_t listed = {};
                while (counts->whole && _next_listed(context, &listed, &held, &kind))
                {
                    const uint32_t *known = core::find(&counts->words, _keyed(held, kind));
                    counts->whole = core::insert(&counts->words, _keyed(held, kind), known != nullptr ? *known + 1 : 1);
                }
                counts->looked = counts->whole ? counts->looked : 0; // refused, so one by one for as long again
                if (!counts->whole)
                {
                    core::clear(&counts->words);
                }
            }
            if (counts->whole)
            {
                const uint32_t *known = core::find(&counts->words, key);
                return known != nullptr ? *known : 0;
            }
            uint32_t count = 0;
            _listed_t listed = {};
            while (_next_listed(context, &listed, &held, &kind))
            {
                count += _keyed(held, kind) == key ? 1 : 0;
                counts->looked++;
            }
            return count;
        }

        // A block's first word is its count, a program's with the one no copy changes (STRING_PROGRAMS and the
        // others').
        static uint32_t _count_of(uint64_t word)
        {
            uint32_t count = 0;
            memcpy(&count, reinterpret_cast<const void *>(static_cast<uintptr_t>(word)), sizeof(count));
            return count == _PROGRAMS_COUNT ? count : _holders(count);
        }

        // A block entered once, however many hold it, where it may hold others. False when an allocator refuses.
        static bool _reach(_reach_t *reach, const bytecode::verified_program_t *program, uint64_t word, bytecode::record_kind_t kind)
        {
            if (kind == bytecode::record_kind_t::string || _count_of(word) == bytecode::ARRAY_PROGRAMS || core::find(&reach->entered, word) != nullptr)
            {
                return true;
            }
            const _reached_t reached = {.program = program, .word = word, .kind = kind};
            return core::insert(&reach->entered, word, uint32_t{1}) && core::push(&reach->waiting, reached);
        }

        // The words that stand in one value of `type` met: each counted where it is looked for, and its block entered.
        static bool _meet(_reach_t *reach, const bytecode::verified_program_t *program, uint32_t type, const uint8_t *at)
        {
            if (type < bytecode::TYPE_COUNT)
            {
                return true;
            }
            _standing_t standing;
            _begin_standing(&standing, program, type - bytecode::RECORD_BASE, at);
            uint64_t word = 0;
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            bool kept = true;
            while (kept && _next_standing(&standing, &word, &kind))
            {
                uint32_t *met = core::find(reach->wanted, _keyed(word, kind));
                if (met != nullptr)
                {
                    *met += 1;
                }
                kept = _reach(reach, program, word, kind);
            }
            return kept;
        }

        // One value of `type` in a block that is reached: held to the memory asked for, and its words met.
        static bool _meet_held(_reach_t *reach, const bytecode::verified_program_t *program, uint32_t type, const uint8_t *at)
        {
            reach->found = reach->found || (reach->from < at + _stride(program, type) && at < reach->to);
            return _meet(reach, program, type, at);
        }

        // The blocks that wait read, each once, with all they reach; false when the context's allocator refuses.
        static bool _read_waiting(_reach_t *reach)
        {
            bool kept = true;
            while (kept && reach->waiting.count > 0)
            {
                const _reached_t block = reach->waiting.data[--reach->waiting.count];
                if (block.kind == bytecode::record_kind_t::array)
                {
                    const bytecode::array_header_t *array = _array(block.word);
                    bool counted = _element_counted(block.program, array->element);
                    reach->found = reach->found || (reach->from < array->elements + uint64_t{array->length} * _stride(block.program, array->element) && array->elements < reach->to);
                    for (uint32_t index = 0; counted && index < array->length && kept; index++)
                    {
                        kept = _meet(reach, block.program, array->element, array->elements + uint64_t{index} * _stride(block.program, array->element));
                    }
                }
                else if (block.kind == bytecode::record_kind_t::map)
                {
                    uint64_t position = 0;
                    const uint8_t *key = nullptr;
                    const uint8_t *value = nullptr;
                    while (kept && next_entry(block.word, &position, &key, &value))
                    {
                        kept = _meet_held(reach, block.program, _map(block.word)->key, key) && _meet_held(reach, block.program, _map(block.word)->value, value);
                    }
                }
                else
                {
                    const uint8_t *at = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(block.word));
                    kept = _meet_held(reach, block.program, reinterpret_cast<const bytecode::interface_block_t *>(at)->held, at + bytecode::INTERFACE_VALUE_OFFSET);
                }
            }
            return kept;
        }

        bool is_reached(const context_t *context, const bytecode::verified_program_t *program, const elements_t &elements, const uint8_t *from, const uint8_t *to)
        {
            core::hash_map_t<uint64_t, uint32_t> none = {.allocator = context->allocator};
            _reach_t reach = {.wanted = &none, .entered = {.allocator = context->allocator}, .waiting = {.allocator = context->allocator}, .from = from, .to = to, .found = false};
            bool kept = true;
            for (uint64_t index = 0; index < elements.count && kept && !reach.found && _may_be_read(program, elements, index); index++)
            {
                kept = _meet(&reach, program, elements.type, elements.first + index * elements.stride) && _read_waiting(&reach);
            }
            core::destroy(&reach.entered);
            core::destroy(&reach.waiting);
            core::destroy(&none);
            return reach.found;
        }

        // How often each word of `wanted` stands in what the list's arrays, maps and interface values hold, to any
        // depth, each block of theirs read once. False when the context's allocator refuses.
        static bool _count_reach(const context_t *context, core::hash_map_t<uint64_t, uint32_t> *wanted)
        {
            _reach_t reach = {.wanted = wanted, .entered = {.allocator = context->allocator}, .waiting = {.allocator = context->allocator}, .from = nullptr, .to = nullptr, .found = false};
            bool kept = true;
            _listed_t listed = {};
            uint64_t word = 0;
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            while (kept && _next_listed(context, &listed, &word, &kind))
            {
                // Its program is that of the thing the word stood in, the one before `index` where that has moved on.
                const made_t &made = context->made[listed.within && listed.element > 0 ? listed.index : listed.index - 1];
                kept = _reach(&reach, made.program, word, kind);
            }
            kept = kept && _read_waiting(&reach);
            core::destroy(&reach.entered);
            core::destroy(&reach.waiting);
            return kept;
        }

        // Whether the block that `word` names, where a value of `record` stands, is another program's.
        static bool _is_anothers_block(const bytecode::verified_program_t *program, uint32_t record, uint64_t word)
        {
            const bytecode::record_t row = bytecode::record(bytecode::program(program), record);
            if (word == 0 || row.kind == bytecode::record_kind_t::interface) // whose table was tested (T4)
            {
                return false;
            }
            if (_count_of(word) == bytecode::STRING_PROGRAMS)
            {
                return !bytecode::is_programs(program, word);
            }
            if (row.kind == bytecode::record_kind_t::map)
            {
                return _map(word)->key != row.fields.data[0] || _map(word)->value != row.fields.data[1];
            }
            return row.kind == bytecode::record_kind_t::array && _array(word)->element != row.fields.data[0];
        }

        bool is_anothers(const bytecode::verified_program_t *program, uint32_t type, const uint8_t *at, bytecode::record_kind_t *kind)
        {
            if (type < bytecode::TYPE_COUNT || !bytecode::record_counted(program, type - bytecode::RECORD_BASE))
            {
                return false;
            }
            *kind = bytecode::record(bytecode::program(program), type - bytecode::RECORD_BASE).kind;
            bool anothers = false;
            if (_asks_program(program, type - bytecode::RECORD_BASE))
            {
                _standing_t standing;
                _begin_standing(&standing, program, type - bytecode::RECORD_BASE, at);
                uint64_t word = 0;
                while (!anothers && _next_standing(&standing, &word, kind))
                {
                    anothers = _is_anothers_block(program, standing.record, word);
                }
            }
            return anothers;
        }

        bool is_given_anothers(const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, uint32_t *index, bytecode::record_kind_t *kind)
        {
            for (uint32_t at = 0; at < callee.parameter_count; at++)
            {
                const bytecode::host_place_t &place = callee.places[at];
                if (!place.counted)
                {
                    continue;
                }
                *index = at;
                const elements_t elements = elements_given(program, place, given, at);
                const uint64_t looked_at = _is_span(program, place) ? (PYCO_SCRIPT_ASSERTS != 0 ? elements.count : 0) : elements.count > 0 ? 1 : 0;
                for (uint64_t which = 0; which < looked_at; which++)
                {
                    if (is_anothers(program, elements.type, elements.first + which * elements.stride, kind))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        // How the word an entry is lent is held, `listed` of its counts the list's own and `reached` those of what the
        // list holds.
        static held_t _held_as(const bytecode::verified_program_t *program, bool owned, uint64_t word, uint32_t listed, uint32_t reached)
        {
            if (!owned)
            {
                return listed > 0 || reached > 0 || bytecode::is_programs(program, word) ? held_t::right : held_t::foreign;
            }
            uint32_t count = _count_of(word);
            return count != bytecode::STRING_PROGRAMS && count <= listed + reached ? held_t::borrowed : held_t::right;
        }

        // Where the counted words of a value of `record` stand, from its start on, when each stands at one place
        // whatever the value: its count, or UINT32_MAX for more than `_FLAT_MOST` of them, and for a type that holds
        // one in an optional or a case, which may have none there.
        constexpr uint32_t _FLAT_MOST = 16;
        static uint32_t _flat_words(const bytecode::verified_program_t *program, uint32_t record, uint32_t *places)
        {
            _count_entry_t walk[_RECORD_WALK];
            uint32_t depth = 1;
            uint32_t count = 0;
            walk[0] = {.at = nullptr, .type = record, .next = 0};
            while (depth > 0)
            {
                _count_entry_t &top = walk[depth - 1];
                const bytecode::record_t row = bytecode::record(bytecode::program(program), top.type);
                const uint32_t place = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(top.at));
                switch (row.kind)
                {
                case bytecode::record_kind_t::string:
                case bytecode::record_kind_t::array:
                case bytecode::record_kind_t::map:
                case bytecode::record_kind_t::interface:
                    if (count == _FLAT_MOST)
                    {
                        return UINT32_MAX;
                    }
                    places[count++] = place;
                    depth--;
                    continue;
                case bytecode::record_kind_t::optional:
                case bytecode::record_kind_t::enumeration:
                    return UINT32_MAX;
                case bytecode::record_kind_t::span:
                case bytecode::record_kind_t::function:
                    depth--; // counted nowhere
                    continue;
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                case bytecode::record_kind_t::fixed:
                    break;
                }
                bool fixed = row.kind == bytecode::record_kind_t::fixed;
                if (top.next == (fixed ? row.length : row.fields.count))
                {
                    depth--;
                    continue;
                }
                const uint32_t field = top.next++;
                const uint32_t type = row.fields.data[fixed ? 0 : field];
                if (type >= bytecode::TYPE_COUNT && bytecode::record_counted(program, type - bytecode::RECORD_BASE))
                {
                    const uint64_t at = place + (fixed ? uint64_t{field} * _stride(program, type) : uint64_t{bytecode::field_offset(program, top.type, field)});
                    walk[depth++] = {.at = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(at)), .type = type - bytecode::RECORD_BASE, .next = 0};
                }
                else if (fixed)
                {
                    top.next = row.length; // nothing in any element of it
                }
            }
            return count;
        }

        // Whether no word of what an entry is lent as the host's own is one of the list's, seen by a few compares each:
        // the list's words few, and the types flat. False where it can't say so, and the walks below do. A frame's
        // thousand states are asked beside what its last entry gave.
        static bool _is_certain(const context_t *context, const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given)
        {
            constexpr uint32_t FEW = 8;
            uint64_t few[FEW] = {};
            uint32_t listed = 0;
            _listed_t list = {};
            uint64_t word = 0;
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            while (_next_listed(context, &list, &word, &kind))
            {
                if (listed == FEW)
                {
                    return false;
                }
                few[listed++] = word;
            }
            bool certain = true;
            for (uint32_t index = 0; index < callee.parameter_count && certain; index++)
            {
                const bytecode::host_place_t &place = callee.places[index];
                if (!place.writes || !place.counted)
                {
                    continue;
                }
                const elements_t elements = elements_given(program, place, given, index);
                uint32_t places[_FLAT_MOST] = {};
                const uint32_t words = given.values[index].kind == argument_kind_t::owned ? _flat_words(program, elements.type - bytecode::RECORD_BASE, places) : UINT32_MAX;
                certain = words != UINT32_MAX;
                for (uint64_t element = 0; element < elements.count && certain; element++)
                {
                    const uint8_t *at = elements.first + element * elements.stride;
                    uint32_t met = 0;
                    for (uint32_t which = 0; which < words; which++)
                    {
                        const uint64_t held = _word_at(at + places[which]);
                        for (uint32_t one = 0; one < listed; one++)
                        {
                            met += held == few[one] ? 1 : 0;
                        }
                    }
                    certain = met == 0;
                }
            }
            return certain;
        }

        // What `held_by` says, or where `lone` isn't 0 of that string.
        static held_t _held(const context_t *context, const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, uint64_t lone, uint32_t *index, bytecode::record_kind_t *kind)
        {
            // With nothing on the list no count is the context's alone, so whatever is `owned` is, unread: most calls
            // of a frame, whose states may be thousands.
            bool owned = context->made_count == 0;
            for (uint32_t at = 0; at < callee.parameter_count && owned; at++)
            {
                owned = !callee.places[at].writes || !callee.places[at].counted || given.values[at].kind == argument_kind_t::owned;
            }
            // Asserts ask besides what the list reaches, below, and that these compares said the same of it.
            const bool certain = owned || (lone == 0 && _is_certain(context, program, callee, given));
            if (owned || (certain && PYCO_SCRIPT_ASSERTS == 0))
            {
                return held_t::right;
            }
            // By the list itself first. What it doesn't hold it may still reach, through an array, a map or an
            // interface value it does: looked for in one walk of all of them, for a `value` in every build, and for
            // what is `owned` with asserts alone, since a state is lent every frame and what a last entry gave may be
            // large (AQ722).
            _counts_t counts = {.words = {.allocator = context->allocator}, .looked = 0, .whole = false};
            core::hash_map_t<uint64_t, uint32_t> wanted = {.allocator = context->allocator};
            held_t held = held_t::right;
            uint64_t word = 0;
            bool walked = false;
            bool needed = false; // by a `value`
            for (uint32_t turn = 0; turn < 2 && held == held_t::right; turn++)
            {
                _lent_t lent = {};
                lent.lone = lone;
                while (held == held_t::right && _next_lent(context, program, callee, given, &lent, &word, kind))
                {
                    const uint64_t key = _keyed(word, *kind);
                    uint32_t listed = _listed_count(context, &counts, key);
                    const uint32_t *reached = walked ? core::find(&wanted, key) : nullptr;
                    held_t now = _held_as(program, lent.owned, word, listed, reached != nullptr ? *reached : 0);
                    PYCO_SCRIPT_ASSERT(!certain || listed == 0, "a word that is on the list isn't certain to be the host's own");
                    bool looked_for = !walked && (lent.owned ? PYCO_SCRIPT_ASSERTS != 0 && context->made_count > 0 && now == held_t::right : now == held_t::foreign);
                    held = looked_for ? held_t::right : now;
                    // A check that asserts alone make is left out where there is no memory for it.
                    held = looked_for && !core::insert(&wanted, key, uint32_t{0}) && !lent.owned ? held_t::unknown : held;
                    needed = needed || (looked_for && !lent.owned);
                    *index = lent.index;
                }
                if (wanted.count == 0 || held != held_t::right || walked)
                {
                    break;
                }
                walked = _count_reach(context, &wanted);
                if (!walked)
                {
                    held = needed ? held_t::unknown : held_t::right;
                    break;
                }
            }
            core::destroy(&counts.words);
            core::destroy(&wanted);
            return held;
        }

        held_t held_by(const context_t *context, const bytecode::verified_program_t *program, const bytecode::entry_callee_t &callee, const given_t &given, uint32_t *index, bytecode::record_kind_t *kind)
        {
            return _held(context, program, callee, given, 0, index, kind);
        }

        held_t string_held(const context_t *context, uint64_t word)
        {
            uint32_t index = 0;
            bytecode::record_kind_t kind = bytecode::record_kind_t::string;
            return word == 0 ? held_t::right : _held(context, nullptr, {}, {}, word, &index, &kind);
        }

        void retain_value(const bytecode::verified_program_t *program, uint32_t record, uint8_t *at)
        {
            context_t standing = {}; // whose types they are is all that is asked of it
            standing.program = program;
            _count_record(&standing, record, at, _counting_t::retain);
        }

        bool renew_value(context_t *context, const bytecode::verified_program_t *program, uint32_t record, uint8_t *at)
        {
            const bytecode::verified_program_t *standing = context->program;
            context->program = program;
            const bool made = _renew(context, bytecode::RECORD_BASE + record, at, 1, context->allocator);
            context->program = standing;
            return made;
        }

        void release_value(context_t *context, const bytecode::verified_program_t *program, uint32_t record, uint8_t *at)
        {
            const _making_t standing = {.program = context->program, .run_allocator = context->run_allocator};
            context->program = program;
            context->run_allocator = context->allocator;
            _count_record(context, record, at, _counting_t::release);
            _end_making(context, standing);
            memset(at, 0, static_cast<size_t>(bytecode::record_layout(program, record).size));
        }

        void write_constant(const bytecode::verified_program_t *program, uint32_t constant, uint8_t *at)
        {
            _copy_constant(program, constant, at);
            uint32_t record = bytecode::memory_constant(program, constant).record;
            if (bytecode::record_counted(program, record))
            {
                context_t standing = {}; // whose constants they are is all that is asked of it
                standing.program = program;
                _count_record(&standing, record, at, _counting_t::translate);
            }
        }

        uint64_t new_string(context_t *context, const char *bytes, uint32_t length)
        {
            const _making_t standing = {.program = context->program, .run_allocator = context->run_allocator};
            context->run_allocator = context->allocator;
            uint64_t made = _new_text(context, length, length);
            _end_making(context, standing);
            if (made != 0)
            {
                memcpy(_text(made) + 1, bytes, length);
            }
            return made;
        }

        void release_string(context_t *context, uint64_t word)
        {
            const _making_t standing = {.program = context->program, .run_allocator = context->run_allocator};
            context->run_allocator = context->allocator;
            _release_text(context, word);
            _end_making(context, standing);
        }

        void release_results(context_t *context)
        {
            PYCO_SCRIPT_ASSERT(context->entry == nullptr, "no entry running");
            release_made(context, 0);
            forget_report(context);
        }
#endif

        void release_area(const context_t *context, uint32_t record, uint8_t *area)
        {
            _count_record(context, record, area, _counting_t::release);
            memset(area, 0, bytecode::record_layout(context->program, record).size);
        }

        uint32_t call_offset(const context_t *context, const bytecode::verified_program_t *program, uint32_t frame)
        {
            PYCO_SCRIPT_ASSERT(frame < context->frame_count || frame - context->trap_first < context->trap_frames, "a frame that stands, or one of the report's");
            const frame_t &called = context->frames[frame];
            if (called.call == nullptr)
            {
                return bytecode::NO_OFFSET;
            }
            bytecode::function_t caller = bytecode::function(bytecode::program(program), context->frames[frame - 1].function);
            return static_cast<uint32_t>(called.call - caller.code.data);
        }

        // The place of an inlined call of the function that the frame `frame` runs, `call`, counted from 1: where it
        // was called, in the function whose rows hold it.
        static trap_place_t _place_of_call(const bytecode::program_t *program, uint32_t frame, uint32_t function, uint32_t call)
        {
            const bytecode::function_t running = bytecode::function(program, function);
            const bytecode::inlined_call_t &row = running.inlined.data[call - 1];
            return {.frame = frame, .function = row.around == 0 ? function : running.inlined.data[row.around - 1].callee, .offset = row.offset, .call = row.around, .range = row.range, .position = row.position};
        }

        // The place of the row at `offset` in the code of `function`, which the frame `frame` runs.
        static trap_place_t _place_of_row(const bytecode::program_t *program, uint32_t frame, uint32_t function, uint32_t offset)
        {
            const bytecode::function_t running = bytecode::function(program, function);
            trap_place_t place = {.frame = frame, .function = function, .offset = offset, .call = bytecode::inlined_at(running, offset), .range = {}, .position = {}};
            place.function = place.call == 0 ? function : running.inlined.data[place.call - 1].callee;
            PYCO_SCRIPT_UNUSED(bytecode::debug_range(program, function, offset, &place.range) && bytecode::debug_position(program, function, offset, &place.position));
            return place;
        }

        // From a place to that of the call it was reached by (plans/008-speed 03 T3): an inlined one's, or the
        // caller's. False at an entry's own function, which stands.
        static bool _step_out(const context_t *context, const bytecode::verified_program_t *verified, trap_place_t *place)
        {
            const bytecode::program_t *program = bytecode::program(verified);
            const frame_t &frame = context->frames[place->frame];
            if (place->call == 0 && frame.call == nullptr)
            {
                return false;
            }
            *place = place->call != 0 ? _place_of_call(program, place->frame, frame.function, place->call)
                                      : _place_of_row(program, place->frame - 1, context->frames[place->frame - 1].function, call_offset(context, verified, place->frame));
            return true;
        }

        // `place`, or that of the innermost call out of a function that has a source.
        static trap_place_t _sourced(const context_t *context, const bytecode::verified_program_t *verified, trap_place_t place)
        {
            // A trap's walk alone reads it, so no handler's code holds it (plans/006-abstraction 01 R24). Each function
            // without a source gives way to its caller's call, at its offset and its range, but an entry's own, which a
            // built-in's or a host's function's is where a script gave its host one (007-boundary 04-3).
            while (bytecode::function(bytecode::program(verified), place.function).no_source && _step_out(context, verified, &place))
            {
            }
            return place;
        }

        // Where the last entry trapped: at its function's name before its first row, at a row, or at an inlined call.
        static trap_place_t _trapped_at(const context_t *context)
        {
            const bytecode::program_t *program = bytecode::program(context->trap_program);
            const uint32_t frame = context->trap_first + context->trap_frames - 1;
            if (context->trap_at_entry)
            {
                return {.frame = frame, .function = context->trap_function, .offset = 0, .call = 0, .range = context->trap_range, .position = bytecode::has_debug(program) ? bytecode::function(program, context->trap_function).name_position : bytecode::debug_position_t{}};
            }
            return context->trap_call != 0 ? _place_of_call(program, frame, context->trap_function, context->trap_call) : _place_of_row(program, frame, context->trap_function, context->trap_offset);
        }

        trap_place_t trap_place(const context_t *context)
        {
            return context->trap_at_entry ? _trapped_at(context) : _sourced(context, context->trap_program, _trapped_at(context)); // an entry's function has a source
        }

#if !PYCO_SCRIPT_VM_CHARGING
        trap_place_t host_call_place(const context_t *context)
        {
            PYCO_SCRIPT_ASSERT(context->host_call != nullptr, "a call of the host's in progress");
            const bytecode::program_t *program = bytecode::program(context->program);
            uint32_t function = context->frames[context->frame_count - 1].function;
            const uint32_t offset = static_cast<uint32_t>(context->host_call_at - bytecode::function(program, function).code.data);
            return _sourced(context, context->program, _place_of_row(program, context->frame_count - 1, function, offset));
        }

        trap_place_t trap_frame(const context_t *context, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < context->trap_told, "a frame of the report's");
            trap_place_t place = _trapped_at(context);
            if (context->trap_at_entry)
            {
                return place;
            }
            // The innermost of those that stand whose frames of the report reach it, then outward among its own.
            uint32_t low = context->trap_first;
            uint32_t high = place.frame;
            while (low < high)
            {
                const uint32_t middle = high - (high - low) / 2;
                if (context->frames[middle].told > index)
                {
                    low = middle;
                }
                else
                {
                    high = middle - 1;
                }
            }
            const bool innermost = low == place.frame;
            place = innermost ? place : _place_of_row(bytecode::program(context->trap_program), low, context->frames[low].function, call_offset(context, context->trap_program, low + 1));
            for (uint32_t left = index - (innermost ? 0 : context->frames[low + 1].told); left > 0; left--)
            {
                PYCO_SCRIPT_UNUSED(_step_out(context, context->trap_program, &place));
            }
            return place;
        }

        // ---- what the header's functions call inside a call of the host's (plans/007-boundary 02 Q1) ----------------

        bool set_message(context_t *context, core::string_view_t text)
        {
            _free_message(context);
            char *copied = text.length == 0 ? nullptr : static_cast<char *>(core::allocate(context->allocator, text.length, 1));
            if (text.length > 0 && copied == nullptr)
            {
                context->message_lost = true;
                return false;
            }
            if (text.length > 0)
            {
                memcpy(copied, text.data, text.length);
            }
            context->message = copied;
            context->message_length = text.length;
            context->has_message = true;
            return true;
        }

        // In the test mode, the stacks moved by each of these too, which a host's function calls: its pointer to its
        // arguments is good until then (Q2). What the library makes for itself moves none, since it holds the stacks'
        // own addresses (AQ734).
        static void _moved_under(context_t *context)
        {
            if (context->relocate_at_every_call && context->host_call != nullptr)
            {
                _move_stacks(context);
            }
        }

        bool make_string(context_t *context, const char *bytes, uint64_t length, uint64_t *word)
        {
            _moved_under(context);
            return _make_text(context, bytes, length, word);
        }

        static bool _made_array(context_t *context, const _making_t &standing, uint32_t form, const uint8_t *elements, uint64_t count, uint64_t stride, uint64_t *word)
        {
            const bytecode::verified_program_t *verified = context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            uint32_t record = bytecode::form_type(program, form) - bytecode::RECORD_BASE;
            PYCO_SCRIPT_ASSERT(bytecode::record(program, record).kind == bytecode::record_kind_t::array, "an array's form");
            uint32_t type = bytecode::record(program, record).fields.data[0];
            uint32_t element = bytecode::text_child(program, bytecode::text_form(program, form).first_child).form;
            uint64_t size = _stride(verified, type);
            if (count > bytecode::ARRAY_LENGTH_MAXIMUM)
            {
                return false;
            }
            for (uint64_t index = 0; index < count; index++)
            {
                bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
                if (!bytecode::value_holds(verified, element, elements + index * stride) || is_anothers(verified, type, elements + index * stride, &kind))
                {
                    return false;
                }
            }
            if (count == 0)
            {
                *word = 0;
                return true;
            }
            bytecode::array_header_t *made = _new_storage(context, type, count, count);
            if (made == nullptr)
            {
                return false;
            }
            for (uint64_t index = 0; index < count; index++)
            {
                memcpy(made->elements + index * size, elements + index * stride, static_cast<size_t>(size));
                PYCO_SCRIPT_UNUSED(bytecode::settle_value(verified, element, made->elements + index * size)); // found whole above
            }
            _count_elements(context, type, made->elements, static_cast<uint32_t>(count), _counting_t::retain);
            if (!_hold_made(context, standing, reinterpret_cast<uintptr_t>(made), made_kind_t::array) || !_renew(context, type, made->elements, static_cast<uint32_t>(count), PYCO_SCRIPT_VM_RUN_ALLOCATOR))
            {
                return false;
            }
            *word = reinterpret_cast<uintptr_t>(made);
            return true;
        }

        bool make_array(context_t *context, const bytecode::verified_program_t *program, uint32_t form, const uint8_t *elements, uint64_t count, uint64_t stride, uint64_t *word)
        {
            _moved_under(context);
            const _making_t standing = _begin_making(context, program);
            bool made = _made_array(context, standing, form, elements, count, stride, word);
            _end_making(context, standing);
            return made;
        }

        // A key's or a value's bits as a map's row takes them: a scalar's from its bytes, a record's its address.
        static uint64_t _part_operand(uint32_t type, const uint8_t *at)
        {
            return type < bytecode::TYPE_COUNT ? _load_field(at, static_cast<uint8_t>(type)) : reinterpret_cast<uintptr_t>(at);
        }

        // What a map that a host makes has taken: its entry of `key`, or where it is a copy of another map, null, each.
        static bool _renew_entries(context_t *context, bytecode::map_header_t *header, const uint8_t *key)
        {
            if (context->entry == nullptr || !_element_counted(context->program, header->value))
            {
                return true; // a key is of a type with an order or a hash, which none that is written by reference has
            }
            const uint64_t word = reinterpret_cast<uintptr_t>(header);
            const uint32_t first = key == nullptr ? 0 : _map_entry_of(context, word, header->key, key);
            const uint32_t end = key == nullptr ? header->used : first + 1;
            bool made = true;
            for (uint32_t which = first; which < end && made; which++)
            {
                uint8_t *entry = _map_entry(header, which);
                made = _stored_hash(entry) == bytecode::MAP_DEAD || _renew(context, header->value, _entry_value(header, entry), 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR);
            }
            return made;
        }

        static bool _inserted_entry(context_t *context, const _making_t &standing, uint32_t form, const uint8_t *key, const uint8_t *value, uint64_t *word)
        {
            const bytecode::verified_program_t *verified = context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            uint32_t record = bytecode::form_type(program, form) - bytecode::RECORD_BASE;
            uint32_t children = bytecode::text_form(program, form).first_child;
            const uint32_t forms[2] = {bytecode::text_child(program, children).form, bytecode::text_child(program, children + 1).form};
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            if (!bytecode::value_holds(verified, forms[0], key) || !bytecode::value_holds(verified, forms[1], value) || is_anothers(verified, bytecode::form_type(program, forms[0]), key, &kind) ||
                is_anothers(verified, bytecode::form_type(program, forms[1]), value, &kind))
            {
                return false;
            }
            // The map's own place in the call's list, or none where the call did not make it: then a count is taken, so
            // the insertion copies it and gives that count back. Its header says the place and the list confirms it,
            // since a map an earlier call made still says its own, so no insertion looks through the list, which holds
            // each key made too. A map in an outer call's part is that call's, which still names it by its word, and
            // one of another program's is that program's to release.
            uint32_t first = context->host_call == nullptr ? 0 : context->host_call->made;
            uint64_t slot = *word;
            uint32_t held = slot == 0 ? 0 : _map(slot)->made_at;
            bool own = held > first && held <= context->made_count && context->made[held - 1].kind == made_kind_t::map && context->made[held - 1].word == slot && context->made[held - 1].program == verified;
            if (!own && slot != 0)
            {
                _raise_count(&_map(slot)->count);
            }
            _map_types_t types = _map_types(context, record);
            if (_map_insert(context, reinterpret_cast<uint8_t *>(&slot), _part_operand(types.key, key), _part_operand(types.value, value), record) != bytecode::trap_t::none)
            {
                if (!own)
                {
                    _release_map(context, reinterpret_cast<uint8_t *>(&slot));
                }
                return false;
            }
            if (own)
            {
                context->made[held - 1].word = slot;
            }
            else if (!_hold_made(context, standing, slot, made_kind_t::map))
            {
                return false;
            }
            _map(slot)->made_at = own ? held : context->made_count; // a map no one else holds yet
            *word = slot;
            return _renew_entries(context, _map(slot), own ? key : nullptr);
        }

        bool insert_entry(context_t *context, const bytecode::verified_program_t *program, uint32_t form, const uint8_t *key, const uint8_t *value, uint64_t *word)
        {
            _moved_under(context);
            const _making_t standing = _begin_making(context, program);
            bool made = _inserted_entry(context, standing, form, key, value, word);
            _end_making(context, standing);
            return made;
        }

        bool give_string(host_call_t *call, uint32_t index, const char *bytes, uint64_t length)
        {
            context_t *context = call->context;
            _moved_under(context);
            uint64_t made = 0;
            const uint32_t stood = context->made_count;
            if (!_make_text(context, bytes, length, &made))
            {
                return false;
            }
            context->made_count = stood; // the script's from here on, by the one count that it was made with
            uint8_t *to = reinterpret_cast<uint8_t *>(arguments_of(call)[call->callee->places[call->callee->parameter_count + index].at]);
            const uint64_t before = _word_at(to);
            memcpy(to, &made, sizeof(made));
            _release_text(context, before);
            call->given[index / 64] |= uint64_t{1} << (index % 64);
            return true;
        }

        void give_record(host_call_t *call, uint32_t index, const uint8_t *value)
        {
            const bytecode::host_place_t *place = &call->callee->places[call->callee->parameter_count + index];
            uint8_t *to = reinterpret_cast<uint8_t *>(arguments_of(call)[place->at]);
            if (!place->counted)
            {
                // Bytes alone, any of which are a value where its form tests none, as `write_bytes` has it.
                memcpy(to, value, static_cast<size_t>(place->size));
                if (place->checked && !bytecode::settle_value(call->context->program, place->form, to))
                {
                    breach(call->context, breach_t::wrong_result, index);
                    return;
                }
                call->given[index / 64] |= uint64_t{1} << (index % 64);
                return;
            }
            const stored_t stored = store_value(call->context, place->form, to, value);
            if (stored == stored_t::refused)
            {
                call->raised = call->raised == 0 ? RAISED_OUT_OF_MEMORY : call->raised;
                return;
            }
            if (stored == stored_t::wrong)
            {
                breach(call->context, bytecode::value_holds(call->context->program, place->form, value) ? breach_t::anothers_result : breach_t::wrong_result, index);
                return;
            }
            call->given[index / 64] |= uint64_t{1} << (index % 64);
        }

        stored_t store_value(context_t *context, uint32_t form, uint8_t *to, const uint8_t *value)
        {
            // Held to its form before a count of it is taken: a tag picks what is counted.
            uint32_t type = bytecode::form_type(bytecode::program(context->program), form);
            bytecode::record_kind_t kind = bytecode::record_kind_t::structure;
            if (!bytecode::value_holds(context->program, form, value) || is_anothers(context->program, type, value, &kind))
            {
                return stored_t::wrong;
            }
            _put_part(context, type, to, value, true);
            PYCO_SCRIPT_UNUSED(bytecode::settle_value(context->program, form, to));
            return _renew(context, type, to, 1, PYCO_SCRIPT_VM_RUN_ALLOCATOR) ? stored_t::stored : stored_t::refused;
        }

        bool own_elements(context_t *context, uint32_t form, uint8_t *slot, uint8_t **elements)
        {
            const bytecode::program_t *program = bytecode::program(context->program);
            uint32_t length = _array_length(_word_at(slot));
            uint32_t element = bytecode::record(program, bytecode::form_type(program, form) - bytecode::RECORD_BASE).fields.data[0];
            bytecode::array_header_t *own = length == 0 ? nullptr : _unique(context, slot, element, length);
            if (own != nullptr)
            {
                _refer(&own->count); // the host's function writes through it until it returns
            }
            *elements = own == nullptr ? nullptr : own->elements;
            return length == 0 || own != nullptr;
        }

        bool next_entry(uint64_t word, uint64_t *position, const uint8_t **key, const uint8_t **value)
        {
            uint64_t at = _map_next(word, *position);
            if (at == UINT64_MAX)
            {
                return false;
            }
            uint8_t *entry = _map_entry(_map(word), static_cast<uint32_t>(at));
            *key = _entry_key(entry);
            *value = _entry_value(_map(word), entry);
            *position = at + 1;
            return true;
        }
#endif

#if !PYCO_SCRIPT_VM_CHARGING
        core::string_view_t dispatch_name()
        {
            return core::text(PYCO_SCRIPT_VM_SWITCH_DISPATCH ? "switch" : "computed goto");
        }
#endif
#if PYCO_SCRIPT_VM_CHARGING
        } // namespace charging
#endif
    } // namespace vm
} // namespace pyco_script
