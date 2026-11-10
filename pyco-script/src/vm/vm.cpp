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

        // `a = b op c` of the row's kind: a comparison's bool, a checked operator's result or trap, or a total one's.
        template <core::operation_t E, core::scalar_kind_t K>
        static inline core::scalar_trap_t _binary(uint64_t first_bits, uint64_t second_bits, uint64_t *result)
        {
            using enum core::operation_t;
            using T = _type_of<K>;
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
                *written = bytecode::extend(static_cast<bytecode::type_t>(_b(word)), pc[1]);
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
                using T = _type_of<K>;
                T clamped = core::clamp(core::from_bits<T>(registers[_b(word)]), core::from_bits<T>(registers[_c<F, P>(word, pc)]), core::from_bits<T>(registers[static_cast<uint8_t>(pc[1])]));
                *written = core::to_bits(clamped);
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
                // The row's one concrete type extends its immediate, as the evaluator does.
                return _binary<E, K>(registers[_b(word)], bytecode::extend(_type_of_class(R), pc[1]), written);
            }
            else
            {
                static_assert(F == format_t::ab, "a value-writing format");
                return _unary<E, K, O>(registers[_b(word)], written);
            }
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

        // ---- memory (plans/005-data 01 R4, R8, R17) -----------------------------------------------------------------

        // A field's bits, read at `at` as its type, which the verifier holds to the field's (R17), into the canonical
        // bits a register of the type holds: a signed type's sign-extended, the rest zero-extended.
        static inline uint64_t _load_field(const uint8_t *at, uint8_t type)
        {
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

        // A register's canonical bits written to a field of its type: the type's width of them.
        static inline void _store_field(uint8_t *at, uint8_t type, uint64_t bits)
        {
            uint64_t width = bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size;
            memcpy(at, &bits, width); // little-endian on every target M3 builds (D18), so the low bytes first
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

        static void _retain_text(uint64_t word)
        {
            if (word != 0 && _text(word)->count != bytecode::STRING_PROGRAMS)
            {
                _text(word)->count++;
            }
        }

        static void _release_text(const context_t *context, uint64_t word)
        {
            if (word != 0 && _text(word)->count != bytecode::STRING_PROGRAMS && --_text(word)->count == 0)
            {
                core::free(context->run_allocator, _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity, 8);
            }
        }

        // A string of the run's, `length` bytes and room for `capacity`, counted once, of the run's allocator (W6); 0
        // when it refused.
        static uint64_t _new_text(const context_t *context, uint32_t length, uint32_t capacity)
        {
            auto *made = static_cast<bytecode::string_header_t *>(core::allocate(context->run_allocator, sizeof(bytecode::string_header_t) + capacity, 8));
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
            translate, // a struct constant's string index to its header in the program's block
        };

        // Each string a record at `base` holds, counted as `counting` says (R4): its counted fields walked as `==`
        // walks a record, an optional's value only when present, since an empty one's is zero, and an enum's
        // case's payload by its tag, on a walk stack of its own, one entry a nesting level, which RECORD_DEPTH_MAXIMUM
        // bounds (R21), so never allocated.
        static void _count_record(const context_t *context, uint32_t record, uint8_t *base, _counting_t counting)
        {
            const bytecode::verified_program_t *verified = context->program;
            const bytecode::program_t *program = bytecode::program(verified);
            if (!bytecode::record_counted(verified, record))
            {
                return;
            }
            walk_entry_t walk[bytecode::RECORD_DEPTH_MAXIMUM];
            uint32_t depth = 0;
            walk[depth++] = {.record = record, .field = 0, .offset = 0};
            while (depth > 0)
            {
                walk_entry_t &top = walk[depth - 1];
                bytecode::record_t row = bytecode::record(program, top.record);
                if (row.kind == bytecode::record_kind_t::string)
                {
                    uint8_t *at = base + top.offset;
                    uint64_t word = _word_at(at);
                    switch (counting)
                    {
                    case _counting_t::retain:
                        _retain_text(word);
                        break;
                    case _counting_t::release:
                        _release_text(context, word);
                        break;
                    case _counting_t::translate:
                        _set_word(at, reinterpret_cast<uintptr_t>(bytecode::string(program, static_cast<uint32_t>(word))));
                        break;
                    }
                    depth--;
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::optional)
                {
                    // An empty optional's value is zero and holds no string (04 R5); its word would translate to the
                    // program's first string, not to the empty one (AQ152).
                    if (base[top.offset + bytecode::presence_offset(verified, top.record)] == 0)
                    {
                        depth--;
                        continue;
                    }
                    top = {.record = row.fields.data[0] - bytecode::RECORD_BASE, .field = 0, .offset = top.offset};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::enumeration)
                {
                    uint32_t tag = 0;
                    memcpy(&tag, base + top.offset, sizeof(tag));
                    PYCO_SCRIPT_ASSERT(tag < row.fields.count, "an enum's tag one of its cases");
                    top = {.record = row.fields.data[tag] - bytecode::RECORD_BASE, .field = 0, .offset = top.offset + bytecode::field_offset(verified, top.record, tag)};
                    continue;
                }
                if (top.field == row.fields.count)
                {
                    depth--;
                    continue;
                }
                uint32_t field = top.field++;
                uint32_t type = row.fields.data[field];
                if (type < bytecode::TYPE_COUNT || !bytecode::record_counted(verified, type - bytecode::RECORD_BASE))
                {
                    continue;
                }
                PYCO_SCRIPT_ASSERT(depth < bytecode::RECORD_DEPTH_MAXIMUM, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                walk[depth++] = {.record = type - bytecode::RECORD_BASE, .field = 0, .offset = top.offset + bytecode::field_offset(verified, top.record, field)};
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

        // A function's counted slots, side by side (R19): zeroed by one memset over their run as its frame is made, and
        // released one by one, then zeroed again, at its return and at a trap.
        static void _zero_counted(const bytecode::verified_program_t *verified, const bytecode::function_t &function, uint8_t *memory)
        {
            if (function.counted_count == 0)
            {
                return;
            }
            const bytecode::slot_t &first = function.slots.data[function.counted_first];
            const bytecode::slot_t &last = function.slots.data[function.counted_first + function.counted_count - 1];
            memset(memory + first.place, 0, last.place + bytecode::record_layout(verified, last.record).size - first.place);
        }

        static void _release_counted(const context_t *context, const bytecode::function_t &function, uint8_t *memory)
        {
            for (uint32_t slot = function.counted_first; slot < function.counted_first + function.counted_count; slot++)
            {
                _count_record(context, function.slots.data[slot].record, memory + function.slots.data[slot].place, _counting_t::release);
            }
            _zero_counted(context->program, function, memory);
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
            if (held != 0 && _text(held)->count == 1)
            {
                bytecode::string_header_t *header = _text(held);
                if (header->capacity < length)
                {
                    uint32_t capacity = core::grown_capacity(header->capacity, length);
                    void *grown = core::reallocate(context->run_allocator, header, sizeof(bytecode::string_header_t) + header->capacity, sizeof(bytecode::string_header_t) + capacity, 8);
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
        static bool _append_text(const context_t *context, uint8_t *to, uint64_t piece)
        {
            uint32_t piece_length = _text_length(piece);
            return _append_bytes(context, to, piece_length == 0 ? nullptr : _text_bytes(piece), piece_length, piece);
        }

        static bytecode::trap_t _slice_text(const context_t *context, uint8_t *to, uint64_t from, int32_t first, int32_t last, bool inclusive);

        // A string's bytes, as core's routines take them.
        static core::string_view_t _text_view(uint64_t word)
        {
            return {.data = word == 0 ? nullptr : reinterpret_cast<const char *>(_text_bytes(word)), .length = _text_length(word)};
        }

        // A `string_call` (R6, R27): its built-in. `text` writes b's text form by its format on the context's
        // allocator, held to what a's string has room for below R1's bound, then appends it; past the bound, or
        // refused, it traps with `out_of_memory`, a's string as it was. A search writes a's bool; `find` writes a's
        // `?int32` whole, its value at 0 and its presence after it, its padding zero, as the verifier holds a's record;
        // `trim` writes a's string whole, as a slice does.
        static bytecode::trap_t _call_built_in(const context_t *context, uint32_t second, uint64_t *registers, uint8_t a, uint8_t b)
        {
            bytecode::built_in_t built_in = static_cast<bytecode::built_in_t>(second & 0xFF);
            uint8_t c = static_cast<uint8_t>(second >> 8);
            switch (built_in)
            {
            case bytecode::built_in_t::text:
            {
                uint8_t *to = reinterpret_cast<uint8_t *>(registers[a]);
                core::string_builder_t written = {.bytes = {.allocator = context->run_allocator}};
                uint64_t room = bytecode::STRING_BYTES_MAXIMUM - _text_length(_word_at(to));
                bytecode::text_written_t made = bytecode::append_text(&written, context->program, second >> 8, registers[b], room);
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
                return _slice_text(context, reinterpret_cast<uint8_t *>(registers[a]), from, static_cast<int32_t>(first), static_cast<int32_t>(end), false);
            }
            }
            PYCO_SCRIPT_ASSERT(false, "a built-in of the table (005/05 R27)");
            return bytecode::trap_t::none;
        }

        // `a = b + c`, read before `a` is released, since either may be it. False as an append is.
        static bool _join_text(const context_t *context, uint8_t *to, uint64_t left, uint64_t right)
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

        // What a string's slice, byte or step finds (R20): the bytes or the character there, or its trap.
        static bytecode::trap_t _slice_text(const context_t *context, uint8_t *to, uint64_t from, int32_t first, int32_t last, bool inclusive)
        {
            int64_t length = _text_length(from);
            bool inside = first >= 0 && (inclusive ? last >= -1 && last < length : last >= 0 && last <= length);
            int64_t end = inclusive ? int64_t{last} + 1 : last;
            if (!inside || end < first)
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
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

        // The byte at an offset, the code point there, or the next one's offset, by the row's code.
        static bytecode::trap_t _text_at(uint64_t word, int32_t offset, uint8_t code, uint64_t *result)
        {
            if (offset < 0 || static_cast<uint64_t>(offset) >= _text_length(word))
            {
                return bytecode::trap_t::index_out_of_bounds;
            }
            const uint8_t *bytes = _text_bytes(word);
            if (code == bytecode::code_of(opcode_t::string_byte))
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
            *result = code == bytecode::code_of(opcode_t::string_decode) ? code_point : static_cast<uint64_t>(offset) + taken;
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

        static bool _records_equal(const bytecode::verified_program_t *verified, uint32_t record, const uint8_t *left, const uint8_t *right)
        {
            const bytecode::program_t *program = bytecode::program(verified);
            walk_entry_t walk[bytecode::RECORD_DEPTH_MAXIMUM];
            uint32_t depth = 0;
            walk[depth++] = {.record = record, .field = 0, .offset = 0};
            while (depth > 0)
            {
                walk_entry_t &top = walk[depth - 1];
                if (bytecode::record_plain(verified, top.record))
                {
                    if (memcmp(left + top.offset, right + top.offset, bytecode::record_layout(verified, top.record).size) != 0)
                    {
                        return false;
                    }
                    depth--;
                    continue;
                }
                bytecode::record_t row = bytecode::record(program, top.record);
                if (row.kind == bytecode::record_kind_t::string)
                {
                    // By its bytes (plans/005-data 05 R4).
                    if (_text_order(_word_at(left + top.offset), _word_at(right + top.offset)) != 0)
                    {
                        return false;
                    }
                    depth--;
                    continue;
                }
                core::view_t<const uint32_t> fields = row.fields;
                if (top.field == fields.count)
                {
                    depth--;
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::optional)
                {
                    // By presence, then the value where both have one (plans/005-data 04 R6).
                    uint64_t presence = top.offset + bytecode::presence_offset(verified, top.record);
                    if (left[presence] != right[presence])
                    {
                        return false;
                    }
                    if (left[presence] == 0)
                    {
                        depth--;
                        continue;
                    }
                    top = {.record = fields.data[0] - bytecode::RECORD_BASE, .field = 0, .offset = top.offset};
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::enumeration)
                {
                    uint32_t tags[2] = {};
                    memcpy(&tags[0], left + top.offset, sizeof(uint32_t));
                    memcpy(&tags[1], right + top.offset, sizeof(uint32_t));
                    if (tags[0] != tags[1])
                    {
                        return false;
                    }
                    top = {.record = fields.data[tags[0]] - bytecode::RECORD_BASE, .field = 0, .offset = top.offset + bytecode::field_offset(verified, top.record, tags[0])};
                    continue;
                }
                uint32_t field = top.field++;
                uint32_t type = fields.data[field];
                uint64_t at = top.offset + bytecode::field_offset(verified, top.record, field);
                if (type < bytecode::TYPE_COUNT)
                {
                    if (!_fields_equal(left + at, right + at, type))
                    {
                        return false;
                    }
                    continue;
                }
                PYCO_SCRIPT_ASSERT(depth < bytecode::RECORD_DEPTH_MAXIMUM, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                walk[depth++] = {.record = type - bytecode::RECORD_BASE, .field = 0, .offset = at};
            }
            return true;
        }

        constexpr uint64_t _aligned_8(uint64_t size)
        {
            return (size + 7) & ~uint64_t{7};
        }

        // Room for a frame's memory of `size` bytes: in the chunk in use, else the next, made when there is none or it
        // is too small, kept once made; in `relocate_at_every_call` a chunk of its own, for a frame with any memory.
        // The frame record keeps where the stack stood, which its return gives back. False when the allocator
        // refused.
        static bool _hold_memory(context_t *context, frame_t *frame, uint32_t size)
        {
            frame->chunk = context->chunk;
            frame->used = context->used;
            frame->memory = nullptr;
            if (size == 0)
            {
                return true; // no slot, so nothing a reference could outlive, in either mode
            }
            uint64_t needed = _aligned_8(size);
            bool fits = context->chunk < context->chunk_count && context->used + needed <= context->chunks[context->chunk].size;
            if (fits && !context->relocate_at_every_call)
            {
                frame->memory = context->chunks[context->chunk].bytes + context->used;
                context->used += needed;
                return true;
            }
            // The next chunk: past the one in use, or the first.
            uint32_t next = context->chunk_count == 0 ? 0 : context->chunk + 1;
            if (next < context->chunk_count && (context->chunks[next].size < needed || context->relocate_at_every_call))
            {
                core::free(context->allocator, context->chunks[next].bytes, context->chunks[next].size, 8);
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
                uint64_t chunk = context->relocate_at_every_call || needed > VM_MEMORY_CHUNK_SIZE ? needed : VM_MEMORY_CHUNK_SIZE;
                uint8_t *bytes = static_cast<uint8_t *>(core::allocate(context->allocator, chunk, 8));
                if (!bytes)
                {
                    return false;
                }
                context->chunks[next] = {.bytes = bytes, .size = chunk};
            }
            context->chunk_count = next + 1 > context->chunk_count ? next + 1 : context->chunk_count;
            context->chunk = next;
            context->used = needed;
            frame->memory = context->chunks[next].bytes;
            return true;
        }

        // A frame's memory given back at its return: the stack as it stood before it; in `relocate_at_every_call` its
        // chunk freed, so a reference kept past it reads freed memory.
        static void _release_memory(context_t *context, const frame_t *frame)
        {
            if (context->relocate_at_every_call && frame->memory != nullptr && context->chunk < context->chunk_count && context->chunks[context->chunk].bytes == frame->memory)
            {
                core::free(context->allocator, context->chunks[context->chunk].bytes, context->chunks[context->chunk].size, 8);
                context->chunks[context->chunk] = {};
                context->chunk_count = context->chunk;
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
                    }
                }
                else if constexpr (F == format_t::branch_registers || F == format_t::branch_registers_unless)
                {
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame, "registers inside the frame (08 R1's 5)");
                    _check_read<S>(registers[a]);
                    _check_read<S>(registers[b]);
                }
                else if constexpr (F == format_t::branch_short || F == format_t::branch_bool || F == format_t::branch_bool_unless || F == format_t::switch_table)
                {
                    PYCO_SCRIPT_ASSERT(a < frame, "a register inside the frame (08 R1's 5)");
                    _check_read<S>(registers[a]);
                    PYCO_SCRIPT_ASSERT(F != format_t::switch_table || pc[1] < net.table_count, "a table of the function's (08 R1's 6)");
                    // A short branch's immediate is canonical for its register's type (R1's 7), which the row does not
                    // name: every short branch row is a class's, and the instruction holds no type. Extended as the
                    // row extends it, 16 bits are canonical for each of the class's types of 16 bits and more, so only
                    // the verifier, which knows the register's type, can hold it.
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
                    PYCO_SCRIPT_ASSERT(!typed || uint64_t(pc[1]) + bytecode::scalar_layout(static_cast<bytecode::type_t>(b)).size <= net.memory_size, "a frame's access inside its memory (005/01 R17)");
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
                    // The built-in's: `text` a format of the program's above its byte, the others their third register.
                    bool text = (pc[1] & 0xFFu) == static_cast<uint32_t>(bytecode::built_in_t::text);
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && (text || (pc[1] >> 8 & 0xFFu) < frame), "registers inside the frame (005/05 R6)");
                    PYCO_SCRIPT_ASSERT((pc[1] & 0xFFu) < bytecode::BUILT_IN_COUNT && (!text || (pc[1] >> 8) < bytecode::text_format_count(net.program)), "a built-in and a format of the program's (005/05 R27)");
                }
                else if constexpr (F == format_t::string_slice)
                {
                    // The second word: the first offset's register, the last's above it, then 1 for `..=`.
                    uint32_t first = pc[1] & 0xFFu;
                    uint32_t last = (pc[1] >> 8) & 0xFFu;
                    PYCO_SCRIPT_ASSERT(a < frame && b < frame && first < frame && last < frame, "registers inside the frame (08 R1's 5)");
                    PYCO_SCRIPT_ASSERT(registers[a] != 0 && registers[b] != 0, "a reference a string's address (005/05 R6)");
                    PYCO_SCRIPT_ASSERT(bytecode::is_canonical(bytecode::type_t::int32, registers[first]) && bytecode::is_canonical(bytecode::type_t::int32, registers[last]), "an offset an int32 (005/05 R6)");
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
        static bool _hold_registers(context_t *context, uint64_t needed, uint32_t used)
        {
            uint32_t capacity = context->register_capacity;
            if (needed <= capacity && !context->relocate_at_every_call)
            {
                return true;
            }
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
                return false;
            }
            context->registers = moved;
            context->register_capacity = static_cast<uint32_t>(grown);
            return true;
        }

        // Room for one more frame record, doubling up to the limit, which the depth, checked first, keeps the count
        // within; in the test mode a new block at every call. False when the allocator refused, the records unchanged.
        static bool _hold_frames(context_t *context)
        {
            uint32_t capacity = context->frame_capacity;
            if (context->frame_count < capacity && !context->relocate_at_every_call)
            {
                return true;
            }
            uint64_t grown = context->frame_count < capacity ? capacity : uint64_t(capacity) * 2;
            grown = grown > context->recursion_limit ? context->recursion_limit : grown;
            PYCO_SCRIPT_ASSERT(context->frame_count < grown, "the depth, checked first, bounds the frames (09 R2)");
            if (grown > SIZE_MAX / sizeof(frame_t))
            {
                return false;
            }
            size_t old_bytes = size_t(capacity) * sizeof(frame_t);
            size_t new_bytes = size_t(grown) * sizeof(frame_t);
            frame_t *moved = nullptr;
            if (context->relocate_at_every_call)
            {
                moved = static_cast<frame_t *>(core::allocate(context->allocator, new_bytes, alignof(frame_t)));
                if (moved != nullptr)
                {
                    memcpy(moved, context->frames, size_t(context->frame_count) * sizeof(frame_t));
                    core::free(context->allocator, context->frames, old_bytes, alignof(frame_t));
                }
            }
            else
            {
                moved = static_cast<frame_t *>(core::reallocate(context->allocator, context->frames, old_bytes, new_bytes, alignof(frame_t)));
            }
            if (moved == nullptr)
            {
                return false;
            }
            context->frames = moved;
            context->frame_capacity = static_cast<uint32_t>(grown);
            return true;
        }

        // ---- the interrupt (R9) -------------------------------------------------------------------------------------

        // Read relaxed at every `step` and call (core/atomic.h): it needs no order with anything else the run does,
        // only to be seen.
        static inline bool _interrupted(const context_t *context)
        {
            return core::load_relaxed(&context->_interrupted) != 0;
        }

        static void _set_interrupt(context_t *context, uint32_t value)
        {
            core::store_relaxed(&context->_interrupted, value);
        }

        void interrupt(context_t *context)
        {
            _set_interrupt(context, 1);
        }

        // ---- dispatch -----------------------------------------------------------------------------------------------

        // Each row's place in the switch: its code, past the primary page's 256 for an extended row.
        constexpr uint32_t _case(opcode_t opcode)
        {
            return (bytecode::_PAGES[static_cast<uint32_t>(opcode)] == page_t::extended ? 256u : 0u) + bytecode::code_of(opcode);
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
#if PYCO_SCRIPT_COVERAGE
        static uint64_t _code_counts[PYCO_SCRIPT_COUNT_OF(bytecode::_PAGES)];

        core::view_t<const uint64_t> code_counts()
        {
            return {.data = _code_counts, .count = PYCO_SCRIPT_COUNT_OF(_code_counts)};
        }
#define PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_UNUSED(core::add_relaxed(&_code_counts[static_cast<uint32_t>(opcode_t::name)], uint64_t{1}));
#else
#define PYCO_SCRIPT_VM_COUNT(name)
#endif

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
// A jump relies on R1's 4: its target is an instruction's first word in its function.
#define PYCO_SCRIPT_VM_BODY_jump(format, page, result, operands, evaluation, kind, other) \
    {                                                                                     \
        _check<format_t::jump, page_t::primary, type_class_t::none>(net, pc, registers);  \
        pc = _target(pc, _WORDS<format_t::jump, page_t::primary>, pc[1]);                 \
        PYCO_SCRIPT_VM_NEXT();                                                            \
    }
// A step spends one of the budget, or traps with budget_exhausted, as does an interrupt. R1's 11 puts a step or a call
// on every cycle, so the budget bounds every run.
#define PYCO_SCRIPT_VM_BODY_step(format, page, result, operands, evaluation, kind, other) \
    {                                                                                     \
        _check<format_t::step, page_t::primary, type_class_t::none>(net, pc, registers);  \
        if (++steps > budget || _interrupted(context)) [[unlikely]]                       \
        {                                                                                 \
            goto _budget_trapped;                                                         \
        }                                                                                 \
        pc += _WORDS<format_t::step, page_t::primary>;                                    \
        PYCO_SCRIPT_VM_NEXT();                                                            \
    }
#define PYCO_SCRIPT_VM_BODY_switch_table(format, page, result, operands, evaluation, kind, other) goto _jump_table;
#define PYCO_SCRIPT_VM_BODY_call(format, page, result, operands, evaluation, kind, other) goto _call;
#define PYCO_SCRIPT_VM_BODY_return_values(format, page, result, operands, evaluation, kind, other) goto _return;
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
        _check<format_t::frame_load, page_t::primary, type_class_t::none>(net, pc, registers);                \
        registers[_a(word)] = _load_field(frame->memory + pc[1], _b(word));                                   \
        pc += _WORDS<format_t::frame_load, page_t::primary>;                                                  \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_frame_store(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                         \
        _check<format_t::frame_store, page_t::primary, type_class_t::none>(net, pc, registers);               \
        _store_field(frame->memory + pc[1], _b(word), registers[_a(word)]);                                   \
        pc += _WORDS<format_t::frame_store, page_t::primary>;                                                 \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_through_load(format, page, result, operands, evaluation, kind, other)                                                         \
    {                                                                                                                                                    \
        _check<format_t::through_load, page_t::primary, type_class_t::none>(net, pc, registers);                                                         \
        registers[_a(word)] = _load_field(reinterpret_cast<const uint8_t *>(registers[_b(word)]) + pc[1], _c<format_t::through_load, page_t::primary>(word, pc)); \
        pc += _WORDS<format_t::through_load, page_t::primary>;                                                                                           \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                           \
    }
#define PYCO_SCRIPT_VM_BODY_through_store(format, page, result, operands, evaluation, kind, other)                                                       \
    {                                                                                                                                                   \
        _check<format_t::through_store, page_t::primary, type_class_t::none>(net, pc, registers);                                                       \
        _store_field(reinterpret_cast<uint8_t *>(registers[_b(word)]) + pc[1], _c<format_t::through_store, page_t::primary>(word, pc), registers[_a(word)]); \
        pc += _WORDS<format_t::through_store, page_t::primary>;                                                                                         \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                          \
    }
#define PYCO_SCRIPT_VM_BODY_address_of(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                         \
        _check<format_t::address_of, page_t::primary, type_class_t::none>(net, pc, registers);                \
        registers[_a(word)] = reinterpret_cast<uint64_t>(frame->memory + pc[1]);                               \
        pc += _WORDS<format_t::address_of, page_t::primary>;                                                  \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// A copy of a counted record retains its source's strings before it releases its destination's (005/05 R3); `move`,
// the row's own code telling it from `copy`, moves them, its source left zero.
#define PYCO_SCRIPT_VM_BODY_memory_copy(format, page, result, operands, evaluation, kind, other)                     \
    {                                                                                                              \
        _check<format_t::memory_copy, page_t::extended, type_class_t::none>(net, pc, registers);                   \
        uint32_t record = pc[1] >> 8;                                                                              \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                            \
        uint8_t *from = reinterpret_cast<uint8_t *>(registers[_b(word)]);                                          \
        uint64_t size = bytecode::record_layout(context->program, record).size;                                    \
        if ((word >> 24) == bytecode::code_of(opcode_t::move_record))                                              \
        {                                                                                                          \
            if (to != from)                                                                                        \
            {                                                                                                      \
                _count_record(context, record, to, _counting_t::release);                                          \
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
            memmove(to, from, size);                                                                               \
        }                                                                                                          \
        pc += _WORDS<format_t::memory_copy, page_t::extended>;                                                     \
        PYCO_SCRIPT_VM_NEXT();                                                                                     \
    }
// A constant's string words are its strings' indices, made the block's headers' addresses once copied (005/05 W5).
#define PYCO_SCRIPT_VM_BODY_memory_constant(format, page, result, operands, evaluation, kind, other)           \
    {                                                                                                         \
        _check<format_t::memory_constant, page_t::extended, type_class_t::none>(net, pc, registers);          \
        bytecode::memory_constant_t constant = bytecode::memory_constant(program, pc[1]);                     \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                       \
        bool counted = _counted(context, constant.record);                                                    \
        if (counted)                                                                                          \
        {                                                                                                     \
            _count_record(context, constant.record, to, _counting_t::release);                                \
        }                                                                                                     \
        memcpy(to, constant.bytes.data, constant.bytes.count);                                                \
        if (counted)                                                                                          \
        {                                                                                                     \
            _count_record(context, constant.record, to, _counting_t::translate);                              \
        }                                                                                                     \
        pc += _WORDS<format_t::memory_constant, page_t::extended>;                                            \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_memory_zero(format, page, result, operands, evaluation, kind, other)              \
    {                                                                                                         \
        _check<format_t::memory_zero, page_t::extended, type_class_t::none>(net, pc, registers);              \
        uint32_t record = pc[1] >> 8;                                                                         \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                       \
        _count_record(context, record, to, _counting_t::release);                                             \
        memset(to, 0, bytecode::record_layout(context->program, record).size);                                \
        pc += _WORDS<format_t::memory_zero, page_t::extended>;                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// An enum's case (005/03 R9, C6), named by its payload's record: `make_case` writes the enum whole, its tag the case,
// the payload into its union and every other byte zero; `unpack_case` writes the payload whole, the enum's when its tag
// is the case and zeros when it is not. The verifier holds the two slots apart: nothing is addressed within an enum.
// An optional's `some` (005/04 R5) is `make_case` of its payload: its value at 0, its presence byte 1, the rest zero;
// the payload is moved first, since it may be read through a reference into that optional's own value (AQ122).
#define PYCO_SCRIPT_VM_BODY_memory_case(format, page, result, operands, evaluation, kind, other)                                                       \
    {                                                                                                                                                \
        _check<format_t::memory_case, page_t::extended, type_class_t::none>(net, pc, registers);                                                     \
        uint32_t payload = pc[1] >> 8;                                                                                                               \
        uint32_t enumeration = bytecode::payload_enumeration(context->program, payload);                                                             \
        uint32_t which = bytecode::payload_case(context->program, payload);                                                                          \
        uint64_t size = bytecode::record_layout(context->program, payload).size;                                                                     \
        uint8_t *to = reinterpret_cast<uint8_t *>(registers[_a(word)]);                                                                              \
        uint8_t *from = reinterpret_cast<uint8_t *>(registers[_b(word)]);                                                                            \
        bool optional = _is_optional_record(context->program, enumeration);                                                                          \
        uint32_t offset = optional ? 0 : bytecode::field_offset(context->program, enumeration, which);                                               \
        bool making = optional || (word >> 24) == bytecode::code_of(opcode_t::make_case);                                                            \
        _case_counts(context, making, payload, enumeration, which, offset, to, from);                                                                \
        if (optional)                                                                                                                                \
        {                                                                                                                                            \
            memmove(to, from, size);                                                                                                                 \
            memset(to + size, 0, bytecode::record_layout(context->program, enumeration).size - size);                                                \
            to[bytecode::presence_offset(context->program, enumeration)] = 1;                                                                        \
        }                                                                                                                                            \
        else if ((word >> 24) == bytecode::code_of(opcode_t::make_case))                                                                            \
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
        pc += _WORDS<format_t::memory_case, page_t::extended>;                                                                                       \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                       \
    }
// A field's reference: its reference plus the offset, which the verifier holds to begin a record field (005/01 R22a).
#define PYCO_SCRIPT_VM_BODY_memory_field(format, page, result, operands, evaluation, kind, other)               \
    {                                                                                                         \
        _check<format_t::memory_field, page_t::extended, type_class_t::none>(net, pc, registers);              \
        registers[_a(word)] = registers[_b(word)] + pc[1];                                                     \
        pc += _WORDS<format_t::memory_field, page_t::extended>;                                               \
        PYCO_SCRIPT_VM_NEXT();                                                                                \
    }
// `==` and `!=` are one format; the row's own code, the first word's top byte on the extended page, tells them apart.
#define PYCO_SCRIPT_VM_BODY_memory_compare(format, page, result, operands, evaluation, kind, other)                                                                                 \
    {                                                                                                                                                                             \
        _check<format_t::memory_compare, page_t::extended, type_class_t::none>(net, pc, registers);                                                                               \
        bool equal = _records_equal(context->program, pc[1] >> 8, reinterpret_cast<const uint8_t *>(registers[_b(word)]),                                                \
                                    reinterpret_cast<const uint8_t *>(registers[_c<format_t::memory_compare, page_t::extended>(word, pc)]));                                     \
        registers[_a(word)] = equal == ((word >> 24) == bytecode::code_of(opcode_t::equal_records)) ? 1 : 0;                                                                     \
        pc += _WORDS<format_t::memory_compare, page_t::extended>;                                                                                                                 \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                                                    \
    }
// Strings (005/05): each reference a string's word, which the verifier holds; an operation past R1's bound, or one the
// allocator refuses, traps with `out_of_memory`, its destination as it was.
#define PYCO_SCRIPT_VM_BODY_string_pair(format, page, result, operands, evaluation, kind, other)                               \
    {                                                                                                                         \
        _check<format_t::string_pair, page_t::extended, type_class_t::none>(net, pc, registers);                              \
        if (!_append_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])))) [[unlikely]] \
        {                                                                                                                     \
            trap = bytecode::trap_t::out_of_memory;                                                                           \
            goto _trapped;                                                                                                    \
        }                                                                                                                     \
        pc += _WORDS<format_t::string_pair, page_t::extended>;                                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                                \
    }
#define PYCO_SCRIPT_VM_BODY_string_join(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                            \
        _check<format_t::string_join, page_t::extended, type_class_t::none>(net, pc, registers);                                                 \
        uint64_t left = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                                        \
        uint64_t right = _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::string_join, page_t::extended>(word, pc)]));          \
        if (!_join_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), left, right)) [[unlikely]]                                    \
        {                                                                                                                                        \
            trap = bytecode::trap_t::out_of_memory;                                                                                              \
            goto _trapped;                                                                                                                       \
        }                                                                                                                                        \
        pc += _WORDS<format_t::string_join, page_t::extended>;                                                                                   \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                   \
    }
#define PYCO_SCRIPT_VM_BODY_string_compare(format, page, result, operands, evaluation, kind, other)                                               \
    {                                                                                                                                            \
        _check<format_t::string_compare, page_t::extended, type_class_t::none>(net, pc, registers);                                              \
        int32_t order = _text_order(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])),                                            \
                                    _word_at(reinterpret_cast<const uint8_t *>(registers[_c<format_t::string_compare, page_t::extended>(word, pc)]))); \
        bytecode::string_condition_t condition = static_cast<bytecode::string_condition_t>(pc[1] >> 8);                                          \
        bool holds = condition == bytecode::string_condition_t::less ? order < 0 : condition == bytecode::string_condition_t::less_equal ? order <= 0 \
                   : condition == bytecode::string_condition_t::greater ? order > 0 : order >= 0;                                                \
        registers[_a(word)] = holds ? 1 : 0;                                                                                                     \
        pc += _WORDS<format_t::string_compare, page_t::extended>;                                                                                \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                   \
    }
#define PYCO_SCRIPT_VM_BODY_string_measure(format, page, result, operands, evaluation, kind, other)                \
    {                                                                                                             \
        _check<format_t::string_measure, page_t::extended, type_class_t::none>(net, pc, registers);               \
        registers[_a(word)] = _text_length(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])));     \
        pc += _WORDS<format_t::string_measure, page_t::extended>;                                                 \
        PYCO_SCRIPT_VM_NEXT();                                                                                    \
    }
// `byte(i)`, and a `for`'s step's code point and next offset, by the row's code (R21).
#define PYCO_SCRIPT_VM_BODY_string_at(format, page, result, operands, evaluation, kind, other)                                                     \
    {                                                                                                                                             \
        _check<format_t::string_at, page_t::extended, type_class_t::none>(net, pc, registers);                                                    \
        uint64_t found = 0;                                                                                                                       \
        int32_t offset = static_cast<int32_t>(registers[_c<format_t::string_at, page_t::extended>(word, pc)]);                                     \
        trap = _text_at(_word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), offset, static_cast<uint8_t>(word >> 24), &found);     \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        registers[_a(word)] = found;                                                                                                              \
        pc += _WORDS<format_t::string_at, page_t::extended>;                                                                                      \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }
#define PYCO_SCRIPT_VM_BODY_string_slice(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                             \
        _check<format_t::string_slice, page_t::extended, type_class_t::none>(net, pc, registers);                                                 \
        uint32_t second = pc[1];                                                                                                                  \
        trap = _slice_text(context, reinterpret_cast<uint8_t *>(registers[_a(word)]), _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)])), \
                           static_cast<int32_t>(registers[second & 0xFF]), static_cast<int32_t>(registers[(second >> 8) & 0xFF]), (second >> 16) != 0);  \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        pc += _WORDS<format_t::string_slice, page_t::extended>;                                                                                   \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }

#define PYCO_SCRIPT_VM_BODY_trap_message(format, page, result, operands, evaluation, kind, other)                                                  \
    {                                                                                                                                             \
        _check<format_t::trap_message, page_t::extended, type_class_t::none>(net, pc, registers);                                                 \
        context->message_word = _word_at(reinterpret_cast<const uint8_t *>(registers[_b(word)]));                                                \
        _retain_text(context->message_word);                                                                                                      \
        context->has_message = true;                                                                                                              \
        trap = static_cast<bytecode::trap_t>(_a(word));                                                                                           \
        goto _trapped;                                                                                                                            \
    }

#define PYCO_SCRIPT_VM_BODY_string_call(format, page, result, operands, evaluation, kind, other)                                                   \
    {                                                                                                                                             \
        _check<format_t::string_call, page_t::extended, type_class_t::none>(net, pc, registers);                                                  \
        trap = _call_built_in(context, pc[1], registers, _a(word), _b(word));                                                                     \
        if (trap != bytecode::trap_t::none) [[unlikely]]                                                                                          \
        {                                                                                                                                         \
            goto _trapped;                                                                                                                        \
        }                                                                                                                                         \
        pc += _WORDS<format_t::string_call, page_t::extended>;                                                                                    \
        PYCO_SCRIPT_VM_NEXT();                                                                                                                    \
    }

        // The run of the entry frame the context's first record holds, its registers set, to its return or a trap.
        static ran_t _execute(context_t *context, const bytecode::program_t *program, uint64_t *results)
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
            frame_t *frame = &context->frames[0];
            bytecode::function_t entry = bytecode::function(program, frame->function);
            const uint32_t *pc = entry.code.data;
            uint64_t *registers = context->registers;
            const uint64_t *constants = frame->constants;
            uint64_t steps = context->steps;
            uint64_t budget = context->step_budget == 0 ? UINT64_MAX : context->step_budget;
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
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, semantics) PYCO_SCRIPT_VM_HANDLER(name) PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_VM_BODY_##format(format, page, result, operands, evaluation, kind, other)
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
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, semantics) PYCO_SCRIPT_VM_HANDLER(name) PYCO_SCRIPT_VM_COUNT(name) PYCO_SCRIPT_VM_BODY_##format(format, page, result, operands, evaluation, kind, other)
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
            PYCO_SCRIPT_VM_NEXT();
        }

        // A call: the depth first, since a call not made is no step; then its step, or an interrupt; then the room
        // for the callee's frame from its window, growing the stacks (R2). Its arguments are already the callee's first
        // registers (07 R2), and the rest of its frame is not zeroed (R3). It relies on R1's 5, the window and counts
        // inside the frame, and 8, the callee and its counts its signature's.
        _call:
        {
            _check<format_t::call, page_t::primary, type_class_t::none>(net, pc, registers);
            if (context->frame_count >= context->recursion_limit) [[unlikely]]
            {
                trap = bytecode::trap_t::stack_overflow;
                goto _trapped;
            }
            if (++steps > budget || _interrupted(context)) [[unlikely]]
            {
                goto _budget_trapped;
            }
            uint32_t index = pc[1];
            const bytecode::callee_t &callee = bytecode::callee(context->program, index);
            uint32_t base = frame->base + _a(word);
            bool held = _hold_registers(context, uint64_t(base) + callee.frame_size, base + _b(word)) && _hold_frames(context);
            // Either may have moved its stack: no pointer into one outlives a call, so `frame` and `registers` are
            // found again from the context, as M5's host calls will do too.
            frame = &context->frames[context->frame_count - 1];
            if (!held) [[unlikely]]
            {
                trap = bytecode::trap_t::out_of_memory;
                goto _trapped;
            }
            PYCO_SCRIPT_ASSERT(uint64_t(base) + callee.frame_size <= context->register_capacity && context->frame_count < context->frame_capacity, "the callee's frame inside the stacks held (09 R2)");
            // A function of no frame memory, so of no counted slot, takes none and its return gives none back: its
            // record's `chunk` and `used` are never read, so a call pays what M3's did (AQ137).
            if (callee.memory_size == 0) [[likely]]
            {
                PYCO_SCRIPT_ASSERT(callee.counted_count == 0, "a counted slot is frame memory's (R19)");
                frame = &context->frames[context->frame_count++];
                frame->function = index;
                frame->base = base;
                frame->call = pc;
                frame->constants = callee.constants;
                frame->memory = nullptr;
                frame->counted = 0;
            }
            else
            {
                frame_t made = {.function = index, .base = base, .call = pc, .constants = callee.constants, .memory = nullptr, .chunk = 0, .used = 0, .counted = callee.counted_count};
                if (!_hold_memory(context, &made, callee.memory_size)) [[unlikely]]
                {
                    trap = bytecode::trap_t::out_of_memory;
                    goto _trapped;
                }
                _zero_counted(context->program, bytecode::function(program, index), made.memory);
                frame = &context->frames[context->frame_count++];
                *frame = made;
            }
            context->deepest = context->frame_count > context->deepest ? context->frame_count : context->deepest;
            registers = context->registers + base;
            _poison(registers, callee.parameter_count, callee.frame_size);
            _watch(&net, program, index);
            pc = callee.code;
            constants = frame->constants;
            PYCO_SCRIPT_VM_NEXT();
        }

        // A return: its values go to its window's start, in order, which is at or before them, so the caller finds its
        // call's results there; the entry's go to the host's `results`. It relies on R1's 5 and 8: its values inside
        // the frame, as many as its function's results.
        _return:
        {
            _check<format_t::return_values, page_t::primary, type_class_t::none>(net, pc, registers);
            uint32_t first = _a(word);
            uint32_t count = _b(word);
            // A frame of no memory took none, and every call it made gave back what that call took, so the memory
            // stack stands as it did at its call (AQ137).
            if (frame->memory != nullptr) [[unlikely]]
            {
                if (frame->counted != 0)
                {
                    _release_counted(context, bytecode::function(program, frame->function), frame->memory);
                }
                _release_memory(context, frame);
            }
            if (context->frame_count == 1)
            {
                for (uint32_t slot = 0; slot < count; slot++)
                {
                    results[slot] = registers[first + slot];
                }
                context->frame_count = 0;
                context->steps = steps;
                return ran_t::returned;
            }
            for (uint32_t slot = 0; slot < count; slot++)
            {
                registers[slot] = registers[first + slot];
            }
            // The call is two words (bytecode::_fields), and its caller goes on after it.
            pc = frame->call + _WORDS<format_t::call, page_t::primary>;
            context->frame_count--;
            frame = &context->frames[context->frame_count - 1];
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

        _operation_trapped:
            trap = bytecode::trap_of(scalar);
            goto _trapped;

        // A step or a call past the budget, or interrupted: the trap consumes the interrupt, so one sent now is not
        // lost, and it stops this run (R9).
        _budget_trapped:
            _set_interrupt(context, 0);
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
            context->trap_range = {};
            bool found = bytecode::debug_range(program, frame->function, offset, &context->trap_range);
            PYCO_SCRIPT_ASSERT(found || !bytecode::has_debug(program), "a trapping instruction's range (08 R1's 12)");
            context->steps = steps;
            // Every frame's strings released, the records kept for the host to read (005/05 R11), then the message
            // copied out (R28).
            for (uint32_t standing = 0; standing < context->frame_count; standing++)
            {
                const frame_t &held = context->frames[standing];
                if (held.counted != 0)
                {
                    _release_counted(context, bytecode::function(program, held.function), held.memory);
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
                        ._interrupted = 0,
                        .program = nullptr,
                        .trap = bytecode::trap_t::none,
                        .trap_function = 0,
                        .trap_offset = 0,
                        .trap_range = {},
                        .trap_at_entry = false,
                        .steps = 0,
                        .deepest = 0};
            context->registers = static_cast<uint64_t *>(core::allocate(options.allocator, size_t(capacity) * sizeof(uint64_t), alignof(uint64_t)));
            context->frames = context->registers == nullptr ? nullptr : static_cast<frame_t *>(core::allocate(options.allocator, size_t(frames) * sizeof(frame_t), alignof(frame_t)));
            if (context->frames == nullptr)
            {
                destroy(context);
                return false;
            }
            return true;
        }

        void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget)
        {
            context->recursion_limit = _limit(recursion_limit);
            context->step_budget = step_budget;
        }

        // Every chunk of the frames' memory freed, the array kept.
        static void _free_chunks(context_t *context)
        {
            for (uint32_t index = 0; index < context->chunk_count; index++)
            {
                core::free(context->allocator, context->chunks[index].bytes, context->chunks[index].size, 8);
                context->chunks[index] = {};
            }
            context->chunk_count = 0;
            context->chunk = 0;
            context->used = 0;
        }

        void destroy(context_t *context)
        {
            _free_message(context);
            _free_chunks(context);
            core::free(context->allocator, context->chunks, sizeof(memory_chunk_t) * context->chunk_capacity, alignof(memory_chunk_t));
            core::free(context->allocator, context->registers, size_t(context->register_capacity) * sizeof(uint64_t), alignof(uint64_t));
            core::free(context->allocator, context->frames, size_t(context->frame_capacity) * sizeof(frame_t), alignof(frame_t));
            *context = {};
        }

        // ---- the entry ----------------------------------------------------------------------------------------------

        // A trap at the entry, before its first instruction: at the function's name, offset 0 (R5).
        static ran_t _entry_trapped(context_t *context, const bytecode::function_t &entry, bytecode::trap_t trap)
        {
            context->trap = trap;
            context->trap_range = entry.name_range;
            context->trap_at_entry = true;
            return ran_t::trapped;
        }

        ran_t run(context_t *context, const bytecode::verified_program_t *verified, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator)
        {
            const bytecode::program_t *program = bytecode::program(verified);
            PYCO_SCRIPT_ASSERT(function < bytecode::function_count(program), "a function of the program (V8: the API checks it)");
            bytecode::function_t entry = bytecode::function(program, function);
            PYCO_SCRIPT_ASSERT(arguments.count == entry.parameters.count, "an argument for each parameter (V8: the API checks it)");
            for (uint32_t index = 0; index < arguments.count; index++)
            {
                PYCO_SCRIPT_ASSERT(entry.parameters.data[index] == bytecode::type_t::address ? arguments.data[index] != 0 : bytecode::is_canonical(entry.parameters.data[index], arguments.data[index]),
                                   "an argument canonical for its parameter, or a struct's address aligned to 8 (V8: the API checks it)");
            }
            context->program = verified;
            context->run_allocator = run_allocator != nullptr ? run_allocator : context->allocator;
            _free_message(context);
            context->message_word = 0;
            context->trap = bytecode::trap_t::none;
            context->trap_function = function;
            context->trap_offset = 0;
            context->trap_range = {};
            context->trap_at_entry = false;
            // The host's call is a call: one level, then one step (06 R5), its frame the first record, which create
            // always gives room for. The limit and a budget are at least 1, so only an interrupt stops the entry here.
            context->frames[0] = {.function = function, .base = 0, .call = nullptr, .constants = entry.constants.data, .memory = nullptr, .chunk = 0, .used = 0, .counted = 0};
            context->frame_count = 1;
            context->steps = 1;
            context->deepest = 1;
            if (_interrupted(context))
            {
                _set_interrupt(context, 0);
                return _entry_trapped(context, entry, bytecode::trap_t::budget_exhausted);
            }
            // The frames' memory from its first chunk again, the chunks kept, or in `relocate_at_every_call` all freed.
            if (context->relocate_at_every_call)
            {
                _free_chunks(context);
            }
            context->chunk = 0;
            context->used = 0;
            if (!_hold_registers(context, entry.frame_size, 0) || !_hold_memory(context, &context->frames[0], entry.memory_size))
            {
                return _entry_trapped(context, entry, bytecode::trap_t::out_of_memory);
            }
            _zero_counted(verified, entry, context->frames[0].memory);
            context->frames[0].counted = entry.counted_count;
            PYCO_SCRIPT_ASSERT(entry.frame_size <= context->register_capacity, "the entry's frame inside the registers held (09 R2)");
            for (uint32_t index = 0; index < arguments.count; index++)
            {
                context->registers[index] = arguments.data[index];
            }
            _poison(context->registers, arguments.count, entry.frame_size);
            // The run computes in Pyco Script's float environment, whatever the host set, and the host's is back when
            // it returns or traps (R7): _execute has no other way out.
            core::float_environment_t entered = core::enter_float_environment();
            ran_t ran = _execute(context, program, results);
            core::leave_float_environment(entered);
            return ran;
        }

        void release_area(const context_t *context, uint32_t record, uint8_t *area)
        {
            _count_record(context, record, area, _counting_t::release);
            memset(area, 0, bytecode::record_layout(context->program, record).size);
        }

        uint32_t call_offset(const context_t *context, uint32_t frame)
        {
            PYCO_SCRIPT_ASSERT(frame < context->frame_count, "a frame of the last entry's");
            const frame_t &called = context->frames[frame];
            if (called.call == nullptr)
            {
                return bytecode::NO_OFFSET;
            }
            bytecode::function_t caller = bytecode::function(bytecode::program(context->program), context->frames[frame - 1].function);
            return static_cast<uint32_t>(called.call - caller.code.data);
        }

        core::string_view_t dispatch_name()
        {
            return core::text(PYCO_SCRIPT_VM_SWITCH_DISPATCH ? "switch" : "computed goto");
        }
    } // namespace vm
} // namespace pyco_script
