// spec/coverage_runs.cpp - the coverage-guided targets' long runs (plans/003 10 R21): the options run_tests.cpp's main
// takes before the framework reads the rest, and the one function both targets' cases run the engine through, as a run,
// a merge of several processes' corpora, a replay of a corpus or a mapped file, or a reduction (cases.h lists them).

#include "cases.h"
#include "differential/differential.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct _long_run_t
    {
        const char *program;
        const char *mapped;
        uint32_t progress_every;
        const char *corpus;
        const char *merge;
        const char *replay;
        const char *reduce;
        const char *debugger;
        bool verify_cost;
        bool block_cost;
        bool source_cost;
    };

    _long_run_t _long_run = {};

    // The corpora of the comma-separated `paths`, each a file write_corpus wrote, into one list of entries.
    bool _read_corpora(const char *paths, core::array_t<uint8_t> *bytes, core::array_t<uint32_t> *sizes)
    {
        for (const char *at = paths; *at != '\0';)
        {
            const char *end = strchr(at, ',');
            size_t length = end ? static_cast<size_t>(end - at) : strlen(at);
            char path[1024];
            snprintf(path, sizeof(path), "%.*s", static_cast<int>(length), at);
            if (!fuzzer::read_corpus(path, bytes, sizes))
            {
                printf("pyco-script-spec-tests: the corpus %s can't be read\n", path);
                return false;
            }
            at = end ? end + 1 : at + length;
        }
        return true;
    }

    bool _views(const core::array_t<uint8_t> &bytes, const core::array_t<uint32_t> &sizes, core::array_t<fuzzer::seed_t> *views)
    {
        uint32_t first = 0;
        for (uint32_t index = 0; index < sizes.count; index++)
        {
            if (!core::push(views, {.data = bytes.data + first, .size = sizes.data[index]}))
            {
                return false;
            }
            first += sizes.data[index];
        }
        return true;
    }

    // Each entry run once, in order, under the case's hang bound and mapped file, with nothing kept or mutated: the
    // engine's own run over exactly the entries, so a replay ends as the long run that found the input did.
    void _replay(test::context_t *context, fuzzer::target_t target, fuzzer::options_t options)
    {
        core::array_t<uint8_t> bytes = {.allocator = context->allocator};
        core::array_t<uint32_t> sizes = {.allocator = context->allocator};
        core::array_t<fuzzer::seed_t> views = {.allocator = context->allocator};
        bool read = fuzzer::read_corpus(_long_run.replay, &bytes, &sizes) && _views(bytes, sizes, &views);
        PYCO_SCRIPT_CHECK(context, read && views.count > 0);
        if (!read || views.count == 0)
        {
            printf("pyco-script-spec-tests: %s: the corpus %s can't be read whole, or holds nothing\n", options.name, _long_run.replay);
        }
        fuzzer::result_t result = {};
        if (read && views.count > 0)
        {
            options.inputs = views.count;
            options.feedback = false;
            options.compares = false;
            options.structured = nullptr;
            options.progress_every = 0;
            options.corpus_path = nullptr;
            bool ran = fuzzer::run(context->allocator, target, context, {views.data, views.count}, options, &result);
            PYCO_SCRIPT_CHECK(context, ran && !result.failed);
            if (ran)
            {
                printf("pyco-script-spec-tests: %s: replayed %u entries of %s: %s\n", options.name, result.inputs, _long_run.replay, result.failed ? "a failure" : "each passed");
            }
            if (ran && result.failed)
            {
                printf("pyco-script-spec-tests: %s: entry %u failed\n", options.name, result.found_at);
            }
        }
        core::destroy(&result.failing);
        core::destroy(&views);
        core::destroy(&sizes);
        core::destroy(&bytes);
    }

    void _merge(test::context_t *context, fuzzer::target_t target, const fuzzer::options_t &options)
    {
        core::array_t<uint8_t> bytes = {.allocator = context->allocator};
        core::array_t<uint32_t> sizes = {.allocator = context->allocator};
        core::array_t<fuzzer::seed_t> views = {.allocator = context->allocator};
        core::array_t<uint32_t> kept = {.allocator = context->allocator};
        core::array_t<fuzzer::seed_t> chosen = {.allocator = context->allocator};
        uint32_t reached = 0;
        bool made = _read_corpora(_long_run.merge, &bytes, &sizes) && _views(bytes, sizes, &views) &&
                    fuzzer::merge(context->allocator, target, context, {views.data, views.count}, &kept, &reached);
        for (uint32_t index = 0; index < kept.count && made; index++)
        {
            made = core::push(&chosen, views.data[kept.data[index]]);
        }
        PYCO_SCRIPT_CHECK(context, made);
        if (made)
        {
            printf("pyco-script-spec-tests: %s: the merge kept %u of %u entries, digest %016llx, counters reached %u of %u\n", options.name, chosen.count, views.count, static_cast<unsigned long long>(fuzzer::corpus_digest({chosen.data, chosen.count})), reached, fuzzer::counter_count());
        }
        if (made && _long_run.corpus)
        {
            made = fuzzer::write_corpus(_long_run.corpus, {chosen.data, chosen.count});
            PYCO_SCRIPT_CHECK(context, made);
        }
        core::destroy(&chosen);
        core::destroy(&kept);
        core::destroy(&views);
        core::destroy(&sizes);
        core::destroy(&bytes);
    }

    // The mapped input replayed alone and reduced, each candidate replayed by --fuzz-replay in a process of its own
    // under the debugger, kept only while it fails as the input did (fuzzer::reduce_in_processes).
    void _reduce(test::context_t *context, const char *case_name, const fuzzer::options_t &options)
    {
        core::array_t<uint8_t> input = {.allocator = context->allocator};
        core::array_t<uint8_t> reduced = {.allocator = context->allocator};
        bool read = _long_run.debugger && fuzzer::read_mapped(_long_run.reduce, &input);
        PYCO_SCRIPT_CHECK(context, read);
        if (!read)
        {
            printf("pyco-script-spec-tests: %s: the mapped file %s can't be read, or no --debugger was given\n", options.name, _long_run.reduce);
        }
        char candidate[1024];
        snprintf(candidate, sizeof(candidate), "%s.candidate", _long_run.reduce);
        char written[1024];
        snprintf(written, sizeof(written), "%s.reduced", _long_run.reduce);
        char command[4096];
        snprintf(command, sizeof(command), "'%s' --batch -o 'process launch -X false' -k 'bt 32' -k 'process kill' -k quit -- '%s' %s --fuzz-replay=", _long_run.debugger, _long_run.program, case_name);
        fuzzer::reduction_result_t result = {};
        bool made = read && fuzzer::reduce_in_processes(context->allocator, input.data, input.count, command, candidate, &reduced, &result);
        const fuzzer::seed_t kept = {.data = reduced.data, .size = reduced.count};
        made = made && fuzzer::write_corpus(written, {&kept, 1});
        if (read)
        {
            printf("pyco-script-spec-tests: %s: the mapped input, %u bytes, %s%s\n", options.name, input.count, result.fails ? "fails: " : "does not fail when replayed", result.original);
        }
        if (made)
        {
            printf("pyco-script-spec-tests: %s: reduced to %u bytes in %u candidates, written to %s; it fails: %s\n", options.name, reduced.count, result.candidates, written, result.reduced);
        }
        else if (result.fails)
        {
            printf("pyco-script-spec-tests: %s: the reduction was refused, or the reduced input fails otherwise: %s\n", options.name, result.reduced);
        }
        PYCO_SCRIPT_CHECK(context, made);
        core::destroy(&reduced);
        core::destroy(&input);
    }
} // namespace

namespace
{
    // `--fuzz-verify-cost`, an informative figure, not the hang bound's source (cases.h): a block of `functions`
    // functions, each `branches` short branches to the instruction after them, so each is a branch target, and a
    // return, laid out by the library's builder. False when it was refused or limited.
    bool _shaped(const allocator_t *allocator, uint32_t functions, uint32_t branches, bytecode::program_t *program)
    {
        bytecode::builder_t builder = bytecode::make_builder(allocator, false, nullptr, 0, 0, 0);
        const bytecode::type_t int32[1] = {bytecode::type_t::int32};
        bool made = true;
        for (uint32_t function = 0; function < functions && made; function++)
        {
            // None callable, so no name need be unique: the block is only verified.
            // With no branch, no parameter or result either, so the most functions fit: a function's smallest.
            uint32_t typed = branches > 0 ? 1 : 0;
            made = bytecode::begin_function(&builder, core::text("f"), {}, {int32, typed}, {}, {int32, typed}, 0, false) == bytecode::built_t::kept;
            for (uint32_t branch = 0; branch < branches && made; branch++)
            {
                made = bytecode::emit(&builder, {.opcode = bytecode::opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {}) == bytecode::built_t::kept;
            }
            made = made && bytecode::emit(&builder, {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = static_cast<uint8_t>(typed), .c = 0, .d = 0, .word = 0}, {}) == bytecode::built_t::kept;
            made = made && bytecode::end_function(&builder, typed, 0) == bytecode::built_t::kept;
        }
        made = made && bytecode::finish(&builder, program) == bytecode::built_t::kept;
        bytecode::destroy(&builder);
        return made;
    }

    // The most functions of `branches` branches each that fit in `maximum_size` bytes, built into `program`; 0 when
    // not even one does. A step from 2,048 covers every block the target's sizes allow (its records are 92 bytes, its
    // branches 8).
    uint32_t _fitted(const allocator_t *allocator, uint32_t maximum_size, uint32_t branches, bytecode::program_t *program)
    {
        uint32_t functions = 0;
        for (uint32_t step = 2048; step > 0; step >>= 1)
        {
            bytecode::program_t trial = {};
            if (_shaped(allocator, functions + step, branches, &trial) && trial.size <= maximum_size)
            {
                functions += step;
            }
            bytecode::destroy(&trial);
        }
        if (functions > 0 && !_shaped(allocator, functions, branches, program))
        {
            return 0;
        }
        return functions;
    }

    // The verifier's processor time at `maximum_size` on the shapes that load it most: the most functions, the longest
    // code, and between; every instruction a branch target, the worst a block of that size can hold of each. Printed:
    // the most of them goes into the block target's bound by hand (cases.h), not read by the run.
    void _verify_cost(test::context_t *context, const fuzzer::options_t &options)
    {
        const uint32_t shapes[] = {0, 8, 64, 512, UINT32_MAX};
        double most = 0;
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(shapes); index++)
        {
            // The longest code: one function's branches, as many as fit.
            uint32_t branches = shapes[index];
            bytecode::program_t program = {};
            uint32_t functions = 0;
            if (branches == UINT32_MAX)
            {
                branches = 0;
                for (uint32_t step = 2048; step > 0; step >>= 1)
                {
                    bytecode::program_t trial = {};
                    if (_shaped(context->allocator, 1, branches + step, &trial) && trial.size <= options.maximum_size)
                    {
                        branches += step;
                    }
                    bytecode::destroy(&trial);
                }
                functions = _shaped(context->allocator, 1, branches, &program) ? 1 : 0;
            }
            else
            {
                functions = _fitted(context->allocator, options.maximum_size, branches, &program);
            }
            PYCO_SCRIPT_CHECK(context, functions > 0);
            if (functions == 0)
            {
                continue;
            }
            bytecode::rejection_t rejection = {};
            bool accepted = bytecode::verify(nullptr, &program, &rejection) == bytecode::verified_t::accepted;
            PYCO_SCRIPT_CHECK(context, accepted);
            constexpr uint32_t RUNS = 20;
            test::thread_clock_t clock = test::this_thread_clock();
            uint64_t started = test::thread_nanoseconds(clock);
            for (uint32_t run = 0; run < RUNS && accepted; run++)
            {
                PYCO_SCRIPT_UNUSED(bytecode::verify(nullptr, &program, &rejection));
            }
            double each = static_cast<double>(test::thread_nanoseconds(clock) - started) / RUNS;
            test::release_thread_clock(clock);
            most = accepted && each > most ? each : most;
            printf("pyco-script-spec-tests: the verifier's cost: %u functions of %u branches, %u bytes of %u: %s, %.0f us\n", functions, branches, program.size, options.maximum_size, accepted ? "accepted" : "REJECTED", each / 1000);
            bytecode::destroy(&program);
        }
        printf("pyco-script-spec-tests: the verifier's cost at %u bytes: at most %.0f us\n", options.maximum_size, most / 1000);
    }

    // `--fuzz-source-cost`, an informative figure, not the hang bound's source (cases.h): main.pyco texts built to each
    // of the compiler's limits at the target's maximum size, and two run to their step budget (AQ177) at four sizes,
    // each run through the target, its processor time printed a byte and whole, with the budget its size gives. Every
    // shape has a `main` the target runs: one that reaches no run fails the calibration, which would time the checker
    // alone (AQ178). `--fuzz-source-work=<n>` measures under another WORK. A shape is a head, a part repeated until the
    // size is reached, and a tail; a part is its lead, its nesting (`open` `depth` times, `middle`, `close` as many),
    // and its trail, a `#` in any of them the part's index, so each part's names are its own. A nesting shape's part
    // is a statement nested to the parser's limit. (AQ178: the nesting shapes once repeated their whole statement at
    // each level, `x := (x := (`, a syntax error, and the others one name, a redeclaration, so they timed failures.)
    struct _source_shape_t
    {
        const char *name;
        const char *head;
        const char *lead; // once a part, before its nesting
        const char *open; // nested `depth` times, or repeated when `depth` is 0
        const char *middle;
        const char *close;
        const char *trail; // once a part, after its nesting
        uint32_t depth;
        const char *tail;
        bool every_size; // measured at each of _SIZES, else at the maximum alone
    };

    const uint32_t _SIZES[] = {2048, 8192, 16384, 32768};

    // `shape`'s text at most `size` bytes long, in `built`.
    bool _shape_text(const _source_shape_t &shape, uint32_t size, core::string_builder_t *built)
    {
        core::array_t<char> &text = built->bytes;
        core::clear(&text);
        size_t room = size - strlen(shape.tail) - 1;
        bool made = core::append(built, core::text(shape.head));
        uint32_t levels = shape.depth > 0 ? shape.depth : 1;
        for (uint32_t index = 0; made && text.count < room; index++)
        {
            // One part, each `#` its index.
            char number[16];
            snprintf(number, sizeof(number), "%u", index);
            const char *pieces[] = {shape.lead, shape.open, shape.middle, shape.close, shape.trail};
            const uint32_t times[] = {1, levels, 1, shape.depth, 1};
            size_t part = 0;
            for (uint32_t piece = 0; piece < 5; piece++)
            {
                for (const char *at = pieces[piece]; *at; at++)
                {
                    part += (*at == '#' ? strlen(number) : 1) * times[piece];
                }
            }
            if (text.count + part > room)
            {
                break;
            }
            for (uint32_t piece = 0; piece < 5 && made; piece++)
            {
                for (uint32_t time = 0; time < times[piece] && made; time++)
                {
                    for (const char *at = pieces[piece]; *at && made; at++)
                    {
                        made = *at == '#' ? core::append(built, core::text(number)) : core::push(&text, *at);
                    }
                }
            }
        }
        return made && core::append(built, core::text(shape.tail));
    }

    void _source_cost(test::context_t *context, fuzzer::target_t target, const fuzzer::options_t &options)
    {
        // The `f` shapes' `main` calls `f` with values the checker can't fold away: `y` 7 and `c` true, from `main`'s
        // own locals, so each nesting runs (the whiles and loops to the budget).
#define PYCO_SCRIPT_CALLS_F "}\n\nmain :: function() int {\n    y := 7\n    c := y > 0\n    f(y, c)\n    return 0\n}\n"
#define PYCO_SCRIPT_RETURNS_F "}\n\nmain :: function() int {\n    y := 7\n    return f(y)\n}\n"
        const _source_shape_t shapes[] = {
            {"nested ifs", "f :: function(y int, c bool) {\n", "", "if c {\n", "x := y\n", "}\n", "", 254, PYCO_SCRIPT_CALLS_F, false},
            {"nested whiles", "f :: function(y int, c bool) {\n", "", "while c {\n", "break\n", "}\n", "", 254, PYCO_SCRIPT_CALLS_F, false},
            {"nested loops", "f :: function(y int, c bool) {\n", "", "for _ in 0 ..< y {\n", "x := y\n", "}\n", "", 254, PYCO_SCRIPT_CALLS_F, false},
            {"nested brackets", "f :: function(y int, c bool) {\n", "x# := ", "(", "y", ")", "\n", 250, PYCO_SCRIPT_CALLS_F, false},
            {"nested sums", "f :: function(y int, c bool) {\n", "x# := ", "y + (", "y", ")", "\n", 250, PYCO_SCRIPT_CALLS_F, false},
            {"nested conditionals", "f :: function(y int, c bool) {\n", "x# := ", "if c then (", "y", ") else y", "\n", 125, PYCO_SCRIPT_CALLS_F, false},
            {"nested calls", "g :: function(y int) int {\n    return y\n}\n\nf :: function(y int, c bool) {\n", "x# := ", "g(", "y", ")", "\n", 250, PYCO_SCRIPT_CALLS_F, false},
            {"functions", "", "", "h# :: function(y int) int {\n    return y * 3 + 1\n}\n", "", "", "", 0, "main :: function() int {\n    return h0(7)\n}\n", false},
            {"values live", "f :: function(p int) int {\nx := 0\ny := p\n", "", "x = y * 3 + 1\ny = x + y\n", "", "", "", 0, "return y\n" PYCO_SCRIPT_RETURNS_F, false},
            {"one expression", "f :: function(y int) int {\n    return y", "", " + y * 3", "", "", "", 0, "\n" PYCO_SCRIPT_RETURNS_F, false},
            // AQ177: a loop's body, and a function's called from a loop, filling the size and run to the budget (a step
            // a back edge or a call): a step's cost grows with what it runs.
            {"a loop to its budget", "main :: function() int {\n    x := 1\n    n := 0\n    while n < 2147483647 {\n        n += 1\n", "", "        x = (x * 3 + n) & 1023\n", "", "", "", 0,
             "    }\n    return x\n}\n", true},
            {"calls to the budget", "g :: function(n int) int {\n    x := n\n", "", "    x = (x * 3 + n) & 1023\n", "", "", "", 0,
             "    return x\n}\n\nmain :: function() int {\n    total := 0\n    for n in 0 ..< 2147483647 {\n        total = (total + g(n)) & 1023\n    }\n    return total\n}\n", true},
            // AQ200: bytes made under the budget and the live cap, which the input's work ends: a wide `text` grown
            // each step and appended whole into an emptied string by every part; and an `[]int8` grown each part and
            // copied whole by a shared copy's push, which the interpreter holds at 8 bytes an element, its side 9 times
            // the others'.
            {"a wide text appended whole to the budget (AQ200)", "main :: function() int {\n    s := \"\"\n    t := \"\"\n    n := 0\n    while n < 2147483647 {\n        n += 1\n        s += \"{n:65535}\"\n", "",
             "        t = \"\"\n        t += s\n", "", "", "", 0, "    }\n    return t.length()\n}\n", true},
            {"an []int8 grown and copied to the budget (AQ200)", "main :: function() int {\n    a := []int8{}\n    b := []int8{}\n    n := 0\n    while n < 2147483647 {\n        n += 1\n", "",
             "        a.push(1)\n        b = a\n        b.push(2)\n", "", "", "", 0, "    }\n    return a.length() + b.length()\n}\n", true},
            // AQ201: work no step and no allocation pays, which the input's unpaid count ends: long strings compared
            // and searched, a large array's front moved, a large fixed array searched, arrays of long strings and of
            // large fixed arrays searched, long strings sorted, and two large fixed arrays copied and compared.
            {"two long equal strings compared (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += if s == t then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a long text searched for an absent pattern (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += if s.contains(\"      z\") then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"an insert and a remove at a large array's front (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    f := [1000000]int{}\n    a := f[0 ..< 1000000]\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        a.insert(0, i)\n        _ = a.remove(0)\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a large fixed array searched for an absent value (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    f := [4000000]int{}\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += if f.contains(-1) then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"long equal strings' array searched for a longer one (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n" "    u := t\n    u += \"!\"\n    a := [s, s, s, s]\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += if a.contains(u) then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"large fixed arrays' array searched for another (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    g := [100000]int{}\n    a := [g, g, g, g]\n    h := g\n    h[99999] = 1\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += if a.contains(h) then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"long equal strings sorted (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n" "    a := [s, t, s, t, s, t, s, t]\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        a.sort()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"two fixed arrays copied and compared (AQ201)", "main :: function() int {\n    n := 1\n    x := 0\n" "    a := [4000000]int{}\n    b := [4000000]int{}\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        b = a\n        x += if a == b then 1 else 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"empty strings' fixed array copied and zeroed (AQ204)", "main :: function() int {\n    n := 1\n    x := 0\n" "    a := [100000]string{}\n    b := [100000]string{}\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        b = a\n        b = [100000]string{}\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            // 005/07 R13: a map's work no step and no allocation pays: a long string key hashed and compared at each
            // lookup (`hashed`); a map grown at its back and emptied at its front, each removal moving every later
            // entry (`rebuilt`) and each insert searched in the oracles' scans (`probed`); and a growing map looked up
            // for a key it never holds (`probed`).
            {"a long string key looked up (R13)", "main :: function() int {\n    n := 1\n    x := 0\n" "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n    m := [s: 1]\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        x += m[t] ?? 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a map grown at its back and emptied at its front (R13)", "main :: function() int {\n    m := [0: 0]\n    j := 1\n    k := 0\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        m[j] = j\n        m[j + 1] = j\n        j += 2\n        _ = m.remove(k)\n        k += 1\n", "", "", "", 0, "    }\n    return m.length()\n}\n", true},
            {"a growing map looked up for an absent key (R13)", "main :: function() int {\n    m := [0: 0]\n    x := 0\n    j := 1\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        m[j] = j\n        j += 1\n        x += m[-1] ?? 0\n", "", "", "", 0,
             "    }\n    return x\n}\n", true},
            {"a struct of strings' fixed array copied and zeroed (AQ204)", "w :: struct { a string = \"ab\", b string = \"cd\" }\n\nmain :: function() int {\n    n := 1\n    x := 0\n" "    a := [50000]w{}\n    b := [50000]w{}\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "", "        b = a\n        b = [50000]w{}\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            // AQ354: 10-2's `strings` calls, each to the unpaid cap: a pad and a repeat, paid as `copied` by their text
            // and result, writing a million copies of a one-byte piece; a parse, paid as `searched` by its text; a join
            // of a million empty parts, paid as `walked` a word a part; a case changed and a text to bytes and back,
            // paid as `copied`, each a million bytes.
            {"a text padded a character at a time (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += strings.pad_left(\"\", 1000000, ' ').length()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a long digit text parsed (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n    d := strings.pad_left(\"1\", 1000000, '0')\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += strings.parse_int[int](d) ?? 0\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a one-byte text repeated (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += strings.repeat(\"a\", 1000000).length()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"many empty parts joined (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n    e := [1000000]string{}\n    p := e[0 ..< 1000000]\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += strings.join(p, \"\").length()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a long text's case changed (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n    t := strings.pad_left(\"\", 1000000, 'a')\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += strings.to_upper(t).length()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
            {"a long text to bytes and back (AQ354)", "import strings\n\nmain :: function() int {\n    x := 0\n    t := strings.pad_left(\"\", 1000000, 'a')\n" "    i := 0\n    while i < 2147483647 {\n        i += 1\n", "",
             "        x += (strings.from_bytes(strings.to_bytes(t)) ?? \"\").length()\n", "", "", "", 0, "    }\n    return x\n}\n", true},
        };
#undef PYCO_SCRIPT_CALLS_F
#undef PYCO_SCRIPT_RETURNS_F
        core::string_builder_t built = {.bytes = {.allocator = context->allocator}};
        double most = 0;
        const char *costliest = "";
        uint32_t costliest_size = 0;
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(shapes); index++)
        {
            const _source_shape_t &shape = shapes[index];
            if (!cost_shape_chosen(shape.name))
            {
                continue;
            }
            for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(_SIZES); which++)
            {
                uint32_t size = shape.every_size ? _SIZES[which] : options.maximum_size;
                if (!shape.every_size && which > 0)
                {
                    break;
                }
                bool made = _shape_text(shape, size, &built);
                PYCO_SCRIPT_CHECK(context, made);
                if (!made)
                {
                    continue;
                }
                double taken = 0;
                bool ran = false;
                uint32_t worked = source_runs_work_capped() + source_runs_unpaid();
                uint32_t interpreted = source_runs_unpaid_interpreter();
                bool passed = source_text_cost(context, target, built.bytes.data, built.bytes.count, &taken, &ran);
                PYCO_SCRIPT_CHECK(context, passed && ran);
                worked = source_runs_work_capped() + source_runs_unpaid() - worked;
                interpreted = source_runs_unpaid_interpreter() - interpreted;
                printf("pyco-script-spec-tests: the source target's cost: %s, %u bytes, budget %llu steps, work %llu bytes: %.1f ms, %.0f ns a byte, %u runs passed over at the work or unpaid cap, %u at the interpreter's unpaid cap%s\n", shape.name,
                       built.bytes.count, static_cast<unsigned long long>(source_step_budget(built.bytes.count, source_work())), static_cast<unsigned long long>(differential::work_bytes()), taken / 1e6, taken / built.bytes.count, worked, interpreted,
                       ran ? "" : ", REACHED NO RUN");
                if (taken > most)
                {
                    most = taken;
                    costliest = shape.name;
                    costliest_size = built.bytes.count;
                }
            }
        }
        printf("pyco-script-spec-tests: the source target's cost under WORK %llu: at most %.1f ms (%s, %u bytes)\n", static_cast<unsigned long long>(source_work()), most / 1e6, costliest, costliest_size);
        core::destroy(&built.bytes);
    }
} // namespace

bool source_text_cost(test::context_t *context, fuzzer::target_t target, const char *text, uint32_t length, double *nanoseconds, bool *ran)
{
    uint32_t before = source_runs_made();
    test::thread_clock_t clock = test::this_thread_clock();
    uint64_t started = test::thread_nanoseconds(clock);
    bool passed = target(context, reinterpret_cast<const uint8_t *>(text), length);
    *nanoseconds = static_cast<double>(test::thread_nanoseconds(clock) - started);
    test::release_thread_clock(clock);
    *ran = source_runs_made() > before;
    return passed;
}

void a_cost_shape_reaching_no_run_is_caught(test::context_t *context)
{
    // A shape as the ten before AQ178 were, its function `f` and no `main`, checked and run nothing; and the same with
    // a `main`, which runs.
    const char *planted = "f :: function(y int) int {\n    return y * 3 + 1\n}\n";
    const char *running = "f :: function(y int) int {\n    return y * 3 + 1\n}\n\nmain :: function() int {\n    y := 7\n    return f(y)\n}\n";
    double taken = 0;
    bool ran = true;
    PYCO_SCRIPT_CHECK(context, source_text_cost(context, fuzz_source, planted, static_cast<uint32_t>(strlen(planted)), &taken, &ran));
    PYCO_SCRIPT_CHECK(context, !ran);
    PYCO_SCRIPT_CHECK(context, source_text_cost(context, fuzz_source, running, static_cast<uint32_t>(strlen(running)), &taken, &ran));
    PYCO_SCRIPT_CHECK(context, ran);
}

void the_source_budget_falls_with_size(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, source_step_budget(0, 1000000) == SOURCE_MOST_STEPS);
    PYCO_SCRIPT_CHECK(context, source_step_budget(50, 1000000) == SOURCE_MOST_STEPS);
    PYCO_SCRIPT_CHECK(context, source_step_budget(100, 1000000) == SOURCE_MOST_STEPS);
    PYCO_SCRIPT_CHECK(context, source_step_budget(101, 1000000) == 9900);
    PYCO_SCRIPT_CHECK(context, source_step_budget(4000, 1000000) == 250);
    PYCO_SCRIPT_CHECK(context, source_step_budget(15625, 1000000) == SOURCE_FLOOR_STEPS);
    PYCO_SCRIPT_CHECK(context, source_step_budget(32768, 1000000) == SOURCE_FLOOR_STEPS);
}

bool coverage_option(const char *program, const char *argument)
{
    _long_run.program = program;
    if (strcmp(argument, "--fuzz-source-cost") == 0)
    {
        _long_run.source_cost = true;
        return true;
    }
    if (strncmp(argument, "--fuzz-block-work=", 18) == 0)
    {
        set_block_work(strtoull(argument + 18, nullptr, 10));
        return true;
    }
    if (strncmp(argument, "--fuzz-source-work=", 19) == 0)
    {
        set_source_work(strtoull(argument + 19, nullptr, 10));
        return true;
    }
    if (strncmp(argument, "--fuzz-cost-shape=", 18) == 0)
    {
        set_cost_shape(argument + 18);
        return true;
    }
    if (strncmp(argument, "--fuzz-frame-bytes=", 19) == 0)
    {
        set_frame_bytes(strtoull(argument + 19, nullptr, 10));
        return true;
    }
    if (strncmp(argument, "--fuzz-unpaid-bytes=", 20) == 0)
    {
        differential::set_unpaid_bytes(strtoull(argument + 20, nullptr, 10));
        return true;
    }
    if (strncmp(argument, "--fuzz-work-bytes=", 18) == 0)
    {
        differential::set_work_bytes(strtoull(argument + 18, nullptr, 10));
        return true;
    }
    if (strcmp(argument, "--fuzz-block-cost") == 0)
    {
        _long_run.block_cost = true;
        return true;
    }
    if (strcmp(argument, "--fuzz-verify-cost") == 0)
    {
        _long_run.verify_cost = true;
        return true;
    }
    struct
    {
        const char *prefix;
        const char **value;
    } const names[] = {{"--fuzz-mapped=", &_long_run.mapped}, {"--fuzz-corpus=", &_long_run.corpus}, {"--fuzz-merge=", &_long_run.merge}, {"--fuzz-replay=", &_long_run.replay}, {"--fuzz-reduce=", &_long_run.reduce}, {"--debugger=", &_long_run.debugger}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(names); index++)
    {
        size_t length = strlen(names[index].prefix);
        if (strncmp(argument, names[index].prefix, length) == 0)
        {
            *names[index].value = argument + length;
            return true;
        }
    }
    if (strncmp(argument, "--fuzz-progress=", 16) == 0)
    {
        _long_run.progress_every = static_cast<uint32_t>(strtoul(argument + 16, nullptr, 10));
        return true;
    }
    return false;
}

void run_coverage_target(test::context_t *context, const char *case_name, fuzzer::target_t target, fuzzer::options_t options, core::view_t<const fuzzer::seed_t> seeds)
{
    if (_long_run.verify_cost)
    {
        _verify_cost(context, options);
        return;
    }
    if (_long_run.block_cost)
    {
        block_cost(context, options.maximum_size);
        return;
    }
    if (_long_run.source_cost)
    {
        _source_cost(context, target, options);
        return;
    }
    if (_long_run.reduce)
    {
        _reduce(context, case_name, options);
        return;
    }
    options.mapped_path = _long_run.mapped;
    if (_long_run.replay)
    {
        _replay(context, target, options);
        return;
    }
    if (_long_run.merge)
    {
        _merge(context, target, options);
        return;
    }
    options.progress_every = _long_run.progress_every;
    options.corpus_path = _long_run.corpus;
    fuzzer::result_t result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, target, context, seeds, options, &result));
    PYCO_SCRIPT_CHECK(context, !result.failed);
    // R4's first line names the seed and the input a finding came from.
    if (result.failed)
    {
        printf("pyco-script-spec-tests: %s: input %u of seed %llu failed\n", options.name, result.found_at, static_cast<unsigned long long>(options.seed));
    }
    core::destroy(&result.failing);
}

namespace
{
    // One corpus file's text replayed: its first line; a block's verdict line, then its hex; a block held to that
    // verdict; and the input run through its target. Whether it held, each failure printed with `path`, for the case
    // to check, and for a_block_that_lost_its_verdict_fails to see refused (AQ73).
    bool _replays(test::context_t *context, const core::array_t<uint8_t> &text, bool hex, fuzzer::target_t target, const char *what, const char *path)
    {
        const char *broke = "# broke: ";
        const char *held = "# held: ";
        bool opens = text.count > strlen(broke) && memcmp(text.data, broke, strlen(broke)) == 0;
        // A source program kept for its cost (11 R17), `# held: <what>, ends <trap>`: no finding, so no block has one.
        bool holds = !hex && !opens && text.count > strlen(held) && memcmp(text.data, held, strlen(held)) == 0;
        opens = opens || holds;
        uint32_t first = 0;
        while (first < text.count && text.data[first] != '\n')
        {
            first++;
        }
        const char *ends = ", ends ";
        core::string_view_t trap = {};
        for (uint32_t at = 0; holds && at + strlen(ends) <= first; at++)
        {
            if (memcmp(text.data + at, ends, strlen(ends)) == 0)
            {
                trap = {.data = reinterpret_cast<const char *>(text.data + at + strlen(ends)), .length = first - at - static_cast<uint32_t>(strlen(ends))};
            }
        }
        opens = opens && (!holds || trap.length > 0);
        // A block's verdict line, after the first.
        const char *verdict = "# verdict: ";
        uint32_t verdict_at = first + 1;
        bool judged = !hex || (opens && verdict_at + strlen(verdict) < text.count && memcmp(text.data + verdict_at, verdict, strlen(verdict)) == 0);
        core::string_view_t recorded = {};
        if (hex && judged)
        {
            first = verdict_at + static_cast<uint32_t>(strlen(verdict));
            recorded.data = reinterpret_cast<const char *>(text.data + first);
            while (first < text.count && text.data[first] != '\n')
            {
                first++;
            }
            recorded.length = first - (verdict_at + static_cast<uint32_t>(strlen(verdict)));
        }
        // The hex: two digits a byte, anything but a digit or whitespace refused, and an odd digit left over too.
        core::array_t<uint8_t> input = {.allocator = context->allocator};
        bool parsed = opens && judged;
        uint32_t digits = 0;
        uint8_t value = 0;
        for (uint32_t index = first; hex && index < text.count && parsed; index++)
        {
            uint8_t character = text.data[index];
            int32_t digit = character >= '0' && character <= '9'   ? character - '0'
                            : character >= 'a' && character <= 'f' ? character - 'a' + 10
                            : character >= 'A' && character <= 'F' ? character - 'A' + 10
                                                                   : -1;
            if (digit < 0)
            {
                parsed = character == ' ' || character == '\n' || character == '\r' || character == '\t';
                continue;
            }
            value = static_cast<uint8_t>(value << 4 | digit);
            parsed = ++digits % 2 != 0 || core::push(&input, value);
        }
        parsed = parsed && (!hex || (digits % 2 == 0 && input.count > 0));
        bool kept_verdict = true;
        if (hex && parsed)
        {
            // The verifier's verdict now, against the one recorded.
            bytecode::verified_t verified = bytecode::verified_t::refused;
            bytecode::rule_t rule = bytecode::rule_t::block_size;
            bool read = block_verdict(input.data, input.count, &verified, &rule);
            core::string_builder_t found = {.bytes = {.allocator = context->allocator}};
            bool named = read && (verified == bytecode::verified_t::accepted ? core::append(&found, core::text("accepted"))
                                                                             : core::append(&found, core::text("rejected by ")) && core::append(&found, bytecode::rule_name(rule)));
            kept_verdict = named && verified != bytecode::verified_t::refused && core::equal({.data = found.bytes.data, .length = found.bytes.count}, recorded);
            if (!kept_verdict)
            {
                printf("pyco-script-spec-tests: %s: %s records \"%.*s\" but was %.*s\n", what, path, static_cast<int>(recorded.length), recorded.data, static_cast<int>(found.bytes.count), found.bytes.data);
            }
            core::destroy(&found.bytes);
        }
        const core::array_t<uint8_t> &run = hex ? input : text;
        uint32_t made = source_runs_made();
        uint32_t passed_over = source_runs_capped() + source_runs_work_capped() + source_runs_unpaid();
        test::thread_clock_t clock = test::this_thread_clock();
        uint64_t started = test::thread_nanoseconds(clock);
        bool passed = parsed && target(context, run.data, run.count);
        double taken = static_cast<double>(test::thread_nanoseconds(clock) - started);
        test::release_thread_clock(clock);
        if (parsed && holds)
        {
            // A held program must run to the trap it names, every run of it compared: none passed over at a cap, so it
            // stays the costliest input the caps admit, and a cap moved below it is seen here.
            uint32_t ended = 0;
            bool ran = source_last_trap(&ended) && source_runs_made() > made;
            bool compared = source_runs_capped() + source_runs_work_capped() + source_runs_unpaid() == passed_over;
            core::string_view_t name = ran ? ir::trap_name(static_cast<ir::trap_t>(ended)) : core::text("no run");
            bool kept = ran && compared && core::equal(name, trap);
            printf("pyco-script-spec-tests: %s: %s, held for its cost: %.1f ms, ended %.*s%s\n", what, path, taken / 1e6, static_cast<int>(name.length), name.data,
                   kept ? "" : compared ? ", not the trap it names" : ", a run of it passed over at a cap");
            passed = passed && kept;
        }
        if (!parsed)
        {
            printf("pyco-script-spec-tests: %s: %s can't be read, or is no corpus file (its first line, its verdict, or its hex)\n", what, path);
        }
        else if (!passed)
        {
            printf("pyco-script-spec-tests: %s: %s no longer passes\n", what, path);
        }
        core::destroy(&input);
        return parsed && kept_verdict && passed;
    }

    // A corpus directory's files, each a reduced finding of one of the two targets (plans/003 10 R4, R20), listed at
    // run time by their extension (test::list_files), so a finding added changes no binary: its first line
    // `# broke: <check> at <snapshot>, <seed>/<input>`, then the input. A source finding is main.pyco whole, that line
    // a Pyco Script comment in it; a block finding's input is its bytes in hex after that line, whitespace between
    // them, since a block is no text. Each is run through its target, which must pass it now. A block finding's second
    // line records the verdict it must keep, `# verdict: accepted` or `# verdict: rejected by <rule>`, and the block is
    // held to it, so a block that stops reaching its rule, by a format's version or any other, fails, named (AQ73).
    // A source program kept for its cost, the costliest the caps admit (11 R17), opens `# held: <what>, ends <trap>`
    // instead, and must run to that trap with no run of it passed over at a cap; its processor time is printed.
    void _replay_directory(test::context_t *context, const char *directory, const char *extension, bool hex, fuzzer::target_t target, const char *what)
    {
        test::file_names_t names = {};
        bool listed = test::list_files(context->allocator, directory, extension, &names);
        PYCO_SCRIPT_CHECK(context, listed);
        uint32_t files = 0;
        const char *at = names.bytes;
        for (uint32_t file = 0; file < names.count; file++, at += strlen(at) + 1)
        {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", directory, at);
            core::array_t<uint8_t> text = {.allocator = context->allocator};
            FILE *opened = test::open_input(path, "rb");
            bool kept = opened != nullptr;
            for (int byte = opened ? fgetc(opened) : EOF; byte != EOF && kept; byte = fgetc(opened))
            {
                kept = core::push(&text, static_cast<uint8_t>(byte));
            }
            if (opened)
            {
                fclose(opened);
            }
            bool held = kept && _replays(context, text, hex, target, what, path);
            PYCO_SCRIPT_CHECK(context, held);
            files += held ? 1 : 0;
            core::destroy(&text);
        }
        printf("pyco-script-spec-tests: %s: %u files replayed, each held\n", what, files);
        test::destroy(&names);
    }
} // namespace

void the_block_corpus_still_holds(test::context_t *context)
{
    _replay_directory(context, PYCO_SCRIPT_BLOCK_CORPUS_DIRECTORY, ".block", true, fuzz_block, "the block corpus");
}

void a_block_that_lost_its_verdict_fails(test::context_t *context)
{
    // The block corpus's finding with its version made another, as a format's change could leave it: rejected by
    // `version`, not by the debug_paths it records, so the replay must refuse it, though the block target passes it
    // (AQ73).
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_BLOCK_CORPUS_DIRECTORY, "debug_paths_past_their_size.block");
    core::array_t<uint8_t> text = {.allocator = context->allocator};
    FILE *opened = test::open_input(path, "rb");
    bool kept = opened != nullptr;
    for (int byte = opened ? fgetc(opened) : EOF; byte != EOF && kept; byte = fgetc(opened))
    {
        kept = core::push(&text, static_cast<uint8_t>(byte));
    }
    if (opened)
    {
        fclose(opened);
    }
    PYCO_SCRIPT_REQUIRE(context, kept && text.count > 0);
    // The header's magic, `50 59 43 42`, then the two digits of its version's first byte, the last made another.
    const char *magic = "50 59 43 42 ";
    uint32_t at = 0;
    while (at + strlen(magic) + 2 <= text.count && memcmp(text.data + at, magic, strlen(magic)) != 0)
    {
        at++;
    }
    PYCO_SCRIPT_REQUIRE(context, at + strlen(magic) + 2 <= text.count);
    uint8_t *digit = text.data + at + strlen(magic) + 1;
    *digit = *digit == '5' ? '6' : '5';
    PYCO_SCRIPT_CHECK(context, !_replays(context, text, true, fuzz_block, "a block that lost its verdict", path));
    core::destroy(&text);
}

void the_source_corpus_still_holds(test::context_t *context)
{
    _replay_directory(context, PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY, ".pyco", false, fuzz_source, "the source corpus");
}

namespace
{
    // One file of the source corpus, whole; false when it can't be read or holds nothing.
    bool _source_corpus_file(const char *name, core::array_t<uint8_t> *text)
    {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY, name);
        FILE *opened = test::open_input(path, "rb");
        bool kept = opened != nullptr;
        for (int byte = opened ? fgetc(opened) : EOF; byte != EOF && kept; byte = fgetc(opened))
        {
            kept = core::push(text, static_cast<uint8_t>(byte));
        }
        if (opened)
        {
            fclose(opened);
        }
        return kept && text->count > 0;
    }

    // `text` with its first `from` replaced by `to`; false when `from` is not in it or the allocator refused.
    bool _replaced(test::context_t *context, core::array_t<uint8_t> *text, const char *from, const char *to)
    {
        uint32_t length = static_cast<uint32_t>(strlen(from));
        uint32_t at = 0;
        while (at + length <= text->count && memcmp(text->data + at, from, length) != 0)
        {
            at++;
        }
        if (at + length > text->count)
        {
            return false;
        }
        core::array_t<uint8_t> made = {.allocator = context->allocator};
        bool kept = true;
        for (uint32_t index = 0; index < at && kept; index++)
        {
            kept = core::push(&made, text->data[index]);
        }
        for (const char *character = to; *character != 0 && kept; character++)
        {
            kept = core::push(&made, static_cast<uint8_t>(*character));
        }
        for (uint32_t index = at + length; index < text->count && kept; index++)
        {
            kept = core::push(&made, text->data[index]);
        }
        core::destroy(text);
        *text = made;
        return kept;
    }
} // namespace

void a_held_program_off_its_trap_fails(test::context_t *context)
{
    // The source corpus's two programs held for their cost (11 R17), each as kept, then moved past what it holds: the
    // deep one naming another trap, and nested a level deeper, which its step budget ends first; the wide one a string
    // a row wider, which the input's work cap passes over. The replay must pass the first and refuse the rest.
    core::array_t<uint8_t> deep = {.allocator = context->allocator};
    core::array_t<uint8_t> wide = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _source_corpus_file("the_deepest_tree.pyco", &deep) && _source_corpus_file("the_widest_nested_strings.pyco", &wide));
    PYCO_SCRIPT_CHECK(context, _replays(context, deep, false, fuzz_source, "a held program as kept", "the_deepest_tree.pyco"));
    PYCO_SCRIPT_CHECK(context, _replays(context, wide, false, fuzz_source, "a held program as kept", "the_widest_nested_strings.pyco"));
    core::array_t<uint8_t> other = {.allocator = context->allocator};
    for (uint32_t at = 0; at < deep.count; at++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&other, deep.data[at]));
    }
    PYCO_SCRIPT_REQUIRE(context, _replaced(context, &other, ", ends index_out_of_bounds", ", ends division_by_zero"));
    PYCO_SCRIPT_CHECK(context, !_replays(context, other, false, fuzz_source, "a held program naming another trap", "the_deepest_tree.pyco"));
    PYCO_SCRIPT_REQUIRE(context, _replaced(context, &deep, "while n < 2513", "while n < 2514"));
    PYCO_SCRIPT_CHECK(context, !_replays(context, deep, false, fuzz_source, "a held program past its step budget", "the_deepest_tree.pyco"));
    PYCO_SCRIPT_REQUIRE(context, _replaced(context, &wide, "while m < 17", "while m < 18"));
    PYCO_SCRIPT_CHECK(context, !_replays(context, wide, false, fuzz_source, "a held program past its work cap", "the_widest_nested_strings.pyco"));
    core::destroy(&other);
    core::destroy(&wide);
    core::destroy(&deep);
}
