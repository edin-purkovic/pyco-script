// tools/constant_measure.cpp - pyco-script-constant-measure: R7's measure for R24 (plans/006-abstraction 04 Q7, R7,
// R24, R25). At compile time the budget counts the work that grows with data as steps, so a byte's and an element's
// rates are set against a step of 20's, a loop's iteration, and then the step limit, so the slowest constant inside it
// takes a few seconds. Each kind (constant_kinds.inc, which the semantic suite's cases of E9903 read too) is a
// constant `K :: work(k)` whose `work` makes its data once and then does its work k times, one iteration each, each
// iteration moving or making a known count of units (bytes or elements); it is compiled through the public API
// (`compile_text`), and its time is the least of `--runs=N` compiles (3). A kind's figure is the time an iteration
// from two counts of iterations, so the data's making cancels: (t(k2) - t(k1)) / (k2 - k1), k1 the kind's first count
// and k2 its second doubled until that compile alone takes `--seconds` (0.25), the last count before a refusal, so
// the difference is long against the timer's noise; a kind refused at its own counts FAILED. Then the time a unit,
// how many loop iterations a unit costs, and the rate over 1024 R27's rule gives it. Beside it, the steps an
// iteration costs as the compile-time VM counts them, exact, from `work` run at the two counts on that VM with no
// budget (R25), and so the time a charged step; the slowest kind's time a step gives the table of candidate limits.
// A kind's count passes the step limit, so its timed compiles set the limit past every count by the test mode
// (`compile_options_t::compile_time_steps`); its counted ones keep the tests' lowered limit.
// Each kind's page faults an iteration are printed beside its time (getrusage, around the compiles its time is from):
// a kind that makes megabytes may take fresh pages from the system or be given its own back, which moves its time
// between two runs and leaves the loop's as it was.
//
// Two kinds are not linear in their iterations and are given apart:
// - keys that share one place, inserted: the check that a map's cost grows with its probes alone. The keys here are
//   chosen through the inverse of the VM's integer key hash (`core::mix64`, seed 0) to share the hash's high 32 bits,
//   which decide the home slot at every size, so the insertion of a key after i others passes i slots to find it
//   missing and i to place it, and a growth from k entries places them again, k (k - 1) / 2 (`_collision_probes`).
//   Its time is given for n from 2^10 to 2^14, and a probe's time from it, over the probes the VM counts: its steps
//   against the same count of keys that each have a home of their own are those probes' exactly, or it FAILED. The
//   probe's rate is map-find-collided's to decide (AQ516);
// - the depth: a chain of `--depth` calls (18: 1,024), each frame holding a fixed array, its frame's memory counted
//   past the first 64 KiB (18, R6): the largest frame whose chain at the full depth compiles, and its time.
//
// It times, so it runs alone on the machine at pressure level 1 (CLAUDE.md), on `release` and on `debug`, by hand;
// never in ctest. With `--steps` it times nothing: each kind's program is compiled at no iterations and its steps an
// iteration counted, a check of the kinds that may share the machine.
// Either way every rate of charges.cpp is decided by a kind, read from the file's text, or it FAILED (AQ516).
// With `--arguments` it times each math function natively at its candidate arguments, warmed, in two passes and a
// confirmation of the five slowest, and prints the confirmed worst and the fastest (`_worst_arguments`), which the
// math kinds run; it times, so it runs alone as the measure does.
// Usage: pyco-script-constant-measure [--runs=N] [--seconds=S] [--kinds=a,b,...] [--depth=N] [--steps] [--arguments]

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>
#include <pyco-script/src/bytecode/bytecode.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/math.h>
#include <pyco-script/src/vm/vm_compile_time.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

using namespace pyco_script;

#include "constant_kinds.inc"

namespace
{
    constexpr uint64_t MEMORY_LIMIT = uint64_t{1} << 24;

    uint64_t _now()
    {
        timespec now = {};
        clock_gettime(CLOCK_UPTIME_RAW, &now);
        return static_cast<uint64_t>(now.tv_sec) * 1000000000ull + static_cast<uint64_t>(now.tv_nsec);
    }

    // The page faults this process has taken: the pages the system gave it at their first touch, and any it read back.
    uint64_t _page_faults()
    {
        rusage used = {};
        getrusage(RUSAGE_SELF, &used);
        return static_cast<uint64_t>(used.ru_minflt) + static_cast<uint64_t>(used.ru_majflt);
    }

    // A growing text for a program's source.
    struct _source_t
    {
        char *data;
        size_t length;
        size_t room;
    };

    void _append(_source_t *source, const char *text, size_t length)
    {
        if (source->length + length + 1 > source->room)
        {
            size_t room = source->room == 0 ? 4096 : source->room;
            while (room < source->length + length + 1)
            {
                room *= 2;
            }
            char *grown = static_cast<char *>(realloc(source->data, room));
            if (grown == nullptr)
            {
                fprintf(stderr, "constant_measure: out of memory for a source of %zu bytes\n", room);
                exit(2);
            }
            source->data = grown;
            source->room = room;
        }
        memcpy(source->data + source->length, text, length);
        source->length += length;
        source->data[source->length] = 0;
    }

    void _line(_source_t *source, const char *text)
    {
        _append(source, text, strlen(text));
        _append(source, "\n", 1);
    }

    struct _result_t
    {
        bool compiled;
        uint64_t nanoseconds;
        uint64_t steps;  // its constants', as the compile-time VM counts them
        uint64_t faults; // the page faults of the compile whose time it is
    };

    // Compiles `text` `runs` times and gives the least time, or what refused it.
    _result_t _compile(const char *text, uint32_t runs, const char *what)
    {
        _result_t result = {.compiled = true, .nanoseconds = UINT64_MAX, .steps = 0, .faults = 0};
        compiler_t *compiler = create_compiler();
        if (compiler == nullptr)
        {
            fprintf(stderr, "constant_measure: no compiler\n");
            exit(2);
        }
        for (uint32_t run = 0; run < runs && result.compiled; run++)
        {
            program_t *program = nullptr;
            compile_options_t options = {};
            // Past every kind's count (R27): the measure times counts no limit stops, by the test mode.
            options.compile_time_steps = UINT64_MAX;
            uint64_t faults = _page_faults();
            uint64_t started = _now();
            compiled_t ended = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
            uint64_t took = _now() - started;
            faults = _page_faults() - faults;
            if (ended != compiled_t::compiled)
            {
                text_t listing = diagnostics_text(compiler);
                text_t feature = unsupported_feature(compiler);
                printf("%s: not compiled (%u): %.*s%.*s\n", what, static_cast<uint32_t>(ended), static_cast<int>(listing.length), listing.data, static_cast<int>(feature.length), feature.data);
                result.compiled = false;
                break;
            }
            destroy(program);
            if (took < result.nanoseconds)
            {
                result.nanoseconds = took;
                result.faults = faults;
            }
            result.steps = compiler->constant_steps;
        }
        destroy(compiler);
        return result;
    }

    // `kind`'s program for `steps` iterations into `source`, its room grown to fit.
    void _program(_source_t *source, const constant_kind_t &kind, uint32_t steps, bool without)
    {
        size_t needed = strlen(kind.before) + strlen(kind.setup) + strlen(kind.step) + 512;
        source->length = 0;
        _append(source, "", 0);
        if (source->room < needed)
        {
            _append(source, "", needed);
        }
        if (!constant_kind_program(kind, steps, without, source->data, source->room))
        {
            fprintf(stderr, "constant_measure: %s's program does not fit %zu bytes\n", kind.name, source->room);
            exit(2);
        }
        source->length = strlen(source->data);
    }

    // Each kind's steps an iteration, exact, from its constant run at one more than each of its two counts
    // (`constant_kind_steps`): what a constant pays for an iteration today. The one more is the first, whose owed work
    // is rounded down with its setup's (07/06). 0 when a program did not compile.
    uint64_t _steps_an_iteration(_source_t *source, const constant_kind_t &kind)
    {
        _program(source, kind, 0, true); // its room, which the counts fit
        compiler_t *compiler = create_compiler();
        if (compiler == nullptr)
        {
            fprintf(stderr, "constant_measure: no compiler\n");
            exit(2);
        }
        uint64_t first = constant_kind_steps(compiler, kind, kind.first + 1, false, source->data, source->room);
        uint64_t second = constant_kind_steps(compiler, kind, kind.second + 1, false, source->data, source->room);
        if (second == UINT64_MAX)
        {
            // What refused it, so a kind written wrong says why.
            text_t listing = diagnostics_text(compiler);
            printf("%s: not compiled: %.*s\n", kind.name, static_cast<int>(listing.length), listing.data);
        }
        destroy(compiler);
        bool counted = first != UINT64_MAX && second != UINT64_MAX && second >= first && (second - first) % (kind.second - kind.first) == 0;
        return counted ? (second - first) / (kind.second - kind.first) : 0;
    }

    // The kind's steps an iteration held to what it states (AQ511, constant_kind_check), printed, and the self-test's
    // plants: its deciding unit's units twice and half what it states, each of which must be refused, so a deciding
    // unit stated wrong by either is seen. False when the kind does not hold or a plant is not refused.
    bool _held(const constant_kind_t &kind, uint64_t charged)
    {
        constant_check_t check = constant_kind_check(kind, charged, 1, 1);
        printf("                  stated: %llu instructions", static_cast<unsigned long long>(kind.instructions));
        for (uint32_t index = 0; index < CONSTANT_CHARGES && kind.charges[index].rate != nullptr; index++)
        {
            const constant_charge_t &charge = kind.charges[index];
            printf(" + %u x %llu %s at %llu", charge.times, static_cast<unsigned long long>(charge.units), charge.rate->unit, static_cast<unsigned long long>(charge.rate->per_1024));
            if (charge.beside != 0)
            {
                // Owed in one sum (AQ517), so the two rounded down apart may be a step less.
                const constant_rate_t &other = charge.rate == &constant_rates::BLOCK_MADE ? constant_rates::COUNTED_VISIT : constant_rates::BLOCK_MADE;
                printf(" + %u x %u %s at %llu", charge.times, charge.beside, other.unit, static_cast<unsigned long long>(other.per_1024));
            }
        }
        printf(" = %llu, the rest %lld", static_cast<unsigned long long>(kind.instructions + check.charged), static_cast<long long>(check.rest));
        if (kind.probed != 0)
        {
            printf(", %llu probes past the home at least, %.3f a lookup or placement of %llu (bound %llu)", static_cast<unsigned long long>(check.probes),
                   static_cast<double>(check.probes) / static_cast<double>(kind.probed), static_cast<unsigned long long>(kind.probed), static_cast<unsigned long long>(CONSTANT_PROBES_BOUND));
        }
        printf(": %s\n", check.held ? "held" : "NOT HELD");
        if (!check.held && kind.probed == 0)
        {
            // Its instructions stated against those its steps less its charges give (R30's condition).
            printf("                  NOT HELD: %s states %llu instructions an iteration, its steps less its charges give %lld\n", kind.name, static_cast<unsigned long long>(kind.instructions),
                   static_cast<long long>(kind.instructions) + static_cast<long long>(check.rest));
        }
        bool planted_refused = true;
        // A fixed charge of none has no figure a plant can move: its kind holds its instructions alone.
        if (kind.charges[0].rate != nullptr && vm::compile_time::steps_of(kind.charges[0].units, kind.charges[0].rate->per_1024) != 0)
        {
            bool doubled = constant_kind_check(kind, charged, 2, 1).held;
            bool halved = constant_kind_check(kind, charged, 1, 2).held;
            planted_refused = !doubled && !halved;
            printf("                  its %s x2 %s, x1/2 %s\n", kind.charges[0].rate->unit, doubled ? "NOT REFUSED" : "refused", halved ? "NOT REFUSED" : "refused");
        }
        return check.held && planted_refused;
    }

    // ---- keys that share one place ----------------------------------------------------------------------------

    // core::mix64's inverse: each `x ^= x >> 33` is its own inverse (33 is past half the width), and each multiply by
    // an odd constant is undone by its inverse modulo 2^64 (Newton's iteration, five rounds for 64 bits).
    uint64_t _inverse(uint64_t odd)
    {
        uint64_t inverse = odd;
        for (uint32_t round = 0; round < 5; round++)
        {
            inverse *= 2 - odd * inverse;
        }
        return inverse;
    }

    uint64_t _unmix(uint64_t hash)
    {
        hash ^= hash >> 33;
        hash *= _inverse(0xC4CEB9FE1A85EC53ull);
        hash ^= hash >> 33;
        hash *= _inverse(0xFF51AFD7ED558CCDull);
        hash ^= hash >> 33;
        return hash;
    }

    uint64_t _mix(uint64_t value)
    {
        value ^= value >> 33;
        value *= 0xFF51AFD7ED558CCDull;
        value ^= value >> 33;
        value *= 0xC4CEB9FE1A85EC53ull;
        value ^= value >> 33;
        return value;
    }

    // `count` keys inserted (int64, since `int` holds fewer bits than a hash). Of one place: their hashes
    // `0x5A5A5A5A << 32 | 2i`, the high half one home slot at every size and the same stored half, the low half each
    // key's own. `apart`: their high halves i's 32 bits reversed, so at every size, whose slots are twice its room at
    // least, each key's home is its own and no insertion probes.
    void _colliding(_source_t *source, uint32_t count, bool apart)
    {
        source->length = 0;
        _line(source, "KEYS :: [");
        char line[64];
        for (uint32_t index = 0; index < count; index++)
        {
            uint64_t high = apart ? __builtin_bitreverse32(index) : 0x5A5A5A5Au;
            uint64_t hash = (high << 32) | (uint64_t{index} << 1);
            uint64_t key = _unmix(hash);
            if (_mix(key) != hash)
            {
                fprintf(stderr, "constant_measure: the inverse of mix64 does not hold at %u\n", index);
                exit(2);
            }
            snprintf(line, sizeof line, "    int64(%lld),", static_cast<long long>(key));
            _line(source, line);
        }
        _line(source, "]\n");
        _line(source, "work :: function() int {");
        _line(source, "    held := [int64: int]{}");
        _line(source, "    for index in 0 ..< KEYS.length() {");
        _line(source, "        held[KEYS[index]] = index");
        _line(source, "    }");
        _line(source, "    return held.length()");
        _line(source, "}\n");
        _line(source, "K :: work()\n");
        _line(source, "main :: function() int {\n    return K\n}");
    }

    // The same keys' list alone, so a list's own compile is taken away.
    void _keys_alone(_source_t *source, uint32_t count)
    {
        _colliding(source, count, false);
        const char *work = strstr(source->data, "work :: function() int {");
        source->length = static_cast<size_t>(work - source->data);
        source->data[source->length] = 0;
        _line(source, "K :: KEYS.length()\n");
        _line(source, "main :: function() int {\n    return K\n}");
    }

    // The probes the insertion of key `index` makes among keys of one place (vm.cpp's `_map_insert`): each slot before
    // the first empty one passed to find the key missing, and again to place it; and at a growth, when `index` entries
    // fill their room (4, doubled), each of them placed again after those before it.
    uint64_t _collision_probes(uint64_t index)
    {
        bool grows = index >= 4 && (index & (index - 1)) == 0;
        return 2 * index + (grows ? index * (index - 1) / 2 : 0);
    }

    // `count` keys of one place inserted: their probes, and the steps the VM charges for them, each insertion's summed
    // before its floor (R26). `one_pass`, the self-test's plant, counts the find's pass alone, n^2 / 2 in all, what
    // this tool divided by until AQ516.
    uint64_t _collision_sums(uint32_t count, bool one_pass, uint64_t *steps)
    {
        uint64_t probes = 0;
        *steps = 0;
        for (uint32_t index = 0; index < count; index++)
        {
            uint64_t made = one_pass ? index : _collision_probes(index);
            probes += made;
            *steps += bytecode::steps_of(made, bytecode::CHARGES.probe);
        }
        return probes;
    }

    // The probes stated for `count` keys of one place held to the VM's: `collided`, their insertion's steps, against
    // the same keys' with homes of their own, every other charge and instruction alike, so the difference is the
    // probes' steps. The plant must be refused. False when it does not hold or the plant is not refused.
    bool _collisions_held(_source_t *source, uint32_t count, uint64_t collided, const char *what)
    {
        _colliding(source, count, true);
        _result_t apart = _compile(source->data, 1, what);
        uint64_t stated = 0;
        uint64_t probes = _collision_sums(count, false, &stated);
        uint64_t planted = 0;
        _collision_sums(count, true, &planted);
        uint64_t counted = apart.compiled && collided >= apart.steps ? collided - apart.steps : UINT64_MAX;
        bool held = counted == stated;
        bool refused = counted != planted;
        printf("                  stated: %llu probes, %llu steps; the VM's %llu steps past the keys' with homes of their own: %s; one pass alone %s\n", static_cast<unsigned long long>(probes),
               static_cast<unsigned long long>(stated), static_cast<unsigned long long>(counted), held ? "held" : "NOT HELD", refused ? "refused" : "NOT REFUSED");
        return held && refused;
    }

    // ---- the table's rates (AQ516) -------------------------------------------------------------------------------

    // Every rate of charges.cpp decided by a kind, printed, and the self-test's plants: a rate added to the file's
    // text, and each rate's deciding kinds passed over, each of which must be named alone. False when a rate is decided
    // by no kind, the file is not read or holds none, or a plant is not seen.
    bool _rates_decided()
    {
        _source_t figures = {};
        _append(&figures, "", 0);
        FILE *file = fopen(PYCO_SCRIPT_RATES_FILE, "rb");
        char block[4096];
        for (size_t count = 0; file != nullptr && (count = fread(block, 1, sizeof block, file)) > 0;)
        {
            _append(&figures, block, count);
        }
        if (file != nullptr)
        {
            fclose(file);
        }
        char names[1024];
        uint32_t constants = 0;
        uint32_t undecided = constant_undecided_rates(figures.data, nullptr, names, sizeof names, &constants);
        printf("constant_measure: %u rates in charges.cpp, decided by no kind: %s\n", constants, undecided == 0 ? "none" : names);
        uint32_t unseen = 0;
        uint32_t plants = 0;
        for (const constant_kind_t &kind : CONSTANT_KINDS)
        {
            const constant_rate_t *rate = kind.charges[0].rate;
            bool first = rate != nullptr && rate->constant[0] != 0;
            for (const constant_kind_t *before = CONSTANT_KINDS; first && before != &kind; before++)
            {
                first = before->charges[0].rate != rate;
            }
            if (first)
            {
                uint32_t read = 0;
                plants++;
                uint32_t seen = constant_undecided_rates(figures.data, rate, names, sizeof names, &read);
                bool alone = undecided != 0 || (seen == 1 && strcmp(names, rate->constant) == 0);
                unseen += seen == undecided + 1 && alone ? 0 : 1;
            }
        }
        _line(&figures, "                .planted = 1,");
        uint32_t read = 0;
        plants++;
        uint32_t seen = constant_undecided_rates(figures.data, nullptr, names, sizeof names, &read);
        unseen += seen == undecided + 1 && read == constants + 1 && strstr(names, "planted") != nullptr ? 0 : 1;
        printf("constant_measure: %u of %u planted rates without a kind seen\n", plants - unseen, plants);
        free(figures.data);
        return constants > 0 && undecided == 0 && unseen == 0;
    }

    // ---- the depth ------------------------------------------------------------------------------------------------

    // A chain `depth` calls deep, the constant's made function the first, each frame of `deep` holding a fixed array
    // of `words` ints read at its end.
    void _chain(_source_t *source, uint32_t depth, uint32_t words)
    {
        source->length = 0;
        char line[160];
        snprintf(line, sizeof line, "deep :: function(level int) int {\n    held := [%u]int{}\n    held[level %% %u] = level", words, words);
        _line(source, line);
        _line(source, "    if level == 0 {\n        return held[0]\n    }");
        snprintf(line, sizeof line, "    return deep(level - 1) + held[level %% %u]\n}\n", words);
        _line(source, line);
        snprintf(line, sizeof line, "K :: deep(%u)\n", depth - 2);
        _line(source, line);
        _line(source, "main :: function() int {\n    return K\n}");
    }

    // ---- the math functions' worst arguments (R30) ---------------------------------------------------------------

    // Each math function's slowest argument, in each float type, timed natively by core::math_scalar, the routine the
    // VM's math rows call: a fixed charge is a row's cost at its worst argument, and each math kind runs the argument
    // found here. The candidates: every power of two from the least subnormal to the largest finite, the exponent in
    // steps of 4 for float32 and 16 for float64, each times 1, 1.5 and 0.75 and negated; the largest finite, the
    // least subnormal and three times it; the values near 1 and near the multiples of pi/4 where the reductions
    // decide; the edges of exp's and exp2's ranges; zeros, infinities and a NaN; the reductions' hard places (below).
    // A function of two operands takes the candidates in each place with a fixed list in the other, and pow its hard
    // pairs besides; `mix` and `smoothstep`, whose work takes no path by their values, are timed on the first place
    // alone (the auditor's condition: the known hard places, not a grid alone).
    template <typename T>
    uint32_t _candidates(T *values, uint32_t room)
    {
        uint32_t count = 0;
        int32_t least = sizeof(T) == 4 ? -149 : -1074;
        int32_t most = sizeof(T) == 4 ? 127 : 1023;
        int32_t stride = sizeof(T) == 4 ? 4 : 16;
        for (int32_t power = least; power <= most && count + 6 <= room; power += stride)
        {
            T value = static_cast<T>(ldexp(1.0, power));
            T others[] = {value, static_cast<T>(static_cast<double>(value) * 1.5), static_cast<T>(static_cast<double>(value) * 0.75)};
            for (T other : others)
            {
                values[count++] = other;
                values[count++] = -other;
            }
        }
        T fixed[] = {
            sizeof(T) == 4 ? static_cast<T>(3.40282346638528859812e38) : static_cast<T>(1.79769313486231570815e308),
            static_cast<T>(ldexp(1.0, least)), static_cast<T>(ldexp(3.0, least)), static_cast<T>(0.0), static_cast<T>(-0.0),
            static_cast<T>(1.0), static_cast<T>(-1.0), static_cast<T>(0.99999), static_cast<T>(1.00001), static_cast<T>(0.5),
            static_cast<T>(0.7071067811865476), static_cast<T>(0.7853981633974483), static_cast<T>(1.5707963267948966),
            static_cast<T>(3.141592653589793), static_cast<T>(2.356194490192345), static_cast<T>(1e22), static_cast<T>(88.7),
            static_cast<T>(-103.9), static_cast<T>(709.7), static_cast<T>(-745.1), static_cast<T>(127.9), static_cast<T>(-149.9),
            static_cast<T>(1023.9), static_cast<T>(-1074.9), static_cast<T>(1e-5), static_cast<T>(0.1), static_cast<T>(10.0),
            static_cast<T>(INFINITY), static_cast<T>(-INFINITY), static_cast<T>(NAN),
            // exp's and exp2's edges where a result turns subnormal, and log's near 1 from both sides.
            static_cast<T>(-708.4), static_cast<T>(-87.3), static_cast<T>(-1022.5), static_cast<T>(-126.5), static_cast<T>(0.9999999),
            static_cast<T>(1.0000001),
            // The trigonometric reductions' hard places: Payne-Hanek's thresholds (2^20 and 2^50 of float64's
            // reductions, 2^17 and 2^30 of float32's are within the grid), multiples of pi/2 small and large, and the
            // float64 nearest a multiple of pi/2 (6381956970095103 x 2^797, Kahan and McDonald's), which float32 takes
            // as an infinity.
            static_cast<T>(1048576.5), static_cast<T>(1125899906842624.0), static_cast<T>(4.71238898038469), static_cast<T>(6.283185307179586),
            static_cast<T>(157.07963267948966), static_cast<T>(1570796.3267948966), static_cast<T>(15707963267.948966),
            static_cast<T>(1.5707963267948966e15), static_cast<T>(ldexp(6381956970095103.0, 797)), static_cast<T>(ldexp(16367173.0, 72))};
        for (T value : fixed)
        {
            if (count < room)
            {
                values[count++] = value;
            }
        }
        return count;
    }

    // The least of `runs` timings of `calls` calls of `function` at (first, second, third), in nanoseconds a call.
    template <typename T>
    double _call_time(core::math_function_t function, T first, T second, T third, uint32_t calls, uint32_t runs)
    {
        double least = 1e30;
        for (uint32_t run = 0; run < runs; run++)
        {
            volatile T sink = 0;
            volatile T a = first;
            volatile T b = second;
            volatile T c = third;
            uint64_t started = _now();
            for (uint32_t call = 0; call < calls; call++)
            {
                sink = core::math_scalar<T>(function, a, b, c);
            }
            double took = static_cast<double>(_now() - started) / calls;
            least = took < least ? took : least;
            PYCO_SCRIPT_UNUSED(sink);
        }
        return least;
    }

    // One argument triple of a function's sweep and its least time so far.
    template <typename T>
    struct _trial_t
    {
        T arguments[3];
        double took;
        bool hard; // a trigonometric reduction's hard place, whose confirmed time the note gives
    };

    constexpr uint32_t TRIALS_MAXIMUM = 32768;
    constexpr uint32_t SWEEP_CALLS = 2000;
    constexpr uint32_t SWEEP_RUNS = 3;
    constexpr uint32_t CONFIRM_CALLS = 20000;
    constexpr uint32_t CONFIRM_RUNS = 5;
    constexpr uint32_t CONFIRMED = 5;
    constexpr uint64_t WARMING = 100000000; // nanoseconds of untimed calls before a function's first timing

    // A trial's time by the confirmation's rule: 20,000 calls a timing, the least of five.
    template <typename T>
    double _confirmed_time(core::math_function_t function, const _trial_t<T> &trial)
    {
        return _call_time<T>(function, trial.arguments[0], trial.arguments[1], trial.arguments[2], CONFIRM_CALLS, CONFIRM_RUNS);
    }

    template <typename T>
    void _print_trial(const char *what, const _trial_t<T> &trial, double took)
    {
        uint64_t bits[2] = {};
        memcpy(&bits[0], &trial.arguments[0], sizeof(T));
        memcpy(&bits[1], &trial.arguments[1], sizeof(T));
        printf(" %s %.2f ns at (%.17g, %.17g) bits (0x%llX, 0x%llX)", what, took, static_cast<double>(trial.arguments[0]),
               static_cast<double>(trial.arguments[1]), static_cast<unsigned long long>(bits[0]), static_cast<unsigned long long>(bits[1]));
    }

    // Each function's trials are swept in two passes, forward and then reversed, after 100 ms of the same function
    // over all of them untimed, so frequency ramping, cold tables and an untrained branch predictor fall on no
    // timing; a trial's time is its least over both passes. Then its five slowest are timed again, 20,000 calls a
    // timing and the least of five, and the slowest of those is the function's worst argument (AQ513: a slowest
    // that fell on the first candidate timed, or on one disturbed triple of 2,000 calls, was noise). sin, cos and
    // tan also confirm every hard place of the reductions, and the fastest is confirmed too, the argument a math
    // kind alternates with the worst so its timing holds the misprediction a mixed loop pays.
    template <typename T>
    void _worst_arguments(const char *type)
    {
        static const char *const NAMES[] = {"floor", "ceil", "trunc", "round", "sqrt", "fract", "sign", "radians", "degrees", "mod", "step", "mix", "smoothstep",
                                            "sin", "cos", "tan", "asin", "acos", "atan", "exp", "exp2", "log", "log2", "log10", "atan2", "pow"};
        static_assert(PYCO_SCRIPT_COUNT_OF(NAMES) == core::MATH_FUNCTION_COUNT, "a name for each math function");
        T values[1024];
        uint32_t count = _candidates<T>(values, PYCO_SCRIPT_COUNT_OF(values));
        // The trigonometric reductions' hard places, from the candidates' fixed list (see `_candidates`).
        const T hard[] = {sizeof(T) == 4 ? static_cast<T>(3.40282346638528859812e38) : static_cast<T>(1.79769313486231570815e308),
                          static_cast<T>(1048576.5), static_cast<T>(1125899906842624.0), static_cast<T>(4.71238898038469), static_cast<T>(6.283185307179586),
                          static_cast<T>(157.07963267948966), static_cast<T>(1570796.3267948966), static_cast<T>(15707963267.948966),
                          static_cast<T>(1.5707963267948966e15), static_cast<T>(ldexp(6381956970095103.0, 797)), static_cast<T>(ldexp(16367173.0, 72))};
        // The other place's values: atan2's quadrants, zeros and infinities among them, and pow's large exponents.
        T others[] = {static_cast<T>(0.5),  static_cast<T>(-1.5),     static_cast<T>(3.0),      static_cast<T>(1e-30),
                      static_cast<T>(1e30), static_cast<T>(0.3333),   static_cast<T>(0.0),      static_cast<T>(-0.0),
                      static_cast<T>(INFINITY), static_cast<T>(-INFINITY), static_cast<T>(-0.5), static_cast<T>(1e10)};
        // pow's hard pairs besides: a base near 1 with a large exponent, and results near overflow and underflow.
        const T pow_pairs[][2] = {{static_cast<T>(0.99999), static_cast<T>(1e10)}, {static_cast<T>(1.00001), static_cast<T>(1e8)},
                                  {static_cast<T>(1.0000001), static_cast<T>(-7e8)}, {static_cast<T>(2.0), static_cast<T>(sizeof(T) == 4 ? 127.99 : 1023.99)},
                                  {static_cast<T>(2.0), static_cast<T>(sizeof(T) == 4 ? -149.5 : -1074.5)}, {static_cast<T>(10.0), static_cast<T>(sizeof(T) == 4 ? 38.5 : 308.25)},
                                  {static_cast<T>(10.0), static_cast<T>(sizeof(T) == 4 ? -45.2 : -323.3)}, {static_cast<T>(-8.0), static_cast<T>(1.0 / 3.0)},
                                  {static_cast<T>(0.5), static_cast<T>(sizeof(T) == 4 ? 149.5 : 1074.5)}, {static_cast<T>(1e-300), static_cast<T>(0.001)}};
        static _trial_t<T> trials[TRIALS_MAXIMUM];
        for (uint32_t code = 0; code < core::MATH_FUNCTION_COUNT; code++)
        {
            core::math_function_t function = static_cast<core::math_function_t>(code);
            uint32_t operands = core::math_operands(function);
            bool trigonometric = function == core::math_function_t::sin || function == core::math_function_t::cos || function == core::math_function_t::tan;
            uint32_t made = 0;
            for (uint32_t place = 0; place < (operands == 2 ? 2u : 1u); place++)
            {
                for (uint32_t at = 0; at < count; at++)
                {
                    for (T other : others)
                    {
                        PYCO_SCRIPT_ASSERT(made < TRIALS_MAXIMUM, "a function's trials fit");
                        _trial_t<T> &trial = trials[made++];
                        trial = {.arguments = {values[at], other, static_cast<T>(0.25)}, .took = 1e30, .hard = false};
                        if (place == 1)
                        {
                            trial.arguments[0] = other;
                            trial.arguments[1] = values[at];
                        }
                        for (T place_value : hard)
                        {
                            trial.hard = trial.hard || (trigonometric && memcmp(&place_value, &values[at], sizeof(T)) == 0);
                        }
                        if (operands == 1)
                        {
                            break;
                        }
                    }
                }
            }
            for (uint32_t pair = 0; function == core::math_function_t::pow && pair < PYCO_SCRIPT_COUNT_OF(pow_pairs); pair++)
            {
                PYCO_SCRIPT_ASSERT(made < TRIALS_MAXIMUM, "a function's trials fit");
                trials[made++] = {.arguments = {pow_pairs[pair][0], pow_pairs[pair][1], static_cast<T>(0.25)}, .took = 1e30, .hard = false};
            }
            // Warm: the same function over all its trials, untimed, for 100 ms at least.
            uint64_t warming = _now();
            while (_now() - warming < WARMING)
            {
                for (uint32_t at = 0; at < made; at++)
                {
                    _call_time<T>(function, trials[at].arguments[0], trials[at].arguments[1], trials[at].arguments[2], SWEEP_CALLS / 20, 1);
                }
            }
            // Two passes, forward and reversed; a trial keeps its least.
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                for (uint32_t step = 0; step < made; step++)
                {
                    _trial_t<T> &trial = trials[pass == 0 ? step : made - 1 - step];
                    double took = _call_time<T>(function, trial.arguments[0], trial.arguments[1], trial.arguments[2], SWEEP_CALLS, SWEEP_RUNS);
                    trial.took = took < trial.took ? took : trial.took;
                }
            }
            // The five slowest and the fastest, by the passes.
            uint32_t slowest[CONFIRMED] = {};
            uint32_t ranked = 0;
            uint32_t fastest = 0;
            for (uint32_t at = 0; at < made; at++)
            {
                fastest = trials[at].took < trials[fastest].took ? at : fastest;
                uint32_t place = ranked < CONFIRMED ? ranked++ : CONFIRMED;
                while (place > 0 && trials[slowest[place - 1]].took < trials[at].took)
                {
                    if (place < CONFIRMED)
                    {
                        slowest[place] = slowest[place - 1];
                    }
                    place--;
                }
                if (place < CONFIRMED)
                {
                    slowest[place] = at;
                }
            }
            uint32_t worst = slowest[0];
            double worst_time = 0;
            for (uint32_t at = 0; at < ranked; at++)
            {
                double took = _confirmed_time<T>(function, trials[slowest[at]]);
                if (took > worst_time)
                {
                    worst_time = took;
                    worst = slowest[at];
                }
            }
            printf("arguments %-7s %-10s", type, NAMES[code]);
            _print_trial<T>("worst", trials[worst], worst_time);
            _print_trial<T>(", fastest", trials[fastest], _confirmed_time<T>(function, trials[fastest]));
            printf(", %u trials, pass slowest %.2f ns\n", made, trials[slowest[0]].took);
            for (uint32_t at = 0; at < made; at++)
            {
                if (trials[at].hard)
                {
                    printf("arguments %-7s %-10s", type, NAMES[code]);
                    _print_trial<T>("hard place", trials[at], _confirmed_time<T>(function, trials[at]));
                    printf("\n");
                }
            }
        }
    }

    bool _wanted(const char *kinds, const char *name)
    {
        if (kinds == nullptr)
        {
            return true;
        }
        size_t length = strlen(name);
        for (const char *at = kinds; (at = strstr(at, name)) != nullptr; at += length)
        {
            bool starts = at == kinds || at[-1] == ',';
            bool ends = at[length] == 0 || at[length] == ',';
            if (starts && ends)
            {
                return true;
            }
        }
        return false;
    }
}

int main(int argc, char **argv)
{
    uint32_t runs = 3;
    uint32_t depth = 1024;
    double seconds = 0.25; // the least time of a kind's second count's compile
    uint32_t failed = 0;
    const char *kinds = nullptr;
    bool counting = false;
    for (int index = 1; index < argc; index++)
    {
        if (strncmp(argv[index], "--runs=", 7) == 0)
        {
            runs = static_cast<uint32_t>(strtoul(argv[index] + 7, nullptr, 10));
        }
        else if (strncmp(argv[index], "--seconds=", 10) == 0)
        {
            seconds = strtod(argv[index] + 10, nullptr);
        }
        else if (strncmp(argv[index], "--depth=", 8) == 0)
        {
            depth = static_cast<uint32_t>(strtoul(argv[index] + 8, nullptr, 10));
        }
        else if (strcmp(argv[index], "--steps") == 0)
        {
            counting = true;
        }
        else if (strcmp(argv[index], "--arguments") == 0)
        {
            _worst_arguments<float32_t>("float32");
            _worst_arguments<float64_t>("float64");
            return 0;
        }
        else if (strncmp(argv[index], "--kinds=", 8) == 0)
        {
            kinds = argv[index] + 8;
        }
        else
        {
            fprintf(stderr, "usage: pyco-script-constant-measure [--runs=N] [--seconds=S] [--kinds=a,b,...] [--depth=N] [--steps] [--arguments]\n");
            return 2;
        }
    }
    runs = runs == 0 ? 1 : runs;
    _source_t source = {};
    printf("constant_measure: the least of %u compiles each, a second count's compile at least %.2f s; the memory limit %llu\n", runs, seconds, static_cast<unsigned long long>(MEMORY_LIMIT));
    if (counting)
    {
        uint32_t uncounted = 0;
        for (const constant_kind_t &kind : CONSTANT_KINDS)
        {
            if (_wanted(kinds, kind.name))
            {
                uint64_t charged = _steps_an_iteration(&source, kind);
                printf("%-17s %llu steps an iteration%s\n", kind.name, static_cast<unsigned long long>(charged), charged == 0 ? ": NOT COUNTED, its program did not compile, or its steps are not linear" : "");
                uncounted += charged == 0 || !_held(kind, charged) ? 1 : 0;
            }
        }
        for (uint32_t power = 10; power <= 12 && _wanted(kinds, "collisions"); power++)
        {
            uint32_t count = 1u << power;
            char what[64];
            snprintf(what, sizeof what, "collisions 2^%u", power);
            _colliding(&source, count, false);
            _result_t full = _compile(source.data, 1, what);
            printf("%-17s %llu steps\n", what, static_cast<unsigned long long>(full.steps));
            uncounted += full.compiled && _collisions_held(&source, count, full.steps, what) ? 0 : 1;
        }
        free(source.data);
        bool decided = _rates_decided();
        printf("constant_measure: %u kinds not counted or not held\n", uncounted);
        return uncounted == 0 && decided ? 0 : 1;
    }
    double slowest = 0;
    const char *slowest_name = "";
    double loop = 0;        // a loop iteration's seconds
    double instruction = 0; // an instruction's, the loop's over its instructions: R30's unit of the rates
    uint32_t under = 0;     // fixed charges under what their kinds' times ask
    for (const constant_kind_t &kind : CONSTANT_KINDS)
    {
        if (!_wanted(kinds, kind.name))
        {
            continue;
        }
        _program(&source, kind, kind.first, false);
        _result_t first = _compile(source.data, runs, kind.name);
        if (!first.compiled)
        {
            // A kind refused at its own counts failed (the auditor's condition): its data or its work is wrong.
            printf("%-17s FAILED: not compiled at %u iterations\n", kind.name, kind.first);
            failed++;
            continue;
        }
        // The second count doubled from the kind's own until its compile alone takes `--seconds`, so the difference
        // that gives an iteration's time is long against the timer's and the cache's noise (04-3's second measure:
        // differences of 1 to 10 ms moved figures by tens of percent between two runs); the last count that
        // compiled when a larger one is refused.
        uint32_t count = kind.second;
        _program(&source, kind, count, false);
        _result_t probe = _compile(source.data, 1, kind.name);
        if (!probe.compiled)
        {
            printf("%-17s FAILED: not compiled at %u iterations\n", kind.name, count);
            failed++;
            continue;
        }
        // A chain takes two fifths of that: its iteration is long, and there are as many chains as other kinds.
        double enough = strncmp(kind.name, "chain-", 6) == 0 ? seconds * 0.4 : seconds;
        while (static_cast<double>(probe.nanoseconds) / 1e9 < enough && count <= UINT32_MAX / 2)
        {
            char larger_what[96];
            snprintf(larger_what, sizeof(larger_what), "%s, doubled to %u iterations, the doubling's end", kind.name, count * 2);
            _program(&source, kind, count * 2, false);
            _result_t larger = _compile(source.data, 1, larger_what);
            if (!larger.compiled)
            {
                break;
            }
            count *= 2;
            probe = larger;
        }
        _program(&source, kind, count, false);
        _result_t second = _compile(source.data, runs, kind.name);
        if (!second.compiled)
        {
            printf("%-17s FAILED: not compiled at %u iterations, which compiled once\n", kind.name, count);
            failed++;
            continue;
        }
        // An iteration's time, and its steps as the compile-time VM counts them, exact: its time a charged step.
        double iteration = (static_cast<double>(second.nanoseconds) - static_cast<double>(first.nanoseconds)) / (count - kind.first) / 1e9;
        uint64_t charged = _steps_an_iteration(&source, kind);
        double step = charged == 0 ? 0 : iteration / static_cast<double>(charged);
        printf("%-17s %s: %u iterations %.3f s, %u iterations %.3f s; %.9f s an iteration (%.4f ns), %llu steps an iteration, %.9f s a step\n", kind.name, kind.data, kind.first,
               first.nanoseconds / 1e9, count, second.nanoseconds / 1e9, iteration, iteration * 1e9, static_cast<unsigned long long>(charged), step);
        // Beside its time, the pages it touched fresh: a cost the loop's control does not show (04-3's fourth measure).
        printf("                  %.2f page faults an iteration, from %llu and %llu a compile\n", (static_cast<double>(second.faults) - static_cast<double>(first.faults)) / (count - kind.first),
               static_cast<unsigned long long>(first.faults), static_cast<unsigned long long>(second.faults));
        const constant_charge_t &deciding = kind.charges[0];
        if (&kind == CONSTANT_KINDS)
        {
            // The loop, whose own rows may be charged too: its time is the unit, over its instructions alone (AQ660).
            loop = iteration;
            instruction = iteration / static_cast<double>(kind.instructions);
            printf("                  %.4f ns an instruction, the loop's iteration over its %llu\n", instruction * 1e9, static_cast<unsigned long long>(kind.instructions));
        }
        else if (deciding.rate == &constant_rates::FIXED && instruction > 0)
        {
            // R30: the row's work past its own instruction, in instructions, is the iteration's less its other
            // instructions', each the loop's; it pays that rounded up when it is more than 1 a row (AQ660).
            // A kind of two rows (a push and its pop) states both rows' fixed charges, held as their sum; its other
            // charges' steps, each about its units' time, are taken out first.
            uint64_t stated = 0;
            uint64_t rows = 0;
            double others = 0;
            char entries[256] = "";
            for (uint32_t index = 0; index < CONSTANT_CHARGES && kind.charges[index].rate != nullptr; index++)
            {
                const constant_charge_t &charge = kind.charges[index];
                if (charge.rate == &constant_rates::FIXED)
                {
                    stated += uint64_t{charge.times} * charge.units;
                    rows += charge.times;
                    char name[64];
                    constant_fixed_name(charge, name, sizeof name);
                    size_t used = strlen(entries);
                    snprintf(entries + used, sizeof entries - used, "%s%u x %s", used == 0 ? "" : " + ", charge.times, name);
                }
                else
                {
                    others += static_cast<double>(charge.times) * static_cast<double>(constant_charge_steps(charge, charge.units));
                }
            }
            double past = iteration / instruction - static_cast<double>(kind.instructions) - others;
            uint64_t needed = past > static_cast<double>(rows) ? static_cast<uint64_t>(ceil(past)) : 0;
            bool held = stated >= needed;
            under += held ? 0 : 1;
            printf("                  its row %.2f instructions past its own, so a fixed charge of %llu; the table's %llu (%s): %s\n", past, static_cast<unsigned long long>(needed),
                   static_cast<unsigned long long>(stated), entries, held ? "held" : "UNDER");
        }
        else
        {
            // The rate R27's rule gives the kind's deciding unit: its time against a loop's iteration, over 1024 (R26),
            // the iteration's other charges and its loop included in its time, so the figure errs high.
            uint64_t units = uint64_t{deciding.times} * deciding.units;
            double unit = iteration / static_cast<double>(units);
            printf("                  %.3f ns a %s (%llu an iteration)", unit * 1e9, deciding.rate->unit, static_cast<unsigned long long>(units));
            if (loop > 0)
            {
                printf(", %.3f loop iterations a %s, %.0f steps a 1024", unit / loop, deciding.rate->unit, unit / loop * 1024);
            }
            if (instruction > 0)
            {
                // R30's rate: the unit's cost in instructions over 1024, rounded up, its iteration's instructions taken
                // out first and its other charges left in, so it errs high.
                double alone = (iteration - instruction * static_cast<double>(kind.instructions)) / static_cast<double>(units);
                printf("; by R30 %.3f instructions a %s, %.0f a 1024", alone / instruction, deciding.rate->unit, ceil(alone / instruction * 1024));
            }
            printf("\n");
        }
        if (charged == 0)
        {
            printf("                  its steps were not counted: its program did not compile, or its steps are not linear\n");
            failed++;
        }
        else if (!_held(kind, charged))
        {
            failed++;
        }
        if (step > slowest)
        {
            slowest = step;
            slowest_name = kind.name;
        }
    }
    // Release's figures set the tables (R27, R30); another preset's are given beside them and decide nothing.
    printf("constant_measure: %u fixed charges under what their kinds' times ask\n", under);
    if (slowest > 0)
    {
        printf("the costliest step: %s, %.9f s; a constant of it at each candidate step limit:\n", slowest_name, slowest);
        for (uint32_t power = 16; power <= 26; power++)
        {
            printf("  2^%u steps: %.3f s\n", power, slowest * static_cast<double>(uint64_t{1} << power));
        }
    }
    if (_wanted(kinds, "collisions"))
    {
        for (uint32_t power = 10; power <= 14; power++)
        {
            uint32_t count = 1u << power;
            char what[64];
            snprintf(what, sizeof what, "collisions 2^%u", power);
            _keys_alone(&source, count);
            _result_t alone = _compile(source.data, runs, what);
            _colliding(&source, count, false);
            _result_t full = alone.compiled ? _compile(source.data, runs, what) : _result_t{};
            if (!full.compiled)
            {
                printf("%s FAILED: not compiled\n", what);
                failed++;
                break;
            }
            double inserts = (static_cast<double>(full.nanoseconds) - static_cast<double>(alone.nanoseconds)) / 1e9;
            printf("collisions    2^%u keys of one place: their list alone %.3f s, inserted %.3f s; the inserts %.3f s", power, alone.nanoseconds / 1e9, full.nanoseconds / 1e9, inserts);
            uint64_t steps = 0;
            double probes = static_cast<double>(_collision_sums(count, false, &steps));
            printf(", %.3f ns a probe", inserts / probes * 1e9);
            if (instruction > 0)
            {
                printf(", %.3f instructions a probe", inserts / probes / instruction);
            }
            printf("\n");
            failed += _collisions_held(&source, count, full.steps, what) ? 0 : 1;
        }
    }
    if (_wanted(kinds, "depth"))
    {
        uint32_t last = 0;
        uint64_t took = 0;
        for (uint32_t words = 64; words <= (1u << 20); words *= 2)
        {
            char what[64];
            snprintf(what, sizeof what, "depth %u, frames of %u ints", depth, words);
            _chain(&source, depth, words);
            _result_t result = _compile(source.data, runs, what);
            if (!result.compiled)
            {
                break;
            }
            last = words;
            took = result.nanoseconds;
        }
        printf("depth         %u calls: the largest frame that compiles holds %u ints (%u bytes), in %.3f s\n", depth, last, last * 8, took / 1e9);
    }
    free(source.data);
    bool decided = _rates_decided();
    printf("constant_measure: %u kinds failed\n", failed);
    return failed == 0 && decided ? 0 : 1;
}
