// tools/constant_measure.cpp - pyco-script-constant-measure: R7's measure for R24 (plans/006-abstraction 04 Q7, R7,
// R24, R25). At compile time the budget counts the work that grows with data as steps, so a byte's and an element's
// rates are set against a step of 20's, a loop's iteration, and then the step limit, so the slowest constant inside it
// takes a few seconds. Each kind below is a constant `K :: work(k)` whose `work` makes its data once and then does
// its work k times, one iteration each, each iteration moving or making a known count of units (bytes or elements);
// it is compiled through the public API (`compile_text`), and its time is the least of `--runs=N` compiles (3). A
// kind's figure is the time an iteration from two counts of iterations, so the data's making cancels:
// (t(k2) - t(k1)) / (k2 - k1); then the time a unit, and how many loop iterations a unit costs, the rate R7 asks for.
// The loop kind is measured first, as the unit of the others. Before R24's charges are built a kind's iterations cost
// one step each; the table of candidate limits gives the slowest constant of each step limit at that cost.
//
// Two kinds are not linear in their iterations and are given apart:
// - keys that share one place: a map's lookup among keys of one place compares every one. The keys here are chosen
//   through the inverse of the VM's integer key hash (`core::mix64`, seed 0) to share the hash's high 32 bits, which
//   decide the home slot at every size, so the i-th insertion probes i slots: n inserts do n^2 / 2 probes. Its time
//   is given for n from 2^10 to 2^14, and a probe's time from it;
// - the depth: a chain of `--depth` calls (18: 1,024), each frame holding a fixed array, its frame's memory counted
//   past the first 64 KiB (18, R6): the largest frame whose chain at the full depth compiles, and its time.
//
// It times, so it runs alone on the machine at pressure level 1 (CLAUDE.md), on `release` and on `debug`, by hand;
// never in ctest. Usage: pyco-script-constant-measure [--runs=N] [--kinds=a,b,...] [--depth=N]

#include <pyco-script/pyco_script.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    constexpr uint64_t MEMORY_LIMIT = uint64_t{1} << 24;

    uint64_t _now()
    {
        timespec now = {};
        clock_gettime(CLOCK_UPTIME_RAW, &now);
        return static_cast<uint64_t>(now.tv_sec) * 1000000000ull + static_cast<uint64_t>(now.tv_nsec);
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

    // A kind of stepless work: `setup` makes its data in `work`'s body, `step` is the loop's body, run `steps`
    // times; both may read `steps`. `limit` is the memory its data holds alive at once, for the table.
    struct _kind_t
    {
        const char *name;
        const char *before; // a function the step calls, declared before `work`; "" for none
        const char *setup;
        const char *step;
        const char *data;
        uint32_t first;
        uint32_t second;
        uint32_t charge; // the steps one iteration is charged today: 1, or a sort's n log n besides
        uint64_t units;  // the bytes or elements one iteration moves or makes; 0 for the loop itself
        const char *unit;
    };

    // Each kind's data at the memory limit, alive at once with what its step makes (2^24 bytes and elements):
    // - a string of 2^22 − 1 bytes, joined to one byte a step: the original and the join, whose room is counted
    //   (2^23 − 2 bytes is past the limit, E9903);
    // - an array of 2^22 bytes copied on write a step: the original, the copy, and the repeat's string it was made
    //   from while it is made, 3 × 2^22;
    // - an array of 2^21 strings of one byte copied on write: each element's handle and its count copied;
    // - an array of 2^22 bytes with an element inserted at the front a step and the last one popped: every element
    //   moved, its room at most twice its elements;
    // - a map of 2^18 entries copied on write: 2^18 steps to make it, inside the step limit, the rest the copies;
    // - 2^21 one-byte strings joined a step: 2^21 bytes made and dropped;
    // - a sort of 2^12 bytes a step, charged 2^12 × 12 steps, so 16 sorts fit 2^20: its time a charged step;
    // - two strings of 2^22 − 1 equal bytes, made apart, compared: every byte read, nothing made;
    // - a search through a string of 2^22 bytes for a pattern it does not hold (`core::find_bytes`): nothing made;
    // - a call whose frame holds `[8192]string`: its counted run of 8,192 words zeroed at entry, filled by the
    //   literal, released and zeroed at the return, all in the one step a call is charged today;
    // - the text form of an array of 2^19 bytes, `[120, 120, ...]`, 5 bytes an element: the writer's buffer, at most
    //   2^22 bytes by doubling, and the string it is appended to, alive with the array;
    // The kinds the auditor's reading asked for (006-04-3-reading, AQ499 to AQ502), each a unit against its rate:
    // - a map of 2^18 keys with its first 2^17 removed (dead as many as live, so not compacted), its first entry read
    //   by a loop that breaks: `map_next` skips the 2^17 dead entries (AQ499);
    // - 64 strings of 2^16 bytes alike but for the last, searched for one they do not hold: each pair compared to its
    //   last byte (AQ500), and the same array sorted, about n log2 n = 384 pairs of 2^16 bytes (an estimate of the
    //   sort's pairs, so its figure is read beside the search's);
    // - a struct of `[65536]int`: its field's `contains` of a value it does not hold, and two such structs compared
    //   with `==` (AQ501);
    // - an element of an array of 8 KiB structs loaded into a local (AQ502);
    // - `reserve` of 2^22 bytes' room on a new array each iteration, released at its end;
    // - a map of 16 keys of 2^18 bytes alike but for the last, looked up by a key made apart: its bytes hashed and
    //   compared, 2 × 2^18 bytes.
    const _kind_t KINDS[] = {
        {"loop", "", "", "        total += step % 7\n", "a loop's iteration, the unit", 4096, 131072, 1, 0, "iteration"},
        {"string-copy", "", "    text := strings.repeat(\"x\", 4194303)\n", "        joined := text + \"{step % 10}\"\n        total += joined.length()\n",
         "a string of 2^22 - 1 bytes", 2, 10, 1, 4194304, "byte"},
        {"array-copy", "", "    data := strings.to_bytes(strings.repeat(\"x\", 4194304))\n",
         "        changed := data\n        changed[0] = uint8(step % 200)\n        total += int(changed[0])\n", "an array of 2^22 bytes", 2, 10, 1, 4194304, "byte"},
        {"strings-copy", "", "    parts := strings.repeat(\"x,\", 2097151).split(\",\")\n",
         "        changed := parts\n        changed[0] = \"y\"\n        total += changed[0].length()\n", "an array of 2^21 strings", 2, 10, 1, 2097152, "element"},
        {"insert-front", "", "    data := strings.to_bytes(strings.repeat(\"x\", 4194304))\n",
         "        data.insert(0, uint8(step % 200))\n        total += int(data.pop())\n", "an array of 2^22 bytes", 2, 10, 1, 4194304, "element"},
        {"map-copy", "",
         "    held := [int: int]{}\n    for key in 0 ..< 262144 {\n        held[key] = key\n    }\n",
         "        changed := held\n        changed[0] = step\n        total += changed[0] ?? 0\n", "a map of 2^18 entries", 2, 6, 1, 262144, "entry"},
        {"join", "", "    parts := strings.repeat(\"x,\", 2097151).split(\",\")\n",
         "        joined := strings.join(parts, \"\")\n        total += joined.length()\n", "2^21 strings of one byte", 2, 10, 1, 2097152, "element"},
        {"sort", "", "    data := strings.to_bytes(strings.repeat(\"zyxwvutsrqponmlk\", 256))\n",
         "        changed := data\n        changed.sort()\n        total += int(changed[0])\n", "an array of 2^12 bytes sorted, charged 2^12 x 12 steps and the iteration's", 1, 16, 49153, 49152, "pair"},
        {"compare", "", "    left := strings.repeat(\"x\", 4194303)\n    right := strings.repeat(\"x\", 4194303)\n",
         "        if left == right {\n            total += step % 7\n        }\n", "two equal strings of 2^22 - 1 bytes", 2, 34, 1, 4194303, "byte"},
        {"search", "", "    text := strings.repeat(\"x\", 4194304)\n",
         "        if text.contains(\"xy\") {\n            total += 1\n        }\n", "a string of 2^22 bytes", 2, 34, 1, 4194304, "byte"},
        {"frame", "cells :: function(at int) int {\n    local := [8192]string{}\n    return local[at % 8192].length()\n}\n\n", "",
         "        total += cells(step)\n", "a frame of [8192]string", 256, 4096, 1, 8192, "word"},
        {"text-form", "", "    data := strings.to_bytes(strings.repeat(\"x\", 524288))\n",
         "        form := \"{data}\"\n        total += form.length()\n", "an array of 2^19 bytes", 2, 18, 1, 2621440, "byte"},
        {"map-next", "",
         "    held := [int: int]{}\n    for key in 0 ..< 262144 {\n        held[key] = key\n    }\n    for key in 0 ..< 131072 {\n        _ = held.remove(key)\n    }\n",
         "        for key, value in held {\n            total += value % 7\n            break\n        }\n", "a map of 2^17 live entries after 2^17 dead", 2, 66, 1, 131072, "entry"},
        {"strings-search", "",
         "    base := strings.repeat(\"x\", 65535)\n    parts := []string{}\n    for index in 0 ..< 64 {\n        parts.push(base + \"{index % 10}\")\n    }\n    probe := base + \"y\"\n",
         "        if parts.contains(probe) {\n            total += 1\n        }\n", "64 strings of 2^16 bytes, equal but the last", 2, 66, 1, 4194304, "byte"},
        {"strings-sort", "",
         "    base := strings.repeat(\"x\", 65535)\n    parts := []string{}\n    for index in 0 ..< 64 {\n        parts.push(base + \"{(index * 37) % 10}\")\n    }\n",
         "        changed := parts\n        changed.sort()\n        total += changed[0].length()\n", "64 strings of 2^16 bytes sorted, about 384 pairs", 2, 34, 1, 25165824, "byte"},
        {"fixed-contains", "wide :: struct { cells [65536]int }\n\n", "    held := wide{}\n",
         "        if held.cells.contains(step + 1) {\n            total += 1\n        }\n", "a field of [65536]int", 2, 258, 1, 65536, "element"},
        {"struct-equal", "wide :: struct { cells [65536]int }\n\n", "    left := wide{}\n    right := wide{}\n",
         "        if left == right {\n            total += step % 7\n        }\n", "two structs of [65536]int", 2, 258, 1, 524288, "byte"},
        {"record-load", "chunk :: struct { cells [1024]int }\n\n", "    items := []chunk{}\n    for index in 0 ..< 16 {\n        items.push(chunk{})\n    }\n",
         "        picked := items[step % 16]\n        total += picked.cells[step % 1024]\n", "an array of 16 structs of 8 KiB", 1024, 32768, 1, 8192, "byte"},
        {"reserve", "", "",
         "        room := []uint8{}\n        room.reserve(4194304)\n        total += room.length()\n", "a new array's room of 2^22 bytes", 2, 258, 1, 4194304, "byte of room"},
        {"string-key", "",
         "    base := strings.repeat(\"x\", 262143)\n    held := [string: int]{}\n    for index in 0 ..< 16 {\n        held[base + \"{index % 10}{index / 10}\"] = index\n    }\n    probe := base + \"70\"\n",
         "        total += held[probe] ?? 0\n", "16 keys of 2^18 + 1 bytes, equal but the last two", 2, 66, 1, 524290, "byte"},
    };

    struct _result_t
    {
        bool compiled;
        uint64_t nanoseconds;
    };

    // Compiles `text` `runs` times and gives the least time, or what refused it.
    _result_t _compile(const char *text, uint32_t runs, const char *what)
    {
        _result_t result = {.compiled = true, .nanoseconds = UINT64_MAX};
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
            options.required_entry = {.data = "main", .length = 4};
            uint64_t started = _now();
            compiled_t ended = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
            uint64_t took = _now() - started;
            if (ended != compiled_t::compiled)
            {
                text_t listing = diagnostics_text(compiler);
                text_t feature = unsupported_feature(compiler);
                printf("%s: not compiled (%u): %.*s%.*s\n", what, static_cast<uint32_t>(ended), static_cast<int>(listing.length), listing.data, static_cast<int>(feature.length), feature.data);
                result.compiled = false;
                break;
            }
            destroy(program);
            result.nanoseconds = took < result.nanoseconds ? took : result.nanoseconds;
        }
        destroy(compiler);
        return result;
    }

    void _program(_source_t *source, const _kind_t &kind, uint32_t steps)
    {
        source->length = 0;
        _line(source, "import strings\n");
        _append(source, kind.before, strlen(kind.before));
        _line(source, "work :: function(steps int) int {");
        _append(source, kind.setup, strlen(kind.setup));
        _line(source, "    total := 0");
        _line(source, "    for step in 0 ..< steps {");
        _append(source, kind.step, strlen(kind.step));
        _line(source, "    }");
        _line(source, "    return total");
        _line(source, "}\n");
        char line[64];
        snprintf(line, sizeof line, "K :: work(%u)\n", steps);
        _line(source, line);
        _line(source, "main :: function() int {\n    return K\n}");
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

    // `count` keys of one place inserted (int64, since `int` holds fewer bits than a hash), one step each: their
    // hashes `0x5A5A5A5A << 32 | 2i`, the high half one home slot at every size and the same stored half, the low half
    // each key's own.
    void _colliding(_source_t *source, uint32_t count)
    {
        source->length = 0;
        _line(source, "KEYS :: [");
        char line[64];
        for (uint32_t index = 0; index < count; index++)
        {
            uint64_t key = _unmix((uint64_t{0x5A5A5A5A} << 32) | (uint64_t{index} << 1));
            if (_mix(key) != ((uint64_t{0x5A5A5A5A} << 32) | (uint64_t{index} << 1)))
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
        _colliding(source, count);
        const char *work = strstr(source->data, "work :: function() int {");
        source->length = static_cast<size_t>(work - source->data);
        source->data[source->length] = 0;
        _line(source, "K :: KEYS.length()\n");
        _line(source, "main :: function() int {\n    return K\n}");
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
    const char *kinds = nullptr;
    for (int index = 1; index < argc; index++)
    {
        if (strncmp(argv[index], "--runs=", 7) == 0)
        {
            runs = static_cast<uint32_t>(strtoul(argv[index] + 7, nullptr, 10));
        }
        else if (strncmp(argv[index], "--depth=", 8) == 0)
        {
            depth = static_cast<uint32_t>(strtoul(argv[index] + 8, nullptr, 10));
        }
        else if (strncmp(argv[index], "--kinds=", 8) == 0)
        {
            kinds = argv[index] + 8;
        }
        else
        {
            fprintf(stderr, "usage: pyco-script-constant-measure [--runs=N] [--kinds=a,b,...] [--depth=N]\n");
            return 2;
        }
    }
    runs = runs == 0 ? 1 : runs;
    _source_t source = {};
    printf("constant_measure: the least of %u compiles each; the memory limit %llu\n", runs, static_cast<unsigned long long>(MEMORY_LIMIT));
    double slowest = 0;
    const char *slowest_name = "";
    double loop = 0; // a loop iteration's seconds, the unit of the rates
    for (const _kind_t &kind : KINDS)
    {
        if (!_wanted(kinds, kind.name))
        {
            continue;
        }
        _program(&source, kind, kind.first);
        _result_t first = _compile(source.data, runs, kind.name);
        _program(&source, kind, kind.second);
        _result_t second = first.compiled ? _compile(source.data, runs, kind.name) : _result_t{};
        if (!second.compiled)
        {
            continue;
        }
        double step = (static_cast<double>(second.nanoseconds) - static_cast<double>(first.nanoseconds)) / (kind.second - kind.first) / kind.charge / 1e9;
        printf("%-13s %s: %u iterations %.3f s, %u iterations %.3f s; %.9f s a step\n", kind.name, kind.data, kind.first, first.nanoseconds / 1e9, kind.second, second.nanoseconds / 1e9, step);
        if (kind.units == 0)
        {
            loop = step;
        }
        else
        {
            double unit = step * kind.charge / static_cast<double>(kind.units);
            printf("              %.3f ns a %s (%llu a step)", unit * 1e9, kind.unit, static_cast<unsigned long long>(kind.units));
            if (loop > 0)
            {
                printf(", %.3f loop iterations a %s", unit / loop, kind.unit);
            }
            printf("\n");
        }
        if (step > slowest)
        {
            slowest = step;
            slowest_name = kind.name;
        }
    }
    if (slowest > 0)
    {
        printf("the costliest step: %s, %.9f s; one constant of it within each candidate step limit:\n", slowest_name, slowest);
        for (uint32_t power = 16; power <= 22; power++)
        {
            printf("  2^%u steps: %.0f s\n", power, slowest * static_cast<double>(uint64_t{1} << power));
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
            _colliding(&source, count);
            _result_t full = alone.compiled ? _compile(source.data, runs, what) : _result_t{};
            if (!full.compiled)
            {
                break;
            }
            double inserts = (static_cast<double>(full.nanoseconds) - static_cast<double>(alone.nanoseconds)) / 1e9;
            printf("collisions    2^%u keys of one place: their list alone %.3f s, inserted %.3f s; the inserts %.3f s", power, alone.nanoseconds / 1e9, full.nanoseconds / 1e9, inserts);
            double probes = static_cast<double>(count) * static_cast<double>(count) / 2;
            printf(", %.3f ns a probe", inserts / probes * 1e9);
            if (loop > 0)
            {
                printf(", %.3f loop iterations a probe", inserts / probes / loop);
            }
            printf(", so 2^20 such steps about %.0f s today\n", inserts * (1048576.0 / count) * (1048576.0 / count));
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
    return 0;
}
