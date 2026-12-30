// tests/semantic/kind_limit_tests.cpp - each kind of work reaches the step limit (18, plans/006-abstraction 04 R24,
// R27): the measure's own programs (tools/constant_kinds.inc), each a constant `K :: work(k)` with k one iteration past
// the limit, end E9903 at the constant, once; and the loop's one iteration within it compiles, so the limit's edge is
// the compiler's as the VM counts it. The limit is the tests' lowered one (R30's test mode, `compile_time_steps`),
// where every kind's count is quick; the step option held to the language's own on one kind, and the language's limit
// itself held by `pyco-script-step-limit-edge` on release.
//
// A kind's steps are counted exactly first, by the compiles that run its constant at 1, 2 and 3 iterations, less what
// the program's other constants take: its setup's steps and its steps an iteration, which are the same at each. A kind
// whose setup alone passes the limit reaches it at one iteration, and the case says so: its E9903 is its setup's. Each
// kind's steps an iteration are held to what it states (constant_kind_check), as the measure holds them.
//
// A chain (AQ662) runs rows that other kinds run, each line on the last one's result, to measure how long one waits for
// the next, and a fork (AQ667) a branch by a random bit, to measure one that can't be foreseen: their statements are
// held as the others', and the limit's edge by the others alone.
//
// R30's reading is held in code (AQ515): every row and every table's selecting value has its kinds or its reason
// (tools/constant_rows.inc), so a row added without a measure fails here.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>
#include <pyco-script/src/bytecode/bytecode.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/vm/vm_charging.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

#include "../../tools/constant_kinds.inc"
#include "../../tools/constant_rows.inc"

namespace
{
    char _text[CONSTANT_KIND_ROOM];

    // `text` compiled: whether it compiled, and its listing's E9903s and errors of any code.
    struct _compiled_t
    {
        bool compiled;
        uint32_t limits;
        uint32_t errors;
    };

    // `text` compiled as a host compiles it, but at the step limit `limit`, the tests' lowered one when not given (0
    // the language's).
    _compiled_t _compile(compiler_t *compiler, const char *text, uint64_t limit = compile_time::TEST_STEPS)
    {
        compile_options_t options = constant_kind_counting_options();
        options.unoptimized = false;
        options.compile_time_steps = limit;
        program_t *made = nullptr;
        compiled_t ended = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &made);
        _compiled_t result = {.compiled = ended == compiled_t::compiled, .limits = 0, .errors = 0};
        if (!result.compiled)
        {
            // The listing is a text of its length, with no zero after it.
            text_t listing = diagnostics_text(compiler);
            core::string_view_t left = {listing.data, listing.length};
            uint32_t at = 0;
            while (core::find_bytes(left, core::text("error E"), &at))
            {
                left = core::slice(left, at, left.length);
                result.errors++;
                result.limits += core::starts_with(left, core::text("error E9903")) ? 1 : 0;
                left = core::slice(left, 1, left.length);
            }
            if (result.limits != 1 || result.errors != 1)
            {
                printf("%.*s\n", static_cast<int>(listing.length), listing.data);
            }
        }
        if (made != nullptr)
        {
            destroy(made);
        }
        return result;
    }
}

void each_kind_of_work_reaches_the_step_limit(test::context_t *context)
{
    compiler_t *compiler = create_compiler();
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    uint32_t by_setup = 0;
    for (const constant_kind_t &kind : CONSTANT_KINDS)
    {
        PYCO_SCRIPT_REQUIRE(context, constant_kind_program(kind, UINT32_MAX, false, _text, sizeof _text)); // its longest text
        uint64_t others = constant_kind_steps(compiler, kind, 0, true, _text, sizeof _text);
        // Its steps at 2, 3 and 4 iterations: what the first owes is rounded down with what the setup before it owes
        // (07/06), so only the later ones' differences are an iteration's alone.
        uint64_t counted[3] = {};
        bool compiled = others != UINT64_MAX;
        for (uint32_t steps = 2; compiled && steps <= 4; steps++)
        {
            uint64_t taken = constant_kind_steps(compiler, kind, steps, false, _text, sizeof _text);
            compiled = taken != UINT64_MAX;
            counted[steps - 2] = taken - others;
        }
        PYCO_SCRIPT_CHECK(context, compiled);
        if (!compiled)
        {
            text_t listing = diagnostics_text(compiler);
            printf("%s: not compiled: %.*s\n", kind.name, static_cast<int>(listing.length), listing.data);
            continue;
        }
        uint64_t iteration = counted[1] - counted[0];
        bool linear = counted[1] > counted[0] && counted[2] - counted[1] == iteration;
        if (!linear)
        {
            printf("%s: its steps at 2, 3 and 4 iterations %llu, %llu, %llu\n", kind.name, static_cast<unsigned long long>(counted[0]), static_cast<unsigned long long>(counted[1]), static_cast<unsigned long long>(counted[2]));
        }
        PYCO_SCRIPT_CHECK(context, linear);
        if (!linear)
        {
            continue;
        }
        // Its steps an iteration are what it states (AQ511): its instructions (R30) and its charges at
        // bytecode/charges.h's rates, and a map's probes within their bound, so a charge or codegen changed without its
        // kind is seen here too.
        constant_check_t check = constant_kind_check(kind, iteration, 1, 1);
        if (!check.held)
        {
            printf("%s: %llu steps an iteration, %llu charged; %llu instructions stated, %lld given by its steps less its charges\n", kind.name, static_cast<unsigned long long>(iteration),
                   static_cast<unsigned long long>(check.charged), static_cast<unsigned long long>(kind.instructions), static_cast<long long>(kind.instructions) + static_cast<long long>(check.rest));
        }
        PYCO_SCRIPT_CHECK(context, check.held);
        if (strncmp(kind.name, "chain-", 6) == 0 || strncmp(kind.name, "fork-", 5) == 0)
        {
            continue;
        }
        // Its setup's steps, and the iterations past the limit: within at `within`, past at one more.
        uint64_t setup = counted[0] - 2 * iteration;
        bool setup_passes = setup >= compile_time::TEST_STEPS;
        uint64_t within = setup_passes ? 0 : (compile_time::TEST_STEPS - setup) / iteration;
        by_setup += setup_passes ? 1 : 0;
        PYCO_SCRIPT_REQUIRE(context, within < UINT32_MAX);
        PYCO_SCRIPT_REQUIRE(context, constant_kind_program(kind, static_cast<uint32_t>(within + 1), false, _text, sizeof _text));
        _compiled_t past = _compile(compiler, _text);
        bool limited = !past.compiled && past.limits == 1 && past.errors == 1;
        printf("pyco-script-semantic-tests: %-17s setup %llu steps, %llu an iteration; %llu iterations %s%s\n", kind.name, static_cast<unsigned long long>(setup), static_cast<unsigned long long>(iteration),
               static_cast<unsigned long long>(within + 1), limited ? "E9903" : "NOT E9903", setup_passes ? ", by its setup alone" : "");
        PYCO_SCRIPT_CHECK(context, limited);
        // The loop's edge: within the limit by its last iteration, it compiles.
        if (&kind == CONSTANT_KINDS)
        {
            PYCO_SCRIPT_REQUIRE(context, constant_kind_program(kind, static_cast<uint32_t>(within), false, _text, sizeof _text));
            _compiled_t edge = _compile(compiler, _text);
            printf("pyco-script-semantic-tests: the loop at %llu iterations, %llu steps: %s\n", static_cast<unsigned long long>(within), static_cast<unsigned long long>(setup + within * iteration), edge.compiled ? "compiled" : "NOT COMPILED");
            PYCO_SCRIPT_CHECK(context, edge.compiled);
        }
    }
    printf("pyco-script-semantic-tests: %u kinds of %u reach the limit by their setup alone\n", by_setup, static_cast<uint32_t>(PYCO_SCRIPT_COUNT_OF(CONSTANT_KINDS)));
    destroy(compiler);
}

// R30's test mode on one kind, the loop: the option set to the language's limit gives the verdicts and the counts that
// 0 gives, within the tests' lowered limit and one iteration past it, where the lowered limit alone is E9903.
void the_step_option_at_the_languages_limit_is_the_language(test::context_t *context)
{
    compiler_t *compiler = create_compiler();
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const constant_kind_t &kind = CONSTANT_KINDS[0];
    PYCO_SCRIPT_REQUIRE(context, strcmp(kind.name, "loop") == 0);
    uint64_t others = constant_kind_steps(compiler, kind, 0, true, _text, sizeof _text);
    uint64_t one = constant_kind_steps(compiler, kind, 1, false, _text, sizeof _text);
    uint64_t two = constant_kind_steps(compiler, kind, 2, false, _text, sizeof _text);
    PYCO_SCRIPT_REQUIRE(context, others == 0 && one != UINT64_MAX && two != UINT64_MAX && two > one);
    uint64_t iteration = two - one;
    uint64_t past = (compile_time::TEST_STEPS - (one - iteration)) / iteration + 1;
    PYCO_SCRIPT_REQUIRE(context, past < UINT32_MAX);
    const uint64_t LIMITS[] = {0, compile_time::STEPS, compile_time::TEST_STEPS};
    const uint64_t COUNTS[] = {1000, past};
    for (uint64_t count : COUNTS)
    {
        PYCO_SCRIPT_REQUIRE(context, constant_kind_program(kind, static_cast<uint32_t>(count), false, _text, sizeof _text));
        _compiled_t verdicts[3] = {};
        uint64_t steps[3] = {};
        for (uint32_t index = 0; index < 3; index++)
        {
            verdicts[index] = _compile(compiler, _text, LIMITS[index]);
            steps[index] = compiler->constant_steps;
        }
        bool alike = verdicts[0].compiled == verdicts[1].compiled && verdicts[0].limits == verdicts[1].limits && verdicts[0].errors == verdicts[1].errors && steps[0] == steps[1];
        bool lowered = count == past ? !verdicts[2].compiled && verdicts[2].limits == 1 && verdicts[2].errors == 1 : verdicts[2].compiled && steps[2] == steps[0];
        printf("pyco-script-semantic-tests: the loop at %llu iterations: %s and %llu steps by 0, %s and %llu by the language's %llu, %s by the lowered %llu\n", static_cast<unsigned long long>(count),
               verdicts[0].compiled ? "compiled" : "refused", static_cast<unsigned long long>(steps[0]), verdicts[1].compiled ? "compiled" : "refused", static_cast<unsigned long long>(steps[1]),
               static_cast<unsigned long long>(compile_time::STEPS), verdicts[2].compiled ? "compiled" : "E9903", static_cast<unsigned long long>(compile_time::TEST_STEPS));
        // Past the lowered limit, the language's compiles it once its limit is the higher (R27's measure sets it).
        bool language = count == past ? verdicts[0].compiled == (compile_time::STEPS > compile_time::TEST_STEPS) : verdicts[0].compiled;
        PYCO_SCRIPT_CHECK(context, language && alike && lowered);
    }
    destroy(compiler);
}

namespace
{
    // Whether `kind` states a FIXED charge of `entry` (a table's), or of `row` (1 + its opcode) when `entry` is null.
    bool _charges(const constant_kind_t &kind, const uint32_t *entry, uint32_t row)
    {
        bool found = false;
        for (uint32_t index = 0; index < CONSTANT_CHARGES && kind.charges[index].rate != nullptr; index++)
        {
            const constant_charge_t &charge = kind.charges[index];
            found = found || (charge.rate == &constant_rates::FIXED && (entry != nullptr ? charge.entry == entry : charge.row == row));
        }
        return found;
    }

    // Every kind there is: a constant's, and those an entry runs (07/06-4), whose rows cost what they cost anywhere.
    constexpr uint32_t _KIND_COUNT = PYCO_SCRIPT_COUNT_OF(CONSTANT_KINDS) + PYCO_SCRIPT_COUNT_OF(ENTRY_KINDS);

    const constant_kind_t &_kind_at(uint32_t place)
    {
        const uint32_t constants = PYCO_SCRIPT_COUNT_OF(CONSTANT_KINDS);
        return place < constants ? CONSTANT_KINDS[place] : ENTRY_KINDS[place - constants];
    }

    // `table`'s entries checked: each at its value's index, its kinds, its reason or the row its charge is made of, and
    // no two of them, that charge that row's and what is added (AQ808), its kinds exactly
    // the kinds whose FIXED charges name it (`entries`, the table's own, or the rows' when null), and a row with a
    // reason charged no fixed steps (`fixed[index]`, its fixed charge). Each fault printed; the count returned.
    uint32_t _rows_faults(const char *table, const constant_charge_row_t *rows, uint32_t count, const uint32_t *fixed, const uint32_t *entries)
    {
        uint32_t faults = 0;
        for (uint32_t index = 0; index < count; index++)
        {
            const constant_charge_row_t &row = rows[index];
            bool kinds = row.kinds[0] != 0;
            bool reason = row.reason[0] != 0;
            bool made = row.made_of != 0;
            const char *fault = row.value != index ? "not at its value's index, or listed twice" : static_cast<uint32_t>(kinds) + static_cast<uint32_t>(reason) + static_cast<uint32_t>(made) != 1 ? "not one of kinds, a reason and another row" : reason && fixed[index] != 0 ? "a reason, and a fixed charge" : nullptr;
            if (fault == nullptr && made)
            {
                fault = row.made_of > count || rows[row.made_of - 1].made_of != 0 ? "made of no row, or of one that is made itself" : fixed[index] != fixed[row.made_of - 1] + row.added ? "not the charge of the row it is made of and what is added" : nullptr;
            }
            const uint32_t *entry = entries != nullptr ? &entries[index] : nullptr;
            uint32_t named = 0;
            for (const char *at = row.kinds; fault == nullptr && *at != 0;)
            {
                const char *end = strstr(at, ", ");
                size_t length = end != nullptr ? static_cast<size_t>(end - at) : strlen(at);
                const constant_kind_t *found = nullptr;
                for (uint32_t place = 0; found == nullptr && place < _KIND_COUNT; place++)
                {
                    const constant_kind_t &kind = _kind_at(place);
                    found = strlen(kind.name) == length && memcmp(kind.name, at, length) == 0 ? &kind : nullptr;
                }
                fault = found == nullptr ? "a kind neither list has" : !_charges(*found, entry, index + 1) ? "a kind named whose charges do not name it" : nullptr;
                named++;
                at = end != nullptr ? end + 2 : at + length;
            }
            uint32_t charging = 0;
            for (uint32_t place = 0; place < _KIND_COUNT; place++)
            {
                charging += _charges(_kind_at(place), entry, index + 1) ? 1 : 0;
            }
            fault = fault == nullptr && charging != named ? "a kind whose charges name it, not named" : fault;
            if (fault != nullptr)
            {
                printf("pyco-script-semantic-tests: %s's entry %u (%s): %s\n", table, index, row.name, fault);
                faults++;
            }
        }
        return faults;
    }
} // namespace

// AQ515: every row a compile-time run dispatches, and every value that selects a fixed table's entry, has the kinds
// that measure it, the reason it costs at most 2 instructions, or the row its charge is made of
// (tools/constant_rows.inc), each at its value's index;
// its kinds are exactly those whose FIXED charges name it, and a row with a reason pays no fixed charge.
void every_row_has_its_kind_or_its_reason(test::context_t *context)
{
    uint32_t opcode_fixed[CONSTANT_OPCODE_COUNT] = {};
    for (uint32_t index = 0; index < CONSTANT_OPCODE_COUNT; index++)
    {
        opcode_fixed[index] = bytecode::CHARGES.rows[index];
    }
    PYCO_SCRIPT_CHECK(context, CONSTANT_OPCODE_COUNT == bytecode::opcode_count());
    uint32_t faults = _rows_faults("the rows", CONSTANT_OPCODE_ROWS, CONSTANT_OPCODE_COUNT, opcode_fixed, nullptr);
    faults += _rows_faults("CHARGES.narrow", CONSTANT_NARROW_ROWS, bytecode::NARROW_ENTRIES, bytecode::CHARGES.narrow, bytecode::CHARGES.narrow);
    faults += _rows_faults("CHARGES.math_float32", CONSTANT_MATH_FLOAT32_ROWS, core::MATH_FUNCTION_COUNT, bytecode::CHARGES.math_float32, bytecode::CHARGES.math_float32);
    faults += _rows_faults("CHARGES.math_float64", CONSTANT_MATH_FLOAT64_ROWS, core::MATH_FUNCTION_COUNT, bytecode::CHARGES.math_float64, bytecode::CHARGES.math_float64);
    faults += _rows_faults("CHARGES.vector_math", CONSTANT_VECTOR_MATH_ROWS, core::MATH_FUNCTION_COUNT, bytecode::CHARGES.vector_math, bytecode::CHARGES.vector_math);
    faults += _rows_faults("CHARGES.matrix", CONSTANT_MATRIX_ROWS, core::MATRIX_FUNCTION_COUNT, bytecode::CHARGES.matrix, bytecode::CHARGES.matrix);
    faults += _rows_faults("CHARGES.strings", CONSTANT_STRINGS_ROWS, bytecode::BUILT_IN_COUNT, bytecode::CHARGES.strings, bytecode::CHARGES.strings);
    faults += _rows_faults("CHARGES.array", CONSTANT_ARRAY_ROWS, bytecode::ARRAY_METHOD_COUNT, bytecode::CHARGES.array, bytecode::CHARGES.array);
    printf("pyco-script-semantic-tests: R30's reading: %u rows and %u table entries, %u faults\n", CONSTANT_OPCODE_COUNT,
           bytecode::NARROW_ENTRIES + 3 * core::MATH_FUNCTION_COUNT + core::MATRIX_FUNCTION_COUNT + bytecode::BUILT_IN_COUNT + bytecode::ARRAY_METHOD_COUNT, faults);
    PYCO_SCRIPT_CHECK(context, faults == 0);
}
