// tests/api/fuzz_tests.cpp - the API fuzz (plans/003 10 R9, the reading's Q9): random operations over pools of up to
// four compilers, four programs and four contexts, each context with a thread of its own calling interrupt() at random
// moments while the main thread runs it. Each status is held to pyco_script.h's contract and to a model of every
// handle: a call is mismatched exactly when the model says it is wrong, its trap then none, and a call made right into
// the known program returns what the function computes or traps as only it or an interrupt can; one into a mutant a
// lookup found the function in returns or traps with its stack, whatever it computes (AQ41). A destroyed handle is
// never used, by construction. Each right call is run first by the checking evaluator under the cap on unpaid work,
// and one it ends there is not made on the VM (005/11 R10, AQ202), so no VM call runs work no count bounds.

#include "cases.h"

#include "evaluator/evaluator.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/atomic.h>
#include <pyco-script/src/core/scalars.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The program every valid compile makes, and what each of its functions computes.
    const char _KNOWN[] = "add :: function(a int32, b int32) int32 {\n    return a + b\n}\n\n"
                          "negate :: function(flag bool) bool {\n    return !flag\n}\n\n"
                          "accumulate :: function(value int64, &mutable total int64) int64 {\n    total += value\n    return total\n}\n\n"
                          "spin :: function(count int32) int32 {\n    total := int32(0)\n    for index in int32(0) ..< count {\n        total += index % 7\n    }\n    return total\n}\n";
    // A program with an error, which fails.
    const char _FAILING[] = "add :: function(a int32) int32 {\n    return missing\n}\n";

    enum class _function_kind_t : uint32_t
    {
        add,
        negate,
        accumulate,
        spin,
    };

    const parameter_t _ADD_PARAMETERS[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}, {.type = value_type_t::int32, .mode = parameter_mode_t::value}};
    const parameter_t _NEGATE_PARAMETERS[] = {{.type = value_type_t::boolean, .mode = parameter_mode_t::value}};
    const parameter_t _ACCUMULATE_PARAMETERS[] = {{.type = value_type_t::int64, .mode = parameter_mode_t::value}, {.type = value_type_t::int64, .mode = parameter_mode_t::mutable_reference}};
    const parameter_t _SPIN_PARAMETERS[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}};
    const value_type_t _INT32_RESULT[] = {value_type_t::int32};
    const value_type_t _BOOL_RESULT[] = {value_type_t::boolean};
    const value_type_t _INT64_RESULT[] = {value_type_t::int64};

    struct _known_function_t
    {
        const char *name;
        signature_t signature;
        uint32_t written; // results and write-backs together, as a call writes them
    };

    const _known_function_t _FUNCTIONS[] = {
        {"add", {.parameters = _ADD_PARAMETERS, .parameter_count = 2, .results = _INT32_RESULT, .result_count = 1}, 1},
        {"negate", {.parameters = _NEGATE_PARAMETERS, .parameter_count = 1, .results = _BOOL_RESULT, .result_count = 1}, 1},
        {"accumulate", {.parameters = _ACCUMULATE_PARAMETERS, .parameter_count = 2, .results = _INT64_RESULT, .result_count = 1}, 2},
        {"spin", {.parameters = _SPIN_PARAMETERS, .parameter_count = 1, .results = _INT32_RESULT, .result_count = 1}, 1},
    };

    constexpr uint32_t _POOL = 4;
    // N16's caps on what one call's strings hold: a tracker's live bytes (the differential's RUN_BYTES_MOST), and the
    // arena's buffer.
    constexpr size_t _RUN_BYTES_MOST = size_t{64} << 20;
    constexpr size_t _ARENA_BYTES = size_t{1} << 20;
    // AQ200's bound on what one call makes over its course, the differential's WORK_BYTES_MOST, counted as it counts
    // (every allocate's size and every reallocate's new size, frees not subtracted): past it the tracker's parent
    // refuses, the call ends with `out_of_memory`, and the census counts it apart.
    constexpr uint64_t _WORK_BYTES_MOST = uint64_t{1} << 28;
    // R10 (005/11, AQ202): the oracle run before each right call, the checking evaluator under the differential's
    // UNPAID_BYTES_MOST (AQ201), its steps the context's budget, or where none is set this many, which only a mutant's
    // loop reaches (the VM's run of one ends by the interrupt thread, which the oracle has none of).
    constexpr uint64_t _UNPAID_BYTES_MOST = uint64_t{1} << 28;
    constexpr uint64_t _ORACLE_STEPS = 1000000;

    struct _work_t
    {
        const allocator_t *parent;
        uint64_t made;
        bool refused;
    };

    bool _takes(_work_t *work, size_t size)
    {
        work->refused = work->refused || size > _WORK_BYTES_MOST - work->made;
        work->made += work->refused ? 0 : size;
        return !work->refused;
    }

    void *_work_allocate(void *user_data, size_t size, size_t alignment)
    {
        _work_t *work = static_cast<_work_t *>(user_data);
        return _takes(work, size) ? core::allocate(work->parent, size, alignment) : nullptr;
    }

    void *_work_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
    {
        _work_t *work = static_cast<_work_t *>(user_data);
        bool move = PYCO_SCRIPT_MOVED_BELOW > 0 && new_size == old_size; // the setting's (core/containers.h), no work of the call's
        return move || _takes(work, new_size) ? core::reallocate(work->parent, pointer, old_size, new_size, alignment) : nullptr;
    }

    void _work_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        core::free(static_cast<_work_t *>(user_data)->parent, pointer, size, alignment);
    }

    // A program and what the model knows of it: whether it is _KNOWN's, and each function found in it, by kind.
    struct _program_slot_t
    {
        program_t *program;
        bool known;
        function_t found[PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)];
    };

    // A context and its interrupting thread, which runs until `stop` is set and is joined before the context goes.
    struct _context_slot_t
    {
        context_t *context;
        test::thread_t thread;
        uint32_t stop; // set relaxed (core/atomic.h): the join, not the flag, orders what the thread did
        uint64_t random;
        int32_t last_program; // the program the last call ran, whose trap may be read; -1 for none
        uint32_t recursion_limit; // the limits set on it, 0 the VM's own, for the oracle (R10)
        uint64_t step_budget;
    };

    void _interrupt_at_random(void *argument)
    {
        _context_slot_t *slot = static_cast<_context_slot_t *>(argument);
        test::random_t random = {.state = slot->random};
        while (core::load_relaxed(&slot->stop) == 0)
        {
            test::sleep_microseconds(20 + test::below(&random, 400));
            interrupt(slot->context);
        }
    }

    // What each operation did, printed at the end.
    struct _census_t
    {
        uint32_t compilers;
        uint32_t compiles[3]; // compiled, failed, unsupported
        uint32_t programs_destroyed;
        uint32_t found;
        uint32_t not_found;
        uint32_t contexts;
        uint32_t calls[3]; // returned, trapped, mismatched
        uint32_t interrupted;
        uint32_t limits;
        uint32_t into_mutants; // the calls whose handle names a mutant's function (AQ41)
        uint32_t work_capped;  // the calls the work bound ended (AQ200)
        uint32_t unpaid;       // the right calls the oracle ended at the unpaid cap, not made on the VM (R10)
    };

    // A right call's argument as the VM's word, as the API makes it (api_calls.cpp): the fuzz's types are these three.
    uint64_t _bits_of(const value_t &value)
    {
        switch (value.type)
        {
        case value_type_t::boolean:
            return value.as.boolean ? 1 : 0;
        case value_type_t::int32:
            return core::to_bits<int32_t>(value.as.int32);
        default:
            return core::to_bits<int64_t>(value.as.int64);
        }
    }

    // R10: whether the checking evaluator ends a right call at the unpaid cap, so it is not made on the VM. The
    // oracle's strings come from a tracker of the call's own cap; a run it ends otherwise (returned, trapped, refused)
    // says nothing here, and the call is made.
    bool _unpaid_first(const allocator_t *allocator, const _context_slot_t &machine, function_t handle, const value_t *arguments, uint32_t argument_count)
    {
        uint64_t bits[3] = {};
        for (uint32_t index = 0; index < argument_count; index++)
        {
            bits[index] = _bits_of(arguments[index]);
        }
        core::tracking_allocator_t tracked = {.parent = allocator, .limit_bytes = _RUN_BYTES_MOST};
        evaluator::outcome_t outcome = {.allocator = core::allocator_of(&tracked)};
        uint64_t unpaid_bytes = 0; // the call's own count, which the limit holds only when given (evaluator.h)
        evaluator::limits_t limits = {.recursion_limit = machine.recursion_limit != 0 ? machine.recursion_limit : VM_RECURSION_LIMIT,
                                      .step_budget = machine.step_budget != 0 ? machine.step_budget : _ORACLE_STEPS,
                                      .unpaid = &unpaid_bytes,
                                      .unpaid_limit = _UNPAID_BYTES_MOST};
        bool unpaid = evaluator::run(bytecode::program(&handle._program->verified), handle._index, {bits, argument_count}, limits, &outcome, evaluator::mode_t::checking) == evaluator::ran_t::unpaid;
        evaluator::destroy(&outcome);
        core::destroy(&tracked);
        return unpaid;
    }

    value_t _value_of(value_type_t type, uint64_t bits)
    {
        value_t value = {.type = type, .as = {}};
        switch (type)
        {
        case value_type_t::boolean:
            value.as.boolean = (bits & 1) != 0;
            break;
        case value_type_t::int32:
            value.as.int32 = static_cast<int32_t>(bits);
            break;
        default:
            value.as.int64 = static_cast<int64_t>(bits);
            break;
        }
        return value;
    }

    // Whether a call of `kind` that returned wrote what the function computes.
    bool _computed(_function_kind_t kind, const value_t *arguments, const value_t *results)
    {
        switch (kind)
        {
        case _function_kind_t::add:
            return results[0].type == value_type_t::int32 && results[0].as.int32 == static_cast<int32_t>(static_cast<int64_t>(arguments[0].as.int32) + arguments[1].as.int32);
        case _function_kind_t::negate:
            return results[0].type == value_type_t::boolean && results[0].as.boolean == !arguments[0].as.boolean;
        case _function_kind_t::accumulate:
        {
            int64_t sum = static_cast<int64_t>(static_cast<uint64_t>(arguments[1].as.int64) + static_cast<uint64_t>(arguments[0].as.int64));
            return results[0].type == value_type_t::int64 && results[0].as.int64 == sum && results[1].type == value_type_t::int64 && results[1].as.int64 == sum;
        }
        case _function_kind_t::spin:
        {
            int32_t total = 0;
            for (int32_t index = 0; index < arguments[0].as.int32; index++)
            {
                total += index % 7;
            }
            return results[0].type == value_type_t::int32 && results[0].as.int32 == total;
        }
        }
        return false;
    }

    // Whether a call of `kind` with these arguments overflows, the one trap the function itself can raise.
    bool _overflows(_function_kind_t kind, const value_t *arguments)
    {
        if (kind == _function_kind_t::add)
        {
            int64_t sum = static_cast<int64_t>(arguments[0].as.int32) + arguments[1].as.int32;
            return sum < INT32_MIN || sum > INT32_MAX;
        }
        if (kind == _function_kind_t::accumulate)
        {
            int64_t total = arguments[1].as.int64;
            int64_t value = arguments[0].as.int64;
            return (value > 0 && total > INT64_MAX - value) || (value < 0 && total < INT64_MIN - value);
        }
        return false;
    }

    // A call as it ended, which _call_expected judges.
    struct _call_t
    {
        _function_kind_t kind;
        uint32_t wrong; // 0 right, else how it was made wrong
        call_status_t status;
        trap_kind_t trap;
        uint32_t frames; // the trap's stack, when it trapped
        size_t rendered; // the rendered trap's length, when it trapped
        const value_t *arguments;
        const value_t *results;
    };

    // Whether a call ended as the API says it must: a wrong one mismatched, nothing run and no trap, whatever program
    // its handle names; a right one into the known program returned what _KNOWN computes or trapped as it may, an
    // overflow only where the arguments overflow; and a right one into a mutant, whose function kept its signature but
    // may compute anything (AQ41), returned with no trap or trapped with its stack, and never mismatched.
    bool _call_expected(bool known, const _call_t &call)
    {
        if (call.wrong != 0)
        {
            return call.status == call_status_t::mismatched && call.trap == trap_kind_t::none;
        }
        if (call.status == call_status_t::returned)
        {
            return call.trap == trap_kind_t::none && (!known || _computed(call.kind, call.arguments, call.results));
        }
        if (call.status == call_status_t::trapped)
        {
            // An interrupt or a budget anywhere; in the known program an overflow only where the arguments overflow.
            bool allowed = known ? (call.trap == trap_kind_t::integer_overflow && _overflows(call.kind, call.arguments)) || call.trap == trap_kind_t::budget_exhausted : call.trap != trap_kind_t::none;
            return allowed && call.frames >= 1 && call.rendered > 0;
        }
        return false;
    }

    // An operand drawn near the edges as often as not, so overflows happen.
    uint64_t _operand(test::random_t *random, value_type_t type)
    {
        uint64_t edge = test::below(random, 2) ? (type == value_type_t::int32 ? 0x7FFFFFF0u : 0x7FFFFFFFFFFFFFF0ull) : 0;
        uint64_t bits = edge + test::below(random, 64);
        return test::below(random, 2) ? bits : ~bits + 1;
    }
} // namespace

void api_operations_fuzzed(test::context_t *context)
{
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 3000);
    compiler_t *compilers[_POOL] = {};
    _program_slot_t programs[_POOL] = {};
    _context_slot_t contexts[_POOL] = {};
    for (uint32_t index = 0; index < _POOL; index++)
    {
        contexts[index].last_program = -1;
    }
    _census_t census = {};
    uint8_t *arena_bytes = static_cast<uint8_t *>(core::allocate(context->allocator, _ARENA_BYTES, 8));
    PYCO_SCRIPT_REQUIRE(context, arena_bytes != nullptr);
    arena_t arena = {};
    initialize(&arena, arena_bytes, _ARENA_BYTES);
    char mutated[sizeof(_KNOWN)];
    bool sound = true;
    for (uint32_t iteration = 0; iteration < count && sound; iteration++)
    {
        uint32_t slot = test::below(&random, _POOL);
        switch (test::below(&random, 14))
        {
        case 0: // a compiler made or destroyed
            if (compilers[slot])
            {
                destroy(compilers[slot]);
                compilers[slot] = nullptr;
            }
            else
            {
                compilers[slot] = create_compiler({.allocator = context->allocator});
                sound = compilers[slot] != nullptr;
                if (sound)
                {
                    api::grow_tested(compilers[slot], {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}); // the compile-time program's equality (006/04 R19)
                }
                if (!sound)
                {
                    printf("the API fuzz, seed %llu, iteration %u: create_compiler gave none\n", static_cast<unsigned long long>(seed), iteration);
                }
                census.compilers++;
            }
            break;
        case 1: // a compile into an empty program slot: _KNOWN, from files or as one text, _FAILING, or _KNOWN mutated
        {
            compiler_t *compiler = compilers[test::below(&random, _POOL)];
            if (!compiler || programs[slot].program)
            {
                break;
            }
            uint32_t which = test::below(&random, 4);
            const char *text = which == 2 ? _FAILING : _KNOWN;
            if (which == 3)
            {
                memcpy(mutated, _KNOWN, sizeof(_KNOWN));
                for (uint32_t change = 1 + test::below(&random, 3); change > 0; change--)
                {
                    mutated[test::below(&random, sizeof(_KNOWN) - 1)] = static_cast<char>(32 + test::below(&random, 95));
                }
                text = mutated;
            }
            program_t *program = nullptr;
            compiled_t compiled = compiled_t::none;
            // At the tests' step limit (R30's test mode, 006-05's F5), so a mutant's constant that loops ends quick.
            if (which == 1)
            {
                const api_file_t file = {"main.pyco", text};
                const api_files_t files = {&file, 1};
                compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = test::below(&random, 2) == 0, .without_debug_info = false, .warnings_as_errors = false, .compile_time_steps = compile_time::TEST_STEPS}, &program);
            }
            else
            {
                compiled = compile_text(compiler, text_of(text), {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = test::below(&random, 2) == 0, .warnings_as_errors = false, .compile_time_steps = compile_time::TEST_STEPS}, &program);
            }
            // _KNOWN compiles and _FAILING fails; a mutant may do either, or be unsupported, and nothing is refused or
            // faults on the heap. A program comes exactly with `compiled`, a failure with a diagnostic.
            bool expected = which < 2 ? compiled == compiled_t::compiled : which == 2 ? compiled == compiled_t::failed
                                                                                      : compiled == compiled_t::compiled || compiled == compiled_t::failed || compiled == compiled_t::unsupported;
            expected = expected && (program != nullptr) == (compiled == compiled_t::compiled) && (compiled != compiled_t::failed || diagnostic_count(compiler) > 0);
            if (!expected)
            {
                printf("the API fuzz, seed %llu, iteration %u: compile %u ended %u\n", static_cast<unsigned long long>(seed), iteration, which, static_cast<uint32_t>(compiled));
                destroy(program);
                sound = false;
                break;
            }
            census.compiles[compiled == compiled_t::compiled ? 0 : compiled == compiled_t::failed ? 1
                                                                                                  : 2]++;
            programs[slot] = {.program = program, .known = which < 2, .found = {}};
            break;
        }
        case 2: // a program destroyed: its handles go with it, and so do the traps of the calls that ran it
            if (!programs[slot].program)
            {
                break;
            }
            destroy(programs[slot].program);
            programs[slot] = {};
            for (uint32_t index = 0; index < _POOL; index++)
            {
                contexts[index].last_program = contexts[index].last_program == static_cast<int32_t>(slot) ? -1 : contexts[index].last_program;
            }
            census.programs_destroyed++;
            break;
        case 3: // a lookup, by a right or a wrong name or signature
        {
            _program_slot_t *shown = &programs[slot];
            if (!shown->program)
            {
                break;
            }
            uint32_t kind = test::below(&random, PYCO_SCRIPT_COUNT_OF(_FUNCTIONS));
            uint32_t wrong = test::below(&random, 3); // 0 right, 1 another function's signature, 2 a name none has
            const _known_function_t &function = _FUNCTIONS[kind];
            const _known_function_t &other = _FUNCTIONS[(kind + 1) % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)];
            function_t found = find(shown->program, text_of(wrong == 2 ? "absent" : function.name), wrong == 1 ? other.signature : function.signature);
            if (wrong == 0 && found._program != nullptr)
            {
                shown->found[kind] = found;
            }
            // In the known program a right lookup finds its function and a wrong one none; in a mutant either may.
            bool expected = !shown->known || (found._program != nullptr) == (wrong == 0);
            if (!expected)
            {
                printf("the API fuzz, seed %llu, iteration %u: find %s, wrong %u\n", static_cast<unsigned long long>(seed), iteration, function.name, wrong);
                sound = false;
            }
            census.found += found._program != nullptr ? 1 : 0;
            census.not_found += found._program == nullptr ? 1 : 0;
            break;
        }
        case 4: // a context made, with its interrupting thread, or destroyed after the thread is joined
            if (contexts[slot].context)
            {
                core::store_relaxed(&contexts[slot].stop, 1);
                test::join_thread(&contexts[slot].thread);
                destroy(contexts[slot].context);
                contexts[slot] = {.context = nullptr, .thread = {}, .stop = 0, .random = 0, .last_program = -1};
            }
            else
            {
                context_t *made = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = test::below(&random, 2) ? 1u : 0u});
                sound = made != nullptr;
                contexts[slot] = {.context = made, .thread = {}, .stop = 0, .random = test::next(&random), .last_program = -1};
                if (!sound)
                {
                    printf("the API fuzz, seed %llu, iteration %u: create_context gave none\n", static_cast<unsigned long long>(seed), iteration);
                }
                else if (!test::start_thread(&contexts[slot].thread, _interrupt_at_random, &contexts[slot]))
                {
                    // The context goes with no thread to join.
                    printf("the API fuzz, seed %llu, iteration %u: its interrupting thread did not start\n", static_cast<unsigned long long>(seed), iteration);
                    destroy(contexts[slot].context);
                    contexts[slot] = {.context = nullptr, .thread = {}, .stop = 0, .random = 0, .last_program = -1};
                    sound = false;
                }
                census.contexts++;
            }
            break;
        case 5: // limits changed between entries
            if (contexts[slot].context)
            {
                contexts[slot].recursion_limit = 1 + test::below(&random, 64);
                contexts[slot].step_budget = test::below(&random, 2) ? 0 : 50 + test::below(&random, 100000);
                set_limits(contexts[slot].context, contexts[slot].recursion_limit, contexts[slot].step_budget);
                census.limits++;
            }
            break;
        default: // a call, made right or wrong one way
        {
            // Any context there is, and any function found, or found now in a known program: calls are most of a run.
            _context_slot_t *machine = nullptr;
            for (uint32_t step = 0; step < _POOL && !machine; step++)
            {
                machine = contexts[(slot + step) % _POOL].context ? &contexts[(slot + step) % _POOL] : nullptr;
            }
            uint32_t program_slot = test::below(&random, _POOL);
            uint32_t kind = test::below(&random, PYCO_SCRIPT_COUNT_OF(_FUNCTIONS));
            function_t handle = {};
            for (uint32_t step = 0; step < _POOL * PYCO_SCRIPT_COUNT_OF(_FUNCTIONS) && handle._program == nullptr; step++)
            {
                uint32_t at = (program_slot * PYCO_SCRIPT_COUNT_OF(_FUNCTIONS) + kind + step) % (_POOL * PYCO_SCRIPT_COUNT_OF(_FUNCTIONS));
                _program_slot_t *shown = &programs[at / PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)];
                if (shown->program && shown->known && shown->found[at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)]._program == nullptr)
                {
                    shown->found[at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)] = find(shown->program, text_of(_FUNCTIONS[at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)].name), _FUNCTIONS[at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)].signature);
                }
                handle = shown->program ? shown->found[at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS)] : function_t{};
                program_slot = at / PYCO_SCRIPT_COUNT_OF(_FUNCTIONS);
                kind = at % PYCO_SCRIPT_COUNT_OF(_FUNCTIONS);
            }
            if (!machine || handle._program == nullptr)
            {
                break;
            }
            const _known_function_t &function = _FUNCTIONS[kind];
            value_t arguments[3] = {};
            for (uint32_t index = 0; index < function.signature.parameter_count; index++)
            {
                value_type_t type = function.signature.parameters[index].type;
                arguments[index] = _value_of(type, type == value_type_t::boolean ? test::below(&random, 2) : _operand(&random, type));
            }
            if (static_cast<_function_kind_t>(kind) == _function_kind_t::spin)
            {
                arguments[0].as.int32 = static_cast<int32_t>(test::below(&random, 5000));
            }
            uint32_t argument_count = function.signature.parameter_count;
            uint32_t result_count = function.written;
            // 0 right; 1 a zero handle; 2 an argument too many; 3 one too few; 4 an argument's type; 5 a result too
            // many; 6 a bool that is neither 0 nor 1.
            uint32_t wrong = test::below(&random, 2) ? 0 : 1 + test::below(&random, 6);
            if (wrong == 1)
            {
                handle = {};
            }
            argument_count += wrong == 2 ? 1 : 0;
            argument_count -= wrong == 3 ? 1 : 0;
            if (wrong == 4)
            {
                arguments[0].type = arguments[0].type == value_type_t::int32 ? value_type_t::int64 : value_type_t::int32;
            }
            result_count += wrong == 5 ? 1 : 0;
            if (wrong == 6)
            {
                arguments[0] = {.type = value_type_t::boolean, .as = {.uint8 = static_cast<uint8_t>(2 + test::below(&random, 254))}};
                wrong = function.signature.parameters[0].type == value_type_t::boolean ? 6 : 4;
            }
            value_t results[3] = {};
            if (wrong == 0 && _unpaid_first(context->allocator, *machine, handle, arguments, argument_count))
            {
                census.unpaid++;
                break;
            }
            // N16: each call's strings from a capped run allocator, a tracker the call leaves empty or the header's
            // arena, by turns, the arena reset once the call has ended.
            _work_t work = {.parent = context->allocator, .made = 0, .refused = false};
            const allocator_t working = {.allocate = _work_allocate, .reallocate = _work_reallocate, .free = _work_free, .user_data = &work};
            core::tracking_allocator_t run = {.parent = &working, .limit_bytes = _RUN_BYTES_MOST};
            reset(&arena);
            const allocator_t *run_allocator = iteration % 2 == 0 ? core::allocator_of(&run) : allocator_of(&arena);
            call_status_t status = call(machine->context, handle, arguments, argument_count, results, result_count, {.run_allocator = run_allocator, .step_budget = 0});
            trap_t trapped = trap(machine->context);
            if (core::live_count(&run) != 0 || core::error_count(&run) != 0)
            {
                printf("the API fuzz, seed %llu, iteration %u: call %s left a string of its run allocator's\n", static_cast<unsigned long long>(seed), iteration, function.name);
                sound = false;
            }
            core::destroy(&run);
            census.work_capped += work.refused ? 1 : 0;
            // The handle's program, the known one or a mutant a lookup found the function in, which the call is
            // judged by (AQ41).
            bool known = programs[program_slot].known;
            _call_t ended = {.kind = static_cast<_function_kind_t>(kind), .wrong = wrong, .status = status, .trap = trapped.kind, .frames = 0, .rendered = 0, .arguments = arguments, .results = results};
            if (status == call_status_t::trapped)
            {
                ended.frames = trap_frame_count(machine->context);
                ended.rendered = render_trap(machine->context).length;
                census.interrupted += trapped.kind == trap_kind_t::budget_exhausted ? 1 : 0;
            }
            machine->last_program = wrong != 0 ? -1 : static_cast<int32_t>(program_slot);
            census.into_mutants += known ? 0 : 1;
            if (!_call_expected(known, ended))
            {
                printf("the API fuzz, seed %llu, iteration %u: call %s into %s, wrong %u, status %u, trap %u\n", static_cast<unsigned long long>(seed), iteration, function.name, known ? "the known program" : "a mutant", wrong, static_cast<uint32_t>(status), static_cast<uint32_t>(trapped.kind));
                sound = false;
            }
            census.calls[status == call_status_t::returned ? 0 : status == call_status_t::trapped ? 1
                                                                                                  : 2]++;
            break;
        }
        }
    }
    for (uint32_t index = 0; index < _POOL; index++)
    {
        if (contexts[index].context)
        {
            core::store_relaxed(&contexts[index].stop, 1);
            test::join_thread(&contexts[index].thread);
            destroy(contexts[index].context);
        }
        destroy(programs[index].program);
        destroy(compilers[index]);
    }
    core::free(context->allocator, arena_bytes, _ARENA_BYTES, 8);
    printf("pyco-script-api-tests: the API fuzz, seed %llu: %u compilers, compiles %u compiled %u failed %u unsupported, %u programs destroyed, finds %u found %u not, %u contexts, %u limits, calls %u returned %u trapped (%u budget_exhausted) %u mismatched, %u of the calls into mutants, %u ended by the work bound, %u ended at the unpaid cap by the oracle and not made (R10)\n",
           static_cast<unsigned long long>(seed), census.compilers, census.compiles[0], census.compiles[1], census.compiles[2], census.programs_destroyed, census.found, census.not_found, census.contexts, census.limits, census.calls[0], census.calls[1], census.interrupted, census.calls[2], census.into_mutants, census.work_capped, census.unpaid);
    PYCO_SCRIPT_CHECK(context, sound && census.calls[0] > 0 && census.calls[2] > 0);
}

// AQ41: a call into a mutant, a _KNOWN whose add returns `a + 6`, judged as the mutant runs: its add of two operands
// that overflow in _KNOWN returns, as the mutant computes, which _call_expected accepts for a mutant and rejects for
// the known program. A judgement that took every program for _KNOWN failed the long API fuzz at 320,000 operations.
void a_call_into_a_mutant_is_judged_as_it_runs(test::context_t *context)
{
    char mutant[sizeof(_KNOWN)];
    memcpy(mutant, _KNOWN, sizeof(_KNOWN));
    char *sum = strstr(mutant, "return a + b");
    PYCO_SCRIPT_REQUIRE(context, sum != nullptr);
    sum[strlen("return a + ")] = '6';
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, mutant);
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    function_t add = program ? find(program, text_of("add"), _FUNCTIONS[static_cast<uint32_t>(_function_kind_t::add)].signature) : function_t{};
    PYCO_SCRIPT_CHECK(context, machine != nullptr && add._program == program && program != nullptr);
    if (machine && add._program)
    {
        value_t arguments[2] = {{.type = value_type_t::int32, .as = {.int32 = 2147483625}}, {.type = value_type_t::int32, .as = {.int32 = 2147483637}}};
        value_t results[1] = {};
        call_status_t status = call(machine, add, arguments, 2, results, 1);
        _call_t ended = {.kind = _function_kind_t::add, .wrong = 0, .status = status, .trap = trap(machine).kind, .frames = 0, .rendered = 0, .arguments = arguments, .results = results};
        PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && results[0].as.int32 == 2147483631);
        PYCO_SCRIPT_CHECK(context, _overflows(_function_kind_t::add, arguments));
        PYCO_SCRIPT_CHECK(context, _call_expected(false, ended));
        PYCO_SCRIPT_CHECK(context, !_call_expected(true, ended));
    }
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

// R10 (005/11, AQ202): the oracle run before a right call ends one whose unpaid work passes the cap, so it is not made
// on the VM, and lets one under it through. `copies` copies a 64 KB fixed array each round: 5,000 rounds pass the
// 2^28 bytes, two do not.
void the_oracle_ends_unpaid_work_before_the_vm(test::context_t *context)
{
    static const char COPIES[] = "export spin :: function(n int) int {\n    big := [16384]int{}\n    total := 0\n    for index in 0 ..< n {\n        again := big\n"
                                 "        again[index % 16384] = index\n        total += again[(index + 1) % 16384] + again[index % 16384]\n    }\n    return total\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = compile_printed(compiler, COPIES);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const _known_function_t &spin = _FUNCTIONS[static_cast<uint32_t>(_function_kind_t::spin)];
    function_t handle = find(program, text_of(spin.name), spin.signature);
    PYCO_SCRIPT_REQUIRE(context, handle._program == program);
    _context_slot_t machine = {.context = nullptr, .thread = {}, .stop = 0, .random = 0, .last_program = -1, .recursion_limit = 0, .step_budget = 0};
    value_t many = _value_of(value_type_t::int32, 5000);
    value_t two = _value_of(value_type_t::int32, 2);
    PYCO_SCRIPT_CHECK(context, _unpaid_first(context->allocator, machine, handle, &many, 1));
    PYCO_SCRIPT_CHECK(context, !_unpaid_first(context->allocator, machine, handle, &two, 1));
    destroy(program);
    destroy(compiler);
}
